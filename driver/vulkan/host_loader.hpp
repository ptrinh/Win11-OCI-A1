// The host's Vulkan, as host.cpp needs it. It is apart since that has types of its own (gen/types.hpp), and not those of the host's headers.
#pragma once

using HostCall = void (*)();

bool host_start(bool draws);             // finds a driver, and makes an instance that has a physical device. draws: for a program, not to look only
bool host_counted();                     // the driver is one that was chosen, and that nothing has been drawn with yet: see vk_loader.cpp
void host_settle(bool drew);             // it has drawn something, or ends in order without
HostCall host_call(const char* name);    // of the instance
void* host_instance();
void host_describe();                    // for --probe
