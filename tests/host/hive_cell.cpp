// Standalone host regression: c++ -std=c++20 tests/host/hive_cell.cpp -o hive-cell && ./hive-cell
#include "../../kernel/src/hive_cell.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>

int main() {
    std::array<uint8_t, 0x2000> hive{};
    unsigned checks = 0;
    auto check = [&](bool ok, const char* name) {
        if (!ok) { std::fprintf(stderr, "FAIL %s\n", name); std::exit(1); }
        ++checks;
    };
    auto put = [&](uint32_t off, uint32_t raw) {
        for (unsigned i = 0; i < 4; ++i) hive[0x1000 + off + i] = static_cast<uint8_t>(raw >> (i * 8));
    };
    auto reject = [&](uint32_t off, uint64_t size, const char* name) {
        uint32_t n = 123;
        check(!pn::hive_cell(hive.data(), size, off, &n) && n == 123, name);
    };
    auto size = hive.size();
    constexpr uint32_t off = 0x20;
    uint32_t n = 0;
    put(off, 0u - 88u);
    hive[0x1024] = 'n';
    check(pn::hive_cell(hive.data(), size, off, &n) == hive.data() + 0x1024 && n == 84, "allocated root-sized cell");
    check(*pn::hive_cell(hive.data(), size, off) == 'n', "optional length");
    put(off, 0u - 8u);
    check(pn::hive_cell(hive.data(), size, off, &n) == hive.data() + 0x1024 && n == 4, "smallest aligned cell");
    put(off, 0u - 0xFE0u);
    check(pn::hive_cell(hive.data(), size, off, &n) && n == 0xFDC, "cell ends exactly at file end");
    for (uint32_t raw : {0u, 8u, 88u, 0x7FFFFFFFu, 0x80000000u, 0u - 4u, 0u - 10u, 0u - 0xFE8u}) {
        put(off, raw);
        reject(off, size, "malformed/free cell size");
    }
    put(off, 0u - 88u);
    reject(off, 0x1023, "truncated size field");
    reject(off, 0x1077, "truncated cell data");
    reject(0xFFFFFFFFu, size, "nil cell index");
    reject(0xFFFFFFF8u, size, "large offset");
    reject(0x1000u, size, "offset at EOF");
    put(0x10, 0u - 8u);
    reject(0x10, size, "first bin header");
    put(0x81, 0u - 8u);
    reject(0x81, size, "unaligned cell offset");
    std::printf("PASS %u hive cell checks\n", checks);
}
