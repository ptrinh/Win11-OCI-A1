// The screen is turned and the taskbar comes under the resting pointer: no tip comes before the pointer moves. Waits for the desktop.
#include <windows.h>
#include <cstdio>

template <typename F> static bool wait(int ms, F so) {
    for (const ULONGLONG until = GetTickCount64() + ms; !so() && GetTickCount64() < until;) Sleep(10);
    return so();
}

static HWND bar() { return FindWindowW(L"Shell_TrayWnd", nullptr); }

static RECT place() {
    RECT r{};
    GetWindowRect(bar(), &r);
    return r;
}

static bool desktop() {
    HWND view = FindWindowExW(FindWindowW(L"Progman", nullptr), nullptr, L"SHELLDLL_DefView", nullptr);
    return FindWindowExW(view, nullptr, L"SysListView32", nullptr) && bar();
}

static void to_bar(int x) { SetCursorPos(x, place().top + 20); }

static void click() {
    mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
    mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
    Sleep(500);
}

static void turn() {
    const bool wide = place().right == 1280;
    FILE *f = fopen("C:\\t\\bartip.in", "ab");
    if (!f) return void(printf("no file\n"));
    fputs(wide ? "z 800 1280\n" : "z 1280 800\n", f);
    fclose(f);
    if (!wait(20000, [&] { return (place().right == 1280) != wide; })) printf("the taskbar did not hear of it\n");
    Sleep(500);
}

static void tip(const char *when) {
    printf("%s, a tip comes: %d\n", when, wait(3000, [] { return IsWindowVisible(FindWindowW(L"PntTip", nullptr)); }));
}

int main() {
    SetProcessDPIAware();
    if (!wait(60000, desktop)) return printf("no desktop\n"), 1;
    Sleep(3000);
    turn();
    SetCursorPos(20, 1000);  // on the desktop: the pointer is at the bottom of the shorter screen then, on Start
    click();
    turn();
    tip("turned once");
    to_bar(20);
    click();
    turn();
    turn();
    tip("turned and back");
    to_bar(70);
    tip("on the next button");
    turn();
    to_bar(20);
    click();
    mouse_event(MOUSEEVENTF_MOVE, 0, -500, 0, 0);
    mouse_event(MOUSEEVENTF_MOVE, 0, 500, 0, 0);
    tip("moved away and back");
    turn();  // the pointer stays on Start
    tip("turned with the tip open");
}
