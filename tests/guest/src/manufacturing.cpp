// The native query reports an empty profile on an ordinary, non-manufacturing Windows installation.
// It is a read-only query: this test never changes the manufacturing mode or any policy.
#include <windows.h>
#include <winternl.h>
#include <cstdio>
#include <cstring>

using Query = NTSTATUS(NTAPI*)(ULONG, void*, ULONG, ULONG*);
using QueryEx = NTSTATUS(NTAPI*)(ULONG, void*, ULONG, void*, ULONG, ULONG*);
static const ULONG kClass = 0x9D;
static const ULONG kSize = sizeof(void*) == 8 ? 24 : 12;
static const ULONG kSentinel = 0xA5A5A5A5;
static const ULONG kMismatch = 0xC0000004, kAccess = 0xC0000005, kMisaligned = 0x80000002;
static unsigned fails = 0;

static void check(const char* name, bool ok) {
    printf("%s: %d\n", name, ok);
    if (!ok) ++fails;
}

static bool all(const BYTE* p, size_t n, BYTE v) {
    for (size_t i = 0; i < n; ++i) if (p[i] != v) return false;
    return true;
}

int main() {
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    auto query = reinterpret_cast<Query>(GetProcAddress(ntdll, "NtQuerySystemInformation"));
    auto query_ex = reinterpret_cast<QueryEx>(GetProcAddress(ntdll, "NtQuerySystemInformationEx"));
    if (!query || !query_ex) return 1;
    alignas(8) BYTE buffer[64];
    ULONG returned = kSentinel;
    bool sizing = true, data = true;
    const ULONG lengths[] = {0, 1, 8, kSize - 1, kSize, kSize + 1, 40};
    for (ULONG n : lengths) {
        memset(buffer, 0xA5, sizeof buffer);
        returned = kSentinel;
        ULONG result = query(kClass, buffer, n, &returned);
        const bool fits = n >= kSize;
        sizing &= returned == kSize && result == (fits ? 0u : kMismatch);
        data &= all(buffer, kSize, fits ? 0 : 0xA5) &&
                all(buffer + kSize, sizeof buffer - kSize, 0xA5);
    }
    check("manufacturing size", sizing);
    check("empty profile and untouched tail", data);
    returned = kSentinel;
    check("zero length with no buffer", ULONG(query(kClass, nullptr, 0, &returned)) == kMismatch && returned == kSize);
    memset(buffer, 0xA5, sizeof buffer);
    check("optional return length", query(kClass, buffer, kSize, nullptr) == 0 && all(buffer, kSize, 0));

    // PocketNT, like Windows, runs the 64-bit syscall under the normal WOW64 thunk. The thunk's
    // own probing and aliasing are a separate ABI; run the invalid-pointer cases only natively.
#ifndef _WIN64
    return fails != 0;
#else
    memset(buffer, 0xA5, sizeof buffer);
    returned = kSentinel;
    check("four byte alignment", query(kClass, buffer + 4, kSize, &returned) == 0 &&
          returned == kSize && all(buffer, 4, 0xA5) && all(buffer + 4, kSize, 0));
    memset(buffer, 0xA5, sizeof buffer);
    returned = kSentinel;
    check("misaligned short output", ULONG(query(kClass, buffer + 1, 1, &returned)) == kMisaligned &&
          returned == kSentinel && all(buffer, sizeof buffer, 0xA5));
    returned = kSentinel;
    check("null short and full output", ULONG(query(kClass, nullptr, 1, &returned)) == kAccess &&
          ULONG(query(kClass, nullptr, kSize, &returned)) == kAccess && returned == kSentinel);

    memset(buffer, 0xA5, sizeof buffer);
    check("invalid length output", ULONG(query(kClass, buffer, kSize, reinterpret_cast<ULONG*>(1))) == kAccess &&
          all(buffer, sizeof buffer, 0xA5));
    memset(buffer, 0xA5, sizeof buffer);
    returned = kSentinel;
    ULONG result = query(kClass, buffer, kSize, reinterpret_cast<ULONG*>(buffer + kSize + 1));
    memcpy(&returned, buffer + kSize + 1, sizeof returned);
    check("unaligned return length", result == 0 && returned == kSize && all(buffer, kSize, 0));
    memset(buffer, 0xA5, sizeof buffer);
    result = query(kClass, buffer, kSize, reinterpret_cast<ULONG*>(buffer));
    memcpy(&returned, buffer, sizeof returned);
    check("aliased return length", result == 0 && returned == kSize && all(buffer + sizeof returned, kSize - sizeof returned, 0));

    // An inaccessible portion of the declared range fails even when the first 24 bytes are writable.
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    BYTE* pages = static_cast<BYTE*>(VirtualAlloc(nullptr, si.dwPageSize * 2, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    bool page_checks = false;
    if (pages) {
        BYTE* next = pages + si.dwPageSize;
        DWORD old = 0;
        memset(next - kSize, 0xA5, kSize);
        if (VirtualProtect(next, si.dwPageSize, PAGE_READONLY, &old)) {
            returned = kSentinel;
            page_checks = ULONG(query(kClass, next, 1, &returned)) == kAccess &&
                ULONG(query(kClass, next - kSize, kSize + 1, &returned)) == kAccess &&
                returned == kSentinel && all(next - kSize, kSize, 0xA5) &&
                query(kClass, next - kSize, kSize, &returned) == 0 &&
                returned == kSize && all(next - kSize, kSize, 0);
        }
        VirtualFree(pages, 0, MEM_RELEASE);
    }
    check("full declared output range", page_checks);

    memset(buffer, 0xA5, sizeof buffer);
    returned = kSentinel;
    ULONGLONG input = 0;
    check("extended query is a different entry point",
          ULONG(query_ex(kClass, &input, sizeof input, buffer, kSize, &returned)) == 0xC0000003 &&
          returned == kSentinel && all(buffer, sizeof buffer, 0xA5));
    return fails != 0;
#endif
}
