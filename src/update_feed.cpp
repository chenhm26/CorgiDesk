#include "update.hpp"

#include <windows.h>
#include <roapi.h>
#include <winstring.h>
#ifdef __MINGW32__
// MinGW declares both BYTE and boolean as unsigned char. Omit the duplicate
// IReference specialization, which is unrelated to the JSON interfaces.
#define ____FIReference_1_boolean_INTERFACE_DEFINED__
#endif
#include <windows.data.json.h>
#include <wrl/client.h>
#include <array>
#include <optional>

namespace fit::update {
namespace {
using namespace ABI::Windows::Data::Json;
using Microsoft::WRL::ComPtr;

using Version = std::array<unsigned, 4>;

std::optional<Version> parseVersion(std::wstring_view text) {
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

struct Runtime {
    Runtime() { if (FAILED(RoInitialize(RO_INIT_MULTITHREADED))) throw Error::Invalid; }
    ~Runtime() { RoUninitialize(); }
};

struct String {
    HSTRING value{};
    explicit String(std::wstring_view text = {}) {
        if (!text.empty() && FAILED(WindowsCreateString(text.data(), UINT32(text.size()), &value))) throw Error::Invalid;
    }
    ~String() { WindowsDeleteString(value); }
    String(const String&) = delete;
    String& operator=(const String&) = delete;
};

std::wstring field(IJsonObject* row, const wchar_t* name) {
    String s;
    if (FAILED(row->GetNamedString(String(name).value, &s.value))) return {};
    UINT32 count{};
    auto data = WindowsGetStringRawBuffer(s.value, &count);
    return {data, count};
}
} // namespace

bool newer(std::wstring_view candidate, std::wstring_view current) {
    auto from = parseVersion(current), to = parseVersion(candidate);
    return from && to && *to > *from && ((*from)[3] != 65535 || (*to)[3] == 65535);
}

Release latest(std::string_view json, std::wstring_view current) {
    if (json.empty() || json.size() > 4 * 1024 * 1024 || !parseVersion(current)) throw Error::Invalid;
    Runtime runtime;
    std::wstring text(json.size(), 0);
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, json.data(), int(json.size()),
                                     text.data(), int(text.size()));
    if (!length) throw Error::Invalid;
    text.resize(length);
    ComPtr<IJsonValueStatics> parser;
    ComPtr<IJsonValue> root;
    ComPtr<IJsonArray> list;
    if (FAILED(RoGetActivationFactory(String(L"Windows.Data.Json.JsonValue").value, IID_PPV_ARGS(&parser))) ||
        FAILED(parser->Parse(String(text).value, &root)) || FAILED(root->GetArray(&list))) throw Error::Invalid;
    Release result;
    for (UINT32 i = 0; i < 100; ++i) {
        ComPtr<IJsonObject> row;
        auto hr = list->GetObjectAt(i, &row);
        if (hr == E_BOUNDS) break;
        if (FAILED(hr)) throw Error::Invalid;
        boolean draft{}, preview{};
        if (FAILED(row->GetNamedBoolean(String(L"draft").value, &draft)) || draft ||
            FAILED(row->GetNamedBoolean(String(L"prerelease").value, &preview))) continue;
        auto tag = field(row.Get(), L"tag_name");
        if (!tag.starts_with(L"v")) continue;
        tag.erase(0, 1);
        if (preview != (tag.find(L"-beta.") != tag.npos) || !newer(tag, current)) continue;
        if (!result.version.empty() && parseVersion(result.version) >= parseVersion(tag)) continue;
        result.version = tag;
        // Release notes are untrusted plain text, never links, commands or download paths.
        result.notes = field(row.Get(), L"body").substr(0, 4096);
        for (auto& ch : result.notes)
            if ((ch < 32 && ch != L'\n' && ch != L'\r') || (ch >= 0x202a && ch <= 0x202e) ||
                (ch >= 0x2066 && ch <= 0x2069)) ch = L' ';
    }
    return result;
}

} // namespace fit::update
