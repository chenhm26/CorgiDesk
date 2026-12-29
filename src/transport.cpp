#include "transport.hpp"
#include <mstcpip.h>

#include <algorithm>
#include <memory>

// Some MinGW-w64 headers omit the declarations, while ws2_32 exports both.
extern "C" WINSOCK_API_LINKAGE int WSAAPI GetAddrInfoExCancel(LPHANDLE);
extern "C" WINSOCK_API_LINKAGE int WSAAPI GetAddrInfoExOverlappedResult(LPOVERLAPPED);

namespace fit {

Wake::Wake() : handle(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {
    if (!handle) throw std::runtime_error("Cannot create input event");
}

Wake::~Wake() { CloseHandle(handle); }
void Wake::signal() const { SetEvent(handle); }
bool Wake::take() const { return WaitForSingleObject(handle, 0) == WAIT_OBJECT_0; }

Event::Event() : handle(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {
    if (!handle) throw std::runtime_error("Cannot create network event");
}

uint64_t Transport::roundTripUs() const {
    DWORD version = 0, bytes = 0;
    TCP_INFO_v0 info{};
    if (WSAIoctl(socketHandle, SIO_TCP_INFO, &version, sizeof(version), &info, sizeof(info),
                 &bytes, nullptr, nullptr) || bytes < sizeof(info)) return 0;
    return info.RttUs;
}

void ensureWinsock() {
    // Some providers retain a handle each time the final Winsock reference
    // is released. Share one startup across connections, discovery and wake.
    struct Winsock {
        Winsock() {
            WSADATA data{};
            if (WSAStartup(MAKEWORD(2, 2), &data)) throw Failure::Connect;
        }
        ~Winsock() { WSACleanup(); }
    };
    static const Winsock runtime;
}

Transport::Transport() { ensureWinsock(); }

Transport::~Transport() {
    if (socketHandle != INVALID_SOCKET) closesocket(socketHandle);
}

std::unique_ptr<SocketAddresses> Transport::addresses() const {
    auto result = std::make_unique<SocketAddresses>();
    int size = sizeof(result->local);
    if (getsockname(socketHandle, reinterpret_cast<sockaddr*>(&result->local), &size)) return {};
    size = sizeof(result->peer);
    if (getpeername(socketHandle, reinterpret_cast<sockaddr*>(&result->peer), &size)) return {};
    for (auto address : {&result->local, &result->peer}) {
        if (address->si_family == AF_INET) address->Ipv4.sin_port = 0;
        else if (address->si_family == AF_INET6) address->Ipv6.sin6_port = 0;
        else return {};
    }
    return result;
}

using Addresses = std::unique_ptr<ADDRINFOEXW, decltype(&FreeAddrInfoExW)>;

static Addresses resolve(const Endpoint& endpoint, HANDLE cancel) {
    Event ready;
    OVERLAPPED operation{};
    operation.hEvent = ready.handle;
    ADDRINFOEXW hint{};
    hint.ai_socktype = SOCK_STREAM;
    hint.ai_protocol = IPPROTO_TCP;
    auto port = std::to_wstring(endpoint.port);
    HANDLE request = nullptr;
    PADDRINFOEXW result = nullptr;
    int status = GetAddrInfoExW(endpoint.host.c_str(), port.c_str(), NS_ALL, nullptr, &hint,
                                &result, nullptr, &operation, nullptr, &request);
    if (status == WSA_IO_PENDING) {
        HANDLE events[]{ready.handle, cancel};
        auto signal = WaitForMultipleObjects(2, events, FALSE, 8000);
        if (signal != WAIT_OBJECT_0) {
            GetAddrInfoExCancel(&request);
            WaitForSingleObject(ready.handle, INFINITE);
        }
        status = GetAddrInfoExOverlappedResult(&operation);
        if (signal == WAIT_TIMEOUT) status = WSAETIMEDOUT;
    }
    Addresses addresses(result, FreeAddrInfoExW);
    if (status == WSAETIMEDOUT) throw Failure::Timeout;
    if (status || !addresses) throw Failure::Dns;
    return addresses;
}

void Transport::open(const Endpoint& endpoint, HANDLE cancel, const std::function<void()>& resolved) {
    auto addresses = resolve(endpoint, cancel);
    resolved();
    ULONGLONG deadline = GetTickCount64() + 12000;
    bool timedOut = false;
    for (auto addr = addresses.get(); addr && GetTickCount64() < deadline; addr = addr->ai_next) {
        if (WaitForSingleObject(cancel, 0) == WAIT_OBJECT_0) throw Failure::None;
        socketHandle = socket(addr->ai_family, SOCK_STREAM, IPPROTO_TCP);
        if (socketHandle == INVALID_SOCKET) continue;

        ResetEvent(network.handle);
        if (WSAEventSelect(socketHandle, network.handle, FD_CONNECT | FD_CLOSE))
            throw Failure::Connect;
        int result = connect(socketHandle, addr->ai_addr, static_cast<int>(addr->ai_addrlen));
        if (result && WSAGetLastError() == WSAEWOULDBLOCK) {
            HANDLE events[]{cancel, network.handle};
            auto now = GetTickCount64();
            DWORD signal = WaitForMultipleObjects(2, events, FALSE,
                now < deadline ? DWORD(std::min<ULONGLONG>(deadline - now, 5000)) : 0);
            if (signal == WAIT_OBJECT_0) throw Failure::None;
            if (signal == WAIT_TIMEOUT) timedOut = true;
            WSANETWORKEVENTS state{};
            if (signal == WAIT_OBJECT_0 + 1 &&
                !WSAEnumNetworkEvents(socketHandle, network.handle, &state) &&
                (state.lNetworkEvents & FD_CONNECT) && !state.iErrorCode[FD_CONNECT_BIT])
                result = 0;
        }
        if (!result) {
            BOOL on = TRUE;
            if (setsockopt(socketHandle, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char*>(&on), sizeof(on)) ||
                WSAEventSelect(socketHandle, network.handle, FD_READ | FD_WRITE | FD_CLOSE))
                throw Failure::Connect;
            return;
        }
        closesocket(socketHandle);
        socketHandle = INVALID_SOCKET;
    }
    throw timedOut ? Failure::Timeout : Failure::Connect;
}

bool Transport::receive(apple::Buffer& input) {
    uint8_t block[65536];
    int n = recv(socketHandle, reinterpret_cast<char*>(block), sizeof(block), 0);
    if (n == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) return false;
    if (n <= 0) throw Failure::Closed;
    input.writeBytes(block, n);
    return true;
}

void Transport::sendPending(apple::Buffer& output) {
    while (output.size()) {
        auto data = reinterpret_cast<const char*>(output.peek(output.size()));
        int n = send(socketHandle, data, int(output.size()), 0);
        if (n == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) return;
        if (n <= 0) throw Failure::Closed;
        output.skip(n);
    }
}

void Transport::wait(HANDLE input, DWORD timeout, HANDLE sound, HANDLE video) {
    HANDLE events[]{input, network.handle, sound, video};
    DWORD result = WaitForMultipleObjects(sound ? 4 : 2, events, FALSE, timeout);
    if (sound && (result == WAIT_OBJECT_0 + 2 || result == WAIT_OBJECT_0 + 3))
        return; // Drain UDP and send scheduled control reports.
    if (result == WAIT_TIMEOUT) return;
    if (result == WAIT_OBJECT_0) return;
    WSANETWORKEVENTS state{};
    if (result != WAIT_OBJECT_0 + 1 || WSAEnumNetworkEvents(socketHandle, network.handle, &state))
        throw Failure::Closed;
    // The next recv drains any final bytes before reporting EOF.
}

} // namespace fit
