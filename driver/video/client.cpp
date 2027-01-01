#include "client.hpp"
#include <windows.h>

namespace pntvideo {
namespace {
struct Escape {
    UINT adapter, device, type, flags;
    void* data;
    UINT size, context;
};
}

bool call(Request& r) {
    using Send = LONG (WINAPI*)(const Escape*);
    static const auto send = []() -> Send {
        HMODULE gdi = GetModuleHandleW(L"gdi32.dll");
        if (!gdi) gdi = LoadLibraryW(L"gdi32.dll");
        return gdi ? reinterpret_cast<Send>(GetProcAddress(gdi, "D3DKMTEscape")) : nullptr;
    }();
    Escape request{0x40000080, 0, 0, 0, &r, sizeof r, 0};
    r.result = Error;
    return send && send(&request) >= 0 && r.result != Error;
}

bool available(uint32_t flags) {
    if (flags & ~kAudio) return false;
    Request probe{.op = kProbeOperation, .flags = flags};
    return call(probe) && probe.magic == kMagic && probe.op == kProbeOperation && probe.result == Ok &&
           probe.flags == flags && !probe.id && !probe.bytes && !probe.data &&
           !probe.width && !probe.height && !probe.pts;
}

}  // namespace pntvideo
