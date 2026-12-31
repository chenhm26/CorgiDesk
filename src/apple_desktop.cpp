#include "apple_desktop.hpp"

#include <bit>
#include <algorithm>
#include <cmath>
#include <string_view>

namespace fit::apple {
using Result = Desktop::Result;

Desktop::~Desktop() {
    if (inflating) inflateEnd(&z);
}

void Desktop::checkSize(Point dimensions) {
    auto [w, h] = dimensions;
    if (w < 1 || h < 1 || w > 16384 || h > 16384 || int64_t(w) * h > 40'000'000)
        throw Failure::Size;
}

void Desktop::resize(Point dimensions, bool video, bool tcpVirtual) {
    checkSize(dimensions);
    size = dimensions;
    virtualDisplay = video || tcpVirtual;
    if (!video) resetPicture();
}

void Desktop::resetPicture() {
    // A same-size monitor switch also invalidates positional DCT records.
    pixels.assign(size_t(size.x) * size.y, 0);
    tiles.resize(size.x, size.y);
}

Result Desktop::cursorImage(Buffer& in, const Box& r) {
    if (!in.hasData(8)) return Result::Wait;
    auto length = in.peekU32(4);
    if (length > 1024 * 1024) throw Failure::Protocol;
    if (!in.hasData(8 + length)) return Result::Wait;
    auto id = in.readU32();
    in.skip(4);
    if (!length) {
        auto shape = shapes.find(id);
        if (shape == shapes.end()) return Result::Metadata;
        cursor = shape->second;
        return Result::Cursor;
    }

    auto data = in.peek(length);
    int w = r.width, h = r.height;
    if (w > 256 || h > 256 || !w || !h) {
        in.skip(length);
        return Result::Metadata;
    }
    // The Mac appends a separate alpha plane after the BGRA pixmap.
    int count = w * h;
    std::vector<uint8_t> raw(count * 5);
    uLongf bytes = static_cast<uLongf>(raw.size());
    int status = uncompress(raw.data(), &bytes, data, length);
    in.skip(length);
    if (status != Z_OK || bytes != raw.size()) return Result::Metadata;
    cursor.size = {w, h};
    cursor.hotspot = {std::min(w - 1, r.x), std::min(h - 1, r.y)};
    for (int i = 0; i < count; ++i) {
        std::swap(raw[4 * i], raw[4 * i + 2]);
        raw[4 * i + 3] = raw[count * 4 + i];
    }
    raw.resize(count * 4);
    cursor.rgba = std::move(raw);
    if (shapes.size() == 64 && !shapes.contains(id)) shapes.erase(shapes.begin());
    shapes[id] = cursor;
    return Result::Cursor;
}

Result Desktop::layout(Buffer& in) {
    if (!in.hasData(2)) return Result::Wait;
    int length = in.peekU16();
    if (!in.hasData(2 + length)) return Result::Wait;
    in.skip(2);
    // A single virtual display can report only its geometry. Preserve
    // the last known display list when this update omits the records.
    bool geometryOnly = virtualDisplay && (length == 10 || (length == 20 && in.peekU16(18) == 0));
    if (length < 20 && !geometryOnly) {
        in.skip(length);
        return Result::Metadata;
    }
    int version = in.readU16();
    Point logical{in.readU16(), in.readU16()};
    int w = in.readU16(), h = in.readU16();
    if (geometryOnly) {
        in.skip(length - 10);
        if (version != 5 || !w || !h || !logical.x || !logical.y ||
            logical.x == UINT16_MAX || logical.y == UINT16_MAX) return Result::Metadata;
        layoutSize = {w, h};
        logicalSize = logical;
        return Result::Layout;
    }
    uint32_t selected = in.readU32();
    in.skip(4);
    int count = in.readU16();
    if (version != 5 || !count || count > 25 || length != 20 + 56 * count || !w || !h) {
        in.skip(length - 20);
        return Result::Metadata;
    }
    layoutSize = {w, h};
    logicalSize = logical;
    displayCount = count;
    auto previous = std::move(picture.screens);
    picture.screens.clear();
    bool valid = true;
    picture.selected = selected == UINT32_MAX ? 0 : selected;
    singleDisplay = count == 1;
    scale = 1;
    double mainScale = 0;
    for (int i = 0; i < count; ++i) {
        in.skip(8);
        uint64_t value = uint64_t(in.readU32()) << 32;
        value |= in.readU32();
        double factor = std::bit_cast<double>(value);
        uint32_t id = in.readU32();
        in.skip(8);
        int top = in.readU16(), left = in.readU16();
        int bottom = in.readU16(), right = in.readU16();
        uint32_t flags = in.readU32();
        in.skip(16);
        if (count == 1 || (id && id == picture.selected)) {
            singleDisplay = true;
            if (factor >= 0.0625 && factor <= 1.0) scale = factor;
        }
        if ((flags & 2) && !(flags & 1)) continue; // Mirror of an existing display.
        if (flags & 1) mainScale = factor;
        if (!id || id == UINT32_MAX || bottom <= top || right <= left ||
            std::ranges::any_of(picture.screens, [id](auto& s) { return s.id == id; })) {
            valid = false;
            continue;
        }
        picture.screens.push_back({id, {right - left, bottom - top}, bool(flags & 1), {left, top}});
    }
    valid = valid && (!picture.selected ||
        std::ranges::find(picture.screens, picture.selected, &Picture::Screen::id) != picture.screens.end());
    // A primary with only mirrors still has one coordinate space. A
    // mirror's own scale must not affect input or the next scale request.
    if (!virtualDisplay && valid && !singleDisplay && !picture.selected &&
        picture.screens.size() == 1 && mainScale >= 0.0625 && mainScale <= 1.0) {
        singleDisplay = true;
        scale = mainScale;
    }
    if (!identifiable || !valid || previous != picture.screens) ++layoutRevision;
    identifiable = valid && !virtualDisplay && picture.screens.size() >= 2;
    return Result::Layout;
}

DisplayKey Desktop::displayKey() const {
    if (!identifiable) return {};
    return {layoutRevision, picture.selected};
}

bool Desktop::selectedScreenRemoved(uint32_t previous) const {
    return previous && !picture.selected && !picture.screens.empty() &&
           std::ranges::find(picture.screens, previous, &Picture::Screen::id) == picture.screens.end();
}

void Desktop::lossless(std::span<const uint8_t> data, const Box& r) {
    // One deflate context survives rectangle boundaries and display changes.
    if (!inflating) {
        if (inflateInit(&z) != Z_OK) throw Failure::Protocol;
        inflating = true;
    }
    z.next_in = const_cast<Bytef*>(data.data());
    z.avail_in = static_cast<uInt>(data.size());
    int rc = Z_OK;
    // Full-width rows are contiguous. Give zlib the complete destination
    // so back-references can read earlier rows directly from the image.
    const int rows = r.width == size.x ? r.height : 1;
    for (int y = r.y; y < r.y + r.height; y += rows) {
        z.next_out = reinterpret_cast<Bytef*>(pixels.data() + y * size.x + r.x);
        z.avail_out = r.width * rows * 4;
        rc = inflate(&z, Z_SYNC_FLUSH);
        if (z.avail_out || (rc != Z_OK && rc != Z_STREAM_END)) throw Failure::Protocol;
    }
    if (z.avail_in) {
        uint8_t guard;
        z.next_out = &guard;
        z.avail_out = 1;
        rc = inflate(&z, Z_SYNC_FLUSH);
        if (z.avail_in || !z.avail_out || (rc != Z_OK && rc != Z_STREAM_END)) throw Failure::Protocol;
    }
    if (rc == Z_STREAM_END && inflateReset(&z) != Z_OK) throw Failure::Protocol;
}

Result Desktop::read(Buffer& in, int encoding, const Box& r) {
    if (pendingTileEnd.x && encoding != 1105) throw Failure::Protocol;
    if (encoding == 1100) return Result::Metadata;
    if (encoding == 1104) return cursorImage(in, r);
    if (encoding == 1105) {
        auto previous = picture.selected;
        auto result = layout(in);
        if (pendingTileEnd.x && result != Result::Wait) {
            if (result != Result::Layout || !selectedScreenRemoved(previous) ||
                pendingTileEnd.x > layoutSize.x || pendingTileEnd.y > layoutSize.y)
                throw Failure::Protocol;
            pendingTileEnd = {};
        }
        return result;
    }
    if (encoding == 1101) {
        if (!in.hasData(10)) return Result::Wait;
        auto bytes = in.peekU16(8) * 28;
        if (!in.hasData(10 + bytes)) return Result::Wait;
        in.skip(10 + bytes);
        return Result::Metadata;
    }
    if (encoding == 1107 || encoding == 1109) {
        if (!in.hasData(2)) return Result::Wait;
        auto bytes = in.peekU16();
        if (!in.hasData(2 + bytes)) return Result::Wait;
        if (encoding == 1109) {
            // Do not infer the active keyboard layout from the Mac's locale.
            std::string_view layout(reinterpret_cast<const char*>(in.peek(bytes, 2)), bytes);
            unicodeHexInput = layout == "com.apple.keylayout.UnicodeHexInput";
        }
        in.skip(2 + bytes);
        return Result::Metadata;
    }

    if (pixels.empty()) throw Failure::Protocol;
    bool outside = r.x > size.x - r.width || r.y > size.y - r.height;
    if (outside && !(encoding == AdaptiveTiles::encoding && picture.canSelect && picture.selected &&
                     singleDisplay && r.width && r.height && (r.x >= size.x || r.y >= size.y)))
        throw Failure::Protocol;
    if (encoding != AdaptiveTiles::encoding && (!r.width || !r.height)) throw Failure::Protocol;
    if (encoding == 0) {
        // A raw desktop can exceed the network queue limit. Consume complete rows
        // and keep the unfinished row in the queue across socket reads.
        const size_t rowBytes = size_t(r.width) * 4;
        while (rawRow < r.height) {
            if (!in.hasData(rowBytes)) return Result::Wait;
            const int rows = r.width == size.x ? std::min(r.height - rawRow, int(in.size() / rowBytes)) : 1;
            in.readBytes(pixels.data() + (r.y + rawRow) * size.x + r.x, rowBytes * rows);
            rawRow += rows;
        }
        rawRow = 0;
        return Result::Image;
    }
    if (encoding != 6 && encoding != AdaptiveTiles::encoding) throw Failure::Protocol;
    if (!in.hasData(4)) return Result::Wait;
    auto length = in.peekU32();
    if (!length || length > 31u * 1024 * 1024) throw Failure::Protocol;
    if (!in.hasData(4 + length)) return Result::Wait;
    std::span<const uint8_t> data(in.peek(length, 4), length);
    if (outside) {
        // On unplug the Mac can send one combined-desktop tile before its
        // layout. Never draw it into the old screen or touch the tile cache.
        // The very next rectangle must confirm removal and contain the tile.
        if (data.size() < 8 || data[0] != 0) throw Failure::Protocol;
        pendingTileEnd = {r.x + r.width, r.y + r.height};
        in.skip(4 + length);
        return Result::Metadata;
    }
    bool drew = true;
    if (encoding == AdaptiveTiles::encoding)
        drew = tiles.decode(data, pixels, size.x, size.y, r.x, r.y, r.width, r.height);
    else
        lossless(data, r);
    in.skip(4 + length);
    return drew ? Result::Image : Result::Metadata;
}

} // namespace fit::apple
