// A window and the screen as programs record and share them (Windows.Graphics.Capture): the colours of a window while another one covers it,
// a new picture when it changes and none while it does not, its size when that changes, its end, and the same for the screen; what is asked
// for wrongly, and what comes from something that was closed.
#include <initguid.h>

#include "../../../driver/capture/winrt.hpp"

#include <activation.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <roapi.h>
#include <stdio.h>
#include <winstring.h>

using namespace capture;
extern "C" HRESULT WINAPI CreateDirect3D11DeviceFromDXGIDevice(IDXGIDevice *, IInspectable **);

static COLORREF g_left = RGB(255, 0, 0), g_right = RGB(0, 255, 0);
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_ERASEBKGND) return 1;
    if (m != WM_PAINT) return DefWindowProcW(w, m, wp, lp);
    PAINTSTRUCT p;
    HDC dc = BeginPaint(w, &p);
    RECT r;
    GetClientRect(w, &r);
    const bool cover = GetWindowLongPtrW(w, GWLP_USERDATA);
    for (int i = 0; i < 2; ++i) {
        RECT half = {i ? 100 : 0, 0, i ? r.right : 100, r.bottom};
        HBRUSH b = CreateSolidBrush(cover ? RGB(0, 0, 0) : i ? g_right : g_left);
        FillRect(dc, &half, b);
        DeleteObject(b);
    }
    EndPaint(w, &p);
    return 0;
}
static HWND window(const wchar_t *title, int x, int y, int w, int h, bool cover) {
    HWND r = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"captured", title, WS_POPUP, x, y, w, h, nullptr, nullptr, nullptr, nullptr);
    BOOL yes = TRUE;
    DwmSetWindowAttribute(r, DWMWA_TRANSITIONS_FORCEDISABLED, &yes, sizeof yes);
    SetWindowLongPtrW(r, GWLP_USERDATA, cover);
    ShowWindow(r, SW_SHOWNOACTIVATE);
    UpdateWindow(r);
    return r;
}
static void pump(int ms) {
    const ULONGLONG until = GetTickCount64() + ms;
    for (MSG m; GetTickCount64() < until; Sleep(5))
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
}

struct Told : IHandler {  // counts
    const GUID id;
    volatile LONG count = 0;
    DWORD thread = 0;
    explicit Told(const GUID &i) : id(i) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID i, void **out) override {
        return IsEqualIID(i, IID_IUnknown) || IsEqualIID(i, IID_IAgileObject) || IsEqualIID(i, id) ? (*out = this, S_OK) : (*out = nullptr, E_NOINTERFACE);
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE Invoke(IInspectable *, IInspectable *) override {
        thread = GetCurrentThreadId();
        InterlockedIncrement(&count);
        return S_OK;
    }
};

template <typename T>
static T *factory(const wchar_t *name, REFIID id) {
    HSTRING h;
    WindowsCreateString(name, lstrlenW(name), &h);
    T *t = nullptr;
    HRESULT hr = RoGetActivationFactory(h, id, (void **)&t);
    if (FAILED(hr)) printf("%ls: %08lx\n", name, hr);
    WindowsDeleteString(h);
    return t;
}
static void close(IUnknown *what) {
    IClosable *c = nullptr;
    if (!what || FAILED(what->QueryInterface(kClosable, (void **)&c))) return;
    c->Close();
    c->Release();
}

static ID3D11Device *g_device;
static ID3D11DeviceContext *g_context;
static IInspectable *g_winrt;

static const char *name_of(const BYTE *p) {
    static char other[32];
    static const struct { const char *name; BYTE b, g, r; } all[] = {{"red", 0, 0, 255}, {"green", 0, 255, 0}, {"blue", 255, 0, 0}, {"yellow", 0, 255, 255}, {"black", 0, 0, 0}};
    for (auto &c : all)
        if (p[0] == c.b && p[1] == c.g && p[2] == c.r) return p[3] == 255 ? c.name : p[3] ? "sheer" : "nothing";
    return sprintf(other, "%02x%02x%02x", p[2], p[1], p[0]), other;
}
// The colours of the newest frame at two places, once they are those: the picture can come in more than one step.
static IDirect3D11CaptureFrame *frame(IDirect3D11CaptureFramePool *pool, int ms) {
    for (const ULONGLONG until = GetTickCount64() + ms; GetTickCount64() < until; pump(10)) {
        IDirect3D11CaptureFrame *f = nullptr;
        if (SUCCEEDED(pool->TryGetNextFrame(&f)) && f) return f;
    }
    return nullptr;
}
static int g_others;  // within 32 pixels below and right of the first place: of another colour than there
static bool look(IDirect3D11CaptureFramePool *pool, const char *what, POINT a, const char *at_a, POINT b, const char *at_b) {
    char line[200] = "no frame";
    for (const ULONGLONG until = GetTickCount64() + 3000; GetTickCount64() < until;) {
        IDirect3D11CaptureFrame *f = frame(pool, 500);
        if (!f) continue;
        IDirect3DSurface *s = nullptr;
        IDirect3DDxgiInterfaceAccess *access = nullptr;
        ID3D11Texture2D *t = nullptr, *copy = nullptr;
        SizeInt32 size{};
        f->get_ContentSize(&size);
        f->get_Surface(&s);
        s->QueryInterface(kDxgiInterfaceAccess, (void **)&access);
        HRESULT hr = access->GetInterface(__uuidof(ID3D11Texture2D), (void **)&t);
        if (FAILED(hr)) return printf("  the texture: %08lx\n", hr), false;
        D3D11_TEXTURE2D_DESC d;
        t->GetDesc(&d);
        D3D11_TEXTURE2D_DESC e = d;
        e.Usage = D3D11_USAGE_STAGING, e.BindFlags = 0, e.CPUAccessFlags = D3D11_CPU_ACCESS_READ, e.MiscFlags = 0;
        g_device->CreateTexture2D(&e, nullptr, &copy);
        g_context->CopyResource(copy, t);
        D3D11_MAPPED_SUBRESOURCE m{};
        g_context->Map(copy, 0, D3D11_MAP_READ, 0, &m);
        const char *names[2];
        char kept[32];
        for (int i = 0; i < 2; ++i) {
            const POINT p = i ? b : a;
            names[i] = p.x < (LONG)d.Width && p.y < (LONG)d.Height ? name_of((const BYTE *)m.pData + p.y * m.RowPitch + p.x * 4) : "outside";
            if (!i) names[0] = strcpy(kept, names[0]);
        }
        g_others = 0;
        for (LONG y = a.y; y < a.y + 32 && y < (LONG)d.Height; ++y)
            for (LONG x = a.x; x < a.x + 32 && x < (LONG)d.Width; ++x)
                g_others += *(const DWORD *)((const BYTE *)m.pData + y * m.RowPitch + x * 4) != *(const DWORD *)((const BYTE *)m.pData + a.y * m.RowPitch + a.x * 4);
        const bool there = !strcmp(names[0], at_a) && !strcmp(names[1], at_b);
        if (d.Width > 1000) sprintf(line, "%s and %s", names[0], names[1]);  // the screen's size is not the same everywhere
        else sprintf(line, "%s and %s, %dx%d in %ux%u, format %u", names[0], names[1], size.Width, size.Height, d.Width, d.Height, d.Format);
        g_context->Unmap(copy, 0);
        copy->Release(), t->Release(), access->Release(), s->Release();
        close(f);
        f->Release();
        if (there) break;
    }
    if (what) printf("  %s: %s\n", what, line);
    return true;
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    SetProcessDPIAware();
    RoInitialize(RO_INIT_MULTITHREADED);
    WNDCLASSW c{};
    c.lpfnWndProc = proc;
    c.lpszClassName = L"captured";
    c.hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW);
    RegisterClassW(&c);
    SetCursorPos(600, 500);  // not over any of them

    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &g_device, nullptr, &g_context);
    IDXGIDevice *dxgi = nullptr;
    if (SUCCEEDED(hr)) hr = g_device->QueryInterface(__uuidof(IDXGIDevice), (void **)&dxgi);
    if (SUCCEEDED(hr)) hr = CreateDirect3D11DeviceFromDXGIDevice(dxgi, &g_winrt);
    printf("device: %08lx\n", hr);

    auto sessions = factory<IGraphicsCaptureSessionStatics>(L"Windows.Graphics.Capture.GraphicsCaptureSession", kSessionStatics);
    auto items = factory<IGraphicsCaptureItemInterop>(L"Windows.Graphics.Capture.GraphicsCaptureItem", kItemInterop);
    auto pools = factory<IDirect3D11CaptureFramePoolStatics2>(L"Windows.Graphics.Capture.Direct3D11CaptureFramePool", kFramePoolStatics2);
    auto pools_here = factory<IDirect3D11CaptureFramePoolStatics>(L"Windows.Graphics.Capture.Direct3D11CaptureFramePool", kFramePoolStatics);
    if (!sessions || !items || !pools || !pools_here) return 1;
    boolean yes = 0;
    hr = sessions->IsSupported(&yes);
    printf("supported: %08lx %d\n", hr, yes);

    HWND w = window(L"A window to record", 40, 40, 200, 120, false);
    HWND child = CreateWindowExW(0, L"Static", L"", WS_CHILD | WS_VISIBLE, 190, 0, 10, 10, w, nullptr, nullptr, nullptr);
    IGraphicsCaptureItem *item = nullptr, *screen = nullptr, *none = nullptr;
    printf("no window: %08lx\n", items->CreateForWindow(nullptr, kItem, (void **)&none));
    printf("a window in another: %08lx\n", items->CreateForWindow(child, kItem, (void **)&none));
    printf("no monitor: %08lx\n", items->CreateForMonitor(nullptr, kItem, (void **)&none));
    DestroyWindow(child);
    hr = items->CreateForWindow(w, kItem, (void **)&item);
    SizeInt32 size{};
    HSTRING name = nullptr;
    if (FAILED(hr)) return printf("the window: %08lx\n", hr), 1;
    item->get_Size(&size);
    item->get_DisplayName(&name);
    printf("the window: %08lx, %ls, %dx%d\n", hr, WindowsGetStringRawBuffer(name, nullptr), size.Width, size.Height);
    Told gone(kClosedHandler), arrived(kFrameHandler), arrived_here(kFrameHandler);
    INT64 token = 0;
    printf("its end is told of: %08lx\n", item->add_Closed(&gone, &token));

    IDirect3D11CaptureFramePool *pool = nullptr;
    printf("a format without alpha: %08lx\n", pools->CreateFreeThreaded(g_winrt, DXGI_FORMAT_B8G8R8X8_UNORM, 2, size, &pool));
    printf("no size: %08lx\n", pools->CreateFreeThreaded(g_winrt, DXGI_FORMAT_B8G8R8A8_UNORM, 2, {0, 0}, &pool));
    hr = pools->CreateFreeThreaded(g_winrt, DXGI_FORMAT_B8G8R8A8_UNORM, 2, size, &pool);
    printf("a pool: %08lx\n", hr);
    IGraphicsCaptureSession *session = nullptr;
    printf("a session for nothing: %08lx\n", pool->CreateCaptureSession(nullptr, &session));
    hr = pool->CreateCaptureSession(item, &session);
    printf("a session: %08lx\n", hr);
    IGraphicsCaptureSession2 *two = nullptr;
    IGraphicsCaptureSession3 *three = nullptr;
    session->QueryInterface(kSession2, (void **)&two);
    session->QueryInterface(kSession3, (void **)&three);
    boolean cursor = 0, border = 0;
    two->get_IsCursorCaptureEnabled(&cursor);
    three->get_IsBorderRequired(&border);
    printf("with the pointer: %d, with a border: %d\n", cursor, border);
    two->put_IsCursorCaptureEnabled(false);
    pool->add_FrameArrived(&arrived, &token);
    IDirect3D11CaptureFrame *f = nullptr;
    hr = pool->TryGetNextFrame(&f);
    printf("before the start: %08lx %s\n", hr, f ? "a frame" : "nothing");
    printf("start: %08lx\n", session->StartCapture());
    look(pool, "the window", {50, 60}, "red", {150, 60}, "green");
    pump(100);
    printf("  told: %s, on %s thread\n", arrived.count ? "yes" : "no", arrived.thread == GetCurrentThreadId() ? "this" : "another");
    HWND cover = window(L"A cover", 30, 30, 260, 180, true);
    g_left = RGB(0, 0, 255);
    InvalidateRect(w, nullptr, FALSE);
    look(pool, "another colour, and covered", {50, 60}, "blue", {150, 60}, "green");
    while ((f = frame(pool, 500))) close(f), f->Release();
    const LONG before = arrived.count;
    pump(700);
    printf("  while nothing changes: %s\n", arrived.count == before ? "no frame" : "frames");
    SetWindowPos(w, nullptr, 0, 0, 300, 160, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    g_right = RGB(255, 255, 0);
    InvalidateRect(w, nullptr, FALSE);
    look(pool, "larger than the pool", {50, 60}, "blue", {150, 60}, "yellow");
    item->get_Size(&size);
    printf("  the window: %dx%d\n", size.Width, size.Height);
    printf("  a larger pool: %08lx\n", pool->Recreate(g_winrt, DXGI_FORMAT_B8G8R8A8_UNORM, 2, size));
    g_right = RGB(0, 255, 0);
    InvalidateRect(w, nullptr, FALSE);
    look(pool, "all of it", {50, 150}, "blue", {290, 150}, "green");
    printf("  without the pointer: %s\n", g_others ? "something is there" : "one colour");
    DestroyWindow(cover);
    SetCursorPos(40 + 20, 40 + 20);
    two->put_IsCursorCaptureEnabled(true);
    for (int i = 0; i < 20 && !g_others; ++i) {
        SetCursorPos(40 + 20 + i % 2, 40 + 20);
        look(pool, nullptr, {10, 10}, "blue", {290, 150}, "green");
    }
    printf("  with the pointer: %s\n", g_others ? "it is there" : "one colour");
    SetCursorPos(600, 500);
    close(session);
    printf("start what was closed: %08lx\n", session->StartCapture());
    close(pool);
    printf("a frame from what was closed: %08lx\n", pool->TryGetNextFrame(&f));

    MONITORINFO m{};
    m.cbSize = sizeof m;
    HMONITOR monitor = MonitorFromWindow(w, MONITOR_DEFAULTTOPRIMARY);
    GetMonitorInfoW(monitor, &m);
    hr = items->CreateForMonitor(monitor, kItem, (void **)&screen);
    if (FAILED(hr)) return printf("the screen: %08lx\n", hr), 1;
    screen->get_Size(&size);
    printf("the screen: %08lx, all of it: %d\n", hr, size.Width == m.rcMonitor.right - m.rcMonitor.left && size.Height == m.rcMonitor.bottom - m.rcMonitor.top);
    printf("a pool for this thread: %08lx\n", pools_here->Create(g_winrt, DXGI_FORMAT_B8G8R8A8_UNORM, 1, size, &pool));
    pool->add_FrameArrived(&arrived_here, &token);
    pool->CreateCaptureSession(screen, &session);
    session->QueryInterface(kSession2, (void **)&two);
    two->put_IsCursorCaptureEnabled(false);
    session->StartCapture();
    look(pool, "the window on it", {40 + 50, 40 + 60}, "blue", {40 + 250, 40 + 60}, "green");
    pump(100);
    printf("  told: %s, on %s thread\n", arrived_here.count ? "yes" : "no", arrived_here.thread == GetCurrentThreadId() ? "this" : "another");
    close(session);
    close(pool);

    // With a queue of its own, which is what programs for the Windows Runtime have, and every control of theirs.
    struct { DWORD size; int thread, apartment; } options = {12, 2 /*DQTYPE_THREAD_CURRENT*/, 0};
    void *controller = nullptr;
    auto make = (HRESULT(WINAPI *)(decltype(options), void **))GetProcAddress(LoadLibraryW(L"CoreMessaging.dll"), "CreateDispatcherQueueController");
    printf("a queue: %08lx\n", make(options, &controller));
    Told queued(kFrameHandler);
    printf("a pool: %08lx\n", pools_here->Create(g_winrt, DXGI_FORMAT_B8G8R8A8_UNORM, 1, size, &pool));
    pool->add_FrameArrived(&queued, &token);
    pool->CreateCaptureSession(screen, &session);
    session->StartCapture();
    for (int i = 0; i < 30 && !queued.count; ++i) pump(100);
    printf("  told: %s, on %s thread\n", queued.count ? "yes" : "no", queued.thread == GetCurrentThreadId() ? "this" : "another");
    close(session);
    close(pool);

    DestroyWindow(w);
    for (int i = 0; i < 30 && !gone.count; ++i) pump(100);
    printf("the window is gone: told %ld times\n", gone.count);
    return 0;
}
