// How the library for Windows.Graphics.Capture (driver/capture, a Windows DLL) gets the picture of a window or of the screen from the
// kernel (kernel/src/nt/capture.cpp): one request to the device \Device\PntCapture, which waits until there is a new one.
#pragma once
#include <stdint.h>

namespace capture {

constexpr uint32_t kRead = 0x223000;  // CTL_CODE(FILE_DEVICE_UNKNOWN, 0xC00, METHOD_BUFFERED, FILE_ANY_ACCESS)

enum State : uint32_t {
    kNew,     // there is a picture, in `pixels` if it has the room
    kSame,    // nothing has changed in all that time
    kHidden,  // the window does not show: it is minimized, for example
    kGone,    // there is no such window any more
};

// {Request} in, {Picture} out.
struct Request {
    uint64_t window;  // 0: the screen
    uint64_t seen;    // the `number` of the last picture, 0: none
    uint64_t pixels;  // where it goes: BGRA, without space between the rows
    uint32_t room;    // for how many pixels
    uint32_t wait;    // for a new one, in milliseconds
};
struct Picture {
    uint64_t number;
    uint32_t state;
    int32_t left, top;  // where it is on the screen
    int32_t width, height;
    uint32_t reserved;
};

}  // namespace capture
