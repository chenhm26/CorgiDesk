#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace fit::apple {

class AdaptiveTiles {
public:
    static constexpr int encoding = 1011;
    // Tables and refinements that skip all tiles do not publish a picture.
    bool decode(std::span<const uint8_t> body, std::span<uint32_t> pixels,
                int width, int height, int x, int y, int w, int h);
    void resize(int width, int height);

private:
    struct Tile {
        std::array<int8_t, 64> y{};
        int8_t cb{}, cr{};
        uint8_t precision{};
        bool coded{};
        uint32_t generation{};
        int source = -1, sourcePixel{};
    };
    struct Entry {
        std::array<int8_t, 64> y{};
        std::array<int8_t, 15> cr{};
        std::array<int8_t, 20> cb{};
    };

    std::array<uint8_t, 64> luma{}, chroma{};
    bool ready{};
    int width{}, height{}, across{};
    uint32_t generation{};
    std::vector<Tile> records;
    std::vector<Entry> cache;
    unsigned written{}, drawn{};
    struct Picture;
};

} // namespace fit::apple
