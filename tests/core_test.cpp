#include "viewport.hpp"
#include "pointer_settings.hpp"
#include "endpoint.hpp"
#include "motion.hpp"
#include "codec_status.hpp"
#include "virtual_display.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace fit;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

void virtualDisplayMatchesPhysicalWindow() {
    CHECK(matchDisplay({1600, 900}, 96, false) == DisplayMode({1600, 900}, {1600, 900}));
    CHECK(matchDisplay({1600, 900}, 120, false) == DisplayMode({1600, 900}, {1600, 900}));
    CHECK(matchDisplay({1800, 1200}, 144, false) == DisplayMode({2400, 1600}, {1200, 800}));
    CHECK(matchDisplay({2560, 1440}, 192, false) == DisplayMode({2560, 1440}, {1280, 720}));
    CHECK(matchDisplay({1201, 801}, 96, true) == DisplayMode({2400, 1600}, {1200, 800}));
    CHECK(matchDisplay({2400, 1600}, 96, true) == DisplayMode({3240, 2160}, {1620, 1080}));
    CHECK(matchDisplay({5120, 1440}, 96, false) == DisplayMode({3840, 1080}, {3840, 1080}));
    CHECK(!matchDisplay({120, 40}, 96, false));
    CHECK(!matchDisplay({}, 144, true));
    CHECK(!matchDisplay({1200, 800}, 0, true));
    CHECK(!matchDisplay({8192, 200}, 96, true));
}

void fitsEveryPixel() {
    Viewport v;
    v.desktop(3840, 2160);
    v.resize(1280, 800);
    CHECK(v.fit());
    CHECK(v.bounds() == Box(0, 40, 1280, 720));
    CHECK(!v.remote(640, 39));
    CHECK(!v.remote(640, 760));
    CHECK(v.remote(0, 40) == Point(0, 0));
    CHECK(v.remote(640, 400) == Point(1920, 1080));
    CHECK(v.remote(1279, 759) == Point(3839, 2159));
    v.resize(600, 960);
    CHECK(v.bounds().width == 600);
    CHECK(v.bounds().height == 338);
    v.desktop(1080, 1920);
    CHECK(v.bounds() == Box(30, 0, 540, 960));
    CHECK(!v.remote(2, 250));
}

void reachesAllCorners() {
    Viewport v;
    v.resize(1000, 700);
    v.desktop(2560, 1440);
    v.original();
    CHECK(!v.fit());
    CHECK(v.remote(500, 350) == Point(1280, 720));
    v.pan(6000, 3000);
    CHECK(v.remote(0, 0) == Point(0, 0));
    v.pan(-6000, -3000);
    CHECK(v.remote(999, 699) == Point(2559, 1439));
    CHECK(v.remote(1030, 760, true) == Point(2559, 1439));
    v.resize(3000, 2000);
    CHECK(v.bounds() == Box(220, 280, 2560, 1440));
}

void zoomPreservesAnchor() {
    Viewport v;
    CHECK(!v.remote(0, 0));
    v.resize(1000, 600);
    v.desktop(2000, 1200);
    auto before = v.remote(337, 159);
    v.zoom(2.0, {337, 159});
    CHECK(v.remote(337, 159) == before);
    v.resize(1200, 600);
    CHECK(v.remote(437, 159) == before);
    v.zoom(1e10, {600, 300});
    CHECK(v.scale() <= 4.0);
    v.adapt();
    CHECK(v.fit());
    v.resize(0, 0);
    CHECK(!v.remote(0, 0));
}

void positionsInputInsideVisibleDesktop() {
    Viewport v;
    v.resize(1000, 600);
    v.desktop(2000, 1000);
    CHECK(v.inputAnchor({}) == Point(500, 300));
    auto click = v.remote(250, 200);
    CHECK(v.inputAnchor(click) == Point(250, 200));
    v.zoom(1.0, {250, 200});
    CHECK(v.inputAnchor(click) == Point(250, 200));
    v.resize(1100, 600);
    CHECK(v.inputAnchor(click) == Point(300, 200));
    v.pan(-2000, -1000);
    CHECK(v.inputAnchor(click) == Point(550, 300));
    v.desktop(16, 16);
    CHECK(v.inputAnchor(click) == Point(550, 300));
    CHECK(v.inputAnchor(Point{0, 0}) == Point(250, 0));
}

void handlesUnusualAspectRatios() {
    Viewport v;
    for (auto screen : {Point{6016, 3384}, Point{1920, 1080}, Point{1, 1}, Point{1080, 4096}}) {
        v.desktop(screen.x, screen.y);
        for (auto size : {Point{1, 10}, Point{1373, 751}, Point{720, 900}, Point{3840, 2160}}) {
            v.resize(size.x, size.y);
            auto b = v.bounds();
            CHECK(b.x >= 0 && b.y >= 0);
            CHECK(b.x + b.width <= size.x && b.y + b.height <= size.y);
            auto last = v.remote(b.x + b.width - 1, b.y + b.height - 1);
            CHECK(last && last->x < screen.x && last->y < screen.y);
        }
    }
}

void parsesEndpoints() {
    CHECK(parseEndpoint(L"  mac-mini.local  ") == Endpoint(L"mac-mini.local", 5900));
    CHECK(parseEndpoint(L"192.168.1.13:5901") == Endpoint(L"192.168.1.13", 5901));
    CHECK(parseEndpoint(L"[::1]:6000") == Endpoint(L"::1", 6000));
    CHECK(parseEndpoint(L"2001:db8::1") == Endpoint(L"2001:db8::1", 5900));
    for (auto text : {L"", L":", L"[::1", L"host:", L"bad host", L"scheme://host",
                      L"host:0", L"host:65536", L"host:+1", L"host:12x", L"[]:123", L"name@host"}) {
        CHECK(!parseEndpoint(text));
    }
}

void switchMotion() {
    Slide slide;
    CHECK(slide.at(false, 0) == 0 && slide.at(true, 0) == 1);
    slide.start(false, 1000);
    CHECK(slide.at(true, 1000) == 0);
    auto halfway = slide.at(true, 1070);
    CHECK(halfway > 0.5f && halfway < 1);
    slide.start(true, 1070);
    CHECK(slide.at(false, 1070) == halfway);
    CHECK(slide.at(false, 1250) == 0);
    CHECK(easeOut(2000, 2000, 150) == 1);
}

void iconFeedback() {
    IconMotion icon;
    CHECK(icon.at(1000) == 0);
    icon.move(1, 1000);
    CHECK(icon.at(1000) == 0);
    float entering = icon.at(1040);
    CHECK(entering > 0 && entering < 1);
    icon.move(-1, 1040);
    CHECK(icon.at(1040) == entering);
    CHECK(icon.at(1150) == -1);
    icon.move(0, 1150);
    CHECK(icon.at(1300) == 0);
    icon.play(1400);
    CHECK(icon.at(1400) < 0);
    CHECK(icon.at(1510) > 0);
    CHECK(icon.at(1650) == 0);
    icon.move(1, 1700);
    icon.move(1, 1780);
    CHECK(icon.at(1850) == 1);
}

void audioStatusMatchesEachReport() {
    CodecStatus live{.encoding = 123, .hardware = true, .mediaActive = true};
    CHECK(live.label() == L"Apple H.264   GPU");
    live.audioFrames = 1;
    const auto playing = live;
    live.soundError = true;
    const auto failed = live;
    live.muted = true;
    live.soundError = false;
    CHECK(live.label() == L"Apple H.264   GPU");
    live.muted = false;
    CHECK(live.label() == L"Apple H.264 + AAC   GPU");
    CHECK(failed.soundError && failed.label() == L"Apple H.264   GPU");
    CHECK(!playing.soundError && playing.label() == L"Apple H.264 + AAC   GPU");
    live.hardware = false;
    live.encoding = 100;
    CHECK(live.label() == L"Apple HEVC + AAC   CPU");
    live.mediaActive = false;
    live.encoding = 1011;
    CHECK(live.label() == L"Apple DCT   CPU");
}

void scrollPreservesSmallMovements() {
    ScrollAccumulator wheel;
    PointerSettings settings;
    CHECK(wheel.take(120, false, false, true, settings) == 40);
    CHECK(wheel.take(-120, true, true, false, settings) == -1);
    settings.mouse = -3;
    settings.touchpad = 1;
    CHECK(wheel.take(120, false, false, true, settings) == -60);
    for (int i = 0; i < 5; ++i) CHECK(wheel.take(1, false, true, true, settings) == 0);
    CHECK(wheel.take(1, true, true, true, settings) == 0);
    CHECK(wheel.take(1, false, false, true, settings) == 0);
    CHECK(wheel.take(1, false, true, true, settings) == 1);
    CHECK(wheel.take(1, false, false, true, settings) == -1);
    wheel = {};
    CHECK(wheel.take(120, false, true, false, settings) == 0);
    CHECK(wheel.take(120, false, true, false, settings) == 1);
    CHECK(wheel.take(120, true, false, false, settings) == -1);
    CHECK(wheel.take(120, true, false, false, settings) == -2);
    CHECK(PointerSettings::checked(-6) == -6);
    CHECK(PointerSettings::checked(0) == 2);
    CHECK(PointerSettings::checked(-2147483647 - 1) == 2);
}

void cursorFollowsDpi() {
    auto normal = cursorMetrics({16, 24}, {1, 4}, 1.f);
    CHECK(normal.size == Point(16, 24));
    CHECK(normal.hotspot == Point(1, 4));
    auto scaled = cursorMetrics({16, 24}, {3, 4}, 1.5f);
    CHECK(scaled.size == Point(24, 36));
    CHECK(scaled.hotspot == Point(5, 6));
    auto large = cursorMetrics({240, 120}, {239, 119}, 3.f);
    CHECK(large.size == Point(256, 128));
    CHECK(large.hotspot == Point(255, 127));
}

int main() {
    try {
        fitsEveryPixel();
        virtualDisplayMatchesPhysicalWindow();
        reachesAllCorners();
        zoomPreservesAnchor();
        positionsInputInsideVisibleDesktop();
        handlesUnusualAspectRatios();
        parsesEndpoints();
        switchMotion();
        iconFeedback();
        audioStatusMatchesEachReport();
        scrollPreservesSmallMovements();
        cursorFollowsDpi();
        std::cout << "Viewport and endpoint tests passed\n";
    } catch (const std::exception& ex) {
        std::cerr << "Failed: " << ex.what() << '\n';
        return 1;
    }
}
