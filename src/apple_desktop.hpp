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
    bool selectedScreenRemoved(uint32_t previous) const;
    DisplayKey displayKey() const;
    static void checkSize(Point dimensions);
    void resize(Point dimensions, bool video, bool tcpVirtual = false);
    void resetPicture();
    CursorImage cursor;
    Point size{}, layoutSize{}, logicalSize{};
    std::vector<uint32_t> pixels;
    double scale = 1.0;
    int displayCount{};
    bool singleDisplay{}, unicodeHexInput{};
    Picture picture;

private:
    uint64_t layoutRevision{};
    bool identifiable{};
    bool virtualDisplay{};
    int rawRow{};
    Point pendingTileEnd{};
    AdaptiveTiles tiles;
    z_stream z{};
    bool inflating{};
    std::map<uint32_t, CursorImage> shapes;
    Result cursorImage(Buffer& in, const Box& r);
    Result layout(Buffer& in);
    void lossless(std::span<const uint8_t> data, const Box& r);
};

} // namespace fit::apple
