// What older games do with DirectDraw's surfaces: fill them, paint on them with GDI, and copy them without the pixels of one colour.
#include <initguid.h>
#include <windows.h>
#include <ddraw.h>
#include <cstdio>

static IDirectDraw7* d;
static DWORD bits;

static IDirectDrawSurface7* make(int w, int h, bool system) {
    DDSURFACEDESC2 s{};
    s.dwSize = sizeof s, s.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT, s.dwWidth = w, s.dwHeight = h;
    s.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | (system ? DDSCAPS_SYSTEMMEMORY : DDSCAPS_VIDEOMEMORY);
    IDirectDrawSurface7* p = nullptr;
    if (const HRESULT e = d->CreateSurface(&s, &p, nullptr); e < 0) printf("no surface: %lx\n", e);
    return p;
}
static unsigned long at(IDirectDrawSurface7* p, int x, int y) {
    DDSURFACEDESC2 l{};
    l.dwSize = sizeof l;
    if (p->Lock(nullptr, &l, DDLOCK_WAIT | DDLOCK_READONLY, nullptr) < 0) return ~0ul;
    auto* row = static_cast<char*>(l.lpSurface) + y * l.lPitch;
    const unsigned long v = bits == 8 ? reinterpret_cast<BYTE*>(row)[x] : bits == 16 ? reinterpret_cast<WORD*>(row)[x] : reinterpret_cast<DWORD*>(row)[x] & 0xFFFFFF;
    p->Unlock(nullptr);
    return v;
}

int main() {
    HWND w = CreateWindowExA(0, "STATIC", "surfaces", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, nullptr, nullptr, nullptr, nullptr);
    DirectDrawCreateEx(nullptr, reinterpret_cast<void**>(&d), IID_IDirectDraw7, nullptr);
    d->SetCooperativeLevel(w, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN);
    for (bits = 8; bits <= 32; bits *= 2) {
        const HRESULT mode = d->SetDisplayMode(640, 480, bits, 0, 0);
        printf("%lu bits: %lx\n", bits, mode);
        if (mode < 0) continue;
        DDSURFACEDESC2 s{};
        s.dwSize = sizeof s, s.dwFlags = DDSD_CAPS, s.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
        IDirectDrawSurface7* front = nullptr;
        IDirectDrawPalette* palette = nullptr;
        d->CreateSurface(&s, &front, nullptr);
        if (bits == 8) {
            PALETTEENTRY p[256]{};
            p[7] = {255, 0, 0, 0}, p[9] = {0, 0, 255, 0}, p[200] = {255, 255, 255, 0};  // all others are black
            d->CreatePalette(DDPCAPS_8BIT | DDPCAPS_ALLOW256, p, &palette, nullptr);
            front->SetPalette(palette);
        }
        const DWORD blue = bits == 8 ? 9 : bits == 16 ? 0x1F : 0xFF;
        for (int k = 0; k < 4; ++k) {
            auto *back = make(320, 240, k & 1), *picture = make(64, 64, k & 2);
            if (!back || !picture) break;
            if (palette) picture->SetPalette(palette);
            DDBLTFX fx{};
            fx.dwSize = sizeof fx, fx.dwFillColor = blue;
            auto fill = [&] { back->Blt(nullptr, nullptr, nullptr, DDBLT_COLORFILL | DDBLT_WAIT, &fx); };
            fill();
            HDC dc = nullptr;
            const HRESULT painted = picture->GetDC(&dc);
            RECT all = {0, 0, 64, 64}, middle = {16, 16, 48, 48};
            FillRect(dc, &all, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
            FillRect(dc, &middle, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
            picture->ReleaseDC(dc);
            printf(" %s from %s: filled %lx, painted %lx %lx %lx\n", k & 1 ? "memory" : "video", k & 2 ? "memory" : "video", at(back, 5, 5), painted,
                   at(picture, 2, 2), at(picture, 32, 32));
            DDCOLORKEY key = {0, 0};
            picture->SetColorKey(DDCKEY_SRCBLT, &key);
            RECT same = {100, 100, 164, 164}, twice = {100, 100, 228, 228};
            HRESULT e = back->Blt(&same, picture, nullptr, DDBLT_WAIT, nullptr);
            printf("  copied %lx: %lx %lx", e, at(back, 102, 102), at(back, 132, 132));
            fill();
            e = back->Blt(&same, picture, nullptr, DDBLT_WAIT | DDBLT_KEYSRC, nullptr);
            printf("; without black %lx: %lx %lx", e, at(back, 102, 102), at(back, 132, 132));
            fill();
            e = back->BltFast(100, 100, picture, &all, DDBLTFAST_WAIT | DDBLTFAST_SRCCOLORKEY);
            printf("; fast %lx: %lx %lx", e, at(back, 102, 102), at(back, 132, 132));
            fill();
            e = back->Blt(&twice, picture, nullptr, DDBLT_WAIT | DDBLT_KEYSRC, nullptr);
            printf("; larger %lx: %lx %lx\n", e, at(back, 102, 102), at(back, 164, 164));
            back->Release();
            picture->Release();
        }
        if (palette) palette->Release();
        front->Release();
    }
    d->RestoreDisplayMode();
    d->Release();
}
