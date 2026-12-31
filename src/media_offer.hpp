#pragma once
#include "virtual_display.hpp"
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace fit::apple::media {

inline std::string be16(uint16_t n) { return {char(n >> 8), char(n)}; }
inline std::string be32(uint32_t n) { return be16(n >> 16) + be16(n); }
inline std::string be64(uint64_t n) { return be32(n >> 32) + be32(n); }
inline uint16_t u16(std::string_view s, size_t pos) {
    return (uint8_t(s.at(pos)) << 8) | uint8_t(s.at(pos + 1));
}
inline uint32_t u32(std::string_view s, size_t pos) {
    return (uint32_t(u16(s, pos)) << 16) | u16(s, pos + 2);
}

using Master = std::array<uint8_t, 46>;
struct Keys {
    uint32_t ssrc;
    Master send, receive;
    Keys();
    ~Keys();
};
std::string display(DisplayMode mode, unsigned refreshHz, bool dynamic);
std::string configuration(int width, int height, const Keys& sound, const Keys& video, bool hevc);

} // namespace fit::apple::media
