// Apple Standard mode. Adapted from remotex's MIT-licensed decoder
// (c) 2026 Andrew Chen. See licenses/remotex-MIT.txt.
#include "apple_tiles.hpp"

#include <algorithm>
#include <stdexcept>

namespace fit::apple {
namespace {

using Plane = std::array<int16_t, 64>;
using Samples = std::array<uint8_t, 64>;
using Pixels = std::array<uint32_t, 64>;
using Bytes = std::span<const uint8_t>;

struct Block {
    Plane y{}, cb{}, cr{};
};

void require(bool ok) {
    if (!ok) throw std::runtime_error("Invalid Apple Adaptive rectangle");
}

class Bits {
public:
    explicit Bits(Bytes input) : bytes(input) {}

    int get(unsigned count) {
        while (held < count) {
            require(!bytes.empty());
            window = (window << 8) | bytes.front();
            bytes = bytes.subspan(1);
            held += 8;
        }
        held -= count;
        return (window >> held) & ((1u << count) - 1);
    }

    bool bit() { return get(1) != 0; }

    int repeat() {
        if (!bit()) return 1;
        int length = get(4);
        if (length < 15) return length + 2;
        int n = get(8);
        if (n & 128) n = (n & 127) | (get(8) << 7);
        if (n & 16384) n = (n & 16383) | (get(8) << 14);
        return n + 17;
    }

    int unary(int limit) {
        int n = 0;
        while (bit()) require(++n <= limit);
        return n;
    }

    int number() {
        int n = unary(38);
        int v = n < 3 ? (1 << n) + get(n) : 8 * (n - 2) + get(3);
        if (!n && !bit()) return 0;
        return bit() ? -v : v;
    }

private:
    Bytes bytes;
    uint32_t window{};
    unsigned held{};
};

// JPEG zig-zag order and T.81 K.5 default luminance AC codebook.
constexpr int zig[64] = {
     0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};

int symbol(Bits& bits) {
    static constexpr int lengths[] = {0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 125};
    static constexpr uint8_t codes[162] = {
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07,
    0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0,
    0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28,
    0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49,
    0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69,
    0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89,
    0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7,
    0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5,
    0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2,
    0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
    0xf9, 0xfa,
    };
    int code = 0, start = 0;
    for (int n : lengths) {
        code = code * 2 + bits.get(1);
        if (code < n) return codes[start + code];
        code -= n;
        start += n;
    }
    throw std::runtime_error("Invalid Apple Adaptive Huffman code");
}

int lowBits(int precision, int k) {
    if (precision < 15) return k < precision ? 3 : 4;
    return k < precision ? 1 : 3;
}

// A full tile keeps its chroma DC and a coarse luminance plane. The Mac
// transmits the missing low bits later if this area stops changing.
void coefficients(Bits& bits, Plane& y, int precision) {
    int k = 1;
    while (k < 64) {
        int v;
        if (bits.bit()) {
            bool early = k < 6;
            int n = bits.unary(early ? 32 : 18);
            if (early) v = n < 4 ? 2 + 4 * n + bits.get(2) : 18 + 8 * (n - 4) + bits.get(3);
            else v = n < 2 ? (2 << n) + bits.get(n + 1) : 8 * (n - 1) + bits.get(3);
            if (bits.bit()) v = -v;
        } else {
            int type = bits.get(2);
            if (type == 1) {
                if (!bits.bit()) break;
                int run = bits.get(2) + 3;
                if (run == 6) {
                    int extra;
                    do {
                        extra = bits.get(3);
                        run += extra;
                        require(k + run < 64);
                    } while (extra == 7);
                }
                k += run;
                continue;
            }
            v = type == 0 ? 0 : type == 2 ? 1 : -1;
        }
        y[k] = static_cast<int16_t>(v * (1 << lowBits(precision, k)));
        ++k;
    }
}

int fineValue(Bits& bits, int base, int count) {
    if (base) {
        int extra = bits.get(count);
        return static_cast<int8_t>(base < 0 ? base - extra : base + extra);
    }
    if (count == 1) return bits.bit() ? (bits.bit() ? -1 : 1) : 0;
    return static_cast<int8_t>(bits.number());
}

void refineChroma(Bits& bits, Plane& plane, int base, int count) {
    plane[0] = fineValue(bits, base, 1);
    for (int k = 1; k <= std::min(count, 64); ++k) {
        int code = symbol(bits), size = code & 15;
        k += code >> 4;
        if (!size) {
            if (code != 0xf0) break;
            continue;
        }
        int value = bits.get(size);
        if (value < (1 << (size - 1))) value += 1 - (1 << size);
        plane[std::min(k, 63)] = static_cast<int16_t>(value);
    }
}

// Two passes of the JPEG integer inverse transform. Keep the rounding
// between passes and use wide intermediates for untrusted coefficients.
using Line = std::array<int64_t, 8>;
Line transform(const Line& v) {
    const auto sum = (v[2] + v[6]) * 4433;
    const auto a = (v[0] + v[4]) * 8192, b = (v[0] - v[4]) * 8192;
    const auto c = sum - v[6] * 15137, d = sum + v[2] * 6270;
    const auto p = (v[7] + v[1]) * -7373, q = (v[5] + v[3]) * -20995;
    const auto common = (v[7] + v[3] + v[5] + v[1]) * 9633;
    const auto r = common - (v[7] + v[3]) * 16069, s = common - (v[5] + v[1]) * 3196;
    const auto t0 = v[7] * 2446 + p + r, t1 = v[5] * 16819 + q + s;
    const auto t2 = v[3] * 25172 + q + r, t3 = v[1] * 12299 + p + s;
    return {a + d + t3, b + c + t2, b - c + t1, a - d + t0,
            a - d - t0, b - c - t1, b + c - t2, a + d - t3};
}

uint8_t sample(int64_t v) {
    int signed10 = static_cast<int>((v + 512) & 1023) - 512;
    return static_cast<uint8_t>(std::clamp(signed10 + 128, 0, 255));
}

Samples inverse(const Plane& plane, const Samples& table) {
    Samples pixels;
    if (std::all_of(plane.begin() + 1, plane.end(), [](int v) { return v == 0; })) {
        pixels.fill(sample((plane[0] * table[0] + 4) >> 3));
        return pixels;
    }
    std::array<Line, 8> columns{}, rows;
    for (int i = 0; i < 64; ++i)
        columns[zig[i] % 8][zig[i] / 8] = plane[i] * table[zig[i]];
    for (int x = 0; x < 8; ++x) {
        Line col = transform(columns[x]);
        for (int y = 0; y < 8; ++y) rows[y][x] = (col[y] + 1024) >> 11;
    }
    for (int y = 0; y < 8; ++y) {
        Line row = transform(rows[y]);
        for (int x = 0; x < 8; ++x) pixels[y * 8 + x] = sample((row[x] + 131072) >> 18);
    }
    return pixels;
}

uint32_t rgb(int y, int cb, int cr) {
    cb -= 128;
    cr -= 128;
    auto channel = [y](int offset) { return std::clamp(y + ((offset + 32768) >> 16), 0, 255); };
    return 0xff000000u | (channel(91881 * cr) << 16) |
           (channel(-46802 * cr - 22554 * cb) << 8) | channel(116130 * cb);
}

uint32_t color(Bits& bits) {
    int y = bits.get(8), cb = bits.get(6) * 4, cr = bits.get(6) * 4;
    return rgb(y, cb, cr);
}

void mask(Bits& bits, Pixels& pixels, uint32_t on, uint32_t off) {
    int rows = bits.get(8);
    for (int row = 0; row < 8; ++row) {
        int pattern = rows & (128 >> row) ? 255 : bits.get(8);
        for (int col = 0; col < 8; ++col)
            pixels[row * 8 + col] = (pattern & (128 >> col)) ? on : off;
    }
}

} // namespace

struct AdaptiveTiles::Picture {
    AdaptiveTiles& state;
    std::span<uint32_t> pixels;
    Bytes body;
    Pixels output{};
    Block previous{};
    Tile* last{};
    int before{};
    uint32_t single = 0xff000000, first = 0xffffffff, second = 0xfffed5b5;

    void paint(const Block& block) {
        Samples y = inverse(block.y, state.luma);
        Samples cb = inverse(block.cb, state.chroma);
        Samples cr = inverse(block.cr, state.chroma);
        for (int i = 0; i < 64; ++i) output[i] = rgb(y[i], cb[i], cr[i]);
    }

    void coarse(Bits& bits, Tile& tile) {
        if (bits.bit()) {
            if (last) tile = *last;
        } else {
            bool keep = bits.bit();
            tile.precision = body[bits.bit() ? 2 : 1];
            if (!keep) {
                previous.cb[0] = (previous.cb[0] / 2 - bits.number()) * 2;
                previous.cr[0] = (previous.cr[0] / 2 - bits.number()) * 2;
            }
            previous.y[0] -= bits.number();
            std::fill(previous.y.begin() + 1, previous.y.end(), 0);
            coefficients(bits, previous.y, tile.precision);
            std::copy(previous.y.begin(), previous.y.end(), tile.y.begin());
            tile.cb = static_cast<int8_t>(previous.cb[0]);
            tile.cr = static_cast<int8_t>(previous.cr[0]);
            tile.coded = true;
        }
        last = &tile;
        paint(previous);
    }

    void refine(Bits& bits, const Tile& tile) {
        require(tile.coded);
        Block block;
        block.y[0] = tile.y[0];
        int count = bits.get(6) + 1;
        for (int k = 1; k < count; ++k)
            block.y[k] = fineValue(bits, tile.y[k], lowBits(tile.precision, k));
        refineChroma(bits, block.cr, tile.cr, body[1]);
        refineChroma(bits, block.cb, tile.cb, body[2]);
        paint(block);

        // Cache indices are one-based and roll over before 65000.
        if (state.written == 64999) state.written = 0;
        ++state.written;
        if (state.written > state.cache.size()) state.cache.emplace_back();
        Entry& entry = state.cache[state.written - 1];
        std::copy(block.y.begin(), block.y.end(), entry.y.begin());
        std::copy_n(block.cr.begin(), entry.cr.size(), entry.cr.begin());
        std::copy_n(block.cb.begin(), entry.cb.size(), entry.cb.begin());
    }

    bool cached(unsigned index) {
        if (!index || index > state.cache.size()) return false;
        state.drawn = index;
        const auto& entry = state.cache[index - 1];
        Block block;
        std::copy(entry.y.begin(), entry.y.end(), block.y.begin());
        std::copy(entry.cr.begin(), entry.cr.end(), block.cr.begin());
        std::copy(entry.cb.begin(), entry.cb.end(), block.cb.begin());
        paint(block);
        return true;
    }

    bool copy(int source, int destination) {
        if (source < 0 || source >= static_cast<int>(pixels.size())) return false;
        for (int j = 0; j < 8; ++j) {
            int from = source + j * state.width, to = destination + j * state.width;
            for (int i = 0; i < 8; ++i) {
                int offset = from + i;
                if (offset >= static_cast<int>(pixels.size())) offset = to + i;
                if (offset < static_cast<int>(pixels.size())) output[j * 8 + i] = pixels[offset];
            }
        }
        return true;
    }

    bool full(int command, Bits& bits, int index, int at) {
        Tile& tile = state.records[index];
        tile.generation = state.generation;
        tile.source = -1;
        tile.coded = false;
        switch (command) {
        case 0: output.fill(0xffffffff); break;
        case 1:
        case 2:
            tile.source = index - (command == 1 ? 1 : state.across);
            tile.sourcePixel = command == 1 ? before : at - 8 * state.width;
            return copy(tile.sourcePixel, at);
        case 3: mask(bits, output, 0xffffffff, 0xff000000); break;
        case 4:
            if (bits.bit()) {
                if (!bits.bit()) {
                    first = color(bits);
                    second = color(bits);
                }
                mask(bits, output, first, second);
            } else {
                if (!bits.bit()) single = color(bits);
                output.fill(single);
            }
            break;
        case 5: coarse(bits, tile); break;
        case 6: return cached(bits.get(16));
        case 7: return cached(state.drawn + 1);
        }
        return true;
    }

    bool partial(Bits& bits, int index, int at) {
        const Tile& tile = state.records[index];
        switch (bits.get(2)) {
        case 1:
            refine(bits, tile);
            return true;
        case 2:
            return tile.source >= 0 && state.records[tile.source].generation == tile.generation &&
                   copy(tile.sourcePixel, at);
        case 3: return cached(bits.bit() ? state.drawn + 1 : bits.get(16));
        default: return false;
        }
    }

    bool draw(int x, int y, int w, int h) {
        bool refining = body[0] == 1;
        require(body.size() >= (refining ? 3u : 6u));
        size_t data = 3;
        if (!refining) {
            data = (body[3] << 16) | (body[4] << 8) | body[5];
            require(data > 6 && data < body.size());
            ++state.generation;
        }
        Bits commands(refining ? Bytes{} : body.subspan(6, data - 6));
        Bits bits(body.subspan(data));
        if (!refining) commands.bit();
        int command = 0, remaining = 0;
        before = y * state.width + x;
        bool changed = false;
        for (int row = y; row < y + h; row += 8) {
            for (int col = x; col < x + w; col += 8) {
                int at = row * state.width + col;
                int index = (row / 8) * state.across + col / 8;
                if (!refining && !remaining) {
                    command = commands.get(3);
                    remaining = commands.repeat();
                }
                bool painted = refining ? partial(bits, index, at) : full(command, bits, index, at);
                if (!refining) --remaining;
                if (painted) {
                    changed = true;
                    for (int j = 0; j < std::min(8, y + h - row); ++j)
                        std::copy_n(output.data() + j * 8, std::min(8, x + w - col),
                                    pixels.data() + at + j * state.width);
                }
                before = at;
            }
        }
        if (!refining) require(commands.get(8) == 0x6d);
        require(bits.get(8) == 0x6d);
        if (refining) require(bits.get(16) == 0x7673);
        return changed;
    }
};

void AdaptiveTiles::resize(int w, int h) {
    require(w > 0 && h > 0 && w <= 16384 && h <= 16384 && int64_t(w) * h <= 40'000'000);
    width = w;
    height = h;
    across = (width + 7) / 8;
    // Positional records belong to this screen. Raw and Zlib sessions
    // never need them. Tables and cached tile IDs span the connection.
    records.clear();
}

bool AdaptiveTiles::decode(Bytes body, std::span<uint32_t> pixels, int w, int h,
                           int x, int y, int rw, int rh) {
    require(!body.empty());
    if (body[0] == 2) {
        require(body.size() == 129);
        std::copy_n(body.data() + 1, 64, luma.begin());
        std::copy_n(body.data() + 65, 64, chroma.begin());
        ready = true;
        return false;
    }
    require(body[0] <= 1 && ready);
    if (width != w || height != h) resize(w, h);
    require(rw > 0 && rh > 0 && x >= 0 && y >= 0 && x <= w - rw && y <= h - rh);
    require(pixels.size() == size_t(w) * h);
    if (records.empty()) records.resize(across * ((height + 7) / 8));
    return Picture{*this, pixels, body}.draw(x, y, rw, rh);
}

} // namespace fit::apple
