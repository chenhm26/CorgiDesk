#include "cliptext.hpp"
#include "session.hpp"

#include <chrono>
#include <future>
#include <iostream>
#include <stdexcept>

using namespace fit;
using namespace std::chrono_literals;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

static void conversion() {
#ifdef _WIN32
    auto result = fromWindows(L"中文🙂\r\n第二行\r尾行\n");
    CHECK(result.code == ClipCode::Text);
    CHECK(result.text == "中文🙂\n第二行\n尾行\n");
    CHECK(toWindows(result.text) == L"中文🙂\r\n第二行\r\n尾行\r\n");
    CHECK(fromWindows(L"").code == ClipCode::Empty);
    CHECK(fromWindows(std::wstring(clipLimit + 1, L'x')).code == ClipCode::TooLarge);
    CHECK(fromWindows(std::wstring(clipLimit, L'文')).code == ClipCode::TooLarge);
    CHECK(fromWindows(std::wstring(1, wchar_t(0xd800))).code == ClipCode::Invalid);
#endif
    CHECK(checkedText(std::string("x\0y", 3)).code == ClipCode::Invalid);
    CHECK(checkedText("\xc0\x80").code == ClipCode::Invalid);
    CHECK(checkedText("\xe4\xb8").code == ClipCode::Invalid);
}

static ClipResult receive(Session& client) {
    auto start = std::chrono::steady_clock::now();
    while (!client.done() && std::chrono::steady_clock::now() - start < 6s) {
        if (auto value = client.takeClipboard()) return std::move(*value);
        std::this_thread::sleep_for(2ms);
    }
    throw std::runtime_error("Clipboard response unavailable: " + client.detail());
}

static void backlog(Options config, const std::string& mode) {
    // Enqueue from the first frame notification. The worker cannot drain
    // this batch until the callback returns, independent of CPU speed.
    std::promise<Session*> started;
    auto ready = started.get_future().share();
    std::promise<bool> overflow;
    auto discarded = overflow.get_future();
    std::promise<bool> released;
    auto releasedBeforeDrain = released.get_future();
    bool queued = false;
    Session client(std::move(config), [&] {
        auto session = ready.get();
        if (queued || !session->updates) return;
        queued = true;
        session->setClipboardEnabled(true);
        if (mode == "superseded") {
            // Queue a replacement across a keystroke, then revoke a second
            // download. Neither discarded request should retain its receipt.
            auto download = [&] {
                auto receipt = std::make_shared<FileReceipt>();
                session->downloadFile("/unstarted", L"unused", {}, receipt);
                return std::weak_ptr<FileReceipt>(receipt);
            };
            auto first = download();
            session->character('a');
            session->image("replaced");
            bool replaced = first.expired();
            auto second = download();
            session->cancelClipboardRequest();
            bool filePending = !second.expired();
            session->setClipboardEnabled(false);
            released.set_value(replaced && filePending && second.expired());
            session->setClipboardEnabled(true);
            // Cancel before the worker drains the queue. Repeated revocations
            // must not displace the unrelated 'a' or let any old write through.
            for (int i = 0; i < 4096; ++i) {
                session->pushClipboard("revoked");
                session->setClipboardEnabled(false);
                session->setClipboardEnabled(true);
            }
            // Stale requests used to evict unrelated input at 2,048 entries.
            for (int i = 0; i < 4096; ++i) session->pushClipboard("stale");
            session->character('b');
            session->cancelClipboardRequest(); // Focus lost before the worker can send the last write.
            return;
        }
        if (mode == "typing") {
            // Keep the cursor key between the two commits, even when the
            // network thread cannot run until the whole burst is queued.
            for (int i = 0; i < 4096; ++i) {
                if (i == 2051) {
                    session->key(37, 0xff51, true);
                    session->key(37, 0, false);
                }
                session->character(U"中A🙂文"[i % 4]);
            }
            session->pullClipboard();
            return;
        }
        session->pullClipboard();
        session->viewOnly(true);
        session->suspend(true);
        for (int i = 0; i < 4096; ++i) session->key(42, 'x', true, true);
        session->character('x');
        auto result = session->takeClipboard();
        overflow.set_value(result && result->code == ClipCode::Busy);
        session->pushClipboard("blocked");
    });
    started.set_value(&client);
    if (mode == "superseded") {
        CHECK(releasedBeforeDrain.wait_for(6s) == std::future_status::ready && releasedBeforeDrain.get());
        // Wait for the peer to see 'b'. A new request must not mask a failed cancellation.
        auto deadline = std::chrono::steady_clock::now() + 6s;
        while (client.updates < 2 && !client.done() && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(2ms);
        CHECK(client.updates >= 2 && !client.takeClipboard());
        client.pullClipboard();
        CHECK(receive(client).text == "latest only");
        return;
    }
    if (mode == "typing") {
        CHECK(receive(client).text == "in order");
        return;
    }
    CHECK(discarded.wait_for(6s) == std::future_status::ready && discarded.get());
    CHECK(receive(client).code == ClipCode::Unsupported);
    client.suspend(false);
    client.viewOnly(false);
    client.character('b');
    client.pullClipboard();
    CHECK(receive(client).text == "restored");
}

static void native(int port, const std::string& mode) {
    Options config;
    config.endpoint = {L"127.0.0.1", static_cast<uint16_t>(port)};
    config.password = "test";
    config.advertiseClipboard = mode != "disabled";
    config.username = "desktop";
    if (mode == "backlog" || mode == "typing" || mode == "superseded") return backlog(std::move(config), mode);
    Session client(std::move(config), [] {});
    auto waitForFrame = [&](uint64_t count) {
        auto limit = std::chrono::steady_clock::now() + 6s;
        while (client.updates < count && !client.done() && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(2ms);
        if (client.updates < count) throw std::runtime_error("No frame: " + client.detail());
    };
    waitForFrame(1);
    CHECK(client.encrypted);
    bool available = mode != "missing" && mode != "disabled";
    CHECK(client.appleClipboard == available);
    client.setClipboardEnabled(true);
    if (!available) {
        client.pullClipboard();
        CHECK(receive(client).code == ClipCode::Unsupported);
        client.pushClipboard("unavailable");
        CHECK(receive(client).code == ClipCode::Unsupported);
        client.key(65, 97, true);
        waitForFrame(2);
        return;
    }
    // A caller bypassing the toolbar still cannot send a picture or ask for
    // Finder paths on the text grant. The peer must see no packets for these.
    client.setClipboardScope(ClipboardScope::Text);
    client.image("not an allowed image");
    CHECK(receive(client).code == ClipCode::Unsupported);
    client.macFilePath();
    CHECK(receive(client).code == ClipCode::Unsupported);
    client.setClipboardScope(ClipboardScope::All);
    client.viewOnly(true);
    client.pushClipboard("blocked");
    CHECK(receive(client).code == ClipCode::Unsupported);
    client.pullClipboard();
    CHECK(receive(client).code == ClipCode::Unsupported);
    client.viewOnly(false);
    client.pullClipboard();
    CHECK(receive(client).text == "Mac 中文🙂\n2");
    waitForFrame(2);
    client.pushClipboard("Windows 窗口🙂\r\n3");
    CHECK(receive(client).code == ClipCode::Sent);
    client.pushClipboard("new");
    CHECK(receive(client).code == ClipCode::Mismatch);
    client.pullClipboard();
    CHECK(receive(client).code == ClipCode::Invalid);
    client.pullClipboard();
    CHECK(receive(client).code == ClipCode::TooLarge);
    client.pullClipboard();
    CHECK(receive(client).code == ClipCode::Empty);
    if (mode == "encrypted") {
        // Losing focus cancels an unread result without revoking the grant.
        auto queued = client.updates.load();
        client.copyFromMac();
        waitForFrame(queued + 1);
        client.cancelClipboardRequest();
        CHECK(!client.takeClipboard());
        // A reply posted just before a new action is still unread by the UI.
        auto before = client.updates.load();
        client.pullClipboard();
        waitForFrame(before + 1);
        client.pullClipboard();
        CHECK(receive(client).text == "current");

        // A request rejected locally must also invalidate the old wire token.
        before = client.updates.load();
        client.pullClipboard();
        waitForFrame(before + 1);
        client.pushClipboard(std::string("bad\0text", 8));
        CHECK(receive(client).code == ClipCode::Invalid);
        client.refresh();
        waitForFrame(before + 2);
        CHECK(!client.takeClipboard());
    }
    // A fragmented frame may already have published multiple partial updates.
    auto beforeCancel = client.updates.load();
    client.pullClipboard();
    waitForFrame(beforeCancel + 1);
    client.setClipboardEnabled(false);
    client.setClipboardEnabled(true);
    client.pullClipboard();
    CHECK(receive(client).text == "after cancel");
    client.setClipboardEnabled(false);
    client.pushClipboard("not shared");
    client.pullClipboard();
    client.key(65, 97, true);
    waitForFrame(beforeCancel + 2);
    CHECK(!client.takeClipboard());
    client.release();
    auto limit = std::chrono::steady_clock::now() + 6s;
    while (!client.done() && std::chrono::steady_clock::now() < limit) std::this_thread::sleep_for(2ms);
    CHECK(client.done() && client.failure() == Failure::RemoteEnded);
}

int main(int argc, char** argv) {
    try {
        if (argc == 1) conversion();
        else native(std::stoi(argv[1]), argv[2]);
    } catch (const std::exception& ex) {
        std::cerr << ex.what() << '\n';
        return 1;
    }
}
