#include "apple_tiles.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

using fit::apple::AdaptiveTiles;
using Bytes = std::vector<uint8_t>;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)

static void append(Bytes& body, std::string bits) {
    int n = 0;
    for (char ch : bits) {
        if (ch == ' ') continue;
        if (!(n % 8)) body.push_back(0);
        if (ch == '1') body.back() |= 0x80 >> (n % 8);
        ++n;
    }
}

static Bytes full(std::string commands, std::string data = {}) {
    Bytes body{0, 6, 15, 0, 0, 0};
    append(body, "0" + commands + "01101101");
    body[5] = static_cast<uint8_t>(body.size());
    append(body, data + "01101101");
    return body;
}

static void rejected(auto decode) {
    try { decode(); }
    catch (const std::runtime_error&) { return; }
    throw std::logic_error("accepted malformed tile data");
}

static void exercise() {
    AdaptiveTiles tiles;
    Bytes tables(129, 1);
    tables[0] = 2;
    std::vector<uint32_t> pixels(19 * 16, 0x12345678);
    auto draw = [&](const Bytes& data, int x = 0, int y = 0, int w = 8, int h = 8) {
        return tiles.decode(data, pixels, 19, 16, x, y, w, h);
    };
    rejected([&] { draw(full("0000")); });
    rejected([&] { draw({2, 1}); });
    CHECK(!draw(tables, 0, 0, 0, 0));
    CHECK(draw(full("0001 0010"), 1, 1, 12, 12));
    CHECK(pixels[0] == 0x12345678 && pixels[12 * 19 + 12] == 0xffffffff);
    CHECK(pixels[13 * 19 + 12] == 0x12345678 && pixels[12 * 19 + 13] == 0x12345678);
    CHECK(draw(full("0110", "01111111 10101010")));
    CHECK(pixels[0] == 0xffffffff && pixels[1] == 0xff000000 && pixels[19 + 1] == 0xffffffff);
    CHECK(draw(full("1000 0010 0100 0010", "00 01000000 100000 100000"), 0, 0, 16, 16));
    CHECK(pixels[15 * 19 + 15] == 0xff404040);
    CHECK(draw(full("1010", "000 0000 11100000 0010")));
    CHECK(pixels[0] == 0xff7f7f7f);
    Bytes partial{1, 14, 19};
    append(partial, "01 000000 0 1010 0 1010 01101101 01110110 01110011");
    CHECK(draw(partial));
    CHECK(draw(full("1110"), 8));
    CHECK(pixels[8] == 0xff7f7f7f);
    CHECK(draw(full("1100", "0000000000000001"), 16, 8, 3, 8));
    CHECK(pixels.back() == 0xff7f7f7f);
    rejected([&] { draw(partial, 8); });
    rejected([&] { draw(full("0000"), 12); });
    rejected([&] { draw({1, 1, 1}); });
    rejected([&] { draw({0, 2, 15, 0, 0, 9}); });
    rejected([&] { draw({0, 2, 15, 0, 0, 6, 0, 0, 0}); });
    rejected([&] { draw({42}); });
    rejected([&] { draw({}); });
}

// Optional offline replay: arguments are (x y w h path) groups, followed by an output path.
static void replay(int argc, char** argv) {
    CHECK((argc - 2) % 5 == 0);
    AdaptiveTiles tiles;
    std::vector<uint32_t> pixels(2048 * 64, 0xff000000);
    for (int i = 1; i < argc - 1; i += 5) {
        std::ifstream file(argv[i + 4], std::ios::binary);
        CHECK(file);
        Bytes data(std::istreambuf_iterator<char>(file), {});
        CHECK(tiles.decode(data, pixels, 2048, 64, std::stoi(argv[i]), std::stoi(argv[i + 1]),
                           std::stoi(argv[i + 2]), std::stoi(argv[i + 3])) == (i > 1));
    }
    std::ofstream output(argv[argc - 1], std::ios::binary);
    output.write(reinterpret_cast<const char*>(pixels.data()), pixels.size() * 4);
    CHECK(output);
}

int main(int argc, char** argv) {
    try {
        exercise();
        if (argc > 1) replay(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
