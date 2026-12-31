#include "session.hpp"
#include "apple_policy.hpp"
#include "link_watch.hpp"
#ifdef _WIN32
#include "media_audio.hpp"
#include "web_audio.hpp"
#include <objbase.h>
#endif
#include "file_progress.hpp"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <iostream>
#include <random>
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
    config.advertiseClipboard = mode == "transfer" || mode.starts_with("recover") || mode == "display_pending" ||
                                mode == "display_paste" || resizing;
    config.highPerformance = mode.starts_with("media");
    config.tcpVirtual = mode.starts_with("tcp_");
    if (mode == "tcp_virtual" || mode == "media_resize") config.monitorHz = 120;
    if (mode == "tcp_resize_timeout" || mode == "media_compact") config.monitorHz = 30;
    if (config.highPerformance) config.endpoint.host = L"127.0.0.2";
    config.profile = mode == "full" ? Profile::Local : Profile::Bandwidth;
    if (mode == "tcp_pacing" || mode == "display_mirror") config.profile = Profile::Balanced;
    Session session(std::move(config), [] {});
    if (mode.starts_with("media")) {
        CHECK(session.muted);
        if (mode == "media_play" || mode == "media_output_error") session.muted = false;
    }
    auto limit = std::chrono::steady_clock::now() + 8s;
    auto waitFor = [&](uint64_t count) {
        while (!session.done() && session.updates < count && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(1ms);
        if (session.updates < count) throw std::runtime_error("Missing Mac picture " + session.detail());
    };
    if (mode.starts_with("tcp_")) {
        if (mode == "tcp_pacing") {
            waitFor(5);
            CHECK(session.slowUpdates);
            CHECK(session.picture().profile == Profile::Balanced);
            session.pointer({499, 450}, 1);
            session.pointer({499, 450}, 0);
            session.suspend(true);
            session.suspend(false);
            waitFor(6);
            while (!session.done() && std::chrono::steady_clock::now() < limit)
                std::this_thread::sleep_for(2ms);
            CHECK(session.done() && session.updates == 6);
            return;
        }
        if (mode == "tcp_virtual" || mode == "tcp_resize_timeout") {
            waitFor(1);
            CHECK(session.encrypted && !session.mediaActive && !session.audioFrames && session.encoding == 6);
            auto initial = session.picture();
            CHECK(initial.canResize && !initial.canScale && !initial.canSelect);
            session.frames.read([](int w, int h, const uint32_t* pixels, const auto&) {
                CHECK(w == 1280 && h == 720 && pixels[0] == 0x336699);
            });
            DisplayMode retina{{800, 600}, {400, 300}};
            session.resizeDisplay(retina);
            session.pointer({7, 7}, 1); // Ignored until the complete replacement picture.
            session.resizeDisplay({{1600, 900}, {1600, 900}});
            if (mode == "tcp_virtual") {
                waitFor(2);
                auto p = session.picture();
                CHECK(p.display == retina && p.resizeStatus == ResizeStatus::Stable);
                CHECK(session.updates == 2 && !session.mediaActive);
                session.frames.read([](int w, int h, const uint32_t* pixels, const auto&) {
                    CHECK(w == 800 && h == 600 && pixels[0] == 0xff00 && pixels[w * h - 1] == 0xff);
                });
                session.pointer({799, 599}, 1);
                session.pointer({799, 599}, 0);
                while (!session.done() && std::chrono::steady_clock::now() < limit)
                    std::this_thread::sleep_for(2ms);
                return;
            }
        }
        while (!session.done() && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(2ms);
        CHECK(session.failure() == Failure::VirtualDisplay);
        CHECK(session.updates == (mode == "tcp_resize_timeout" ? 1u : 0u));
        return;
    }
    bool mediaTimeout = mode == "media_timeout" || mode == "media_no_udp" || mode == "media_no_picture";
    if (mediaTimeout) limit += 10s;
    if (mode == "media_refused" || mode == "media_unsupported" || mediaTimeout) {
        while (!session.done() && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(1ms);
        auto expected = mode == "media_no_udp" ? Failure::MediaNoUdp :
                        mode == "media_no_picture" ? Failure::MediaNoPicture : Failure::Media;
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
    auto paint = [&] {
        session.presented(session.frames.read([](int w, int h, const uint32_t* data, const auto&) {
            CHECK(w > 0 && h > 0 && data);
        }));
    };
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
        CHECK(!single.canScale); // This peer did not advertise remote scaling.
        session.presented(session.frames.read([](int w, int h, const uint32_t* pixels, const auto&) {
            CHECK(w == 16 && h == 8);
            CHECK(std::all_of(pixels, pixels + w * h, [](auto pixel) { return pixel == 0xff0000; }));
        }));
        session.key(42, 'a', true);
        session.key(42, 'a', false);
        while (!session.done() && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(1ms);
        CHECK(session.done() && session.failure() == Failure::Closed);
        return;
    }
    if (mode == "display_menu") {
        paint();
        session.openAppleMenu();
        waitFor(2);
        CHECK(session.picture().selected == 42);
        paint();
        std::this_thread::sleep_for(350ms); // Let the delayed menu key become due.
        session.character('a');
        while (!session.done() && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(1ms);
        CHECK(session.done() && session.failure() == Failure::Closed);
        return;
    }
    auto receipt = [&] {
        while (!session.done() && std::chrono::steady_clock::now() < limit) {
            if (auto result = session.takeClipboard()) return result->code;
            std::this_thread::sleep_for(1ms);
        }
        throw std::runtime_error("Missing pasteboard readback");
    };
    if (mode == "display_paste") {
        paint();
        session.setClipboardEnabled(true);
        session.pushClipboard("first");
        waitFor(2); // Reply queued before the switch. The UI handles it after painting.
        paint();
        const auto text = receipt();
        session.image("second");
        waitFor(3); // Reply after the switch, before the next paint.
        const auto image = receipt();
        // Acknowledged but not painted. Nothing from the old target may
        // reach the peer, even without a subsequent paste keystroke.
        session.pushClipboard("old display");
        CHECK(receipt() == ClipCode::ScreenChanged);
        session.image("old screenshot");
        CHECK(receipt() == ClipCode::ScreenChanged);
        session.pullClipboard();
        CHECK(receipt() == ClipCode::ScreenChanged);
        session.copyFromMac();
        CHECK(receipt() == ClipCode::ScreenChanged);
        session.macFilePath();
        CHECK(receipt() == ClipCode::ScreenChanged);
        paint();
        session.pushClipboard("third");
        CHECK(receipt() == ClipCode::Sent);
        CHECK(text == ClipCode::ScreenChanged);
        CHECK(image == ClipCode::ScreenChanged);
        session.stop();
        return;
    }
    if (mode == "display_pending") {
        CHECK(session.appleDrop && session.picture().selected == 14);
        paint();
        session.setClipboardEnabled(true);
        session.selectScreen(42);
        session.pushClipboard("during switch");
        CHECK(receipt() == ClipCode::ScreenChanged);
        session.character('x');
        session.pointer({1, 2}, 1);
        session.pointer({1, 2}, 0);
        session.scroll({1, 2}, 0, 12);
        session.dropAt({1, 2}, {16, 8});
        session.refresh();
        waitFor(2);
        auto result = session.takeClipboard();
        CHECK(result && result->code == ClipCode::Changed);
        CHECK(session.picture().selected == 14);
        session.character('y');
        session.pointer({3, 1}, 1); // Button is still held locally when the new display arrives.
        session.refresh();
        waitFor(3);
        CHECK(session.picture().selected == 42);
        // A capture of the next display isn't a paint of the user's window.
        session.frames.read([](int w, int h, const uint32_t* pixels, const auto&) {
            CHECK(w == 16 && h == 8 && pixels[0] == 42);
        }, Frames::Snapshot);
        session.pointer({2, 3}, 1, true);
        session.pointer({2, 3}, 0);
        session.pointer({2, 3}, 1);
        session.scroll({2, 3}, 12, 0);
        session.character('z');
        session.dropAt({2, 3}, {16, 8});
        session.refresh();
        waitFor(4);
        result = session.takeClipboard();
        CHECK(result && result->code == ClipCode::Changed);
        paint();
        session.pointer({4, 2}, 1, true);
        session.pointer({4, 2}, 9); // Fallback wheel pulse while the left button is held.
        session.pointer({4, 2}, 1);
        session.pointer({4, 2}, 5); // A new right press must not revive the left one.
        session.pointer({4, 2}, 1);
        session.pointer({4, 2}, 0);
        session.pointer({5, 3}, 1);
        session.pointer({6, 4}, 1, true);
        session.pointer({7, 5}, 0);
        session.character('b');
        session.selectScreen(14); // Ignored by the peer. Recover with a fresh picture.
        waitFor(5);
        CHECK(session.picture().selected == 42);
        session.character('s'); // Same display ID, but the recovery frame is still pending paint.
        paint();
        session.character('a');
        while (!session.done() && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(1ms);
        CHECK(session.done() && session.failure() == Failure::Closed);
        return;
    }
    if (mode == "display_switch" || mode == "display_resume") {
        auto checkPicture = [&](int width, uint32_t color) {
            bool drawn = false;
            session.presented(session.frames.read([&](int w, int h, const uint32_t* pixels, const auto&) {
                CHECK(w == width && h == 8);
                CHECK(std::all_of(pixels, pixels + w * h, [&](auto pixel) { return pixel == color; }));
                drawn = true;
            }));
            CHECK(drawn);
        };
        checkPicture(16, 0x112233);
        uint64_t count = 1;
        if (mode == "display_switch") {
            session.key(11, 0xffe1, true);
            unsigned index = 0;
            for (uint32_t screen : {42u, 14u, 0u, 42u}) {
                session.selectScreen(screen);
                waitFor(++count);
                CHECK(session.picture().selected == screen);
                checkPicture(screen ? 16 : 32, 0x445500 + index++);
                if (index == 1) CHECK(session.updates == count);
            }
            waitFor(++count);
            checkPicture(16, 0x445503);
        } else {
            limit += 8s; // Keep the changed desktop paused through one real keepalive.
            unsigned index = 0;
            for (int width : {16, 8, 8}) {
                session.suspend(true);
                waitFor(++count);
                if (!index) {
                    session.frames.read([](int w, int h, const uint32_t* pixels, const auto&) {
                        CHECK(w == 16 && h == 8 && pixels[0] == 0x778800 && pixels[127] == 0);
                    });
                    waitFor(++count);
                }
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
    if (mode == "idle" || mode.starts_with("recover") || mode == "link_timeout") {
        auto start = std::chrono::steady_clock::now();
        if (mode == "idle") {
            session.suspend(true);
            limit = start + 9s;
            waitFor(2);
            session.suspend(false);
        } else {
            session.key(42, 'a', true);
            session.pointer({4, 3}, 1);
            if (mode == "recover_copy") {
                session.setClipboardEnabled(true);
                session.copyFromMac(); // Keep the response unread until the link recovers.
            }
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
            if (mode == "recover_copy") {
                auto old = session.takeClipboard();
                CHECK(!old || old->code == ClipCode::Timeout);
                session.pullClipboard();
                CHECK(receipt() == ClipCode::Text);
            } else {
                CHECK(receipt() == ClipCode::FileSent && !session.takeClipboard());
            }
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
        CHECK(session.videoRecovered == 2 && session.videoMissing == 0);
        CHECK(session.reorderWaitMs == 20 && session.keyRequests == 0);
        bool drawn = false;
        session.frames.read([&](int w, int h, const uint32_t* pixels, const auto&) {
            CHECK(w == 64 && h == 48 && (pixels[0] & 0xff0000) > 0xc00000 && (pixels[0] & 255) < 50);
            drawn = true;
        });
        CHECK(drawn);
        session.stop();
        return;
    }
    if (mode == "media_play" || mode == "media_output_error" ||
        mode == "media" || mode == "media_avc" || mode == "media_no_runtime" ||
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
        CHECK(session.videoReceived == 8 && session.videoMissing == 1);
        CHECK(session.videoRecovered == (mode == "media_avc" ? 1u : 0u));
        CHECK(session.decodeUs > 0 && session.keyRequests >= 2 && session.videoUnits >= 3);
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
        if (mode == "media_play") CHECK(session.audioOutput == AudioState::Playing);
        if (mode == "media_output_error") CHECK(session.audioOutput == AudioState::OutputError);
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
        std::mt19937 bytes(20261229);
        std::string large(1024 * 1024 + 32768, '\0');
        for (auto& byte : large) byte = char(bytes());
        session.image(std::move(large));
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
    if (mode == "display_mirror") {
        auto menu = session.picture();
        CHECK(!menu.canSelect && menu.screens.size() == 1 && !menu.selected);
        CHECK(menu.canScale);
        session.limitPicture(1280);
        waitFor(2);
        CHECK(session.picture().scaled);
        paint();
        session.pointer({100, 100}, 0);
        session.limitPicture(0);
        waitFor(3);
        CHECK(!session.picture().scaled);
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
        paint();
        session.limitPicture(800);
        session.pointer({100, 100}, 0);
        waitFor(3);
        CHECK(session.picture().limit == 800);
        session.pointer({100, 100}, 0);
        // A point just inside a much larger old frame can round past the
        // right or bottom edge when the new display is smaller.
        session.pointer({7678, 4318}, 0, false, 0, {7680, 4320});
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

    apple::Policy busy, idle;
    for (int i = 1; i <= 20; ++i) {
        busy.sample(48000, 80, i * 80);
        idle.sample(48000, 80, i * 400);
    }
    CHECK(busy.target(1920, 1080) == 0.5);
    CHECK(idle.interval() == 0);

    apple::Policy automatic(true);
    CHECK(automatic.target(1920, 1080) == 1.0);
    CHECK(!automatic.sample(50000, 80, 1000));
    CHECK(!automatic.sample(50000, 80, 1080));
    CHECK(automatic.sample(50000, 80, 1160, true)); // The push pacer detected sustained load.
    CHECK(automatic.target(1920, 1080) == 2.0 / 3);
    for (int i = 1; i <= 40; ++i) automatic.sample(50000, 40, 1160 + i * 500, true);
    CHECK(automatic.target(1920, 1080) == 2.0 / 3);
    for (int i = 1; i <= 15; ++i) automatic.sample(50000, 10, 21160 + i * 100);
    CHECK(automatic.target(1920, 1080) == 2.0 / 3);
    CHECK(automatic.sample(50000, 10, 22760));
    CHECK(automatic.target(1920, 1080) == 1.0);
    // A shared screen already at 1280 can still build a queue. React to
    // the onset of sustained pacing, not a lone update at the same cap.
    for (bool automatic : {false, true}) {
        apple::Policy scaled(automatic);
        if (automatic) scaled.startReduced(1000);
        CHECK(!scaled.sample(50720, 46, 7046, false, 1. / 3));
        CHECK(!scaled.sample(51300, 63, 7125, false, 1. / 3));
        CHECK(scaled.sample(50700, 93, 7218, true, 1. / 3));
        CHECK(scaled.target(3840, 2160) == .25);
        CHECK(!scaled.sample(50700, 93, 7300, true, .25));
    }
    apple::Policy stale;
    CHECK(!stale.sample(50000, 15, 1000));
    CHECK(!stale.sample(50000, 93, 4000, true));
    CHECK(!stale.sample(50000, 93, 4200, true));

    // Mac may already obey the lower push rate. Busy updates of 80 ms
    // every 110 ms can still be too expensive in Low bandwidth.
    apple::Policy alreadyLow;
    for (int i = 1; i <= 15; ++i) alreadyLow.sample(50000, 80, i * 110, true);
    CHECK(alreadyLow.target(1920, 1080) == 0.5);
    apple::Policy repeated(true);
    for (int i = 1; i <= 20; ++i) repeated.sample(50000, 80, i * 80);
    CHECK(repeated.target(1920, 1080) == 2.0 / 3);
    for (int i = 21; i <= 90; ++i) repeated.sample(50000, 80, i * 80);
    CHECK(repeated.target(1920, 1080) == 0.5);
    CHECK(repeated.target(640, 360) == 1.0);
    for (int i = 1; i <= 40; ++i) busy.sample(48000, 30, 2000 + i * 500);
    CHECK(busy.interval() == 0);
}

static void stagedRecovery() {
    // Slow, fragmented updates at 1280. A relay may later send a tile
    // this small at full speed using only its accumulated burst credit.
    auto baseline = [] {
        apple::Policy policy(true);
        policy.startReduced(1000);
        for (unsigned i = 0; i < 4; ++i)
            policy.sample(22256, 32, 17600 + i * 100, true, 1.0 / 3, {2048, 32000});
        return policy;
    };
    auto nextStep = [](apple::Policy& policy, uint64_t& now) {
        for (int i = 0; i < 400; ++i) {
            now += 55;
            const double scale = policy.target(3840, 2160);
            const bool small = scale == .25;
            if (policy.sample(small ? 12516 : 22256, i % 5 ? 0 : 16, now, false, scale,
                              {2048, small ? 1600u : 3100u})) return true;
        }
        return false;
    };
    uint64_t now = 18000;
    auto direct = baseline();
    CHECK(nextStep(direct, now));
    CHECK(direct.target(3840, 2160) == .5);

    // Fresh updates of the previous size cannot confirm the next step.
    auto waiting = direct;
    for (unsigned i = 1; i <= 150; ++i)
        waiting.sample(56000, 2, now + i * 20, false, 1.0 / 3, {2048, 2000}, false);
    CHECK(waiting.target(3840, 2160) == .5);

    // 1080p exposes sustained pressure without requesting nine times
    // as many pixels. Return to 720p, not one step below it.
    auto limited = direct;
    CHECK(limited.sample(50016, 80, now + 100, true, .5, {2048, 76000}));
    CHECK(limited.target(3840, 2160) == 1.0 / 3);
    for (unsigned i = 1; i <= 700; ++i)
        limited.sample(22256, i % 5 ? 0 : 16, now + 100 + i * 55, false, 1.0 / 3, {2048, 3100});
    CHECK(limited.target(3840, 2160) == 1.0 / 3);

    // Smaller fast tiles alone are still insufficient at the new size.
    auto sparse = direct;
    for (unsigned i = 1; i <= 100; ++i)
        sparse.sample(22256, i % 5 ? 0 : 16, now + i * 55, false, .5, {2048, 3100});
    CHECK(sparse.target(3840, 2160) == .5);

    // A deeper dip should not erase a complete baseline from 720p.
    auto deep = baseline();
    now = 18000;
    CHECK(deep.reduce(now));
    CHECK(deep.target(3840, 2160) == .25);
    CHECK(nextStep(deep, now));
    CHECK(deep.target(3840, 2160) == 1.0 / 3);
    CHECK(nextStep(deep, now));
    CHECK(deep.target(3840, 2160) == .5);
    for (unsigned i = 1; i <= 36; ++i)
        deep.sample(50016, i % 2 ? 0 : 16, now + i * 55, false, .5, {2048, 7650});
    CHECK(deep.target(3840, 2160) == .5);
    for (unsigned i = 37; i <= 50; ++i)
        deep.sample(50016, i % 2 ? 0 : 16, now + i * 55, false, .5, {2048, 7650});
    CHECK(deep.target(3840, 2160) == 1.0);
}

static void recoveryPacing() {
    stagedRecovery();
    // A nearby relay can buffer over 1 MiB in the first second before
    // settling near 5 Mb/s. Lifting 720p to 4K multiplies pixel count by 9.
    apple::Policy relay(true);
    relay.startReduced(1000);
    for (uint64_t i = 0; i <= 41; ++i)
        relay.sample(27100, i % 6 ? 0 : 15, 22000 + i * 25, false, 1.0 / 3);
    CHECK(relay.target(3840, 2160) == 1.0 / 3);
    // Short, back-to-back updates can occupy almost the entire second.
    apple::UpdatePacer continuous;
    apple::StreamLoad stream;
    for (uint64_t i = 1; i <= 64; ++i) {
        continuous.sample(15500, 24, 23025 + i * 25);
        if (stream.sample(15500, 24, 23025 + i * 25) == apple::StreamLoad::State::Saturated) {
            continuous.backlog(23025 + i * 25);
            relay.reduce(23025 + i * 25);
        } else relay.sample(15500, 24, 23025 + i * 25, continuous.reduced(), 1.0 / 3);
    }
    CHECK(continuous.reduced() && continuous.interval() >= 60000);
    CHECK(relay.target(3840, 2160) == .25);
    apple::UpdatePacer unhurried;
    for (uint64_t i = 1; i <= 180; ++i)
        unhurried.sample(15500, 24, 23025 + i * 50);
    CHECK(!unhurried.reduced() && !unhurried.interval());

    // A relay can release its first few hundred KB faster than its
    // sustained rate. Don't promote during that initial burst.
    apple::Policy burst(true);
    burst.startReduced(1000);
    for (uint64_t i = 0; i < 16; ++i)
        burst.sample(i < 2 ? 50875 : 13750, i < 2 ? 16 : 0, 20000 + i * 15, false, 1.0 / 3);
    CHECK(burst.target(3840, 2160) == 1.0 / 3);
    for (uint64_t i = 1; i <= 80; ++i)
        burst.sample(13750, 0, 20225 + i * 34, false, 1.0 / 3);
    CHECK(burst.target(3840, 2160) == 1.0 / 3);
    for (uint64_t i = 1; i <= 60; ++i)
        burst.sample(24000, 2, 24000 + i * 50, false, 1.0 / 3);
    CHECK(burst.target(3840, 2160) == 1.0);

    // The relay batches records. A 15 KB update every 25 ms is close
    // to 5 Mb/s, even if each record is already buffered on arrival.
    apple::Policy buffered(true);
    buffered.startReduced(1000);
    for (uint64_t i = 1; i <= 1400; ++i)
        buffered.sample(15000, i % 12 == 0 ? 15 : 0, 1000 + i * 25, false, 1.0 / 3);
    CHECK(buffered.target(3840, 2160) == 1.0 / 3);
    // A genuine fast burst can also fit in one timer tick per update.
    for (uint64_t i = 1; i <= 64; ++i)
        buffered.sample(48000, 0, 36000 + i * 3, false, 1.0 / 3);
    CHECK(buffered.target(3840, 2160) == 1.0);

    // When a sustained stream is demonstrably split across socket reads,
    // the coarse Windows tick can hide the difference between 5 and 50 Mb/s.
    auto slowFragments = [](apple::Policy& policy, unsigned until, unsigned count) {
        for (unsigned i = count; i > 0; --i)
            policy.sample(22256, 32, until - i * 100, true, 1.0 / 3, {2048, 32000});
    };
    auto recovery = [&](unsigned prefix, unsigned us, unsigned every, unsigned gap,
                        bool manual = false, unsigned prior = 4, bool fineTick = false) {
        apple::Policy candidate(!manual);
        candidate.startReduced(1000);
        slowFragments(candidate, 18000, prior);
        for (unsigned i = 1; i <= 160; ++i) {
            if (candidate.target(3840, 2160) == .5) {
                candidate.sample(50016, i % 2 ? 0 : 16, 18000 + i * gap, false, .5, {2048, 7650});
                continue;
            }
            const unsigned ms = fineTick ? 4 : (i % 5 ? 0 : 16);
            candidate.sample(22256, ms, 18000 + i * gap, false, 1.0 / 3,
                             {i % every ? 0u : prefix, us});
        }
        return candidate.target(3840, 2160);
    };
    // A 5 Mb/s relay with 32 KiB of credit can send every 22 KiB tile at
    // 50 Mb/s. No evidence of improvement at this size, even on a fine clock.
    CHECK(recovery(2048, 3100, 1, 55, false, 0) == 1.0 / 3);
    CHECK(recovery(2048, 3100, 1, 55, false, 0, true) == 1.0 / 3);
    CHECK(recovery(2048, 3100, 1, 55, false, 2) == 1.0 / 3);
    CHECK(recovery(2048, 3100, 1, 55, false, 4, true) == 1.0);
    CHECK(recovery(2048, 3100, 1, 55) == 1.0);
    CHECK(recovery(2048, 3100, 1, 55, true) == 1.0 / 3);
    CHECK(recovery(2048, 3100, 2, 55) == 1.0 / 3);
    CHECK(recovery(2048, 3100, 1, 25) == 1.0 / 3);
    CHECK(recovery(2048, 32000, 1, 55) == 1.0 / 3);
    CHECK(recovery(2048, 210, 1, 55) == 1.0 / 3);
    CHECK(recovery(17500, 1600, 1, 55) == 1.0 / 3);
    CHECK(recovery(22256, 3100, 1, 55) == 1.0 / 3);

    apple::Policy afterPause(true);
    afterPause.startReduced(1000);
    slowFragments(afterPause, 17000, 4);
    for (unsigned i = 0; i < 100; ++i)
        afterPause.sample(22256, 0, 20000 + i * 55, false, 1.0 / 3, {2048, 3100});
    CHECK(afterPause.target(3840, 2160) == 1.0 / 3);

    // Stale fast fragments before a pause cannot pay for a later step.
    apple::Policy interrupted(true);
    interrupted.startReduced(1000);
    for (unsigned start : {17000u, 22000u}) {
        slowFragments(interrupted, start, 4);
        for (unsigned i = 0; i < 31; ++i)
            interrupted.sample(22256, 0, start + 55 * i, false, 1.0 / 3, {2048, 3100});
        CHECK(interrupted.target(3840, 2160) == 1.0 / 3);
    }
    // The latest fragment alone now projects to more than the frame budget.
    for (unsigned i = 31; i <= 37; ++i)
        interrupted.sample(22256, 0, 22000 + 55 * i, false, 1.0 / 3, {2048, i == 37 ? 8200u : 3100u});
    CHECK(interrupted.target(3840, 2160) == 1.0 / 3);

    // A fresh slowdown must outweigh earlier fast frames in the same
    // recovery window, even before the push pacer sees a sustained queue.
    apple::Policy latest(true);
    latest.startReduced(1000);
    for (uint64_t i = 0; i <= 20; ++i)
        latest.sample(22200, i < 12 ? 2 : 34, 20000 + 50 * i, false, 2.0 / 3);
    CHECK(latest.target(1920, 1080) == 2.0 / 3);
    for (uint64_t i = 1; i <= 30; ++i)
        latest.sample(22200, 2, 21000 + 50 * i, false, 2.0 / 3);
    CHECK(latest.target(1920, 1080) == 1);

    // Fast 720p tiles often finish in one timer tick for many seconds.
    // Only try native size if the projected cost fits the observed cadence.
    apple::Policy batched(true), dense(true);
    batched.startReduced(1000);
    dense.startReduced(1000);
    for (uint64_t i = 1; i <= 1040; ++i) {
        batched.sample(22200, 0, 1000 + 50 * i, false, 2.0 / 3);
        dense.sample(15000, 0, 1000 + 25 * i, false, 2.0 / 3);
    }
    CHECK(batched.target(1920, 1080) == 1);
    CHECK(dense.target(1920, 1080) == 2.0 / 3);

    // Small background changes after login are not a bandwidth test.
    apple::Policy background(true);
    background.startReduced(1000);
    for (uint64_t i = 1; i <= 480; ++i)
        background.sample(i % 4 ? 1452 : 8504, 0, 1000 + i * 125, false, 1.0 / 3);
    CHECK(background.target(3840, 2160) == 1.0 / 3);
    for (uint64_t i = 1; i <= 64; ++i)
        background.sample(6000, 3, 62000 + i * 50, false, 1.0 / 3);
    CHECK(background.target(3840, 2160) == 1.0);

    // A 4K image becomes 720p. A 54 KB change now costs just 6 KB.
    for (uint64_t bytes : {6000u, 12000u, 24000u}) {
        apple::UpdatePacer pushes;
        apple::Policy scaling(true);
        uint64_t now = 0;
        for (int i = 0; i < 3; ++i) {
            now += 80;
            pushes.sample(54000, 80, now);
            scaling.sample(54000, 80, now, pushes.reduced(), 1.0);
        }
        CHECK(pushes.reduced() && scaling.target(3840, 2160) == 1.0 / 3);
        for (int i = 0; i < 180; ++i) {
            now += 110;
            pushes.sample(64, 0, now);
            scaling.sample(64, 0, now, pushes.reduced(), 1.0 / 3);
        }
        CHECK(pushes.reduced() && scaling.target(3840, 2160) == 1.0 / 3);
        for (int i = 0; i < 400; ++i) {
            now += std::max(50u, pushes.interval() / 1000);
            pushes.sample(bytes, 3, now);
            scaling.sample(bytes, 3, now, pushes.reduced(), scaling.target(3840, 2160));
        }
        CHECK(!pushes.interval() && !pushes.reduced());
        CHECK(scaling.target(3840, 2160) == 1);
    }
    // One unchanged workload at 5 Mb/s, then a sustained recovery.
    apple::Policy policy(true);
    apple::UpdatePacer pacer;
    uint64_t now = 0;
    int changes = 0;
    auto play = [&](uint64_t end, unsigned bytesPerMs) {
        while (now < end) {
            auto scale = policy.target(3200, 1800);
            auto bytes = unsigned(110000 * scale * scale + .5);
            auto elapsed = (bytes + bytesPerMs - 1) / bytesPerMs;
            now += std::max({50u, pacer.interval() / 1000, elapsed});
            pacer.sample(bytes, elapsed, now);
            if (policy.sample(bytes, elapsed, now, pacer.reduced(), scale)) ++changes;
        }
    };
    play(90000, 625);
    CHECK(changes == 1 && policy.target(3200, 1800) == .4);
    play(115000, 6250);
    CHECK(changes == 2 && policy.target(3200, 1800) == 1);

    // A brief burst of spare bandwidth early in the cooldown must
    // not mask a link that has slowed again by the time we can probe.
    apple::Policy probe(true);
    CHECK(probe.sample(50000, 80, 1000, true));
    auto feed = [&](uint64_t start, uint64_t end, unsigned cost) {
        for (uint64_t t = start; t <= end; t += 100)
            probe.sample(24000, cost, t, false, probe.target(3200, 1800));
    };
    feed(1100, 14000, 1);
    feed(14100, 16500, 25);
    CHECK(probe.target(3200, 1800) == .4);
    feed(16600, 20000, 3);
    CHECK(probe.target(3200, 1800) == 1);
    CHECK(probe.sample(110000, 176, 20200, true));
    feed(20300, 41000, 3);
    CHECK(probe.target(3200, 1800) == .4);
    feed(41100, 53000, 3);
    CHECK(probe.target(3200, 1800) == 1);
}

static void smallUpdateStream() {
    using Load = apple::StreamLoad::State;
    // Twenty small updates arrive together every 100 ms. Only the first
    // carries the time spent waiting for the whole record.
    apple::StreamLoad packed, buffered, spare;
    bool signalled = false;
    for (uint64_t row = 0; row < 18; ++row) {
        auto now = 1000 + row * 100;
        for (unsigned tile = 0; tile < 20; ++tile) {
            if (packed.sample(3084, tile ? 0 : 98, now) == Load::Saturated) signalled = true;
            const auto delivered = buffered.sample(3084, 0, now);
            const bool sustained = !tile && row >= 10 && row % 5 == 0;
            CHECK(delivered == (sustained ? Load::Spare : Load::Normal));
            CHECK(spare.sample(3084, tile ? 0 : 50, now) == Load::Normal);
        }
        if (row < 10) CHECK(!signalled);
    }
    CHECK(signalled);

    // At 5 Mb/s a 3 KiB update can arrive entirely between timer ticks.
    // Confirm the receiver really spent that time waiting for fragments.
    apple::StreamLoad split, fast, firstOnly, quiet, mostlyBuffered, afterPause;
    bool busy = false;
    for (uint64_t i = 0; i < 400; ++i) {
        auto now = 1000 + i * 5;
        if (split.sample(3084, 1, now, {2048, 1700}) == Load::Saturated) busy = true;
        if (i < 200) CHECK(!busy);
        CHECK(fast.sample(3084, 0, now, {2048, 200}) == Load::Normal);
        CHECK(firstOnly.sample(3084, 1, now, {2048, i < 110 ? 1700u : 0u}) == Load::Normal);
        CHECK(quiet.sample(3084, 1, 1000 + i * 12, {2048, 1700}) == Load::Normal);
        CHECK(mostlyBuffered.sample(3084, 1, now, {3072, 1700}) == Load::Normal);
        CHECK(afterPause.sample(3084, 1, now + (i / 150) * 500, {2048, 1700}) == Load::Normal);
    }
    CHECK(busy);
}

static void pacedDctRegions() {
    using Demand = apple::DemandUpdates;
    Demand virtualScreen, shared, unpaced, small, sparse, fast, oneTick;
    for (uint64_t i = 0; i <= 3; ++i) {
        const auto now = 1000 + 100 * i;
        // No single rectangle is large or slow. Together they keep
        // other changes waiting over several subscription intervals.
        CHECK(virtualScreen.sample(3500, 0, now, 80000, true) == (i == 3));
        CHECK(!shared.sample(3500, 0, now, 80000, false));
        CHECK(!unpaced.sample(3500, 0, now, 0, true));
        CHECK(!small.sample(280, 0, now, 80000, true));
        CHECK(!sparse.sample(32000, 0, 1000 + 400 * i, 80000, true));
        CHECK(!fast.sample(120000, 0, now, 80000, true));
        CHECK(!oneTick.sample(3500, 0, 1000, 80000, true));
    }
}

static void inputDuringDemand() {
    using Demand = apple::DemandUpdates;
    using Event = Demand::Event;
    Demand light;
    CHECK(!light.interact(950));
    light.begin(1000, true);
    CHECK(light.poll(1000) == Event::Request);
    CHECK(!light.interact(1020)); // No answer yet.
    light.received(4000, 1030);
    CHECK(light.interact(1040));
    CHECK(light.boosting());
    const auto end = light.deadline();
    CHECK(end == 1100);
    light.received(2000, 1050);
    CHECK(!light.interact(1070) && light.deadline() == end);
    CHECK(light.poll(end - 1) == Event::None);
    CHECK(light.poll(end) == Event::PauseAndRequest);
    CHECK(!light.boosting() && light.active());
    CHECK(!light.interact(1110));
    light.received(4000, 1130);
    CHECK(light.poll(1130) == Event::Request);
    CHECK(light.interact(1190));
    CHECK(light.poll(1250) == Event::PauseAndRequest);
    CHECK(!light.interact(1450)); // The next response is stalled.
    CHECK(light.poll(2450) == Event::Resume);
    CHECK(!light.boosting() && !light.interact(2460));

    Demand busy;
    busy.begin(3000, true);
    CHECK(busy.poll(3000) == Event::Request);
    busy.received(256 * 1024, 3030);
    CHECK(!busy.interact(3040));
    for (uint64_t now = 3040; now < 3400; now += 40) {
        CHECK(busy.poll(now) == Event::Request);
        busy.received(1024, now + 5);
    }
    CHECK(busy.interact(3400)); // Only small changes since the large one.
    busy = {};
    CHECK(!busy.deadline() && !busy.boosting());

    // Reserve room for the click following a move. Replaying the
    // same traffic must not give a second move the same priority.
    Demand moved;
    moved.begin(4000, true);
    CHECK(moved.poll(4000) == Event::Request);
    moved.received(1024, 4010);
    CHECK(moved.interact(4020, true));
    moved.received(196 * 1024, 4070);
    CHECK(moved.poll(4110) == Event::PauseAndRequest);
    moved.received(1024, 4130);
    CHECK(!moved.interact(4192, true));
    CHECK(moved.interact(4192));
    CHECK(moved.poll(4252) == Event::PauseAndRequest);
    moved.received(200 * 1024, 4280);
    CHECK(!moved.interact(4360)); // The reserve is bounded.

    Demand cursor;
    cursor.begin(5000, true);
    CHECK(cursor.poll(5000) == Event::Request);
    cursor.received(1200, 5010);
    CHECK(cursor.interact(5020, true));
    CHECK(cursor.poll(5110) == Event::PauseAndRequest);
    cursor.received(1600, 5120);
    CHECK(!cursor.interact(5140, true));
    CHECK(cursor.interact(5140));
}

static void demandUpdates() {
    using Demand = apple::DemandUpdates;
    using Event = Demand::Event;
    Demand busy, brief, fast, withinBudget, sparse, split;
    for (uint64_t i = 0; i <= 10; ++i) {
        const auto now = 1000 + 20 * i;
        // Distinct, costly updates arrive much more often than requested.
        CHECK(busy.sample(16384, i % 2 ? 20 : 0, now, 80000) == (i == 10));
        CHECK(!brief.sample(16384, 20, now + (i > 6 ? 400 : 0), 80000));
        CHECK(!fast.sample(16384, 0, now, 80000));
        CHECK(!withinBudget.sample(16384, 20, now, 20000));
        CHECK(!sparse.sample(768, 20, now, 80000));
        CHECK(!split.sample(32768, 64, 1000 + (i / 4) * 110, 80000));
    }
    CHECK(!busy.active());
    busy.begin(1200, true);
    CHECK(busy.active() && busy.poll(1200) == Event::Request);
    CHECK(busy.poll(1450) == Event::None);
    busy.received(18000, 1500);
    CHECK(busy.poll(1500) == Event::Request);
    busy.received(18000, 1510);
    CHECK(busy.poll(1529) == Event::None);
    CHECK(busy.poll(1530) == Event::Request);
    CHECK(busy.poll(2600) == Event::None);
    CHECK(busy.poll(2730) == Event::Resume);
    CHECK(!busy.active() && !busy.deadline());

    // Keep waiting if part of the requested picture is already here.
    // A slow reply must not open the flood of updates again.
    Demand partial;
    partial.begin(2000, false);
    CHECK(partial.poll(2000) == Event::Request);
    CHECK(partial.poll(3200, true) == Event::None);
    CHECK(partial.deadline() == 3400);
    CHECK(partial.poll(3400, true) == Event::None);
    partial.received(90000, 3510);
    CHECK(partial.poll(3510) == Event::Request);
    CHECK(partial.poll(4710) == Event::Resume);

    // Tiny periodic changes cannot hold on-demand mode indefinitely.
    busy.begin(4000, true);
    for (uint64_t t = 4000; t < 5500; t += 50) {
        CHECK(busy.poll(t) == Event::Request);
        busy.received(100, t + 10);
    }
    CHECK(busy.poll(5500) == Event::Resume);

    Demand recovered;
    recovered.begin(6000, true);
    for (uint64_t t = 6000; t < 8000; t += 40) {
        CHECK(recovered.poll(t) == Event::Request);
        recovered.received(40000, t + 20);
    }
    // The first full second ended with the reply at 7020.
    CHECK(recovered.poll(8000) == Event::Request);
    recovered.received(40000, 8020);
    recovered.received(8000, 8020);
    CHECK(recovered.poll(8020) == Event::Recovered);

    // A fast burst followed by an ordinary second is not recovery.
    Demand burst;
    burst.begin(9000, true);
    for (uint64_t t = 9000; t < 11000; t += 40) {
        CHECK(burst.poll(t) == Event::Request);
        burst.received(t < 10000 ? 85000 : 8000, t + 20);
    }
    CHECK(burst.poll(11000) == Event::Request);
    burst.received(8000, 11020);
    CHECK(burst.poll(11030) == Event::Request);
}

static void sharedPullBudget() {
    using Demand = apple::DemandUpdates;
    using Event = Demand::Event;
    Demand light, virtualScreen, queued, large;
    for (auto* flow : {&light, &virtualScreen, &queued, &large}) {
        flow->begin(1000, flow == &virtualScreen);
        CHECK(flow->poll(1000) == Event::Request);
        if (flow == &queued) flow->received(48 * 1024, 1002);
        flow->received(flow == &large ? 5600 : 1024, 1004);
        CHECK(flow->poll(1014) == Event::None);
        if (flow == &light) {
            CHECK(flow->poll(1015) == Event::Request);
            CHECK(flow->poll(1045) == Event::None); // No outstanding duplicates.
        } else {
            CHECK(flow->poll(1015) == Event::None);
            CHECK(flow->poll(1030) == Event::Request);
        }
    }
}

static void sharedInputUnderLoad() {
    using Demand = apple::DemandUpdates;
    using Event = Demand::Event;
    Demand flow;
    flow.begin(2000, false);
    for (uint64_t i = 0; i < 8; ++i) {
        const auto now = 2000 + 60 * i;
        CHECK(flow.poll(now) == Event::Request);
        flow.received(24 * 1024, now + 10);
    }
    // The client already received a burst on the paused subscription.
    // Save the next short push for a click. Movement can still pull.
    CHECK(!flow.interact(2480, true));
    CHECK(flow.poll(2480) == Event::Request);
    flow.received(2048, 2490);
    CHECK(flow.interact(2500));
    CHECK(flow.boostInterval() == 5000);
    CHECK(flow.poll(2544) == Event::None);
    CHECK(flow.poll(2545) == Event::PauseAndRequest);
    CHECK(flow.poll(3745) == Event::Resume);
    flow.begin(4000, false);
    CHECK(flow.poll(4000) == Event::Request);
    flow.received(2048, 4030);
    CHECK(flow.interact(4040, true));
}

static void recoveryAfterInputBurst() {
    using Demand = apple::DemandUpdates;
    using Event = Demand::Event;
    // Several hundred regions can follow a short push. Two windows
    // including those bursts do not prove the link can sustain them.
    auto check = [](bool tcpVirtual, bool sustained) {
        Demand flow;
        flow.begin(1000, tcpVirtual);
        CHECK(flow.poll(1000) == Event::Request);
        for (uint64_t t = 1004; t <= 3000; t += 4) {
            flow.received(3900, t);
            if (t == 1004) CHECK(flow.interact(t));
            CHECK(flow.poll(t) != Event::Recovered);
        }
        if (!sustained) {
            CHECK(flow.poll(5000) == Event::Resume);
        } else {
            for (uint64_t t = 3004; t <= 4000; t += 4) {
                flow.received(3900, t);
                CHECK((flow.poll(t) == Event::Recovered) == (t == 4000));
            }
        }
    };
    for (bool tcpVirtual : {false, true}) {
        check(tcpVirtual, false);
        check(tcpVirtual, true);
    }
}

static void motionAfterSmallChanges() {
    using Demand = apple::DemandUpdates;
    // A scaled desktop can stay busy with small regions without ever
    // having entered demand mode. A relay can then burst at high speed.
    Demand scaled, native, fixed, quick, brief, sparse, expired, single;
    for (uint64_t i = 0; i <= 64; ++i) {
        const auto now = 1000 + i * 16;
        for (auto* flow : {&scaled, &quick, &expired, &single})
            CHECK(!flow->sample(312, 0, now, 0, false, true));
        CHECK(!native.sample(312, 0, now, 0));
        CHECK(!fixed.sample(312, 0, now, 0, true));
        if (i > 60) CHECK(!brief.sample(312, 0, now, 0, false, true));
        if (i == 0 || i == 64) CHECK(!sparse.sample(312, 0, now, 0, false, true));
    }
    for (uint64_t i = 0; i <= 4; ++i) {
        const auto now = 2040 + i * 20;
        CHECK(scaled.sample(49152, 15, now, 0, false, true) == (i == 4));
        CHECK(!native.sample(49152, 15, now, 0));
        CHECK(!fixed.sample(49152, 15, now, 0, true));
        CHECK(!quick.sample(49152, 0, now, 0, false, true));
        CHECK(!brief.sample(49152, 15, now, 0, false, true));
        CHECK(!sparse.sample(49152, 15, now, 0, false, true));
        CHECK(!expired.sample(49152, 15, now + 2000, 0, false, true));
        CHECK(!single.sample(49152, 15, 2040, 0, false, true));
    }
}

static void busyBeforeSlowRecord() {
    // A narrow link can spend much of its time receiving 4-5 KiB
    // regions before a large record arrives. Samples must be recent.
    using Demand = apple::DemandUpdates;
    Demand trickle, fast, packed, light, shortBurst;
    for (uint64_t i = 0; i <= 8; ++i) {
        const auto now = 1000 + i * 30;
        CHECK(!trickle.sample(4700, i % 3 ? 16 : 0, now, 0));
        CHECK(!fast.sample(4700, 0, now, 0));
        CHECK(!packed.sample(4700, 16, 1240, 0));
        CHECK(!light.sample(320, 16, now, 0));
        if (i < 4) CHECK(!shortBurst.sample(4700, 16, now, 0));
    }
    CHECK(trickle.recentSlowRegion(1320));
    CHECK(!trickle.recentSlowRegion(1500));
    CHECK(!fast.recentSlowRegion(1320));
    CHECK(!packed.recentSlowRegion(1320));
    CHECK(!light.recentSlowRegion(1320));
    CHECK(!shortBurst.recentSlowRegion(1160));
    trickle.begin(1600, false);
    CHECK(!trickle.recentSlowRegion(1610));
}

static void slowRecordTiming() {
    using Progress = apple::RecordProgress;
    using Demand = apple::DemandUpdates;

    const Progress burst{37000, 20480, 8192, 80000};
    CHECK(burst.slow(true) && !burst.slow(false));
    CHECK((!Progress{32767, 10240, 2048, 80000}.slow(true)));
    CHECK((!Progress{37000, 10239, 2048, 80000}.slow(true)));
    CHECK((!Progress{37000, 10240, 2048, 63999}.slow(true)));
    CHECK((!Progress{37000, 28000, 16384, 80000}.slow(true)));
    CHECK((!Progress{37000, 22000, 2048, 80000}.slow(true)));

    // One slow update allows an early pause only with a second slow record.
    const Progress busy{37000, 20480, 8192, 48000};
    const Progress slow{37000, 6144, 2048, 16000};
    Demand prior;
    CHECK(!prior.pauseForRecord(burst, 900));
    CHECK(!prior.sample(37000, 150, 1000, 0));
    CHECK(prior.pauseForRecord(busy, 1048));
    // Same wire record and payload as the buffered virtual desktop. A late
    // first read is not evidence of congestion until the measured tail is slow.
    CHECK(!prior.pauseForRecord({36064, 20480, 8192, 34978}, 1048));
    CHECK(prior.pauseForRecord({36064, 20480, 8192, 48000}, 1048));
    CHECK(!prior.pauseForRecord({37000, 20480, 8192, 30000}, 1030));
    CHECK(prior.pauseForRecord({37000, 20992, 8192, 40000}, 1040));
    CHECK(!prior.pauseForRecord({37000, 20993, 8192, 40000}, 1040));
    CHECK(!prior.pauseForRecord({37000, 20480, 8192, 39999}, 1040));
    CHECK(!prior.pauseForRecord(slow, 1050));
    CHECK(!prior.pauseForRecord(burst, 1201));

    // The coarse clock may round each small update to zero. Only four
    // measured transfers enable the earliest decision.
    Demand measured, medium, fast, buffered, interrupted;
    for (uint64_t i = 0; i < 4; ++i) {
        const auto now = 1000 + i * 30;
        CHECK(!measured.sample(4664, 0, now, 0, false, false, {2048, 10600}));
        CHECK(!medium.sample(4664, 0, now, 0, false, false, {2048, 4300}));
        CHECK(!fast.sample(4664, 0, now, 0, false, false, {2048, 2100}));
        CHECK(!buffered.sample(4664, 0, now, 0, false, false, {3500, 10600}));
        CHECK(!interrupted.sample(4664, 0, now, 0, false, false, {2048, 10600}));
        if (i == 2) CHECK(!interrupted.sample(300, 0, now + 2, 0));
        CHECK(measured.pauseForRecord(slow, now + 16) == (i == 3));
    }
    CHECK(!interrupted.pauseForRecord(slow, 1106));
    CHECK(!fast.pauseForRecord(slow, 1106));
    CHECK(!buffered.pauseForRecord(slow, 1106));
    CHECK(medium.pauseForRecord({37000, 12288, 2048, 16400}, 1106));
    CHECK(!medium.pauseForRecord({37000, 16384, 2048, 16000}, 1106));
    CHECK(measured.pauseForRecord({37000, 14336, 2048, 16000}, 1106));
    CHECK(!measured.pauseForRecord({37000, 14337, 2048, 16000}, 1106));
    CHECK(!measured.pauseForRecord({37000, 6143, 2048, 21000}, 1111));
    CHECK(!measured.pauseForRecord({37000, 6144, 2048, 15999}, 1106));
    CHECK(measured.pauseForRecord({37000, 10240, 2048, 16000}, 1106));
    CHECK(!measured.pauseForRecord({37000, 30000, 25000, 20000}, 1110));
    CHECK(measured.pauseForRecord(slow, 1154));
    CHECK(!measured.pauseForRecord(slow, 1155));
    CHECK(!measured.pauseForRecord(slow, 1191));
    CHECK(!measured.sample(4664, 0, 1300, 0, false, false, {2048, 10600}));
    CHECK(!measured.pauseForRecord(slow, 1316));
}

static void splitReadJitter() {
    using Demand = apple::DemandUpdates;
    const apple::RecordProgress slow{37000, 12288, 2048, 16400};
    // Occasional coalesced or very quick reads break a streak on a
    // loaded viewer. Still require four measurements and a recent one.
    Demand mixed, few, fast, idle;
    const uint64_t times[] = {4357, 4507, 86, 3050, 4615, 4220, 4601, 200};
    for (uint64_t i = 0; i < 8; ++i) {
        const auto now = 1000 + i * 25;
        CHECK(!mixed.sample(4664, 0, now, 0, false, false, {2048, times[i]}));
        CHECK(!few.sample(4664, 0, now, 0, false, false, {2048, i >= 5 ? 4500u : 200u}));
        CHECK(!fast.sample(4664, 0, now, 0, false, false, {2048, i < 6 ? 4500u : 200u}));
        CHECK(!idle.sample(4664, 0, now + (i >= 5 ? 80 : 0), 0, false, false, {2048, 4500}));
    }
    CHECK(mixed.pauseForRecord(slow, 1215));
    CHECK(!mixed.pauseForRecord({37000, 12288, 2048, 8000}, 1215));
    CHECK(!few.pauseForRecord(slow, 1215));
    CHECK(!fast.pauseForRecord(slow, 1215));
    CHECK(!idle.pauseForRecord(slow, 1295));
}

static void pacedDctTiming() {
    using Demand = apple::DemandUpdates;
    // 37 kB at 5 Mb/s fits an 80 ms cadence. The coarse clock can
    // round the transfer to 62 ms and the frame spacing to 78 ms.
    for (bool tcpVirtual : {false, true}) {
        Demand spare, full;
        for (uint64_t i = 0; i < 8; ++i) {
            CHECK(!spare.sample(37000, 62, 1000 + i * 78, 80000, tcpVirtual, false,
                                 {2048, 56200}, 1000 + i * 80));
        }
        CHECK(!full.sample(37000, 62, 1000, 0, tcpVirtual, false, {2048, 56200}, 1000));
        CHECK(full.sample(37000, 62, 1062, 0, tcpVirtual, false, {2048, 56200}, 1060));

        // One late frame shortens the next interval. Keep the pair
        // together, then react if the following transfer is also busy.
        Demand jitter;
        CHECK(!jitter.sample(37000, 62, 1000, 0, tcpVirtual, false, {2048, 56200}, 1000));
        CHECK(!jitter.sample(37000, 62, 1094, 0, tcpVirtual, false, {2048, 56200}, 1093));
        CHECK(!jitter.sample(37000, 47, 1156, 0, tcpVirtual, false, {2048, 56200}, 1160));
        CHECK(jitter.sample(37000, 62, 1218, 0, tcpVirtual, false, {2048, 56200}, 1220));
    }
    Demand sparse;
    for (uint64_t i = 0; i < 4; ++i)
        CHECK(!sparse.sample(4664, 0, 1000 + i * 80, 0, false, false, {2048, 4300}));
    CHECK(!sparse.pauseForRecord({37000, 12288, 2048, 16400}, 1330));
}

static void slowDctProgress() {
    using Demand = apple::DemandUpdates;
    using Event = Demand::Event;
    Demand prior, standAlone, shortUpdate;
    CHECK(!standAlone.recentSlowRegion(1000));
    CHECK(!shortUpdate.sample(37000, 16, 1000, 0));
    CHECK(!shortUpdate.recentSlowRegion(1080));
    CHECK(!prior.sample(37000, 148, 1000, 0));
    CHECK(prior.recentSlowRegion(1080));
    CHECK(!prior.recentSlowRegion(1250));
    CHECK(!prior.sample(37000, 0, 1320, 0));
    CHECK(!prior.recentSlowRegion(1400));
    prior.begin(1500, false);
    CHECK(!prior.recentSlowRegion(1550));

    // When the partial record itself triggered demand mode, the first
    // request may not have gone out yet. Neither timer may restart push.
    Demand initial;
    initial.begin(5000, false);
    CHECK(initial.poll(5000, true) == Event::None);
    CHECK(initial.poll(6500, true) == Event::None);
    CHECK(initial.poll(6700, true) == Event::None);
    initial.received(37000, 6730, 1730);
    CHECK(initial.poll(6750) == Event::None);
    CHECK(initial.poll(6900) == Event::Request);
    CHECK(initial.poll(8100) == Event::Resume);
}

static void returningMotion() {
    using Demand = apple::DemandUpdates;
    using Event = Demand::Event;
    // Resuming after an idle timeout says nothing about the capacity of
    // the relay. A few small changes can precede sudden motion by seconds.
    Demand shared, clean, fast, burst, late, fixed, recovered;
    for (auto* flow : {&shared, &fast, &burst, &late, &fixed}) {
        flow->begin(1000, flow == &fixed);
        CHECK(flow->poll(1000) == Event::Request);
        CHECK(flow->poll(2200) == Event::Resume);
        CHECK(!flow->active());
        CHECK(!flow->sample(6000, 16, 3200, 0));
    }
    recovered.begin(4000, false);
    for (uint64_t i = 0; i < 50; ++i) recovered.received(40000, 4040 + 40 * i);
    CHECK(recovered.poll(6000) == Event::Recovered);
    for (uint64_t i = 0; i <= 4; ++i) {
        auto now = 24000 + i * 20;
        // Several chunks on a single tick are not several time samples.
        CHECK(!burst.sample(64000, 15, 24000, 0));
        CHECK(!fast.sample(49152, 0, now, 0));
        CHECK(!late.sample(49152, 15, now + 30000, 0));
        CHECK(!fixed.sample(49152, 15, now, 0, true));
        CHECK(!clean.sample(49152, 15, now, 0));
        CHECK(!recovered.sample(49152, 15, now, 0));
        CHECK(shared.sample(49152, i == 2 ? 15 : 0, now, 0) == (i == 4));
    }
}

static void quietSharedUpdates() {
    using Demand = apple::DemandUpdates;
    using Event = Demand::Event;
    // The Mac can rotate through many tiny regions on a mostly static
    // screen. Even an occasional 1.5 KiB marker must not hold it back.
    Demand shared, busy, fixed, large;
    shared.begin(1000, false);
    busy.begin(1000, false);
    fixed.begin(1000, true);
    large.begin(1000, false);
    for (auto* flow : {&shared, &busy, &fixed, &large})
        CHECK(flow->poll(1000) == Event::Request);
    for (uint64_t i = 1; i <= 100; ++i) {
        const auto now = 1000 + 10 * i;
        const auto amount = i % 8 == 0 ? 1600 : 288;
        shared.received(amount, now);
        fixed.received(amount, now);
        for (int n = 0; n < 4; ++n) busy.received(800, now);
        large.received(2048, now);
        if (i != 100) {
            for (auto* flow : {&shared, &busy, &fixed, &large})
                CHECK(flow->poll(now) != Event::Resume);
        }
    }
    CHECK(shared.poll(2000) == Event::Resume);
    for (auto* flow : {&busy, &fixed, &large}) {
        CHECK(flow->poll(2000) != Event::Resume);
        CHECK(flow->active());
    }
}

static void sharedMotion() {
    using Demand = apple::DemandUpdates;
    using Event = Demand::Event;
    Demand pair;
    pair.begin(1000, false);
    CHECK(pair.poll(1000) == Event::Request);
    pair.received(2048, 1032);
    CHECK(pair.interact(1040, true));
    CHECK(pair.boostInterval() == 5000);
    pair.received(2048, 1140);
    CHECK(pair.poll(1190) == Event::None);
    CHECK(pair.interact(1200));
    CHECK(pair.boostInterval() == 0);
    CHECK(pair.poll(1275) == Event::PauseAndRequest);
    CHECK(pair.poll(1320) == Event::None);

    // A stream of pointer moves cannot extend an existing window.
    Demand moves;
    moves.begin(2000, false);
    CHECK(moves.poll(2000) == Event::Request);
    moves.received(2048, 2032);
    CHECK(moves.interact(2040, true));
    moves.received(2048, 2180);
    CHECK(!moves.interact(2190, true));
    CHECK(moves.poll(2309) == Event::None);
    CHECK(moves.poll(2310) == Event::PauseAndRequest);

    // A large change must stop the hover burst before it consumes the link.
    Demand costly;
    costly.begin(3000, false);
    CHECK(costly.poll(3000) == Event::Request);
    costly.received(2048, 3010);
    CHECK(costly.interact(3020, true));
    costly.received(48 * 1024, 3050);
    CHECK(costly.poll(3050) == Event::None);
    costly.received(48 * 1024, 3080);
    CHECK(costly.poll(3080) == Event::PauseAndRequest);
    CHECK(!costly.interact(3081, true));
    CHECK(costly.interact(3200));
    CHECK(costly.boostInterval() == 0);
}

static void slowDctTransfers() {
    using Demand = apple::DemandUpdates;
    using Event = Demand::Event;
    // Several slow full records need not fit in a short sampling window.
    // At 2 Mb/s this stream completes one large region every 148 ms.
    for (uint64_t ms : {60u, 148u}) {
        Demand slow, one, sparse, burst, fast;
        CHECK(!slow.sample(37000, ms, 1000, 0));
        CHECK(slow.sample(37000, ms, 1000 + ms, 0));
        CHECK(!one.sample(37000, 0, 1000, 0));
        CHECK(!one.sample(37000, ms, 1000 + ms, 0));
        CHECK(!sparse.sample(37000, ms, 1000, 0));
        CHECK(!sparse.sample(37000, ms, 1000 + ms * 2, 0));
        CHECK(!burst.sample(37000, ms, 1000, 0));
        CHECK(!burst.sample(37000, ms, 1000, 0));
        CHECK(!fast.sample(200000, ms, 1000, 0));
        CHECK(!fast.sample(200000, ms, 1000 + ms, 0));
    }

    // Until old pushes have drained, immediately replacing every large
    // region keeps a full queue full. Extra replies extend the pause.
    Demand drain;
    drain.begin(3000, false);
    CHECK(drain.poll(3000) == Event::Request);
    drain.received(37000, 3060, 60);
    CHECK(!drain.interact(3061));
    CHECK(drain.poll(3075) == Event::None);
    drain.received(37000, 3120, 60);
    CHECK(drain.poll(3140) == Event::None);
    CHECK(drain.poll(3150) == Event::Request);
    drain.received(2048, 3230, 0);
    CHECK(!drain.interact(3231));
    CHECK(drain.poll(3231) == Event::Request);
    drain.received(4096, 3740, 0);
    CHECK(drain.interact(3741));

    // The next push can already be arriving when the timer expires.
    // Keep waiting for it even after a complete region was received.
    Demand queued;
    queued.begin(4000, false);
    CHECK(queued.poll(4000) == Event::Request);
    queued.received(37000, 4150, 150);
    CHECK(queued.poll(4225, true) == Event::None);
    CHECK(queued.poll(4295, true) == Event::None);
    queued.received(37000, 4300, 150);
    CHECK(queued.poll(4375, false) == Event::Request);
    CHECK(!queued.interact(4400));
}

static void demandAfterDrain() {
    using Demand = apple::DemandUpdates;
    using Event = Demand::Event;
    // A gap before the first bytes distinguishes a requested region
    // from old pushes that are still draining in a steady stream.
    for (bool virtualScreen : {false, true}) {
        for (uint64_t transfer : {60u, 148u}) {
            Demand flow;
            uint64_t now = 1000;
            flow.begin(now, virtualScreen);
            CHECK(flow.poll(now) == Event::Request);
            for (int frame = 1; frame <= 4; ++frame) {
                now += 80 + transfer;
                flow.received(37000, now, transfer);
                CHECK(!flow.interact(now));
                if (frame < 3) {
                    CHECK(flow.poll(now) == Event::None);
                    now += transfer / 2;
                }
                CHECK(flow.poll(now) == Event::Request);
                CHECK(flow.poll(now + 1) == Event::None);
            }
            // A new backlog must restore the guard immediately.
            now += transfer + 15;
            flow.received(37000, now, transfer);
            CHECK(flow.poll(now) == Event::None);
            CHECK(flow.poll(now + transfer / 2) == Event::Request);
        }
    }

    // A second region without a request, or a partially received
    // frame, must not turn into a stream of extra requests.
    Demand flow;
    flow.begin(1000, false);
    CHECK(flow.poll(1000) == Event::Request);
    for (uint64_t now : {1140u, 1310u}) {
        flow.received(37000, now, 60);
        CHECK(flow.poll(now + 30) == Event::Request);
    }
    flow.received(37000, 1480, 60);
    CHECK(flow.poll(1480, true) == Event::None);
    flow.received(37000, 1540, 60);
    CHECK(flow.poll(1569) == Event::None);
    CHECK(flow.poll(1570) == Event::Request);
    flow.received(37000, 1710, 60);
    CHECK(flow.poll(1710) == Event::None);

    // One short gap, an idle stretch, or a small update breaks
    // the run even if the next large reply arrives on its own.
    for (uint64_t gap : {99u, 501u, 0u}) {
        Demand mixed;
        mixed.begin(2000, true);
        CHECK(mixed.poll(2000) == Event::Request);
        for (uint64_t now : {2140u, 2310u}) {
            mixed.received(37000, now, 60);
            CHECK(mixed.poll(now + 30) == Event::Request);
        }
        uint64_t now = 2340 + (gap ? gap : 80);
        if (gap) {
            mixed.received(37000, now, 60);
            CHECK(mixed.poll(now + 29) == Event::None);
            now += 30;
        } else mixed.received(2048, now);
        CHECK(mixed.poll(now) == Event::Request);
        mixed.received(37000, now + 140, 60);
        CHECK(mixed.poll(now + 140) == Event::None);
        CHECK(mixed.poll(now + 170) == Event::Request);
    }
}

static void spareDemandReplies() {
    using Demand = apple::DemandUpdates;
    using Event = Demand::Event;
    // One 55 kB reply per 100 ms is only 4.4 Mb/s including
    // round trips. Measure the transfer within each reply instead.
    auto recovered = [](bool virtualScreen, uint64_t bytes, apple::PartialUpdate timing,
                        unsigned measured = 10) {
        Demand flow;
        flow.begin(1000, virtualScreen);
        CHECK(flow.poll(1000) == Event::Request);
        for (unsigned i = 1; i <= 20; ++i) {
            const auto now = 1000 + i * 100;
            const auto part = (i - 1) % 10 < measured ? timing : apple::PartialUpdate{};
            flow.received(bytes, now, 15, part);
            const auto event = flow.poll(now);
            if (i == 20 && event == Event::Recovered) return true;
            CHECK(event == Event::Request);
        }
        return false;
    };
    for (bool virtualScreen : {false, true}) {
        CHECK(recovered(virtualScreen, 55000, {2048, 8500}));
        CHECK(!recovered(virtualScreen, 55000, {}));
        CHECK(!recovered(virtualScreen, 55000, {32000, 4000}));
        CHECK(!recovered(virtualScreen, 55000, {2048, 500}));
        CHECK(!recovered(virtualScreen, 55000, {2048, 24000}));
        CHECK(!recovered(virtualScreen, 55000, {2048, 8500}, 2));
        CHECK(!recovered(virtualScreen, 55000, {2048, 8500}, 4));
        // A relay can refill its burst allowance between requests.
        CHECK(!recovered(virtualScreen, 37000, {2048, 8500}));
    }
}

static void idleDemandPacing() {
    using Demand = apple::DemandUpdates;
    using Event = Demand::Event;
    for (bool virtualScreen : {false, true}) {
        Demand flow;
        flow.begin(1000, virtualScreen);
        CHECK(flow.poll(1000) == Event::Request);
        // Even a steady stream of replies should not cost extra
        // bandwidth when no one is interacting with the desktop.
        for (uint64_t now : {1140u, 1310u, 1480u}) {
            flow.received(37000, now, 60);
            CHECK(flow.poll(now + 29) == Event::None);
            CHECK(flow.poll(now + 30) == Event::Request);
        }
        flow.received(37000, 1650, 60);
        CHECK(flow.poll(1650) == Event::None);
        CHECK(!flow.interact(1660, true));
        CHECK(flow.poll(1660) == Event::Request);
        CHECK(flow.poll(1661) == Event::None);
        for (uint64_t now : {1800u, 1940u, 2080u}) {
            flow.received(37000, now, 60);
            CHECK(flow.poll(now) == Event::Request);
        }
        flow.received(37000, 2220, 60);
        CHECK(flow.poll(2220) == Event::None);
        CHECK(flow.poll(2250) == Event::Request);
    }
}

static void suddenDctSlowdown() {
    using Demand = apple::DemandUpdates;
    const apple::RecordProgress atFive{37000, 12288, 2048, 16400};
    const apple::RecordProgress atTwo{55000, 6144, 2048, 16400};
    for (bool virt : {false, true}) {
        Demand recent, sparse, buffered, paced, mixed;
        for (uint64_t i = 0; i < 5; ++i) {
            const auto now = 1000 + 25 * i;
            const apple::PartialUpdate fast{2048, 5600};
            CHECK(!recent.sample(37000, 0, now, 0, virt, false, fast));
            CHECK(!sparse.sample(37000, 0, 1000 + i * 80, 0, virt, false, fast));
            CHECK(!buffered.sample(37000, 0, now, 0, virt, false, {25000, 4700}));
            CHECK(!paced.sample(37000, 0, now, 0, virt, false, {2048, 26000}));
            if (i < 3) {
                CHECK(!mixed.sample(4664, 0, now, 0, virt, false, {2048, 4300}));
                CHECK(!recent.pauseForRecord(atFive, now + 32));
            } else CHECK(!mixed.sample(37000, 0, now, 0, virt, false, fast));
        }
        // An ongoing fast stream need not wait for a second large
        // transfer to confirm an abrupt slowdown in a split record.
        CHECK(recent.pauseForRecord(atFive, 1140));
        CHECK(recent.pauseForRecord(atTwo, 1150));
        CHECK(!recent.pauseForRecord({37000, 12288, 2048, 5600}, 1140));
        CHECK(!recent.pauseForRecord({37000, 34560, 30720, 16400}, 1140));
        CHECK(!recent.pauseForRecord(atTwo, 1165));
        CHECK(!sparse.pauseForRecord(atFive, 1360));
        CHECK(!buffered.pauseForRecord(atFive, 1140));
        CHECK(!paced.pauseForRecord(atFive, 1140));
        CHECK(!mixed.pauseForRecord(atFive, 1140));
        CHECK(!recent.sample(37000, 0, 1150, 0, virt));
        CHECK(!recent.sample(37000, 0, 1175, 0, virt));
        CHECK(!recent.pauseForRecord(atFive, 1215));
    }
}

static void dctRefilledBurst() {
    using Demand = apple::DemandUpdates;
    using Event = Demand::Event;
    for (bool virt : {false, true}) {
        // Cadence alone gives no evidence of the actual transfer rate.
        Demand buffered, d;
        for (uint64_t now = 1000; now <= 1225; now += 25) {
            CHECK(!buffered.sample(37064, 0, now, 0, virt, false, {}, now));
            CHECK(!d.sample(37064, 6, now, 0, virt, false, {8192, 6000}, now));
        }
        const apple::RecordProgress stalled{32800, 16384, 8192, 32000};
        CHECK(!buffered.pauseForRecord(stalled, 1275));
        CHECK(d.pauseForRecord(stalled, 1275));
        d.begin(1275, virt);
        CHECK(d.poll(1275, true) == Event::None);
        d.received(37064, 1353, 116, {8192, 115000});
        for (uint64_t i = 1; i <= 5; ++i)
            d.received(37064, 1353 + i * 6, 5, {8192, 4800});

        // A 5 Mb/s relay can refill 32 KiB before each reply. Do not
        // treat the old queue and a few fast replies as a recovery.
        CHECK(d.poll(1415) == Event::Request);
        for (uint64_t i = 1; i <= 30; ++i) {
            const auto now = 1415 + i * 90;
            d.received(37064, now, 6, {8192, 6250});
            CHECK(d.poll(now) == Event::Request);
        }
    }
}

static void slowPackedStream() {
    using Load = apple::StreamLoad::State;
    // At 2 Mb/s a 60 KiB group takes about a quarter of a second.
    // Each group has just one timestamp but twenty complete updates.
    apple::StreamLoad packed, occasional, lone, partial;
    bool busy = false;
    for (uint64_t i = 0; i < 14; ++i) {
        const auto now = 1000 + i * 247;
        for (unsigned tile = 0; tile < 20; ++tile) {
            busy |= packed.sample(3084, tile ? 0 : 246, now) == Load::Saturated;
            CHECK(occasional.sample(3084, tile ? 0 : 120, now) != Load::Saturated);
            CHECK(partial.sample(3084, !tile && i <= 3 ? 246 : 0, now) != Load::Saturated);
        }
        CHECK(lone.sample(61680, 246, now) != Load::Saturated);
        if (i <= 3) CHECK(!busy);
        if (i == 7) CHECK(busy);
    }
}

static void mixedUpdateStream() {
    using Load = apple::StreamLoad::State;
    apple::StreamLoad stream;
    bool noticed = false;
    for (uint64_t i = 0; i < 20; ++i) {
        auto at = 1000 + i * 100;
        for (int j = 0; j < 16; ++j) noticed |= stream.sample(1164, 0, at += 2) == Load::Saturated;
        for (int j = 0; j < 4; ++j)
            noticed |= stream.sample(3596, 2, at += 6, {2048, 2500}) == Load::Saturated;
        noticed |= stream.sample(28012, 42, at + 44, {2048, 42000}) == Load::Saturated;
    }
    CHECK(noticed);

    // After scaling the mixed group to 960, the 16 smallest tiles fall
    // below 1 KiB. Four medium tiles and one larger tile remain useful.
    bool recovered = false;
    apple::StreamLoad restored;
    for (uint64_t i = 0; i < 20; ++i) {
        const auto now = 1000 + i * 85;
        for (int j = 0; j < 16; ++j) CHECK(restored.sample(684, 0, now) == Load::Normal);
        for (int j = 0; j < 4; ++j) recovered |= restored.sample(2028, 0, now) == Load::Spare;
        recovered |= restored.sample(15612, 2, now + 2) == Load::Spare;
    }
    CHECK(recovered);
}

static void wholeTileStream() {
    using Load = apple::StreamLoad::State;
    // At 2 Mb/s an entire tile can fit into a single socket read.
    // Count sustained delivery, not bursts or the tail of an old burst.
    apple::StreamLoad continuous, occasional, grouped, fast;
    bool busy = false;
    for (uint64_t i = 0; i < 300; ++i) {
        const auto arrival = 1024 + i * 7;
        busy |= continuous.sample(1740, 0, arrival / 16 * 16, {}, arrival) == Load::Saturated;
        if (i < 143) CHECK(!busy);
        CHECK(occasional.sample(1740, 0, 1000 + i * 17) != Load::Saturated);
        CHECK(grouped.sample(1740, 0, 1000 + i / 12 * 90) != Load::Saturated);
        CHECK(fast.sample(1740, 0, 1000 + i * 2) != Load::Saturated);
    }
    CHECK(busy);
}

static void streamClocks() {
    using Load = apple::StreamLoad::State;
    // A 24 ms transfer can span one or two 16 ms ticks. Capping the
    // two-tick samples at 24 ms loses a sixth of the time on a full link.
    apple::StreamLoad frames;
    bool busy = false;
    uint64_t tick = 1024;
    for (uint64_t i = 1; i <= 66; ++i) {
        const auto arrival = 1024 + i * 24;
        const auto now = arrival / 16 * 16;
        busy |= frames.sample(24588, now - tick, now, {}, arrival) == Load::Saturated;
        tick = now;
    }
    CHECK(busy);
}

static void sustainedDctLoad() {
    using Load = apple::StreamLoad::State;
    // Two consecutive 500 ms windows at 85% occupancy trigger a pause.
    // Losing a single millisecond in the first window must delay it.
    apple::StreamLoad full, interrupted;
    for (uint64_t i = 0; i <= 30; ++i) {
        const auto now = 1000 + i * 50;
        const auto elapsed = 42 + i % 2; // 425 ms in ten frames.
        const auto shorter = i == 1 ? elapsed - 1 : elapsed;
        CHECK(full.sample(18028, elapsed, now) == (i == 20 || i == 30 ? Load::Saturated : Load::Normal));
        CHECK(interrupted.sample(18028, shorter, now) == (i == 30 ? Load::Saturated : Load::Normal));
    }
}

static void sustainedBacklog() {
    using Load = apple::StreamLoad::State;
    apple::UpdatePacer paced(true);
    // Even the Low bandwidth preset can exceed the link capacity.
    CHECK(!paced.backlog(1000) && paced.interval() == 80000);
    CHECK(paced.backlog(1510) && paced.interval() > 80000);
    for (uint64_t i = 2; i <= 8; ++i) paced.backlog(1000 + i * 510);
    CHECK(paced.interval() == 250000);

    // A 250 ms subscription leaves room for small scheduling delays.
    apple::StreamLoad recovered;
    for (uint64_t i = 1; i <= 30; ++i) {
        auto now = 5080 + i * 260;
        for (int tile = 0; tile < 20; ++tile) {
            auto activity = recovered.sample(1212, tile ? 0 : 5, now);
            if (activity == Load::Spare) paced.spareCapacity(now);
        }
        if (i <= 9) CHECK(paced.interval() == 250000);
    }
    CHECK(!paced.reduced() && paced.interval() == 80000);
    CHECK(!paced.backlog(14000) && paced.interval() == 80000);
}

static void burstRecovery() {
    using Load = apple::StreamLoad::State;
    for (bool manual : {false, true}) {
        apple::StreamLoad stream;
        apple::UpdatePacer paced(manual);
        CHECK(paced.interval() == (manual ? 80000u : 0u));
        paced.backlog(1000);
        // The same amount of data arrives in either 55 or 5 ms.
        for (uint64_t i = 1; i <= 60; ++i) {
            const auto now = 1000 + i * 100;
            for (int tile = 0; tile < 20; ++tile) {
                const auto elapsed = tile ? 0 : (i <= 30 ? 55 : 5);
                paced.sample(1740, elapsed, now);
                auto load = stream.sample(1740, elapsed, now);
                CHECK(load != Load::Saturated);
                if (load == Load::Spare) paced.spareCapacity(now);
            }
            if (i <= 35) CHECK(paced.reduced() && paced.interval() == 80000);
        }
        CHECK(!paced.reduced() && paced.interval() == (manual ? 80000u : 0u));
    }

    // Large rectangles with only a few tiny markers do not establish
    // that the stream of tiles itself has sustained spare capacity.
    apple::StreamLoad sparse;
    for (uint64_t i = 0; i < 20; ++i) {
        auto now = 1000 + i * 100;
        CHECK(sparse.sample(65536, 5, now) == Load::Normal);
        for (int tile = 0; tile < 8; ++tile)
            CHECK(sparse.sample(1100, 0, now) == Load::Normal);
    }

    // A slow greeting alone can also start a fast link at 80 ms.
    apple::UpdatePacer automatic(true, true), fixed(true);
    automatic.startVirtual(1000);
    CHECK(!automatic.spareCapacity(2799) && automatic.interval() == 80000);
    CHECK(automatic.spareCapacity(2800) && automatic.interval() == 40000);
    CHECK(automatic.spareCapacity(3300) && automatic.interval() == 0);
    CHECK(!fixed.spareCapacity(4000) && fixed.interval() == 80000);

    apple::UpdatePacer held;
    held.backlog(1000);
    CHECK(!held.spareCapacity(3499) && held.interval() == 80000);
    CHECK(held.spareCapacity(3500) && held.interval() == 40000);
}

static void streamTiming() {
    using Load = apple::StreamLoad::State;
    pacedDctRegions();
    inputDuringDemand();
    demandUpdates();
    sharedPullBudget();
    sharedInputUnderLoad();
    recoveryAfterInputBurst();
    motionAfterSmallChanges();
    busyBeforeSlowRecord();
    slowRecordTiming();
    splitReadJitter();
    pacedDctTiming();
    slowDctProgress();
    returningMotion();
    quietSharedUpdates();
    sharedMotion();
    slowDctTransfers();
    demandAfterDrain();
    spareDemandReplies();
    suddenDctSlowdown();
    dctRefilledBurst();
    idleDemandPacing();
    slowPackedStream();
    mixedUpdateStream();
    wholeTileStream();
    streamClocks();
    sustainedDctLoad();
    sustainedBacklog();
    burstRecovery();
    smallUpdateStream();
    apple::StreamLoad stream;
    for (uint64_t i = 1; i <= 100; ++i)
        CHECK(stream.sample(15000, 12, i * 25) == Load::Normal);
    // Silence, a single full image, and one busy window are insufficient.
    CHECK(stream.sample(2000000, 800, 5000) == Load::Normal);
    for (uint64_t i = 1; i <= 30; ++i)
        CHECK(stream.sample(15000, 24, 5000 + i * 25) == Load::Normal);
    for (uint64_t i = 1; i <= 40; ++i)
        CHECK(stream.sample(15000, 24, 7000 + i * 25) == Load::Normal);
    CHECK(stream.sample(15000, 24, 8025) == Load::Saturated);
    for (uint64_t i = 1; i <= 120; ++i)
        CHECK(stream.sample(64, 20, 8100 + i * 20) == Load::Normal);

    apple::UpdatePacer pushes;
    CHECK(pushes.backlog(1000) && pushes.reduced());
    auto held = pushes.interval();
    for (uint64_t i = 1; i <= 40; ++i) pushes.sample(16000, 0, 1000 + i * 50);
    CHECK(pushes.interval() == held);
    for (uint64_t i = 1; i <= 36; ++i) pushes.sample(16000, 0, 3000 + i * 100);
    CHECK(!pushes.reduced() && !pushes.interval());
    apple::Policy policy(true);
    policy.startReduced(1000);
    CHECK(!policy.reduce(2000));
    CHECK(policy.reduce(6000) && policy.target(3840, 2160) == .25);
    CHECK(!policy.reduce(7000));
}

static void sharedStartupInput() {
    // An automatic startup interval can outlive a sequence of edits
    // too small to establish spare bandwidth.
    apple::UpdatePacer startup(true, true);
    for (unsigned i = 1; i <= 12; ++i)
        CHECK(!startup.sample(592, 0, 1000 + 80 * i));
    CHECK(startup.interval() == 80000);
    CHECK(startup.quietStart(2000));
    CHECK(startup.interact(2000, true));
    CHECK(!startup.interval() && startup.deadline() == 3500);
    CHECK(!startup.interact(2540, true));
    CHECK(!startup.pollRate(3500, false));
    CHECK(startup.pollRate(4040, false) && startup.interval() == 80000);
    CHECK(!startup.deadline());

    // Activity takes priority over the input timeout. The startup
    // exception never removes a manual or congestion-driven limit.
    CHECK(startup.interact(4200, true));
    CHECK(startup.sample(40000, 10, 4300));
    CHECK(startup.interval() == 80000 && !startup.deadline());
    CHECK(!startup.quietStart(5049));
    CHECK(startup.quietStart(5050));
    CHECK(!startup.backlog(5100));
    CHECK(!startup.quietStart(9000));
    apple::UpdatePacer manual(true);
    CHECK(!manual.quietStart(9000));
    apple::UpdatePacer normal;
    CHECK(!normal.quietStart(9000));

    // Small updates still count towards the traffic budget. They
    // cannot establish spare bandwidth or prolong the input burst.
    apple::UpdatePacer tiles(true, true);
    CHECK(tiles.interact(2000, true));
    for (unsigned i = 1; i < 64; ++i)
        CHECK(!tiles.sample(512, 0, 2000 + 4 * i));
    CHECK(!tiles.interval());
    CHECK(tiles.sample(512, 0, 2256));
    CHECK(tiles.interval() == 80000 && !tiles.deadline());
    CHECK(!tiles.quietStart(3005));
    CHECK(tiles.quietStart(3006));

    apple::UpdatePacer small(true, true);
    CHECK(!small.sample(4096, 5, 2000));
    CHECK(!small.quietStart(2199));
    CHECK(small.quietStart(2200));
    CHECK(small.slowRecord(2300, true));
    CHECK(!small.quietStart(2500));
}

static void continuousSharedInput() {
    // A user can start typing before startup protection expires.
    // Frequent light replies must not postpone the first acceleration.
    apple::UpdatePacer opening(true, true);
    opening.sharedDisplayReady(1000);
    for (uint64_t at = 1080; at < 1750; at += 80)
        CHECK(!opening.sample(1616, 3, at));
    CHECK(!opening.quietStart(1749));
    CHECK(opening.quietStart(1750));
    CHECK(!opening.interactShared(1750, false));
    CHECK(opening.interactShared(1750, true));

    // Slow tiles still need time to drain, even at the same size.
    apple::UpdatePacer slow(true, true);
    CHECK(!slow.sample(1616, 30, 2000));
    CHECK(!slow.quietStart(2199));
    CHECK(slow.quietStart(2200));

    // Once input lifted the startup cap, small replies can arrive
    // between every keystroke. They must not count as a pause in input.
    apple::UpdatePacer typing(true, true);
    uint64_t now = 2000;
    for (unsigned i = 0; i < 48; ++i, now += 143) {
        CHECK(!typing.pollRate(now, false));
        CHECK(typing.interactShared(now, true) == (i == 0));
        CHECK(typing.deadline() == now + 1500);
        for (unsigned tile = 1; tile <= 4; ++tile)
            CHECK(!typing.sample(1616, 3, now + 25 * tile));
    }
    CHECK(!typing.interval());
    CHECK(typing.pollRate(now - 143 + 1500, false));
    CHECK(typing.interval() == 80000);

    // Input renews the timeout, never the traffic budget.
    apple::UpdatePacer busy(true, true);
    CHECK(busy.interactShared(2000, true));
    for (unsigned i = 1; i < 16; ++i) {
        const auto at = 2000 + i * 25;
        CHECK(!busy.sample(2048, 4, at));
        CHECK(!busy.interactShared(at + 10, true));
        CHECK(busy.deadline() == at + 1510);
    }
    CHECK(busy.sample(2048, 4, 2400));
    CHECK(!busy.deadline() && busy.interval() == 80000);
    CHECK(!busy.quietStart(2500));

    // A busy burst must not alternate between full speed and the
    // startup interval while the same stream of tiles is still arriving.
    for (uint64_t at = 2480; at <= 3440; at += 80)
        CHECK(!busy.sample(3152, 5, at));
    CHECK(!busy.quietStart(3639));
    CHECK(busy.interactShared(3640, true));
    CHECK(!busy.sample(1616, 3, 3690));
    CHECK(!busy.interactShared(3750, true));
    CHECK(busy.deadline() == 5250);

    // If light replies keep arriving after a burst, an active user
    // can earn one intermediate step. Keep the normal throughput test
    // for unrestricted delivery, large changes and a stalled link.
    for (unsigned cost : {5u, 50u}) {
        apple::UpdatePacer step(true, true);
        CHECK(step.interactShared(2000, true));
        for (unsigned i = 1; i <= 11; ++i)
            CHECK(step.sample(3152, 5, 2000 + 25 * i) == (i == 11));
        CHECK(step.interval() == 80000);
        for (unsigned i = 1; i <= 6; ++i)
            CHECK(!step.sample(3152, cost, 2275 + 80 * i));
        CHECK(!step.interactShared(2790, true));
        CHECK(!step.sample(3152, cost, 2835));
        CHECK(step.interval() == 80000);
        // The first byte window remained busy through 2515.
        CHECK(!step.interactShared(3014, true));
        CHECK(!step.interactShared(3015, false));
        CHECK(step.interactShared(3015, true) == (cost == 5));
        CHECK(step.interval() == (cost == 5 ? 40000u : 80000u));
        CHECK(!step.interactShared(3020, true));
    }

    // Beginning a burst of input must preserve small updates already
    // received in the current half-second.
    apple::UpdatePacer ongoing(true, true);
    for (unsigned i = 0; i < 15; ++i)
        CHECK(!ongoing.sample(2048, 4, 2000 + i * 20));
    CHECK(ongoing.interactShared(2300, true));
    CHECK(ongoing.sample(2048, 4, 2320));
    CHECK(ongoing.interval() == 80000 && !ongoing.deadline());
}

static void slowSharedTiles() {
    // At 0.5 Mb/s a full half-second need not fill the 32 KiB
    // budget. The initial socket read can contain most of a tile.
    apple::UpdatePacer paced(true, true);
    CHECK(paced.interactShared(2000, true));
    constexpr apple::PartialUpdate slow{2048, 18000};
    CHECK(!paced.sample(3148, 16, 2051, slow));
    CHECK(!paced.sample(3148, 16, 2102, slow));
    CHECK(paced.sample(3148, 16, 2153, slow));
    CHECK(paced.interval() == 80000 && !paced.deadline());
    for (unsigned i = 1; i <= 40; ++i) {
        const auto at = 2153 + i * 80;
        CHECK(!paced.sample(3148, 16, at, slow));
        CHECK(!paced.interactShared(at + 10, true));
    }
    CHECK(paced.interval() == 80000 && !paced.reduced());
    CHECK(paced.interactShared(6200, true));

    // The link may slow down after automatic pacing reached zero.
    // Lower it in the same connection, then allow measured recovery.
    apple::UpdatePacer recovered;
    for (uint64_t at = 2000; at <= 2150; at += 50)
        CHECK(recovered.sample(3148, 16, at, slow) == (at == 2100));
    CHECK(recovered.interval() == 80000);
    for (unsigned i = 1; i <= 8; ++i)
        CHECK(!recovered.sample(3148, 3, 2150 + i * 80, {2048, 2500}));
    CHECK(recovered.interactShared(2800, true));
    CHECK(recovered.interval() == 40000);
    for (unsigned i = 1; i <= 3; ++i)
        CHECK(recovered.sample(3148, 16, 2800 + i * 51, slow) == (i == 3));
    CHECK(recovered.interval() == 80000);

    // Isolated late reads, an unmeasured record, or a short tail
    // cannot establish a continuous slow transfer.
    apple::UpdatePacer mixed(true, true);
    CHECK(mixed.interactShared(2000, true));
    CHECK(!mixed.sample(3148, 16, 2051, slow));
    CHECK(!mixed.sample(3148, 16, 2102, slow));
    CHECK(!mixed.sample(3148, 16, 2153, {2048, 5000}));
    CHECK(!mixed.sample(3148, 16, 2204, slow));
    CHECK(!mixed.sample(3148, 16, 2255, slow));
    CHECK(!mixed.sample(3148, 16, 2306, {2500, 18000}));
    CHECK(!mixed.sample(3148, 16, 2357, slow));
    CHECK(!mixed.sample(3148, 16, 2408));
    CHECK(!mixed.sample(3148, 16, 2459, slow));
    CHECK(!mixed.sample(3148, 16, 2510, slow));
    CHECK(!mixed.sample(3148, 16, 2800, slow));
    CHECK(!mixed.interval());
}

static void wholeSharedTiles() {
    // An intervening update cannot form part of a whole-tile interval.
    apple::UpdatePacer mixed(true, true);
    CHECK(mixed.interactShared(2000, true));
    CHECK(!mixed.sample(3148, 0, 2050, {}, 2050));
    CHECK(!mixed.sample(592, 0, 2075));
    for (uint64_t at = 2100; at <= 2350; at += 50)
        CHECK(!mixed.sample(3148, 0, at, {}, at));
    CHECK(mixed.sample(3148, 0, 2400, {}, 2400));
    CHECK(mixed.interval() == 80000);

    // A short final read does not measure enough bytes to time a
    // transfer. The arrival intervals must work even if a relay mixes
    // whole records and records split close to the end.
    apple::UpdatePacer mixedTails(true, true);
    CHECK(mixedTails.interactShared(2000, true));
    for (unsigned i = 0; i < 7; ++i) {
        const auto at = 2051 + i * 51;
        const apple::PartialUpdate tail = i % 2 ? apple::PartialUpdate{2920, 4200}
                                                : apple::PartialUpdate{};
        CHECK(mixedTails.sample(3148, 5, at, tail, at) == (i == 6));
    }
    CHECK(mixedTails.interval() == 80000);

    // A fast measured remainder must not be mistaken for queueing.
    apple::UpdatePacer measured(true, true);
    CHECK(measured.interactShared(2000, true));
    for (unsigned i = 0; i < 9; ++i) {
        const auto at = 2051 + i * 51;
        CHECK(!measured.sample(3148, 4, at, {2124, 4000}, at));
    }
    CHECK(!measured.interval());

    // Six regular arrivals prompt a return to the startup interval.
    // Three more at the same pace while limited indicate a queue.
    apple::UpdatePacer queued(true, true);
    CHECK(queued.interactShared(2000, true));
    for (unsigned i = 0; i < 10; ++i) {
        const auto at = 2051 + i * 51;
        CHECK(queued.sample(3148, 0, at, {}, at) == (i == 6));
    }
    for (unsigned i = 1; i <= 22; ++i) {
        const auto at = 2510 + i * 80;
        CHECK(!queued.sample(3148, 0, at, {}, at));
        CHECK(!queued.interactShared(at + 1, true));
    }
    CHECK(queued.interval() == 80000 && !queued.reduced());
    CHECK(queued.interactShared(5100, true));

    // A source that actually slows to 80 ms can be sending at a
    // steady 20 fps. It must not repeatedly trigger the same check.
    apple::UpdatePacer steady(true, true);
    CHECK(steady.interactShared(2000, true));
    for (uint64_t at = 2050; at <= 2400; at += 50)
        CHECK(steady.sample(3148, 0, at, {}, at) == (at == 2350));
    for (unsigned i = 1; i <= 8; ++i) {
        const auto at = 2400 + 80 * i;
        CHECK(steady.sample(3148, 0, at, {}, at) == (i == 1));
    }
    CHECK(!steady.interactShared(3050, true));
    CHECK(steady.interval() == 40000);
    for (uint64_t at = 3090; at < 6090; at += 50)
        steady.sample(3148, 0, at, {}, at);
    CHECK(!steady.interval());

    // Hitting the byte budget ends immediate updates. When successive
    // light records are arriving quickly, take the intermediate step
    // without making the next few keystrokes wait for an 80 ms slot.
    auto afterBurst = [](bool single, unsigned cost, bool sameTick) {
        apple::UpdatePacer light(true, true);
        CHECK(light.interactShared(2000, true));
        for (unsigned i = 1; i <= 11; ++i) {
            const auto at = 2000 + 25 * i + 40 * ((i - 1) / 4);
            const auto now = sameTick ? 2010 : at;
            CHECK(light.sample(3148, cost, now, {}, single ? now : 0) == (i == 11));
        }
        CHECK(!light.deadline());
        CHECK(!light.interactShared(2400, true));
        return light.interval();
    };
    CHECK(afterBurst(true, 4, false) == 40000);
    CHECK(afterBurst(false, 4, false) == 80000);
    CHECK(afterBurst(true, 30, false) == 80000);
    CHECK(afterBurst(true, 4, true) == 80000);

    // A 25 fps stream already exceeds the half-second budget.
    // Leave its ordinary volume check in charge.
    apple::UpdatePacer fast(true, true);
    CHECK(fast.interactShared(2000, true));
    for (uint64_t at = 2040; at <= 2400; at += 40)
        CHECK(!fast.sample(3148, 0, at, {}, at));
    CHECK(fast.sample(3148, 0, 2440, {}, 2440));

    // A nearby connection that never lifted an input limit is unaffected.
    for (unsigned gap : {25u, 50u, 80u}) {
        apple::UpdatePacer nearby;
        for (unsigned i = 0; i < 32; ++i) {
            const auto at = 3000 + gap * i;
            CHECK(!nearby.sample(3148, 0, at, {}, at));
        }
    }
}

static void quietInputPacing() {
    // A quiet virtual display can wait one or more seconds even at 80 ms.
    // Keep the user's cap for motion and restore it on the first large update.
    for (bool manual : {false, true}) {
        apple::UpdatePacer quiet(true, !manual);
        CHECK(quiet.interact(3000, true) && quiet.interval() == 0);
        CHECK(!quiet.interact(3050, true) && quiet.deadline() == 4550);
        CHECK(!quiet.sample(5500, 5, 3100) && !quiet.interval());
        CHECK(quiet.sample(30000, 10, 3200) && quiet.interval() == 80000);
        CHECK(!quiet.interact(3250, true) && quiet.deadline() == 3550);
        CHECK(!quiet.interact(3300, true) && quiet.deadline() == 3550);
        CHECK(!quiet.sample(30000, 10, 3350));
        CHECK(quiet.pollRate(3550, true) && !quiet.interval() && quiet.deadline() == 5050);
        for (unsigned i = 1; i <= 9; ++i) quiet.sample(4096, 5, 3550 + i * 20);
        CHECK(quiet.interval() == 80000);
        CHECK(!quiet.interact(3750, true));
        CHECK(!quiet.sample(30000, 30, 4000));
        CHECK(!quiet.pollRate(4050, true) && !quiet.deadline());
        CHECK(!quiet.interact(4100, true));
        CHECK(!quiet.pollRate(4400, false) && !quiet.deadline());
        CHECK(quiet.interval() == 80000);
    }

    // After input stops, a manual preset also protects new background
    // activity, even if the desktop has not sent any large frame yet.
    apple::UpdatePacer idle(true);
    CHECK(idle.interact(1500, true));
    CHECK(!idle.interact(2500, true));
    CHECK(!idle.pollRate(3050, true) && !idle.interval());
    CHECK(idle.pollRate(4000, true) && idle.interval() == 80000 && !idle.deadline());
    CHECK(idle.interact(4100, true));
    CHECK(idle.sample(27000, 8, 4150) && !idle.deadline());
    CHECK(!idle.pollRate(5700, true) && idle.interval() == 80000);

    // A 14 KB tile arriving between large rectangles is still motion,
    // even when it is the first packet of a new accounting window.
    apple::UpdatePacer motion(true);
    motion.sample(30000, 10, 3000);
    motion.sample(35000, 15, 3390);
    motion.sample(14023, 0, 3531);
    CHECK(!motion.interact(3625, true));
    motion.sample(14038, 0, 3625);
    motion.sample(18925, 0, 3703);
    motion.sample(14026, 0, 3850);
    CHECK(!motion.pollRate(3925, true) && motion.interval() == 80000);

    // Congestion can clear without changing the user's 80 ms cap.
    apple::UpdatePacer capped(true);
    capped.backlog(1000);
    CHECK(capped.reduced() && capped.interval() == 80000);
    for (uint64_t i = 1; i <= 60; ++i) capped.sample(12000, 10, 1000 + i * 80);
    CHECK(!capped.reduced() && capped.interval() == 80000);
    for (bool manualCap : {false, true}) {
        apple::UpdatePacer pacer(manualCap);
        CHECK(!pacer.interact(700));
        for (uint64_t i = 0; i < 4; ++i) pacer.sample(40000, 80, 730 + i * 80);
        CHECK(pacer.interval() > 80000);
        pacer.backlog(1000);
        CHECK(!pacer.interact(1400));
        const auto slower = pacer.interval();
        CHECK(!pacer.sample(6000, 0, 1700));
        CHECK(!pacer.sample(6000, 0, 1900));
        CHECK(pacer.interact(1900));
        CHECK(pacer.interval() == (manualCap ? 80000 : 40000));
        CHECK(!pacer.interact(1910));
        CHECK(pacer.reduced()); // A quiet click does not prove the link is faster.
        CHECK(pacer.sample(24000, 0, 2100));
        CHECK(pacer.interval() == slower);
        CHECK(!pacer.interact(2200));
        CHECK(pacer.interact(3000));
        CHECK(pacer.backlog(3050) && pacer.interval() == slower);
        CHECK(!pacer.interact(3100));
        // A steady stream of small tiles is busy, too.
        for (int i = 1; i <= 40; ++i) {
            pacer.sample(4000, 40, 3050 + 40 * i);
            CHECK(!pacer.interact(3050 + 40 * i));
        }
        CHECK(pacer.interact(5500));
        CHECK(pacer.sample(9000, 80, 5550));
        CHECK(pacer.interval() == slower);
    }
}

static void sharedUpdateInProgress() {
    apple::Policy original(true);
    CHECK(!original.slowProgress(65532, 105, 1000));
    CHECK(!original.sample(200000, 320, 1310));
    CHECK(!original.slowProgress(32000, 105, 1415)); // Not enough data.
    CHECK(!original.slowProgress(65532, 70, 1415)); // Recent progress was fast.
    CHECK(!original.slowProgress(150000, 105, 1415));
    CHECK(original.slowProgress(65532, 105, 1415));
    CHECK(original.target(3840, 2160) == 1.0 / 3);
    CHECK(!original.slowProgress(131072, 210, 1520));
    CHECK(!original.sample(200000, 320, 1630, true, 1.0, {}, false));
    CHECK(original.target(3840, 2160) == 1.0 / 3);

    apple::Policy idle(true);
    idle.sample(200000, 320, 1310);
    CHECK(!idle.slowProgress(65532, 105, 1900));
    idle.sample(200000, 15, 1940);
    CHECK(!idle.slowProgress(65532, 105, 2045));
    apple::Policy low;
    low.sample(200000, 320, 1310);
    CHECK(!low.slowProgress(65532, 105, 1415));
}

static void earlyPushPacing() {
    // An unusually slow start can provisionally limit the first transfer.
    // Without a second slow update it must not leave the session paced.
    apple::UpdatePacer opening;
    CHECK(!opening.slowRecord(900));
    CHECK(opening.slowRecord(1000, true));
    CHECK(!opening.reduced() && opening.interval() == 250000);
    CHECK(!opening.slowRecord(1050, true) && opening.deadline() == 1600);
    CHECK(!opening.pollRate(1599, true));
    CHECK(opening.pollRate(1600, true) && !opening.interval() && !opening.deadline());
    CHECK(!opening.slowRecord(1700));
    opening.backlog(1800);
    CHECK(!opening.slowRecord(1900, true) && opening.interval() == 80000);


    for (bool manual : {false, true}) {
        const auto preset = manual ? 80000u : 0u;
        apple::UpdatePacer pacer(manual);
        CHECK(!pacer.slowRecord(1000)); // A single update after idle is not a queue.
        pacer.sample(50000, 8, 1100);
        auto boundary = pacer;
        CHECK(boundary.slowRecord(1300) && boundary.interval() == 250000);
        CHECK(!pacer.slowRecord(1301));
        CHECK(!pacer.slowRecord(1303) && !pacer.slowRecord(1335));
        pacer.sample(50000, 9, 1600);
        CHECK(pacer.slowRecord(1750) && pacer.interval() == 250000);
        CHECK(!pacer.reduced()); // Still waiting for completed transfers.
        CHECK(!pacer.interact(1780, true));
        CHECK(!pacer.slowRecord(1790) && pacer.deadline() == 2350);
        CHECK(!pacer.pollRate(2349, false));
        CHECK(pacer.pollRate(2350, false) && !pacer.deadline());
        CHECK(pacer.interval() == preset);

        // One delayed record followed by normal traffic cancels the temporary limit.
        pacer.sample(50000, 8, 3000);
        CHECK(pacer.slowRecord(3140));
        CHECK(!pacer.sample(50000, 170, 3220));
        CHECK(pacer.sample(50000, 8, 3240));
        CHECK(!pacer.deadline() && !pacer.reduced() && pacer.interval() == preset);

        // Actual congestion outlasts the temporary limit.
        pacer.sample(50000, 8, 4000);
        CHECK(pacer.slowRecord(4120));
        pacer.sample(50000, 200, 4230);
        pacer.sample(50000, 200, 4430);
        CHECK(pacer.reduced() && pacer.interval() == 250000 && !pacer.deadline());
        CHECK(!pacer.slowRecord(4510) && !pacer.pollRate(4740, true));
        CHECK(pacer.interval() == 250000);
        for (unsigned i = 1; i <= 40; ++i) pacer.sample(50000, 8, 4430 + 250 * i);
        CHECK(!pacer.reduced() && pacer.interval() == preset);
    }
    apple::UpdatePacer starting;
    starting.displayReady(1000);
    starting.sample(50000, 8, 1100);
    CHECK(!starting.slowRecord(1220));
    starting.backlog(2000);
    CHECK(!starting.slowRecord(2100) && starting.interval() == 80000);
}

static void virtualPacing() {
    earlyPushPacing();
    sharedUpdateInProgress();
    sharedStartupInput();
    continuousSharedInput();
    slowSharedTiles();
    wholeSharedTiles();
    quietInputPacing();
    streamTiming();
    recoveryPacing();
    CHECK(recommendedProfile(59, true) == Profile::Balanced);
    CHECK(recommendedProfile(60, true) == Profile::Bandwidth);
    CHECK(recommendedProfile(78, true) == Profile::Bandwidth);
    CHECK(recommendedProfile(78, false) == Profile::Balanced);
    CHECK(recommendedProfile(119, false) == Profile::Balanced);
    CHECK(recommendedProfile(120, false) == Profile::Bandwidth);
    CHECK(recommendedProfile(3, true, true) == Profile::Bandwidth);
    CHECK(recommendedProfile(3, false, true) == Profile::Bandwidth);
    apple::UpdatePacer late;
    late.startVirtual(1000);
    for (uint64_t i = 1; i <= 30; ++i) late.sample(20000, 4, 1000 + i * 50);
    CHECK(late.interval() == 80000 && !late.reduced());
    for (uint64_t i = 31; i <= 60; ++i) late.sample(20000, 4, 1000 + i * 50);
    CHECK(late.interval() == 0 && !late.reduced());
    apple::UpdatePacer balanced, sparse, fast, low(true);
    CHECK(balanced.interval() == 0 && low.interval() == 80000);
    for (uint64_t i = 1; i <= 16; ++i) {
        balanced.sample(50000, 80, i * 80);
        low.sample(50000, 80, i * 80);
        sparse.sample(50000, 80, i * 400);
        fast.sample(50000, 8, i * 10);
    }
    CHECK(balanced.interval() >= 100000 && balanced.interval() <= 120000);
    CHECK(low.interval() == balanced.interval());
    CHECK(low.reduced() && balanced.reduced() && !fast.reduced() && !sparse.reduced());
    CHECK(sparse.interval() == 0 && fast.interval() == 0);
    auto slow = balanced.interval();
    // Tiny receipts and idle time cannot demonstrate a faster link.
    for (uint64_t i = 1; i <= 40; ++i) balanced.sample(64, 1, 3000 + i * 20);
    CHECK(balanced.interval() == slow);
    for (uint64_t i = 1; i <= 40; ++i) {
        balanced.sample(50000, 5, 4000 + i * 120);
        low.sample(50000, 5, 4000 + i * 120);
    }
    CHECK(balanced.interval() == 0 && low.interval() == 80000);
    CHECK(!low.reduced() && !balanced.reduced());
    for (uint64_t i = 1; i <= 8; ++i) balanced.sample(180000, 300, 10000 + i * 300);
    CHECK(balanced.interval() == 250000);

    // Two long transfers immediately after login (or after silence)
    // should be recognized before a third queues up.
    apple::UpdatePacer cold(true, true);
    CHECK(!cold.sample(50000, 200, 1000) && !cold.reduced());
    CHECK(cold.sample(50000, 200, 1200) && cold.interval() == 250000);
    apple::UpdatePacer restart;
    restart.sample(20000, 5, 1000);
    CHECK(!restart.sample(50000, 180, 6000));
    CHECK(restart.sample(50000, 80, 6080) && restart.interval() == 110000);
    apple::UpdatePacer isolated;
    CHECK(!isolated.sample(2100000, 1100, 3000));
    CHECK(!isolated.sample(20000, 30, 3030));
    CHECK(!isolated.sample(20000, 2, 3080));
    CHECK(!isolated.sample(50000, 80, 3160) && !isolated.reduced());

    // Sudden drops on an active link need a response before a third long
    // transfer queues up. A lone slow frame is still insufficient.
    apple::UpdatePacer abrupt;
    abrupt.sample(50000, 8, 1000);
    CHECK(!abrupt.sample(50000, 80, 1080));
    CHECK(!abrupt.sample(50000, 8, 1130));
    CHECK(!abrupt.sample(50000, 80, 1210));
    CHECK(abrupt.sample(50000, 80, 1290) && abrupt.interval() == 110000);
    apple::UpdatePacer moderate;
    moderate.sample(20000, 8, 1000);
    CHECK(!moderate.sample(20000, 40, 1040));
    CHECK(!moderate.sample(20000, 40, 1080));
    CHECK(moderate.sample(20000, 40, 1120));

    // A slow rectangle can end in the same tick as a smaller buffered
    // update. Only transfers with their own time interval are evidence.
    apple::UpdatePacer tiles;
    tiles.sample(13200, 0, 1000);
    CHECK(!tiles.sample(50720, 46, 1046));
    CHECK(!tiles.sample(13200, 0, 1046));
    CHECK(!tiles.sample(51300, 63, 1125));
    CHECK(!tiles.sample(13200, 0, 1125));
    CHECK(tiles.sample(50700, 93, 1218) && tiles.interval() == 90000);

    apple::UpdatePacer coalesced;
    coalesced.sample(50000, 80, 1000);
    for (int i = 0; i < 16; ++i) CHECK(!coalesced.sample(13000, 0, 1000));
    CHECK(!coalesced.reduced());
    CHECK(!coalesced.sample(13000, 0, 1050));
    CHECK(!coalesced.sample(50000, 80, 1130));
    CHECK(!coalesced.sample(50000, 80, 1900));

    // A conservative recommendation is a starting point, not a manual cap.
    apple::UpdatePacer automatic(true, true);
    CHECK(automatic.interval() == 80000 && !automatic.reduced());
    for (uint64_t i = 1; i <= 8; ++i) automatic.sample(50000, 5, i * 80);
    CHECK(automatic.interval() == 80000);
    for (uint64_t i = 1; i <= 9; ++i) automatic.sample(50000, 5, 2000 + i * 80);
    CHECK(automatic.interval() == 40000 && !automatic.reduced());
    for (uint64_t i = 1; i <= 8; ++i) automatic.sample(50000, 5, 2720 + i * 40);
    CHECK(!automatic.interval() && !automatic.reduced());
    for (uint64_t i = 1; i <= 3; ++i) automatic.sample(50000, 80, 3040 + i * 80);
    CHECK(automatic.interval() == 110000 && automatic.reduced());
    for (uint64_t i = 1; i <= 16; ++i) automatic.sample(50000, 5, 3280 + i * 110);
    CHECK(!automatic.interval() && !automatic.reduced());
}

#ifdef _WIN32
static void checkAudioTiming() {
    // Unpreparing a buffer can leave WHDR_DONE set. Windows requires
    // zero flags on the next prepare, even when reusing the same slot.
    apple::media::PlaybackBuffer buffer;
    apple::media::Pcm samples{};
    samples[0] = 17;
    buffer.header.dwFlags = WHDR_DONE;
    buffer.header.dwUser = 9;
    CHECK(buffer.fill(samples));
    CHECK(!buffer.header.dwFlags && !buffer.header.dwUser);
    CHECK(buffer.header.lpData == reinterpret_cast<char*>(buffer.pcm.data()));
    CHECK(buffer.header.dwBufferLength == sizeof(samples) && buffer.pcm[0] == 17);
    buffer.header.dwFlags = WHDR_PREPARED | WHDR_INQUEUE;
    samples[0] = 23;
    CHECK(!buffer.fill(samples) && buffer.pcm[0] == 17);
    buffer.header.dwFlags = WHDR_PREPARED | WHDR_DONE;
    CHECK(buffer.fill(samples) && buffer.pcm[0] == 23);
    CHECK(buffer.header.dwFlags & WHDR_PREPARED);

    using apple::media::audioTimedOut;
    CHECK(!audioTimedOut(13500, false, false)); // Starting WebView2 on a fresh machine.
    CHECK(!audioTimedOut(29999, false, false));
    CHECK(audioTimedOut(30000, false, false));
    CHECK(!audioTimedOut(7999, true, true));
    CHECK(audioTimedOut(8000, true, true));
    CHECK(!audioTimedOut(60000, true, false)); // No outstanding audio packet.

    // Up to 100 decoded packets can arrive every second with no speaker.
    apple::media::PlaybackRetry playback;
    using Write = apple::media::PlaybackWrite;
    int writes = 0;
    auto device = [&] { return ++writes >= 3 ? Write::Submitted : Write::Failed; };
    CHECK(!playback.play(1000, device));
    for (unsigned now = 1010; now < 2000; now += 10) CHECK(!playback.play(now, device));
    CHECK(writes == 1);
    CHECK(!playback.play(2000, device));
    CHECK(!playback.play(2999, device));
    CHECK(writes == 2);
    CHECK(playback.play(3000, device));
    CHECK(playback.play(3010, device));
    CHECK(writes == 4);

    // Brief bursts can fill all ten slots. A successful write must
    // clear the timer. A permanently full device must be reopened.
    auto full = [] { return Write::Full; };
    CHECK(playback.play(3020, full));
    CHECK(playback.play(4019, full));
    CHECK(playback.play(4020, device));
    CHECK(playback.play(4030, full));
    CHECK(playback.play(5029, full));
    CHECK(!playback.play(5030, full));
    CHECK(!playback.play(6029, device));
    CHECK(writes == 5);
    CHECK(playback.play(6030, device));
    CHECK(writes == 6);
}
#endif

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

static void fileInputPriority() {
    apple::FilePriority p;
    p.beginFile(true);
    CHECK(!p.sent(32768, 1) && p.sent(32768, 2));
    CHECK(p.uploadAt() > 200 && p.awaitingReply());
    CHECK(p.feedback(6));
    CHECK(!p.awaitingReply() && !p.uploadAt());
    p.input(100, false);
    p.sent(32768, 101);
    CHECK(p.uploadAt() == 0); // A fast LAN needs no extra cap.
    p.backlog(110);
    p.sent(32768, 120);
    CHECK(p.uploadAt() > 180);
    auto first = p.uploadAt();
    for (auto now = 123u; now < first; now += 4) p.input(now, false);
    CHECK(p.uploadAt() == first); // Key repeats cannot starve the transfer.
    p.sent(32768, first);
    CHECK(p.uploadAt() > first);
    p.sent(32768, 1000);
    CHECK(p.uploadAt() <= 1000); // Idle is back to the configured limit.
    p.input(1100, true);
    CHECK(p.downloadAt() > 1100 && p.downloadAt() <= 1350);
    p.input(1200, false);
    CHECK(p.downloadAt() < 1400); // No extending a queued item indefinitely.
    p.input(7000, false);
    p.sent(32768, 7001);
    CHECK(p.uploadAt() <= 7001); // Expire stale backpressure.
    p.beginFile(true);
    CHECK(p.sent(65536, 8000));
    CHECK(p.feedback(8120) && p.uploadAt() > 8120);
    p.input(8140, false);
    CHECK(p.uploadAt() > 8200);
    p.beginFile(true);
    CHECK(p.sent(65536, 9000));
    CHECK(p.uploadAt() > 9250 && p.uploadAt() < 9650);
    CHECK(!p.sent(32768, p.uploadAt()));
    CHECK(!p.awaitingReply() && !p.feedback(9800));
    p.beginFile(false);
    CHECK(!p.sent(65536, 10000));
    p.backlog(11000);
    for (auto now = 11000u; now < 15100; now += 120) {
        p.input(now, false);
        p.sent(32768, now + 99);
        CHECK(p.uploadAt() > now + 99); // Keep room throughout a long typing burst.
        CHECK(p.uploadAt() <= now + 219);
    }
    p.sent(32768, 16000);
    CHECK(p.uploadAt() <= 16000);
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

static void audioPage() {
    using namespace apple::media;
    unsigned frames = 0;
    WebAudio decoder([&](const Pcm&) { ++frames; });
    auto start = GetTickCount64();
    while (!decoder.ready() && !decoder.failed() && GetTickCount64() - start < 30000) pumpMessages();
    CHECK(decoder.ready() && !decoder.failed());
    CHECK(EnumThreadWindows(GetCurrentThreadId(), [](HWND w, LPARAM) -> BOOL {
        return !IsWindowVisible(w);
    }, 0));

    // An incomplete AAC-ELD unit should close only the decoder. Repeat
    // on the same page to catch stale error callbacks or duplicate PCM.
    for (unsigned i = 0; i < 2; ++i) {
        CHECK(decoder.send("\xff"));
        start = GetTickCount64();
        while (!decoder.failed() && !decoder.takeRejection()) {
            CHECK(GetTickCount64() - start < 8000);
            pumpMessages();
        }
        CHECK(!decoder.failed() && !decoder.takeRejection() && frames == i);
        CHECK(decoder.send(std::string(8, '\0')));
        start = GetTickCount64();
        while (!decoder.failed() && frames == i && GetTickCount64() - start < 8000) pumpMessages();
        CHECK(!decoder.failed() && !decoder.takeRejection() && frames == i + 1);
    }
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
        const std::string_view mode(argv[2]);
#ifdef _WIN32
        if (mode == "media_reconnect" || mode == "audio_page") {
            CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
            if (mode == "audio_page") audioPage();
            else reconnectAudio(std::stoi(argv[1]));
            CoUninitialize();
            return 0;
        }
#endif
#ifndef _WIN32
        if (mode == "media_reconnect") {
            for (int i = 0; i < 2; ++i) exercise(std::stoi(argv[1]), "media_avc");
            return 0;
        }
#endif
        if (mode == "transfer") {
            progressTiming();
            fileInputPriority();
            uploadTiming();
            uploadFeedback();
            uploadChanges();
        }
        if (mode == "idle") checkLinkTiming();
#ifdef _WIN32
        if (mode == "media") checkAudioTiming();
#endif
        if (mode == "tcp_pacing") virtualPacing();
        pacing();
        exercise(std::stoi(argv[1]), argv[2]);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
