#include "apple_channel.hpp"
#include "apple_policy.hpp"
#include "platform.hpp"
#include "session.hpp"

#include <nettle/bignum.h>
#include <nettle/cbc.h>
#include <nettle/md5.h>
#include <nettle/memops.h>
#include <nettle/sha1.h>
#include <nettle/version.h>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <sys/random.h>
#include <cerrno>
#endif
#include <algorithm>

namespace fit::apple {
namespace {

template<size_t N>
struct Secret : std::array<uint8_t, N> {
    ~Secret() { eraseBytes(this->data(), N); }
};

struct Integer {
    mpz_t n;
    Integer() { mpz_init(n); }
    Integer(const Integer&) = delete;
    Integer& operator=(const Integer&) = delete;
    ~Integer() {
        auto count = mpz_size(n);
        if (count) {
            auto limbs = mpz_limbs_modify(n, count);
            eraseBytes(limbs, count * sizeof(mp_limb_t));
            mpz_limbs_finish(n, 0);
        }
        mpz_clear(n);
    }
};

void randomBytes(uint8_t* data, uint32_t length) {
#ifdef _WIN32
    if (BCryptGenRandom(nullptr, data, length, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        throw std::runtime_error("Mac login random source unavailable");
#else
    while (length) {
        auto n = getrandom(data, length, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) throw std::runtime_error("Mac login random source unavailable");
        data += n;
        length -= n;
    }
#endif
}

// Apple's wire format specifies a chained CBC stream per direction with
// an independent sequence number. This does not authenticate the peer.
struct Cipher {
    aes128_ctx aes;
    uint8_t iv[16];
    uint32_t sequence{};

    explicit Cipher(const uint8_t* material) { std::copy_n(material + 16, 16, iv); }
    ~Cipher() { eraseBytes(this, sizeof(*this)); }

    void digest(uint8_t* hash, const uint8_t* data, size_t size) {
        uint8_t number[]{uint8_t(sequence >> 24), uint8_t(sequence >> 16),
                         uint8_t(sequence >> 8), uint8_t(sequence)};
        sha1_ctx context;
        sha1_init(&context);
        sha1_update(&context, 4, number);
        sha1_update(&context, size, data);
#if NETTLE_VERSION_MAJOR >= 4
        sha1_digest(&context, hash);
#else
        sha1_digest(&context, SHA1_DIGEST_SIZE, hash);
#endif
        ++sequence;
    }
};

} // namespace

struct Channel::Traffic {
    explicit Traffic(const uint8_t* material) : incoming(material), outgoing(material) {
        aes128_set_decrypt_key(&incoming.aes, material);
        aes128_set_encrypt_key(&outgoing.aes, material);
    }
    Cipher incoming, outgoing;
    Secret<65520> block;
};

Channel::Channel() = default;

RecordProgress Channel::recordProgress() const {
    if (!receiving.firstBytes || wireIn.size() < receiving.firstBytes + 4096) return {};
    const auto length = wireIn.peekU16();
    if (length < 32 * 1024) return {};
    const auto elapsed = std::chrono::steady_clock::now() - receiving.firstRead;
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(elapsed);
    return {length, wireIn.size(), receiving.firstBytes, uint64_t(us.count())};
}

bool Channel::decryptRecord() {
    if (!traffic || !wireIn.hasData(2)) return false;
    size_t n = wireIn.peekU16();
    if (!receiving.started) {
        receiving.started = ticks();
        if (!wireIn.hasData(n + 2)) {
            receiving.firstRead = std::chrono::steady_clock::now();
            receiving.firstBytes = wireIn.size();
        }
    }
    if (n < 32 || n % 16) throw Failure::Protocol;
    if (!wireIn.hasData(n + 2)) return false;
    auto& cipher = traffic->incoming;
    auto block = traffic->block.data();
    cbc_decrypt(&cipher.aes, reinterpret_cast<nettle_cipher_func*>(aes128_decrypt),
                16, cipher.iv, n, block, wireIn.peek(n, 2));
    wireIn.skip(n + 2);
    uint8_t expected[SHA1_DIGEST_SIZE];
    cipher.digest(expected, block, n - 20);
    size_t body = (block[0] << 8) | block[1];
    if (!memeql_sec(expected, block + n - 20, 20) ||
        body + 22 > n || n - body - 22 >= 16)
        throw Failure::Protocol;

    // Include the time spent waiting for the rest of a fragmented record.
    receipt = receiving;
    receipt.position = plainIn.pos() + plainIn.size();
    receiving = {};
    plainIn.writeBytes(block + 2, body);
    return true;
}

void Channel::encryptPending() {
    if (plainOut.size() >= Buffer::bulkThreshold)
        wireOut.prepareBulk(wireOut.size() + plainOut.size());
    while (plainOut.size()) {
        auto& cipher = traffic->outgoing;
        auto block = traffic->block.data();
        size_t body = std::min<size_t>(plainOut.size(), 65498);
        size_t n = (body + 22 + 15) & ~size_t(15);
        block[0] = uint8_t(body >> 8);
        block[1] = uint8_t(body);
        plainOut.readBytes(block + 2, body);
        std::fill(block + body + 2, block + n - 20, 0);
        cipher.digest(block + n - 20, block, n - 20);
#if defined(__linux__) && !defined(cbc_aes128_encrypt)
        // Ubuntu 22.04 ships Nettle 3.7 with the generic CBC entry point.
        cbc_encrypt(&cipher.aes, reinterpret_cast<nettle_cipher_func*>(aes128_encrypt),
                    AES_BLOCK_SIZE, cipher.iv, n, block, block);
#else
        cbc_aes128_encrypt(&cipher.aes, cipher.iv, n, block, block);
#endif
        wireOut.writeU16(n);
        wireOut.writeBytes(block, n);
    }
}

Channel::~Channel() {
    eraseBytes(wrap.data(), wrap.size());
    eraseBytes(&events, sizeof(events));
}

bool Channel::login(std::string_view name, std::string_view password) {
    if (!wireIn.hasData(4)) return false;
    auto generator = wireIn.peekU16(), width = wireIn.peekU16(2);
    if (generator < 2 || width < 128 || width > 1024) throw Failure::Protocol;
    if (!wireIn.hasData(4 + 2 * width)) return false;
    wireIn.skip(4);
    if (name.empty() || password.empty() || name.size() >= 64 || password.size() >= 64)
        throw Failure::Auth;

    Integer modulus, peer, exponent, base, shared, publicValue;
    auto group = wireIn.peek(2 * width);
    nettle_mpz_set_str_256_u(modulus.n, width, group);
    nettle_mpz_set_str_256_u(peer.n, width, group + width);
    wireIn.skip(2 * width);
    if (!mpz_odd_p(modulus.n) || mpz_sizeinbase(modulus.n, 2) < 1024 ||
        mpz_cmp_ui(peer.n, 1) <= 0) throw Failure::Protocol;
    mpz_sub_ui(base.n, modulus.n, 1);
    if (mpz_cmp(peer.n, base.n) >= 0) throw Failure::Protocol;

    Secret<1024> bytes;
    randomBytes(bytes.data(), width);
    bytes[0] |= 0x80;
    nettle_mpz_set_str_256_u(exponent.n, width, bytes.data());
    mpz_set_ui(base.n, generator);
    mpz_powm_sec(publicValue.n, base.n, exponent.n, modulus.n);
    mpz_powm_sec(shared.n, peer.n, exponent.n, modulus.n);
    if (mpz_cmp_ui(shared.n, 1) <= 0) throw Failure::Protocol;
    nettle_mpz_get_str_256(width, bytes.data(), shared.n);

    md5_ctx digest;
    md5_init(&digest);
    md5_update(&digest, width, bytes.data());
    static_assert(std::tuple_size_v<decltype(wrap)> == MD5_DIGEST_SIZE);
#if NETTLE_VERSION_MAJOR >= 4
    md5_digest(&digest, wrap.data());
#else
    md5_digest(&digest, wrap.size(), wrap.data());
#endif
    eraseBytes(&digest, sizeof(digest));
    Secret<128> account;
    randomBytes(account.data(), account.size());
    std::copy(name.begin(), name.end(), account.begin());
    account[name.size()] = 0;
    std::copy(password.begin(), password.end(), account.begin() + 64);
    account[64 + password.size()] = 0;
    aes128_ctx aes;
    aes128_set_encrypt_key(&aes, wrap.data());
    aes128_encrypt(&aes, account.size(), account.data(), account.data());
    eraseBytes(&aes, sizeof(aes));
    nettle_mpz_get_str_256(width, bytes.data(), publicValue.n);
    wireOut.writeBytes(account.data(), account.size());
    wireOut.writeBytes(bytes.data(), width);
    return true;
}

void Channel::request() {
    // SetEncryption method 1, then enable encryption in the reverse direction.
    for (auto word : {0x12000001u, 0x00010001u, 1u, 0x12000002u, 0x00010000u})
        wireOut.writeU32(word);
}

bool Channel::open() {
    if (!wireIn.hasData(1)) return false;
    if (*wireIn.peek(1) != 0) throw Failure::Protocol;
    if (!wireIn.hasData(52)) return false;
    if (wireIn.readU32() != 1 || wireIn.readU32() != 0 || wireIn.readU32() != 0 || wireIn.readU32() != 1103)
        throw Failure::Protocol;
    wireIn.skip(4); // key generation
    Secret<32> material;
    aes128_ctx aes;
    aes128_set_decrypt_key(&aes, wrap.data());
    aes128_decrypt(&aes, 32, material.data(), wireIn.peek(32));
    wireIn.skip(32);
    eraseBytes(&aes, sizeof(aes));
    eraseBytes(wrap.data(), wrap.size());
    traffic = std::make_unique<Traffic>(material.data());
    aes128_set_encrypt_key(&events, material.data());
    return true;
}

void Channel::click(int mask, int x, int y, unsigned clicks) {
    // The count accompanies both down and up. A timestamp of all ones
    // asks the Mac to use its own clock.
    uint8_t block[16]{0, 0, 0, 0, 0, 0, 255, 255, 255, 255, 255, uint8_t(mask),
                      uint8_t(x >> 8), uint8_t(x), uint8_t(y >> 8), uint8_t(y)};
    aes128_encrypt(&events, sizeof(block), block, block);
    plainOut.writeU8(16);
    plainOut.writeU8(clicks ? 1 | (std::min(clicks, 7u) << 1) : 0);
    plainOut.writeBytes(block, sizeof(block));
}

} // namespace fit::apple
