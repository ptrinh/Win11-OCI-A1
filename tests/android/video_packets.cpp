// Host-side packet framing tests. No Windows, MediaCodec or game assets needed.
#include <cassert>
#include "../../driver/video/client.hpp"

int main() {
    using namespace pntvideo;
    using Bytes = std::vector<uint8_t>;
    const Bytes cfg{1, 66, 0, 30, 255, 225, 0, 2, 0x67, 66, 1, 0, 2, 0x68, 1};
    const Bytes sets{0, 0, 0, 1, 0x67, 66, 0, 0, 0, 1, 0x68, 1};
    Bytes out;
    unsigned len = 0;
    assert(avcc_header(cfg.data(), cfg.size(), out, len) && len == 4 && out == sets);
    assert(avcc_header(sets.data(), sets.size(), out, len) && len == 0 && out == sets);
    for (size_t i = 0; i < cfg.size(); ++i)
        assert(!avcc_header(cfg.data(), i, out, len) && out.empty());
    for (unsigned n = 1; n <= 4; ++n) {
        Bytes sample(n, 0);
        sample.back() = 2;
        sample.insert(sample.end(), {0x65, 42});
        assert(annex_b(sample.data(), sample.size(), out, n));
        assert((out == Bytes{0, 0, 0, 1, 0x65, 42}));
        sample.insert(sample.end(), n, 0);
        assert(!annex_b(sample.data(), sample.size(), out, n) && out.empty());
        sample.back() = 9;
        assert(!annex_b(sample.data(), sample.size(), out, n) && out.empty());
    }
    Bytes ambiguous(260, 0x55);
    ambiguous[0] = ambiguous[1] = ambiguous[3] = 0;
    ambiguous[2] = 1;
    assert(annex_b(ambiguous.data(), ambiguous.size(), out, 4));
    assert(out.size() == ambiguous.size() && out[3] == 1 && out[4] == 0x55);
    assert(annex_b(sets.data(), sets.size(), out, 4) && out == sets);
    assert(!annex_b(sets.data(), 4, out, 4));
    assert(!annex_b(sets.data(), kCapacity + 1, out, 0));
    assert(!annex_b(nullptr, 1, out, 1));
}
