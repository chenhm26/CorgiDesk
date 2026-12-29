#include "cliptext.hpp"
#include "session.hpp"

#include <chrono>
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

static void native(int port, const std::string& mode) {
    Options config;
    config.endpoint = {L"127.0.0.1", static_cast<uint16_t>(port)};
    config.password = "test";
    config.advertiseClipboard = mode != "disabled";
    config.username = "desktop";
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
