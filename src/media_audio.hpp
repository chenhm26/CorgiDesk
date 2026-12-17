#pragma once
#include "session.hpp"

namespace fit::apple::media {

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
