#include <windows.h>
#include <objbase.h>
#include "media_audio.hpp"
#include "web_audio.hpp"
#include <mmsystem.h>
#include <deque>

namespace fit::apple::media {
namespace {
class Playback {
    struct Slot {
        WAVEHDR header{};
        Pcm pcm{};
    };
    HWAVEOUT device{};
    std::array<Slot, 10> queue{};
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

    bool play(const Pcm& pcm) {
        if (!device) {
            WAVEFORMATEX fmt{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
            if (waveOutOpen(&device, WAVE_MAPPER, &fmt, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
                return false;
        }
        for (auto& slot : queue) {
            auto& header = slot.header;
            if (header.dwFlags & WHDR_INQUEUE) continue;
            slot.pcm = pcm;
            if (!(header.dwFlags & WHDR_PREPARED)) {
                header.lpData = reinterpret_cast<char*>(slot.pcm.data());
                header.dwBufferLength = sizeof(slot.pcm);
                if (waveOutPrepareHeader(device, &header, sizeof(header)) != MMSYSERR_NOERROR) return false;
            }
            return waveOutWrite(device, &header, sizeof(header)) == MMSYSERR_NOERROR;
        }
        return true; // Drop at 100 ms of queued PCM. Never stall the desktop.
    }
};
} // namespace

struct RemoteAudio::Impl {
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
                    if (!pump(retries) || retries >= 3) break;
                    ++retries;
                }
            } catch (const std::exception&) {
                owner.soundError = true;
            }
            CoUninitialize();
        }
        if (!stop.exchange(true)) owner.soundError = true;
    }

    // A WebCodecs error closes the decoder. Restart only a previously ready
    // session, never loop on a missing runtime or a failed COM initialization.
    bool pump(unsigned& retries) {
        Playback speaker;
        bool inFlight = false;
        ULONGLONG last = GetTickCount64();
        WebAudio decoder([&](const Pcm& samples) {
            if (!inFlight || stop) return;
            inFlight = false;
            retries = 0;
            last = GetTickCount64();
            owner.soundError = !muted && !owner.silent() && !speaker.play(samples);
            ++owner.audioFrames;
        });
        while (!stop) {
            if (decoder.failed() || ((!decoder.ready() || inFlight) && GetTickCount64() - last > 8000))
                return decoder.ready();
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
