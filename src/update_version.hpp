#pragma once

#include <array>
#include <optional>
#include <string_view>

namespace fit::update {

using Version = std::array<unsigned, 4>;

inline std::optional<Version> parseVersion(std::wstring_view text) {
    Version version{0, 0, 0, 65535};
    for (unsigned i = 0; i < 4; ++i) {
        if (i == 3 && text.empty()) break;
        if (i) {
            const std::wstring_view prefix = i == 3 ? L"-beta." : L".";
            if (!text.starts_with(prefix)) return {};
            text.remove_prefix(prefix.size());
        }
        size_t n = 0;
        unsigned number = 0;
        while (n < text.size() && text[n] >= L'0' && text[n] <= L'9') {
            number = number * 10 + text[n++] - L'0';
            if (number > 65535) return {};
        }
        if (!n || (n > 1 && text.front() == L'0') || (i == 3 && (!number || number == 65535))) return {};
        version[i] = number;
        text.remove_prefix(n);
    }
    if (!text.empty()) return {};
    return version;
}

inline bool newer(std::wstring_view candidate, std::wstring_view current) {
    auto from = parseVersion(current), to = parseVersion(candidate);
    return from && to && *to > *from && ((*from)[3] != 65535 || (*to)[3] == 65535);
}

} // namespace fit::update
