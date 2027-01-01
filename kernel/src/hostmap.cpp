// Where memory of the kernel's own goes: above 4 GB, which are for Windows.
//
// Most Linux kernels give memory from the top of the address space downwards. Those of some Huawei phones begin at 0x10000 and go up, and
// the allocator of the C library, which takes gigabytes of addresses at once, then had everything below 4 GB before main() ran: 32-bit
// programs did not start, and the session had to go elsewhere. The linker sends every mmap of this program and of its C library through here
// (-Wl,--wrap=mmap). It runs before anything is set up, so it may use nothing that has a constructor.
#include <sys/mman.h>

#include <atomic>
#include <cerrno>

#include "nt.hpp"

extern "C" {
void* __real_mmap(void* at, size_t size, int prot, int flags, int fd, off_t offset);
void* __wrap_mmap(void* at, size_t size, int prot, int flags, int fd, off_t offset);
void* __wrap_mmap64(void* at, size_t size, int prot, int flags, int fd, off_t offset);
}

namespace {
constexpr pn::u64 kBelow = 1ull << 32;
// Below the stack and the vDSO of an address space of 39 bits, and above where Windows begins to look for room.
constexpr pn::u64 kFrom = 0x5000000000, kTo = 0x7800000000, kStep = 0x200000;
constinit std::atomic<pn::u64> g_next{kFrom};
constinit std::atomic<bool> g_upwards{false};  // this Linux has given low addresses

void* ask(void* at, size_t size, int prot, int flags, int fd, off_t offset) {
#ifdef POCKETNT_TEST_LOW_MMAP  // as on such a phone
    if (!at && !(flags & MAP_FIXED))
        for (pn::u64 low = 0x10000; low < kBelow; low += 0x10000)
            if (void* p = __real_mmap(reinterpret_cast<void*>(low), size, prot, flags | MAP_FIXED_NOREPLACE, fd, offset); p != MAP_FAILED) return p;
#endif
    return __real_mmap(at, size, prot, flags, fd, offset);
}
}  // namespace

void* __wrap_mmap(void* at, size_t size, int prot, int flags, int fd, off_t offset) {
    if (at || flags & (MAP_FIXED | MAP_FIXED_NOREPLACE)) return __real_mmap(at, size, prot, flags, fd, offset);
    void* low = MAP_FAILED;
    if (!g_upwards.load(std::memory_order_relaxed)) {
        low = ask(at, size, prot, flags, fd, offset);
        if (low == MAP_FAILED || reinterpret_cast<pn::u64>(low) >= kBelow) return low;
        g_upwards.store(true, std::memory_order_relaxed);
    }
    // Linux takes the address as a wish, and goes back to the bottom where there is no room.
    const pn::u64 room = (size + kStep - 1) / kStep * kStep;
    const int before = errno;
    for (int i = 0; i < 4096; ++i) {
        pn::u64 wish = g_next.fetch_add(room, std::memory_order_relaxed);
        if (wish + room > kTo) {
            g_next.compare_exchange_strong(wish += room, kFrom);  // from the start again: much of it is free by now
            continue;
        }
        void* p = __real_mmap(reinterpret_cast<void*>(wish), size, prot, flags | MAP_FIXED_NOREPLACE, fd, offset);
        if (p == MAP_FAILED && errno != EEXIST) return low != MAP_FAILED ? low : p;
        if (p == MAP_FAILED) continue;
        if (reinterpret_cast<pn::u64>(p) < kBelow) {  // a Linux before 4.17 does not know the flag
            munmap(p, size);
            continue;
        }
        if (low != MAP_FAILED) munmap(low, size);
        errno = before;
        return p;
    }
    return low != MAP_FAILED ? low : ask(at, size, prot, flags, fd, offset);
}

void* __wrap_mmap64(void* at, size_t size, int prot, int flags, int fd, off_t offset) { return __wrap_mmap(at, size, prot, flags, fd, offset); }
