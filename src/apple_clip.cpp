#include "apple_clip.hpp"
#include "transfer_paths.hpp"

#define ZLIB_CONST
#include <zlib.h>
#include <stdexcept>
#include <charconv>

namespace fit::apple {

namespace {
constexpr std::string_view utf8 = "public.utf8-plain-text";
constexpr std::string_view utf16 = "public.utf16-plain-text";

void appendNumber(std::string& out, uint32_t value) {
    for (int shift : {24, 16, 8, 0}) out.push_back(char(value >> shift));
}

void appendField(std::string& out, std::string_view value) {
    appendNumber(out, uint32_t(value.size()));
    out.append(value);
}

struct Malformed {};

class Archive {
public:
    explicit Archive(std::string_view bytes) : remaining(bytes) {}

    bool empty() const { return remaining.empty(); }

    uint32_t number() {
        if (remaining.size() < 4) throw Malformed{};
        uint32_t n = 0;
        for (unsigned char byte : remaining.substr(0, 4)) n = (n << 8) | byte;
        remaining.remove_prefix(4);
        return n;
    }

    std::string_view field() {
        auto size = number();
        if (size > remaining.size()) throw Malformed{};
        auto value = remaining.substr(0, size);
        remaining.remove_prefix(size);
        return value;
    }

private:
    std::string_view remaining;
};

ClipResult wideText(std::string_view bytes, size_t limit) {
    if (bytes.size() % 2) return {ClipCode::Invalid};
    const bool little = bytes.starts_with("\xff\xfe");
    if (little || bytes.starts_with("\xfe\xff")) bytes.remove_prefix(2);
    if (bytes.size() / 2 > limit) return {ClipCode::TooLarge};
#ifdef _WIN32
    std::wstring value;
    while (!bytes.empty()) {
        const auto* p = reinterpret_cast<const unsigned char*>(bytes.data());
        value.push_back(wchar_t(little ? p[0] | (p[1] << 8) : (p[0] << 8) | p[1]));
        bytes.remove_prefix(2);
    }
    return fromWindows(value, limit);
#else
    if (bytes.empty()) return {ClipCode::Empty};
    gsize written{};
    g_autofree char* utf8Text = g_convert(bytes.data(), bytes.size(), "UTF-8",
                                          little ? "UTF-16LE" : "UTF-16BE",
                                          nullptr, &written, nullptr);
    if (!utf8Text) return {ClipCode::Invalid};
    return checkedText(std::string(utf8Text, written), limit);
#endif
}

std::string fileAddress(std::string_view url) {
    if (url.size() > 12288 || url.find_first_of("?#") != url.npos) return {};
    std::string path;
    if (url.ends_with('\0')) url.remove_suffix(1);
    if (url.starts_with("file://localhost/")) url.remove_prefix(16);
    else if (url.starts_with("file:///")) url.remove_prefix(7);
    else return {};
    while (!url.empty()) {
        if (url.front() != '%') path.push_back(url.front());
        else {
            if (url.size() < 3) return {};
            unsigned value{};
            auto first = url.data() + 1;
            auto result = std::from_chars(first, first + 2, value, 16);
            if (result.ptr != first + 2 || result.ec != std::errc{}) return {};
            path.push_back(char(value));
            url.remove_prefix(2);
        }
        url.remove_prefix(1);
    }
    if (path.ends_with('/')) path.pop_back();
    return validMacPath(path) ? path : std::string{};
}

struct PasteItem {
    std::string_view narrow, wide;
    std::string path;
    bool icon{};

    ClipResult text(size_t limit = clipLimit) const {
        if (!narrow.empty()) return checkedText(std::string(narrow), limit);
        if (!wide.empty()) return wideText(wide, limit);
        return {ClipCode::Empty};
    }
};

// Finder can put several absolute paths on one line, quoting names with
// spaces. A plain path from an older peer may itself contain unquoted spaces.
ClipCode appendPathLine(std::vector<std::string>& selection, std::string_view line) {
    const bool hasSeparator = line.find(" /") != line.npos || line.find(" '/") != line.npos ||
                              line.find(" \"/") != line.npos;
    for (;;) {
        if (selection.size() >= fileCountLimit) return ClipCode::TooMany;
        if (line.empty()) return ClipCode::Invalid;
        std::string_view path;
        if (line.front() == '\'' || line.front() == '"') {
            const char quote = line.front();
            auto end = line.find(quote, 1);
            // An apostrophe inside a name is not a closing quote.
            while (end != line.npos && end + 1 < line.size() && line[end + 1] != ' ')
                end = line.find(quote, end + 1);
            if (end == line.npos) return ClipCode::Invalid;
            path = line.substr(1, end - 1);
            line.remove_prefix(end + 1);
        } else {
            path = line.substr(0, hasSeparator ? line.find(' ') : line.npos);
            line.remove_prefix(path.size());
        }
        if (path.ends_with('/')) path.remove_suffix(1);
        if (!validMacPath(path)) return ClipCode::Invalid;
        selection.emplace_back(path);
        if (line.empty()) return ClipCode::Path;
        line.remove_prefix(1);
    }
}

// Only an explicit path request accepts text as an address. Finder can return
// separate pasteboard items or a single list across one or more lines.
ClipCode appendLines(std::vector<std::string>& selection, std::string_view lines, bool labels) {
    if (lines.ends_with('\n')) lines.remove_suffix(1);
    for (;;) {
        if (selection.size() >= fileCountLimit) return ClipCode::TooMany;
        auto split = lines.find('\n');
        auto line = lines.substr(0, split);
        if (labels) {
            if (line.empty() || line.size() > 1024 || line == "." || line == ".." ||
                line.find_first_of("/\\:\t") != line.npos) return ClipCode::InvalidFile;
            selection.emplace_back(line);
        } else {
            auto code = appendPathLine(selection, line);
            if (code != ClipCode::Path) return code;
        }
        if (split == lines.npos) break;
        lines.remove_prefix(split + 1);
    }
    return ClipCode::Path;
}

ClipResult selection(const std::vector<PasteItem>& items, bool copy) {
    ClipResult result{ClipCode::Path};
    for (auto& item : items) {
        if (result.paths.size() == fileCountLimit) return {ClipCode::TooMany};
        if (!item.path.empty()) {
            result.paths.push_back(item.path);
            continue;
        }
        if (copy && !item.icon) return {ClipCode::InvalidFile};
        auto value = item.text(copy ? clipLimit : archiveLimit);
        if (value.code != ClipCode::Text)
            return {copy ? ClipCode::InvalidFile : value.code == ClipCode::Empty ? ClipCode::Invalid : value.code};
        auto code = appendLines(result.paths, value.text, copy);
        if (code != ClipCode::Path) return {code};
        if (copy) result.code = ClipCode::FinderName;
    }
    for (auto i = result.paths.begin(); i != result.paths.end(); ++i)
        if (std::find(result.paths.begin(), i, *i) != i)
            return {copy ? ClipCode::InvalidFile : ClipCode::Invalid};
    if (result.code == ClipCode::FinderName && result.paths.size() == 1)
        return {ClipCode::FinderName, std::move(result.paths.front())};
    return result;
}

ClipResult extract(std::string_view bytes, PasteType requested, std::string_view expected) {
    Archive archive(bytes);
    std::string_view image;
    bool verified = false;
    const bool copy = requested == PasteType::Copy;
    const bool wantFiles = requested == PasteType::Path || copy;
    bool fileList = false, hasAddress = false, hasLabel = false;
    PasteItem plain;
    std::vector<PasteItem> items;
    while (!archive.empty()) {
        PasteItem item;
        auto count = archive.number();
        if (count > 4096) return {ClipCode::Invalid};
        for (; count; --count) {
            auto type = archive.field();
            archive.number(); // Translation flag
            auto tags = archive.number();
            if (tags > 4096) return {ClipCode::Invalid};
            for (; tags; --tags) {
                archive.field();
                archive.field();
            }
            auto data = archive.field();
            const bool narrow = type == utf8 || type == "public.plain-text" || type == "NSStringPboardType";
            const bool fileUrl = type == "public.file-url" || (type == "public.url" && data.starts_with("file://"));
            const bool file = fileUrl || type == "NSFilenamesPboardType" || type == "com.apple.icns";
            // Verify a single uploaded item in place. A matching label or one
            // matching representation must not hide a file or conflicting data.
            if (!expected.empty()) {
                if (file) return {ClipCode::Mismatch};
                if (requested == PasteType::Image) {
                    if (type == "public.png") {
                        if (data != expected) return {ClipCode::Mismatch};
                        verified = true;
                    }
                } else if (narrow || type == utf16) {
                    if (narrow && data.size() > clipLimit) return {ClipCode::Mismatch};
                    auto text = narrow ? checkedText(std::string(data)) : wideText(data, clipLimit);
                    if (text.code != ClipCode::Text || text.text != expected) return {ClipCode::Mismatch};
                    verified = true;
                }
                continue;
            }
            // Finder often advertises a plain label alongside a file or an icon.
            // In a text grant never resolve a path, or treat that label as prose.
            if (requested == PasteType::TextOnly && file) return {ClipCode::NeedsTransfer};
            if (type == "public.png" || (image.empty() && (type == "public.tiff" ||
                type == "NeXT TIFF v4.0 pasteboard type" || type == "public.jpeg"))) image = data;
            if (wantFiles) {
                if (fileUrl) {
                    auto path = fileAddress(data);
                    if (path.empty() || (!item.path.empty() && item.path != path))
                        return {copy ? ClipCode::InvalidFile : ClipCode::Invalid};
                    item.path = std::move(path);
                    hasAddress = true;
                }
                if (type == "NSFilenamesPboardType") fileList = true;
                if (type == "com.apple.icns" && !data.empty()) item.icon = true;
            }
            if (item.wide.empty() && type == utf16) item.wide = data;
            if (item.narrow.empty() && narrow) item.narrow = data;
        }
        if (!expected.empty()) {
            if (!verified || !archive.empty()) return {ClipCode::Mismatch};
            return {requested == PasteType::Image ? ClipCode::ImageSent : ClipCode::Sent};
        }
        if (plain.wide.empty()) plain.wide = item.wide;
        if (plain.narrow.empty()) plain.narrow = item.narrow;
        if (wantFiles) {
            if (items.size() == fileCountLimit) return {ClipCode::TooMany};
            if (item.icon && (!item.narrow.empty() || !item.wide.empty())) hasLabel = true;
            items.push_back(std::move(item));
        }
    }
    if (requested == PasteType::Image) {
        if (image.empty()) return {ClipCode::Empty};
        if (image.size() > imageLimit) return {ClipCode::TooLarge};
        return {ClipCode::Image, std::string(image)};
    }
    if (fileList && !hasAddress) return {ClipCode::InvalidFile};
    if (hasAddress || (copy && hasLabel) || (requested == PasteType::Path && !items.empty()))
        return selection(items, copy);
    auto result = plain.text();
    if (requested == PasteType::TextOnly && result.code == ClipCode::Empty && !image.empty())
        return {ClipCode::NeedsTransfer};
    return result;
}
} // namespace

std::string packDrop(uint32_t id) {
    // Ask Finder only for the destination. Real names and contents stay
    // local until the user approves the transfer in the review dialog.
    std::string raw;
    appendNumber(raw, 1);
    appendField(raw, "public.file-url");
    appendNumber(raw, 0);
    appendNumber(raw, 1);
    appendField(raw, "com.apple.ostype");
    appendField(raw, "furl");
    appendField(raw, "file:///CorgiDesk/0/Item");
    uLongf length = compressBound(raw.size());
    std::string data(length, '\0');
    if (compress2(reinterpret_cast<Bytef*>(data.data()), &length,
                  reinterpret_cast<const Bytef*>(raw.data()), raw.size(), Z_BEST_SPEED) != Z_OK)
        throw std::runtime_error("Mac drop request compression failed");
    std::string packet;
    appendNumber(packet, 0x20000000);
    appendNumber(packet, id);
    appendNumber(packet, uint32_t(raw.size()));
    appendNumber(packet, length);
    packet.append(data, 0, length);
    return packet;
}

std::string packText(std::string_view normalized, PasteType type) {
    bool image = type == PasteType::Image;
    if (normalized.empty() || normalized.size() > (image ? imageLimit : clipLimit))
        throw std::invalid_argument("Invalid Apple clipboard length");
    std::string prefix;
    appendNumber(prefix, 1);
    appendField(prefix, image ? "public.png" : utf8);
    appendNumber(prefix, 0);
    appendNumber(prefix, 0);
    appendNumber(prefix, uint32_t(normalized.size()));

    // Compress the prefix and payload directly behind the packet header.
    // Screen Sharing expects one sync flush and no end block.
    const auto size = uint32_t(prefix.size() + normalized.size());
    constexpr size_t header = 16;
    std::string packet(header + compressBound(size) + 8, '\0');
    z_stream stream{};
    if (deflateInit(&stream, image ? Z_BEST_SPEED : Z_BEST_COMPRESSION) != Z_OK)
        throw std::runtime_error("Apple clipboard compression initialization failed");
    stream.next_out = reinterpret_cast<Bytef*>(packet.data() + header);
    stream.avail_out = uInt(packet.size() - header);
    auto compress = [&](std::string_view bytes, int flush) {
        stream.next_in = reinterpret_cast<const Bytef*>(bytes.data());
        stream.avail_in = uInt(bytes.size());
        return deflate(&stream, flush) == Z_OK && !stream.avail_in && stream.avail_out;
    };
    const bool ok = compress(prefix, Z_NO_FLUSH) && compress(normalized, Z_SYNC_FLUSH);
    deflateEnd(&stream);
    if (!ok) throw std::runtime_error("Apple clipboard compression failed");
    packet.resize(header + stream.total_out);
    packet[0] = 0x1f;
    std::string lengths;
    appendNumber(lengths, size);
    appendNumber(lengths, uint32_t(stream.total_out));
    packet.replace(8, lengths.size(), lengths);
    return packet;
}

ClipResult unpackText(std::string_view compressed, uint32_t size, PasteType type, std::string_view expected) {
    auto limit = type == PasteType::Image ? imageArchiveLimit : archiveLimit;
    if (size > limit || compressed.size() > limit) return {ClipCode::TooLarge};
    if (!size && compressed.empty()) return {ClipCode::Empty};
    if (compressed.empty()) return {ClipCode::Invalid};

    std::string raw(size + 1, '\0');
    z_stream stream{};
    if (inflateInit(&stream) != Z_OK) return {ClipCode::Invalid};
    stream.next_in = reinterpret_cast<const Bytef*>(compressed.data());
    stream.avail_in = uInt(compressed.size());
    stream.next_out = reinterpret_cast<Bytef*>(raw.data());
    stream.avail_out = uInt(raw.size());
    const int status = inflate(&stream, Z_SYNC_FLUSH);
    inflateEnd(&stream);
    const bool flushed = status == Z_OK && compressed.ends_with(std::string_view("\0\0\xff\xff", 4));
    if ((!flushed && status != Z_STREAM_END) || stream.avail_in || stream.total_out != size)
        return {ClipCode::Invalid};
    try {
        return extract(std::string_view(raw.data(), size), type, expected);
    } catch (const Malformed&) {
        return {ClipCode::Invalid};
    }
}

} // namespace fit::apple
