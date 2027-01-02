// A window that wants no motion (DWMWA_TRANSITIONS_FORCEDISABLED) is where it belongs as soon as it is seen: when its middle is on the
// screen, so are its edges.
#include <windows.h>
#include <dwmapi.h>
#include <stdio.h>

static const COLORREF kColor = RGB(200, 40, 120);

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) {
        PAINTSTRUCT p;
        HDC dc = BeginPaint(h, &p);
        HBRUSH b = CreateSolidBrush(kColor);
        RECT r;
        GetClientRect(h, &r);
        FillRect(dc, &r, b);
        DeleteObject(b);
        EndPaint(h, &p);
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

// How many looks in 400 ms found the middle of the window without what is 4 pixels from the client area's left and right edge.
static void look(const char* what, HWND h) {
    UpdateWindow(h);
    HDC screen = GetDC(0);
    RECT r;
    GetClientRect(h, &r);
    POINT o = {};
    ClientToScreen(h, &o);
    const int y = o.y + r.bottom / 2;
    int seen = 0, apart = 0;
    for (DWORD began = GetTickCount(); GetTickCount() - began < 400;) {
        for (MSG m; PeekMessageA(&m, 0, 0, 0, PM_REMOVE);) DispatchMessageA(&m);
        // The edges are read last: the window may come between two looks at the screen, but it does not go.
        if (GetPixel(screen, o.x + r.right / 2, y) != kColor) continue;
        ++seen;
        if (GetPixel(screen, o.x + 4, y) != kColor || GetPixel(screen, o.x + r.right - 5, y) != kColor) ++apart;
    }
    ReleaseDC(0, screen);
    printf("%s: seen %d, without its edges %s\n", what, seen > 0, apart ? "for a while" : "never");
}

int main() {
    WNDCLASSA c = {};
    c.lpfnWndProc = proc;
    c.hInstance = GetModuleHandleA(0);
    c.lpszClassName = "nomotion";
    RegisterClassA(&c);
    HWND h = CreateWindowA("nomotion", "no motion", WS_OVERLAPPEDWINDOW, 60, 60, 600, 400, 0, 0, 0, 0);
    const BOOL on = TRUE;
    printf("no motion: %08lx\n", DwmSetWindowAttribute(h, DWMWA_TRANSITIONS_FORCEDISABLED, &on, sizeof on));
    ShowWindow(h, SW_SHOW);
    look("shown", h);
    ShowWindow(h, SW_HIDE);
    Sleep(300);
    ShowWindow(h, SW_SHOW);
    look("shown again", h);
    DestroyWindow(h);
    puts("done");
}
