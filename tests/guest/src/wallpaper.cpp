// The screen is turned: when the taskbar has done its part, the desktop has its wallpaper for the new size. For a moment it was plain blue. Waits for the
// desktop.
#include <windows.h>
#include <cstdio>
#include <cstring>

template <typename F> static bool wait(int ms, F so) {
    for (const ULONGLONG until = GetTickCount64() + ms; !so() && GetTickCount64() < until;) Sleep(1);
    return so();
}

static HWND bar() { return FindWindowW(L"Shell_TrayWnd", nullptr); }

static bool desktop() {
    HWND view = FindWindowExW(FindWindowW(L"Progman", nullptr), nullptr, L"SHELLDLL_DefView", nullptr);
    return FindWindowExW(view, nullptr, L"SysListView32", nullptr) && bar();
}

static constexpr int kPoints = 64;

// The right half of the screen, where no icons are, at some points.
static void look(COLORREF (&seen)[kPoints], int w, int h) {
    HDC dc = GetDC(GetDesktopWindow());
    for (int i = 0; i < kPoints; ++i) seen[i] = GetPixel(dc, w * (2 * (i % 8) + 17) / 32, h * (2 * (i / 8) + 1) / 16);
    ReleaseDC(GetDesktopWindow(), dc);
}

static void turn(int w, int h) {
    FILE *f = fopen("C:\\t\\wallpaper.in", "ab");
    if (!f) return;
    fprintf(f, "z %d %d\n", w, h);
    fclose(f);
    auto there = [&] {
        RECT r{};
        GetWindowRect(bar(), &r);
        return r.right == w;
    };
    if (!wait(20000, there)) printf("the taskbar did not hear of the change\n");
    SendMessageW(bar(), WM_NULL, 0, 0);  // it may still be at work
    COLORREF now[kPoints], later[kPoints];
    look(now, w, h);
    Sleep(2000);
    look(later, w, h);
    const bool picture = later[32] != later[39];  // and not one colour
    printf("%dx%d: the wallpaper is there at once: %d\n", w, h, picture && !memcmp(now, later, sizeof now));
}

int main() {
    SetProcessDPIAware();
    if (!wait(60000, desktop)) return printf("no desktop\n"), 1;
    Sleep(3000);
    turn(800, 1280);
    turn(1280, 800);
}
