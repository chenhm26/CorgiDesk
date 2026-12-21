#include "update.hpp"

#include <windows.h>
#include <winhttp.h>
#include <memory>

namespace fit::update {
namespace {
using Internet = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;

void cancelled(std::stop_token stop) {
    if (stop.stop_requested()) throw Error::Cancelled;
}

std::string fetch(std::stop_token stop, const wchar_t* host, const std::wstring& path, size_t limit) {
    cancelled(stop);
    Internet client{WinHttpOpen(L"CorgiDesk-Updater", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0), WinHttpCloseHandle};
    if (!client || !WinHttpSetTimeouts(client.get(), 4000, 6000, 6000, 8000)) throw Error::Network;
    Internet server{WinHttpConnect(client.get(), host, INTERNET_DEFAULT_HTTPS_PORT, 0), WinHttpCloseHandle};
    if (!server) throw Error::Network;
    Internet request{WinHttpOpenRequest(server.get(), L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH), WinHttpCloseHandle};
    DWORD off = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION | WINHTTP_DISABLE_REDIRECTS;
    if (!request || !WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof(off)) ||
        !WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr)) throw Error::Network;
    DWORD status{}, size = sizeof(status);
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             nullptr, &status, &size, nullptr)) throw Error::Network;
    if ((status == 302 || status == 307) && std::wstring_view(host) == L"github.com") {
        // Follow only a single GitHub release asset redirect, never a URL from JSON.
        wchar_t location[8192]{};
        size = sizeof(location);
        if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_LOCATION, nullptr, location, &size, nullptr))
            throw Error::Network;
        constexpr std::wstring_view origin = L"https://release-assets.githubusercontent.com";
        std::wstring_view url(location, size / sizeof(wchar_t));
        if (!url.starts_with(origin) || !url.substr(origin.size()).starts_with(L"/") ||
            url.find_first_of(L"\r\n\\") != url.npos) throw Error::Invalid;
        return fetch(stop, L"release-assets.githubusercontent.com", std::wstring(url.substr(origin.size())), limit);
    }
    if (status != 200) throw Error::Network;
    DWORD length{};
    size = sizeof(length);
    bool hasLength = WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                                         nullptr, &length, &size, nullptr);
    if (hasLength && length > limit) throw Error::Invalid;
    std::string bytes;
    char buffer[32768];
    const auto deadline = GetTickCount64() + 120000;
    for (;;) {
        cancelled(stop);
        DWORD count{};
        if (GetTickCount64() > deadline || !WinHttpReadData(request.get(), buffer, sizeof(buffer), &count))
            throw Error::Network;
        if (!count) break;
        if (bytes.size() + count > limit) throw Error::Invalid;
        bytes.append(buffer, count);
    }
    if (bytes.empty() || (hasLength && bytes.size() != length)) throw Error::Network;
    return bytes;
}
} // namespace

Release check(std::stop_token stop, std::wstring_view current) {
    auto feed = fetch(stop, L"api.github.com", L"/repos/chenhm26/CorgiDesk/releases?per_page=100", 4 * 1024 * 1024);
    cancelled(stop);
    return latest(feed, current);
}

Payload download(std::stop_token stop, const std::wstring& version, std::wstring_view current) {
    if (!newer(version, current)) throw Error::Version;
    auto base = L"/chenhm26/CorgiDesk/releases/download/v" + version + L"/";
    Payload package;
    package.version = version;
    package.sums = fetch(stop, L"github.com", base + L"SHA256SUMS.txt", 4096);
    package.signature = fetch(stop, L"github.com", base + L"SHA256SUMS.txt.asc", 512);
    verifyManifest(version, package.sums, package.signature);
    package.image = fetch(stop, L"github.com", base + L"CorgiDesk.exe", 64 * 1024 * 1024);
    cancelled(stop);
    verify(package, current);
    return package;
}

} // namespace fit::update
