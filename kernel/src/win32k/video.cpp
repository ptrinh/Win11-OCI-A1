// One synchronous decoder connection per Windows process. Only the daemon uses MediaCodec.
#include "video.hpp"

#include <fcntl.h>
#include <linux/memfd.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>

#include "../log.hpp"
#include "../spawn.hpp"
#include "../thread.hpp"
#include "../vm.hpp"

namespace pn::win32k {

using namespace ::pntvideo;

namespace {

using Clock = std::chrono::steady_clock;
static_assert(kSocket == 3 && kMemory == 4);  // exec_daemon in spawn.cpp

// A different guest thread can free or protect the buffer while the codec runs.
// Check the Windows protection and require an exact, fault-safe host copy.
bool copy_guest(u64 address, void* local, size_t size, bool write) {
    if (!address || !AddressSpace::get().accessible(address, size, write)) return false;
    if (write) about_to_write(address, size);
    iovec here{local, size}, there{gp<void>(address), size};
    ssize_t n;
    do {
        n = write ? process_vm_writev(getpid(), &here, 1, &there, 1, 0)
                  : process_vm_readv(getpid(), &here, 1, &there, 1, 0);
    } while (n < 0 && errno == EINTR);
    return n == static_cast<ssize_t>(size);
}

bool ready(int fd, short events, Clock::time_point until) {
    pollfd p{fd, events, 0};
    for (;;) {
        const auto ms = std::chrono::ceil<std::chrono::milliseconds>(until - Clock::now()).count();
        if (ms <= 0) return false;
        int n = poll(&p, 1, static_cast<int>(ms));
        if (n < 0 && errno == EINTR) continue;
        // A peer can close just after sending its final reply.
        return n > 0 && (p.revents & events);
    }
}

bool exchange(int fd, const Request& request, Request& reply) {
    const auto until = Clock::now() + std::chrono::seconds(10);
    ssize_t n;
    do {
        n = send(fd, &request, sizeof request, MSG_DONTWAIT | MSG_NOSIGNAL);
    } while (n < 0 && (errno == EINTR || errno == EAGAIN) && ready(fd, POLLOUT, until));
    if (n != sizeof request) return false;

    iovec io{&reply, sizeof reply};
    msghdr msg{};
    msg.msg_iov = &io;
    msg.msg_iovlen = 1;
    do {
        if (!ready(fd, POLLIN, until)) return false;
        n = recvmsg(fd, &msg, MSG_DONTWAIT);
    } while (n < 0 && (errno == EINTR || errno == EAGAIN));
    return n == sizeof reply && !(msg.msg_flags & (MSG_TRUNC | MSG_CTRUNC));
}

struct Descriptor {
    int fd;
    ~Descriptor() { if (fd >= 0) ::close(fd); }
};

struct Connection {
    int socket = -1;
    void* memory = MAP_FAILED;
    std::unordered_map<u32, u32> decoders;  // guest id -> id within this daemon

    ~Connection() {
        if (socket >= 0) {
            shutdown(socket, SHUT_RDWR);
            ::close(socket);
        }
        if (memory != MAP_FAILED) munmap(memory, kCapacity);
    }

    NTSTATUS start() {
        if (!video_available()) return st::NOT_SUPPORTED;
        Descriptor mem{static_cast<int>(syscall(SYS_memfd_create, "pntvideo", MFD_CLOEXEC | MFD_ALLOW_SEALING))};
        if (mem.fd < 0 || ftruncate(mem.fd, kCapacity) != 0 ||
            fcntl(mem.fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW) < 0) return st::NO_MEMORY;
        memory = mmap(nullptr, kCapacity, PROT_READ | PROT_WRITE, MAP_SHARED, mem.fd, 0);
        if (memory == MAP_FAILED) return st::NO_MEMORY;
        int sv[2];
        if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) != 0) return st::INSUFFICIENT_RESOURCES;
        socket = sv[0];
        Descriptor peer{sv[1]};
        const int pid = spawn_video({peer.fd, mem.fd, log_fd()});
        if (pid <= 0) return st::UNSUCCESSFUL;
        PN_INFO("[video] daemon started, process %d", pid);
        return st::SUCCESS;
    }
};

std::mutex g_video_mu;
std::unique_ptr<Connection> g_video;
bool g_probe_known = false, g_probe_ok = false;
u32 g_last_id = 0;  // a restarted daemon may use its old numbers again

u32 nv12_size(const Request& r) {
    const u64 pixels = u64(r.width) * r.height;
    if (((r.width | r.height) & 1) || pixels > kCapacity * 2 / 3) return 0;
    return static_cast<u32>(pixels + pixels / 2);
}

bool valid_request(const Request& r) {
    if (r.magic != kMagic || r.bytes > kCapacity || (r.bytes && !r.data)) return false;
    if (r.op == Probe)
        return !r.id && !r.width && !r.height && !r.bytes && !r.data && !r.pts && !(r.flags & ~kAudio);
    bool audio = (r.flags & kAudio) != 0;
    if (r.op == Open) return !r.id && (audio ? audio_format(r.width, r.height) && r.bytes >= 2 && r.bytes <= 4096 : nv12_size(r));
    if (!r.id || (r.id & kAudio) != (r.flags & kAudio)) return false;
    switch (r.op) {
    case Input:
    case Output: return r.bytes != 0;
    case Drain:
    case Flush:
    case Close: return !r.bytes;
    default: return false;
    }
}

bool valid_reply(const Request& sent, const Request& r) {
    if (r.magic != kMagic || r.op != sent.op || r.data || r.result > Error || r.bytes > sent.bytes) return false;
    if (r.op == Probe)
        return r.flags == sent.flags && !r.id && !r.width && !r.height && !r.bytes && !r.pts &&
               (r.result == Ok || r.result == Error);
    if ((r.flags ^ sent.flags) & kAudio) return false;
    if (r.op == Open) return r.result == Ok ? r.id && (r.id & kAudio) == (sent.flags & kAudio) : r.result == Error && !r.id;
    if (r.id != sent.id) return false;
    if (r.result == End) return r.op == Output && !r.bytes;
    if (r.result == Again) return r.op == Input || (r.op == Output && !r.bytes) || r.op == Drain;
    if (r.op != Output || r.result != Ok) return true;
    if (sent.flags & kAudio) return audio_format(r.width, r.height) && r.bytes && !(r.bytes % (2 * r.height));
    return r.bytes && r.bytes == nv12_size(r);
}

}  // namespace

NTSTATUS video_escape(u64 address, u32 size) {
    if (size != sizeof(Request)) return st::INVALID_PARAMETER;
    Request request;
    auto& as = AddressSpace::get();
    if (!copy_guest(address, &request, sizeof request, false) || !as.writable(address, size)) return st::ACCESS_VIOLATION;
    if (!valid_request(request)) return st::INVALID_PARAMETER;
    const u64 data = request.data;
    const u32 id = request.id;
    if (request.op == Output) {
        if (!as.writable(data, request.bytes)) return st::ACCESS_VIOLATION;
        if (data < address + size && address < data + request.bytes) return st::INVALID_PARAMETER;
    } else if (request.bytes && !as.readable(data, request.bytes)) {
        return st::ACCESS_VIOLATION;
    }
    request.data = 0;
    request.result = Error;

    // The same lock protects the payload, both packets and the decoder table. No GPU or USER lock.
    std::lock_guard lock(g_video_mu);
    if (process().exiting.load()) return st::PROCESS_IS_TERMINATING;
    if (request.op == Probe && g_probe_known) {
        request.result = g_probe_ok ? Ok : Error;
        return copy_guest(address, &request, sizeof request, true) ? st::SUCCESS : st::ACCESS_VIOLATION;
    }
    if (request.op == Open || request.op == Probe) {
        if (g_video) {
            pollfd p{g_video->socket, 0, 0};
            if (poll(&p, 1, 0) > 0 && (p.revents & (POLLHUP | POLLERR | POLLNVAL))) g_video.reset();
        }
        if (!g_video) {
            auto connection = std::make_unique<Connection>();
            NTSTATUS status = connection->start();
            if (!nt_success(status)) return status;
            g_video = std::move(connection);
        }
    } else {
        if (!g_video) return st::INVALID_HANDLE;
        const auto it = g_video->decoders.find(id);
        if (it == g_video->decoders.end()) return st::INVALID_HANDLE;
        request.id = it->second;
    }
    if (request.op != Output && request.bytes && !copy_guest(data, g_video->memory, request.bytes, false)) {
        if (g_video->decoders.empty()) g_video.reset();
        return st::ACCESS_VIOLATION;
    }

    Request reply;
    if (!exchange(g_video->socket, request, reply) || !valid_reply(request, reply)) {
        // There is no sequence number. A late reply must never reach another request.
        g_video.reset();
        return st::IO_DEVICE_ERROR;
    }
    if (request.op == Probe) {
        g_probe_known = true;
        g_probe_ok = reply.result == Ok;
        if (g_video->decoders.empty()) g_video.reset();
        return copy_guest(address, &reply, sizeof reply, true) ? st::SUCCESS : st::ACCESS_VIOLATION;
    }
    reply.data = data;
    if (request.op == Open && reply.result == Ok) {
        for (const auto& decoder : g_video->decoders) {
            if (decoder.second == reply.id) {
                g_video.reset();
                return st::IO_DEVICE_ERROR;
            }
        }
        do g_last_id = ((g_last_id + 1) & ~kAudio) | (request.flags & kAudio);
        while (!(g_last_id & ~kAudio) || g_video->decoders.contains(g_last_id));
        g_video->decoders.emplace(g_last_id, reply.id);
        reply.id = g_last_id;
    } else {
        reply.id = id;
        // The daemon releases the affected decoder on a codec error, too.
        if (request.op == Close || reply.result == Error) g_video->decoders.erase(id);
        if (request.op == Output && reply.result == Ok && !copy_guest(data, g_video->memory, reply.bytes, true))
            return st::ACCESS_VIOLATION;
    }
    if (g_video->decoders.empty()) g_video.reset();
    if (!copy_guest(address, &reply, sizeof reply, true)) {
        if (request.op == Open && reply.result == Ok) {
            // The guest lost its return buffer during Open. Undo just this decoder.
            Request close{.op = Close, .id = g_video->decoders.at(reply.id), .flags = request.flags & kAudio};
            Request result;
            g_video->decoders.erase(reply.id);
            if (g_video->decoders.empty() || !exchange(g_video->socket, close, result) || !valid_reply(close, result))
                g_video.reset();
        }
        return st::ACCESS_VIOLATION;
    }
    return st::SUCCESS;
}

void video_shutdown() {
    // exit_process may already have parked the lock owner. In that case _exit closes
    // the socket and drops the mapping, and the daemon sees EOF.
    std::unique_lock lock(g_video_mu, std::try_to_lock);
    if (lock) g_video.reset();
}

}  // namespace pn::win32k
