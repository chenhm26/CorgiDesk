#pragma once

#include "media_offer.hpp"
#include <nettle/aes.h>
#include <optional>
#include <map>

namespace fit::apple::media {

struct Packet {
    uint32_t source{}, time{};
    uint16_t sequence{};
    int type{};
    bool marker{};
    std::string_view data;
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
    bool receive(std::string& bytes, Packet& result);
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
