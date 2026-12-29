#pragma once
#ifdef _WIN32
#include <winsock2.h>
#endif
#include "session.hpp"

namespace fit::apple {
#ifdef _WIN32
using MediaSocket = SOCKET;
using MediaEvent = HANDLE;
#else
using MediaSocket = int;
using MediaEvent = int;
#endif

// One virtual display, one screen-video track and one system-audio track.
class Media {
public:
    Media(fit::Session&, MediaSocket tcp, Profile, bool preferHardwareDecode);
    ~Media();
    std::string display() const;
    std::string layout(DisplayMode mode);
    std::string reply(std::string_view body);
    bool active() const;
    bool poll();
    uint32_t reorderTimeout(uint32_t limit) const;
    MediaEvent event(bool video) const;
    void refresh();
    uint64_t bytes() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace fit::apple
