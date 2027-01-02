// A texture that two processes have: what one draws is what the other reads, by turns with a keyed mutex, in both directions. One
// handle is inherited, the other fetched from the first process. Then a mutex that the other has, and one whose owner has ended. At last
// the textures go and then their handles, as a browser does when its camera stops, and the device goes on.
#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_2.h>
#include <stdio.h>

constexpr UINT W = 70, H = 50;
static ID3D11Device* dev;
static ID3D11Device1* dev1;
static ID3D11DeviceContext* ctx;
static const char* who;

static bool ok(const char* what, HRESULT e) {
    if (FAILED(e)) printf("%s: %s %08lx\n", who, what, e);
    return SUCCEEDED(e);
}
static bool device() {
    D3D_FEATURE_LEVEL l;
    return ok("device", D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, &l, &ctx)) &&
           ok("device 1", dev->QueryInterface(&dev1));
}
// The left half in one colour and the right in another. NV12: two brightnesses, and the colours in the second plane.
static void draw(ID3D11Texture2D* t, DXGI_FORMAT f, UINT left, UINT right) {
    if (f == DXGI_FORMAT_B8G8R8A8_UNORM) {
        ID3D11RenderTargetView* v;
        if (!ok("view", dev->CreateRenderTargetView(t, nullptr, &v))) return;
        const float c[4] = {(right >> 16 & 255) / 255.f, (right >> 8 & 255) / 255.f, (right & 255) / 255.f, (right >> 24) / 255.f};
        ctx->ClearRenderTargetView(v, c);
        v->Release();
        static UINT half[W / 2 * H];
        for (auto& p : half) p = left;
        const D3D11_BOX b{0, 0, 0, W / 2, H, 1};
        ctx->UpdateSubresource(t, 0, &b, half, W / 2 * 4, 0);
        return;
    }
    static BYTE p[W * H * 3 / 2];
    for (UINT y = 0; y < H * 3 / 2; ++y)
        for (UINT x = 0; x < W; ++x) {
            const UINT c = x < W / 2 - 1 ? left : right;
            p[y * W + x] = BYTE(y < H ? c : x & 1 ? c >> 16 : c >> 8);
        }
    ctx->UpdateSubresource(t, 0, nullptr, p, W, 0);
}
static void look(ID3D11Texture2D* t, DXGI_FORMAT f) {
    D3D11_TEXTURE2D_DESC d;
    t->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING, d.BindFlags = 0, d.CPUAccessFlags = D3D11_CPU_ACCESS_READ, d.MiscFlags = 0;
    ID3D11Texture2D* s;
    if (!ok("staging", dev->CreateTexture2D(&d, nullptr, &s))) return;
    ctx->CopyResource(s, t);
    D3D11_MAPPED_SUBRESOURCE m;
    if (ok("map", ctx->Map(s, 0, D3D11_MAP_READ, 0, &m))) {
        auto* p = static_cast<const BYTE*>(m.pData);
        auto at = [&](UINT x, UINT y) {
            if (f == DXGI_FORMAT_B8G8R8A8_UNORM) return *reinterpret_cast<const UINT*>(p + y * m.RowPitch + x * 4);
            const BYTE* c = p + H * m.RowPitch + y / 2 * m.RowPitch + (x & ~1u);
            return UINT(p[y * m.RowPitch + x] | c[0] << 8 | c[1] << 16);
        };
        printf("  %s sees %08x %08x %08x %08x\n", who, at(1, 1), at(W - 2, 1), at(1, H - 1), at(W - 2, H - 1));
        ctx->Unmap(s, 0);
    }
    s->Release();
}

static int second(int n, char** a) {
    who = "the second";
    if (n < 5 || !device()) return 1;
    HANDLE first = OpenProcess(PROCESS_DUP_HANDLE, FALSE, strtoul(a[2], nullptr, 10));
    HANDLE h[2] = {HANDLE(SIZE_T(strtoul(a[3], nullptr, 10))), nullptr};
    if (!DuplicateHandle(first, HANDLE(SIZE_T(strtoul(a[4], nullptr, 10))), GetCurrentProcess(), &h[1], 0, FALSE, DUPLICATE_SAME_ACCESS)) printf("no handle: %lu\n", GetLastError());
    IDXGIKeyedMutex* m = nullptr;
    for (int i = 0; i < 2; ++i) {
        ID3D11Texture2D* t;
        if (!ok("open", dev1->OpenSharedResource1(h[i], IID_PPV_ARGS(&t)))) return 1;
        D3D11_TEXTURE2D_DESC d;
        t->GetDesc(&d);
        ok("mutex", t->QueryInterface(&m));
        printf(" opened: %ux%u, format %d\n", d.Width, d.Height, d.Format);
        for (UINT k = 0; k < 3; ++k) {
            HRESULT e = m->AcquireSync(1, 10000);
            if (e) return printf("the second's turn does not come: %08lx\n", e), 1;
            look(t, d.Format);
            draw(t, d.Format, 0xFF102030 + k, 0xFF405060 + k);
            ok("release", m->ReleaseSync(0));
        }
        if (!i) ok("the first is done", m->AcquireSync(3, 10000));
    }
    // It keeps the last one for a while, and ends without giving it back.
    HRESULT e = m->AcquireSync(1, 10000);
    printf(" the second has it: %08lx\n", e);
    HANDLE has = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"crossshare has it"), end = OpenEventW(SYNCHRONIZE, FALSE, L"crossshare end");
    SetEvent(has);
    WaitForSingleObject(end, 10000);
    TerminateProcess(GetCurrentProcess(), 7);
    return 0;
}

int main(int n, char** a) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (n > 1) return second(n, a);
    who = "the first";
    if (!device()) return 1;
    HANDLE has = CreateEventW(nullptr, FALSE, FALSE, L"crossshare has it"), end = CreateEventW(nullptr, FALSE, FALSE, L"crossshare end");
    constexpr DXGI_FORMAT formats[2] = {DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_NV12};
    ID3D11Texture2D* t[2];
    IDXGIKeyedMutex* m[2];
    HANDLE h[2];
    for (int i = 0; i < 2; ++i) {
        const UINT bind = D3D11_BIND_SHADER_RESOURCE | (i ? 0 : D3D11_BIND_RENDER_TARGET);
        D3D11_TEXTURE2D_DESC d = {W, H, 1, 1, formats[i], {1, 0}, D3D11_USAGE_DEFAULT, bind, 0, D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX | D3D11_RESOURCE_MISC_SHARED_NTHANDLE};
        if (!ok("texture", dev->CreateTexture2D(&d, nullptr, &t[i])) || !ok("mutex", t[i]->QueryInterface(&m[i]))) return 1;
        IDXGIResource1* r;
        t[i]->QueryInterface(&r);
        SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
        if (!ok("handle", r->CreateSharedHandle(i ? nullptr : &inherit, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr, &h[i]))) return 1;
        r->Release();
        if (i) {  // browsers keep only the handle, and open it for each picture
            m[i]->Release(), t[i]->Release();
            if (!ok("open again", dev1->OpenSharedResource1(h[i], IID_PPV_ARGS(&t[i]))) || !ok("mutex", t[i]->QueryInterface(&m[i]))) return 1;
        }
        // What is drawn before anybody else has the texture is there too.
        m[i]->AcquireSync(0, INFINITE);
        draw(t[i], formats[i], 0xFF0000FF, 0xFF00FF00);
        ok("release", m[i]->ReleaseSync(1));
    }
    // One without a mutex, which the second process only has.
    ID3D11Texture2D* plain;
    HANDLE plain_handle = nullptr;
    {
        D3D11_TEXTURE2D_DESC d = {W, H, 1, 1, formats[0], {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE};
        IDXGIResource1* r;
        SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
        if (!ok("plain texture", dev->CreateTexture2D(&d, nullptr, &plain))) return 1;
        plain->QueryInterface(&r);
        if (!ok("its handle", r->CreateSharedHandle(&inherit, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr, &plain_handle))) return 1;
        r->Release();
        draw(plain, formats[0], 0xFF010203, 0xFF040506);
        ctx->Flush();
    }
    char self[MAX_PATH], line[MAX_PATH + 80];
    GetModuleFileNameA(nullptr, self, MAX_PATH);
    snprintf(line, sizeof line, "\"%s\" second %lu %lu %lu", self, GetCurrentProcessId(), ULONG(SIZE_T(h[0])), ULONG(SIZE_T(h[1])));
    STARTUPINFOA si = {sizeof si};
    PROCESS_INFORMATION pi;
    if (!CreateProcessA(self, line, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) return printf("no process: %lu\n", GetLastError()), 1;
    for (int i = 0; i < 2; ++i)
        for (UINT k = 0; k < 3; ++k) {
            HRESULT e = m[i]->AcquireSync(0, 20000);
            if (e) return printf("the first's turn does not come: %08lx\n", e), 1;
            look(t[i], formats[i]);
            if (k < 2) draw(t[i], formats[i], 0xFFAABBC0 + k, 0xFFDDEEF0 + k);
            ok("release", m[i]->ReleaseSync(i || k < 2 ? 1 : 3));
        }
    WaitForSingleObject(has, 10000);
    const ULONGLONG began = GetTickCount64();
    HRESULT e = m[1]->AcquireSync(0, 300);
    const ULONGLONG took = GetTickCount64() - began;
    printf(" the first does not get it: %08lx, waited as long as it said: %d\n", e, took >= 280 && took < 3000);
    SetEvent(end);
    WaitForSingleObject(pi.hProcess, 10000);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    e = m[1]->AcquireSync(0, 5000);
    printf(" the second has ended with %lu, and its mutex is: %08lx\n", code, e);
    ctx->ClearState();
    for (int i = 0; i < 2; ++i) m[i]->Release(), t[i]->Release();
    plain->Release();
    ctx->Flush();
    CloseHandle(plain_handle);
    for (HANDLE x : h) CloseHandle(x);
    D3D11_TEXTURE2D_DESC d = {W, H, 1, 1, formats[0], {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
    if (!ok("another texture", dev->CreateTexture2D(&d, nullptr, &t[0]))) return 1;
    draw(t[0], formats[0], 0xFF112233, 0xFF445566);
    look(t[0], formats[0]);
    return 0;
}
