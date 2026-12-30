#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE
#define _UNICODE
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")

// No command channel. The panel signals readiness, never an address or route.
// All network parameters are derived from the local, connected SoftBus peer.
namespace {
constexpr wchar_t name[] = L"CommunicationShareRoute";
constexpr wchar_t stateKey[] = L"SYSTEM\\CurrentControlSet\\Services\\CommunicationShareRoute\\Parameters";
constexpr wchar_t readyEvent[] = L"Global\\CommunicationShare.H7.Ready";
constexpr wchar_t worker[] = LR"(C:\Program Files\Huawei\PCManager\CommunicationShare\ShareModem.exe)";
constexpr wchar_t modem[] = LR"(C:\Program Files\Huawei\PCManager\components\pcmodem\HwPCModem.exe)";
constexpr wchar_t serviceExe[] = LR"(C:\Program Files\Huawei\PCManager\CommunicationShare\RouteService.exe)";
constexpr wchar_t testEvent[] = L"Global\\CommunicationShare.H7.Test";
constexpr wchar_t tester[] = LR"(C:\Program Files\Huawei\PCManager\CommunicationShare\PhoneTest.exe)";
constexpr DWORD destination = 0x2a65056f; // 42.101.5.111, www.huawei.com
constexpr DWORD localHost = 0xc0a88901; // 192.168.137.1/24
constexpr DWORD metric = 45;
constexpr DWORD backupMetric = 505;
constexpr wchar_t uplinkExe[] = LR"(C:\Program Files\Huawei\PCManager\CommunicationShare\PhoneLink.exe)";
constexpr GUID adapterGuid{0xb7b22c5b,0x5f5a,0x4bd9,{0xab,0xf9,0x7c,0xde,0x30,0xc7,0x5e,0x62}};
HANDLE uplink = nullptr, lease = nullptr;
ULONGLONG retryAt = 0;
bool fallback = false;
MIB_IPFORWARD_ROW2 mobile{};
constexpr DWORD lifetime = 20;
HANDLE stopEvent;
SERVICE_STATUS_HANDLE control;
HKEY parameters;
std::wstring lastState;
bool attempted = false;
MIB_IPFORWARD_ROW2 route{};
bool installed = false;
ULONGLONG trafficBytes = 0, trafficIn = 0, trafficOut = 0, trafficAt = 0;
DWORD trafficDay = 0;
NET_LUID trafficLuid{};

void status(const wchar_t* value, DWORD error = 0) {
    std::wstring msg(value);
    if (error) msg += L" " + std::to_wstring(error);
    if (lastState == msg) return;
    lastState = msg;
    RegSetValueExW(parameters, L"State", 0, REG_SZ, (BYTE*)msg.c_str(), DWORD((msg.size()+1)*sizeof(wchar_t)));
}

bool signalledEvent(const wchar_t* id) {
    HANDLE event = OpenEventW(SYNCHRONIZE, FALSE, id);
    if (!event) return false;
    const bool signalled = WaitForSingleObject(event, 0) == WAIT_OBJECT_0;
    CloseHandle(event);
    return signalled;
}

bool panelReady(bool* testing = nullptr) {
    if (!signalledEvent(readyEvent)) return false;
    DWORD panelSession = 0, modemSession = 0, testSession = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W p{};
    p.dwSize = sizeof(p);
    for (BOOL ok = Process32FirstW(snap,&p); ok; ok = Process32NextW(snap,&p)) {
        if (_wcsicmp(p.szExeFile,L"ShareModem.exe") && _wcsicmp(p.szExeFile,L"HwPCModem.exe") &&
            _wcsicmp(p.szExeFile,L"PhoneTest.exe")) continue;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p.th32ProcessID);
        if (!process) continue;
        wchar_t path[MAX_PATH]{};
        DWORD size = MAX_PATH, session = 0;
        if (QueryFullProcessImageNameW(process,0,path,&size) && ProcessIdToSessionId(p.th32ProcessID, &session)) {
            if (!_wcsicmp(path, worker)) panelSession = session;
            if (!_wcsicmp(path, modem)) modemSession = session;
            if (!_wcsicmp(path, tester)) testSession = session;
        }
        CloseHandle(process);
    }
    CloseHandle(snap);
    if (testing) *testing = testSession && testSession == panelSession && signalledEvent(testEvent);
    return panelSession && panelSession == modemSession;
}

DWORD busPid() {
    SC_HANDLE manager = OpenSCManagerW(nullptr,nullptr,SC_MANAGER_CONNECT);
    if (!manager) return 0;
    SC_HANDLE bus = OpenServiceW(manager,L"HwDistributedMainService",SERVICE_QUERY_STATUS);
    CloseServiceHandle(manager);
    if (!bus) return 0;
    SERVICE_STATUS_PROCESS info{};
    DWORD n;
    BOOL ok = QueryServiceStatusEx(bus,SC_STATUS_PROCESS_INFO,(BYTE*)&info,sizeof(info),&n);
    CloseServiceHandle(bus);
    return ok && info.dwCurrentState == SERVICE_RUNNING ? info.dwProcessId : 0;
}

DWORD phoneAddress() {
    const DWORD pid = busPid();
    if (!pid) return 0;
    DWORD size = 0, peer = 0;
    GetExtendedTcpTable(nullptr,&size,FALSE,AF_INET,TCP_TABLE_OWNER_PID_CONNECTIONS,0);
    if (!size) return 0;
    std::vector<BYTE> data(size);
    if (GetExtendedTcpTable(data.data(),&size,FALSE,AF_INET,TCP_TABLE_OWNER_PID_CONNECTIONS,0)) return 0;
    auto table = reinterpret_cast<MIB_TCPTABLE_OWNER_PID*>(data.data());
    for (DWORD i = 0; i < table->dwNumEntries; ++i) {
        const auto& c = table->table[i];
        if (c.dwOwningPid != pid || c.dwState != MIB_TCP_STATE_ESTAB || ntohl(c.dwLocalAddr) != localHost) continue;
        DWORD addr = ntohl(c.dwRemoteAddr);
        if (addr <= localHost || addr >= (localHost | 255)) continue;
        if (peer && peer != c.dwRemoteAddr) return 0;
        peer = c.dwRemoteAddr;
    }
    return peer;
}

struct Link {
    NET_LUID luid{};
    GUID guid{};
    DWORD peer = 0;
    bool hasDns = false;
};

bool getLink(Link& link) {
    link.peer = phoneAddress();
    if (!link.peer) return false;
    ULONG size = 16384;
    std::vector<BYTE> data(size);
    IP_ADAPTER_ADDRESSES* head;
    for (;;) {
        head = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(data.data());
        DWORD e = GetAdaptersAddresses(AF_INET,0,nullptr,head,&size);
        if (e == ERROR_BUFFER_OVERFLOW && size > data.size()) { data.resize(size); continue; }
        if (e) return false;
        break;
    }
    for (auto a = head; a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp || !a->Description ||
            wcsncmp(a->Description,L"Microsoft Wi-Fi Direct Virtual Adapter",38)) continue;
        for (auto u = a->FirstUnicastAddress; u; u = u->Next) {
            if (u->DadState != IpDadStatePreferred || u->OnLinkPrefixLength != 24 ||
                u->Address.lpSockaddr->sa_family != AF_INET ||
                ntohl(((sockaddr_in*)u->Address.lpSockaddr)->sin_addr.s_addr) != localHost) continue;
            if (link.luid.Value || ConvertInterfaceLuidToGuid(&a->Luid,&link.guid)) return false;
            link.luid = a->Luid;
            for (auto d = a->FirstDnsServerAddress; d; d = d->Next)
                if (d->Address.lpSockaddr->sa_family == AF_INET) link.hasDns = true;
        }
    }
    return link.luid.Value != 0;
}

bool isTarget(const MIB_IPFORWARD_ROW2& r) {
    return r.DestinationPrefix.Prefix.si_family == AF_INET &&
        r.DestinationPrefix.PrefixLength == 32 &&
        r.DestinationPrefix.Prefix.Ipv4.sin_addr.s_addr == htonl(destination);
}

bool available() {
    MIB_IPFORWARD_TABLE2* table = nullptr;
    if (GetIpForwardTable2(AF_INET,&table)) return false;
    bool free = true;
    for (ULONG i=0; i < table->NumEntries; ++i) {
        if (isTarget(table->Table[i])) { free = false; break; }
    }
    FreeMibTable(table);
    return free;
}

bool sameRoute(const MIB_IPFORWARD_ROW2& r) {
    return installed && isTarget(r) && r.InterfaceLuid.Value == route.InterfaceLuid.Value &&
        r.NextHop.Ipv4.sin_addr.s_addr == route.NextHop.Ipv4.sin_addr.s_addr &&
        r.Protocol == MIB_IPPROTO_NETMGMT && r.Metric == metric && !r.Immortal &&
        r.ValidLifetime <= lifetime;
}

void release(const wchar_t* reason) {
    if (installed) {
        auto r = route;
        DWORD e = GetIpForwardEntry2(&r);
        if (!e && sameRoute(r)) e = DeleteIpForwardEntry2(&r);
        if (e && e != ERROR_NOT_FOUND && e != ERROR_FILE_NOT_FOUND) {
            status(L"cleanup-error", e);
            return;
        }
        installed = false;
    }
    status(reason);
}

// Stdin is a lifetime handle. If the service exits the child receives EOF,
// removes its routes/DNS and closes the virtual adapter.
void stopBridge() {
    if (lease) { CloseHandle(lease); lease = nullptr; }
    if (uplink) {
        if (WaitForSingleObject(uplink, 4500) == WAIT_TIMEOUT) {
            TerminateProcess(uplink, ERROR_TIMEOUT);
            WaitForSingleObject(uplink, 1000);
        }
        CloseHandle(uplink);
        uplink = nullptr;
    }
}

DWORD startBridge(NET_LUID id) {
    if (uplink) {
        if (WaitForSingleObject(uplink, 0) == WAIT_TIMEOUT) return 0;
        DWORD e = 0;
        GetExitCodeProcess(uplink,&e);
        stopBridge();
        retryAt = GetTickCount64() + 15000;
        return e ? e : ERROR_PROCESS_ABORTED;
    }
    if (GetTickCount64() < retryAt) return ERROR_RETRY;
    NET_IFINDEX index;
    DWORD e = ConvertInterfaceLuidToIndex(&id,&index);
    if (e) return e;
    SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
    HANDLE input = nullptr;
    if (!CreatePipe(&input,&lease,&sa,0)) return GetLastError();
    if (!SetHandleInformation(lease,HANDLE_FLAG_INHERIT,0)) {
        e = GetLastError(); CloseHandle(input); stopBridge(); return e;
    }
    HANDLE output = CreateFileW(L"NUL",GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                                &sa,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (output == INVALID_HANDLE_VALUE) {
        e = GetLastError(); CloseHandle(input); stopBridge(); return e;
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = input;
    si.hStdOutput = si.hStdError = output;
    PROCESS_INFORMATION pi{};
    std::wstring args = L"\"" + std::wstring(uplinkExe) + L"\" " + std::to_wstring(index);
    BOOL ok = CreateProcessW(uplinkExe,args.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,
                             nullptr,nullptr,&si,&pi);
    e = ok ? 0 : GetLastError();
    CloseHandle(input);
    CloseHandle(output);
    if (!ok) { stopBridge(); return e; }
    CloseHandle(pi.hThread);
    uplink = pi.hProcess;
    return 0;
}

bool isBridge(NET_LUID id) {
    GUID guid{};
    return !ConvertInterfaceLuidToGuid(&id,&guid) && guid == adapterGuid;
}

// Independent leases. A host test can finish without touching the fallback.
bool ours(const MIB_IPFORWARD_ROW2& row) {
    return fallback && row.DestinationPrefix.Prefix.si_family == AF_INET &&
        row.DestinationPrefix.PrefixLength == 0 && row.InterfaceLuid.Value == mobile.InterfaceLuid.Value &&
        row.NextHop.Ipv4.sin_addr.s_addr == mobile.NextHop.Ipv4.sin_addr.s_addr &&
        row.Metric == backupMetric && row.Protocol == MIB_IPPROTO_NETMGMT &&
        !row.Immortal && row.ValidLifetime <= lifetime;
}

// This local Meta tunnel forwards traffic through another interface. Its
// virtual default alone is not internet connectivity. Leave its routes intact.
// Match the installed adapter, not unrelated VPNs or other Wintun adapters.
bool isMihomo(const MIB_IF_ROW2& row) {
    return row.Type == IF_TYPE_PROP_VIRTUAL && !row.InterfaceAndOperStatusFlags.HardwareInterface &&
           _wcsicmp(row.Alias,L"Mihomo") == 0 && _wcsicmp(row.Description,L"Meta Tunnel") == 0;
}

// A disconnected WLAN can retain a default row. Consult the interface state too.
// Rows belonging to disabled or removed adapters must not block the switch.
bool otherDefault(const Link* inspect = nullptr) {
    MIB_IPFORWARD_TABLE2* table = nullptr;
    if (GetIpForwardTable2(AF_INET,&table)) return true;
    bool found = false;
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const auto& r = table->Table[i];
        if (r.DestinationPrefix.PrefixLength || !r.ValidLifetime || ours(r) || (isBridge(r.InterfaceLuid) && (uplink || !parameters))) continue;
        if (inspect && r.InterfaceLuid.Value == inspect->luid.Value &&
            r.NextHop.Ipv4.sin_addr.s_addr == inspect->peer && r.Metric == backupMetric) continue;
        MIB_IF_ROW2 ifRow{};
        ifRow.InterfaceLuid = r.InterfaceLuid;
        ifRow.InterfaceIndex = r.InterfaceIndex;
        if (GetIfEntry2(&ifRow) != NO_ERROR || ifRow.OperStatus != IfOperStatusUp ||
            ifRow.MediaConnectState != MediaConnectStateConnected || isMihomo(ifRow)) continue;
        found = true;
        break;
    }
    FreeMibTable(table);
    return found;
}

void saveTraffic();
bool useDirectCounters = false;
DWORD clearMobile() {
    if (fallback) {
        saveTraffic();
        trafficLuid.Value = 0;
    }
    useDirectCounters = false;
    stopBridge();
    retryAt = 0;
    DWORD rc = 0;
    if (fallback) {
        auto r = mobile;
        rc = GetIpForwardEntry2(&r);
        if (!rc && ours(r)) rc = DeleteIpForwardEntry2(&r);
        if (rc == ERROR_NOT_FOUND || rc == ERROR_FILE_NOT_FOUND) rc = 0;
        if (!rc) fallback = false;
    }
    return rc;
}

// A Wi-Fi adapter that is still scanning reports OperStatus Up and can keep
// a stale default route. Remove those rows so the phone route can win.
void dropStaleDefaults(const Link& l) {
    MIB_IPFORWARD_TABLE2* table = nullptr;
    if (GetIpForwardTable2(AF_INET, &table)) return;
    std::vector<MIB_IPFORWARD_ROW2> stale;
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const auto& r = table->Table[i];
        if (r.DestinationPrefix.PrefixLength || !r.ValidLifetime || ours(r) ||
            isBridge(r.InterfaceLuid) || r.InterfaceLuid.Value == l.luid.Value) continue;
        MIB_IF_ROW2 ifRow{};
        ifRow.InterfaceLuid = r.InterfaceLuid;
        ifRow.InterfaceIndex = r.InterfaceIndex;
        if (GetIfEntry2(&ifRow) != NO_ERROR || isMihomo(ifRow)) continue;
        if (ifRow.OperStatus != IfOperStatusUp ||
            ifRow.MediaConnectState != MediaConnectStateConnected)
            stale.push_back(r);
    }
    FreeMibTable(table);
    for (const auto& r : stale) DeleteIpForwardEntry2(&r);
}

// A tunnel can remain Windows' chosen interface while its own outbound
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
    viaTunnel = false;
    SOCKADDR_INET dst{}, src{};
    MIB_IPFORWARD_ROW2 best{};
    dst.Ipv4.sin_family = AF_INET;
    dst.Ipv4.sin_addr.s_addr = htonl(0xdf050505);
    if (GetBestRoute2(nullptr, 0, nullptr, &dst, 0, &best, &src)) return false;
    if ((best.InterfaceLuid.Value == l.luid.Value && ntohl(src.Ipv4.sin_addr.s_addr) == localHost) ||
        (isBridge(best.InterfaceLuid) && ntohl(src.Ipv4.sin_addr.s_addr) == 0x0acbf101)) return true;
    MIB_IF_ROW2 nic{};
    nic.InterfaceLuid = best.InterfaceLuid;
    viaTunnel = GetIfEntry2(&nic) == NO_ERROR && isMihomo(nic) && hasPhoneRoute(l);
    return viaTunnel;
}

void tickMobile(const Link& l) {
    dropStaleDefaults(l);
    if (otherDefault()) {
        auto e = clearMobile();
        return status(e ? L"cleanup-error" : L"standby",e);
    }
    if (fallback && (mobile.InterfaceLuid.Value != l.luid.Value || mobile.NextHop.Ipv4.sin_addr.s_addr != l.peer)) {
        auto e = clearMobile();
        if (e) return status(L"cleanup-error",e);
    }
    if (!fallback) {
        mobile = {};
        InitializeIpForwardEntry(&mobile);
        mobile.InterfaceLuid = l.luid;
        mobile.DestinationPrefix.Prefix.Ipv4.sin_family = AF_INET;
        mobile.DestinationPrefix.PrefixLength = 0;
        mobile.NextHop.Ipv4.sin_family = AF_INET;
        mobile.NextHop.Ipv4.sin_addr.s_addr = l.peer;
        mobile.Metric = backupMetric;
        mobile.Protocol = MIB_IPPROTO_NETMGMT;
        mobile.ValidLifetime = mobile.PreferredLifetime = lifetime;
        mobile.Immortal = FALSE;
        auto e = CreateIpForwardEntry2(&mobile);
        if (e) return status(L"route-error",e);
        fallback = true;
    } else {
        auto r = mobile;
        if (GetIpForwardEntry2(&r) || !ours(r)) {
            clearMobile();
            return status(L"route-changed");
        }
        if (r.ValidLifetime <= lifetime / 2) {
            r.ValidLifetime = r.PreferredLifetime = lifetime;
            auto e = SetIpForwardEntry2(&r);
            if (e) { clearMobile(); return status(L"route-error", e); }
        }
    }
    auto e = startBridge(l.luid);
    if (e == ERROR_RETRY) return;
    if (e) return status(L"bridge-error", e);
    status(selectsLink(l,useDirectCounters) ? L"mobile" : L"starting");
}

DWORD localDay() {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    return DWORD(now.wYear) * 10000 + DWORD(now.wMonth) * 100 + now.wDay;
}

void saveTraffic() {
    if (!parameters) return;
    const DWORD mb = DWORD(trafficBytes >> 20);
    RegSetValueExW(parameters, L"TrafficMB", 0, REG_DWORD, (BYTE*)&mb, sizeof(mb));
    RegSetValueExW(parameters, L"TrafficBytes", 0, REG_QWORD, (BYTE*)&trafficBytes, sizeof(trafficBytes));
    RegSetValueExW(parameters, L"TrafficDay", 0, REG_DWORD, (BYTE*)&trafficDay, sizeof(trafficDay));
}

void loadTraffic() {
    DWORD size = sizeof(trafficBytes), type = 0;
    if (RegQueryValueExW(parameters, L"TrafficBytes", nullptr, &type, (BYTE*)&trafficBytes, &size) ||
        type != REG_QWORD || size != sizeof(trafficBytes)) trafficBytes = 0;
    size = sizeof(trafficDay);
    type = 0;
    if (RegQueryValueExW(parameters, L"TrafficDay", nullptr, &type, (BYTE*)&trafficDay, &size) ||
        type != REG_DWORD || size != sizeof(trafficDay)) trafficDay = 0;
    const DWORD today = localDay();
    if (trafficDay != today) { trafficDay = today; trafficBytes = 0; }
    trafficAt = GetTickCount64();
    saveTraffic();
}

// Mihomo can bind directly to Wi-Fi Direct, skipping the bridge. Count
// only one layer during fallback, never the aggregate of both. Direct
// counters include control traffic and are not carrier billing counters.
void trackTraffic() {
    if (!parameters) return;
    const DWORD today = localDay();
    if (today != trafficDay) {
        trafficDay = today;
        trafficBytes = 0;
        trafficIn = trafficOut = 0;
        trafficLuid.Value = 0;
    }
    NET_LUID luid{};
    if (fallback && useDirectCounters) luid = mobile.InterfaceLuid;
    else if (ConvertInterfaceGuidToLuid(&adapterGuid, &luid)) return;
    MIB_IF_ROW2 row{};
    row.InterfaceLuid = luid;
    if (ConvertInterfaceLuidToIndex(&luid, &row.InterfaceIndex) || GetIfEntry2(&row) != NO_ERROR) return;
    if (trafficLuid.Value != luid.Value) {
        // A new adapter starts from its current counters.
        trafficLuid = luid;
        trafficIn = row.InOctets;
        trafficOut = row.OutOctets;
        return;
    }
    trafficBytes += row.InOctets >= trafficIn ? row.InOctets - trafficIn : row.InOctets;
    trafficBytes += row.OutOctets >= trafficOut ? row.OutOctets - trafficOut : row.OutOctets;
    trafficIn = row.InOctets;
    trafficOut = row.OutOctets;
    if (GetTickCount64() - trafficAt >= 5000) {
        trafficAt = GetTickCount64();
        saveTraffic();
    }
}

void tick() {
    trackTraffic();
    // The control center reads this to decide whether a network-loss event
    // should start the phone link. Missing or stale values default to "up".
    static ULONGLONG defaultAt = 0;
    static DWORD lastDefault = 0xFFFFFFFF;
    if (GetTickCount64() - defaultAt >= 2000) {
        defaultAt = GetTickCount64();
        const DWORD available = otherDefault() ? 1 : 0;
        if (available != lastDefault) {
            lastDefault = available;
            RegSetValueExW(parameters, L"OtherDefault", 0, REG_DWORD, (BYTE*)&available, sizeof(available));
        }
    }
    bool testing = false;
    Link l;
    bool ready = panelReady(&testing);
    if (!ready || !getLink(l)) {
        attempted = false;
        auto e = clearMobile();
        release(ready ? L"peer-unavailable" : L"idle");
        if (e) status(L"cleanup-error", e);
        return;
    }
    if (!testing) {
        attempted = false;
        if (installed) release(L"cleaning");
        if (!installed) tickMobile(l);
        return;
    }
    if (fallback && !otherDefault()) {
        tickMobile(l);
        if (lastState == L"mobile" || lastState == L"starting") status(L"testing");
        return;
    }
    if (fallback && clearMobile()) return status(L"cleanup-error");
    if (installed) {
        auto r = route;
        if (route.InterfaceLuid.Value != l.luid.Value || route.NextHop.Ipv4.sin_addr.s_addr != l.peer ||
            GetIpForwardEntry2(&r) || !sameRoute(r)) release(L"route-changed");
        return;
    }
    // One non-renewable lease per invocation. Never replace a pre-existing host route.
    if (attempted) return;
    attempted = true;
    if (!available()) return status(L"existing-route");
    route = {};
    InitializeIpForwardEntry(&route);
    route.InterfaceLuid = l.luid;
    route.DestinationPrefix.Prefix.Ipv4.sin_family = AF_INET;
    route.DestinationPrefix.Prefix.Ipv4.sin_addr.s_addr = htonl(destination);
    route.DestinationPrefix.PrefixLength = 32;
    route.NextHop.Ipv4.sin_family = AF_INET;
    route.NextHop.Ipv4.sin_addr.s_addr = l.peer;
    route.Metric = metric;
    route.Protocol = MIB_IPPROTO_NETMGMT;
    route.ValidLifetime = route.PreferredLifetime = lifetime;
    route.Immortal = FALSE;
    DWORD e = CreateIpForwardEntry2(&route);
    if (e) return status(L"route-error",e);
    installed = true;
    status(L"testing");
}

void report(DWORD state) {
    SERVICE_STATUS s{};
    s.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    s.dwCurrentState = state;
    if (state == SERVICE_RUNNING) s.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN;
    if (state == SERVICE_STOP_PENDING) s.dwWaitHint = 5000;
    SetServiceStatus(control,&s);
}

void WINAPI request(DWORD code) {
    if (code == SERVICE_CONTROL_STOP || code == SERVICE_CONTROL_SHUTDOWN) {
        report(SERVICE_STOP_PENDING);
        SetEvent(stopEvent);
    }
}

void WINAPI run(DWORD, LPWSTR*) {
    control = RegisterServiceCtrlHandlerW(name,request);
    if (!control) return;
    stopEvent = CreateEventW(nullptr,TRUE,FALSE,nullptr);
    if (!stopEvent || RegCreateKeyExW(HKEY_LOCAL_MACHINE,stateKey,0,nullptr,0,
                                     KEY_READ|KEY_SET_VALUE,nullptr,&parameters,nullptr)) {
        report(SERVICE_STOPPED);
        return;
    }
    report(SERVICE_RUNNING);
    loadTraffic();
    do { tick(); } while (WaitForSingleObject(stopEvent, installed ? 250 : 1000) == WAIT_TIMEOUT);
    trackTraffic();
    saveTraffic();
    clearMobile();
    const DWORD available = 1;
    RegSetValueExW(parameters, L"OtherDefault", 0, REG_DWORD, (BYTE*)&available, sizeof(available));
    release(L"stopped");
    RegCloseKey(parameters);
    CloseHandle(stopEvent);
    report(SERVICE_STOPPED);
}

int configure(bool install) {
    wchar_t path[MAX_PATH]{};
    if (!GetModuleFileNameW(nullptr,path,MAX_PATH) || _wcsicmp(serviceExe,path)) return ERROR_BAD_PATHNAME;
    SC_HANDLE scm = OpenSCManagerW(nullptr,nullptr,SC_MANAGER_CONNECT|SC_MANAGER_CREATE_SERVICE);
    if (!scm) return GetLastError();
    DWORD error = 0;
    const std::wstring quoted = L"\"" + std::wstring(serviceExe) + L"\"";
    if (install) {
        SC_HANDLE svc = CreateServiceW(scm,name,L"通信共享 · 手机网络测试",SERVICE_START|DELETE,
            SERVICE_WIN32_OWN_PROCESS,SERVICE_AUTO_START,SERVICE_ERROR_NORMAL,quoted.c_str(),
            nullptr,nullptr,L"Tcpip\0",nullptr,nullptr);
        if (!svc) error = GetLastError();
        else {
            if (!StartServiceW(svc,0,nullptr)) { error = GetLastError(); DeleteService(svc); }
            CloseServiceHandle(svc);
        }
    } else {
        SC_HANDLE svc = OpenServiceW(scm,name,SERVICE_STOP|SERVICE_QUERY_STATUS|SERVICE_QUERY_CONFIG|DELETE);
        if (!svc) {
            error = GetLastError();
            if (error == ERROR_SERVICE_DOES_NOT_EXIST) error = 0;
        } else {
            BYTE buf[8192];
            auto cfg = reinterpret_cast<QUERY_SERVICE_CONFIGW*>(buf);
            DWORD bytes;
            SERVICE_STATUS s{};
            if (!QueryServiceConfigW(svc,cfg,sizeof(buf),&bytes) || quoted != cfg->lpBinaryPathName)
                error = ERROR_INVALID_DATA;
            else {
                ControlService(svc,SERVICE_CONTROL_STOP,&s);
                for (int i=0; i < 80; ++i) {
                    if (QueryServiceStatus(svc,&s) && s.dwCurrentState == SERVICE_STOPPED) break;
                    Sleep(100);
                }
                if (s.dwCurrentState != SERVICE_STOPPED) error = ERROR_TIMEOUT;
                else if (!DeleteService(svc)) error = GetLastError();
            }
            CloseServiceHandle(svc);
        }
    }
    CloseServiceHandle(scm);
    return error;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc == 2 && !wcscmp(argv[1],L"--inspect")) {
        Link l;
        bool link = getLink(l);
        NET_LUID luid{};
        MIB_IF_ROW2 row{};
        bool viaTunnel = false;
        bool chosen = link && selectsLink(l,viaTunnel);
        bool adapter = viaTunnel || !ConvertInterfaceGuidToLuid(&adapterGuid,&luid);
        if (viaTunnel) luid = l.luid;
        if (adapter) {
            row.InterfaceLuid = luid;
            adapter = !ConvertInterfaceLuidToIndex(&luid,&row.InterfaceIndex) && GetIfEntry2(&row) == NO_ERROR;
        }
        printf("ready=%d link=%d dns=%d other_default=%d selected=%d traffic_in=%llu traffic_out=%llu via_mihomo=%d\n",
            panelReady(),link,l.hasDns,otherDefault(&l),chosen,
            adapter ? row.InOctets : 0ULL, adapter ? row.OutOctets : 0ULL,viaTunnel);
        return 0;
    }
    if (argc == 2 && !wcscmp(argv[1],L"--install")) return configure(true);
    if (argc == 2 && !wcscmp(argv[1],L"--remove")) return configure(false);
    if (argc != 1) return ERROR_INVALID_PARAMETER;
    SERVICE_TABLE_ENTRYW table[] = {{const_cast<LPWSTR>(name),run},{nullptr,nullptr}};
    return StartServiceCtrlDispatcherW(table) ? 0 : GetLastError();
}
