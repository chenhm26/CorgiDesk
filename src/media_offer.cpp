// AVConference wire layout and capability values adapted from zDesk (MIT).
// See licenses/remotex-MIT.txt. No recorded offers or session keys are reused.
#include "media_offer.hpp"
#include "platform.hpp"
#ifdef _WIN32
#include <bcrypt.h>
#else
#include <sys/random.h>
#include <cerrno>
#endif
#include <bit>
#include <algorithm>
#include <stdexcept>
#include <zlib.h>

namespace fit::apple::media {
namespace {
void randomBytes(void* p, size_t n) {
#ifdef _WIN32
    if (BCryptGenRandom(nullptr, static_cast<PUCHAR>(p), ULONG(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG))
        throw std::runtime_error("Cannot create Apple media session keys");
#else
    while (n) {
        auto count = getrandom(p, n, 0);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) throw std::runtime_error("Cannot create Apple media session keys");
        p = static_cast<uint8_t*>(p) + count;
        n -= count;
    }
#endif
}

std::string message(uint8_t type, const std::string& body) {
    return be16(type << 8) + be16(body.size()) + body;
}

struct Proto {
    std::string data;
    void varint(uint64_t n) {
        while (n >= 128) {
            data += char(128 | (n & 127));
            n >>= 7;
        }
        data += char(n);
    }
    void number(int field, uint64_t value) {
        varint(field << 3);
        varint(value);
    }
    void bytes(int field, std::string_view value) {
        varint((field << 3) | 2);
        varint(value.size());
        data += value;
    }
};

std::string codec(bool hevc) {
    Proto caps;
    caps.number(1, hevc ? 100 : 123);
    for (int i = 0; i < (hevc ? 2 : 4); ++i) {
        Proto level;
        level.number(1, 1);
        level.number(2, 1 + i % 2);
        level.number(3, 50115);
        level.number(4, 0);
        caps.bytes(2, level.data);
    }
    caps.bytes(3, hevc ? "FLS;LF:-1;POS:5;EOD:1;HTS:2;RR:3;POSE:4;AR:4/3,5/8;XR:4/3,5/8;" :
                        "FLS;MS:-1;LF:-1;LTR;CABAC;POS:0;EOD:1;HTS:2;RR:3;AR:4/3,5/8;XR:4/3,5/8;");
    caps.number(4, hevc ? 14 : 1);
    return caps.data;
}

std::string blob(uint32_t ssrc, int w, int h, bool hevc) {
    Proto stream, offer;
    offer.number(1, 1);
    offer.number(2, 1);
    stream.number(1, ssrc);
    stream.number(2, 0);
    if (w) {
        stream.bytes(3, codec(false));
        if (hevc) stream.bytes(3, codec(true));
        stream.number(4, w);
        stream.number(5, h);
        stream.number(6, 1); // one complete picture, no strips
        stream.number(7, 1);
        stream.number(8, 63);
        stream.number(9, 1);
        stream.number(12, 1);
        offer.bytes(5, stream.data);
    } else {
        stream.number(3, 0);
        stream.number(4, 24191);
        stream.number(5, 0);
        stream.number(6, 0);
        offer.bytes(3, stream.data);
    }
    offer.bytes(6, "Viceroy 1.7.0");
    offer.number(8, 0);
    struct Entry { int first, second, third; };
    std::array<Entry, 10> entries{{
        {1, 299, 0}, {4074, 0, 16384}, {0, 75000000, 524288}, {0, 20000000, 98304},
        {0, 40000000, 12288}, {0, 60000000, 262144}, {16, 4100, 0}, {0, 100000000, 1048576},
        {4, 6500, 0}, {0, 6000000, 131072}
    }};
    if (w) std::rotate(entries.begin(), entries.begin() + 4, entries.begin() + 5);
    for (auto entry : entries) {
        Proto cap;
        cap.number(1, entry.first);
        cap.number(2, entry.second);
        if (entry.third) cap.number(3, entry.third);
        offer.bytes(9, cap.data);
    }
    offer.number(13, w ? 17169649764516085760ULL : 17169649764059066368ULL);
    offer.number(14, 2);
    offer.number(16, 0);
    uLongf size = compressBound(offer.data.size());
    std::string data(size, 0);
    if (compress(reinterpret_cast<Bytef*>(data.data()), &size,
                 reinterpret_cast<const Bytef*>(offer.data.data()), offer.data.size()) != Z_OK)
        throw std::runtime_error("Cannot compress media offer");
    data.resize(size);
    return data;
}

// Binary plist with one four-entry dictionary, one-byte references and two-byte offsets.
std::string plist(std::string_view call, uint32_t ssrc, int w = 0, int h = 0, bool hevc = false) {
    std::string out = "bplist00";
    std::string offsets;
    auto add = [&](uint8_t type, std::string_view bytes) {
        offsets += be16(out.size());
        out += char(type | 15);
        out += char(0x11);
        out += be16(bytes.size());
        out += bytes;
    };
    offsets += be16(out.size());
    out += "\xd4\1\2\3\4\5\6\7\x08";
    add(0x50, "avcMediaStreamOptionRemoteEndpointInfo");
    add(0x50, "avcMediaStreamNegotiatorMode");
    add(0x50, "avcMediaStreamNegotiatorMediaBlob");
    add(0x50, "avcMediaStreamOptionCallID");
    Proto endpoint;
    endpoint.number(1, 0);
    endpoint.number(2, 1);
    endpoint.bytes(3, "VirtualMac2,1");
    endpoint.bytes(4, "2215.5.1");
    endpoint.bytes(5, "25G83");
    add(0x40, endpoint.data);
    offsets += be16(out.size());
    out += be16(w ? 0x1007 : 0x1008);
    add(0x40, blob(ssrc, w, h, hevc));
    add(0x50, call);
    return out + offsets + be64(0x201) + be64(9) + be64(0) + be64(out.size());
}
} // namespace

Keys::Keys() {
    randomBytes(&ssrc, sizeof(ssrc));
    randomBytes(send.data(), send.size());
    randomBytes(receive.data(), receive.size());
}

Keys::~Keys() { eraseBytes(this, sizeof(*this)); }

std::string display(DisplayMode mode, unsigned refreshHz, bool dynamic) {
    // TCP virtual sessions request a fixed display first, then enable resizing.
    // Dynamic descriptor fields per OrchardScreen (see THIRD_PARTY.md).
    std::string descriptor = be16(156 + 28) + "CorgiDesk";
    descriptor.resize(122, 0);
    descriptor += be32(dynamic ? 1 : 0) + be32(4);
    for (int points : {mode.logical.x, mode.logical.y})
        descriptor += be32(std::bit_cast<uint32_t>(float(points * 25.4 / 132.0)));
    descriptor += be32(3840) + be32(2160) + be32(0) + be32(0) + be16(1);
    descriptor += be32(mode.pixels.x) + be32(mode.pixels.y);
    descriptor += be32(mode.logical.x) + be32(mode.logical.y);
    descriptor += be64(std::bit_cast<uint64_t>(double(refreshHz))) + be32(0);
    return message(29, be16(1) + be16(1) + be32(0) + descriptor);
}

std::string configuration(int width, int height, const Keys& sound, const Keys& video, bool hevc) {
    std::string uuid(16, 0), call;
    randomBytes(uuid.data(), uuid.size());
    uuid[6] = char((uuid[6] & 15) | 64);
    uuid[8] = char((uuid[8] & 63) | 128);
    for (unsigned char c : uuid) {
        if (call.size() == 8 || call.size() == 13 || call.size() == 18 || call.size() == 23) call += '-';
        constexpr auto hex = "0123456789ABCDEF";
        call += hex[c >> 4];
        call += hex[c & 15];
    }
    auto a = plist(call, sound.ssrc);
    auto v = plist(call, video.ssrc, width, height, hevc);
    auto body = be16(3) + be32(5) + be16(a.size()) + be16(v.size()) + be16(0) + be32(0) + uuid;
    auto keys = [&](const Keys& pair) {
        for (auto* k : {&pair.send, &pair.receive})
            body.append(reinterpret_cast<const char*>(k->data()), k->size());
    };
    body.reserve(216 + a.size() + v.size());
    keys(sound);
    body += a;
    keys(video);
    body += v;
    auto result = message(28, body);
    eraseBytes(body.data(), body.size());
    return result;
}
} // namespace fit::apple::media
