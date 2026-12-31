#include "media_video.hpp"
#include "media_offer.hpp"
#include "media_rtp.hpp"
#include <windows.h>
#include <iostream>
#include <stdexcept>

using namespace fit;
using namespace fit::apple::media;
using namespace std::chrono_literals;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

static std::string bytes(std::string_view hex) {
    std::string out;
    for (size_t i = 0; i < hex.size(); i += 2)
        out += char(std::stoi(std::string(hex.substr(i, 2)), nullptr, 16));
    return out;
}

static constexpr auto atMs(uint64_t ms) {
    return VideoOrder::Time{} + std::chrono::milliseconds(ms);
}

static void videoTimestamps() {
    for (unsigned hz : {60u, 75u, 120u, 144u}) {
        CHECK(videoSampleTime(0, hz) == 0);
        for (unsigned i = 0; i < hz; ++i) {
            auto duration = videoSampleTime(i + 1, hz) - videoSampleTime(i, hz);
            CHECK(duration == 10'000'000 / hz || duration == 10'000'000 / hz + 1);
        }
        CHECK(videoSampleTime(hz, hz) == 10'000'000);
        CHECK(videoSampleTime(3600 * hz, hz) == 36'000'000'000);
    }
}

static void shortVideoGap() {
    VideoOrder order;
    order.delivered({1, 0, 65534});
    // A 3.598 ms gap crossed a 15 ms system tick in the Windows viewer.
    const auto start = atMs(11) + 950us;
    CHECK(order.hold({1, 0, 0}, "tail", start));
    const auto head = start + 3598us;
    CHECK(!order.take(head));
    CHECK(order.timeoutMs(40, head) == 9);
    CHECK(order.timeoutMs(5, head) == 5);
    CHECK(!order.hold({1, 0, 65535}, "head", head));
    order.delivered({1, 0, 65535});
    CHECK(order.take(head) == "tail");
    order.delivered({1, 0, 0});
    CHECK(order.recovered == 1 && order.missing == 0);
    CHECK(order.timeoutMs(40, head) == 40);

    // A genuine loss must still expire at 12 ms, including a partial last ms.
    CHECK(order.hold({1, 0, 2}, "next", head));
    CHECK(!order.take(head + 11999us));
    CHECK(order.timeoutMs(40, head + 11999us) == 1);
    CHECK(order.timeoutMs(40, head + 12ms) == 0);
    CHECK(order.take(head + 12ms) == "next");
    order.delivered({1, 0, 2});
    CHECK(order.missing == 1);
}

static void videoOrder() {
    VideoOrder order;
    order.delivered({1, 0, 65534});
    CHECK(order.hold({1, 0, 0}, "tail", atMs(100)));
    CHECK(order.hold({1, 0, 0}, "duplicate", atMs(101)));
    CHECK(!order.take(atMs(109)));
    CHECK(!order.hold({1, 0, 65535}, "head", atMs(110)));
    order.delivered({1, 0, 65535});
    CHECK(order.take(atMs(110)) == "tail");
    order.delivered({1, 0, 0});
    CHECK(!order.take(atMs(111)) && order.recovered == 1 && order.missing == 0);
    VideoOrder burst;
    burst.delivered({1, 0, 100});
    CHECK(burst.hold({1, 0, 103}, "third", atMs(100)));
    CHECK(burst.hold({1, 0, 102}, "second", atMs(100)));
    CHECK(!burst.hold({1, 0, 101}, "first", atMs(100)));
    burst.delivered({1, 0, 101});
    CHECK(burst.take(atMs(100)) == "second");
    burst.delivered({1, 0, 102});
    CHECK(burst.take(atMs(100)) == "third");
    burst.delivered({1, 0, 103});
    CHECK(burst.recovered == 1 && burst.missing == 0);
    CHECK(order.hold({1, 0, 3}, "third", atMs(120)));
    CHECK(order.hold({1, 0, 2}, "second", atMs(122)));
    CHECK(order.take(atMs(132)) == "second");
    order.delivered({1, 0, 2});
    CHECK(order.take(atMs(132)) == "third");
    order.delivered({1, 0, 3});
    CHECK(order.missing == 1 && order.recovered == 1);
    for (int i = 0; i < 32; ++i) CHECK(order.hold({1, 0, uint16_t(i + 6)}, "q", atMs(140)));
    CHECK(order.take(atMs(140)) == "q");
    order.delivered({2, 0, 120});
    CHECK(!order.take(atMs(200)) && order.missing == 1);
}

static void adaptiveVideoOrder() {
    VideoOrder order;
    uint16_t seq = 1;
    order.delivered({7, 0, seq++});
    auto gap = [&](uint64_t now, uint64_t window, uint64_t arrival) {
        CHECK(order.hold({7, 0, uint16_t(seq + 1)}, "tail", atMs(now)));
        CHECK(order.timeoutMs(40, atMs(now)) == window);
        CHECK(!order.take(atMs(now + arrival)));
        CHECK(!order.hold({7, 0, seq}, "head", atMs(now + arrival)));
        order.delivered({7, 0, seq++});
        CHECK(order.take(atMs(now + arrival)) == "tail");
        order.delivered({7, 0, seq++, 123, true});
        CHECK(order.timeoutMs(40, atMs(now + arrival)) == 40);
    };
    gap(100, 12, 5);
    gap(150, 12, 9);
    gap(200, 20, 16);
    gap(250, 20, 18);
    gap(300, 28, 24);
    gap(350, 28, 24);
    CHECK(order.recovered == 6 && order.missing == 0);
    // A large frame with many fragments does not prove the link has recovered.
    for (int i = 0; i < 200; ++i) order.delivered({7, 0, seq++});
    gap(400, 28, 24);
    auto stable = [&] {
        for (int i = 0; i < 60; ++i) order.delivered({7, 0, seq++, 123, true});
    };
    stable();
    gap(2500, 20, 16);
    stable();
    gap(4600, 12, 8);
    gap(4700, 12, 8);
    // A real loss cannot cause indefinite buffering or a longer wait.
    CHECK(order.hold({7, 0, uint16_t(seq + 1)}, "lost", atMs(4800)));
    CHECK(order.take(atMs(4820)) == "lost");
    order.delivered({7, 0, uint16_t(seq + 1)});
    seq += 2;
    CHECK(order.missing == 1);
    gap(4900, 12, 8);
    gap(5000, 12, 8);
    order.delivered({9, 0, 123});
    CHECK(order.hold({9, 0, 125}, "new", atMs(5100)));
    CHECK(order.timeoutMs(40, atMs(5100)) == 12);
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

static void fullHd(bool allowHardware, bool requireHardware) {
    // Single H.264 High 4:2:0 IDR, no B-frames, BT.709. The picture ends inside a macroblock.
    auto red = bytes(
        "0000000167640028acb200f0044fcb80b501010140000003004000000f03c60c920000000168ebc08cb22c00"
        "00000165888409fffee3abf814d643d8739e33144debfd18d3f3c525db3c84cdc72bff81df4d580000030000"
        "0300000300000300001576d4510ad3e9937a680000030000030000ba8000002aa000001130000009b8000006"
        "a00000064800000710000007f000000990000010d00000202000003140000076000003000003000003000003"
        "0000030000030000030000030000030000030000030000030000030000030000030000030000030000030000"
        "0300000300000300000300000300000300000300000300000300000300000300000300000300000300000300"
        "0003000003000003000003000003000003000003000003000003000003000003000003000003000003000003"
        "0000030000030000030000030000030000030000030000030000030000030000030000030000030000030000"
        "0300000300000300000300000300000300000300000300000300000300000300000300000300000300000300"
        "0003000003000003000003000003000003000003000003000003000003000003000003000003000003000003"
        "0000030000030000030000030000030000030000030000030000030203");
    VideoDecoder decoder(allowHardware);
    Frames frames;
    CHECK(!decoder.hardwareActive());
    auto checkFullFrame = [&] {
        CHECK(decoder.submit(123, red, true, {1920, 1080}, frames) == VideoResult::PublishedAndWake);
        bool drawn = false;
        frames.read([&](int w, int h, const uint32_t* pixels, const auto&) {
            CHECK(w == 1920 && h == 1080);
            for (int i : {0, w * h / 2, w * h - 1}) {
                CHECK((pixels[i] & 0xff0000) >= 0xf00000);
                CHECK((pixels[i] & 0xffff) < 0x1010);
            }
            drawn = true;
        });
        CHECK(drawn);
        if (!allowHardware) CHECK(!decoder.hardwareActive());
        if (requireHardware) CHECK(decoder.hardwareActive());
    };
    for (int n = 0; n < 3; ++n) checkFullFrame();
    std::cout << "H.264 1920x1080 " << (allowHardware ? "auto" : "software only")
              << " -> " << (decoder.hardwareActive() ? "D3D11" : "system memory") << ", 3 red frames OK\n";
    // A different visible size must renegotiate without carrying over the old surface.
    auto small = bytes(
        "000000016764000dacb202833f3e02d40404050000030001000003003c0f142a480000000168ebc08cb22c00"
        "00000165888409fffee3abf814d643d8739e33144debfd18d3f3c525db3c84cdc72bff81df4d58000b1865bd"
        "0a71932551b4004b000004b033618c26aa724f5b61");
    CHECK(decoder.submit(123, small, false, {320, 180}, frames) == VideoResult::NeedKeyframe);
    CHECK(decoder.submit(123, small, true, {320, 180}, frames) == VideoResult::PublishedAndWake);
    frames.read([](int w, int h, const uint32_t* pixels, const auto&) {
        CHECK(w == 320 && h == 180);
        CHECK((pixels[w * h - 1] & 0xff0000) >= 0xf00000);
        CHECK((pixels[w * h - 1] & 0xffff) < 0x1010);
    });
    if (!allowHardware) CHECK(!decoder.hardwareActive());
    if (requireHardware) CHECK(decoder.hardwareActive());
    const bool usedDevice = decoder.hardwareActive();
    std::cout << "Resized to 320x180 -> " << (decoder.hardwareActive() ? "D3D11" : "system memory") << '\n';
    decoder.reset();
    CHECK(!decoder.hardwareActive());
    if (usedDevice) CHECK(GetModuleHandleW(L"d3d11.dll"));
    CHECK(decoder.submit(123, red, false, {1920, 1080}, frames) == VideoResult::NeedKeyframe);
    // Start a new stream on the same decoder and leave it active at destruction.
    checkFullFrame();
    std::cout << "Restarted at 1920x1080 -> " << (decoder.hardwareActive() ? "D3D11" : "system memory") << '\n';
}

int main(int argc, char** argv) {
    try {
        VideoDecoder decoder;
        if (argc == 4) {
            hevc444(decoder, argv);
            return 0;
        }
        videoTimestamps();
        fullHd(false, false);
        fullHd(true, argc == 2 && std::string_view(argv[1]) == "--require-hardware");
        videoOrder();
        shortVideoGap();
        adaptiveVideoOrder();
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
