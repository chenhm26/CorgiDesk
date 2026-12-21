#include "transport.hpp"
#include "discovery.hpp"
#include "local_files.hpp"

#include <filesystem>
#include <fstream>

namespace fit {

// Model a directly connected Mac only when the isolated viewer test asks for it.
std::wstring wakeHardware(const SocketAddresses& socket) {
    if (socket.peer.si_family != AF_INET || ntohl(socket.peer.Ipv4.sin_addr.s_addr) != INADDR_LOOPBACK) return {};
    std::ifstream in(std::filesystem::path(localFile(L"wake-neighbor.txt", true)));
    std::string value;
    if (!(in >> value)) return {};
    return normalizeHardware(std::wstring(value.begin(), value.end()));
}

// Keep every request for the test to count. The fixture has no UDP sender.
bool sendWakePacket(const WakePacket& packet) {
    std::ofstream out(std::filesystem::path(localFile(L"wake-capture.bin", true)), std::ios::binary | std::ios::app);
    out.write(reinterpret_cast<const char*>(packet.data()), packet.size());
    return bool(out.flush());
}

} // namespace fit
