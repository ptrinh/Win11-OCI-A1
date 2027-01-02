// A program waits for the mouse to rest on its window (WM_MOUSEHOVER) and hears of it. After it cancels that, it hears nothing, and its thread
// sleeps until something else comes.
#include <windows.h>
#include <cstdio>

static ULONGLONG used() {  // of the processor, in ms
    FILETIME created, ended, kernel, user;
    GetThreadTimes(GetCurrentThread(), &created, &ended, &kernel, &user);
    return (kernel.dwLowDateTime + ULONGLONG{user.dwLowDateTime}) / 10000;
}

static void wait(const char* what, HWND w, bool cancel) {
    TRACKMOUSEEVENT t{sizeof t, TME_HOVER, w, 100};
    TrackMouseEvent(&t);
    t.dwFlags |= TME_CANCEL;
    if (cancel) TrackMouseEvent(&t);
    SetTimer(w, 1, 1000, nullptr);
    const ULONGLONG before = used();
    int hovers = 0;
    for (MSG m; GetMessageW(&m, nullptr, 0, 0) && m.message != WM_TIMER; DispatchMessageW(&m)) hovers += m.message == WM_MOUSEHOVER;
    printf("%s: hears of it %d, sleeps %d\n", what, hovers, used() - before < 200);
}

int main() {
    WNDCLASSW cls{};
    cls.lpfnWndProc = DefWindowProcW;
    cls.lpszClassName = L"hover";
    RegisterClassW(&cls);
    HWND w = CreateWindowExW(WS_EX_TOPMOST, L"hover", L"", WS_POPUP | WS_VISIBLE, 0, 0, 200, 200, nullptr, nullptr, nullptr, nullptr);
    SetCursorPos(100, 100);
    wait("waits for the mouse to rest", w, false);
    wait("has canceled that", w, true);
}
