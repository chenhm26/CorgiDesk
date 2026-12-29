#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>

namespace fit::apple::media {

// Create, use and release each WebView on the same STA.
using Pcm = std::array<short, 960>;
class WebAudio {
public:
    using Sink = std::function<void(const Pcm&)>;
    explicit WebAudio(Sink sink);
    WebAudio(const WebAudio&) = delete;
    WebAudio& operator=(const WebAudio&) = delete;
    ~WebAudio();
    bool ready() const;
    bool failed() const;
    // Consume a single bad-packet notification. The page can accept the next unit.
    bool takeRejection();
    bool send(std::string_view packet);
private:
    struct Impl;
    Impl* impl;
};

// One blank controller on the viewer STA keeps the browser process available
// between sessions. Decoders and their callbacks stay on separate audio STAs.
class AudioStandby {
public:
    static constexpr uint64_t idleMs = 15000;
    ~AudioStandby();
    void touch(uint64_t now);
    void expire(uint64_t now);
    bool ready() const { return blank && blank->ready() && !blank->failed(); }
private:
    std::optional<WebAudio> blank;
    uintptr_t timer{};
    uint64_t deadline{};
};

} // namespace fit::apple::media
