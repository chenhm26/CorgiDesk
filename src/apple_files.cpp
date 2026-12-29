#include "apple_files.hpp"
#include "session.hpp"
#include "clipboard_files.hpp"
#include <array>
#include <cstring>

namespace fit::apple {
namespace {
bool validName(std::string_view name) {
    return !name.empty() && name.size() <= 1024 && name != "." && name != ".." &&
           name.find_first_of("/\\:\r\n") == name.npos &&
           checkedText(std::string(name)).code == ClipCode::Text;
}

void write(Buffer& out, std::string_view data) {
    out.writeBytes(reinterpret_cast<const uint8_t*>(data.data()), data.size());
}

uint64_t number(std::string_view data, size_t offset, size_t width) {
    if (data.size() < offset + width) throw ClipCode::Invalid;
    uint64_t n = 0;
    for (unsigned char c : data.substr(offset, width)) n = n * 256 + c;
    return n;
}

// Mac UTCDateTime counts seconds since 1904, with a 16-bit fraction.
// FILETIME counts 100 ns intervals since 1601. Both clocks are UTC.
constexpr uint64_t ticksPerSecond = 10'000'000;
constexpr uint64_t macEpoch = 9'561'628'800 * ticksPerSecond;

uint64_t macDate(FILETIME value) {
    auto ticks = (uint64_t(value.dwHighDateTime) << 32) | value.dwLowDateTime;
    if (ticks <= macEpoch || ticks > INT64_MAX) return 0;
    ticks -= macEpoch;
    auto fraction = ((ticks % ticksPerSecond) * 65536 + ticksPerSecond / 2) / ticksPerSecond;
    return (ticks / ticksPerSecond << 16) + fraction;
}

FILETIME windowsDate(uint64_t date) {
    auto seconds = date >> 16;
    auto base = macEpoch + ((date & 0xffff) * ticksPerSecond + 32768) / 65536;
    if (!date || seconds > (INT64_MAX - base) / ticksPerSecond) return {};
    auto ticks = base + seconds * ticksPerSecond;
    return {DWORD(ticks), DWORD(ticks >> 32)};
}

void writeDates(Buffer& out, const UploadItem& entry) {
    auto created = macDate(entry.created);
    auto modified = macDate(entry.modified);
    if (!created && !modified) {
        FILETIME now{};
        GetSystemTimeAsFileTime(&now);
        modified = macDate(now);
    }
    if (!created) created = modified;
    if (!modified) modified = created;
    // Creation, content modification, attribute modification, access, backup.
    for (auto value : {created, modified, modified, modified, uint64_t{0}}) {
        out.writeU32(uint32_t(value >> 32));
        out.writeU32(uint32_t(value));
    }
}
} // namespace

Files::~Files() { reset(); }

void Files::reset() {
    state = State::Idle;
    if (stream.state) inflateEnd(&stream);
    stream = {};
    if (file && !destination.empty()) {
        FILE_DISPOSITION_INFO discard{TRUE};
        SetFileInformationByHandle(file.get(), FileDispositionInfo, &discard, sizeof(discard));
    }
    file.reset();
    parents.clear();
    tree.reset();
    if (receipt && !destination.empty() && !staging.empty() &&
        GetFileAttributesW(staging.c_str()) != INVALID_FILE_ATTRIBUTES) {
        receipt->name = std::move(staging);
        receipt->stage = FileReceipt::Residue;
    }
    staging.clear();
    receipt.reset();
    rootName.clear();
    currentName.clear();
    destination.clear();
    plan.reset();
    verifiedBlock.clear();
    cache.reset();
    items = itemCount = filesLeft = foldersLeft = 0;
    offset = remaining = total = id = 0;
}

void Files::header(Buffer& out, int command, size_t length) {
    out.writeU16(0x2200);
    out.writeU32(8 + length);
    out.writeU16(1);
    out.writeU16(command);
    out.writeU32(id);
}

void Files::cancel(Buffer& out) {
    if (state != State::Idle) {
        header(out, 5, 0);
        reset();
    }
}

void Files::upload(Buffer& out, uint32_t tx, const std::wstring& source, const std::string& directory,
                   std::shared_ptr<const UploadPlan> prepared, std::shared_ptr<FileReceipt> result) {
    if (state != State::Idle) throw ClipCode::Busy;
    if (!validMacPath(directory)) throw ClipCode::Invalid;
    if (!prepared) prepared = scanUpload(source);
    if (prepared->items.empty() || prepared->items.front().path != source) throw ClipCode::Invalid;
    plan = std::move(prepared);
    receipt = std::move(result);
    total = plan->bytes;
    itemCount = plan->items.size();
    id = tx;
    state = State::Sending;
    header(out, 2, 11 + directory.size());
    out.pad(8);
    out.writeU16(directory.size());
    write(out, directory);
    out.writeU8(0);

    header(out, 100, 52);
    out.writeU32(plan->directories ? 0 : 1);
    out.pad(4);
    auto count = [&](uint64_t n) {
        out.writeU32(uint32_t(n >> 32));
        out.writeU32(uint32_t(n));
    };
    count(total);
    count(total);
    count(itemCount - plan->directories);
    count(0);
    count(plan->directories);
    out.pad(4);
}

void Files::sendChunk(Buffer& out) {
    if (!sending()) return;
    // Yield after each header or data block, including in a tree of empty files.
    if (!remaining && items < itemCount) {
        const auto& entry = plan->items[items];
        auto opened = entry.reopen();
        currentName = !entry.depth && !plan->alternateName.empty() ?
            plan->alternateName : entry.path.substr(entry.path.rfind(L'\\') + 1);
        auto name = fromWindows(currentName).text;
        if (!validName(name)) throw ClipCode::Invalid;
        // macOS creates the file on receipt of its name, even if we cancel
        // before sending data. Check the first block before that can happen.
        if (entry.size) entry.readVerifiedBlock(opened.get(), 0, verifiedBlock);
        header(out, 101, 105 + name.size());
        out.writeU8(entry.directory ? 2 : 1);
        out.pad(45);
        out.writeU32(uint32_t(entry.size));
        writeDates(out, entry);
        out.writeU16(entry.directory ? 0x10 : 0);
        out.writeU16(entry.depth);
        out.writeU16(entry.directory ? 0040755 : 0100644);
        out.writeU32(0x7e);
        out.writeU16(name.size());
        out.writeU16(0);
        write(out, name);
        out.writeU8(0);
        ++items;
        remaining = entry.size;
        if (remaining) file = std::move(opened);
    } else if (remaining) {
        // A queued file may change after review. Send only the bytes verified
        // against the scan and keep yielding after each 32 KiB wire packet.
        const auto& entry = plan->items[items - 1];
        auto position = entry.size - remaining;
        auto within = position % UploadItem::blockSize;
        if (position && !within) entry.readVerifiedBlock(file.get(), position, verifiedBlock);
        auto n = DWORD(std::min<size_t>(32768, verifiedBlock.size() - within));
        header(out, 102, 4 + n);
        out.writeU32(n);
        out.writeBytes(verifiedBlock.data() + within, n);
        offset += n;
        remaining -= n;
        if (!remaining) file.reset();
    }
    if (!remaining && items == itemCount) {
        header(out, 104, 4);
        out.writeU32(0);
        state = State::Ack;
        if (receipt) receipt->stage = FileReceipt::Sent;
    }
}

void Files::download(Buffer& out, uint32_t tx, const std::string& path, std::wstring target,
                     std::shared_ptr<ClipboardFiles> keepAlive, std::shared_ptr<FileReceipt> result) {
    if (state != State::Idle) throw ClipCode::Busy;
    if (!localTransferPath(target) || !validMacPath(path) ||
        !validName(path.substr(path.rfind('/') + 1))) throw ClipCode::Invalid;
    if (GetFileAttributesW(target.c_str()) != INVALID_FILE_ATTRIBUTES) throw ClipCode::Exists;
    rootName = toWindows(path.substr(path.rfind('/') + 1));
    destination = std::move(target);
    cache = std::move(keepAlive);
    receipt = std::move(result);
    state = State::Summary;
    id = tx;
    header(out, 1, 11 + path.size());
    out.writeU32(1);
    out.writeU32(0);
    out.writeU16(path.size());
    write(out, path);
    out.writeU8(0);
}

void Files::summary(std::string_view data) {
    total = number(data, 8, 8);
    filesLeft = number(data, 24, 8);
    foldersLeft = number(data, 40, 8);
    if (filesLeft > treeLimit || foldersLeft > treeLimit - filesLeft) throw ClipCode::TreeLimit;
    if (!foldersLeft && filesLeft != 1) throw ClipCode::Invalid;
    if (total > filesLeft * fileLimit) throw ClipCode::TooLarge;
    itemCount = filesLeft + foldersLeft;
    auto parent = destination.substr(0, destination.rfind(L'\\') + 1);
    ULARGE_INTEGER available{};
    if (!GetDiskFreeSpaceExW(parent.c_str(), &available, nullptr, nullptr)) throw ClipCode::Failed;
    if (total > available.QuadPart) throw ClipCode::DiskSpace;
    state = State::Item;
}

void Files::item(std::string_view data) {
    auto kind = number(data, 0, 1);
    if ((kind != 1 && kind != 2) || number(data, 34, 8)) throw ClipCode::Unsupported;
    auto depth = number(data, 92, 2);
    auto length = number(data, 100, 2);
    // Some Macs append metadata after the name's NUL. It is never part of the name.
    auto end = 104 + length;
    if (data.size() < end || (data.size() > end && data[end] != '\0') ||
        !validName(data.substr(104, length))) throw ClipCode::Invalid;
    if (depth > depthLimit) throw ClipCode::TreeLimit;
    if (depth > parents.size() || (!depth && items) || items >= itemCount) throw ClipCode::Invalid;

    auto name = toWindows(data.substr(104, length));
    currentName = name;
    auto size = number(data, 42, 8);
    if (size > fileLimit) throw ClipCode::TooLarge;
    if (size > total - offset || (kind == 2 && size)) throw ClipCode::Invalid;
    finishFolders(depth);
    Dates dates{windowsDate(number(data, 50, 8)), windowsDate(number(data, 58, 8))};
    std::wstring path;
    if (depth) {
        auto& parent = parents.back();
        if (!parent.names.insert(nameKey(name)).second) throw ClipCode::Exists;
        path = parent.path + L"\\" + name;
    } else {
        if (name != rootName && nameKey(name) != nameKey(rootName)) throw ClipCode::Invalid;
        if ((kind == 2) != bool(foldersLeft)) throw ClipCode::Invalid;
    }
    ++items;
    if (kind == 2) {
        if (!foldersLeft) throw ClipCode::Invalid;
        --foldersLeft;
        DiskHandle child;
        if (depth) child = tree->directory(path);
        else {
            tree = std::make_unique<StagedTree>(destination);
            path = tree->path();
            staging = path;
        }
        parents.push_back({std::move(path), {}, std::move(child), dates});
    } else {
        if (!filesLeft) throw ClipCode::Invalid;
        --filesLeft;
        remaining = size;
        fileDates = dates;
        beginWrite(std::move(path));
        if (remaining) state = State::Data;
        else finishItem();
    }
}

void Files::beginWrite(std::wstring path) {
    if (!tree) {
        path = destination.substr(0, destination.rfind(L'\\') + 1) + L".corgidesk-" +
               std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(id) + L".part";
    }
    if (!localTransferPath(path)) throw ClipCode::Invalid;
    auto raw = CreateFileW(path.c_str(), GENERIC_WRITE | DELETE | FILE_READ_ATTRIBUTES, 0, nullptr, CREATE_NEW,
                           FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (raw == INVALID_HANDLE_VALUE)
        throw GetLastError() == ERROR_FILE_EXISTS ? ClipCode::Exists : ClipCode::Failed;
    file.reset(raw);
    if (!tree) staging = path;
    if (GetFileType(raw) != FILE_TYPE_DISK) throw ClipCode::Failed;
    if (tree) tree->record(path, raw);
}

void Files::Dates::apply(HANDLE target) const {
    auto present = [](const FILETIME& date) {
        return date.dwLowDateTime || date.dwHighDateTime ? &date : nullptr;
    };
    auto birth = present(created), write = present(modified);
    if ((birth || write) && !SetFileTime(target, birth, nullptr, write))
        throw ClipCode::Failed;
}

void Files::finishFolders(size_t depth) {
    // Adding children changes a directory's write time. Stamp it only when
    // leaving that subtree, while we still own the original directory handle.
    while (parents.size() > depth) {
        auto& folder = parents.back();
        folder.dates.apply(folder.handle ? folder.handle.get() : tree->rootHandle());
        parents.pop_back();
    }
}

void Files::finishItem() {
    if (!FlushFileBuffers(file.get())) throw ClipCode::Failed;
    fileDates.apply(file.get());
    if (tree) file.reset();
    state = State::Item;
}

void Files::writeChunk(bool compressed, std::string_view data) {
    size_t n = number(data, compressed ? 2 : 0, 4);
    if (n > 65536 || !n || n > remaining) throw ClipCode::Invalid;
    std::array<Bytef, 65537> decoded;
    const void* bytes = data.data() + 4;
    if (compressed) {
        if (number(data, 0, 2) != 1 || number(data, 6, 4) != data.size() - 10) throw ClipCode::Invalid;
        if (!stream.state && inflateInit(&stream) != Z_OK) throw ClipCode::Failed;
        stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data() + 10));
        stream.avail_in = data.size() - 10;
        stream.next_out = decoded.data();
        stream.avail_out = n + 1; // Detect output beyond the declared length.
        int rc = inflate(&stream, Z_SYNC_FLUSH);
        if ((rc != Z_OK && rc != Z_STREAM_END) || stream.avail_in || stream.avail_out != 1)
            throw ClipCode::Invalid;
        bytes = decoded.data();
    } else if (n + 4 != data.size()) throw ClipCode::Invalid;
    DWORD written{};
    if (!WriteFile(file.get(), bytes, DWORD(n), &written, nullptr) || written != n) throw ClipCode::Failed;
    offset += n;
    remaining -= n;
    if (!remaining) finishItem();
}

void Files::publish() {
    if (filesLeft || foldersLeft || offset != total || !items) throw ClipCode::Invalid;
    if (tree) {
        finishFolders(0);
        tree->publish(destination, bool(cache));
        if (cache) cache->retain(std::move(tree));
    } else {
        renameNew(file.get(), destination);
        if (cache) cache->recordFile(destination, file.get());
    }
    destination.clear();
}

void Files::consume(uint16_t command, std::string_view data, std::optional<ClipResult>& reply) {
    if (command == 300) return;
    if (command == 200 && (state == State::Ack || sending())) {
        if (number(data, 0, 2) || sending()) {
            if (receipt) receipt->stage = FileReceipt::Pending;
            throw ClipCode::Failed;
        }
        reply = ClipResult{ClipCode::FileSent};
        if (data.size() >= 4) {
            auto n = number(data, 2, 2);
            if (n <= data.size() - 4 && validName(data.substr(4, n))) reply->text = data.substr(4, n);
        }
    } else if (command == 100 && state == State::Summary) summary(data);
    else if (command == 101 && state == State::Item) item(data);
    else if ((command == 102 || command == 103) && state == State::Data) writeChunk(command == 103, data);
    else if (command == 104 && state == State::Item &&
             (data.empty() || (data.size() == 4 && !number(data, 0, 4)))) {
        publish();
        reply = ClipResult{ClipCode::File};
    } else throw ClipCode::Failed;
    if (reply) {
        if (receipt) {
            receipt->name = toWindows(reply->text);
            receipt->stage = FileReceipt::Complete;
        }
        reset();
    }
}

bool Files::read(Buffer& in, Buffer& out, std::optional<ClipResult>& reply) {
    if (!in.hasData(6)) return false;
    size_t size = in.peekU32(2);
    if (size < 8 || size > 81920) throw Failure::Protocol;
    if (!in.hasData(6 + size)) return false;
    in.skip(6);
    int version = in.readU16(), command = in.readU16();
    auto tx = in.readU32();
    size -= 8;
    if (state != State::Idle && tx == id) {
        try {
            if (version != 1) throw ClipCode::Unsupported;
            consume(command, {reinterpret_cast<const char*>(in.peek(size)), size}, reply);
        } catch (ClipCode error) {
            cancel(out);
            reply = ClipResult{error};
        }
    }
    in.skip(size);
    return true;
}
} // namespace fit::apple
