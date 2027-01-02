// The phone gets another network, or a VPN comes: programs that wait for that hear of it, by the older functions and by those since Windows Vista.
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>

#include <cstdio>

static volatile LONG came[3], went[3];

static void count(int what, MIB_NOTIFICATION_TYPE t) {
    if (t == MibAddInstance) InterlockedIncrement(&came[what]);
    if (t == MibDeleteInstance) InterlockedIncrement(&went[what]);
}
static void WINAPI interfaces(void*, MIB_IPINTERFACE_ROW*, MIB_NOTIFICATION_TYPE t) { count(0, t); }
static void WINAPI addresses(void*, MIB_UNICASTIPADDRESS_ROW*, MIB_NOTIFICATION_TYPE t) { count(1, t); }
static void WINAPI routes(void*, MIB_IPFORWARD_ROW2*, MIB_NOTIFICATION_TYPE t) { count(2, t); }

// What the app says when Android tells it of a change. The number is of the network.
static void say(const char* line) {
    HANDLE f = CreateFileW(L"C:\\t\\net.in", FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, 0, nullptr);
    DWORD n;
    WriteFile(f, line, static_cast<DWORD>(strlen(line)), &n, nullptr);
    CloseHandle(f);
}

// Who is at the other end: Windows tells networks apart by the hardware address of the gateway.
static void gateway() {
    MIB_IPFORWARD_ROW2 way{};
    SOCKADDR_INET to{}, from{};
    to.Ipv4.sin_family = AF_INET, to.Ipv4.sin_addr.s_addr = htonl(0x08080808);
    DWORD r = GetBestRoute2(nullptr, 0, nullptr, &to, 0, &way, &from);
    MIB_UNICASTIPADDRESS_ROW own{};
    own.Address = from, own.InterfaceLuid = way.InterfaceLuid;
    printf("the way out %lu", r);
    r = GetUnicastIpAddressEntry(&own);
    printf(", its own address %lu\n", r);
    // The app tells the kernel of the gateway: here the first address of the network, or the second if the first is our own.
    const ULONG mask = own.OnLinkPrefixLength ? ~0u << (32 - own.OnLinkPrefixLength) : 0, me = ntohl(from.Ipv4.sin_addr.s_addr);
    const ULONG host = (me & mask) + ((me & ~mask) == 1 ? 2 : 1);
    char line[64];
    snprintf(line, sizeof line, "N 3 %lu.%lu.%lu.%lu\n", host >> 24, host >> 16 & 255, host >> 8 & 255, host & 255);
    say(line);
    for (int i = 0; i < 50 && way.NextHop.Ipv4.sin_addr.s_addr != htonl(host); ++i) {
        Sleep(100);
        GetBestRoute2(nullptr, 0, nullptr, &to, 0, &way, &from);
    }
    printf("the gateway is the one told: %d\n", way.NextHop.Ipv4.sin_addr.s_addr == htonl(host));
    MIB_IPNET_ROW2 at{}, again{}, nobody{};
    at.Address.Ipv4.sin_family = AF_INET, at.Address.Ipv4.sin_addr.s_addr = htonl(host), at.InterfaceLuid = way.InterfaceLuid;
    nobody = again = at;
    nobody.Address.Ipv4.sin_addr.s_addr = htonl(host + 1 == me ? host + 2 : host + 1);
    r = ResolveIpNetEntry2(&at, nullptr);
    printf("who is there: %lu, %lu bytes, state %d, a router %d\n", r, at.PhysicalAddressLength, at.State, at.IsRouter);
    r = ResolveIpNetEntry2(&again, nullptr);
    printf("the same again: %lu, %d\n", r, !memcmp(at.PhysicalAddress, again.PhysicalAddress, 6));
    MIB_IPNET_TABLE2* all = nullptr;
    r = GetIpNetTable2(AF_INET, &all);
    int found = 0;
    for (ULONG i = 0; !r && i < all->NumEntries; ++i) found += all->Table[i].Address.Ipv4.sin_addr.s_addr == htonl(host);
    printf("in the table: %lu, %d\n", r, found);
    printf("where nobody is known: %d\n", ResolveIpNetEntry2(&nobody, nullptr) != 0);
}

int main() {
    HANDLE a, b, c, h;
    OVERLAPPED address{}, route{};
    address.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr), route.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    DWORD r = NotifyIpInterfaceChange(AF_UNSPEC, interfaces, nullptr, FALSE, &a);
    printf("interfaces %lu", r);
    r = NotifyUnicastIpAddressChange(AF_UNSPEC, addresses, nullptr, FALSE, &b);
    printf(", addresses %lu", r);
    r = NotifyRouteChange2(AF_UNSPEC, routes, nullptr, FALSE, &c);
    printf(", routes %lu", r);
    r = NotifyAddrChange(&h, &address);
    printf(", the older ones %lu", r);
    r = NotifyRouteChange(&h, &route);
    printf(" %lu\n", r);

    say("N 1\nN 1\n");
    printf("nothing is new: %lu\n", WaitForSingleObject(address.hEvent, 700));
    say("N 2\n");
    HANDLE both[] = {address.hEvent, route.hEvent};
    printf("another network: %lu\n", WaitForMultipleObjects(2, both, TRUE, 10000));
    for (int i = 0; i < 50 && !(came[0] && went[0] && came[1] && went[1] && came[2] && went[2]); ++i) Sleep(100);
    const char* names[] = {"interfaces", "addresses", "routes"};
    for (int i = 0; i < 3; ++i) printf("%s: came %d, went %d\n", names[i], came[i] > 0, went[i] > 0);
    CancelMibChangeNotify2(a), CancelMibChangeNotify2(b), CancelMibChangeNotify2(c);
    gateway();
}
