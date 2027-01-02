// Virtual desktops, with the keys that Windows has for them: what is on another one is not seen and comes back as it was, also when its program
// hangs, when it asks for the front, and when the taskbar's program has ended and is started again. Waits for the desktop.
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>

template <typename F> static bool soon(F so, int ms = 5000) {
    MSG m;
    for (const ULONGLONG until = GetTickCount64() + ms; !so() && GetTickCount64() < until; Sleep(10))
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
    return so();
}
static void rest(int ms) { soon([] { return false; }, ms); }
static const char *yes(bool b) { return b ? "yes" : "no"; }

static HWND bar() { return FindWindowW(L"Shell_TrayWnd", nullptr); }
static bool desktop() { return bar() && FindWindowExW(FindWindowW(L"Progman", nullptr), nullptr, L"SHELLDLL_DefView", nullptr); }

static void press(BYTE key) {
    rest(300);
    keybd_event(VK_LWIN, 0, 0, 0);
    keybd_event(VK_CONTROL, 0, 0, 0);
    keybd_event(key, 0, 0, 0);
    keybd_event(key, 0, KEYEVENTF_KEYUP, 0);
    keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
    keybd_event(VK_LWIN, 0, KEYEVENTF_KEYUP, 0);
}

static HWND make(const wchar_t *title, DWORD style = WS_OVERLAPPEDWINDOW | WS_VISIBLE) {
    WNDCLASSW c{};
    c.lpfnWndProc = DefWindowProcW;
    c.lpszClassName = L"desktops";
    c.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    RegisterClassW(&c);
    return CreateWindowW(L"desktops", title, style, 60, 60, 400, 260, nullptr, nullptr, nullptr, nullptr);
}

static void end_shell() {
    DWORD pid = 0;
    GetWindowThreadProcessId(bar(), &pid);
    HANDLE p = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
    TerminateProcess(p, 0);
    WaitForSingleObject(p, 10000);
    CloseHandle(p);
}

static bool start(wchar_t *line, PROCESS_INFORMATION &p) {
    STARTUPINFOW si{};
    si.cb = sizeof si;
    return CreateProcessW(nullptr, line, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &p);
}

int main(int argc, char **) {
    HANDLE stuck = CreateEventW(nullptr, TRUE, FALSE, L"desktops-stuck"), wake = CreateEventW(nullptr, TRUE, FALSE, L"desktops-wake");
    if (argc > 1) {  // the program that hangs
        make(L"hangs");
        rest(500);
        SetEvent(stuck);
        WaitForSingleObject(wake, INFINITE);
        rest(20000);
        return 0;
    }
    soon(desktop, 30000);
    rest(3000);
    HWND a = make(L"first"), small = make(L"small"), large = make(L"large");
    ShowWindow(small, SW_MINIMIZE);
    ShowWindow(large, SW_MAXIMIZE);
    SetForegroundWindow(a);

    press('D');
    printf("a new desktop: the windows are gone %s", yes(soon([&] { return !IsWindowVisible(a) && !IsWindowVisible(small) && !IsWindowVisible(large); })));
    HWND b = make(L"second");
    SetForegroundWindow(b);
    press(VK_LEFT);
    printf(", back %s", yes(soon([&] { return IsWindowVisible(a) && IsWindowVisible(small) && IsWindowVisible(large) && !IsWindowVisible(b); })));
    printf(", minimized %s, maximized %s\n", yes(IsIconic(small)), yes(IsZoomed(large)));

    rest(500);
    SetForegroundWindow(b);
    printf("one that asks for the front: seen %s", yes(soon([&] { return IsWindowVisible(b) && !IsWindowVisible(a); })));
    printf(", in front %s\n", yes(soon([&] { return GetForegroundWindow() == b; })));

    // Closing a desktop gives its windows to the one beside it.
    press(VK_F4);
    printf("the desktop is closed: all are seen %s\n", yes(soon([&] { return IsWindowVisible(a) && IsWindowVisible(b); })));

    wchar_t line[MAX_PATH + 8];
    lstrcpyW(line + GetModuleFileNameW(nullptr, line, MAX_PATH), L" 1");
    PROCESS_INFORMATION p{};
    start(line, p);
    WaitForSingleObject(stuck, 20000);
    HWND h = FindWindowW(L"desktops", L"hangs");
    press('D');
    printf("one hangs: the others are gone %s", yes(soon([&] { return !IsWindowVisible(a) && !IsWindowVisible(b); })));
    DWORD_PTR answer;
    printf(", the taskbar answers %s", yes(SendMessageTimeoutW(bar(), WM_NULL, 0, 0, SMTO_NORMAL, 2000, &answer)));
    press(VK_LEFT);
    printf(", back %s", yes(soon([&] { return IsWindowVisible(a) && IsWindowVisible(b); })));
    press(VK_RIGHT);
    soon([&] { return !IsWindowVisible(a); });
    SetEvent(wake);
    printf(", it goes on and is gone %s", yes(soon([&] { return !IsWindowVisible(h); })));
    press(VK_LEFT);
    printf(", back %s\n", yes(soon([&] { return IsWindowVisible(h) && IsWindowVisible(a); })));
    TerminateProcess(p.hProcess, 0);

    press(VK_RIGHT);
    soon([&] { return !IsWindowVisible(a); });
    end_shell();
    printf("the taskbar has ended: gone %s", yes(!IsWindowVisible(a)));
    wchar_t shell[] = L"C:\\Windows\\System32\\pntshell.exe";
    start(shell, p);
    printf(", and after its start: seen %s", yes(soon([&] { return IsWindowVisible(a) && IsWindowVisible(b) && IsWindowVisible(small); }, 30000)));
    printf(", minimized %s, maximized %s\n", yes(IsIconic(small)), yes(IsZoomed(large)));
}
