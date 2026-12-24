#include "apple_session.hpp"
#include "platform.hpp"
#include "session.hpp"
#include "transfer_paths.hpp"

#include <bit>

namespace fit::apple {

bool Session::supports(unsigned code) const {
    return code < 128 && (commands[code / 8] & (0x80 >> (code % 8))) != 0;
}

void Session::viewerInfo(Buffer& out) const {
    if (!supports(33)) return;
    out.writeU16(0x2100);
    out.writeU16(62);
    out.writeU16(1);
    // Standard viewer compatibility profile (app id, app and OS versions).
    for (auto n : {2, 6, 1, 0, 15, 0, 0}) out.writeU32(n);
    uint8_t receive[32]{};
    receive[0] = 0xa0; // desktop updates and bell
    receive[2] = 0x08; // status (20)
    if (clipboard) receive[3] = 0x01; // packed pasteboard (31)
#ifdef CORGIDESK_FILES
    if (clipboard && supports(18) && supports(34)) {
        receive[4] = 0x20; // file transfer
        if (supports(16) && supports(32)) receive[3] |= 0x02; // drop destination (30)
    }
#endif
    out.writeBytes(receive, sizeof(receive));
    // No automatic pasteboard subscription. Fetch only on local user action.
}

bool Session::readInit(Buffer& in, Buffer& out, bool advertiseClipboard, bool viewOnly) {
    if (step == Step::Init) {
        if (!in.hasData(24)) return false;
        const auto length = in.peekU32(20);
        if (length > 1024 * 1024) throw Failure::Protocol;
        if (!in.hasData(24 + length)) return false;
        width = in.readU16();
        height = in.readU16();
        in.skip(20); // Default pixel format and extension length
        if (length < 22 || in.readU16() != 0) throw Failure::AppleRequired;
        const auto flags = in.readU32();
        in.readBytes(commands, sizeof(commands));
        in.skip(length - 22);
        if (std::ranges::all_of(commands, [](auto byte) { return byte == 0; }))
            throw Failure::AppleRequired;
        // Reject before console selection or advertising clipboard capabilities.
        if (!supports(18)) throw Failure::EncryptionRequired;
        // Some Macs omit command 11 from the bitmap but support packed clipboard (31).
        clipboard = advertiseClipboard && supports(31);
        step = (flags & 4) ? Step::Selection : Step::Ready;
    }
    while (step != Step::Ready) {
        if (!in.hasData(2)) return false;
        const auto length = in.peekU16();
        if (!in.hasData(2 + length)) return false;
        in.skip(2);
        if (step == Step::Selection) {
            if (length < 10 || in.readU16() != 1) throw Failure::Protocol;
            const auto flags = in.readU32();
            in.skip(length - 6);
            // Share only the authorized console. Never start another login.
            if (!(flags & 2)) throw Failure::AppleSession;
            out.writeU16(72);
            out.writeU16(1);
            out.pad(4);
            out.writeU16(0x0100);
            static constexpr uint8_t viewerName[64] = "CorgiDesk";
            out.writeBytes(viewerName, sizeof(viewerName));
            step = Step::Result;
        } else {
            if (length < 3 || in.readU16() != 1) throw Failure::Protocol;
            if (in.readU8() != 0) throw Failure::AppleSession;
            in.skip(length - 3);
            step = Step::Ready;
        }
    }
    viewerInfo(out);
    setMode(out, viewOnly);
    return true;
}

void Session::setMode(Buffer& out, bool viewOnly) const {
    if (!supports(10)) return;
    out.writeU32(viewOnly ? 0x0a000000 : 0x0a000001);
}

void Session::pushUpdates(Buffer& out, int w, int h, uint32_t interval) const {
    out.writeU32(0x09000001);
    out.writeU32(interval);
    out.writeU32(0);
    out.writeU16(w);
    out.writeU16(h);
}

void Session::setDisplay(Buffer& out, uint32_t id) const {
    out.writeU8(13);
    out.writeU8(id == 0);
    out.writeU16(0);
    out.writeU32(id);
}

void Session::setScale(Buffer& out, double scale) const {
    auto bits = std::bit_cast<uint64_t>(scale);
    out.writeU16(0x0800);
    out.writeU32(bits >> 32);
    out.writeU32(uint32_t(bits));
}

void Session::scroll(Buffer& out, int x, int y, int dx, int dy) const {
    out.writeU32(0x17000036); // Event2, 54-byte payload
    out.writeU32(0x0001000b); // version 1, scroll wheel
    for (int distance : {dx, dy, 0}) out.writeU16(uint16_t(distance / 10));
    for (int distance : {dx, dy, 0}) out.writeU32(uint32_t(int64_t(distance) * 65536 / 10));
    for (int distance : {dx, dy, 0}) out.writeU32(uint32_t(distance));
    out.writeU32(0); // no gesture or momentum phase for a Windows wheel
    out.writeU32(0);
    out.writeU32(1);
    out.writeU32(2); // continuous points
    out.writeU16(x);
    out.writeU16(y);
}

void Session::cancel() {
    pending = pendingDrop = 0;
    eraseBytes(expected.data(), expected.size());
    expected.clear();
}

void Session::drop(Buffer& out, uint32_t id) {
    cancel();
    auto packet = packDrop(id);
    out.writeBytes(reinterpret_cast<const uint8_t*>(packet.data()), packet.size());
    pendingDrop = id;
}

static ClipResult dropDirectory(std::string path) {
    if (path.ends_with('/')) path.pop_back();
    if (!path.starts_with('/') || path.find('\\') != path.npos || !validMacPath(path))
        return {ClipCode::InvalidFile};
    // Keep the reviewed path on one line and prevent text direction overrides.
#ifdef _WIN32
    for (auto c : toWindows(path)) {
#else
    for (auto p = path.c_str(); *p; p = g_utf8_next_char(p)) {
        auto c = g_utf8_get_char(p);
#endif
        if (c < 32 || (c >= 0x7f && c < 0xa0) || (c >= 0x2028 && c <= 0x202e) ||
            (c >= 0x2066 && c <= 0x2069)) return {ClipCode::InvalidFile};
    }
    return {ClipCode::DropTarget, std::move(path)};
}

void Session::request(Buffer& out, uint32_t id, std::string upload, PasteType type) {
    cancel();
    requested = type;
    if (!upload.empty()) {
        auto packet = packText(upload, type);
        out.writeBytes(reinterpret_cast<const uint8_t*>(packet.data()), packet.size());
        expected = std::move(upload);
    }
    // Upload has no acknowledgement. Read it back before permitting Cmd+V.
    pending = id;
    out.writeU32(0x0b000000);
    out.writeU32(id);
}

Session::Read Session::readMessage(Buffer& in, std::optional<ClipResult>& reply) {
    if (discard) {
        const auto n = std::min(discard, 64u * 1024);
        if (!in.hasData(n)) return Read::Incomplete;
        in.skip(n);
        discard -= n;
        return Read::Consumed;
    }
    if (!in.hasData(1)) return Read::Incomplete;
    const auto type = *in.peek(1);
    if (type == 0x14) {
        // Honor the Mac user's disconnect. A pasteboard-change notice alone
        // must never initiate a transfer.
        if (!in.hasData(4)) return Read::Incomplete;
        const auto length = in.peekU16(2);
        if (!in.hasData(4 + length)) return Read::Incomplete;
        in.skip(4);
        if (length == 4) {
            if (in.readU32() == 0x00010001) throw Failure::RemoteEnded;
        } else in.skip(length);
        return Read::Consumed;
    }
    if (type == 0x51) {
        if (!in.hasData(3)) return Read::Incomplete;
        in.skip(1);
        discard = in.readU16(); // Session metadata
        return Read::Consumed;
    }
    if (type == 0x1e || type == 0x20) {
        // Only a matching FileRequest can identify the folder. Opposite-
        // direction drag data is never unpacked or placed on the clipboard.
        const unsigned header = type == 0x1e ? 12 : 16;
        if (!in.hasData(header)) return Read::Incomplete;
        const auto size = in.peekU32(header - 4);
        if (size > 100u * 1024 * 1024) throw Failure::Protocol;
        bool matches = type == 0x1e && pendingDrop && pendingDrop == in.peekU32(4);
        if (!matches || size > 1023) {
            in.skip(header);
            discard = size;
            if (matches) {
                cancel();
                reply = ClipResult{ClipCode::InvalidFile};
            }
            return Read::Consumed;
        }
        if (!in.hasData(header + size)) return Read::Incomplete;
        reply = dropDirectory(std::string(reinterpret_cast<const char*>(in.peek(size, header)), size));
        in.skip(header + size);
        cancel();
        return Read::Consumed;
    }
    if (type != 0x1f) return Read::Standard;
    if (!in.hasData(16)) return Read::Incomplete;
    const auto id = in.peekU32(4);
    const auto size = in.peekU32(8);
    const auto compressed = in.peekU32(12);
    if (compressed > 100u * 1024 * 1024) throw Failure::Protocol;
    auto limit = requested == PasteType::Image ? imageArchiveLimit : archiveLimit;
    if (!pending || id != pending || size > limit || compressed > limit) {
        in.skip(16);
        discard = compressed;
        if (pending && id == pending) {
            reply = ClipResult{ClipCode::TooLarge};
            cancel();
        }
        return Read::Consumed;
    }
    if (!in.hasData(16 + compressed)) return Read::Incomplete;
    in.skip(16);
    auto data = reinterpret_cast<const char*>(in.peek(compressed));
    reply = unpackText({data, compressed}, size, requested);
    in.skip(compressed);
    if (!expected.empty() && reply->code == ClipCode::Text)
        reply = ClipResult{reply->text == expected ? ClipCode::Sent : ClipCode::Mismatch};
    if (!expected.empty() && reply->code == ClipCode::Image)
        reply = ClipResult{reply->text == expected ? ClipCode::ImageSent : ClipCode::Mismatch};
    cancel();
    return Read::Consumed;
}

} // namespace fit::apple
