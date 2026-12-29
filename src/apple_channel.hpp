#pragma once

#include "apple_wire.hpp"
#include <nettle/aes.h>
#include <array>
#include <chrono>
#include <memory>
#include <string_view>

namespace fit::apple {

struct RecordProgress;

// Type 30 establishes the wrapping key. The Mac chooses fresh traffic
// keys only after ServerInit confirms support for SetEncryption.
class Channel {
public:
    Channel();
    ~Channel();
    Channel(const Channel&) = delete;
    Channel& operator=(const Channel&) = delete;

    bool login(std::string_view name, std::string_view password);
    void request();
    bool open();
    bool decryptRecord();
    RecordProgress recordProgress() const;
    void encryptPending();
    Buffer wireIn, wireOut;
    Buffer& input() { return traffic ? plainIn : wireIn; }
    Buffer& output() { return traffic ? plainOut : wireOut; }
    void click(int mask, int x, int y, unsigned clicks);
    struct Receipt {
        size_t position{};
        uint64_t started{};
        std::chrono::steady_clock::time_point firstRead{};
        size_t firstBytes{};
    } receipt;

private:
    struct Traffic;
    std::unique_ptr<Traffic> traffic;
    Buffer plainIn, plainOut;
    Receipt receiving;
    std::array<uint8_t, 16> wrap{};
    aes128_ctx events{};
};

} // namespace fit::apple
