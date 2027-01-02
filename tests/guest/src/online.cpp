// Windows' Network List Manager finds out that the phone is on the internet. BITS, and with it the setup of Office and the updates of
// Edge, does not even try before, and many programs ask it whether they are online.
#include <initguid.h>
#include <windows.h>
#include <netlistmgr.h>

#include <cstdio>

int main() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    INetworkListManager* m = nullptr;
    HRESULT r = CoCreateInstance(CLSID_NetworkListManager, nullptr, CLSCTX_ALL, IID_INetworkListManager, reinterpret_cast<void**>(&m));
    printf("the list: %lx\n", r);
    if (!m) return 1;
    VARIANT_BOOL net = 0, world = 0;
    for (int i = 0; i < 90 && !world; ++i) {
        if (i) Sleep(500);
        m->IsConnected(&net), m->IsConnectedToInternet(&world);
    }
    NLM_CONNECTIVITY c{};
    m->GetConnectivity(&c);
    printf("connected: %d, to the internet: %d, by IPv4 or IPv6: %d\n", net != 0, world != 0, (c & (NLM_CONNECTIVITY_IPV4_INTERNET | NLM_CONNECTIVITY_IPV6_INTERNET)) != 0);
}
