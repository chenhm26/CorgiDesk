#pragma once
#include "session.hpp"
#include <cstdint>

namespace fit::apple::media {

// Setting up a new WebView2 profile can take longer than decoding a packet.
constexpr bool audioTimedOut(uint64_t elapsedMs, bool ready, bool inFlight) {
    if (!ready) return elapsedMs >= 30000;
    return inFlight && elapsedMs >= 8000;
}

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
