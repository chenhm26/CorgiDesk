#pragma once

#include "media_offer.hpp"
#include <nettle/aes.h>
#include <chrono>
#include <optional>
#include <map>

namespace fit::apple::media {

struct Packet {
    uint32_t source{}, time{};
    uint16_t sequence{};
    int type{};
    bool marker{};
    std::string_view data{};
};

// Only authenticated video datagrams can wait here. Keep the original bytes
// so releasing one still runs the normal authentication and replay checks.
class VideoOrder {
public:
    // The 12 ms initial wait can be shorter than a single Windows timer tick.
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    bool hold(const Packet&, std::string_view bytes, Time now = Clock::now());
    std::optional<std::string> take(Time now = Clock::now());
    void delivered(const Packet&);
    uint32_t timeoutMs(uint32_t limit, Time now = Clock::now()) const;
    uint64_t missing{}, recovered{};
    uint32_t waitMs() const { return wait; }
private:
    static constexpr uint32_t normal = 12, step = 8, maximum = 28;
    uint32_t wait = normal, repairs{}, cleanFrames{};
    bool repairedBatch{}, disturbedFrame{};
    std::map<uint16_t, std::string> pending;
    std::optional<uint32_t> source;
    uint16_t next{};
    bool fillingGap{};
    Time until{};
};

class Cipher {
public:
    Cipher(const Master&, int label);
    ~Cipher();
    std::string tag(std::string_view, std::string_view suffix = {}) const;
    void crypt(uint32_t source, uint64_t index, char* data, size_t n) const;
private:
    aes256_ctx aes{};
    std::array<uint8_t, 20> auth{};
    std::array<uint8_t, 16> salt{};
};

class SecureRtp {
public:
    explicit SecureRtp(const Keys& keys)
        : media(keys.receive, 0), reports(keys.receive, 3), outgoing(keys.send, 3) {}
    bool receive(std::string& bytes, Packet& result, VideoOrder* order = nullptr);
    std::string protect(std::string report);
private:
    Cipher media, reports, outgoing;
    uint32_t counter{};
    std::map<uint32_t, uint64_t> last, lastReport;
};

class VideoUnits {
public:
    std::string_view push(const Packet&);
    bool lost{}, keyframe{};
private:
    bool parse(std::string_view, bool avc);
    bool nal(std::string_view, bool avc);
    bool description(std::string_view);
    std::optional<uint16_t> next;
    uint32_t time{};
    std::string current, fragment, complete;
    bool damaged{};
};
} // namespace fit::apple::media
