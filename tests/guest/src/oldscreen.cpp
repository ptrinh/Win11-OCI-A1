// What older games do: the screen for themselves at 800x600 or 640x480, and what is seen there then. Another window lies on the
// screen already. Direct3D 8 shows nothing if it hears that there is no DWM; Direct3D 9 waits for DWM before each frame.
#include <initguid.h>
#include <windows.h>
#include <ddraw.h>
#include <d3d8.h>
#include <d3dcommon.h>
#include <stdio.h>

static HWND make(const char* name, DWORD style, COLORREF color) {
    WNDCLASSA c{};
    c.lpfnWndProc = DefWindowProcA, c.lpszClassName = name, c.hbrBackground = CreateSolidBrush(color), c.hInstance = GetModuleHandleA(nullptr);
    RegisterClassA(&c);
    return CreateWindowA(name, name, style | WS_VISIBLE, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), nullptr, nullptr, c.hInstance, nullptr);
}
static void pump() {
    MSG m;
    while (PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageA(&m);
}
static void look(const char* what) {
    HDC dc = GetDC(nullptr);
    const int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    printf("%s: %dx%d, above %06lx, below %06lx\n", what, w, h, GetPixel(dc, w / 2, h / 4), GetPixel(dc, w / 2, h * 3 / 4));
    ReleaseDC(nullptr, dc);
    fflush(stdout);
}
// Red above, blue below.
template <class Device> static void draw(Device* d, D3DRECT below) {
    d->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFFFF0000, 1, 0);
    d->Clear(1, &below, D3DCLEAR_TARGET, 0xFF0000FF, 1, 0);
    d->Present(nullptr, nullptr, nullptr, nullptr);
}
void direct3d9(HWND w);

static void direct3d8(HWND w, D3DSWAPEFFECT swap, const char* what) {
    auto create = reinterpret_cast<IDirect3D8*(WINAPI*)(UINT)>(GetProcAddress(LoadLibraryA("d3d8.dll"), "Direct3DCreate8"));
    IDirect3D8* d = create ? create(220) : nullptr;
    if (!d) return (void)printf("%s: as it should be, or not there\n", what);  // it is for programs of 32 bits only
    D3DPRESENT_PARAMETERS p{};
    p.BackBufferWidth = 800, p.BackBufferHeight = 600, p.BackBufferFormat = D3DFMT_X8R8G8B8, p.BackBufferCount = 1, p.SwapEffect = swap, p.hDeviceWindow = w;
    IDirect3DDevice8* v = nullptr;
    if (HRESULT e = d->CreateDevice(0, D3DDEVTYPE_HAL, w, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &p, &v); e < 0) return (void)printf("no device: %lx\n", e);
    const DWORD start = GetTickCount();
    int frames = 0;
    for (; GetTickCount() - start < 1000; ++frames) pump(), draw(v, {0, 300, 800, 600});
    HDC dc = GetDC(nullptr);
    const COLORREF above = GetPixel(dc, 400, 150), below = GetPixel(dc, 400, 450);
    ReleaseDC(nullptr, dc);
    const bool right = GetSystemMetrics(SM_CXSCREEN) == 800 && above == 0xFF && below == 0xFF0000 && frames > 5 && frames < 200;
    if (right) printf("%s: as it should be, or not there\n", what);
    else printf("%s: %d wide, above %06lx, below %06lx, %d frames\n", what, GetSystemMetrics(SM_CXSCREEN), above, below, frames);
    v->Release();
    d->Release();
}

static void directdraw8(HWND w) {
    IDirectDraw7* d = nullptr;
    HRESULT e = DirectDrawCreateEx(nullptr, reinterpret_cast<void**>(&d), IID_IDirectDraw7, nullptr);
    if (e >= 0) e = d->SetCooperativeLevel(w, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN);
    if (e >= 0) e = d->SetDisplayMode(640, 480, 8, 0, 0);
    if (e < 0) return (void)printf("no mode of 8 bits: %lx\n", e);
    DDSURFACEDESC2 s{};
    s.dwSize = sizeof s, s.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT, s.dwBackBufferCount = 1;
    s.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX;
    IDirectDrawSurface7 *front = nullptr, *back = nullptr;
    DDSCAPS2 want{};
    want.dwCaps = DDSCAPS_BACKBUFFER;
    PALETTEENTRY colors[256]{};
    colors[7] = {0x10, 0x20, 0x30, 0}, colors[200] = {0xC0, 0xD0, 0xE0, 0};
    IDirectDrawPalette* palette = nullptr;
    e = d->CreateSurface(&s, &front, nullptr);
    if (e >= 0) e = front->GetAttachedSurface(&want, &back);
    if (e >= 0) e = d->CreatePalette(DDPCAPS_8BIT | DDPCAPS_ALLOW256, colors, &palette, nullptr);
    if (e >= 0) e = front->SetPalette(palette);
    if (e < 0) return (void)printf("no palette: %lx\n", e);
    auto show = [&](const char* what, int frames = 40) {
        for (int i = 0; i < frames; ++i) {
            pump();
            DDSURFACEDESC2 l{};
            l.dwSize = sizeof l;
            if (HRESULT e = back->Lock(nullptr, &l, DDLOCK_WAIT, nullptr); e < 0) return (void)printf("no memory: %lx\n", e);
            for (int y = 0; y < 480; ++y) memset(static_cast<char*>(l.lpSurface) + y * l.lPitch, y < 240 ? 7 : 200, 640);
            back->Unlock(nullptr);
            front->Flip(nullptr, DDFLIP_WAIT);
        }
        look(what);
    };
    show("DirectDraw, 8 bits");
    PALETTEENTRY other{0x40, 0x50, 0x60, 0};  // as games do to fade
    palette->SetEntries(0, 7, 1, &other);
    show("  another colour");
    show("  from the other surface", 1);  // the two take turns
    front->Release();
    d->RestoreDisplayMode();
    d->SetCooperativeLevel(w, DDSCL_NORMAL);
    d->Release();
}

// One surface that is shown, and what is drawn is copied there from another, or written there at once.
static void directdraw_copies(HWND w, DWORD bits, bool at_once, const char* what) {
    IDirectDraw7* d = nullptr;
    DirectDrawCreateEx(nullptr, reinterpret_cast<void**>(&d), IID_IDirectDraw7, nullptr);
    d->SetCooperativeLevel(w, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN);
    HRESULT e = d->SetDisplayMode(640, 480, bits, 0, 0);
    DDSURFACEDESC2 s{};
    s.dwSize = sizeof s, s.dwFlags = DDSD_CAPS, s.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    IDirectDrawSurface7 *front = nullptr, *other = nullptr;
    if (e >= 0) e = d->CreateSurface(&s, &front, nullptr);
    s.dwFlags |= DDSD_WIDTH | DDSD_HEIGHT, s.dwWidth = 640, s.dwHeight = 480, s.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
    if (e >= 0) e = d->CreateSurface(&s, &other, nullptr);
    PALETTEENTRY colors[256]{};
    colors[7] = {0xFF, 0, 0, 0}, colors[200] = {0, 0, 0xFF, 0};
    IDirectDrawPalette* palette = nullptr;
    if (e >= 0 && bits == 8) e = d->CreatePalette(DDPCAPS_8BIT | DDPCAPS_ALLOW256, colors, &palette, nullptr);
    if (e >= 0 && bits == 8) e = front->SetPalette(palette);
    for (int i = 0; i < 20 && e >= 0; ++i) {
        pump();
        auto* to = at_once ? front : other;
        DDSURFACEDESC2 l{};
        l.dwSize = sizeof l;
        if (e = to->Lock(nullptr, &l, DDLOCK_WAIT, nullptr); e < 0) break;
        for (int y = 0; y < 480; ++y)
            for (int x = 0; x < 640; ++x) {
                auto* row = static_cast<char*>(l.lpSurface) + y * l.lPitch;
                if (bits == 8) row[x] = y < 240 ? 7 : 200;
                else reinterpret_cast<WORD*>(row)[x] = y < 240 ? 0xF800 : 0x1F;
            }
        to->Unlock(nullptr);
        if (!at_once) e = front->Blt(nullptr, other, nullptr, DDBLT_WAIT, nullptr);
    }
    if (e < 0) printf("%s: %lx\n", what, e);
    else look(what);
    if (other) other->Release();
    if (front) front->Release();
    d->RestoreDisplayMode();
    d->SetCooperativeLevel(w, DDSCL_NORMAL);
    d->Release();
}

int main() {
    make("other", WS_OVERLAPPEDWINDOW | WS_MAXIMIZE, RGB(0, 255, 0));
    pump();
    HWND w = make("game", WS_POPUP, RGB(255, 255, 255));
    SetForegroundWindow(w);
    pump();
    direct3d8(w, D3DSWAPEFFECT_DISCARD, "Direct3D 8");
    direct3d8(w, D3DSWAPEFFECT_FLIP, "Direct3D 8, flips");
    direct3d9(w);
    directdraw8(w);
    directdraw_copies(w, 8, false, "DirectDraw, 8 bits, copied");
    directdraw_copies(w, 8, true, "DirectDraw, 8 bits, written at once");
    directdraw_copies(w, 16, false, "DirectDraw, 16 bits, copied");
    directdraw_copies(w, 16, true, "DirectDraw, 16 bits, written at once");
    printf("back at %s\n", GetSystemMetrics(SM_CXSCREEN) > 800 ? "the own size" : "another size");
}
