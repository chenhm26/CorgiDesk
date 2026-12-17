#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace fit {

struct Endpoint {
    std::wstring host;
    uint16_t port = 5900;
    bool operator==(const Endpoint&) const = default;
};

inline std::optional<Endpoint> parseEndpoint(std::wstring_view text) {
    using View = std::wstring_view;
    auto start = text.find_first_not_of(L" \t");
    if (start == View::npos) return {};
    text = text.substr(start, text.find_last_not_of(L" \t") - start + 1);
    View host = text;
    auto split = text.find(L':');
    if (text.front() == L'[') {
        auto end = text.find(L']');
        if (end == View::npos) return {};
        host = text.substr(1, end - 1);
        split = end + 1 == text.size() ? View::npos : end + 1;
        if (split != View::npos && text[split] != L':') return {};
    } else if (split != text.rfind(L':')) {
        split = View::npos; // Bare IPv6 address. A port needs brackets.
    } else if (split != View::npos) {
        host = text.substr(0, split);
    }
    if (host.empty() || host.size() > 255 || host.find_first_of(L" \t\r\n[]/@\\?#") != View::npos)
        return {};
    unsigned port = 5900;
    if (split != View::npos) {
        port = 0;
        for (auto ch : text.substr(split + 1)) {
            if (ch < L'0' || ch > L'9') return {};
            port = port * 10 + unsigned(ch - L'0');
            if (port > 65535) return {};
        }
        if (!port) return {};
    }
    return Endpoint{std::wstring(host), static_cast<uint16_t>(port)};
}

} // namespace fit
