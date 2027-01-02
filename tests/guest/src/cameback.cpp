// A window of another thread comes to the front while the first thread is busy, as with a program that shows a picture while it loads. The
// first one takes the front back before it looks at its messages. What it hears last has to be that it is active: games wait otherwise.
#include <windows.h>

#include <cstdio>

static HWND g_main, g_other;
static int g_last = -1;

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (h == g_main && m == WM_ACTIVATE) g_last = LOWORD(wp) != WA_INACTIVE;
    return DefWindowProcW(h, m, wp, lp);
}

static void pump(DWORD ms) {
    MSG m;
    for (ULONGLONG end = GetTickCount64() + ms; GetTickCount64() < end; Sleep(5))
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
}

static DWORD WINAPI other(void *shown) {
    g_other = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"cameback", L"", WS_POPUP, 100, 100, 200, 200, nullptr, nullptr, nullptr, nullptr);
    ShowWindow(g_other, SW_SHOW);
    SetForegroundWindow(g_other);
    SetEvent(shown);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) DispatchMessageW(&m);
    return 0;
}

static void say(const char *when) {
    HWND f = GetForegroundWindow();
    printf("%s: %s in front, the window heard last that it is %s, its thread says %s\n", when, f == g_main ? "the window" : f == g_other ? "the other" : "none",
           g_last ? "active" : "not active", GetActiveWindow() == g_main ? "active" : "not active");
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    WNDCLASSW c = {};
    c.lpfnWndProc = proc;
    c.lpszClassName = L"cameback";
    RegisterClassW(&c);
    g_main = CreateWindowW(L"cameback", L"", WS_POPUP | WS_VISIBLE, 0, 0, 400, 300, nullptr, nullptr, nullptr, nullptr);
    SetForegroundWindow(g_main);
    pump(300);
    say("first");
    HANDLE shown = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    CreateThread(nullptr, 0, other, shown, 0, nullptr);
    WaitForSingleObject(shown, 10000);  // without a look at the messages
    SetForegroundWindow(g_main);
    pump(300);
    say("came back");
    SetForegroundWindow(g_other);
    pump(300);
    say("left");
    SetForegroundWindow(g_main);
    pump(300);
    say("again");
    ExitProcess(0);
}
