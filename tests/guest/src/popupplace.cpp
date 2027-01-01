// Positions use the guest monitor, not the Android surface. No prompt, server or input is needed.
#include <windows.h>
#include <stdio.h>

int main() {
    SetProcessDPIAware();
    MONITORINFO mi{sizeof mi};
    if (!GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi)) return 1;
    const RECT work = mi.rcWork;
    const POINT middle{(work.left + work.right) / 2, (work.top + work.bottom) / 2};
    const UINT dpi = GetDpiForSystem();
    // The caller sizes its UI in pixels for this monitor; the API must not scale it again.
    const SIZE size{MulDiv(81, dpi, 96), MulDiv(53, dpi, 96)};
    int failed = 0;
    auto check = [&](const char* name, POINT anchor, SIZE s, UINT flags, RECT expected) {
        RECT out{};
        const bool ok = CalculatePopupWindowPosition(&anchor, &s, flags, nullptr, &out) && EqualRect(&out, &expected);
        printf("%s: %s\n", name, ok ? "ok" : "wrong");
        if (!ok) ++failed;
    };
    const LONG x = middle.x - size.cx / 2, y = middle.y - size.cy / 2;
    check("center", middle, size, TPM_CENTERALIGN | TPM_VCENTERALIGN, {x, y, x + size.cx, y + size.cy});
    check("right-bottom", middle, size, TPM_RIGHTALIGN | TPM_BOTTOMALIGN,
          {middle.x - size.cx, middle.y - size.cy, middle.x, middle.y});
    const POINT corner{work.right - 1, work.bottom - 1};
    const RECT edge{work.right - size.cx, work.bottom - size.cy, work.right, work.bottom};
    check("work edge", corner, size, 0, edge);
    check("force work area", {mi.rcMonitor.right - 1, mi.rcMonitor.bottom - 1}, size, TPM_WORKAREA, edge);
    return failed != 0;
}
