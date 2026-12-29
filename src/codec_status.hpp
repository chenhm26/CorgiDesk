#pragma once

#include <cstdint>
#include <string>

namespace fit {

enum class AudioState { Muted, Waiting, Playing, OutputError, Unavailable };

// Keep the audio marker and any output error in the same diagnostic sample.
struct CodecStatus {
    int encoding = -1;
    bool hardware{}, mediaActive{}, hardwareDecode{}, muted{}, soundError{};
    uint64_t audioFrames{};
    AudioState output = AudioState::Waiting;

    AudioState audioState() const {
        if (muted) return AudioState::Muted;
        if (soundError) return AudioState::Unavailable;
        return mediaActive && audioFrames ? output : AudioState::Waiting;
    }

    std::wstring decoder(bool chinese = false) const {
        if (!mediaActive) return {};
        if (encoding == 100) return L"Media Foundation";
        if (encoding != 123) return {};
        if (hardwareDecode) return chinese ? L"D3D11 硬解" : L"D3D11 hardware decode";
        return chinese ? L"软件解码" : L"Software decode";
    }

    std::wstring label(bool chinese = false) const {
        std::wstring text = encoding == 100 ? L"Apple HEVC" : encoding == 123 ? L"Apple H.264" :
                            encoding == 1011 ? L"Apple DCT" : encoding == 6 ? L"Apple Zlib" :
                            encoding == 0 ? L"Raw" : L"";
        if (audioState() == AudioState::Playing) text += L" + AAC";
        return text + (hardware ? L"   GPU" : L"   CPU") + (chinese ? L" 绘制" : L" render");
    }
};

} // namespace fit
