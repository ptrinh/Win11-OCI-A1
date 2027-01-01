// Direct3D 12 (by WARP) and Direct3D 9: each draws a few frames in a window. Looks at the pixels that
// the program reads back and at those that arrive in the window.
#include <windows.h>
#include <initguid.h>
#include <d3d12.h>
#include <d3d9.h>
#include <d3dcompiler.h>
#include <dxgi1_4.h>
#include <stdio.h>

#define CK(x) \
    do { \
        HRESULT hr_ = (x); \
        if (FAILED(hr_)) { \
            printf("%s: %08lx\n", #x, hr_); \
            return 1; \
        } \
    } while (0)

static HWND make(const char* title) {
    RECT r = {0, 0, 320, 240};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, 0);
    HWND h = CreateWindowA("direct3d", title, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, r.right - r.left, r.bottom - r.top, 0, 0, 0, 0);
    GetClientRect(h, &r);
    printf("%s: client area %ldx%ld\n", title, r.right, r.bottom);
    return h;
}
static void look(HWND h, int x, int y) {
    HDC dc = GetDC(h);
    printf("  pixel %d,%d is %06lx\n", x, y, GetPixel(dc, x, y));
    ReleaseDC(h, dc);
}

// The left half in a colour the program gives, the right half blue; what is not covered stays green.
static const char kShaders[] =
    "cbuffer C : register(b0) { float4 colour; };"
    "float4 vs(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3 : -1, i == 2 ? 3 : -1, 0, 1); }"
    "float4 ps(float4 p : SV_Position) : SV_Target { return p.x < 160 ? colour : float4(0, 0, 1, 1); }";

static int direct3d12() {
    HWND h = make("Direct3D 12");
    IDXGIFactory4* f;
    IDXGIAdapter* warp;
    ID3D12Device* d;
    CK(CreateDXGIFactory2(0, IID_PPV_ARGS(&f)));
    CK(f->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    CK(D3D12CreateDevice(warp, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&d)));
    ID3D12CommandQueue* q;
    D3D12_COMMAND_QUEUE_DESC qd = {};
    CK(d->CreateCommandQueue(&qd, IID_PPV_ARGS(&q)));
    DXGI_SWAP_CHAIN_DESC1 sd = {320, 240, DXGI_FORMAT_R8G8B8A8_UNORM, FALSE, {1, 0}, DXGI_USAGE_RENDER_TARGET_OUTPUT, 2, DXGI_SCALING_STRETCH, DXGI_SWAP_EFFECT_FLIP_DISCARD};
    IDXGISwapChain1* sc1;
    IDXGISwapChain3* sc;
    CK(f->CreateSwapChainForHwnd(q, h, &sd, nullptr, nullptr, &sc1));
    CK(sc1->QueryInterface(IID_PPV_ARGS(&sc)));

    ID3D12DescriptorHeap* heap;
    D3D12_DESCRIPTOR_HEAP_DESC hd = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2};
    CK(d->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap)));
    ID3D12Resource* frame[2];
    D3D12_CPU_DESCRIPTOR_HANDLE view[2];
    for (int i = 0; i < 2; ++i) {
        CK(sc->GetBuffer(i, IID_PPV_ARGS(&frame[i])));
        view[i] = heap->GetCPUDescriptorHandleForHeapStart();
        view[i].ptr += i * d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        d->CreateRenderTargetView(frame[i], nullptr, view[i]);
    }
    D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC bd = {D3D12_RESOURCE_DIMENSION_BUFFER, 0, 1280 * 240, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    ID3D12Resource* back;
    CK(d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&back)));

    ID3DBlob *vs, *ps, *sig;
    CK(D3DCompile(kShaders, sizeof kShaders - 1, 0, 0, 0, "vs", "vs_5_0", 0, 0, &vs, 0));
    CK(D3DCompile(kShaders, sizeof kShaders - 1, 0, 0, 0, "ps", "ps_5_0", 0, 0, &ps, 0));
    D3D12_ROOT_PARAMETER rp = {};
    rp.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rp.Constants.Num32BitValues = 4;
    D3D12_ROOT_SIGNATURE_DESC rs = {1, &rp};
    CK(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &sig, 0));
    ID3D12RootSignature* root;
    CK(d->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&root)));
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd = {};
    pd.pRootSignature = root;
    pd.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    pd.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    pd.BlendState.RenderTarget[0].RenderTargetWriteMask = 15;
    pd.SampleMask = ~0u;
    pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = 1;
    pd.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    pd.SampleDesc.Count = 1;
    ID3D12PipelineState* pso;
    CK(d->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&pso)));

    ID3D12CommandAllocator* al;
    ID3D12GraphicsCommandList* l;
    ID3D12Fence* fence;
    CK(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&al)));
    CK(d->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, al, nullptr, IID_PPV_ARGS(&l)));
    CK(l->Close());
    CK(d->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    HANDLE done = CreateEventW(0, 0, 0, 0);
    const int frames = 30;
    for (int n = 1; n <= frames; ++n) {
        CK(al->Reset());
        CK(l->Reset(al, pso));
        UINT i = sc->GetCurrentBackBufferIndex();
        D3D12_RESOURCE_BARRIER b = {};
        b.Transition = {frame[i], 0, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET};
        l->ResourceBarrier(1, &b);
        const float green[4] = {0, 1, 0, 1}, colour[4] = {1, n == frames ? 0.5f : 0, 0, 1};
        l->ClearRenderTargetView(view[i], green, 0, nullptr);
        D3D12_VIEWPORT vp = {0, 0, 320, 240, 0, 1};
        D3D12_RECT upper = {0, 0, 320, 120};
        l->SetGraphicsRootSignature(root);
        l->SetGraphicsRoot32BitConstants(0, 4, colour, 0);
        l->RSSetViewports(1, &vp);
        l->RSSetScissorRects(1, &upper);
        l->OMSetRenderTargets(1, &view[i], FALSE, nullptr);
        l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        l->DrawInstanced(3, 1, 0, 0);
        b.Transition = {frame[i], 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE};
        l->ResourceBarrier(1, &b);
        D3D12_TEXTURE_COPY_LOCATION to = {back, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT}, from = {frame[i], D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        to.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, 320, 240, 1, 1280};
        l->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        b.Transition = {frame[i], 0, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT};
        l->ResourceBarrier(1, &b);
        CK(l->Close());
        ID3D12CommandList* lists[] = {l};
        q->ExecuteCommandLists(1, lists);
        CK(sc->Present(0, 0));
        CK(q->Signal(fence, n));
        CK(fence->SetEventOnCompletion(n, done));
        if (WaitForSingleObject(done, 10000)) {
            printf("  frame %d is not done\n", n);
            return 1;
        }
    }
    const unsigned long long drawn = fence->GetCompletedValue();
    // The queue's clock: its timestamps count at the frequency it says, and the calibration says when one was, by the
    // processor's counter.
    UINT64 hz = 0, gpu_then = 0, cpu_then = 0;
    LARGE_INTEGER before, after, counter_hz;
    CK(q->GetTimestampFrequency(&hz));
    QueryPerformanceFrequency(&counter_hz);
    QueryPerformanceCounter(&before);
    CK(q->GetClockCalibration(&gpu_then, &cpu_then));
    QueryPerformanceCounter(&after);
    ID3D12QueryHeap* stamps;
    D3D12_QUERY_HEAP_DESC sh = {D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 2, 0};
    CK(d->CreateQueryHeap(&sh, IID_PPV_ARGS(&stamps)));
    D3D12_RESOURCE_DESC td = {D3D12_RESOURCE_DIMENSION_BUFFER, 0, 16, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    ID3D12Resource* times;
    CK(d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&times)));
    for (int n = 0; n < 2; ++n) {
        CK(al->Reset());
        CK(l->Reset(al, nullptr));
        l->EndQuery(stamps, D3D12_QUERY_TYPE_TIMESTAMP, n);
        if (n) l->ResolveQueryData(stamps, D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, times, 0);
        CK(l->Close());
        ID3D12CommandList* lists[] = {l};
        q->ExecuteCommandLists(1, lists);
        CK(q->Signal(fence, frames + 1 + n));
        CK(fence->SetEventOnCompletion(frames + 1 + n, done));
        if (WaitForSingleObject(done, 10000)) return printf("  the timestamps are not done\n"), 1;
        if (!n) Sleep(200);
    }
    UINT64* t;
    CK(times->Map(0, nullptr, (void**)&t));
    const double apart = hz ? double(t[1] - t[0]) / double(hz) : 0;
    // The first timestamp was taken just after the calibration: both clocks say so.
    const double by_queue = hz ? double(INT64(t[0] - gpu_then)) / double(hz) : -1, by_counter = double(after.QuadPart - INT64(cpu_then)) / double(counter_hz.QuadPart);
    printf("  timestamps 200 ms apart: %s\n", apart >= 0.19 && apart < 2 ? "that far" : "NOT THAT FAR");
    printf("  calibration: %s, %s\n", INT64(cpu_then) >= before.QuadPart && INT64(cpu_then) <= after.QuadPart ? "at the time of the call" : "AT ANOTHER TIME",
           by_queue > -0.05 && by_queue < 2 && by_counter < 0.05 ? "the timestamps go on from it" : "THE TIMESTAMPS ARE ELSEWHERE");

    DWORD* p;
    CK(back->Map(0, nullptr, (void**)&p));
    printf("  %llu frames; read back %08lx %08lx %08lx\n", drawn, p[60 * 320 + 80], p[60 * 320 + 240], p[180 * 320 + 80]);
    look(h, 80, 60);
    look(h, 240, 60);
    look(h, 80, 180);
    DestroyWindow(h);
    return 0;
}

static int direct3d9() {
    HWND h = make("Direct3D 9");
    IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (!d3d) return printf("  no Direct3D 9\n"), 1;
    D3DPRESENT_PARAMETERS pp = {};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    pp.hDeviceWindow = h;
    IDirect3DDevice9* d;
    CK(d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, h, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &d));
    IDirect3DTexture9* t;
    CK(d->CreateTexture(2, 2, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t, nullptr));
    D3DLOCKED_RECT lr;
    CK(t->LockRect(0, &lr, nullptr, 0));
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x) ((DWORD*)((char*)lr.pBits + y * lr.Pitch))[x] = x ? 0xFF0000FF : 0xFFFF8000;
    CK(t->UnlockRect(0));
    struct { float x, y, z, w; DWORD colour; float u, v; } quad[4] = {
        {0, 0, 0.5f, 1, ~0u, 0, 0}, {320, 0, 0.5f, 1, ~0u, 1, 0}, {0, 120, 0.5f, 1, ~0u, 0, 1}, {320, 120, 0.5f, 1, ~0u, 1, 1}};
    for (int n = 0; n < 5; ++n) {
        CK(d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF00FF00, 1, 0));
        CK(d->BeginScene());
        CK(d->SetTexture(0, t));
        CK(d->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1));
        CK(d->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT));
        CK(d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof quad[0]));
        CK(d->EndScene());
        if (n == 4) {
            IDirect3DSurface9 *target, *copy;
            CK(d->GetRenderTarget(0, &target));
            CK(d->CreateOffscreenPlainSurface(320, 240, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &copy, nullptr));
            CK(d->GetRenderTargetData(target, copy));
            CK(copy->LockRect(&lr, nullptr, D3DLOCK_READONLY));
            auto at = [&](int x, int y) { return ((DWORD*)((char*)lr.pBits + y * lr.Pitch))[x] & 0xFFFFFF; };
            printf("  read back %06lx %06lx %06lx\n", at(80, 60), at(240, 60), at(80, 180));
            CK(copy->UnlockRect());
        }
        CK(d->Present(nullptr, nullptr, nullptr, nullptr));
    }
    look(h, 80, 60);
    look(h, 240, 60);
    look(h, 80, 180);
    DestroyWindow(h);
    return 0;
}

int main(int n, char** a) {
    WNDCLASSA wc = {};
    wc.lpfnWndProc = DefWindowProcA;
    wc.lpszClassName = "direct3d";
    RegisterClassA(&wc);
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (n < 2 || a[1][0] == '1')
        if (direct3d12()) return 1;
    if (n < 2 || a[1][0] == '9') return direct3d9();
    return 0;
}
