#include "update.hpp"

#include <windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;
using namespace fit::update;

static std::string read(const fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw std::runtime_error("Missing fixture");
    return std::string(std::istreambuf_iterator<char>(stream), {});
}

template<class F>
bool rejects(Error expected, F action) {
    try { action(); }
    catch (Error e) { return e == expected; }
    return false;
}

int run(int argc, char** argv) {
    const auto beta = L"0.14.0-beta.9";
    if (!newer(L"0.14.0-beta.10", beta) || !newer(L"0.14.0", beta) ||
        newer(L"0.15.0-beta.2", L"0.14.0") || newer(beta, beta) ||
        newer(L"0.13.9", beta) || !newer(L"1.0.0", L"0.99.0")) return 1;
    for (auto bad : {L"1", L"01.0.0", L"1.2.-1", L"1.2.3-beta.0", L"1.2.3-beta.65535",
                     L"1.2.3+test", L"65536.1.1", L"1.2.3/../", L"1.2.3-beta.01"})
        if (newer(bad, beta)) return 2;

    const char feed[] = R"([
        {"tag_name":"v1.0.0","draft":true,"prerelease":false},
        {"tag_name":"v0.17.0","draft":false,"prerelease":true},
        {"tag_name":"v0.16.0-beta.7","draft":false,"prerelease":true,"body":"Preview"},
        {"tag_name":"v0.15.0","draft":false,"prerelease":false,"body":"\u66f4\u65b0"},
        {"tag_name":"v0.16.0-beta.8","draft":false,"prerelease":false},
        {"tag_name":"v0.14.0","draft":false,"prerelease":false,"body":null}
    ])";
    if (latest(feed, beta).version != L"0.16.0-beta.7" ||
        latest(feed, L"0.14.0").notes != L"更新" ||
        !latest(feed, L"0.15.0").version.empty() ||
        !rejects(Error::Invalid, [] { latest("[", L"0.1.0"); })) return 3;

    // Public v0.13.0-beta.1, exact CRLF bytes from the released checksum file.
    const std::string sums =
        "5ccd7d2f9dea2d0c7d225bf6b0d8b20c1fc3e936603370143bbc56e94e7bf0d9  CorgiDesk.exe\r\n"
        "52625990812740fe01fbeb14645b835e77881ecd92e254dc9603c4683bd7787a  CorgiDesk-v0.13.0-beta.1-windows-x64.zip\r\n"
        "bc4d9692a54fd5cb9d6ce3fee3f6469dfeaf25fbd5140483d8e8a53c24df89e4  CorgiDesk-v0.13.0-beta.1-source.zip\r\n"
        "5bb28856698f94f6fe81a4087eccbf3de259a8abc947cb94be192078f0c52d2b  CorgiDesk-v0.13.0-beta.1-repository.zip\r\n";
    std::string signature = R"(-----BEGIN PGP SIGNATURE-----

iHUEABYIAB0WIQQOrvRT24i6ReFSPFCobXtC03IRTwUCayT2uQAKCRCobXtC03IR
TwgDAQD+cGv7Xi9AGNBM1n2x7q6Hkz7V8932W8RwYxaUkJcicAEAnrk5wlzOUf54
plTk8Z33yE0g/N/0YGPSQ9h8WvB7hwc=
=HQNm
-----END PGP SIGNATURE-----
)";
    const auto version = L"0.13.0-beta.1";
    auto digest = verifyManifest(version, sums, signature);
    if (digest != sums.substr(0, 64)) return 4;
    // Correct CRC and same issuer, but one changed bit in the actual signature.
    auto forged = signature;
    forged.replace(forged.find("hwc=\n=HQNm"), 10, "hwY=\n=m0+d");
    if (!rejects(Error::Signature, [&] { verifyManifest(version, sums, forged); })) return 12;
    if (!rejects(Error::Signature, [&] { verifyManifest(version, sums + " ", signature); }) ||
        !rejects(Error::Signature, [&] { verifyManifest(version, sums, signature + signature); }) ||
        !rejects(Error::Version, [&] { verifyManifest(beta, sums, signature); })) return 5;
    for (size_t i = 0; i < signature.size(); i += 5) {
        auto bad = signature;
        bad[i] = '!';
        if (!rejects(Error::Signature, [&] { verifyManifest(version, sums, bad); })) return 6;
    }
    Payload corrupt{version, sums, signature, "incomplete"};
    if (!rejects(Error::Checksum, [&] { verify(corrupt, L"0.12.0-beta.4"); }) ||
        !rejects(Error::Version, [&] { verify(corrupt, beta); })) return 7;
    std::stop_source stopped;
    stopped.request_stop();
    if (!rejects(Error::Cancelled, [&] { check(stopped.get_token(), beta); }) ||
        !rejects(Error::Version, [&] { download({}, L"0.14.0/unknown", beta); })) return 13;
    if (argc == 2 && std::string_view(argv[1]) == "--online") {
        constexpr auto previous = L"0.12.0-beta.4";
        auto release = check({}, previous);
        if (release.version.empty()) return 11;
        std::wcout << L"GitHub release feed: " << release.version << std::endl;
        auto package = download({}, version, previous);
        std::cout << "Verified public CorgiDesk.exe (" << package.image.size() << " bytes)\n";
    } else if (argc == 2) {
        // Optional real package rehearsal. Replace only a disposable copy of this test.
        fs::path folder(argv[1]);
        auto original = executablePath();
        if (fs::path(original).filename() != L"update-rehearsal.exe") return 8;
        auto old = read(original);
        Payload package{version, read(folder / "SHA256SUMS.txt"), read(folder / "SHA256SUMS.txt.asc"),
                        read(folder / "CorgiDesk.exe")};
        if (!rejects(Error::Checksum, [&] { install(corrupt, L"0.12.0-beta.4"); }) || read(original) != old) return 9;
        auto other = CreateFileW(original.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (other == INVALID_HANDLE_VALUE) return 14;
        bool blocked = rejects(Error::Busy, [&] { install(package, L"0.12.0-beta.4"); });
        CloseHandle(other);
        if (!blocked || read(original) != old) return 15;
        fs::path reserved(original + L".previous-v0.12.0-beta.4.exe");
        if (!CreateDirectoryW(reserved.c_str(), nullptr)) return 16;
        bool preserved = rejects(Error::Write, [&] { install(package, L"0.12.0-beta.4"); });
        if (!RemoveDirectoryW(reserved.c_str()) || !preserved || read(original) != old) return 17;
        auto backup = install(package, L"0.12.0-beta.4");
        if (read(original) != package.image || read(backup) != old) return 10;
        std::cout << "Replaced running test copy and verified both files\n";
    }
    std::cout << "Release channels, signed version binding and corruption checks passed\n";
    return 0;
}

int main(int argc, char** argv) {
    try { return run(argc, argv); }
    catch (Error e) {
        std::cerr << "Unexpected update error " << int(e) << '\n';
        return 20 + int(e);
    }
}
