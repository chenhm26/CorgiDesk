#pragma once

#include "session.hpp"
#include "apple_wire.hpp"
#include <gio/gio.h>

namespace fit {

class Transport {
public:
    Transport() = default;
    ~Transport();
    Transport(const Transport&) = delete;
    Transport& operator=(const Transport&) = delete;

    void open(const Endpoint& endpoint, int cancel);
    void wait(int input, uint32_t timeout);
    uint64_t roundTripUs() const;
    bool receive(apple::Buffer& input);
    void sendPending(apple::Buffer& output);

private:
    GSocketConnection* connection{};
    int fd = -1;
    bool blocked{};
};

} // namespace fit
