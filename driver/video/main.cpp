// A private codec process for one Windows process. Only the kernel maps the
// transfer area alongside us. The request socket closes when the guest exits.
#include "client.hpp"
#include <errno.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <string.h>
#include <unistd.h>

namespace pntvideo {
void handle(Request& r, uint8_t* data);
}

int main(int argc, char** argv) {
    using namespace pntvideo;
    // No Binder pool, codec or transfer allocation is needed for this probe.
    if (argc == 2 && strcmp(argv[1], "--probe") == 0) return platform_available() ? 0 : 1;
    if (argc != 1 || !platform_available()) return 1;
    struct stat st{};
    if (fstat(kMemory, &st) != 0 || st.st_size != kCapacity) return 1;
    void* memory = mmap(nullptr, kCapacity, PROT_READ | PROT_WRITE, MAP_SHARED, kMemory, 0);
    if (memory == MAP_FAILED) return 1;
    close(kMemory);
    for (;;) {
        Request r;
        ssize_t n = recv(kSocket, &r, sizeof r, MSG_TRUNC);
        if (n < 0 && errno == EINTR) continue;
        if (n != sizeof r || r.magic != kMagic || r.data || r.bytes > kCapacity) break;
        r.result = Error;
        handle(r, static_cast<uint8_t*>(memory));
        do n = send(kSocket, &r, sizeof r, MSG_NOSIGNAL); while (n < 0 && errno == EINTR);
        if (n != sizeof r) break;
    }
    munmap(memory, kCapacity);
    return 0;
}
