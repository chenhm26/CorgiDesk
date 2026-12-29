#pragma once

#include "cliptext.hpp"
#include <cstdint>

namespace fit::apple {

// The archive may contain rich representations alongside the 64 KiB text.
inline constexpr uint32_t archiveLimit = 4 * 1024 * 1024;

inline constexpr uint32_t imageArchiveLimit = 16 * 1024 * 1024;
std::string packText(std::string_view normalized, PasteType type = PasteType::Text);
std::string packDrop(uint32_t id);
ClipResult unpackText(std::string_view compressed, uint32_t size, PasteType type = PasteType::Text,
                      std::string_view expected = {});

} // namespace fit::apple
