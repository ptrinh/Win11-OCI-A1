// Private writable PE32 image data is copy-on-write until it is first copied.
#include <windows.h>
#include <cstdio>
#include <cstring>

alignas(4096) static volatile unsigned char data[4 * 4096] __attribute__((section(".pntcow"))) = {17};

static bool page(const void* address, DWORD protection) {
    MEMORY_BASIC_INFORMATION m{};
    return VirtualQuery(address, &m, sizeof m) && m.Type == MEM_IMAGE && m.State == MEM_COMMIT && m.Protect == protection;
}

static bool freeze(void* address, DWORD expected) {
    DWORD old = 0, restored = 0;
    return VirtualProtect(address, 4096, PAGE_READONLY, &old) && old == expected &&
           page(address, PAGE_READONLY) && VirtualProtect(address, 4096, old, &restored) &&
           restored == PAGE_READONLY && page(address, expected);
}

int main(int argc, char** argv) {
    auto* p = const_cast<unsigned char*>(data);
    if (sizeof(void*) != 4) return 1;
    if (argc == 2 && !std::strcmp(argv[1], "child"))
        return data[0] == 17 && data[3 * 4096] == 91 && page(p + 3 * 4096, PAGE_READWRITE) ? 0 : 2;

    if (!page(p, PAGE_WRITECOPY) || !freeze(p, PAGE_WRITECOPY)) return 3;
    data[0] = 37;
    if (!page(p, PAGE_READWRITE) || !page(p + 4096, PAGE_WRITECOPY) ||
        !freeze(p, PAGE_READWRITE)) return 4;
    DWORD old = 0;
    if (!VirtualProtect(p, 2 * 4096, PAGE_WRITECOPY, &old) || old != PAGE_READWRITE ||
        !page(p, PAGE_READWRITE) || !page(p + 4096, PAGE_WRITECOPY)) return 5;
    if (!VirtualProtect(p + 4096, 4096, PAGE_READWRITE, &old) || old != PAGE_WRITECOPY ||
        !page(p + 4096, PAGE_WRITECOPY)) return 12;
    data[4096] = data[4096];  // a same-value write must also make the page private
    if (!page(p + 4096, PAGE_READWRITE)) return 6;

    char name[64];
    std::sprintf(name, "imagecow-%lu.tmp", GetCurrentProcessId());
    HANDLE f = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (f == INVALID_HANDLE_VALUE) return 7;
    DWORD n = 0;
    const unsigned char ch = 73;
    bool io = WriteFile(f, &ch, 1, &n, nullptr) && n == 1;
    SetFilePointer(f, 0, nullptr, FILE_BEGIN);
    io = io && page(p + 8192, PAGE_WRITECOPY) && ReadFile(f, p + 8192, 1, &n, nullptr) &&
         n == 1 && data[8192] == ch && page(p + 8192, PAGE_READWRITE);
    CloseHandle(f);
    if (!io) return 8;

    char exe[MAX_PATH], cmd[MAX_PATH + 16];
    if (!GetModuleFileNameA(nullptr, exe, MAX_PATH)) return 9;
    std::snprintf(cmd, sizeof cmd, "\"%s\" child", exe);
    STARTUPINFOA si{}; si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessA(nullptr, cmd, nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi)) return 10;
    // This PE32 executable uses the same image address in its child. Check
    // that before writing so that the test cannot write to an unrelated page.
    unsigned char initial = 255, value = 91;
    SIZE_T bytes = 0;
    MEMORY_BASIC_INFORMATION m{};
    bool ok = ReadProcessMemory(pi.hProcess, p + 3 * 4096, &initial, 1, &bytes) && bytes == 1 && initial == 0 &&
              VirtualQueryEx(pi.hProcess, p + 3 * 4096, &m, sizeof m) && m.Type == MEM_IMAGE && m.Protect == PAGE_WRITECOPY &&
              m.AllocationBase == GetModuleHandleA(nullptr);
    bytes = 0;
    if (ok) ok = WriteProcessMemory(pi.hProcess, p + 3 * 4096, &value, 1, &bytes) && bytes == 1;
    if (!ok) TerminateProcess(pi.hProcess, 1);
    else ResumeThread(pi.hThread);
    DWORD exit = 99;
    ok = WaitForSingleObject(pi.hProcess, 15000) == WAIT_OBJECT_0 && GetExitCodeProcess(pi.hProcess, &exit) && exit == 0 && ok;
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    if (!ok || data[0] != 37 || data[3 * 4096] != 0) return 11;
    puts("image data: copy-on-write, protection changes, file and remote writes ok");
    return 0;
}
