// RFC 3711 / 6184 / 7798. Apple-specific framing follows the zDesk observations (MIT).
#include "media_rtp.hpp"

#include <nettle/ctr.h>
#include <nettle/hmac.h>
#include <nettle/memops.h>
#include "platform.hpp"
#include <nettle/version.h>
#include <algorithm>

namespace fit::apple::media {
namespace {
using Block = std::array<uint8_t, 16>;

void transform(const aes256_ctx& aes, Block block, uint8_t* data, size_t n) {
    ctr_crypt(&aes, reinterpret_cast<nettle_cipher_func*>(aes256_encrypt),
              block.size(), block.data(), n, data, data);
}

bool matches(std::string_view actual, const std::string& tag) {
    return actual.size() == tag.size() && memeql_sec(actual.data(), tag.data(), tag.size());
}
} // namespace

Cipher::Cipher(const Master& master, int label) {
    aes256_ctx root{};
    aes256_set_encrypt_key(&root, master.data());
    auto derive = [&](int index, uint8_t* out, size_t n) {
        Block block{};
        std::copy_n(master.data() + 32, 14, block.data());
        block[7] ^= uint8_t(label + index);
        transform(root, block, out, n);
    };
    uint8_t key[32]{};
    derive(0, key, sizeof(key));
    aes256_set_encrypt_key(&aes, key);
    derive(1, auth.data(), auth.size());
    derive(2, salt.data(), 14);
    eraseBytes(key, sizeof(key));
    eraseBytes(&root, sizeof(root));
}

Cipher::~Cipher() { eraseBytes(this, sizeof(*this)); }

void Cipher::crypt(uint32_t source, uint64_t index, char* data, size_t n) const {
    auto iv = salt;
    for (int i = 0; i < 4; ++i) iv[7 - i] ^= uint8_t(source >> (i * 8));
    for (int i = 0; i < 6; ++i) iv[13 - i] ^= uint8_t(index >> (i * 8));
    transform(aes, iv, reinterpret_cast<uint8_t*>(data), n);
}

std::string Cipher::tag(std::string_view data, std::string_view suffix) const {
    hmac_sha1_ctx h{};
    hmac_sha1_set_key(&h, auth.size(), auth.data());
    for (auto part : {data, suffix})
        if (!part.empty()) hmac_sha1_update(&h, part.size(), reinterpret_cast<const uint8_t*>(part.data()));
    // Nettle 4 writes the full digest. The existing SRTP profile uses its first 80 bits.
    uint8_t result[SHA1_DIGEST_SIZE];
#if NETTLE_VERSION_MAJOR >= 4
    hmac_sha1_digest(&h, result);
#else
    hmac_sha1_digest(&h, sizeof(result), result);
#endif
    eraseBytes(&h, sizeof(h));
    std::string tag(reinterpret_cast<const char*>(result), 10);
    eraseBytes(result, sizeof(result));
    return tag;
}

std::string SecureRtp::protect(std::string report) {
    outgoing.crypt(u32(report, 4), counter, report.data() + 8, report.size() - 8);
    report += be32(counter | 0x80000000);
    counter = (counter + 1) & 0x7fffffff;
    return report + outgoing.tag(report);
}

bool VideoOrder::hold(const Packet& p, std::string_view bytes, Time now) {
    fillingGap = source == p.source && p.sequence == next && !pending.empty();
    if (source != p.source || p.sequence == next) return false;
    if (pending.empty()) {
        until = now + std::chrono::milliseconds(wait);
        repairedBatch = false;
    }
    pending.try_emplace(p.sequence, bytes);
    return true;
}

uint32_t VideoOrder::timeoutMs(uint32_t limit, Time now) const {
    if (pending.empty()) return limit;
    if (now >= until) return 0;
    const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(until - now);
    return std::min(limit, uint32_t(remaining.count()));
}

std::optional<std::string> VideoOrder::take(Time now) {
    if (pending.empty()) return {};
    auto it = pending.lower_bound(next);
    if (it == pending.end()) it = pending.begin(); // Sequence wrap.
    if (it->first != next && pending.size() < 32 && now < until) return {};
    fillingGap = false;
    auto bytes = std::move(it->second);
    pending.erase(it);
    return bytes;
}

void VideoOrder::delivered(const Packet& p) {
    if (source != p.source) {
        pending.clear();
        source = p.source;
        wait = normal;
        repairs = cleanFrames = 0;
        disturbedFrame = false;
    } else if (p.sequence != next) {
        missing += uint16_t(p.sequence - next);
        // Extra waiting did not repair this gap. Resume prompt loss recovery.
        wait = normal;
        repairs = cleanFrames = 0;
        disturbedFrame = true;
    } else if (fillingGap) {
        ++recovered;
        disturbedFrame = true;
        cleanFrames = 0;
        // Widen only for recurring, repairable disorder. Never extend a
        // batch already in flight, or count several holes in it as a trend.
        if (!repairedBatch && ++repairs == 2) {
            wait = std::min(maximum, wait + step);
            repairs = 0;
        }
        repairedBatch = true;
    }
    if (p.marker) {
        if (!disturbedFrame && ++cleanFrames == 60) {
            if (wait > normal) wait -= step;
            repairs = cleanFrames = 0;
        }
        disturbedFrame = false;
    }
    fillingGap = false;
    next = uint16_t(p.sequence + 1);
}

bool SecureRtp::receive(std::string& bytes, Packet& p, VideoOrder* order) {
    std::string_view raw(bytes);
    if (raw.size() < 22 || (uint8_t(raw[0]) >> 6) != 2) return false;
    auto tag = raw.substr(raw.size() - 10);
    raw.remove_suffix(10);
    uint8_t kind = raw[1];
    p = {};
    if (kind >= 200 && kind <= 207) {
        if (!matches(tag, reports.tag(raw))) return false;
        uint32_t ssrc = u32(raw, 4), index = u32(raw, raw.size() - 4) & 0x7fffffff;
        if (lastReport.contains(ssrc) && index <= lastReport.at(ssrc)) return false;
        if (lastReport.size() >= 8 && !lastReport.contains(ssrc)) return false;
        lastReport[ssrc] = index;
        return true;
    }
    size_t start = 12 + 4 * (raw[0] & 15);
    if (raw[0] & 16) {
        if (raw.size() < start + 4) return false;
        start += 4 + 4 * u16(raw, start + 2);
    }
    if (start >= raw.size()) return false;
    p.source = u32(raw, 8);
    p.sequence = u16(raw, 2);
    uint64_t index = p.sequence;
    if (auto it = last.find(p.source); it != last.end()) {
        auto gap = int16_t(p.sequence - uint16_t(it->second));
        if (gap <= 0) return false;
        index = it->second + gap;
    } else if (last.size() >= 8) return false;
    if (!matches(tag, media.tag(raw, be32(index >> 16)))) return false;
    p.type = kind & 127;
    if (order && (p.type == 100 || p.type == 123) && order->hold(p, bytes))
        return false;
    last[p.source] = index;
    media.crypt(p.source, index, bytes.data() + start, raw.size() - start);
    p.data = raw.substr(start);
    if (raw[0] & 32) {
        size_t padding = uint8_t(p.data.back());
        if (!padding || padding >= p.data.size()) return false;
        p.data.remove_suffix(padding);
    }
    p.time = u32(raw, 4);
    p.marker = kind & 128;
    return true;
}

bool VideoUnits::description(std::string_view data) {
    size_t box = data.find("avcC");
    if (box == data.npos || box + 10 > data.size()) return false;
    data.remove_prefix(box + 9);
    for (int kind : {7, 8}) {
        if (data.empty()) return false;
        int count = uint8_t(data[0]) & (kind == 7 ? 31 : 255);
        data.remove_prefix(1);
        if (!count) return false;
        while (count--) {
            if (data.size() < 3) return false;
            size_t n = u16(data, 0);
            if (!n || n + 2 > data.size() || (data[2] & 31) != kind) return false;
            if (!nal(data.substr(2, n), true)) return false;
            data.remove_prefix(n + 2);
        }
    }
    return true;
}

bool VideoUnits::nal(std::string_view data, bool avc) {
    if (data.size() < (avc ? 1u : 2u)) return false;
    if (avc && (data[0] & 31) == 18) return description(data);
    int type = avc ? data[0] & 31 : (uint8_t(data[0]) >> 1) & 63;
    if (avc ? type == 5 : (type >= 16 && type <= 21)) keyframe = true;
    current.append("\0\0\0\1", 4);
    current += data;
    return true;
}

bool VideoUnits::parse(std::string_view data, bool avc) {
    size_t header = avc ? 1 : 2;
    if (data.size() < header) return false;
    int kind = avc ? data[0] & 31 : (uint8_t(data[0]) >> 1) & 63;
    if (kind == (avc ? 28 : 49)) {
        if (data.size() <= header + 1) return false;
        uint8_t flags = data[header];
        if (flags & 128) {
            if (!fragment.empty()) return false;
            if (avc) fragment += char((data[0] & 224) | (flags & 31));
            else {
                fragment += char((data[0] & 129) | ((flags & 63) << 1));
                fragment += data[1];
            }
        } else if (fragment.empty()) return false;
        fragment += data.substr(header + 1);
        if (!(flags & 64)) return true;
        bool ok = nal(fragment, avc);
        fragment.clear();
        return ok;
    }
    if (!fragment.empty()) return false;
    if (kind != (avc ? 24 : 48)) return nal(data, avc);
    data.remove_prefix(header);
    while (data.size() >= 2) {
        size_t n = u16(data, 0);
        if (!n || n + 2 > data.size() || !nal(data.substr(2, n), avc)) return false;
        data.remove_prefix(n + 2);
    }
    return data.empty();
}

std::string_view VideoUnits::push(const Packet& p) {
    lost = next && p.sequence != *next;
    if (time != p.time) {
        if (!current.empty() || !fragment.empty()) lost = true;
        current.clear();
        fragment.clear();
        damaged = false;
        time = p.time;
    }
    next = uint16_t(p.sequence + 1);
    if (current.empty()) keyframe = false;
    if (lost || current.size() + fragment.size() > 12 * 1024 * 1024) damaged = true;
    if (!damaged && !parse(p.data, p.type == 123)) damaged = true;
    if (!p.marker) return {};
    lost = damaged || !fragment.empty() || current.empty();
    if (!lost) complete.swap(current);
    current.clear();
    fragment.clear();
    damaged = false;
    return lost ? std::string_view{} : std::string_view(complete);
}
} // namespace fit::apple::media
