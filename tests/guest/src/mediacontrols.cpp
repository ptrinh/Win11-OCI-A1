// A program with media controls, as most that play music have. Windows gets what it needs for them from the sound library (driver/audio),
// and a program that is refused them may end.
#include <windows.h>
#include <unknwn.h>
#include <stdio.h>

// Of these interfaces only the methods called here have names; each comes after the three of IInspectable.
struct Object : IUnknown {
    virtual HRESULT __stdcall ids(ULONG*, IID**) = 0;
    virtual HRESULT __stdcall name(void**) = 0;
    virtual HRESULT __stdcall trust(int*) = 0;
};
struct Interop : Object {
    virtual HRESULT __stdcall for_window(HWND, REFIID, void**) = 0;
};
struct Controls : Object {
    virtual HRESULT __stdcall status(int*) = 0;
    virtual HRESULT __stdcall set_status(int) = 0;
    virtual HRESULT __stdcall display(Object**) = 0;
    virtual HRESULT __stdcall sound(int*) = 0;
    virtual HRESULT __stdcall enabled(boolean*) = 0;
    virtual HRESULT __stdcall enable(boolean) = 0;
    virtual HRESULT __stdcall play_enabled(boolean*) = 0;
    virtual HRESULT __stdcall enable_play(boolean) = 0;
};
struct Display : Object {
    virtual HRESULT __stdcall type(int*) = 0;
    virtual HRESULT __stdcall set_type(int) = 0;
    virtual HRESULT __stdcall app(void**) = 0;
    virtual HRESULT __stdcall set_app(void*) = 0;
    virtual HRESULT __stdcall picture(void**) = 0;
    virtual HRESULT __stdcall set_picture(void*) = 0;
    virtual HRESULT __stdcall music(Object**) = 0;
    virtual HRESULT __stdcall video(Object**) = 0;
    virtual HRESULT __stdcall image(Object**) = 0;
    virtual HRESULT __stdcall from_file(int, void*, void**) = 0;
    virtual HRESULT __stdcall clear() = 0;
    virtual HRESULT __stdcall update() = 0;
};
static const GUID kInterop = {0xddb0472d, 0xc911, 0x4a1f, {0x86, 0xd9, 0xdc, 0x3d, 0x71, 0xa9, 0x5f, 0x5a}};
static const GUID kControls = {0x99fa3ff4, 0x1742, 0x42a6, {0x90, 0x2e, 0x08, 0x7d, 0x41, 0xf9, 0x65, 0xec}};

int main() {
    HMODULE base = LoadLibraryW(L"combase.dll");
    auto start = (HRESULT(WINAPI*)(int))GetProcAddress(base, "RoInitialize");
    auto string = (HRESULT(WINAPI*)(const wchar_t*, UINT32, void**))GetProcAddress(base, "WindowsCreateString");
    auto factory = (HRESULT(WINAPI*)(void*, REFIID, void**))GetProcAddress(base, "RoGetActivationFactory");
    if (!start || !string || !factory) return 1;
    printf("started: %lx\n", start(0));
    HWND w = CreateWindowExW(0, L"STATIC", L"music", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 200, nullptr, nullptr, nullptr, nullptr);
    const wchar_t name[] = L"Windows.Media.SystemMediaTransportControls";
    void* text = nullptr;
    string(name, ARRAYSIZE(name) - 1, &text);
    Interop* interop = nullptr;
    printf("factory: %lx\n", factory(text, kInterop, (void**)&interop));
    if (!interop) return 2;
    Controls* c = nullptr;
    printf("controls: %lx\n", interop->for_window(w, kControls, (void**)&c));
    if (!c) return 3;
    printf("enabled: %lx %lx\n", c->enable(1), c->enable_play(1));
    printf("playing: %lx\n", c->set_status(3));
    Display* d = nullptr;
    printf("display: %lx\n", c->display((Object**)&d));
    if (!d) return 4;
    Object* music = nullptr;
    printf("music: %lx %lx\n", d->set_type(1), d->music(&music));
    printf("update: %lx\n", d->update());
    fflush(stdout);
    if (music) music->Release();
    d->Release(), c->Release(), interop->Release();
    puts("released");
}
