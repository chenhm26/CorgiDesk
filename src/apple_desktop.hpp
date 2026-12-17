#pragma once

#include "apple_tiles.hpp"
#include "session.hpp"

#include "apple_wire.hpp"
#include <zlib.h>
#include <map>

namespace fit::apple {

// Stateful codecs and metadata for one Apple Standard session.
class Desktop {
public:
    Desktop() = default;
    ~Desktop();
    Desktop(const Desktop&) = delete;
    Desktop& operator=(const Desktop&) = delete;

    enum class Result { Wait, Metadata, Cursor, Layout, Image };
    Result read(Buffer& in, int encoding, const Box& r);
    static void checkSize(Point dimensions);
    void resize(Point dimensions, bool video);
    CursorImage cursor;
    Point size{}, layoutSize{};
    std::vector<uint32_t> pixels;
    double scale = 1.0;
    bool singleDisplay{}, unicodeHexInput{};
    Picture picture;

private:
    int rawRow{};
    AdaptiveTiles tiles;
    z_stream z{};
    bool inflating{};
    std::map<uint32_t, CursorImage> shapes;
    Result cursorImage(Buffer& in, const Box& r);
    Result layout(Buffer& in);
    void lossless(std::span<const uint8_t> data, const Box& r);
};

} // namespace fit::apple
