from pathlib import Path
import sys
dst=Path(__file__).parent
s=(dst/'RouteService.original.cpp').read_text(encoding='utf-8')
def patch(src,old,new):
    assert src.count(old)==1,old
    return src.replace(old,new)
s=patch(s,'// A disconnected WLAN', '''// This local Meta tunnel forwards traffic through another interface. Its
// virtual default alone is not internet connectivity. Leave its routes intact.
// Match the installed adapter, not unrelated VPNs or other Wintun adapters.
bool isMihomo(const MIB_IF_ROW2& row) {
    return row.Type == IF_TYPE_PROP_VIRTUAL && !row.InterfaceAndOperStatusFlags.HardwareInterface &&
           _wcsicmp(row.Alias,L"Mihomo") == 0 && _wcsicmp(row.Description,L"Meta Tunnel") == 0;
}

// A disconnected WLAN''')
s=patch(s,'ifRow.MediaConnectState != MediaConnectStateConnected) continue;',
        'ifRow.MediaConnectState != MediaConnectStateConnected || isMihomo(ifRow)) continue;')
s=patch(s,'if (GetIfEntry2(&ifRow) != NO_ERROR) continue;','if (GetIfEntry2(&ifRow) != NO_ERROR || isMihomo(ifRow)) continue;')

s=patch(s,'DWORD clearMobile() {\n    stopBridge();','''void saveTraffic();
bool useDirectCounters = false;
DWORD clearMobile() {
    if (fallback) {
        saveTraffic();
        trafficLuid.Value = 0;
    }
    useDirectCounters = false;
    stopBridge();''')
s=patch(s,'bool selectsLink(const Link& l) {','''// A tunnel can remain Windows' chosen interface while its own outbound
// connections use the phone. Require a live, service-owned gateway route
// on the verified Wi-Fi Direct peer. Never infer this from the TUN alone.
bool hasPhoneRoute(const Link& l) {
    MIB_IPFORWARD_ROW2 r{};
    InitializeIpForwardEntry(&r);
    r.InterfaceLuid = l.luid;
    r.DestinationPrefix.Prefix.Ipv4.sin_family = AF_INET;
    r.NextHop.Ipv4.sin_family = AF_INET;
    r.NextHop.Ipv4.sin_addr.s_addr = l.peer;
    return !GetIpForwardEntry2(&r) && r.Metric == backupMetric &&
           r.Protocol == MIB_IPPROTO_NETMGMT && !r.Immortal &&
           r.ValidLifetime > 0 && r.ValidLifetime <= lifetime;
}
bool selectsLink(const Link& l, bool& viaTunnel) {
    viaTunnel = false;''')
s=patch(s,'''    return !GetBestRoute2(nullptr, 0, nullptr, &dst, 0, &best, &src) &&
        ((best.InterfaceLuid.Value == l.luid.Value && ntohl(src.Ipv4.sin_addr.s_addr) == localHost) ||
         (isBridge(best.InterfaceLuid) && ntohl(src.Ipv4.sin_addr.s_addr) == 0x0acbf101));''',
'''    if (GetBestRoute2(nullptr, 0, nullptr, &dst, 0, &best, &src)) return false;
    if ((best.InterfaceLuid.Value == l.luid.Value && ntohl(src.Ipv4.sin_addr.s_addr) == localHost) ||
        (isBridge(best.InterfaceLuid) && ntohl(src.Ipv4.sin_addr.s_addr) == 0x0acbf101)) return true;
    MIB_IF_ROW2 nic{};
    nic.InterfaceLuid = best.InterfaceLuid;
    viaTunnel = GetIfEntry2(&nic) == NO_ERROR && isMihomo(nic) && hasPhoneRoute(l);
    return viaTunnel;''')
s=patch(s,'status(selectsLink(l) ?', 'status(selectsLink(l,useDirectCounters) ?')
s=patch(s,'''// Count what the Wintun adapter actually carries. The stock counter lives in
// the component's own data path, which this module does not start.''','''// Mihomo can bind directly to Wi-Fi Direct, skipping the bridge. Count
// only one layer during fallback, never the aggregate of both. Direct
// counters include control traffic and are not carrier billing counters.''')
s=patch(s,'''    if (ConvertInterfaceGuidToLuid(&adapterGuid, &luid)) return;''',
'''    if (fallback && useDirectCounters) luid = mobile.InterfaceLuid;
    else if (ConvertInterfaceGuidToLuid(&adapterGuid, &luid)) return;''')
s=patch(s,'        bool adapter = !ConvertInterfaceGuidToLuid(&adapterGuid,&luid);','''        bool viaTunnel = false;
        bool chosen = link && selectsLink(l,viaTunnel);
        bool adapter = viaTunnel || !ConvertInterfaceGuidToLuid(&adapterGuid,&luid);
        if (viaTunnel) luid = l.luid;''')
s=patch(s,'traffic_out=%llu\\n','traffic_out=%llu via_mihomo=%d\\n')
s=patch(s,'otherDefault(&l),link && selectsLink(l),','otherDefault(&l),chosen,')
s=patch(s,'adapter ? row.OutOctets : 0ULL);','adapter ? row.OutOctets : 0ULL,viaTunnel);')
(dst/'RouteService.cpp').write_text(s,encoding='utf-8')

