from pathlib import Path
import hashlib, shutil
base=Path(__file__).parent
source=Path(r'C:\Program Files\Huawei\PCManager\CommunicationShare')
dst=base/'Trial'
orig=source/'_internal'/'trace.js'
assert hashlib.sha256(orig.read_bytes()).hexdigest()=='fa23c061af9af5e7df2c31be724e478acc0ef4a60539e72d3930e4580e0232a6'
if not dst.exists():
    dst.mkdir()
    shutil.copy2(source/'ShareModem.exe',dst/'ShareModem.exe')
    shutil.copytree(source/'_internal',dst/'_internal')
assert (dst/'ShareModem.exe').read_bytes()==(source/'ShareModem.exe').read_bytes()
s=orig.read_text('utf-8')
old='        if (!peer && rx && dest === 3 && id === 14016 && n === 288) {'
assert s.count(old)==1
s=s.replace(old, """        // HarmonyOS 4.2 on MNA-AL00 uses a combined status message.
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
"""+old+"""
            legacyStatus = false; legacy = null; legacyPeer = null;""")
s=s.replace('let announced = false;', 'let announced = false, legacyStatus = false;')
s=s.replace('if (peer || stopped || pending < 0 || !users.size) return;', 'if (legacyStatus || peer || stopped || pending < 0 || !users.size) return;')

state=(base/'legacy.js').read_text(encoding='utf-8-sig')
s=s.replace('function observe(rx, args) {',state+"""
let legacy = null, legacyPeer = null;
function observe(rx, args) {""")
s=s.replace("    if (stopped || n < 24", """    // Observed four-byte signal notice. The final byte varies between sessions.
    // It is only a sequencing hint, never a stand-alone success indication.
    if (!stopped && legacy && rx && sid === pending && n === 4 && !p.isNull()
            && (p.readU32() & 0x00ffffff) === 0x00040000 && lookup(getPeer, sid) === legacyPeer) {
        legacy.input('notice', sid, legacyPeer);
        send('LEGACY_ROUTE_NOTICE');
        return;
    }
    if (stopped || n < 24""")
s=s.replace("        if (!peer || ![14004", """        if (legacy && !peer) {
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
        if (!peer || ![14004""")
s=s.replace('onEnter(args) { observe(false, args); }',"""onEnter(args) { this.route42 = observe(false, args); },
            onLeave(rc) {
                const item = this.route42;
                if (!item || stopped || item.current !== legacy) return;
                if (rc.toInt32() !== 0) return fail('route');
                legacy.input('sent', item.sid, item.key);
                send('LEGACY_ROUTE_SENT');
            }""")
s=s.replace('            users.delete(sid);',"""            if (legacy) {
                legacy.input('close', sid, legacyPeer);
                if (sid === pending && !stopped) fail('closed');
            }
            users.delete(sid);""")
assert all(s.count(k)==1 for k in ['createLegacyState(signalId', 'LEGACY_ROUTE_SENT', 'LEGACY_LINK', 'LEGACY_STATUS', 'LEGACY_ROUTE_NOTICE'])
assert s.count("send('READY')")==2
(dst/'_internal'/'trace.js').write_text(s,encoding='utf-8')

