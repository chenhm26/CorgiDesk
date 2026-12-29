#pragma once

#include <winsock2.h>
#include <ws2tcpip.h>

#include "session.hpp"
#include "apple_wire.hpp"

namespace fit {

void ensureWinsock();

class Event {
public:
    Event();
    ~Event() { CloseHandle(handle); }
    Event(const Event&) = delete;
    Event& operator=(const Event&) = delete;
    HANDLE handle{};
};

struct SocketAddresses {
    SOCKADDR_INET local{}, peer{};
};

class Transport {
public:
    Transport();
    ~Transport();
    Transport(const Transport&) = delete;
    Transport& operator=(const Transport&) = delete;

    void open(const Endpoint& endpoint, HANDLE cancel, const std::function<void()>& resolved);
    void wait(HANDLE input, DWORD timeout, HANDLE sound = nullptr, HANDLE video = nullptr);
    std::unique_ptr<SocketAddresses> addresses() const;
    uint64_t roundTripUs() const;
    SOCKET descriptor() const { return socketHandle; }
    bool receive(apple::Buffer& input);
    void sendPending(apple::Buffer& output);

private:
    Event network;
    SOCKET socketHandle = INVALID_SOCKET;
};

} // namespace fit
