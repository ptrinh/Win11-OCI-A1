#pragma once

#include "../../../driver/common/video.hpp"
#include "../nt.hpp"

namespace pn::win32k {

NTSTATUS video_escape(u64 address, u32 size);
void video_shutdown();

}  // namespace pn::win32k
