// A container that may use a processor and a half and 1 GB: Windows has two processors and that memory, whichever way a
// program asks, and a thread is never on a processor with a number that Windows does not have.
#include <windows.h>
#include <stdio.h>

static volatile LONG g_beyond;

static DWORD WINAPI where(void* count) {
    const DWORD n = static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(count));
    for (DWORD end = GetTickCount() + 200; GetTickCount() < end;) {
        PROCESSOR_NUMBER number = {};
        GetCurrentProcessorNumberEx(&number);
        if (GetCurrentProcessorNumber() >= n || number.Number >= n || number.Group) InterlockedIncrement(&g_beyond);
        SwitchToThread();
    }
    return 0;
}

int main() {
    SYSTEM_INFO si = {};
    GetSystemInfo(&si);
    printf("processors: %lu, mask %llx\n", si.dwNumberOfProcessors, static_cast<unsigned long long>(si.dwActiveProcessorMask));
    printf("in all groups: %lu of %lu\n", GetActiveProcessorCount(ALL_PROCESSOR_GROUPS), GetMaximumProcessorCount(ALL_PROCESSOR_GROUPS));
    DWORD_PTR process = 0, system = 0;
    GetProcessAffinityMask(GetCurrentProcess(), &process, &system);
    printf("affinity: %llx of %llx\n", static_cast<unsigned long long>(process), static_cast<unsigned long long>(system));

    DWORD len = 0;
    GetLogicalProcessorInformationEx(RelationGroup, nullptr, &len);
    char buffer[256] = {};
    auto* group = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer);
    if (len <= sizeof buffer && GetLogicalProcessorInformationEx(RelationGroup, group, &len))
        printf("group: %u processors, mask %llx\n", group->Group.GroupInfo[0].ActiveProcessorCount,
               static_cast<unsigned long long>(group->Group.GroupInfo[0].ActiveProcessorMask));
    else printf("group: unknown\n");

    HANDLE threads[8];
    for (HANDLE& t : threads) t = CreateThread(nullptr, 0, where, reinterpret_cast<void*>(static_cast<ULONG_PTR>(si.dwNumberOfProcessors)), 0, nullptr);
    WaitForMultipleObjects(8, threads, TRUE, 10000);
    printf("threads on a processor beyond them: %s\n", g_beyond ? "some" : "none");

    MEMORYSTATUSEX m = {sizeof m};
    GlobalMemoryStatusEx(&m);
    ULONGLONG installed = 0;
    GetPhysicallyInstalledSystemMemory(&installed);
    printf("memory: %llu MB, %s\n", m.ullTotalPhys >> 20, m.ullAvailPhys <= m.ullTotalPhys ? "no more of it free" : "MORE OF IT FREE");
    printf("free: %s\n", m.ullAvailPhys <= (768ull << 20) ? "what the container has left" : "MORE THAN THE CONTAINER HAS LEFT");
    return 0;
}
