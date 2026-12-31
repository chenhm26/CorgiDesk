#include "session.hpp"
#include "apple_wire.hpp"
#include "picture_coverage.hpp"
#ifdef _WIN32
#include "transport.hpp"
#include "keyboard.hpp"
#endif

#include <chrono>
#include <iostream>
#include <random>
#include <thread>

using namespace fit;
using namespace std::chrono_literals;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

#ifdef _WIN32
static void checkSocketLifetime() {
    // Exercise the same process-wide socket provider as reconnects and device
    // checks. Never bind, listen or send traffic to any address.
    auto cycle = [] {
        Transport network;
        auto probe = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        CHECK(probe != INVALID_SOCKET);
        CHECK(closesocket(probe) == 0);
    };
    for (int i = 0; i < 8; ++i) cycle();
    DWORD before{}, after{};
    CHECK(GetProcessHandleCount(GetCurrentProcess(), &before));
    for (int i = 0; i < 32; ++i) cycle();
    CHECK(GetProcessHandleCount(GetCurrentProcess(), &after));
    std::cout << "After 32 socket cycles: " << before << " -> " << after << " handles\n";
    // Allow incidental provider activity, but catch growth per connection.
    CHECK(after <= before + 8);
}
#endif

static void checkCoverage() {
    for (int w : {1, 2, 63, 64, 65, 127, 128, 129, 1919, 3840}) {
        for (int gap : {0, w / 2, w - 1}) {
            PictureCoverage picture({w, 5});
            CHECK(!picture.include({0, 3, w, 2}));
            if (gap) CHECK(!picture.include({0, 1, gap, 3}));
            if (gap + 1 < w) CHECK(!picture.include({gap + 1, 2, w - gap - 1, 1}));
            CHECK(!picture.include({0, 0, w, 2}));
            CHECK(!picture.include({0, 0, w, 2}));
            CHECK(picture.include({gap, 2, 1, 1}));
        }
    }
    PictureCoverage whole({3840, 2160});
    CHECK(whole.include({0, 0, 3840, 2160}));
}

static void checkFrames() {
    Patches patches;
    for (int i = 0; i < 97; ++i) addPatch(patches, {2 * i, 0, 1, 1});
    CHECK(patches.size() == 1 && patches[0] == Box(0, 0, 193, 1));
    addPatch(patches, {0, 1, 193, 1});
    CHECK(patches.size() == 1 && patches[0] == Box(0, 0, 193, 2));
    patches.clear();
    for (int y = 0; y < 2160; y += 128)
        for (int x = 0; x < 3840; x += 128)
            addPatch(patches, {x, y, 128, std::min(128, 2160 - y)});
    CHECK(patches.size() == 1 && patches.front() == Box(0, 0, 3840, 2160));
    patches.clear();
    addPatch(patches, {12, 0, 10, 2});
    addPatch(patches, {4, 0, 9, 2});
    addPatch(patches, {0, 0, 3, 2}); // Leave the unchanged column at x=3 alone.
    CHECK(patches.size() == 2 && patches.front() == Box(4, 0, 18, 2));
    addPatch(patches, {0, 0, 22, 2});
    CHECK(patches.size() == 1 && patches.front() == Box(0, 0, 22, 2));
    Frames frames;
    uint32_t source[12]{1,2,3,4,5,6,7,8,9,10,11,12};
    CHECK(frames.publish(4, 3, source, 4, {{0, 0, 4, 3}}));
    source[1] = 200;
    CHECK(!frames.publish(4, 3, source, 4, {{1, 0, 1, 1}}));
    frames.read([](int w, int h, const uint32_t* data, const auto& rects) {
        CHECK(w == 4 && h == 3 && data[1] == 200 && data[11] == 12);
        CHECK(rects.size() == 1 && rects[0] == Box(0, 0, 4, 3));
    });
    source[1] = 0;
    source[6] = 900;
    CHECK(frames.publish(4, 3, source, 4, {{2, 1, 1, 1}}));
    // Capturing the window must leave the update for the on-screen bitmap.
    frames.read([](int, int, const uint32_t* data, const auto& rects) {
        CHECK(data[6] == 900 && rects.size() == 1);
    }, Frames::Snapshot);
    frames.read([](int, int, const uint32_t* data, const auto& rects) {
        CHECK(data[1] == 200 && data[6] == 900);
        CHECK(rects.size() == 1 && rects[0] == Box(2, 1, 1, 1));
    });
    source[0] = 100;
    source[11] = 1200;
    CHECK(frames.publish(4, 3, source, 4, {{0, 0, 1, 1}}));
    CHECK(!frames.publish(4, 3, source, 4, {{3, 2, 1, 1}}));
    frames.read([](int, int, const uint32_t* data, const auto& rects) {
        CHECK(rects.size() == 2 && data[0] == 100 && data[1] == 200 && data[11] == 1200);
    });
    CHECK(frames.publish(2, 1, source, 4, {{0, 0, 2, 1}}));
    frames.read([](int w, int h, const uint32_t* data, const auto& rects) {
        CHECK(w == 2 && h == 1 && data[1] == 0 && rects[0] == Box(0, 0, 2, 1));
    });
    // Snapshot and real paints must receive the exact identity of the pixels,
    // even if a second display with the same dimensions arrives before paint.
    CHECK(frames.publish(2, 1, source, 4, {{0, 0, 2, 1}}, {1, 14}));
    frames.readDisplay([](int, int, const uint32_t*, const auto&, DisplayKey key) {
        CHECK(key == DisplayKey(1, 14));
    }, Frames::Snapshot);
    source[1] = 42;
    CHECK(!frames.publish(2, 1, source, 4, {{0, 0, 1, 1}}, {1, 42}));
    frames.readDisplay([](int, int, const uint32_t* pixels, const auto& dirty, DisplayKey key) {
        CHECK(key == DisplayKey(1, 42) && pixels[1] == 42);
        CHECK(dirty.size() == 1 && dirty.front() == Box(0, 0, 2, 1));
    });
    CHECK(frames.publish(2, 3, source, 4, {}));
    frames.read([](int w, int h, const uint32_t* pixels, const auto&) {
        CHECK(w == 2 && h == 3 && pixels[2] == 5 && pixels[5] == 10);
    });
}

static void checkSparseFrames() {
    Patches corners;
    addPatch(corners, {3840, 0, 0, 8});
    addPatch(corners, {0, 2160, 8, 0});
    CHECK(corners.empty());

    // Four distant groups of small updates must not turn into a 4K copy.
    for (int i = 0; i < 100; ++i) {
        int x = (i / 4 % 5) * 20, y = (i / 20) * 20;
        addPatch(corners, {i & 1 ? 3832 - x : x, i & 2 ? 2152 - y : y, 8, 8});
    }
    int copied = 0;
    for (auto r : corners) copied += r.width * r.height;
    CHECK(copied <= 4 * 100 * 100 && corners.size() <= 96);

    // Model the decoded image, the frame store and an intermittently painted
    // window separately. Exercise both compactions and non-contiguous rows.
    constexpr int w = 319, h = 191, stride = w + 5;
    std::vector<uint32_t> source(stride * h), painted(w * h);
    Frames frames;
    CHECK(frames.publish(w, h, source.data(), stride, {}));
    frames.read([](int, int, const uint32_t*, const Patches&) {});
    std::mt19937 random(20261229);
    for (int paint = 0; paint < 24; ++paint) {
        for (int batch = 0; batch < 3; ++batch) {
            Patches changes;
            for (int i = 0; i < 173; ++i) {
                int x = random() % w, y = random() % h;
                int rw = std::min(1 + int(random() % 9), w - x);
                int rh = std::min(1 + int(random() % 9), h - y);
                for (int row = y; row < y + rh; ++row)
                    std::fill_n(source.data() + row * stride + x, rw, random());
                addPatch(changes, {x, y, rw, rh});
                CHECK(changes.size() <= 96);
            }
            CHECK(frames.publish(w, h, source.data(), stride, changes) == (batch == 0));
        }
        frames.read([&](int, int, const uint32_t* data, const Patches& changes) {
            CHECK(changes.size() <= 96);
            for (auto r : changes) {
                CHECK(r.x >= 0 && r.y >= 0 && r.x + r.width <= w && r.y + r.height <= h);
                for (int y = r.y; y < r.y + r.height; ++y)
                    std::copy_n(data + y * w + r.x, r.width, painted.data() + y * w + r.x);
            }
            for (int y = 0; y < h; ++y)
                CHECK(std::equal(painted.data() + y * w, painted.data() + (y + 1) * w, source.data() + y * stride));
        });
    }
}

static void checkLargeFrameMargins() {
    constexpr int w = 1283, h = 527, stride = w + 7;
    Frames frames;
    std::vector<uint32_t> source(stride * h), painted(w * h);
    auto consume = [&](int maxArea) {
        int area = 0;
        frames.read([&](int width, int height, const uint32_t* data, const Patches& dirty) {
            CHECK(width == w && height == h);
            for (auto r : dirty) {
                CHECK(r.x >= 0 && r.y >= 0 && r.x + r.width <= w && r.y + r.height <= h);
                area += r.width * r.height;
                for (int y = r.y; y < r.y + r.height; ++y)
                    std::copy_n(data + y * w + r.x, r.width, painted.data() + y * w + r.x);
            }
            for (int y = 0; y < h; ++y)
                CHECK(std::equal(painted.data() + y * w, painted.data() + (y + 1) * w, source.data() + y * stride));
        });
        CHECK(area > 0 && area <= maxArea);
        return area;
    };
    CHECK(frames.publish(w, h, source.data(), stride, {}, {1, 1}));
    CHECK(consume(w * h) == w * h);
    const Box region{13, 7, 1153, 511};
    for (int y = 7; y < 518; ++y) std::fill_n(source.data() + y * stride + 518, 128, 0x123456);
    CHECK(frames.publish(w, h, source.data(), stride, {region}, {1, 1}));
    consume(256 * 511);
    // One side of the changed area can grow independently of the other.
    source[15 * stride + 512] = 1;
    source[16 * stride + 304] = 2;
    source[17 * stride + 911] = 3;
    CHECK(frames.publish(w, h, source.data(), stride, {region}, {1, 1}));
    consume(736 * 511);
    // Overlapping publications and the last pixel on an odd-width row.
    source[7 * stride + 13] = 1;
    CHECK(frames.publish(w, h, source.data(), stride, {region}, {1, 1}));
    source[517 * stride + 1165] = 2;
    CHECK(!frames.publish(w, h, source.data(), stride, {region}, {1, 1}));
    consume(region.width * region.height);
    // A refresh with identical pixels must still wake the presentation path.
    CHECK(frames.publish(w, h, source.data(), stride, {region}, {1, 1}));
    consume(w * h);
    std::fill(source.begin(), source.end(), 0xabcdef);
    CHECK(frames.publish(w, h, source.data(), stride, {{0, 0, w, h}}, {1, 1}));
    CHECK(consume(w * h) == w * h);
    CHECK(frames.publish(w, h, source.data(), stride, {region}, {1, 2}));
    CHECK(consume(w * h) == w * h);
    CHECK(frames.publish(w, h, source.data(), stride, {region}, {1, 2}, 2));
    CHECK(consume(w * h) == region.width * region.height);
}

static void checkWire() {
    apple::Buffer data;
    data.writeU8(0x12);
    CHECK(!data.hasData(2) && data.pos() == 0);
    data.writeU8(0x34);
    data.writeU32(0xfedcba98);
    CHECK(data.peekU32(2) == 0xfedcba98 && data.pos() == 0);
    CHECK(data.readU16() == 0x1234 && data.pos() == 2);
    data.pad(65536);
    data.skip(3);
    data.writeU16(0xabcd);
    CHECK(data.readU8() == 0x98);
    data.skip(65536);
    CHECK(data.readU16() == 0xabcd && !data.hasData(1));
    CHECK(data.pos() == 65544);
    try {
        data.readU32();
        CHECK(false);
    } catch (const std::out_of_range&) {}
    try {
        data.pad(SIZE_MAX);
        CHECK(false);
    } catch (const std::length_error&) {}
    data.writeU32(0x1234abcd);
    CHECK(data.readU8() == 0x12);
    data.prepareBulk(2 * apple::Buffer::bulkThreshold);
    CHECK(data.pos() == 65545 && data.readU8() == 0x34);
    try {
        data.prepareBulk(SIZE_MAX);
        CHECK(false);
    } catch (const std::length_error&) {}
    CHECK(data.readU16() == 0xabcd && !data.size());
    data.writeU8(2);
    CHECK(data.readU8() == 2 && data.pos() == 65549);
}

#ifdef _WIN32
static void checkKeyboard() {
    auto keys = defaultShortcuts;
    CHECK(checkShortcuts(keys) == KeyConflict::None);
    keys[0] = {VK_F10};
    CHECK(checkShortcuts(keys) == KeyConflict::Duplicate);
    keys[shortcut::ViewOnly] = {'K', MOD_CONTROL | MOD_SHIFT};
    keys[1] = {'K', MOD_CONTROL};
    keys[2] = {VK_XBUTTON2};
    keys[3] = {VK_LBUTTON, MOD_ALT};
    CHECK(checkShortcuts(keys) == KeyConflict::None);
    keys[4] = keys[1];
    CHECK(checkShortcuts(keys) == KeyConflict::Duplicate);
    for (UINT vk : {VK_F13, VK_F24, VK_LBUTTON, VK_RBUTTON, VK_PROCESSKEY, VK_LWIN, VK_SHIFT}) {
        keys[4] = {vk};
        CHECK(checkShortcuts(keys) == KeyConflict::Reserved);
    }
    keys[4] = {VK_F4, MOD_ALT};
    CHECK(checkShortcuts(keys) == KeyConflict::Reserved);
    keys[4] = {VK_F12};
    keys[shortcut::NewTab] = {};
    CHECK(checkShortcuts(keys) == KeyConflict::None);
    CHECK(keysym(VK_CONTROL, 0, true) == 0xffeb);
    CHECK(keysym(VK_CONTROL, 0, false) == 0xffe3);
    CHECK(keysym(VK_CONTROL, 1 << 24, true) == 0xffe4);
    CHECK(keysym(VK_SHIFT, 0x36 << 16, true) == 0xffe2);
    CHECK(keysym(VK_RETURN, 1 << 24, true) == 0xff8d);
    CHECK(keysym(VK_NUMPAD9, 0, true) == 0xffb9);
    CHECK(keysym(VK_F24, 0, true) == 0xffd5);

    // Change only this test thread's input state. Caps Lock must not turn
    // Command+C into a different shortcut, but Shift and plain typing still work.
    BYTE original[256]{}, state[256]{};
    CHECK(GetKeyboardState(original));
    state[VK_CAPITAL] = 1;
    CHECK(SetKeyboardState(state));
    CHECK(keysym('C', 0, true) == 'C');
    CHECK(keysym('C', 0, true, true) == 'c');
    state[VK_SHIFT] = 0x80;
    CHECK(SetKeyboardState(state));
    CHECK(keysym('C', 0, true, true) == 'C');
    CHECK(SetKeyboardState(original));
}

#endif

static void checkSession(int port, std::string mode) {
    Options options;
    options.endpoint = {L"127.0.0.1", static_cast<uint16_t>(port)};
    options.username = "fixture";
    options.advertiseClipboard = mode == "no_encryption" || mode == "bad_encryption";
    if (mode == "bandwidth") options.profile = Profile::Bandwidth;
    if (mode == "lan") options.profile = Profile::Local;
    options.password = "test";
    Session client(std::move(options), [] {});
    auto deadline = std::chrono::steady_clock::now() + 7s;
    if (mode == "mac") {
        while (!client.encrypted && !client.done() && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(1ms);
        CHECK(client.encrypted && !client.updates);
        CHECK(client.connectionProgress().phase == Phase::Waiting);
        client.key(90, 'z', true);
        client.pointer({3, 5}, 1);
        client.setClipboardEnabled(true);
        client.pullClipboard();
        client.uploadFile(L"missing");
    }
    bool sent = false;
    while (!client.done() && std::chrono::steady_clock::now() < deadline) {
        if (mode == "cancel") {
            std::this_thread::sleep_for(100ms);
            client.stop();
            break;
        }
        if (client.updates && mode == "raw") {
            client.frames.read([](int w, int h, const uint32_t* data, const auto&) {
                CHECK(w == 4096 && h == 2160);
                CHECK(data[0] == 0x563412 && data[4095] == 0x563412 && data[w * h - 1] == 0x563412);
            });
            client.stop();
            return;
        }
        if (client.updates >= 1 && !sent) {
            auto cursor = client.takeCursor();
            CHECK(cursor && cursor->size == Point(2, 2));
            CHECK(cursor->hotspot == Point(1, 1));
            CHECK(cursor->rgba[0] == 255 && cursor->rgba[3] == 255 && cursor->rgba[7] == 0);
            client.frames.read([](int w, int h, const uint32_t* data, const auto&) {
                CHECK(w == 64 && h == 32);
                CHECK((data[0] & 0xffffff) == 0xff0000);
                CHECK((data[4 * w + 5] & 0xffffff) == 0x00ff00);
                CHECK((data[7 * w + 6] & 0xffffff) == 0x00ff00);
            });
            client.pointer({13, 21}, 1);
            client.pointer({13, 21}, 0);
            client.key(65, 'a', true);
            client.release();
            sent = true;
        }
        std::this_thread::sleep_for(2ms);
    }
    CHECK(client.done());
    const auto progress = client.connectionProgress();
    for (size_t i = 1; i <= size_t(progress.phase); ++i)
        CHECK(progress.started[i - 1] <= progress.started[i]);
    CHECK(progress.until >= progress.started[size_t(progress.phase)]);
    if (mode == "cancel") {
        CHECK(client.failure() == Failure::None);
    } else if (mode == "standard" || mode == "legacy" || mode == "no_extensions" || mode == "empty_commands") {
        CHECK(!sent && !client.updates && client.failure() == Failure::AppleRequired);
    } else if (mode == "unsupported" || mode == "password_only") {
        CHECK(client.failure() == Failure::Method);
        CHECK(progress.phase == Phase::Account);
    } else if (mode == "no_encryption" || mode == "bad_encryption") {
        CHECK(!sent && !client.updates && !client.encrypted);
        CHECK(!client.appleClipboard && !client.appleFiles && !client.takeClipboard());
        CHECK(client.failure() == (mode == "no_encryption" ? Failure::EncryptionRequired : Failure::Protocol));
        CHECK(progress.phase == Phase::Securing);
    } else if (mode == "denied") {
        CHECK(client.failure() == Failure::Auth);
        CHECK(progress.phase == Phase::Account);
    } else if (mode == "bad_bounds" || mode == "unknown" || mode == "unexpected_text") {
        CHECK(client.failure() == Failure::Protocol && !client.updates);
        CHECK(progress.phase == Phase::Waiting);
    } else if (mode == "oversize") {
        CHECK(client.failure() == Failure::Size);
    } else {
        if (client.failure() != Failure::Closed)
            throw std::runtime_error("Unexpected disconnect: " + client.detail());
        CHECK(client.encrypted && sent && client.updates >= 2);
        CHECK(progress.phase == Phase::Desktop);
        CHECK(!client.takeClipboard());
        client.frames.read([](int w, int h, const uint32_t* data, const auto&) {
            CHECK(w == 40 && h == 20 && (data[799] & 0xffffff) == 0x0000ff);
        });
    }
}

int main(int argc, char** argv) {
    try {
        if (argc == 1) {
            checkCoverage();
            checkFrames();
            checkSparseFrames();
            checkLargeFrameMargins();
            checkWire();
#ifdef _WIN32
            checkKeyboard();
        } else if (argc == 2 && std::string_view(argv[1]) == "sockets") {
            checkSocketLifetime();
#endif
        } else checkSession(std::stoi(argv[1]), argv[2]);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
