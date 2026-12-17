#include "media_video.hpp"
#include "media_offer.hpp"
#include "media_rtp.hpp"
#include <iostream>
#include <stdexcept>

using namespace fit;
using namespace fit::apple::media;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

static std::string bytes(std::string_view hex) {
    std::string out;
    for (size_t i = 0; i < hex.size(); i += 2)
        out += char(std::stoi(std::string(hex.substr(i, 2)), nullptr, 16));
    return out;
}

static void hevcPacketization() {
    // Exercise HEVC even when this machine cannot display it.
    VideoUnits units;
    auto params = bytes("600100034001ef00034201ff");
    auto head = bytes("620194abcd"), tail = bytes("620154ef");
    CHECK(units.push({1, 88, 65534, 100, false, params}).empty());
    CHECK(units.push({1, 88, 65535, 100, false, head}).empty());
    CHECK(units.push({1, 88, 0, 100, true, tail}) ==
          bytes("000000014001ef000000014201ff000000012801abcdef"));
    CHECK(units.keyframe && !units.lost);
}

static void hevc444(VideoDecoder& decoder, char** argv) {
    VideoUnits units;
    auto params = bytes(argv[1]), head = bytes(argv[2]), tail = bytes(argv[3]);
    CHECK(units.push({1, 88, 1, 100, false, params}).empty());
    CHECK(units.push({1, 88, 2, 100, false, head}).empty());
    auto frame = units.push({1, 88, 3, 100, true, tail});
    CHECK(units.keyframe && !units.lost);
    std::string expected;
    for (size_t at = 2; at < params.size();) {
        size_t count = u16(params, at);
        CHECK(count && at + 2 + count <= params.size());
        expected.append("\0\0\0\1", 4).append(params, at + 2, count);
        at += 2 + count;
    }
    expected += bytes("000000012801") + head.substr(3) + tail.substr(3);
    CHECK(frame == expected);
    Frames frames;
    auto result = decoder.submit(100, frame, true, {64, 48}, frames);
    if (!decoder.supportsHevc()) {
        CHECK(result == VideoResult::NeedKeyframe);
        std::cout << "HEVC 4:4:4 unavailable, checked assembly and rejection only\n";
        return;
    }
    CHECK(result == VideoResult::PublishedAndWake);
    bool drawn = false;
    frames.read([&](int w, int h, const uint32_t* pixels, const auto&) {
        CHECK(w == 64 && h == 48 && (pixels[0] & 0xff0000) > 0xc00000 && (pixels[0] & 255) < 50);
        drawn = true;
    });
    CHECK(drawn);
}

int main(int argc, char** argv) {
    try {
        VideoDecoder decoder;
        if (argc == 4) {
            hevc444(decoder, argv);
            return 0;
        }
        hevcPacketization();
        Frames frames;
        auto red = bytes("000000016764000aacb208f60220000003002000000651e244c90000000168ebc3cb22c0"
                         "0000000165888404bffee8c9fccb2b2fe3d437b34629b349a71cc23d1d23feb907664bc821c162c1");
        CHECK(decoder.submit(123, red, true, {64, 48}, frames) == VideoResult::PublishedAndWake);
        bool drawn = false;
        frames.read([&](int w, int h, const uint32_t* pixels, const auto&) {
            CHECK(w == 64 && h == 48);
            for (int i : {0, w * h - 1}) {
                CHECK((pixels[i] & 0xff0000) >= 0xf00000);
                CHECK((pixels[i] & 0xffff) < 0x1010);
            }
            drawn = true;
        });
        CHECK(drawn);
        // Once the first picture is ready, later IDRs must also be accepted.
        CHECK(decoder.submit(123, red, true, {64, 48}, frames) == VideoResult::PublishedAndWake);
        CHECK(decoder.submit(123, red, true, {64, 48}, frames) == VideoResult::Published);
        CHECK(decoder.submit(123, {}, true, {64, 48}, frames) == VideoResult::NeedKeyframe);
        CHECK(decoder.submit(101, red, true, {64, 48}, frames) == VideoResult::NeedKeyframe);
        CHECK(decoder.submit(123, red, true, {8192, 8192}, frames) == VideoResult::NeedKeyframe);
        if (!decoder.supportsHevc())
            CHECK(decoder.submit(100, red, true, {64, 48}, frames) == VideoResult::NeedKeyframe);
        decoder.reset();
        CHECK(decoder.submit(123, red, false, {64, 48}, frames) == VideoResult::NeedKeyframe);
        CHECK(decoder.submit(123, red, true, {64, 48}, frames) == VideoResult::Published);
        std::cout << "HEVC 4:4:4 available: " << decoder.supportsHevc() << '\n';
    } catch (Failure) {
        std::cerr << "Media Foundation initialization failed\n";
        return 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
