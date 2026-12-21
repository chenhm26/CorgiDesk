// Only clipboard_fixture links these functions. No real requests or EXE changes.
#include "update.hpp"
#include "local_files.hpp"

#include <filesystem>
#include <fstream>

namespace fit::update {

static void mark(const wchar_t* name) {
    std::ofstream log(std::filesystem::path(localFile(name, true)));
    if (!(log << "verified")) throw Error::Write;
}

Release check(std::stop_token stop, std::wstring_view) {
    if (stop.stop_requested()) throw Error::Cancelled;
    mark(L"checked");
    return {L"99.0.0",
        L"**[下载](https://github.com/chenhm26/CorgiDesk/releases/download/v99.0.0/app.zip)** · [源码](source)\r\n\r\n"
        L"## 文件管理\r\n\r\n- **重试** `文件夹`，见[说明](https://example.invalid).\r\n\r\n"
        L"## File management\n\n[Download](https://github.com/chenhm26/CorgiDesk/releases/download/v99.0.0/app.zip)\n\n"
        L"- **Retry** `folders`. See [guide](https://example.invalid).\n"};
}

Payload download(std::stop_token stop, const std::wstring& version, std::wstring_view) {
    if (stop.stop_requested()) throw Error::Cancelled;
    if (GetEnvironmentVariableW(L"CORGIDESK_TEST_BAD_SIGNER", nullptr, 0)) {
        mark(L"signature-error");
        throw Error::Signature;
    }
    if (GetEnvironmentVariableW(L"CORGIDESK_TEST_INTERRUPTED", nullptr, 0)) {
        mark(L"network-error");
        throw Error::Network;
    }
    mark(L"downloaded");
    return {version, {}, {}, "verified"};
}

std::wstring executablePath() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return path;
}

std::wstring install(const Payload& package, std::wstring_view) {
    if (package.image != "verified") throw Error::Checksum;
    mark(L"installed");
    return L"offline-test";
}

} // namespace fit::update
