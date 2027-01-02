// Who takes a request's packet from a completion port owns its OVERLAPPED from then on, also while the call that began the request has not
// returned. Nothing is written there any more: Boost.Asio keeps a pointer in it (NCSOFT PURPLE's updater, 32-bit).
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>

struct Op {
    OVERLAPPED ov;
    volatile LONG taken;
};
static const ULONG_PTR kMine = 0x5EA870;
static HANDLE g_port;
static volatile LONG g_stop;

static DWORD WINAPI takes(void *) {
    while (!g_stop) {
        DWORD n;
        ULONG_PTR key;
        OVERLAPPED *ov = nullptr;
        if (!GetQueuedCompletionStatus(g_port, &n, &key, &ov, 0) && !ov) {
            YieldProcessor();
            continue;
        }
        Op *op = reinterpret_cast<Op *>(ov);
        *reinterpret_cast<volatile ULONG_PTR *>(&op->ov.Internal) = kMine;
        InterlockedExchange(&op->taken, 1);
    }
    return 0;
}

template <typename F>
static void run(const char *what, F begin, HANDLE other_end = nullptr) {
    int lost = 0, failed = 0;
    for (int i = 0; i < 4000; ++i) {
        Op op = {};
        if (!begin(&op.ov)) {
            ++failed;
            continue;
        }
        while (!op.taken) YieldProcessor();
        char b[32];
        DWORD n;
        if (other_end) ReadFile(other_end, b, sizeof b, &n, nullptr);
        lost += *reinterpret_cast<volatile ULONG_PTR *>(&op.ov.Internal) != kMine;
    }
    printf("%s: %d failed, %d written over\n", what, failed, lost);
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
    g_port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 0);
    HANDLE th[3];
    for (HANDLE &t : th) t = CreateThread(nullptr, 0, takes, nullptr, 0, nullptr);

    wchar_t dir[MAX_PATH], name[MAX_PATH];
    GetTempPathW(MAX_PATH, dir);
    GetTempFileNameW(dir, L"own", 0, name);
    HANDLE f = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_OVERLAPPED | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    CreateIoCompletionPort(f, g_port, 0, 0);
    char b[32] = "packet";
    run("WriteFile", [&](OVERLAPPED *o) { return WriteFile(f, b, 32, nullptr, o) || GetLastError() == ERROR_IO_PENDING; });
    run("ReadFile", [&](OVERLAPPED *o) { return ReadFile(f, b, 32, nullptr, o) || GetLastError() == ERROR_IO_PENDING; });
    CloseHandle(f);

    SOCKET s[2];
    for (SOCKET &x : s) {
        x = WSASocketW(AF_INET, SOCK_DGRAM, 0, nullptr, 0, WSA_FLAG_OVERLAPPED);
        sockaddr_in a = {};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bind(x, (sockaddr *)&a, sizeof a);
    }
    sockaddr_in to;
    int len = sizeof to;
    getsockname(s[1], (sockaddr *)&to, &len);
    connect(s[0], (sockaddr *)&to, sizeof to);
    CreateIoCompletionPort((HANDLE)s[0], g_port, 0, 0);
    WSABUF buf = {4, b};
    run("WSASend", [&](OVERLAPPED *o) { return !WSASend(s[0], &buf, 1, nullptr, 0, o, nullptr) || WSAGetLastError() == WSA_IO_PENDING; });

    HANDLE server = CreateNamedPipeW(L"\\\\.\\pipe\\pnt-packetowner", PIPE_ACCESS_DUPLEX, 0, 1, 1 << 20, 1 << 20, 0, nullptr);
    HANDLE client = CreateFileW(L"\\\\.\\pipe\\pnt-packetowner", GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    CreateIoCompletionPort(client, g_port, 0, 0);
    run("WriteFile to a pipe", [&](OVERLAPPED *o) { return WriteFile(client, b, 32, nullptr, o) || GetLastError() == ERROR_IO_PENDING; }, server);
    CloseHandle(client), CloseHandle(server);
    g_stop = 1;
    WaitForMultipleObjects(3, th, TRUE, 5000);
}
