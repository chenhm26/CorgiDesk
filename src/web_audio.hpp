#pragma once
#include <array>
#include <functional>
#include <string_view>

namespace fit::apple::media {

// All calls and callbacks run on the audio thread's COM apartment.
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
    bool send(std::string_view packet);
private:
    struct Impl;
    Impl* impl;
};

} // namespace fit::apple::media
