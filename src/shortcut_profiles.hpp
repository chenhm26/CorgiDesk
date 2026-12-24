#pragma once

#include "keyboard.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace fit {

// Stored separately so older versions can still read the device book.
class ShortcutProfiles {
public:
    explicit ShortcutProfiles(std::wstring file) : path(std::move(file)) {}
    const ShortcutKeys& common() const { return general; }
    const ShortcutKeys* device(std::wstring_view address) const;
    bool load();
    bool apply(std::wstring_view address, bool separate, const ShortcutKeys& keys);
    bool forget(std::wstring_view address);

private:
    struct Entry { std::wstring address; ShortcutKeys keys; };
    std::wstring path;
    ShortcutKeys general = defaultShortcuts;
    std::vector<Entry> overrides;

    bool parse(std::wstring_view data);
    std::wstring serialize() const;
    bool update(std::wstring_view address, bool separate, const ShortcutKeys* keys);
};

} // namespace fit
