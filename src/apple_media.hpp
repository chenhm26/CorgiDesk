#pragma once
#include <winsock2.h>
#include "session.hpp"

namespace fit::apple {

// One virtual display, one screen-video track and one system-audio track.
class Media {
public:
    Media(fit::Session&, SOCKET tcp, Profile);
    ~Media();
    std::string display() const;
    std::string layout(DisplayMode mode);
    std::string reply(std::string_view body);
    bool active() const;
    bool poll();
    HANDLE event(bool video) const;
    void refresh();
    uint64_t bytes() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace fit::apple
