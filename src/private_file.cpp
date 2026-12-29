#include "private_file.hpp"

#include <dpapi.h>
#include <algorithm>
#include <vector>

namespace fit {
namespace {
using File = std::unique_ptr<void, decltype(&CloseHandle)>;

struct Blob {
    DATA_BLOB data{};
    ~Blob() {
        if (data.pbData) {
            SecureZeroMemory(data.pbData, data.cbData);
            LocalFree(data.pbData);
        }
    }
};
} // namespace

bool validUsername(std::wstring_view name) {
    if (name.empty()) return true;
    if (name.size() > 63 || std::any_of(name.begin(), name.end(), [](wchar_t ch) { return ch < 32; }))
        return false;
    int bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, name.data(), int(name.size()),
                                    nullptr, 0, nullptr, nullptr);
    return bytes > 0 && bytes <= 63;
}

PrivateFile::PrivateFile(const std::wstring& file) : path(file) {
    if (path.empty()) return;
    auto guard = CreateFileW((path + L".lock").c_str(), DELETE, 0, nullptr, CREATE_NEW,
                             FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (guard != INVALID_HANDLE_VALUE) lock.reset(guard);
}

bool PrivateFile::read(std::wstring& text, bool acceptLegacy) {
    text.clear();
    if (!lock) return false;
    auto raw = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (raw == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND) return true;
        lock.reset();
        return false;
    }
    exists = true;
    File file(raw, CloseHandle);
    LARGE_INTEGER size{};
    auto limit = acceptLegacy ? 65536 : 1024 * 1024;
    if (!GetFileSizeEx(raw, &size) || size.QuadPart > limit) return false;
    if (!size.QuadPart) return acceptLegacy;
    std::vector<BYTE> bytes(size.LowPart);
    DWORD read{};
    if (!ReadFile(raw, bytes.data(), size.LowPart, &read, nullptr) || read != size.LowPart)
        return false;
    if (acceptLegacy && bytes.size() >= 2 && bytes[0] == 0xff && bytes[1] == 0xfe) {
        if (bytes.size() % sizeof(wchar_t)) return false;
        text.assign(reinterpret_cast<const wchar_t*>(bytes.data()), bytes.size() / sizeof(wchar_t));
        return true;
    }
    DATA_BLOB input{read, bytes.data()};
    Blob plain;
    if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &plain.data) ||
        !plain.data.cbData || plain.data.cbData % sizeof(wchar_t)) return false;
    text.assign(reinterpret_cast<const wchar_t*>(plain.data.pbData), plain.data.cbData / sizeof(wchar_t));
    return text.front() != L'\ufeff';
}

bool PrivateFile::write(std::wstring data) {
    if (!lock) return false;
    if (data.empty()) {
        if (exists && !DeleteFileW(path.c_str())) return false;
        exists = false;
        return true;
    }
    if (data.size() > 500000) return false;
    DATA_BLOB input{DWORD(data.size() * sizeof(wchar_t)), reinterpret_cast<BYTE*>(data.data())};
    Blob encrypted;
    bool protectedData = CryptProtectData(&input, nullptr, nullptr, nullptr, nullptr,
                                          CRYPTPROTECT_UI_FORBIDDEN, &encrypted.data);
    SecureZeroMemory(input.pbData, input.cbData);
    if (!protectedData) return false;

    // Keep the original intact until the encrypted replacement has been written.
    auto directory = path.substr(0, path.find_last_of(L"\\/"));
    wchar_t temp[MAX_PATH]{};
    if (!GetTempFileNameW(directory.c_str(), L"ffh", 0, temp)) return false;
    HANDLE raw = CreateFileW(temp, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    File output(raw == INVALID_HANDLE_VALUE ? nullptr : raw, CloseHandle);
    DWORD written{};
    bool ready = output && WriteFile(raw, encrypted.data.pbData, encrypted.data.cbData, &written, nullptr) &&
                 written == encrypted.data.cbData && FlushFileBuffers(raw);
    output.reset();
    if (ready && MoveFileExW(temp, path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        exists = true;
        return true;
    }
    DeleteFileW(temp);
    return false;
}

} // namespace fit
