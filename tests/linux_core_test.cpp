#include "session.hpp"
#include "apple_session.hpp"
#include "wake.hpp"
#include "linux/transport.hpp"

#include <iostream>
#include <stdexcept>

using namespace fit;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

static void text() {
    CHECK(checkedText("中文🙂\r123\r\n").text == "中文🙂\n123\n");
    CHECK(checkedText("\xed\xa0\x80").code == ClipCode::Invalid);
    CHECK(checkedText("\xf4\x90\x80\x80").code == ClipCode::Invalid);
    CHECK(checkedText(std::string("a\0b", 3)).code == ClipCode::Invalid);
    CHECK(checkedText(std::string(clipLimit + 1, 'a')).code == ClipCode::TooLarge);
}

static void capabilities() {
    apple::Buffer setup, response;
    setup.writeU16(640);
    setup.writeU16(480);
    setup.pad(16);
    setup.writeU32(22);
    setup.pad(6);
    // A peer offering precise drops and files must still get clipboard only.
    const uint8_t commands[16]{0, 0, 0xa0, 1, 0xe0}; // 16, 18, 31, 32, 33, 34
    setup.writeBytes(commands, sizeof(commands));
    apple::Session session;
    CHECK(session.readInit(setup, response, true, false));
    CHECK(session.clipboard && response.size() == 66);
    CHECK(response.peek(1, 37)[0] == 1);
    CHECK(response.peek(1, 38)[0] == 0); // don't advertise file reception
}

int main() {
    try {
        text();
        capabilities();
        Wake wake;
        CHECK(!wake.take());
        wake.signal();
        wake.signal();
        CHECK(wake.take());
        CHECK(!wake.take());
        // No incoming screen update is needed to clear an input wake-up.
        Transport idle;
        wake.signal();
        idle.wait(wake.handle, 250);
        CHECK(!wake.take());
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
