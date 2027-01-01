// Windows 11 makes a WorkerW behind the desktop's icons for a moving wallpaper, and a program puts its window in it.
// That window is to be seen, whether it is a layered window or a plain child of the WorkerW.
#include <windows.h>
#include <stdio.h>

static COLORREF colour;

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (m != WM_PAINT) return DefWindowProcW(w, m, a, b);
    PAINTSTRUCT p;
    HDC dc = BeginPaint(w, &p);
    RECT r;
    GetClientRect(w, &r);
    HBRUSH brush = CreateSolidBrush(colour);
    FillRect(dc, &r, brush);
    DeleteObject(brush);
    EndPaint(w, &p);
    return 0;
}

static void pump() {
    MSG m;
    for (int i = 0; i < 25; ++i, Sleep(20))
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
}

static COLORREF look(int x, int y) {
    pump();
    HDC screen = GetDC(nullptr);
    const COLORREF c = GetPixel(screen, x, y);
    ReleaseDC(nullptr, screen);
    return c;
}

static HWND worker_of(HWND progman) {
    for (HWND k = GetWindow(progman, GW_CHILD); k; k = GetWindow(k, GW_HWNDNEXT)) {
        wchar_t cls[64] = L"";
        GetClassNameW(k, cls, 64);
        if (!wcscmp(cls, L"WorkerW")) return k;
    }
    return nullptr;
}

// The message that asks the shell for its WorkerW. Which of its arguments it takes differs between builds of Windows.
static HWND find_worker(HWND progman) {
    HWND w = worker_of(progman);
    if (w) return w;
    static const struct { WPARAM wParam; LPARAM lParam; } tries[] = {{0, 0}, {0xD, 0}, {0xD, 1}, {0, 1}};
    for (const auto &t : tries) {
        DWORD_PTR result = 0;
        SendMessageTimeoutW(progman, 0x052C, t.wParam, t.lParam, SMTO_NORMAL, 2000, &result);
        for (int i = 0; i < 10 && !(w = worker_of(progman)); ++i) Sleep(200);
        if (w) return w;
    }
    return nullptr;
}

template <typename F> static bool wait(int seconds, F so) {
    for (int i = 0; i < seconds * 10 && !so(); ++i) Sleep(100);
    return so();
}

static bool desktop() {
    HWND progman = FindWindowW(L"Progman", nullptr);
    return progman && FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
}

int main() {
    SetProcessDPIAware();
    if (!wait(60, desktop)) return printf("no desktop\n"), 1;
    HWND progman = FindWindowW(L"Progman", nullptr);
    HWND worker = find_worker(progman);
    printf("the desktop's WorkerW: %s\n", worker ? "yes" : "no");
    if (!worker) return 1;

    WNDCLASSW c{};
    c.lpfnWndProc = proc;
    c.lpszClassName = L"MovingWall";
    RegisterClassW(&c);

    // The icons would cover the pixels that are looked at.
    HWND view = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
    if (view) ShowWindow(view, SW_HIDE);

    colour = RGB(255, 0, 0);
    HWND layered = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"MovingWall", L"",
                                   WS_POPUP | WS_VISIBLE, 300, 200, 200, 100, nullptr, nullptr, nullptr, nullptr);
    SetLayeredWindowAttributes(layered, 0, 255, LWA_ALPHA);
    SetParent(layered, worker);
    SetWindowPos(layered, HWND_TOP, 300, 200, 200, 100, SWP_SHOWWINDOW);
    InvalidateRect(layered, nullptr, TRUE);
    UpdateWindow(layered);
    const bool layered_seen = look(400, 250) == RGB(255, 0, 0);
    DestroyWindow(layered);

    colour = RGB(0, 255, 0);
    HWND plain = CreateWindowExW(0, L"MovingWall", L"", WS_CHILD | WS_VISIBLE, 500, 200, 200, 100, worker, nullptr, nullptr, nullptr);
    InvalidateRect(plain, nullptr, TRUE);
    UpdateWindow(plain);
    const bool plain_seen = look(600, 250) == RGB(0, 255, 0);
    DestroyWindow(plain);

    printf("a layered window in it: %s\n", layered_seen ? "yes" : "no");
    printf("a plain window in it: %s\n", plain_seen ? "yes" : "no");
    if (view) ShowWindow(view, SW_SHOW);
    return layered_seen && plain_seen ? 0 : 1;
}
