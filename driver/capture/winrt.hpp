// The interfaces of Windows.Graphics.Capture and what belongs to them, as Windows' metadata describe them: the headers that come with
// zig have none of them. For pntcapture.dll (capture.cpp) and the test of it (tests/guest/src/capture.cpp).
#pragma once
#include <windows.h>

#include <hstring.h>
#include <inspectable.h>

#define PNT_ID(name, a, b, c, d, e, f, g, h, i, j, k) inline constexpr GUID name = {a, b, c, {d, e, f, g, h, i, j, k}}

namespace capture {

struct SizeInt32 { INT32 Width, Height; };
struct RectInt32 { INT32 X, Y, Width, Height; };
struct SurfaceDescription { INT32 Width, Height, Format, SampleCount, SampleQuality; };

// Windows.Foundation
struct IClosable : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE Close() = 0;
};
PNT_ID(kClosable, 0x30D5A829, 0x7FA4, 0x4026, 0x83, 0xBB, 0xD7, 0x5B, 0xAE, 0x4E, 0xA9, 0x9E);

// TypedEventHandler<sender, Object>, for each of the two senders with an identifier of its own.
struct IHandler : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Invoke(IInspectable* sender, IInspectable* arguments) = 0;
};
PNT_ID(kFrameHandler, 0x51A947F7, 0x79CF, 0x5A3E, 0xA3, 0xA5, 0x12, 0x89, 0xCF, 0xA6, 0xDF, 0xE8);
PNT_ID(kClosedHandler, 0xE9C610C0, 0xA68C, 0x5BD9, 0x80, 0x21, 0x85, 0x89, 0x34, 0x6E, 0xEE, 0xE2);

// Windows.System
struct IDispatcherQueueHandler : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Invoke() = 0;
};
PNT_ID(kDispatcherQueueHandler, 0xDFA2DC9C, 0x1A2D, 0x4917, 0x98, 0xF2, 0x93, 0x9A, 0xF1, 0xD6, 0xE0, 0xC8);
struct IDispatcherQueue : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE CreateTimer(IInspectable** out) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryEnqueue(IDispatcherQueueHandler* what, boolean* done) = 0;
};
PNT_ID(kDispatcherQueue, 0x603E88E4, 0xA338, 0x4FFE, 0xA4, 0x57, 0xA5, 0xCF, 0xB9, 0xCE, 0xB8, 0x99);
struct IDispatcherQueueStatics : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE GetForCurrentThread(IDispatcherQueue** out) = 0;
};
PNT_ID(kDispatcherQueueStatics, 0xA96D83D7, 0x9371, 0x4517, 0x92, 0x45, 0xD0, 0x82, 0x4A, 0xC1, 0x2C, 0x74);

// Windows.Graphics.DirectX.Direct3D11
struct IDirect3DSurface : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Description(SurfaceDescription* out) = 0;
};
PNT_ID(kDirect3DSurface, 0x0BF4A146, 0x13C1, 0x4694, 0xBE, 0xE3, 0x7A, 0xBF, 0x15, 0xEA, 0xF5, 0x86);
struct IDirect3DDxgiInterfaceAccess : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetInterface(REFIID id, void** out) = 0;
};
PNT_ID(kDxgiInterfaceAccess, 0xA9B3D012, 0x3DF2, 0x4EE3, 0xB8, 0xD1, 0x86, 0x95, 0xF4, 0x57, 0xD3, 0xC1);

// Windows.Graphics.Capture
struct IGraphicsCaptureItem : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_DisplayName(HSTRING* out) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Size(SizeInt32* out) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_Closed(IHandler* handler, INT64* token) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_Closed(INT64 token) = 0;
};
PNT_ID(kItem, 0x79C3F95B, 0x31F7, 0x4EC2, 0xA4, 0x64, 0x63, 0x2E, 0xF5, 0xD3, 0x07, 0x60);
struct IGraphicsCaptureItemInterop : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE CreateForWindow(HWND window, REFIID id, void** out) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateForMonitor(HMONITOR monitor, REFIID id, void** out) = 0;
};
PNT_ID(kItemInterop, 0x3628E81B, 0x3CAC, 0x4C60, 0xB7, 0xF4, 0x23, 0xCE, 0x0E, 0x0C, 0x33, 0x56);
struct IGraphicsCaptureItemStatics : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE CreateFromVisual(IInspectable* visual, IGraphicsCaptureItem** out) = 0;
};
PNT_ID(kItemStatics, 0xA87EBEA5, 0x457C, 0x5788, 0xAB, 0x47, 0x0C, 0xF1, 0xD3, 0x63, 0x7E, 0x74);
struct IGraphicsCaptureItemStatics2 : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE TryCreateFromWindowId(UINT64 window, IGraphicsCaptureItem** out) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryCreateFromDisplayId(UINT64 monitor, IGraphicsCaptureItem** out) = 0;
};
PNT_ID(kItemStatics2, 0x3B92ACC9, 0xE584, 0x5862, 0xBF, 0x5C, 0x9C, 0x31, 0x6C, 0x6D, 0x2D, 0xBB);

struct IGraphicsCaptureSession : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE StartCapture() = 0;
};
PNT_ID(kSession, 0x814E42A9, 0xF70F, 0x4AD7, 0x93, 0x9B, 0xFD, 0xDC, 0xC6, 0xEB, 0x88, 0x0D);
struct IGraphicsCaptureSession2 : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_IsCursorCaptureEnabled(boolean* out) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsCursorCaptureEnabled(boolean value) = 0;
};
PNT_ID(kSession2, 0x2C39AE40, 0x7D2E, 0x5044, 0x80, 0x4E, 0x8B, 0x67, 0x99, 0xD4, 0xCF, 0x9E);
struct IGraphicsCaptureSession3 : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_IsBorderRequired(boolean* out) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsBorderRequired(boolean value) = 0;
};
PNT_ID(kSession3, 0xF2CDD966, 0x22AE, 0x5EA1, 0x95, 0x96, 0x3A, 0x28, 0x93, 0x44, 0xC3, 0xBE);
struct IGraphicsCaptureSession4 : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_DirtyRegionMode(INT32* out) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_DirtyRegionMode(INT32 value) = 0;
};
PNT_ID(kSession4, 0xAE99813C, 0xC257, 0x5759, 0x8E, 0xD0, 0x66, 0x8C, 0x9B, 0x55, 0x7E, 0xD4);
struct IGraphicsCaptureSession5 : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_MinUpdateInterval(INT64* out) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_MinUpdateInterval(INT64 value) = 0;
};
PNT_ID(kSession5, 0x67C0EA62, 0x1F85, 0x5061, 0x92, 0x5A, 0x23, 0x9B, 0xE0, 0xAC, 0x09, 0xCB);
struct IGraphicsCaptureSession6 : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_IncludeSecondaryWindows(boolean* out) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IncludeSecondaryWindows(boolean value) = 0;
};
PNT_ID(kSession6, 0xD7419236, 0xBE20, 0x5E9F, 0xBC, 0xD6, 0xC4, 0xE9, 0x8F, 0xD6, 0xAF, 0xDC);
struct IGraphicsCaptureSession7 : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_ConfigurationIteration(UINT64* out) = 0;
};
PNT_ID(kSession7, 0x82D1AA4D, 0x4366, 0x543E, 0xA6, 0xD0, 0xA4, 0x80, 0x5E, 0x6B, 0xCF, 0x2C);
struct IGraphicsCaptureSessionStatics : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE IsSupported(boolean* out) = 0;
};
PNT_ID(kSessionStatics, 0x2224A540, 0x5974, 0x49AA, 0xB2, 0x32, 0x08, 0x82, 0x53, 0x6F, 0x4C, 0xB5);

struct IDirect3D11CaptureFrame : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Surface(IDirect3DSurface** out) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_SystemRelativeTime(INT64* out) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_ContentSize(SizeInt32* out) = 0;
};
PNT_ID(kFrame, 0xFA50C623, 0x38DA, 0x4B32, 0xAC, 0xF3, 0xFA, 0x97, 0x34, 0xAD, 0x80, 0x0E);
struct IDirect3D11CaptureFrame2 : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_DirtyRegions(IInspectable** out) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_DirtyRegionMode(INT32* out) = 0;
};
PNT_ID(kFrame2, 0x37869CFA, 0x2B48, 0x5EBF, 0x9A, 0xFB, 0xDF, 0xFD, 0x80, 0x5D, 0xEF, 0xDB);
struct IDirect3D11CaptureFrame3 : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_ConfigurationIteration(UINT64* out) = 0;
};
PNT_ID(kFrame3, 0x71616DC8, 0xFEA5, 0x5741, 0xA3, 0xD8, 0x59, 0x1A, 0xCC, 0x39, 0xA9, 0xEE);
struct IDirect3D11CaptureFramePool : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE Recreate(IInspectable* device, INT32 format, INT32 buffers, SizeInt32 size) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryGetNextFrame(IDirect3D11CaptureFrame** out) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_FrameArrived(IHandler* handler, INT64* token) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_FrameArrived(INT64 token) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateCaptureSession(IGraphicsCaptureItem* item, IGraphicsCaptureSession** out) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_DispatcherQueue(IDispatcherQueue** out) = 0;
};
PNT_ID(kFramePool, 0x24EB6D22, 0x1975, 0x422E, 0x82, 0xE7, 0x78, 0x0D, 0xBD, 0x8D, 0xDF, 0x24);
struct IDirect3D11CaptureFramePoolStatics : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE Create(IInspectable* device, INT32 format, INT32 buffers, SizeInt32 size, IDirect3D11CaptureFramePool** out) = 0;
};
PNT_ID(kFramePoolStatics, 0x7784056A, 0x67AA, 0x4D53, 0xAE, 0x54, 0x10, 0x88, 0xD5, 0xA8, 0xCA, 0x21);
struct IDirect3D11CaptureFramePoolStatics2 : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE CreateFreeThreaded(IInspectable* device, INT32 format, INT32 buffers, SizeInt32 size, IDirect3D11CaptureFramePool** out) = 0;
};
PNT_ID(kFramePoolStatics2, 0x589B103F, 0x6BBC, 0x5DF5, 0xA9, 0x91, 0x02, 0xE2, 0x8B, 0x3B, 0x66, 0xD5);

}  // namespace capture
