// What a program's file has behind the size of a section, up to the end of the page, is in memory as well, and zeros follow it.
// The program makes a copy of itself whose section `.tail` says to be 16 bytes long, and starts it.
#include <windows.h>
#include <cstdio>
#include <cstring>

__attribute__((section(".tail"), used)) static volatile char tail[0x700] = {'s', 't', 'a', 'r', 't'};

int main(int argc, char** argv) {
    // The end of the 0x700 bytes is written into the file below.
    if (argc > 1) {
        printf("within the size: %.5s\n", const_cast<char*>(tail));
        printf("behind it: %.6s\n", const_cast<char*>(tail) + 0x600);
        int others = 0;
        for (int i = 0x800; i < 0x1000; ++i) others += const_cast<char*>(tail)[i] != 0;
        printf("behind the file's part: %d bytes that are not zero\n", others);
        return 0;
    }
    static char file[1 << 20];
    char self[MAX_PATH], copy[MAX_PATH], line[MAX_PATH + 8];
    GetModuleFileNameA(nullptr, self, MAX_PATH);
    GetTempPathA(MAX_PATH, copy);
    strcat(copy, "tail.exe");
    HANDLE f = CreateFileA(self, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    DWORD size = 0, done = 0;
    ReadFile(f, file, sizeof file, &size, nullptr);
    CloseHandle(f);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(file + reinterpret_cast<IMAGE_DOS_HEADER*>(file)->e_lfanew);
    auto* s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i)
        if (!memcmp(s[i].Name, ".tail", 6)) {
            printf("in the file: %lx bytes\n", s[i].SizeOfRawData);
            memcpy(file + s[i].PointerToRawData + 0x600, "behind", 6);
            s[i].Misc.VirtualSize = 16;
        }
    f = CreateFileA(copy, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    WriteFile(f, file, size, &done, nullptr);
    CloseHandle(f);
    sprintf(line, "\"%s\" 1", copy);
    fflush(stdout);
    STARTUPINFOA si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessA(nullptr, line, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return printf("not started: %lu\n", GetLastError());
    WaitForSingleObject(pi.hProcess, 20000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    DeleteFileA(copy);
}
