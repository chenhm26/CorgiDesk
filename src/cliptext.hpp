#pragma once

#ifdef _WIN32
#include <windows.h>
#else
#include <glib.h>
#endif
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fit {

inline constexpr size_t clipLimit = 64 * 1024;
inline constexpr size_t imageLimit = 12 * 1024 * 1024;
inline constexpr size_t fileCountLimit = 256;
inline constexpr uint64_t fileLimit = UINT32_MAX;
enum class ClipboardScope { Off, Text, All };
enum class PasteType { Text, Image, Path, Copy, TextOnly };
enum class ClipCode {
    Text, Sent, Empty, Invalid, TooLarge, Unsupported, Failed, Timeout, Busy, Changed,
    Mismatch, Image, ImageSent, Path, File, FileSent, Exists, TooMany, InvalidFile, FinderName,
    TreeLimit, SourceChanged, DiskSpace, StoppedForInput, DropTarget, NeedsTransfer, ScreenChanged
};

struct ClipResult {
    ClipCode code = ClipCode::Failed;
    std::string text{};
    std::vector<std::string> paths{};
};

// Keep one representation in the app and on the Mac: validated UTF-8 with LF.
inline ClipResult checkedText(std::string text, size_t limit = clipLimit) {
    if (text.empty()) return {ClipCode::Empty};
    if (text.size() > limit) return {ClipCode::TooLarge};
#ifdef _WIN32
    if (text.find('\0') != std::string::npos ||
        !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), int(text.size()), nullptr, 0))
        return {ClipCode::Invalid};
#else
    if (!g_utf8_validate(text.data(), text.size(), nullptr)) return {ClipCode::Invalid};
#endif
    size_t out = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') ++i;
            text[out++] = '\n';
        } else text[out++] = text[i];
    }
    text.resize(out);
    return {ClipCode::Text, std::move(text)};
}

#ifdef _WIN32
inline ClipResult fromWindows(std::wstring_view input, size_t limit = clipLimit) {
    if (input.empty()) return {ClipCode::Empty};
    if (input.size() > limit) return {ClipCode::TooLarge};
    int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input.data(), int(input.size()),
                                    nullptr, 0, nullptr, nullptr);
    if (!count) return {ClipCode::Invalid};
    if (size_t(count) > limit) return {ClipCode::TooLarge};
    std::string utf8(count, '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input.data(), int(input.size()),
                             utf8.data(), count, nullptr, nullptr)) return {ClipCode::Invalid};
    return checkedText(std::move(utf8), limit);
}

inline std::wstring toWindows(std::string_view text) {
    if (text.empty() || text.size() > clipLimit) return {};
    std::string crlf;
    for (char ch : text) {
        if (ch == '\n') crlf += '\r';
        crlf += ch;
    }
    std::wstring result(crlf.size(), L'\0');
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, crlf.data(), int(crlf.size()),
                                result.data(), int(result.size()));
    result.resize(n);
    return result;
}

#endif

} // namespace fit
