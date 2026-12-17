#pragma once

#include <windows.h>
#include <memory>
#include <string>
#include <string_view>

namespace fit {

// Keep one lock across the entire read / modify / replace operation.
class PrivateFile {
public:
    explicit PrivateFile(const std::wstring& path);
    bool read(std::wstring& text, bool acceptLegacy = false);
    bool write(std::wstring text);

private:
    std::wstring path;
    std::unique_ptr<void, decltype(&CloseHandle)> lock{nullptr, CloseHandle};
    bool exists{};
};

bool validUsername(std::wstring_view name);

} // namespace fit
