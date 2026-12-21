#include "wake_route.hpp"
#include "discovery.hpp"

namespace fit {

std::wstring wakeHardware(const SocketAddresses& socket) {
    return directHardware(socket);
}

bool sendWakePacket(const WakePacket& packet) {
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data)) return false;
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    BOOL yes = TRUE;
    sockaddr_in destination{};
    destination.sin_family = AF_INET;
    destination.sin_port = htons(9);
    destination.sin_addr.s_addr = INADDR_BROADCAST;
    bool sent = s != INVALID_SOCKET &&
        !setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<char*>(&yes), sizeof(yes)) &&
        sendto(s, reinterpret_cast<const char*>(packet.data()), int(packet.size()), 0,
               reinterpret_cast<sockaddr*>(&destination), sizeof(destination)) == int(packet.size());
    if (s != INVALID_SOCKET) closesocket(s);
    WSACleanup();
    return sent;
}

} // namespace fit
