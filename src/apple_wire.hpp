#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace fit::apple {

inline constexpr std::string_view greeting = "RFB 003.889\n";

// One queue per direction. Inspect a length first and consume only complete messages.
class Buffer {
public:
    static constexpr size_t bulkThreshold = 1024 * 1024;
    size_t size() const { return bytes.size() - first; }
    uint64_t pos() const { return consumed; }
    bool hasData(size_t n) const { return n <= size(); }

    // Leave room for a trailing record without doubling the allocation.
    // Only temporary bulk messages opt in, never normal screen updates.
    void prepareBulk(size_t total) {
        if (total < bulkThreshold) return;
        if (total > limit) throw std::length_error("Apple message buffer limit exceeded");
        if (first) compact();
        bytes.reserve(std::min(limit, total + 64 * 1024));
        releaseOnDrain = true;
    }

    const uint8_t* peek(size_t n, size_t offset = 0) const {
        if (offset > size() || n > size() - offset) throw std::out_of_range("Incomplete Apple message");
        return bytes.data() + first + offset;
    }
    uint16_t peekU16(size_t offset = 0) const {
        auto p = peek(2, offset);
        return uint16_t(p[0] << 8 | p[1]);
    }
    uint32_t peekU32(size_t offset = 0) const {
        auto p = peek(4, offset);
        return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
    }
    void skip(size_t n) {
        if (!hasData(n)) throw std::out_of_range("Incomplete Apple message");
        consumed += n;
        first += n;
        if (first == bytes.size()) {
            bytes.clear();
            first = 0;
            if (releaseOnDrain) {
                std::vector<uint8_t>{}.swap(bytes);
                releaseOnDrain = false;
            }
        }
    }
    uint8_t readU8() { auto value = *peek(1); skip(1); return value; }
    uint16_t readU16() { auto value = peekU16(); skip(2); return value; }
    uint32_t readU32() { auto value = peekU32(); skip(4); return value; }
    void readBytes(void* dest, size_t n) {
        if (n) std::memcpy(dest, peek(n), n);
        skip(n);
    }

    void writeU8(uint8_t n) { reserveSpace(1); bytes.push_back(n); }
    void writeU16(uint16_t n) { writeU8(n >> 8); writeU8(n); }
    void writeU32(uint32_t n) { writeU16(n >> 16); writeU16(n); }
    void writeBytes(const uint8_t* data, size_t n) {
        reserveSpace(n);
        if (n) bytes.insert(bytes.end(), data, data + n);
    }
    void pad(size_t n) {
        reserveSpace(n);
        bytes.insert(bytes.end(), n, 0);
    }

private:
    // A 31 MiB compressed rectangle plus headers and a partial next record.
    static constexpr size_t limit = 32 * 1024 * 1024;

    void compact() {
        bytes.erase(bytes.begin(), bytes.begin() + first);
        first = 0;
    }

    void reserveSpace(size_t n) {
        if (n > limit - size()) throw std::length_error("Apple message buffer limit exceeded");
        if (first && (first >= bytes.size() / 2 || n > limit - bytes.size())) compact();
    }

    std::vector<uint8_t> bytes;
    size_t first{};
    uint64_t consumed{};
    bool releaseOnDrain{};
};

} // namespace fit::apple
