// A full table refuses the one request: a program that makes menus and cursors without end is told so and goes on, others do not notice,
// and when it gives them back there is room again. And more than 64 programs run at once.
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static HANDLE start(const char* what) {
    char name[MAX_PATH], line[MAX_PATH + 32];
    GetModuleFileNameA(nullptr, name, sizeof name);
    snprintf(line, sizeof line, "\"%s\" %s", name, what);
    STARTUPINFOA si{sizeof si};
    PROCESS_INFORMATION p;
    if (!CreateProcessA(nullptr, line, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &p)) return nullptr;
    CloseHandle(p.hThread);
    return p.hProcess;
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    HANDLE go = CreateEventA(nullptr, TRUE, FALSE, "fulltables.go");
    if (argc > 1 && !strcmp(argv[1], "waits")) return WaitForSingleObject(go, 60000) == WAIT_OBJECT_0 ? 7 : 1;
    if (argc > 1) {  // another program, while the first has all it can have
        HMENU m = CreateMenu();
        printf("another program: %s\n", m ? "has a menu" : "has none");
        return 0;
    }

    static HMENU menus[20000];
    int n = 0;
    while (n < 20000) {
        SetLastError(0);
        if (!(menus[n] = CreateMenu())) break;
        ++n;
    }
    printf("menus: %s, error %lu\n", n > 9000 && n <= 10000 ? "nearly 10000" : n < 20000 ? "another number" : "no end", GetLastError());
    BYTE bits[128] = {};
    SetLastError(0);
    HCURSOR c = CreateCursor(nullptr, 0, 0, 32, 32, bits, bits);
    printf("a cursor: %d\n", c != nullptr);
    SetLastError(0);
    HWND w = CreateWindowExA(0, "STATIC", "", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr);
    printf("a window: %d, error %lu\n", w != nullptr, GetLastError());
    HANDLE p = start("menu");
    WaitForSingleObject(p, 30000);
    for (int i = 0; i < n; ++i) DestroyMenu(menus[i]);
    w = CreateWindowExA(0, "STATIC", "", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr);
    printf("after giving them back, a window: %d\n", w != nullptr);

    HANDLE all[70];
    int started = 0, right = 0;
    for (HANDLE& h : all) started += (h = start("waits")) != nullptr;
    SetEvent(go);
    for (HANDLE h : all) {
        DWORD code = 0;
        WaitForSingleObject(h, 60000);
        GetExitCodeProcess(h, &code);
        right += code == 7;
    }
    printf("programs at once: %d started, %d were told\n", started, right);
    return 0;
}
