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

