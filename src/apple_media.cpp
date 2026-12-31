#ifdef _WIN32
#include "transport.hpp"
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#include <cerrno>
#endif
#include "platform.hpp"
#include "apple_media.hpp"
#include "media_audio.hpp"
#include "media_video.hpp"
#include "media_rtp.hpp"
#include <cmath>
#include <chrono>

namespace fit::apple {
using namespace media;
namespace {
struct Track {
#ifdef _WIN32
    Event event;
    MediaSocket socketHandle = INVALID_SOCKET;
#else
    MediaSocket socketHandle = -1;
#endif
    Keys keys;
    SecureRtp crypto{keys};
    uint64_t last{}, bytes{};
    std::string buffer;

    ~Track() {
#ifdef _WIN32
        if (socketHandle != INVALID_SOCKET) closesocket(socketHandle);
#else
        if (socketHandle >= 0) close(socketHandle);
#endif
    }

    void open(MediaSocket tcp, uint16_t port) {
        sockaddr_storage local{}, peer{};
#ifdef _WIN32
        int n = sizeof(peer), len = sizeof(local);
#else
        socklen_t n = sizeof(peer), len = sizeof(local);
#endif
        if (port < 1024 || getpeername(tcp, reinterpret_cast<sockaddr*>(&peer), &n) ||
            getsockname(tcp, reinterpret_cast<sockaddr*>(&local), &len)) throw Failure::Media;
        // Bind the same port the Mac announced, on the TCP connection's local interface.
        for (auto addr : {&local, &peer}) {
            if (addr->ss_family == AF_INET)
                reinterpret_cast<sockaddr_in*>(addr)->sin_port = htons(port);
            else if (addr->ss_family == AF_INET6)
                reinterpret_cast<sockaddr_in6*>(addr)->sin6_port = htons(port);
            else throw Failure::Media;
        }
#ifdef _WIN32
        socketHandle = socket(peer.ss_family, SOCK_DGRAM, IPPROTO_UDP);
        if (socketHandle == INVALID_SOCKET) throw Failure::Media;
#else
        socketHandle = socket(peer.ss_family, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, IPPROTO_UDP);
        if (socketHandle < 0) throw Failure::Media;
#endif
        int capacity = 4 * 1024 * 1024;
        if (setsockopt(socketHandle, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<char*>(&capacity), sizeof(capacity)) ||
            bind(socketHandle, reinterpret_cast<sockaddr*>(&local), len) ||
            connect(socketHandle, reinterpret_cast<sockaddr*>(&peer), n)) throw Failure::Media;
#ifdef _WIN32
        if (WSAEventSelect(socketHandle, event.handle, FD_READ)) throw Failure::Media;
#endif
        last = ticks();
        buffer.reserve(65536);
    }

    void report(const std::string& clear) {
        auto packet = crypto.protect(clear);
#ifndef _WIN32
        if (send(socketHandle, packet.data(), packet.size(), MSG_NOSIGNAL) < 0 &&
            errno != EAGAIN && errno != EINTR && errno != ECONNREFUSED) throw Failure::Media;
#else
        if (send(socketHandle, packet.data(), int(packet.size()), 0) == SOCKET_ERROR &&
            WSAGetLastError() != WSAEWOULDBLOCK) throw Failure::Media;
#endif
    }

    void receiverReport() { report(be32(0x80c90001) + be32(keys.ssrc)); }

    void renew() {
        // A new offer starts new streams on the existing negotiated ports.
        keys = Keys{};
        crypto = SecureRtp(keys);
        last = ticks();
    }

    template<class F>
    void drain(F onPacket, VideoOrder* order = nullptr) {
#ifdef _WIN32
        WSANETWORKEVENTS events{};
        if (WSAEnumNetworkEvents(socketHandle, event.handle, &events)) throw Failure::Media;
#endif
        // Give the control connection a turn even during a burst of video packets.
        for (int i = 0; i < 128; ++i) {
            if (order) {
                if (auto held = order->take()) {
                    Packet packet;
                    if (crypto.receive(*held, packet)) onPacket(packet);
                    continue;
                }
            }
            buffer.resize(65536);
            int n = recv(socketHandle, buffer.data(), int(buffer.size()), 0);
#ifdef _WIN32
            if (n == SOCKET_ERROR) {
                int error = WSAGetLastError();
                if (error == WSAEWOULDBLOCK || error == WSAECONNRESET) return;
                throw Failure::Media;
            }
#else
            if (n < 0) {
                if (errno == EAGAIN || errno == EINTR || errno == ECONNREFUSED) return;
                throw Failure::Media;
            }
#endif
            bytes += n;
            buffer.resize(n);
            Packet packet;
            if (!crypto.receive(buffer, packet, order)) continue;
            last = ticks();
            if (!packet.data.empty()) onPacket(packet);
        }
#ifdef _WIN32
        SetEvent(event.handle);
#endif
    }
};

// Relative queuing delay from the Mac's 24 kHz video clock. RCTL fields
// follow AVConference's 50 ms receiver reports (zDesk, MIT).
struct Rate {
    uint32_t source{}, time{}, count{};
    uint64_t start{}, at{}, ticks{};
    double recent{}, floor{};

    void update(const Packet& p, uint64_t now) {
        if (source != p.source) {
            *this = {};
            source = p.source;
        }
        if (!count) start = now;
        if (count && int32_t(p.time - time) > 0) {
            ticks += uint32_t(p.time - time);
            double lag = (now - start) / 1000.0 - ticks / 24000.0;
            if (std::abs(lag - recent) > 30) {
                start = now;
                recent = floor = 0;
                ticks = 0;
            } else {
                recent += (lag - recent) * 0.1;
                floor = std::min(recent, floor + (lag - floor) * 0.0001);
            }
        }
        ++count;
        time = p.time;
        at = now;
    }

    std::string report(uint32_t viewer, uint64_t now) const {
        return be32(0x80cc0007) + be32(viewer) + "RCTL" + be32(0x85000004) +
               be16(time >> 8) + be32(0) + be16(std::min<uint64_t>(65535, now - at)) +
               be16((now - start) * 1024 / 1000) + be16(std::min(65535., (recent - floor) * 8192)) +
               be16(count & 4095) + be16(60000);
    }
};
} // namespace

struct Media::Impl {
    fit::Session& owner;
    MediaSocket tcp;
    Point target, size{}, logical{};
    std::unique_ptr<Track> audio, video;
    VideoOrder order;
    VideoUnits units;
    VideoDecoder pictures;
    std::unique_ptr<RemoteAudio> sound;
    Rate rate;
    uint64_t started = ticks(), lastReport{}, lastRate{}, lastPli{}, previousBytes{};
    bool accepted{}, wantKey{}, first{};

    Impl(fit::Session& session, MediaSocket descriptor, Profile profile, bool preferHardwareDecode)
        : owner(session), tcp(descriptor), target(virtualPreset(profile)),
          pictures(preferHardwareDecode, session.virtualRefreshHz()) {}

    void start(uint16_t a, uint16_t v) {
        if (a == v) throw Failure::Media;
        if (video) previousBytes += video->bytes + audio->bytes;
        video.reset();
        audio.reset();
        video = std::make_unique<Track>();
        audio = std::make_unique<Track>();
        audio->open(tcp, a);
        video->open(tcp, v);
        units = {};
        pictures.reset();
        sound.reset();
        owner.soundError = false;
        owner.audioOutput = AudioState::Waiting;
        owner.audioFrames = 0;
        resetStreams();
    }

    void resetStreams() {
        rate = {};
        order = {};
        owner.reorderWaitMs = order.waitMs();
        owner.mediaActive = accepted = first = false;
        started = ticks();
        lastReport = lastRate = lastPli = 0;
        wantKey = false;
        owner.waitingSince = 0;
    }

    std::string offer() const {
        auto extent = size.x ? size : target;
        return configuration(extent.x, extent.y, audio->keys, video->keys, pictures.supportsHevc());
    }

    void tick(uint64_t now) {
        if (!first && now - started > 12000) {
            // Count raw datagrams, even if they could not be decoded.
            if (accepted && size.x && !previousBytes)
                throw audio->bytes || video->bytes ? Failure::MediaNoPicture : Failure::MediaNoUdp;
            throw Failure::Media;
        }
        if (!video) return;
        if (now - lastReport >= 1000 || !lastReport) {
            audio->receiverReport();
            video->receiverReport();
            lastReport = now;
        }
        if (now - video->last > 48000) throw Failure::Media;
        if (now - audio->last > 12000) owner.soundError = true;
        if (sound) sound->setMuted(owner.silent());
        if (rate.count && now - lastRate >= 50) {
            video->report(rate.report(video->keys.ssrc, now));
            lastRate = now;
        }
        if (wantKey && rate.source && now - lastPli >= 500) {
            video->report(be32(0x81ce0002) + be32(video->keys.ssrc) + be32(rate.source));
            lastPli = now;
            ++owner.keyRequests;
        }
    }

    bool poll() {
        tick(ticks());
        if (!video || !accepted || !size.x) return false;
        bool wake = false;
        audio->drain([&](const Packet& p) {
            if (p.type != 101) return;
            if (!sound) sound = std::make_unique<RemoteAudio>(owner);
            sound->push(p.data);
        });
        video->drain([&](const Packet& p) {
            if (p.type != 100 && p.type != 123) return;
            if (p.type == 100 && !pictures.supportsHevc()) throw Failure::Media;
            if (rate.source && rate.source != p.source) {
                pictures.reset();
                units = {};
                wantKey = true;
            }
            auto missing = order.missing, recovered = order.recovered;
            order.delivered(p);
            if (owner.reorderWaitMs != order.waitMs()) owner.reorderWaitMs = order.waitMs();
            ++owner.videoReceived;
            if (order.missing != missing) owner.videoMissing += order.missing - missing;
            if (order.recovered != recovered) ++owner.videoRecovered;
            rate.update(p, ticks());
            auto unit = units.push(p);
            if (units.lost) wantKey = true;
            if (wantKey && !owner.waitingSince) owner.waitingSince = ticks();
            if (unit.empty()) return;
            ++owner.videoUnits;
            // A decoder can conceal missing references and still return a
            // frame. Never acknowledge it or cancel the pending PLI.
            if (wantKey && !units.keyframe) return;
            if (wantKey) pictures.reset();
            auto start = std::chrono::steady_clock::now();
            auto result = pictures.submit(p.type, unit, units.keyframe, size, owner.frames);
            auto elapsed = std::chrono::steady_clock::now() - start;
            wantKey = result == VideoResult::NeedKeyframe;
            if (wantKey && !owner.waitingSince) owner.waitingSince = ticks();
            if (wantKey || result == VideoResult::Buffered) return;
            if (auto since = owner.waitingSince.exchange(0)) owner.recoveryMs = ticks() - since;
            owner.decodeUs = std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count();
            wake |= result == VideoResult::PublishedAndWake;
            if (p.type == 100)
                video->report(be32(0x80cc0003) + be32(video->keys.ssrc) + be32(5) + be32(p.time));
            first = true;
            owner.hardwareDecode = pictures.hardwareActive();
            owner.encoding = p.type;
            owner.mediaActive = true;
            owner.framePublished();
        }, &order);
        return wake;
    }
};

Media::Media(fit::Session& owner, MediaSocket tcp, Profile profile, bool preferHardwareDecode)
    : impl(std::make_unique<Impl>(owner, tcp, profile, preferHardwareDecode)) {}
Media::~Media() = default;

std::string Media::display() const {
    return media::display({impl->target, impl->target}, impl->owner.virtualRefreshHz(), true);
}

std::string Media::layout(DisplayMode mode) {
    Point size = mode.pixels;
    if (size.x < 1 || size.y < 1 || size.x > 4096 || size.y > 4096 ||
        int64_t(size.x) * size.y > 4096 * 2304) throw Failure::Media;
    if (impl->size == size && impl->logical == mode.logical) return {};
    const bool running = impl->size.x && impl->accepted;
    impl->size = size;
    impl->logical = mode.logical;
    impl->owner.mediaActive = impl->first = false;
    impl->started = ticks();
    impl->units = {};
    impl->pictures.reset();
    if (!running) return {};
    impl->audio->renew();
    impl->video->renew();
    impl->resetStreams();
    return impl->offer();
}

std::string Media::reply(std::string_view body) {
    if (body.size() < 8) throw Failure::Media;
    switch (u16(body, 0)) {
    case 1: {
        if (body.size() < 36 || !(u32(body, 10) & u32(body, 16) & 1) || (u32(body, 22) & 1))
            throw Failure::Media;
        impl->start(u16(body, 8), u16(body, 14));
        return impl->offer();
    }
    case 2:
        if (!impl->video || body.size() < 18 || u16(body, 12) || !u16(body, 8) || !u16(body, 10) ||
            18u + u16(body, 8) + u16(body, 10) != body.size()) throw Failure::Media;
        impl->accepted = true;
        return {};
    default: throw Failure::Media;
    }
}

bool Media::active() const { return impl->first; }
bool Media::poll() { return impl->poll(); }
uint32_t Media::reorderTimeout(uint32_t limit) const { return impl->order.timeoutMs(limit); }
void Media::refresh() { impl->wantKey = true; }
uint64_t Media::bytes() const {
    return impl->previousBytes + (impl->video ? impl->video->bytes + impl->audio->bytes : 0);
}
MediaEvent Media::event(bool video) const {
#ifndef _WIN32
    if (!impl->accepted || !impl->size.x) return -1;
    return (video ? impl->video : impl->audio)->socketHandle;
#else
    if (!impl->accepted || !impl->size.x) return nullptr;
    return (video ? impl->video : impl->audio)->event.handle;
#endif
}
} // namespace fit::apple
