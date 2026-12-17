#include "discovery.hpp"

#include <iostream>

int main() {
    using fit::nearbyDevice;
    auto found = nearbyDevice(L"书房._rfb._tcp.local.", L"work.local.", 5901);
    if (!found || found->address != L"work.local:5901" || found->alias != L"书房" ||
        !found->username.empty() || found->favorite || !found->viewOnly) return 1;
    if (!nearbyDevice(L"Desk._RFB._TCP.LOCAL", L"home.local", 5900) ||
        nearbyDevice(L"Desk._http._tcp.local", L"home.local", 5900) ||
        nearbyDevice(L"Desk._rfb._tcp.local", L"home.local:5901", 5900) ||
        nearbyDevice(L"Desk._rfb._tcp.local", L"home.invalid", 5900) ||
        nearbyDevice(L"Desk._rfb._tcp.local", L"home.local", 0) ||
        nearbyDevice(L"Desk\n._rfb._tcp.local", L"home.local", 5900)) return 2;
    std::cout << "Discovery validates service, local address, port and untrusted label\n";
}
