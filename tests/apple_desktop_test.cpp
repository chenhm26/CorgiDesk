#include "session.hpp"
#include "apple_policy.hpp"
#include "link_watch.hpp"
#include "media_audio.hpp"
#ifdef _WIN32
#include "web_audio.hpp"
#include <objbase.h>
#endif
#include "file_progress.hpp"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <iostream>
#include <stdexcept>

using namespace fit;
using namespace std::chrono_literals;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

static void exercise(int port, const std::string& mode, const std::function<void()>& audioReady = {}) {
    Options config;
    config.endpoint = {L"127.0.0.1", static_cast<uint16_t>(port)};
    config.username = "fixture";
    config.password = "test";
    bool resizing = mode == "media_resize" || mode == "media_compact";
    config.advertiseClipboard = mode == "transfer" || mode == "recover" || resizing;
    config.highPerformance = mode.starts_with("media");
    if (config.highPerformance) config.endpoint.host = L"127.0.0.2";
    config.profile = mode == "full" ? Profile::Local : Profile::Bandwidth;
    Session session(std::move(config), [] {});
    if (mode.starts_with("media")) session.muted = true;
    auto limit = std::chrono::steady_clock::now() + 8s;
    auto waitFor = [&](uint64_t count) {
        while (!session.done() && session.updates < count && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(1ms);
        if (session.updates < count) throw std::runtime_error("Missing Mac picture " + session.detail());
    };
    bool mediaTimeout = mode == "media_timeout" || mode == "media_no_udp" || mode == "media_no_picture";
    if (mediaTimeout) limit += 10s;
    if (mode == "media_refused" || mode == "media_unsupported" || mediaTimeout) {
        while (!session.done() && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(1ms);
        auto expected = mode == "media_no_udp" ? Failure::MediaNoUdp : Failure::Media;
        CHECK(session.failure() == expected && !session.updates);
        return;
    }
    if (mode == "corrupt" || mode == "damaged" || mode == "bad_record") {
        while (!session.done() && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(2ms);
        CHECK(session.failure() == Failure::Protocol && !session.updates);
        return;
    }
    if (mode == "slow") {
        waitFor(3);
        CHECK(session.encrypted);
        session.frames.read([](int w, int h, const uint32_t* pixels, const auto&) {
            CHECK(w == 960 && h == 540 && pixels[0] == 0xffffffff);
        });
        session.stop();
        return;
    }
    waitFor(1);
    if (resizing) {
        auto drop = [&](Point frame) {
            session.dropAt({frame.x - 1, frame.y - 1}, frame);
            auto until = std::chrono::steady_clock::now() + 3s;
            while (!session.done() && std::chrono::steady_clock::now() < until) {
                if (auto reply = session.takeClipboard()) return std::move(*reply);
                std::this_thread::sleep_for(2ms);
            }
            throw std::runtime_error("Missing drop destination");
        };
        CHECK(session.appleDrop && session.encrypted);
        session.setClipboardEnabled(true);
        auto awaitDisplay = [&](DisplayMode mode, ResizeStatus expected) {
            auto until = std::chrono::steady_clock::now() + 7s;
            while (!session.done() && std::chrono::steady_clock::now() < until) {
                auto p = session.picture();
                if (session.mediaActive && p.display == mode && p.resizeStatus == expected) return;
                std::this_thread::sleep_for(2ms);
            }
            throw std::runtime_error("Missing display confirmation " + session.detail());
        };
        CHECK(session.picture().canResize);
        DisplayMode retina{{800, 600}, {400, 300}};
        session.resizeDisplay({{4000, 3000}, {2000, 1500}}); // exceeds advertised maximum
        session.resizeDisplay(retina);
        session.resizeDisplay({{1280, 720}, {1280, 720}}); // only one outstanding request
        session.pointer({7, 7}, 1);
        CHECK(drop({64, 48}).code == ClipCode::Changed); // layout request still pending
        waitFor(2);
        awaitDisplay(retina, ResizeStatus::Stable);
        session.frames.read([](int w, int h, const uint32_t* pixels, const auto&) {
            CHECK(w == 800 && h == 600 && (pixels[w*h - 1] & 0xff0000) > 0xc00000);
        });
        session.pointer({799, 599}, 0, true);
        CHECK(drop({64, 48}).code == ClipCode::Changed); // old frame
        auto target = drop({800, 600});
        CHECK(target.code == ClipCode::DropTarget && target.text == "/Users/demo/Test");
        session.resizeDisplay(retina); // already there
        session.resizeDisplay({{640, 480}, {640, 480}});
        waitFor(3);
        DisplayMode original{{64, 48}, {64, 48}};
        awaitDisplay(original, ResizeStatus::Adjusted);
        session.resizeDisplay({{960, 540}, {960, 540}});
        awaitDisplay(original, ResizeStatus::TimedOut);
        session.pointer({63, 47}, 0, true);
        while (!session.done() && std::chrono::steady_clock::now() < limit + 5s)
            std::this_thread::sleep_for(2ms);
        CHECK(session.done() && session.failure() == Failure::Closed);
        return;
    }
    if (mode == "display_remove" || mode == "display_invalid" || mode == "display_unconfirmed") {
        auto before = session.picture();
        CHECK(before.selected == 97 && before.screens.size() == 3);
        session.refresh(); // Signal that the client has seen the third monitor.
        if (mode != "display_remove") {
            while (!session.done() && std::chrono::steady_clock::now() < limit)
                std::this_thread::sleep_for(1ms);
            CHECK(session.failure() == Failure::Protocol && session.updates == 1);
            return;
        }
        waitFor(3); // Third display, partial combined picture, both surviving displays.
        session.frames.read([](int w, int h, const uint32_t* pixels, const auto&) {
            CHECK(w == 32 && h == 8);
            for (int i = 0; i < w * h; ++i)
                CHECK(pixels[i] == (i % w < 16 ? 0xff0000u : 0x00ff00u));
        });
        auto after = session.picture();
        CHECK(after.selected == 0 && after.screens.size() == 2);
        auto updates = session.updates.load();
        session.selectScreen(42);
        waitFor(updates + 2);
        auto single = session.picture();
        CHECK(!single.selected && !single.canSelect && single.screens.size() == 1);
        session.frames.read([](int w, int h, const uint32_t* pixels, const auto&) {
            CHECK(w == 16 && h == 8);
            CHECK(std::all_of(pixels, pixels + w * h, [](auto pixel) { return pixel == 0xff0000; }));
        });
        session.key(42, 'a', true);
        session.key(42, 'a', false);
        while (!session.done() && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(1ms);
        CHECK(session.done() && session.failure() == Failure::Closed);
        return;
    }
    if (mode == "display_switch" || mode == "display_resume") {
        auto checkPicture = [&](int width, uint32_t color) {
            bool drawn = false;
            session.frames.read([&](int w, int h, const uint32_t* pixels, const auto&) {
                CHECK(w == width && h == 8);
                CHECK(std::all_of(pixels, pixels + w * h, [&](auto pixel) { return pixel == color; }));
                drawn = true;
            });
            CHECK(drawn);
        };
        checkPicture(16, 0x112233);
        uint64_t count = 1;
        if (mode == "display_switch") {
            unsigned index = 0;
            for (uint32_t screen : {42u, 14u, 0u, 42u}) {
                session.selectScreen(screen);
                waitFor(++count);
                CHECK(session.picture().selected == screen);
                checkPicture(screen ? 16 : 32, 0x445500 + index++);
            }
            waitFor(++count);
            checkPicture(16, 0x445503);
        } else {
            limit += 8s; // Keep the changed desktop paused through one real keepalive.
            unsigned index = 0;
            for (int width : {16, 8, 8}) {
                session.suspend(true);
                waitFor(++count);
                if (!index) waitFor(++count);
                session.suspend(false);
                waitFor(++count);
                checkPicture(width, 0x778800 + index++);
            }
        }
        session.key(42, 'a', true);
        session.key(42, 'a', false);
        while (!session.done() && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(1ms);
        CHECK(session.done() && session.failure() == Failure::Closed);
        return;
    }
    if (mode == "idle" || mode == "recover" || mode == "link_timeout") {
        auto start = std::chrono::steady_clock::now();
        if (mode == "idle") {
            session.suspend(true);
            limit = start + 9s;
            waitFor(2);
            session.suspend(false);
        } else {
            session.key(42, 'a', true);
            session.pointer({4, 3}, 1);
            if (mode == "recover") {
                session.setClipboardEnabled(true);
                session.uploadFile(std::filesystem::absolute(L"proof.txt").wstring());
            }
            while (!session.interrupted && !session.done() && std::chrono::steady_clock::now() < start + 10s)
                std::this_thread::sleep_for(10ms);
            auto elapsed = std::chrono::steady_clock::now() - start;
            CHECK(session.interrupted && elapsed >= 7700ms && elapsed < 9500ms);
            session.key(43, 'x', true);
            session.character(0x6587);
            session.pointer({8, 4}, 1);
            session.scroll({8, 4}, 0, 40);
            session.refresh();
            session.setClipboardEnabled(true);
            session.pushClipboard("do not replay");
            session.uploadFile(L"missing");
            if (mode == "link_timeout") {
                while (!session.done() && std::chrono::steady_clock::now() < start + 23s)
                    std::this_thread::sleep_for(10ms);
                CHECK(session.done() && session.failure() == Failure::Timeout);
                return;
            }
            limit = start + 15s;
            waitFor(2);
            CHECK(!session.interrupted && session.interruptions == 1);
            session.frames.read([](int w, int h, const uint32_t* pixels, const auto&) {
                CHECK(w == 16 && h == 8 && pixels[0] == 0x34343434 && pixels[127] == 0x12121212);
            });
            auto receipt = session.takeClipboard();
            CHECK(receipt && receipt->code == ClipCode::FileSent && !session.takeClipboard());
        }
        session.key(42, 'a', true, true); // A held key must be pressed again after recovery.
        session.key(44, 'b', true);
        session.key(44, 'b', false);
        while (!session.done() && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(1ms);
        CHECK(session.done() && session.failure() == Failure::Closed);
        return;
    }
    if (mode.starts_with("startup")) {
        CHECK(session.updates == 1);
        session.frames.read([&](int w, int h, const uint32_t* pixels, const auto&) {
            CHECK(w == 16 && h == 8);
            if (mode == "startup_timeout") {
                CHECK(pixels[12] == 0xffffffff && pixels[0] == 0);
            } else {
                CHECK(std::all_of(pixels, pixels + w * h, [](auto pixel) { return pixel == 0x563412; }));
            }
        });
        if (mode == "startup_complete") std::this_thread::sleep_for(500ms);
        session.key(42, 'a', true);
        session.key(42, 'a', false);
        while (!session.done() && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(1ms);
        CHECK(session.done());
        return;
    }
    if (mode == "media_bframes") {
        waitFor(4);
        CHECK(session.mediaActive && session.encoding == 123);
        bool drawn = false;
        session.frames.read([&](int w, int h, const uint32_t* pixels, const auto&) {
            CHECK(w == 64 && h == 48 && (pixels[0] & 0xff0000) > 0xc00000 && (pixels[0] & 255) < 50);
            drawn = true;
        });
        CHECK(drawn);
        session.stop();
        return;
    }
    if (mode == "media" || mode == "media_avc" || mode == "media_no_runtime" ||
        mode == "media_recover" || mode == "media_audio_limit") {
        CHECK(session.encrypted && session.mediaActive);
        CHECK(session.encoding == 123 || (mode == "media" && session.encoding == 100));
        session.frames.read([](int w, int h, const uint32_t* pixels, const auto&) {
            CHECK(w == 64 && h == 48 && (pixels[0] & 0xff0000) > 0xc00000 && (pixels[0] & 255) < 50);
        });
        const bool unavailable = mode == "media_no_runtime" || mode == "media_audio_limit";
        const unsigned expected = mode == "media_avc" ? 5 : mode == "media_recover" ? 4 :
                                  mode == "media_no_runtime" ? 0 : 1;
        waitFor(2); // Video must recover within the original limit, even on a cold audio start.
        const auto audioStart = std::chrono::steady_clock::now();
        // Allow for a cold profile, one decode and scheduling overhead.
        auto audioLimit = audioStart + (mode == "media_no_runtime" ? 8s : 40s);
        if (mode == "media_recover" || mode == "media_audio_limit") audioLimit += 12s;
        while (!session.done() && !session.soundError && (unavailable || session.audioFrames < expected) &&
               std::chrono::steady_clock::now() < audioLimit)
            std::this_thread::sleep_for(1ms);
        if (session.done() || session.soundError != unavailable || session.audioFrames != expected) {
            auto waited = std::chrono::steady_clock::now() - audioStart;
            std::cerr << mode << ": waited " << std::chrono::duration_cast<std::chrono::milliseconds>(waited).count()
                      << " ms for audio, frames=" << session.audioFrames << "/" << expected
                      << ", soundError=" << session.soundError << ", session=" << session.detail() << '\n';
        }
        CHECK(!session.done());
        CHECK(session.soundError == unavailable);
        CHECK(session.audioFrames == expected);
        if (audioReady) audioReady();
        std::this_thread::sleep_for(100ms);
        CHECK(session.updates == 2);
        CHECK(session.audioFrames == expected);
        session.stop();
        return;
    }
    if (mode == "transfer") {
        auto reply = [&]() -> ClipResult {
            while (!session.done() && std::chrono::steady_clock::now() < limit) {
                if (auto r = session.takeClipboard()) return std::move(*r);
                std::this_thread::sleep_for(1ms);
            }
            throw std::runtime_error("Transfer timed out " + session.detail());
        };
        CHECK(session.appleFiles && session.encrypted);
        session.setClipboardEnabled(true);
        session.image("png-payload");
        CHECK(reply().code == ClipCode::ImageSent);
        session.image();
        auto image = reply();
        CHECK(image.code == ClipCode::Image && image.text == "tiff-payload");
        session.copyFromMac();
        auto copied = reply();
        CHECK(copied.code == ClipCode::Path && copied.paths == std::vector<std::string>{"/Users/test/A B.bin"});
        session.macFilePath();
        auto path = reply();
        CHECK(path.code == ClipCode::Path && path.paths == std::vector<std::string>{"/Users/test/A B.bin"});
        auto folder = std::filesystem::current_path();
        auto local = (folder / L"A B.bin").wstring();
        auto dest = (folder / L"new.bin").wstring();
        auto empty = (folder / L"empty.bin").wstring();
        limit += 20s;
        session.downloadFile(path.paths.front(), local);
        auto file = reply();
        CHECK(file.code == ClipCode::File && file.text.empty());
        CHECK(std::filesystem::file_size(local) == 33 * 1024 * 1024 + 17);
        // Start on low bandwidth, then finish the same upload at normal speed.
        // The peer checks every byte and the single final receipt.
        auto startUpload = [&](bool sendKey) {
            auto started = std::chrono::steady_clock::now();
            session.uploadFile(local);
            auto waitForBlocks = [&](unsigned count) {
                while (session.fileProgress().bytes < count * 32768 && !session.done() &&
                       std::chrono::steady_clock::now() < limit)
                    std::this_thread::sleep_for(1ms);
                CHECK(session.fileProgress().bytes >= count * 32768);
            };
            if (sendKey) {
                waitForBlocks(4);
                session.key(42, 'a', true);
                session.key(42, 'a', false);
            }
            waitForBlocks(8);
            CHECK(std::chrono::steady_clock::now() - started >= 250ms);
        };
        CHECK(session.picture().canScale && session.picture().profile == Profile::Bandwidth);
        auto originalUpdates = session.updates.load();
        CHECK(session.encoding == 6);
        session.uploadFile((folder / L"tail.bin").wstring());
        CHECK(reply().code == ClipCode::FileSent);
        CHECK(session.encoding == 6 && session.updates == originalUpdates);
        startUpload(false);
        session.lowBandwidth(false);
        CHECK(reply().code == ClipCode::FileSent);
        CHECK(session.encoding == 6 && session.updates == originalUpdates + 1);
        session.frames.read([](int, int, const uint32_t* pixels, const auto&) {
            CHECK(pixels[0] == 0x34343434 && pixels[1] == 0);
        });
        CHECK(session.picture().profile == Profile::Balanced);
        session.lowBandwidth(true);
        startUpload(true);
        session.setClipboardEnabled(false);
        CHECK(!session.fileProgress().ready);
        session.setClipboardEnabled(true);
        session.downloadFile(path.paths.front(), local);
        CHECK(reply().code == ClipCode::Exists);
        session.downloadFile(path.paths.front(), (folder / L"late.bin").wstring());
        CHECK(reply().code == ClipCode::Exists);
        session.uploadFile(L"..\\unsafe");
        CHECK(reply().code == ClipCode::Invalid);
        session.uploadFile(local + L":stream");
        CHECK(reply().code == ClipCode::Invalid);
        session.downloadFile(path.paths.front(), empty);
        CHECK(reply().code == ClipCode::File);
        session.uploadFile(empty);
        CHECK(reply().code == ClipCode::FileSent);
        session.downloadFile(path.paths.front(), dest);
        CHECK(reply().code == ClipCode::TooLarge);
        // Traversal, short name, missing NUL before metadata, overlong data.
        for (int i = 0; i < 4; ++i) {
            session.downloadFile(path.paths.front(), dest);
            CHECK(reply().code == ClipCode::Invalid);
        }
        // A move or a release isn't a new click. The actual press and scroll
        // still reach the peer once even if no payload has arrived yet.
        session.downloadFile(path.paths.front(), dest, {}, {}, std::stop_source{});
        session.pointer({2, 3}, 0, true);
        session.pointer({2, 3}, 0);
        session.pointer({2, 3}, 1);
        session.pointer({2, 3}, 0);
        CHECK(reply().code == ClipCode::StoppedForInput);
        CHECK(!session.fileProgress().ready && !std::filesystem::exists(dest));
        session.downloadFile(path.paths.front(), dest, {}, {}, std::stop_source{});
        session.scroll({4, 3}, 0, 40);
        CHECK(reply().code == ClipCode::StoppedForInput);
        CHECK(!session.fileProgress().ready && !std::filesystem::exists(dest));
        auto beforePartial = session.updates.load();
        session.downloadFile(path.paths.front(), dest);
        waitFor(beforePartial + 1);
        CHECK(!std::filesystem::exists(dest));
        auto progress = session.fileProgress();
        CHECK(progress.ready && progress.bytes == 7 && progress.total == 70000);
        session.setClipboardEnabled(false);
        CHECK(!session.fileProgress().ready);
        session.setClipboardEnabled(true);
        std::stop_source batch;
        session.downloadFile(path.paths.front(), dest, {}, {}, batch);
        CHECK(reply().code == ClipCode::File);
        // An input between top-level items must preserve the completed item
        // and keep the next request off the wire.
        session.key(42, 'b', true);
        session.key(42, 'b', false);
        auto skipped = folder / L"not-started.bin";
        session.downloadFile(path.paths.front(), skipped.wstring(), {}, {}, batch);
        CHECK(reply().code == ClipCode::StoppedForInput);
        CHECK(!std::filesystem::exists(skipped) && std::filesystem::file_size(dest) == 3);
        session.viewOnly(true);
        session.uploadFile(local);
        CHECK(reply().code == ClipCode::Unsupported);
        session.viewOnly(false);
        auto project = (folder / L"Project").wstring();
        session.downloadFile("/Users/test/Project", project);
        CHECK(reply().code == ClipCode::File);
        session.uploadFile(project);
        CHECK(reply().code == ClipCode::FileSent);
        for (int i = 0; i < 9; ++i) {
            session.downloadFile("/Users/test/Project", (folder / "broken").wstring());
            auto failure = reply().code;
            CHECK(failure == ClipCode::Invalid || failure == ClipCode::Unsupported ||
                  failure == ClipCode::Exists || failure == ClipCode::InvalidFile);
        }
        session.downloadFile("/Users/test/Project", (folder / "large").wstring());
        CHECK(reply().code == ClipCode::File);
        session.downloadFile(path.paths.front(), (folder / L"interrupted.bin").wstring());
        while (!session.done() && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(1ms);
        CHECK(session.done());
        session.stop();
        return;
    }
    if (mode == "display") {
        auto menu = session.picture();
        CHECK(menu.available && menu.canSelect && !menu.canScale && menu.screens.size() == 2);
        CHECK(menu.screens[1].id == 42 && menu.screens[1].pixels == Point(1920, 1080));
        session.selectScreen(999); // not in the last layout
        session.selectScreen(42);
        waitFor(2);
        CHECK(session.picture().selected == 42 && session.picture().canScale);
        session.limitPicture(800);
        session.pointer({100, 100}, 0);
        waitFor(3);
        CHECK(session.picture().limit == 800);
        session.pointer({100, 100}, 0);
        session.fullQuality(true);
        session.fullQuality(false);
        session.lowBandwidth(true);
        session.lowBandwidth(false);
        session.limitPicture(0);
        session.selectScreen(0);
        waitFor(4);
        CHECK(!session.picture().selected && !session.picture().lossless);
        session.stop();
        return;
    }
    if (mode == "controls") {
        CHECK(session.preciseScroll);
        session.pointer({640, 360}, 4);
        session.pointer({640, 360}, 0);
        session.scroll({640, 360}, 0, 40);
        session.scroll({640, 360}, -10, 0);
        session.key(12, 0xffe9, true);
        session.release();
        session.character(0x1f642);
        session.viewOnly(true);
        session.character(0x1f642);
        session.key(32, ' ', true);
        session.key(32, ' ', false);
        session.viewOnly(false);
        session.suspend(true);
        session.suspend(false);
        waitFor(2);
        session.frames.read([](int w, int h, const uint32_t* pixels, const auto&) {
            CHECK(w == 1280 && h == 720 && pixels[8] == 0xffffffff);
        });
        session.stop();
        return;
    }
    CHECK(session.encrypted);
    CHECK(!session.appleClipboard);
    CHECK(session.encoding == (mode == "full" ? 6 : 1011));
    auto cursor = session.takeCursor();
    CHECK(cursor && cursor->size == Point(2, 2) && cursor->hotspot == Point(1, 0));
    CHECK(cursor->rgba[0] == 255 && cursor->rgba[2] == 0 && cursor->rgba[7] == 127);
    session.frames.read([](int w, int h, const uint32_t* pixels, const auto&) {
        CHECK(w == 16 && h == 8);
        CHECK((pixels[0] & 0xffffff) == 0xffffff);
        CHECK((pixels[127] & 0xffffff) == 0xffffff);
    });
    if (mode == "encrypted") {
        session.pointer({4, 3}, 1, false, 2);
        session.pointer({4, 3}, 0, false, 2);
    }
    session.key(42, 'a', true);
    session.key(42, 'a', false);
    waitFor(2);
    CHECK(session.takeCursor());
    session.frames.read([](int w, int h, const uint32_t* pixels, const auto&) {
        CHECK(w == 8 && h == 8);
        CHECK((pixels[63] & 0xffffff) == 0);
    });
    session.stop();
}

static void pacing() {
    apple::Policy policy;
    CHECK(policy.target(1920, 1080) == 2.0 / 3);
    CHECK(policy.target(640, 480) == 1.0);
    CHECK(!policy.sample(512, 400, 400));
    CHECK(!policy.sample(48000, 300, 1000));
    CHECK(policy.sample(48000, 300, 1600));
    CHECK(policy.target(1920, 1080) == 0.5);
    CHECK(policy.interval() > 0);
    CHECK(!policy.sample(48000, 300, 1800)); // avoid rapid size changes
    for (int i = 0; i < 35; ++i) policy.sample(48000, 40, 5000 + i * 500);
    CHECK(policy.target(1920, 1080) == 2.0 / 3);
    CHECK(policy.interval() == 0);
}

static void checkAudioTiming() {
    using apple::media::audioTimedOut;
    CHECK(!audioTimedOut(13500, false, false)); // Starting WebView2 on a fresh machine.
    CHECK(!audioTimedOut(29999, false, false));
    CHECK(audioTimedOut(30000, false, false));
    CHECK(!audioTimedOut(7999, true, true));
    CHECK(audioTimedOut(8000, true, true));
    CHECK(!audioTimedOut(60000, true, false)); // No outstanding audio packet.
}

static void checkLinkTiming() {
    using Event = LinkWatch::Event;
    LinkWatch link;
    link.activity(1000);
    CHECK(link.poll(5999) == Event::None);
    CHECK(link.poll(6000) == Event::Probe);
    CHECK(link.poll(8999) == Event::None);
    CHECK(link.poll(9000) == Event::Pause);
    link.activity(9500);
    CHECK(link.poll(20999) == Event::None);
    CHECK(link.poll(21000) == Event::Timeout);
    link.restored(21000);
    for (uint64_t now = 26000; now < 626000; now += 5100) {
        CHECK(link.poll(now) == Event::Probe);
        link.activity(now + 100);
    }
}

static void uploadTiming() {
    apple::UploadPacer pacer;
    CHECK(!pacer.deadline());
    // A tree of empty files is charged by size, not one timer per name.
    for (int i = 0; i < 127; ++i) pacer.sent(256, 100);
    CHECK(!pacer.deadline());
    pacer.sent(257, 100);
    CHECK(pacer.deadline() == 160);
    // Keep the extra byte. No catch-up burst after a blocked socket.
    pacer.sent(32767, 160);
    CHECK(pacer.deadline() == 220);
    pacer.sent(32768, 10000);
    CHECK(pacer.deadline() == 10060);
}

static void uploadFeedback() {
    apple::UploadPacer p;
    constexpr auto block = 32768;
    for (int i = 0; i < 4; ++i)
        CHECK(p.sent(block, 1000 + i * 60) == (i == 2));
    CHECK(p.deadline() > 1400);
    p.feedback(1650);
    CHECK(p.deadline() <= 1650);
    // A delayed reply shrinks the window. Don't block input waiting for it.
    CHECK(p.sent(block, 1650));
    CHECK(p.deadline() > 1800);
    p.feedback(1750);
    CHECK(p.deadline() <= 1750);
    // A fast reply allows a larger window again.
    for (int i = 0; i < 3; ++i)
        CHECK(p.sent(block, 1750 + i * 60) == (i == 2));
    CHECK(!p.sent(block, 1930));
    auto expiry = p.deadline();
    CHECK(expiry > 2110 && expiry < 4000);
    p.feedback(expiry + 1);
    CHECK(!p.sent(block, expiry + 1));
    CHECK(p.deadline() > expiry + 100);
    for (int i = 0; i < 32; ++i) CHECK(!p.sent(block, p.deadline()));
    // Start a new file without waiting on the previous screen request.
    apple::UploadPacer reset;
    for (int i = 0; i < 4; ++i) reset.sent(block, 1000 + i * 60);
    reset.beginFile();
    CHECK(reset.deadline() == 1240);
    reset.feedback(1800);
    CHECK(!reset.sent(block, 1800));
    CHECK(reset.deadline() == 1860);
    CHECK(!reset.sent(block, 1860));
    CHECK(!reset.sent(block, 1920, false) && !reset.awaitingReply());
}

static void uploadChanges() {
    // One 32 KiB block takes about 53 ms at 5 Mb/s and 263 ms at 1 Mb/s.
    // Move the slowdown relative to the probe instead of testing one lucky phase.
    for (int slow = 80; slow < 128; ++slow) {
        apple::UploadPacer pacer;
        uint64_t now = 0, wire = 0, reply = 0, recovered = 0;
        for (int block = 0; block < slow + 128; ++block) {
            if (reply && reply <= pacer.deadline()) {
                now = reply;
                pacer.feedback(now);
                reply = 0;
            }
            now = std::max(now, pacer.deadline());
            if (block == slow + 64) recovered = now;
            wire = std::max(wire, now) + (block >= slow && block < slow + 64 ? 263 : 53);
            if (pacer.sent(32768, now)) reply = wire + 80;
            CHECK(wire + 80 <= now + 1000); // Key immediately behind this block.
        }
        CHECK(now - recovered < 64 * 75); // Back to over 3.5 Mb/s.
    }
}

static void progressTiming() {
    FileMeter meter(100);
    CHECK(!meter.rate(100));
    CHECK(meter.deadline() == 180100);
    meter.update({1024, 4096, true}, 1100);
    CHECK(meter.rate(1100) == 1024);
    CHECK(meter.remaining(1100) == 3);
    meter.update({1024, 4096, true}, 180000);
    CHECK(meter.deadline() == 181100);
    CHECK(meter.rate(180000) == 0);
    meter.update({2048, 4096, true}, 180100);
    CHECK(meter.deadline() == 360100);
    meter.update({4096, 4096, true}, 250000);
    CHECK(meter.remaining(250000) == 0);
    FileMeter emptyTree(100);
    emptyTree.update({0, 0, true, 1, 300}, 3000);
    emptyTree.update({0, 0, true, 2, 300}, 5000);
    CHECK(emptyTree.deadline() == 185000);
    FileMeter large(500);
    large.update({0x80000000, UINT32_MAX, true}, 1500);
    CHECK(large.rate(1500) == 0x80000000);
    CHECK(large.remaining(1500) == 1);
}

#ifdef _WIN32
static void pumpMessages() {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    std::this_thread::sleep_for(2ms);
}

static void reconnectAudio(int port) {
    using apple::media::AudioStandby;
    AudioStandby standby;
    CHECK(!standby.ready());
    auto connect = [&] {
        const auto started = GetTickCount64();
        exercise(port, "media_avc", [&] {
            std::cout << "Session to verified frames (ms): " << GetTickCount64() - started << '\n';
            standby.touch(GetTickCount64());
            const auto deadline = GetTickCount64() + 30000;
            while (!standby.ready() && GetTickCount64() < deadline) pumpMessages();
            CHECK(standby.ready());
        });
    };
    connect();
    auto stopped = GetTickCount64();
    while (GetTickCount64() - stopped < 2000) pumpMessages();
    standby.expire(GetTickCount64());
    CHECK(standby.ready());
    connect();
    // A later session extends the lease. Advancing the clock past the
    // first disconnect must not close the shared controller prematurely.
    standby.expire(stopped + AudioStandby::idleMs);
    CHECK(standby.ready());
    standby.expire(GetTickCount64() + AudioStandby::idleMs);
    CHECK(!standby.ready());
}
#endif

int main(int argc, char** argv) {
    try {
        CHECK(argc == 3);
#ifdef _WIN32
        if (std::string_view(argv[2]) == "media_reconnect") {
            CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
            reconnectAudio(std::stoi(argv[1]));
            CoUninitialize();
            return 0;
        }
#endif
        if (std::string_view(argv[2]) == "transfer") {
            progressTiming();
            uploadTiming();
            uploadFeedback();
            uploadChanges();
        }
        if (std::string_view(argv[2]) == "idle") checkLinkTiming();
        if (std::string_view(argv[2]) == "media") checkAudioTiming();
        pacing();
        exercise(std::stoi(argv[1]), argv[2]);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
