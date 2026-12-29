#pragma once

#include "update_version.hpp"
#include <stop_token>
#include <string>
#include <string_view>

namespace fit::update {

enum class Error { None, Network, Invalid, Signature, Version, Checksum, Write, Busy, Cancelled };

struct Release {
    std::wstring version, notes;
};

struct Payload {
    std::wstring version;
    std::string sums, signature, image;
};

#ifdef __linux__
bool currentReleaseKey();
std::string linuxDigest(std::wstring_view version, const std::string& sums, const std::string& signature, bool appImage);
#endif
Release latest(std::string_view json, std::wstring_view current);
std::string verifyManifest(std::wstring_view version, const std::string& sums, const std::string& signature);
void verify(const Payload& package, std::wstring_view current);

std::wstring executablePath();
std::wstring install(const Payload& package, std::wstring_view current);
Release check(std::stop_token stop, std::wstring_view current);
Payload download(std::stop_token stop, const std::wstring& version, std::wstring_view current);

} // namespace fit::update
