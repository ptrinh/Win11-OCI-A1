// The device that gives pictures of windows and of the screen, \Device\PntCapture: driver/common/capture.hpp.
#pragma once
#include "../nt.hpp"

namespace pn {

NTSTATUS capture_ioctl(u32 code, u64 in, u32 in_len, u64 out, u32 out_len, u64& info);

}  // namespace pn
