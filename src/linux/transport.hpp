#pragma once

#include "session.hpp"
#include "apple_wire.hpp"
#include <gio/gio.h>

namespace fit {

struct SocketAddresses {
    std::string local, peer, device, hardware;
    std::string passwordRoute() const;
};

class Transport {
public:
    Transport() = default;
    ~Transport();
    Transport(const Transport&) = delete;
    Transport& operator=(const Transport&) = delete;

    void open(const Endpoint& endpoint, int cancel);
    std::unique_ptr<SocketAddresses> addresses() const;
    int descriptor() const { return fd; }
    void wait(int input, uint32_t timeout, int audio = -1, int video = -1);
    uint64_t roundTripUs() const;
    bool receive(apple::Buffer& input);
    void sendPending(apple::Buffer& output);

private:
    GSocketConnection* connection{};
    int fd = -1;
    bool blocked{};
};

} // namespace fit
