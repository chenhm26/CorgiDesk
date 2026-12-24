#include "shortcut_profiles.hpp"
#include "history.hpp"
#include "private_file.hpp"

#include <algorithm>

namespace fit {
namespace {
constexpr std::wstring_view header = L"CorgiDesk/Shortcuts/1\n";
static_assert(shortcut::Count == 24, "Version 1 stores exactly 24 actions in order");

bool valid(const ShortcutKeys& keys) {
    return checkShortcuts(keys) == KeyConflict::None &&
           std::ranges::none_of(keys, [](ShortcutKey key) { return !key.key && key.modifiers; });
}

// Each binding has one hex digit for Ctrl/Alt/Shift and three for the key or wheel.
constexpr wchar_t digits[] = L"0123456789ABCDEF";
bool readKeys(std::wstring_view& data, ShortcutKeys& keys) {
    if (data.size() < 4 * keys.size() + 1) return false;
    for (auto& binding : keys) {
        UINT value = 0;
        for (wchar_t ch : data.substr(0, 4)) {
            auto digit = std::wstring_view(digits).find(ch);
            if (digit == data.npos) return false;
            value = 16 * value + UINT(digit);
        }
        binding = {value & 0xfff, value >> 12};
        data.remove_prefix(4);
    }
    if (data.front() != L'\n') return false;
    data.remove_prefix(1);
    return valid(keys);
}
} // namespace

const ShortcutKeys* ShortcutProfiles::device(std::wstring_view address) const {
    if (address.empty() || overrides.empty()) return nullptr;
    auto key = History::normalize(address);
    for (const auto& item : overrides)
        if (History::same(item.address, key)) return &item.keys;
    return nullptr;
}

bool ShortcutProfiles::parse(std::wstring_view data) {
    if (data.empty()) return true;
    if (!data.starts_with(header)) return false;
    data.remove_prefix(header.size());
    if (!readKeys(data, general)) return false;
    while (!data.empty()) {
        auto tab = data.find(L'\t');
        if (!tab || tab > 270) return false;
        auto address = data.substr(0, tab);
        if (address != History::normalize(address) || device(address)) return false;
        data.remove_prefix(tab + 1);
        ShortcutKeys keys;
        if (!readKeys(data, keys)) return false;
        overrides.push_back({std::wstring(address), keys});
    }
    return true;
}

std::wstring ShortcutProfiles::serialize() const {
    if (general == defaultShortcuts && overrides.empty()) return {};
    std::wstring data(header);
    auto append = [&](const ShortcutKeys& keys) {
        for (auto [key, mods] : keys) {
            data += digits[mods];
            for (int shift : {8, 4, 0}) data += digits[(key >> shift) & 15];
        }
        data += L'\n';
    };
    append(general);
    for (const auto& entry : overrides) {
        data += entry.address + L"\t";
        append(entry.keys);
    }
    return data;
}

bool ShortcutProfiles::update(std::wstring_view address, bool separate, const ShortcutKeys* keys) {
    auto key = History::normalize(address);
    if ((key.empty() && (separate || !address.empty())) || (keys && !valid(*keys))) return false;
    PrivateFile file(path);
    std::wstring data;
    ShortcutProfiles fresh(path);
    if (!file.read(data) || !fresh.parse(data)) return false;
    if (keys || !key.empty()) {
        std::erase_if(fresh.overrides, [&](const Entry& item) { return History::same(item.address, key); });
        if (keys) {
            if (separate) fresh.overrides.push_back({key, *keys});
            else fresh.general = *keys;
        }
        auto encoded = fresh.serialize();
        if (encoded != data && !file.write(std::move(encoded))) return false;
    }
    *this = std::move(fresh);
    return true;
}

bool ShortcutProfiles::load() { return update({}, false, nullptr); }

bool ShortcutProfiles::apply(std::wstring_view address, bool separate, const ShortcutKeys& keys) {
    return update(address, separate, &keys);
}

bool ShortcutProfiles::forget(std::wstring_view address) {
    return !address.empty() && update(address, false, nullptr);
}

} // namespace fit
