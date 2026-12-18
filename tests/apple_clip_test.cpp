#include "apple_clip.hpp"

#include <zlib.h>
#include <iostream>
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

static ClipResult decode(const std::string& raw, int delta = 0, PasteType type = PasteType::Text) {
    uLongf size = compressBound(raw.size());
    std::string compressed(size, '\0');
    CHECK(compress2(reinterpret_cast<Bytef*>(compressed.data()), &size,
                    reinterpret_cast<const Bytef*>(raw.data()), raw.size(), 6) == Z_OK);
    compressed.resize(size);
    return apple::unpackText(compressed, raw.size() + delta, type);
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
        copyShortcut();
        finderBatch();
        finderPathList();
        bounds();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
