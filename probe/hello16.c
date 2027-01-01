/* A program for 16-bit Windows (NE), to see whether a Windows starts such programs. Shows its command line. */
#include <windows.h>
#include <string.h>

static char text[300];

long FAR PASCAL __export WndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        TextOut(dc, 20, 20, "Hello from a 16-bit Windows program", 35);
        TextOut(dc, 20, 45, text, strlen(text));
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}

int PASCAL WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    WNDCLASS wc;
    MSG msg;
    HWND h;
    DWORD v = GetVersion();
    wsprintf(text, "Windows %d.%d, command line: [%s]", LOBYTE(LOWORD(v)), HIBYTE(LOWORD(v)), cmd);
    if (!prev) {
        memset(&wc, 0, sizeof wc);
        wc.lpfnWndProc = WndProc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.lpszClassName = "Hello16";
        if (!RegisterClass(&wc)) return 1;
    }
    h = CreateWindow("Hello16", "Hello16 (Win16 NE)", WS_OVERLAPPEDWINDOW, 120, 120, 460, 150, NULL, NULL, inst, NULL);
    if (!h) return 2;
    ShowWindow(h, show);
    UpdateWindow(h);
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return msg.wParam;
}
