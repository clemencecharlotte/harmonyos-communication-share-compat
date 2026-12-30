'use strict';

// The host checks the exact PCManager build before spawning its own modem.
// Device IDs are only compared in memory. No payload or peer leaves this script.
const SIGNAL = 'com.huawei.boosterd.signal';
const USER = 'com.huawei.boosterd.user';
const users = new Map();
const retired = new Set();
let sendBytes, getName, getPeer, closeCallback;
let pending = -1, peer = null, routeSession = -1;
let accepted = false, confirmed = false, stopped = false, warmStandby = false;

function fail(reason) {
    if (!stopped) send('OFF ' + reason);
    stopped = true;
}

function lookup(fn, sid) {
    const buf = Memory.alloc(256);
    return fn(sid, buf, 256) === 0 ? buf.readUtf8String() : null;
}

// SoftBus node entries in this build are 196 bytes: networkId at +0, the
// UTF-8 name at +65, and a uint16 device type at +194 (14 = phone).
// Match the node ID first; a second phone in the account must not win by
// position. When the ID cannot be matched, only a single phone is unambiguous.
function phoneName(peer) {
    try {
        const bus = Process.getModuleByName('libsoftbus_client.dll');
        const getAll = new NativeFunction(bus.getExportByName('GetAllNodeDeviceInfo'),
                                          'int', ['pointer', 'pointer', 'pointer']);
        const freeInfo = new NativeFunction(bus.getExportByName('FreeNodeInfo'), 'void', ['pointer']);
        const pkg = Memory.allocUtf8String('com.huawei.pcmanager');
        const list = Memory.alloc(8), count = Memory.alloc(4);
        list.writePointer(ptr(0));
        count.writeS32(0);
        if (getAll(pkg, list, count) !== 0) return null;
        const base = list.readPointer(), total = count.readS32();
        let single = null, phones = 0, matched = null;
        for (let i = 0; i < total; ++i) {
            const entry = base.add(i * 196);
            if (entry.add(194).readU16() !== 0x0e) continue;
            const value = entry.add(65).readUtf8String();
            if (!value || !value.trim()) continue;
            ++phones;
            single = value.trim();
            if (peer && entry.readUtf8String() === peer) matched = value.trim();
        }
        if (!base.isNull()) freeInfo(base);
        return matched || (phones === 1 ? single : null);
    } catch (e) {
        return null;
    }
}

function activate() {
    if (legacyStatus || peer || stopped || pending < 0 || !users.size) return;
    if (lookup(getName, pending) !== SIGNAL) return;
    const phone = lookup(getPeer, pending);
    if (!phone) return;
    let ready = false;
    for (const [id, key] of users) {
        if (key === phone && lookup(getPeer, id) === phone) ready = true;
    }
    if (!ready || peer || stopped) return;

    const data = new Uint8Array(296);
    const view = new DataView(data.buffer);
    view.setUint32(12, 4, true);
    view.setUint32(16, 276, true);
    view.setUint32(20, 14027 << 16, true);
    view.setUint32(288, 8, true);
    data[292] = 1;
    const frame = Memory.alloc(data.length);
    frame.writeByteArray(data.buffer);
    peer = phone;
    if (sendBytes(pending, frame, data.length) !== 0) fail('send');
    else send('REQUEST');
}

// MNA-AL00, HarmonyOS 4.2.0.226. Keep this independent of the H7 path.
// A native data-call reply alone does not establish an operational link.
function createLegacyState(signalId, remote) {
    let requested = false, routeNotice = false, dataId = -1, sent = false, ended = false;
    return {
        input(tag, sid, key) {
            if (ended || !remote || key !== remote) return false;
            if (tag === 'close' && (sid === signalId || sid === dataId)) ended = true;
            if (tag === 'setup' && sid === signalId) {
                if (sent) { sent = false; dataId = -1; routeNotice = false; }
                requested = true;
            }
            if (tag === 'notice' && requested && sid === signalId) routeNotice = true;
            if (tag === 'reply' && requested && sid !== signalId && sid >= 0 && sid !== dataId) {
                dataId = sid;
                sent = false;
            }
            if (tag === 'sent' && dataId >= 0 && sid === dataId) sent = true;
            if (tag === 'traffic' && routeNotice && sent && sid === dataId) {
                ended = true;
                return true;
            }
            return false;
        }
    };
}


let legacy = null, legacyPeer = null;
function observe(rx, args) {
    let sid = args[0].toInt32();
    const p = args[1], n = args[2].toUInt32();
    // Observed four-byte signal notice. The final byte varies between sessions.
    // It is only a sequencing hint, never a stand-alone success indication.
    if (!stopped && legacy && rx && sid === pending && n === 4 && !p.isNull()
            && (p.readU32() & 0x00ffffff) === 0x00040000 && lookup(getPeer, sid) === legacyPeer) {
        legacy.input('notice', sid, legacyPeer);
        send('LEGACY_ROUTE_NOTICE');
        return;
    }
    if (stopped || n < 24 || p.isNull() || p.add(16).readU32() !== n - 20) return;
    const dest = p.add(12).readU32(), type = p.add(20).readU16();
    // The short route response does not contain a normal unsolId.
    if (rx && n === 94 && dest === 3 && type === 1 && routeSession >= 0 &&
        (sid === routeSession || sid === pending || users.get(sid) === peer) &&
        peer && lookup(getPeer, sid) === peer && p.add(86).readU32() === 0) {
        if (p.add(90).readS32() !== 0) return fail('route');
        confirmed = true;
        send('ROUTE_OK');
    } else {
        const id = p.add(22).readU16();
        // HarmonyOS 4.2 on MNA-AL00 uses a combined status message.
        // Accept only the signal session. Native PC Manager still decides
        // whether the remote service is on and authorizes its own data call.
        if (!peer && rx && dest === 3 && id === 14005 && type === 0 && n === 324 &&
            pending < 0 && lookup(getName, sid) === SIGNAL && lookup(getPeer, sid)) {
            pending = sid;
            legacyStatus = true;
            legacyPeer = lookup(getPeer, sid);
            legacy = createLegacyState(sid, legacyPeer);
            send('LEGACY_STATUS');
            return;
        }
        if (!peer && rx && dest === 3 && id === 14016 && n === 288) {
            legacyStatus = false; legacy = null; legacyPeer = null;
            pending = sid;
            send('SIGNAL');
            setImmediate(activate);
            return;
        }
        if (legacy && !peer) {
            const signal = sid === pending;
            const data = !signal && users.get(sid) === legacyPeer;
            if ((!signal && !data) || lookup(getPeer, sid) !== legacyPeer) return;
            if (rx && id === 14004 && dest === 3) return fail('revoked');
            if (!rx && signal && dest === 4 && type === 1 && id === 5501 && n === 296)
                legacy.input('setup', sid, legacyPeer);
            if (rx && data && dest === 3 && type === 2 && id === 12001 && n === 800) {
                legacy.input('reply', sid, legacyPeer);
                send('LEGACY_DATA_REPLY');
            }
            if (!rx && data && dest === 4 && type === 1 && id === 5502 && n === 342)
                return { sid, current: legacy, key: legacyPeer };
            if (rx && data && dest === 8 && type === 0 && id === 0 && n === 580 &&
                lookup(getPeer, pending) === legacyPeer &&
                legacy.input('traffic', sid, legacyPeer)) {
                peer = legacyPeer;
                send('LEGACY_LINK');
                setTimeout(() => {
                    if (stopped) return;
                    if (pending < 0 || lookup(getPeer, pending) !== peer ||
                        users.get(sid) !== peer || lookup(getPeer, sid) !== peer) return fail('link');
                    const name = phoneName(peer);
                    if (name) send('NAME ' + name);
                    send('READY');
                }, 1200);
            }
            return;
        }
        if (!peer || ![14004, 14026, 5502].includes(id)) return;
        if (!rx && dest === 4 && id === 5502 && n === 342 && type === 1 &&
            retired.has(sid) && !lookup(getPeer, sid)) {
            // Some runs cache the duplicate ID for the first route request.
            for (const [live, key] of users) {
                if (key !== peer || lookup(getPeer, live) !== peer) continue;
                args[0] = ptr(live);
                sid = live;
                send('ROUTE_REBOUND');
                break;
            }
        }
        if (lookup(getPeer, sid) !== peer) return;
        if (id === 14004) return fail('revoked');
        if (rx && dest === 3 && id === 14026 && n === 300) {
            if (p.add(292).readS32() !== 1 || p.add(296).readS32() !== 0) return fail('cellular');
            accepted = true;
            send('CELLULAR_OK');
        } else if (!rx && dest === 4 && id === 5502 && n === 342 && type === 1) {
            routeSession = sid;
            confirmed = false;
            send('ROUTE');
        }
    }
    if (accepted && confirmed && !announced) {
        announced = true;
        setTimeout(() => {
            if (stopped) return;
            if (confirmed && Array.from(users).some(([s, k]) => k === peer && lookup(getPeer, s) === peer)) {
                const name = phoneName(peer);
                if (name) send('NAME ' + name);
                send('READY');
            } else fail('link');
        }, 1200);
    }
}
let announced = false, legacyStatus = false;

const modules = Process.attachModuleObserver({
    onAdded(m) {
        if (m.name.toLowerCase() !== 'hwpcmodem.dll') return;
        const bus = Process.getModuleByName('libsoftbus_client.dll');
        const api = name => new NativeFunction(bus.getExportByName(name), 'int', ['int', 'pointer', 'uint']);
        sendBytes = api('SendBytes');
        getName = api('GetMySessionName');
        getPeer = api('GetPeerDeviceId');
        // isAllowDataEnable reads the WLAN association at +48 in this build.
        // Allow preparation of the backup link while ordinary WLAN is still up.
        // This read-only predicate uses a per-call snapshot. Keep its original
        // switch, radio, data-service and other checks and the live state intact.
        Interceptor.attach(m.base.add(0x728b0), {
            onEnter(args) {
                if (stopped || pending < 0 || args[0].add(48).readU32() !== 1) return;
                this.snapshot = Memory.alloc(52);
                Memory.copy(this.snapshot, args[0], 52);
                this.snapshot.add(48).writeU32(4);
                args[0] = this.snapshot;
                if (!warmStandby) {
                    warmStandby = true;
                    send('WLAN_STANDBY');
                }
            }
        });
        Interceptor.attach(bus.getExportByName('GetMySessionName'), {
            onEnter(args) { this.sid = args[0].toInt32(); this.name = args[1]; },
            onLeave(rc) {
                if (rc.toInt32() !== 0) return;
                retired.delete(this.sid);
                if (this.name.readUtf8String() !== USER) return;
                const key = lookup(getPeer, this.sid);
                if (key && users.get(this.sid) !== key) {
                    users.set(this.sid, key);
                    send('USER');
                    if (!peer) setImmediate(activate);
                }
            }
        });
        Interceptor.attach(bus.getExportByName('SendBytes'), {
            onEnter(args) { this.route42 = observe(false, args); },
            onLeave(rc) {
                const item = this.route42;
                if (!item || stopped || item.current !== legacy) return;
                if (rc.toInt32() !== 0) return fail('route');
                legacy.input('sent', item.sid, item.key);
                send('LEGACY_ROUTE_SENT');
            }
        });
        Interceptor.attach(m.base.add(0x49c50), {
            onEnter(args) { observe(true, args); }
        });
        // Simultaneous inbound/outbound user sessions can collapse to one.
        // Native handling of that duplicate close would drop the entire link.
        const closed = m.base.add(0x491d0);
        const original = new NativeFunction(closed, 'void', ['int']);
        closeCallback = new NativeCallback(sid => {
            const key = users.get(sid);
            if (legacy) {
                legacy.input('close', sid, legacyPeer);
                if (sid === pending && !stopped) fail('closed');
            }
            users.delete(sid);
            if (pending === sid) pending = -1;
            if (!stopped && peer && key === peer) {
                for (const [other, otherKey] of users) {
                    if (otherKey === peer && lookup(getPeer, other) === peer) {
                        retired.add(sid);
                        send('DUPLICATE_CLOSED');
                        return;
                    }
                }
                fail('closed');
            }
            original(sid);
        }, 'void', ['int']);
        Interceptor.replace(closed, closeCallback);
        send('HOOK');
    }
});

// The stock TrafficStatisticsTool only starts with the original data path.
// The route service counts the Wintun interface and publishes TrafficMB;
// feed it through the panel's own update entry so formatting and the
// configured traffic limit stay original.
let trafficFn = null, trafficModule = null, trafficObject = null;
let regGet = null, trafficKey = null, trafficValue = null, trafficBuf = null, trafficSize = null;
const trafficData = Memory.alloc(16);
trafficData.writeByteArray(new Uint8Array(16).buffer);

function readTrafficMB() {
    if (!regGet) {
        const advapi = Process.getModuleByName('advapi32.dll');
        regGet = new NativeFunction(advapi.getExportByName('RegGetValueW'), 'int',
            ['pointer', 'pointer', 'pointer', 'uint', 'pointer', 'pointer', 'pointer']);
        trafficKey = Memory.allocUtf16String('SYSTEM\\CurrentControlSet\\Services\\CommunicationShareRoute\\Parameters');
        trafficValue = Memory.allocUtf16String('TrafficMB');
        trafficBuf = Memory.alloc(4);
        trafficSize = Memory.alloc(4);
    }
    trafficSize.writeU32(4);
    if (regGet(ptr('0xffffffff80000002'), trafficKey, trafficValue,
               0x10 /* RRF_RT_REG_DWORD */, ptr(0), trafficBuf, trafficSize) !== 0) return -1;
    return trafficBuf.readU32();
}

function feedTraffic() {
    if (stopped) return;
    try {
        if (!trafficFn) {
            trafficModule = Process.findModuleByName('HwPcModemUi.dll');
            if (!trafficModule) return;
            trafficObject = trafficModule.base.add(0x32620);
            if (trafficObject.readPointer().sub(trafficModule.base).toInt32() !== 0x20090) return;
            trafficFn = new NativeFunction(trafficModule.base.add(0x101e0), 'void', ['pointer', 'pointer']);
            send('TRAFFIC_HOOK');
        }
        const mb = readTrafficMB();
        if (mb < 0) return;
        trafficData.writeU32(0, 0);
        trafficData.writeU32(mb, 4);
        trafficFn(trafficObject, trafficData);
    } catch (e) {
    }
}
setInterval(feedTraffic, 5000);
