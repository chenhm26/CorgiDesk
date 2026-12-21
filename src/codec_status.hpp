#pragma once

#include <cstdint>
#include <string>

namespace fit {

// Keep the audio marker and any output error in the same diagnostic sample.
struct CodecStatus {
    int encoding = -1;
    bool hardware{}, mediaActive{}, muted{}, soundError{};
    uint64_t audioFrames{};

    std::wstring label() const {
        std::wstring text = encoding == 100 ? L"Apple HEVC" : encoding == 123 ? L"Apple H.264" :
                            encoding == 1011 ? L"Apple DCT" : encoding == 6 ? L"Apple Zlib" :
                            encoding == 0 ? L"Raw" : L"";
        if (mediaActive && !muted && !soundError && audioFrames) text += L" + AAC";
        return text + (hardware ? L"   GPU" : L"   CPU");
    }
};

} // namespace fit
