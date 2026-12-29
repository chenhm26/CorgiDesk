#pragma once
#include "session.hpp"
#ifdef _WIN32
#include "web_audio.hpp"
#include <cstdint>
#include <windows.h>
#include <mmsystem.h>
#endif

namespace fit::apple::media {

#ifdef _WIN32
// Setting up a new WebView2 profile can take longer than decoding a packet.
constexpr bool audioTimedOut(uint64_t elapsedMs, bool ready, bool inFlight) {
    if (!ready) return elapsedMs >= 30000;
    return inFlight && elapsedMs >= 8000;
}

enum class PlaybackWrite { Submitted, Full, Failed };

struct PlaybackBuffer {
    WAVEHDR header{};
    Pcm pcm{};

    bool fill(const Pcm& samples) {
        if (header.dwFlags & WHDR_INQUEUE) return false;
        pcm = samples;
        if (!(header.dwFlags & WHDR_PREPARED)) {
            // A reset can leave WHDR_DONE behind. Prepare needs fresh flags.
            header = {};
            header.lpData = reinterpret_cast<char*>(pcm.data());
            header.dwBufferLength = sizeof(pcm);
        }
        return true;
    }
};

// Keep decoding while output is unavailable so retries use the current
// packet. A 100 ms queue can fill briefly without indicating device loss.
class PlaybackRetry {
    uint64_t next{}, fullUntil{};
public:
    template<class Write>
    bool play(uint64_t now, Write write) {
        if (now < next) return false;
        const auto result = write();
        if (result == PlaybackWrite::Full) {
            if (!fullUntil) fullUntil = now + 1000;
            if (now < fullUntil) return true;
        }
        fullUntil = 0;
        if (result == PlaybackWrite::Submitted) return true;
        next = now + 1000;
        return false;
    }
};

#endif

class RemoteAudio {
public:
    explicit RemoteAudio(Session&);
    ~RemoteAudio();
    void push(std::string_view packet);
    void setMuted(bool muted);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace fit::apple::media
