#include <windows.h>
#include <objbase.h>
#include "media_audio.hpp"
#include "web_audio.hpp"
#include <mmsystem.h>
#include <deque>

namespace fit::apple::media {
namespace {
class Playback {
    HWAVEOUT device{};
    std::array<PlaybackBuffer, 10> queue{};
public:
    ~Playback() { silence(); }

    void silence() {
        if (!device) return;
        waveOutReset(device);
        for (auto& slot : queue)
            if (slot.header.dwFlags & WHDR_PREPARED)
                waveOutUnprepareHeader(device, &slot.header, sizeof(slot.header));
        waveOutClose(device);
        device = nullptr;
    }

    PlaybackWrite play(const Pcm& pcm) {
        if (!device) {
            WAVEFORMATEX fmt{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
            HWAVEOUT output{};
            if (waveOutOpen(&output, WAVE_MAPPER, &fmt, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
                return PlaybackWrite::Failed;
            device = output;
        }
        for (auto& slot : queue) {
            if (!slot.fill(pcm)) continue;
            auto& header = slot.header;
            if (!(header.dwFlags & WHDR_PREPARED) &&
                waveOutPrepareHeader(device, &header, sizeof(header)) != MMSYSERR_NOERROR)
                return PlaybackWrite::Failed;
            return waveOutWrite(device, &header, sizeof(header)) == MMSYSERR_NOERROR
                ? PlaybackWrite::Submitted : PlaybackWrite::Failed;
        }
        return PlaybackWrite::Full; // Drop this packet. Never stall the desktop.
    }
};
} // namespace

struct RemoteAudio::Impl {
    static constexpr unsigned maxRetries = 3;
    Session& owner;
    std::mutex lock;
    std::deque<std::string> pending;
    std::atomic<bool> muted, stop{};
    HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::thread worker;

    explicit Impl(Session& session) : owner(session), muted(session.silent()) {
        if (wake) {
            try {
                worker = std::thread(&Impl::run, this);
                return;
            } catch (const std::system_error&) {
                CloseHandle(wake);
                wake = nullptr;
            }
        }
        owner.soundError = true;
    }

    ~Impl() {
        if (!wake) return;
        stop = true;
        SetEvent(wake);
        if (worker.joinable()) worker.join();
        CloseHandle(wake);
    }

    void run() {
        if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
            try {
                unsigned retries = 0;
                while (!stop) {
                    if (!pump(retries) || retries >= maxRetries) break;
                    ++retries;
                }
            } catch (const std::exception&) {
                owner.soundError = true;
            }
            CoUninitialize();
        }
        if (!stop.exchange(true)) owner.soundError = true;
    }

    // Only restart a previously ready page after a runtime failure or timeout.
    bool pump(unsigned& retries) {
        Playback speaker;
        PlaybackRetry playback;
        bool inFlight = false;
        ULONGLONG last = GetTickCount64();
        WebAudio decoder([&](const Pcm& samples) {
            if (!inFlight || stop) return;
            inFlight = false;
            retries = 0;
            last = GetTickCount64();
            // A modal help window also silences the desktop. Keep the
            // last output result visible while the user is reading it.
            if (!muted && !owner.silent()) {
                const bool started = playback.play(last, [&] { return speaker.play(samples); });
                if (!started) speaker.silence(); // Reopen a disconnected or stalled device on retry.
                owner.audioOutput = started ? AudioState::Playing : AudioState::OutputError;
            }
            owner.soundError = false;
            ++owner.audioFrames;
        });
        while (!stop) {
            if (decoder.failed() || audioTimedOut(GetTickCount64() - last, decoder.ready(), inFlight))
                return decoder.ready();
            // A bad unit closes the codec but leaves its page intact. Share
            // the retry budget with page restarts until good PCM arrives.
            if (decoder.takeRejection()) {
                if (!inFlight || retries >= maxRetries) return false;
                ++retries;
                inFlight = false;
            }
            if (muted || owner.silent()) speaker.silence();
            // Submit one unit at a time. Keep subsequent audio queued if the
            // browser rejects this one, including packets from the same burst.
            if (decoder.ready() && !inFlight) {
                std::string packet;
                {
                    std::lock_guard guard(lock);
                    if (!pending.empty()) {
                        packet = std::move(pending.front());
                        pending.pop_front();
                    }
                }
                if (!packet.empty()) {
                    if (!decoder.send(packet)) return true;
                    last = GetTickCount64();
                    inFlight = true;
                }
            }
            if (MsgWaitForMultipleObjectsEx(1, &wake, 200, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_FAILED)
                return false;
            MSG msg{};
            while (!stop && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        return false;
    }
};

RemoteAudio::RemoteAudio(Session& session) : impl(std::make_unique<Impl>(session)) {}
RemoteAudio::~RemoteAudio() = default;

void RemoteAudio::push(std::string_view packet) {
    if (!impl->wake || impl->stop || packet.empty() || packet.size() > 4096) return;
    std::lock_guard guard(impl->lock);
    if (impl->pending.size() == 10) impl->pending.pop_front();
    impl->pending.emplace_back(packet);
    SetEvent(impl->wake);
}

void RemoteAudio::setMuted(bool value) {
    if (impl->wake && impl->muted.exchange(value) != value) SetEvent(impl->wake);
}
} // namespace fit::apple::media
