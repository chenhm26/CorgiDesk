#include "update.hpp"

#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#else
#include <QByteArray>
#endif
#include <nettle/eddsa.h>
#include <nettle/sha2.h>
#include <nettle/version.h>
#include <algorithm>
#include <array>
#include <bit>
#include <ctime>

namespace fit::update {
namespace {
// Only the dedicated CorgiDesk Release key and the exact v4 binary signature
// profile emitted by tools/package.py are accepted. No imported or remote keys.
constexpr uint8_t publicKey[]{
    0x63,0xb8,0xcc,0xf7,0x6b,0x98,0xf0,0x5f,0xbd,0xea,0xa8,0x2d,0xe4,0x18,0x64,0xb0,
    0xd9,0xaf,0x91,0x2e,0xe2,0xee,0xe1,0x13,0xcf,0xbe,0xea,0x53,0x1a,0x91,0x0b,0x3d
};
constexpr uint8_t fingerprint[]{
    0x0e,0xae,0xf4,0x53,0xdb,0x88,0xba,0x45,0xe1,0x52,0x3c,0x50,0xa8,0x6d,0x7b,0x42,0xd3,0x72,0x11,0x4f
};
constexpr uint32_t created = 1797487235, expires = created + 730 * 86400;

std::string decode(std::string_view b64) {
    if (b64.empty() || b64.size() > 256 || b64.size() % 4 ||
        b64.find_first_not_of("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz+/=") != b64.npos)
        throw Error::Signature;
#ifdef _WIN32
    std::string bytes(b64.size(), 0);
    DWORD size = DWORD(bytes.size());
    if (!CryptStringToBinaryA(b64.data(), DWORD(b64.size()), CRYPT_STRING_BASE64 | CRYPT_STRING_STRICT,
                              reinterpret_cast<BYTE*>(bytes.data()), &size, nullptr, nullptr)) throw Error::Signature;
    bytes.resize(size);
    return bytes;
#else
    auto result = QByteArray::fromBase64Encoding(QByteArray(b64.data(), b64.size()), QByteArray::AbortOnBase64DecodingErrors);
    if (!result) throw Error::Signature;
    return result.decoded.toStdString();
#endif
}

std::string packet(std::string armor) {
    if (armor.size() > 512) throw Error::Signature;
    std::erase(armor, '\r');
    std::string_view view = armor;
    constexpr std::string_view begin = "-----BEGIN PGP SIGNATURE-----\n\n", end = "\n-----END PGP SIGNATURE-----";
    if (view.ends_with('\n')) view.remove_suffix(1);
    if (!view.starts_with(begin) || !view.ends_with(end) || view.size() < begin.size() + end.size() + 6)
        throw Error::Signature;
    view.remove_prefix(begin.size());
    view.remove_suffix(end.size());
    if (!view.substr(view.size() - 6).starts_with("\n=")) throw Error::Signature;
    auto crc = decode(view.substr(view.size() - 4));
    std::string body(view.substr(0, view.size() - 6));
    std::erase(body, '\n');
    auto bytes = decode(body);
    unsigned value = 0xb704ce;
    for (uint8_t byte : bytes) {
        value ^= unsigned(byte) << 16;
        for (int i = 0; i < 8; ++i)
            value = (value << 1) ^ ((value & 0x800000) ? 0x1864cfb : 0);
    }
    if (crc.size() != 3 || uint8_t(crc[0]) != value >> 16 || uint8_t(crc[1]) != uint8_t(value >> 8) ||
        uint8_t(crc[2]) != uint8_t(value)) throw Error::Signature;
    return bytes;
}

using Digest = std::array<uint8_t, SHA256_DIGEST_SIZE>;

Digest hash(std::string_view content, std::string_view suffix = {}) {
    sha256_ctx ctx;
    sha256_init(&ctx);
    for (auto part : {content, suffix})
        if (!part.empty()) sha256_update(&ctx, part.size(), reinterpret_cast<const uint8_t*>(part.data()));
    Digest digest;
#if NETTLE_VERSION_MAJOR >= 4
    sha256_digest(&ctx, digest.data());
#else
    sha256_digest(&ctx, digest.size(), digest.data());
#endif
    return digest;
}

// RFC 9580 §5.2.3.3 and §5.2.4. A different signing profile needs a reviewed client update.
void authenticate(const std::string& sums, const std::string& armor) {
    const auto raw = packet(armor);
    const auto p = reinterpret_cast<const uint8_t*>(raw.data());
    constexpr uint8_t header[]{4, 0, 22, 8, 0, 29, 22, 33, 4}; // Ed25519Legacy, SHA256, issuer fingerprint.
    constexpr uint8_t issuer[]{0, 10, 9, 16};
    if (raw.size() < 57 || raw.size() > 119 || p[0] != 0x88 || p[1] != raw.size() - 2 ||
        !std::equal(std::begin(header), std::end(header), p + 2) ||
        !std::equal(std::begin(fingerprint), std::end(fingerprint), p + 11) ||
        p[31] != 5 || p[32] != 2 || !std::equal(std::begin(issuer), std::end(issuer), p + 37) ||
        !std::equal(fingerprint + 12, fingerprint + 20, p + 41)) throw Error::Signature;
    uint32_t timestamp = 0;
    for (unsigned i = 33; i < 37; ++i) timestamp = timestamp * 256 + p[i];
    if (timestamp < created || timestamp >= expires) throw Error::Signature;
    auto digest = hash(sums, raw.substr(2, 35) + std::string("\x04\xff\0\0\0\x23", 6));
    if (digest[0] != p[49] || digest[1] != p[50]) throw Error::Signature;

    std::array<uint8_t, 64> signature{};
    size_t offset = 51;
    for (unsigned end : {32, 64}) {
        if (offset + 2 > raw.size()) throw Error::Signature;
        unsigned bits = p[offset] * 256 + p[offset + 1];
        offset += 2;
        unsigned n = (bits + 7) / 8;
        if (!bits || bits > 256 || offset + n > raw.size() || !p[offset] ||
            std::bit_width(p[offset]) + 8 * (n - 1) != bits) throw Error::Signature;
        std::copy_n(p + offset, n, signature.data() + end - n);
        offset += n;
    }
    if (offset != raw.size() || !ed25519_sha512_verify(publicKey, digest.size(), digest.data(), signature.data()))
        throw Error::Signature;
}
} // namespace

#ifdef __linux__
bool currentReleaseKey() {
    const auto now = std::time(nullptr);
    return now >= created && now < expires;
}

std::string linuxDigest(std::wstring_view version, const std::string& sums, const std::string& signature, bool appImage) {
    if (sums.empty() || sums.size() > 4096) throw Error::Signature;
    authenticate(sums, signature);
    if (!parseVersion(version)) throw Error::Version;
    auto stem = "CorgiDesk-v" + std::string(version.begin(), version.end()) + "-linux-x86_64.";
    std::string_view rest = sums;
    std::string expected;
    for (const auto& name : {stem + "deb", stem + "AppImage", std::string("SHA256SUMS.txt")}) {
        auto n = rest.find('\n');
        if (n == rest.npos) throw Error::Version;
        auto line = rest.substr(0, n);
        rest.remove_prefix(n + 1);
        if (line.ends_with('\r')) line.remove_suffix(1);
        if (line.size() < 66 || line.substr(64) != "  " + name ||
            line.substr(0, 64).find_first_not_of("0123456789abcdef") != line.npos) throw Error::Version;
        if (name == stem + (appImage ? "AppImage" : "deb")) expected = line.substr(0, 64);
    }
    if (!rest.empty()) throw Error::Version;
    return expected;
}
#else
std::string verifyManifest(std::wstring_view version, const std::string& sums, const std::string& signature) {
    if (sums.empty() || sums.size() > 4096) throw Error::Signature;
    authenticate(sums, signature);
    // CorgiDesk.exe itself has no version in the filename. Bind it to all three signed archive names.
    auto stem = "CorgiDesk-v" + std::string(version.begin(), version.end());
    std::string_view rest = sums;
    for (const auto& name : {std::string("CorgiDesk.exe"), stem + "-windows-x64.zip", stem + "-source.zip",
                             stem + "-repository.zip"}) {
        auto n = rest.find('\n');
        if (n == rest.npos) throw Error::Version;
        auto line = rest.substr(0, n);
        rest.remove_prefix(n + 1);
        if (line.ends_with('\r')) line.remove_suffix(1);
        if (line.size() < 66 || line.substr(64) != "  " + name ||
            line.substr(0, 64).find_first_not_of("0123456789abcdef") != line.npos) throw Error::Version;
    }
    if (!rest.empty()) throw Error::Version;
    return sums.substr(0, 64);
}

void verify(const Payload& package, std::wstring_view current) {
    if (!newer(package.version, current)) throw Error::Version;
    auto expected = verifyManifest(package.version, package.sums, package.signature);
    constexpr char hex[] = "0123456789abcdef";
    std::string actual;
    for (uint8_t byte : hash(package.image)) {
        actual += hex[byte >> 4];
        actual += hex[byte & 15];
    }
    if (actual != expected) throw Error::Checksum;
    const auto now = std::time(nullptr);
    if (now < created || now >= expires) throw Error::Signature;
}

#endif
} // namespace fit::update
