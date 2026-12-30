#define wmain serviceMainForTest
#include "RouteService.cpp"
#undef wmain
#include <cassert>
int main() {
    MIB_IF_ROW2 m{};
    assert(ConvertInterfaceAliasToLuid(L"Mihomo",&m.InterfaceLuid)==NO_ERROR);
    assert(GetIfEntry2(&m)==NO_ERROR);
    printf("Virtual type %lu, hardware %d, Meta Tunnel matched %d\n",m.Type, int(m.InterfaceAndOperStatusFlags.HardwareInterface),isMihomo(m));
    if (!isMihomo(m)) return 2;
    auto alt=m;
    wcscpy_s(alt.Alias,L"Another tunnel");
    assert(!isMihomo(alt));
    alt=m;wcscpy_s(alt.Description,L"Other VPN");assert(!isMihomo(alt));
    alt=m;alt.InterfaceAndOperStatusFlags.HardwareInterface=1;assert(!isMihomo(alt));
    alt=m;alt.Type=IF_TYPE_IEEE80211;assert(!isMihomo(alt));
    MIB_IF_ROW2 w{};
    assert(ConvertInterfaceAliasToLuid(L"WLAN",&w.InterfaceLuid)==NO_ERROR);
    assert(GetIfEntry2(&w)==NO_ERROR && !isMihomo(w));
    assert(otherDefault());
    bool t = true;
    Link dummy{};
    dummy.luid = w.InterfaceLuid;
    dummy.peer = htonl(0xc0000201);
    assert(!selectsLink(dummy,t) && !t);
    puts("Real WLAN preserved. Adapter checks passed.");
    return 0;
}
