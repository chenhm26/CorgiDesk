#include "apple_clip.hpp"
#include "apple_session.hpp"

#include <zlib.h>
#include <iostream>
#include <random>
#include <stdexcept>

using namespace fit;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

static std::string number(uint32_t n) {
    return {char(n >> 24), char(n >> 16), char(n >> 8), char(n)};
}

static std::string field(std::string bytes) {
    return number(bytes.size()) + bytes;
}

static std::string flavor(std::string name, std::string data) {
    return field(name) + number(0) + number(0) + field(data);
}

static std::string compressedArchive(const std::string& raw) {
    uLongf size = compressBound(raw.size());
    std::string compressed(size, '\0');
    CHECK(compress2(reinterpret_cast<Bytef*>(compressed.data()), &size,
                    reinterpret_cast<const Bytef*>(raw.data()), raw.size(), 6) == Z_OK);
    compressed.resize(size);
    return compressed;
}

static ClipResult decode(const std::string& raw, int delta = 0, PasteType type = PasteType::Text) {
    return apple::unpackText(compressedArchive(raw), raw.size() + delta, type);
}

static void unicode() {
    const std::string text = "你好 Mac\n🙂";
    auto packet = apple::packText(text);
    CHECK(packet.substr(0, 8) == number(0x1f000000) + number(0));
    CHECK(packet.substr(8, 4) == number(42 + text.size()));
    CHECK(packet.substr(12, 4) == number(packet.size() - 16));
    CHECK(packet.ends_with(number(0xffff)));
    CHECK(apple::unpackText(packet.substr(16), 42 + text.size()).text == text);
    packet.pop_back();
    CHECK(apple::unpackText(packet.substr(16), 42 + text.size()).code == ClipCode::Invalid);

    auto rich = number(2) + field("public.rtf") + number(0) + number(1)
              + field("tag") + field("value") + field("not plain text");
    auto mixed = rich + flavor("public.utf8-plain-text", "Ä\r\n中文🙂");
    CHECK(decode(mixed).text == "Ä\n中文🙂");
    CHECK(decode(number(1) + flavor("public.utf16-plain-text", "\xfe\xff\x4e\x2d")).text == "中");
    CHECK(decode(number(1) + flavor("public.utf16-plain-text", "\xff\xfe\x2d\x4e")).text == "中");
    CHECK(decode(number(1) + flavor("public.utf16-plain-text", "\xd8\x3d\xde\x42")).text == "🙂");
    CHECK(decode(number(1) + flavor("public.utf16-plain-text", "\xd8\x3d")).code == ClipCode::Invalid);
    CHECK(decode(number(1) + flavor("public.png", "pixels")).code == ClipCode::Empty);
    CHECK(decode(number(0)).code == ClipCode::Empty);
}

static void paths() {
    auto item = [](std::string url) { return number(1) + flavor("public.file-url", url); };
    auto first = item("file:///Users/test/one%20two");
    auto result = decode(first + item("file://localhost/Users/test/三.txt"), 0, PasteType::Path);
    CHECK(result.code == ClipCode::Path);
    CHECK((result.paths == std::vector<std::string>{"/Users/test/one two", "/Users/test/三.txt"}));
    CHECK(decode(first + item("file://other/private"), 0, PasteType::Path).code == ClipCode::Invalid);
    CHECK(decode(first + item("file:///a%00b"), 0, PasteType::Path).code == ClipCode::Invalid);
    CHECK(decode(first, 0, PasteType::Text).code == ClipCode::Empty);
    auto plain = decode(number(1) + flavor("public.plain-text", "~/one"), 0, PasteType::Path);
    CHECK(plain.paths == std::vector<std::string>{"~/one"});
}

static void textSharing() {
    auto read = [](const std::string& raw) { return decode(raw, 0, PasteType::TextOnly); };
    auto plain = flavor("public.utf8-plain-text", "/Users/test/report.txt");
    CHECK(read(number(1) + plain).text == "/Users/test/report.txt");
    CHECK(read(number(2) + plain + flavor("public.rtf", "styled")).text == "/Users/test/report.txt");
    CHECK(read(number(2) + plain + flavor("public.png", "bitmap")).text == "/Users/test/report.txt");
    for (const auto& file : {flavor("public.file-url", "file:///test"), flavor("public.url", "file:///test"),
                             flavor("NSFilenamesPboardType", "path"), flavor("com.apple.icns", "icon")}) {
        auto result = read(number(2) + plain + file);
        CHECK(result.code == ClipCode::NeedsTransfer && result.paths.empty() && result.text.empty());
        CHECK(read(number(1) + plain + number(1) + file).code == ClipCode::NeedsTransfer);
    }
    CHECK(read(number(1) + flavor("public.png", "bitmap")).code == ClipCode::NeedsTransfer);
}

static void copyShortcut() {
    auto copy = [](const std::string& raw) { return decode(raw, 0, PasteType::Copy); };
    auto label = flavor("public.utf8-plain-text", "Installer.dmg");
    auto address = flavor("public.file-url", "file:///Users/test/Downloads/Installer.dmg");
    auto url = flavor("public.url", "file:///Users/test/Downloads/Installer.dmg");
    auto first = number(3) + label + url + address;
    auto second = number(1) + flavor("public.file-url", "file:///Users/test/%E4%B8%89.txt");
    auto files = copy(first + second);
    CHECK(files.code == ClipCode::Path && files.text.empty());
    CHECK((files.paths == std::vector<std::string>{"/Users/test/Downloads/Installer.dmg", "/Users/test/三.txt"}));
    CHECK(decode(first).text == "Installer.dmg"); // Explicit text-only F6.
    auto icon = flavor("com.apple.icns", "icns" + std::string(517118, 'x'));
    auto finder = number(2) + label + icon;
    auto selected = copy(finder);
    CHECK(selected.code == ClipCode::FinderName);
    CHECK(selected.text == "Installer.dmg" && selected.paths.empty());
    CHECK(copy(number(2) + flavor("public.utf8-plain-text", "/a") + icon).code == ClipCode::InvalidFile);
    CHECK(decode(finder).text == "Installer.dmg"); // F6 stays text-only.
    CHECK(copy(number(1) + label).code == ClipCode::Text);
    CHECK(copy(number(1) + label + number(1) + icon).code == ClipCode::Text);
    CHECK(copy(number(2) + label + flavor("com.apple.icns", "")).code == ClipCode::Text);
    CHECK(copy(number(1) + flavor("public.utf8-plain-text", "one.dmg\ntwo.dmg")).code == ClipCode::Text);
    CHECK(copy(number(3) + label + icon + address).code == ClipCode::Path);
    CHECK(copy(number(2) + label + url).paths.size() == 1);
    CHECK(copy(number(1) + flavor("public.plain-text", "/Users/test/file")).code == ClipCode::Text);
    CHECK(copy(number(1) + flavor("public.plain-text", "file:///a")).code == ClipCode::Text);
    CHECK(copy(number(2) + label + flavor("public.url", "https://example.org")).code == ClipCode::Text);
    CHECK(copy(number(2) + label + flavor("public.file-url", "file://other/foo")).code == ClipCode::InvalidFile);
    CHECK(copy(number(2) + label + flavor("public.file-url", "")).code == ClipCode::InvalidFile);
    CHECK(copy(number(2) + label + flavor("NSFilenamesPboardType", "unknown")).code == ClipCode::InvalidFile);
    CHECK(copy(number(1) + flavor("public.file-url", "file:///a/../foo")).code == ClipCode::InvalidFile);
    std::string many;
    for (size_t i = 0; i <= fileCountLimit; ++i) many += second;
    CHECK(copy(many).code == ClipCode::TooMany);
}

static void finderBatch() {
    auto copy = [](std::string data) { return decode(data, 0, PasteType::Copy); };
    auto path = [](std::string data) { return decode(data, 0, PasteType::Path); };
    auto label = [](std::string name) {
        return number(2) + flavor("public.utf8-plain-text", name) + flavor("com.apple.icns", "icon");
    };
    auto a = number(1) + flavor("public.file-url", "file:///Users/test/a.txt");
    auto b = number(1) + flavor("public.url", "file:///Users/test/My%20Folder/");
    std::vector<std::string> expected{"/Users/test/a.txt", "/Users/test/My Folder"};
    CHECK(copy(a + b).paths == expected);
    CHECK(copy(a + number(1) + flavor("public.file-url", "file:///Users/test/dir/")).paths.size() == 2);
    CHECK(copy(a + number(1) + flavor("public.utf8-plain-text", "lost")).code == ClipCode::InvalidFile);
    CHECK(copy(number(2) + flavor("public.url", "file:///x") +
               flavor("public.file-url", "file:///y")).code == ClipCode::InvalidFile);
    auto batch = copy(label("a.txt") + label("My Folder"));
    CHECK(batch.code == ClipCode::FinderName);
    CHECK((batch.paths == std::vector<std::string>{"a.txt", "My Folder"}));
    CHECK(copy(a + label("My Folder")).paths.front() == expected.front());
    CHECK(copy(label("a.txt\nMy Folder")).paths == batch.paths);
    CHECK(copy(label("a.txt") + label("a.txt")).code == ClipCode::InvalidFile);
    auto text = [](std::string data) { return number(1) + flavor("public.utf8-plain-text", data); };
    auto lines = text("/Users/test/a.txt\r\n'/Users/test/My Folder/'\n");
    CHECK(copy(lines).code == ClipCode::Text);
    CHECK(path(lines).paths == expected);
    CHECK(path(text(expected[0]) + text(expected[1])).paths == expected);
    CHECK(path(text("/a\nbad")).code == ClipCode::Invalid);
    CHECK(path(text("/a\n\n/b")).code == ClipCode::Invalid);
    CHECK(path(text("/a\n/a")).code == ClipCode::Invalid);
    CHECK(path(text("/a//b")).code == ClipCode::Invalid);
    CHECK(path(text("/a/./b")).code == ClipCode::Invalid);
    CHECK(path(text("/")).code == ClipCode::Invalid);
    CHECK(path(text("~/")).code == ClipCode::Invalid);
    std::string utf16("\xff\xfe/\0a\0\n\0/\0b\0", 12);
    CHECK(path(number(1) + flavor("public.utf16-plain-text", utf16)).paths.size() == 2);
    std::string large;
    for (int i = 0; i < 256; ++i) large += "/Users/" + std::string(255, 'x') + "/" + std::to_string(i) + "\n";
    CHECK(path(text(large)).paths.size() == 256);
    CHECK(path(text(large + "/last")).code == ClipCode::TooMany);
    CHECK(copy(text(large)).code == ClipCode::TooLarge);
}

static void finderPathList() {
    auto text = [](std::string data) { return number(1) + flavor("public.utf8-plain-text", data); };
    auto paths = [&](std::string data) { return decode(text(data), 0, PasteType::Path); };
    const std::string plain = "/test/01-说明.txt /test/02-empty.bin /test/03-中文目录";
    CHECK((paths(plain).paths == std::vector<std::string>{
        "/test/01-说明.txt", "/test/02-empty.bin", "/test/03-中文目录"}));
    const std::string quoted = "'/test/图 片.bin' '/test/nested A'";
    CHECK((paths(quoted).paths == std::vector<std::string>{"/test/图 片.bin", "/test/nested A"}));
    CHECK((paths("/test/a '/test/b c' /test/d").paths ==
           std::vector<std::string>{"/test/a", "/test/b c", "/test/d"}));
    CHECK(paths("/test/My Folder").paths == std::vector<std::string>{"/test/My Folder"});
    CHECK(paths("'/test/O'Brien Folder'").paths == std::vector<std::string>{"/test/O'Brien Folder"});
    CHECK(paths("'/test/parent /child'").paths == std::vector<std::string>{"/test/parent /child"});
    CHECK(paths("/test/a '/test/a'").code == ClipCode::Invalid);
    CHECK(paths("/test/a '/test/b").code == ClipCode::Invalid);
    CHECK(paths("'/test/a' relative").code == ClipCode::Invalid);
    CHECK(paths("/test/a /test/../b").code == ClipCode::Invalid);
    CHECK(decode(text(plain), 0, PasteType::Copy).code == ClipCode::Text);
    CHECK(decode(text(quoted)).text == quoted);
    std::string large = "/test/0";
    for (size_t i = 1; i < fileCountLimit; ++i) large += " /test/" + std::to_string(i);
    CHECK(paths(large).paths.size() == fileCountLimit);
    CHECK(paths(large + " /test/extra").code == ClipCode::TooMany);
}

static void uploadReadback() {
    using Read = apple::Session::Read;
    apple::Session mac;
    apple::Buffer in, out;
    std::optional<ClipResult> reply;
    auto check = [&](PasteType kind, const std::string& payload, const std::string& raw, ClipCode code) {
        mac.request(out, 17, payload, kind);
        CHECK(out.peekU32() == 0x1f000000 && out.peekU32(out.size() - 8) == 0x0b000000);
        CHECK(out.peekU32(out.size() - 4) == 17);
        out.skip(out.size());
        auto packet = number(0x1f000000) + number(17) + number(raw.size()) + field(compressedArchive(raw));
        const auto start = in.pos();
        in.writeBytes(reinterpret_cast<const uint8_t*>(packet.data()), packet.size() - 1);
        CHECK(mac.readMessage(in, reply) == Read::Incomplete && !reply && in.pos() == start);
        in.writeU8(uint8_t(packet.back()));
        in.writeU8(2); // The next message may share the final record.
        CHECK(mac.readMessage(in, reply) == Read::Consumed && reply);
        CHECK(reply->code == code && reply->text.empty());
        CHECK(in.pos() == start + packet.size() && in.size() == 1 && in.readU8() == 2);
        reply.reset();
    };
    auto png = flavor("public.png", "received");
    auto text = flavor("public.utf8-plain-text", "right");
    check(PasteType::Image, "received", number(1) + png, ClipCode::ImageSent);
    check(PasteType::Image, "different", number(1) + png, ClipCode::Mismatch);
    check(PasteType::Image, "received", number(1) + text + number(1) + png, ClipCode::Mismatch);
    check(PasteType::Text, "right", number(1) + text + number(1) + png, ClipCode::Mismatch);
    check(PasteType::TextOnly, "right", number(1) + text + number(1) + text, ClipCode::Mismatch);
    check(PasteType::Image, "received", number(2) + flavor("public.tiff", "other") + png, ClipCode::ImageSent);
    check(PasteType::Text, "right", number(2) + text + flavor("public.rtf", "formatted"), ClipCode::Sent);
    check(PasteType::Text, "中\n", number(2) + flavor("public.utf8-plain-text", "中\r\n") +
          flavor("public.utf16-plain-text", std::string("\xfe\xff\x4e\x2d\0\n", 6)), ClipCode::Sent);
    check(PasteType::Text, "right", number(2) + text + flavor("public.utf16-plain-text", "\x4e\x2d"), ClipCode::Mismatch);
    check(PasteType::Image, "received", number(2) + flavor("public.png", "other") + png, ClipCode::Mismatch);
    check(PasteType::Text, "right", number(2) + text + flavor("public.utf8-plain-text", "other"), ClipCode::Mismatch);
    check(PasteType::Text, "right", number(2) + text + flavor("public.file-url", "file:///tmp/item"), ClipCode::Mismatch);
}

static void largeImage() {
    using Read = apple::Session::Read;
    std::string data(2 * 1024 * 1024, '\0');
    std::mt19937 bytes(20261229);
    for (auto& byte : data) byte = char(bytes());
    apple::Session mac;
    apple::Buffer in, out;
    std::optional<ClipResult> reply;
    for (unsigned id : {10u, 11u, 12u}) {
        const bool pull = id == 12;
        out.writeU8(2);
        mac.request(out, id, pull ? "" : data, PasteType::Image);
        CHECK(out.readU8() == 2);
        if (!pull) {
            CHECK(out.peekU32(12) > 1024 * 1024 && out.peekU32(12) == out.size() - 24);
            in.writeU32(out.peekU32());
            in.writeU32(id);
            in.writeBytes(out.peek(out.size() - 16, 8), out.size() - 16);
        } else {
            auto packet = apple::packText(data, PasteType::Image);
            packet.replace(4, 4, number(id));
            in.writeBytes(reinterpret_cast<const uint8_t*>(packet.data()), packet.size());
        }
        out.skip(out.size());
        in.writeU32(0x12345678);
        if (id == 10) mac.cancel();
        while (in.size() > 4) CHECK(mac.readMessage(in, reply) == Read::Consumed);
        CHECK(in.readU32() == 0x12345678);
        if (id == 10) CHECK(!reply);
        if (id == 11) CHECK(reply && reply->code == ClipCode::ImageSent && reply->text.empty());
        if (pull) CHECK(reply && reply->code == ClipCode::Image && reply->text == data);
        reply.reset();
    }
}

static void dropTarget() {
    apple::Session mac;
    apple::Buffer in, out;
    std::optional<ClipResult> reply;
    auto feed = [&](std::string_view data) {
        in.writeBytes(reinterpret_cast<const uint8_t*>(data.data()), data.size());
        return mac.readMessage(in, reply);
    };
    auto target = [](unsigned id, const std::string& path) {
        return number(0x1e000000) + number(id) + field(path);
    };
    using Read = apple::Session::Read;
    mac.drop(out, 17);
    CHECK(out.peekU32() == 0x20000000 && out.peekU32(4) == 17 && out.peekU32(12) == out.size() - 16);
    std::string raw(out.peekU32(8), '\0');
    uLongf n = raw.size();
    CHECK(uncompress(reinterpret_cast<Bytef*>(raw.data()), &n, out.peek(out.size() - 16, 16), out.size() - 16) == Z_OK);
    CHECK(raw == number(1) + field("public.file-url") + number(0) + number(1) +
                 field("com.apple.ostype") + field("furl") + field("file:///CorgiDesk/0/Item"));
    CHECK(feed(target(16, "/Users/test/stale")) == Read::Consumed && !reply);
    CHECK(feed("") == Read::Consumed && !in.size());
    CHECK(feed(number(0x20000000) + number(17) + number(9) + field("ignored")) == Read::Consumed);
    CHECK(feed("") == Read::Consumed && !reply);
    auto valid = target(17, "/Users/test/项目 A/");
    for (size_t i = 0; i + 1 < valid.size(); ++i)
        CHECK(feed(valid.substr(i, 1)) == Read::Incomplete && !reply);
    CHECK(feed(valid.substr(valid.size() - 1)) == Read::Consumed);
    CHECK(reply && reply->code == ClipCode::DropTarget && reply->text == "/Users/test/项目 A");
    reply.reset();
    CHECK(feed(valid) == Read::Consumed && !reply);
    CHECK(feed("") == Read::Consumed && !in.size());
    mac.drop(out, 17);
    mac.cancel();
    CHECK(feed(valid) == Read::Consumed && !reply);
    CHECK(feed("") == Read::Consumed && !in.size());
    for (auto bad : std::vector<std::string>{"", "/", "~/Downloads", "file:///tmp", "/a/../b", "/a//b",
             "/a/.", "/a\nb", "/a\tb", "/a\\b", "/a\xe2\x80\xae", "/\xc0\x80", std::string("/a\0b", 4)}) {
        mac.drop(out, 18);
        CHECK(feed(target(18, bad)) == Read::Consumed);
        CHECK(reply && reply->code == ClipCode::InvalidFile && reply->text.empty());
        reply.reset();
    }
    mac.drop(out, 19);
    CHECK(feed(target(19, "/" + std::string(1023, 'x'))) == Read::Consumed);
    CHECK(reply && reply->code == ClipCode::InvalidFile);
    reply.reset();
    CHECK(feed("") == Read::Consumed && !in.size());
}

static void bounds() {
    auto one = number(1) + flavor("public.utf8-plain-text", "ok");
    CHECK(decode(one, 1).code == ClipCode::Invalid);
    CHECK(decode(one, -1).code == ClipCode::Invalid);
    CHECK(decode(one.substr(0, one.size() - 1)).code == ClipCode::Invalid);
    CHECK(decode(number(1) + number(0xffffffff)).code == ClipCode::Invalid);
    CHECK(decode(number(1) + flavor("public.utf8-plain-text", "\xc0\x80")).code == ClipCode::Invalid);
    CHECK(decode(number(1) + flavor("public.utf16-plain-text", "x")).code == ClipCode::Invalid);
    CHECK(decode(number(1) + flavor("public.utf8-plain-text", std::string(clipLimit, 'x'))).text.size() == clipLimit);
    CHECK(decode(number(1) + flavor("public.utf8-plain-text", std::string(clipLimit + 1, 'x'))).code == ClipCode::TooLarge);
    CHECK(apple::unpackText("x", 0xfffffff0).code == ClipCode::TooLarge);
}

int main() {
    try {
        unicode();
        paths();
        textSharing();
        copyShortcut();
        finderBatch();
        finderPathList();
        largeImage();
        uploadReadback();
        dropTarget();
        bounds();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
