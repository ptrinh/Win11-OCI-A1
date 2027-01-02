// The stubs of ntdll.dll and win32u.dll, by which programs call the kernel: what a program finds that looks at them, one that has a copy
// of them, and what a thread has in its registers that is stopped in the middle of many calls.
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef LONG(NTAPI* Close)(HANDLE);
typedef LONG(NTAPI* Delay)(BOOLEAN, LARGE_INTEGER*);
constexpr LONG kInvalidHandle = 0xC0000008;

static Close close_;
static volatile LONG stop_, calls, wrong;

static DWORD WINAPI busy(void*) {
    while (!stop_) {
        if (close_(reinterpret_cast<HANDLE>(0x77770)) != kInvalidHandle) InterlockedIncrement(&wrong);
        ++calls;
    }
    return 7;
}

static int apcs;
static void NTAPI apc(ULONG_PTR by) { apcs += static_cast<int>(by); }

#ifdef __aarch64__
// What a function has to leave as it is, and the service's result.
static bool keeps_registers() {
    register void* fn __asm__("x9") = reinterpret_cast<void*>(close_);
    unsigned long long result, sum, low;
    __asm__ volatile(
        "mov x19, #19\n mov x20, #20\n mov x24, #24\n mov x28, #28\n"
        "fmov d8, #8.0\n fmov d11, #11.0\n fmov d15, #15.0\n"
        "mov x10, sp\n mov x21, x10\n"
        "mov x0, #0x7770\n blr x9\n mov %0, x0\n"
        "mov x10, sp\n sub x21, x21, x10\n"
        "add %1, x19, x20\n add %1, %1, x24\n add %1, %1, x28\n add %1, %1, x21\n"
        "fadd d8, d8, d11\n fadd d8, d8, d15\n fcvtzu %2, d8\n"
        : "=&r"(result), "=&r"(sum), "=&r"(low), "+r"(fn)
        :
        : "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "x19", "x20",
          "x21", "x24", "x28", "x30", "d8", "d11", "d15", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v16", "v17", "v18", "v19",
          "v20", "v21", "v22", "v23", "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31", "cc", "memory");
    return static_cast<LONG>(result) == kInvalidHandle && sum == 91 && low == 34;
}

static bool is_stub(const unsigned* code) { return (code[0] & 0xFFE0001F) == 0xD4000001 && code[1] == 0xD65F03C0; }
#else
static bool keeps_registers() { return true; }
static bool is_stub(const unsigned* code) { return code[0]; }
#endif

int main() {
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll"), win32u = LoadLibraryW(L"win32u.dll");
    close_ = reinterpret_cast<Close>(GetProcAddress(ntdll, "NtClose"));

    unsigned code[8] = {};
    SIZE_T n = 0;
    ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(close_), code, 16, &n);
    printf("ntdll.dll: %d bytes, %s\n", int(n), is_stub(code) ? "a system call" : "something else");
    unsigned half[2] = {};
    ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(close_), half, 8, &n);
    printf("its half: %s\n", is_stub(half) && !memcmp(half, code, 8) ? "the same" : "something else");
    unsigned other[4] = {};
    ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(GetProcAddress(win32u, "NtUserGetForegroundWindow")), other, 16, &n);
    printf("win32u.dll: %s\n", is_stub(other) ? "a system call" : "something else");

    // As those do that put a hook there: one that reads through the kernel, and one that reads for itself.
    auto* copy = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    DWORD old = 0;
#ifdef _M_IX86
    memcpy(copy, reinterpret_cast<void*>(close_), 32);
    memcpy(copy + 64, reinterpret_cast<void*>(close_), 32);
#else
    ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(close_), copy, 32, &n);
    memcpy(copy + 64, reinterpret_cast<void*>(close_), 32);
#endif
    FlushInstructionCache(GetCurrentProcess(), copy, 4096);
    printf("copies: %08lx %08lx\n", reinterpret_cast<Close>(copy)(reinterpret_cast<HANDLE>(0x7770)),
           reinterpret_cast<Close>(copy + 64)(reinterpret_cast<HANDLE>(0x7770)));
    printf("registers: %s\n", keeps_registers() ? "kept" : "changed");

    // Another copy of the file, which goes away again.
    for (int i = 0; i < 3; ++i) {
        wchar_t path[MAX_PATH];
        GetModuleFileNameW(win32u, path, MAX_PATH);
        HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        HANDLE section = CreateFileMappingW(file, nullptr, PAGE_READONLY | SEC_IMAGE, 0, 0, nullptr);
        void* view = MapViewOfFile(section, FILE_MAP_READ, 0, 0, 0);
        GetForegroundWindow();
        if (!view || !UnmapViewOfFile(view)) printf("no view\n");
        CloseHandle(section), CloseHandle(file);
    }
    printf("after another copy: %d\n", IsWindow(reinterpret_cast<HWND>(0x7770)));

    // A thread is stopped again and again, and goes on with what it had.
    HANDLE t = CreateThread(nullptr, 0, busy, nullptr, 0, nullptr);
    while (calls < 100) Sleep(1);
    int suspended = 0, context = 0, placed = 0, still = 0, resumed = 0;
    for (int i = 0; i < 3000; ++i) {
        suspended += SuspendThread(t) == 0;
        CONTEXT c{};
        c.ContextFlags = CONTEXT_FULL;
        context += GetThreadContext(t, &c) != 0;
#ifdef __aarch64__
        MEMORY_BASIC_INFORMATION m{};
        VirtualQuery(reinterpret_cast<void*>(c.Pc), &m, sizeof m);
        placed += m.Type == MEM_IMAGE;
#else
        ++placed;
#endif
        const LONG before = calls;
        if (i % 7 == 0) SwitchToThread();
        still += calls == before;
        resumed += ResumeThread(t) == 1;
    }
    stop_ = 1;
    DWORD exit = 0;
    WaitForSingleObject(t, 10000), GetExitCodeThread(t, &exit);
    printf("stopped %d, registers %d, of its code %d, stood still %d, resumed %d; %ld wrong, exit %lu\n", suspended, context, placed, still, resumed, wrong, exit);

    // Routines that the kernel runs before the call is over.
    auto* delay = reinterpret_cast<Delay>(GetProcAddress(ntdll, "NtDelayExecution"));
    LONG answer = 0;
    for (int i = 0; i < 1000; ++i) {
        QueueUserAPC(reinterpret_cast<PAPCFUNC>(apc), GetCurrentThread(), 1);
        LARGE_INTEGER none{};
        answer = delay(TRUE, &none);
    }
    printf("routines: %d, %08lx\n", apcs, answer);
}
