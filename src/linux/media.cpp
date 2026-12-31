#include "media_audio.hpp"
#include "media_video.hpp"
#include "platform.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
#include <libswscale/swscale.h>
#include <alsa/asoundlib.h>
}
#include <condition_variable>
#include <deque>
#include <cmath>

namespace fit::apple::media {
namespace {
int channels(const AVFrame* frame) {
#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(57, 24, 100)
    return frame->ch_layout.nb_channels;
#else
    return frame->channels; // FFmpeg 4.4 on Jammy
#endif
}

// FFmpeg requires padding beyond the encoded unit, even for a single packet.
struct Decoder {
    AVCodecContext* context{};
    AVPacket* packet = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();

    Decoder() = default;
    Decoder(const Decoder&) = delete;
    ~Decoder() {
        reset();
        av_packet_free(&packet);
        av_frame_free(&frame);
    }
    void reset() {
        avcodec_free_context(&context);
        if (frame) av_frame_unref(frame);
    }
    bool create(AVCodecID id) {
        reset();
        auto codec = avcodec_find_decoder(id);
        if (!codec || !packet || !frame) return false;
        context = avcodec_alloc_context3(codec);
        return context;
    }
    bool submit(std::string_view data) {
        if (av_new_packet(packet, int(data.size())) < 0) return false;
        std::memcpy(packet->data, data.data(), data.size());
        auto status = avcodec_send_packet(context, packet);
        av_packet_unref(packet);
        return status >= 0;
    }
};
} // namespace

struct VideoDecoder::Impl {
    Decoder video;
    AVFrame* download = av_frame_alloc();
    SwsContext* converter{};
    std::vector<uint32_t> pixels;
    Point size{};
    int codec{};
    bool allowHardware{}, hardware{};

    ~Impl() {
        av_frame_free(&download);
        sws_freeContext(converter);
    }

    void reset() {
        video.reset();
        if (download) av_frame_unref(download);
        hardware = false;
        codec = 0;
    }

    bool open(int type, Point target) {
        if (!video.create(type == 123 ? AV_CODEC_ID_H264 : AV_CODEC_ID_HEVC)) return false;
        auto c = video.context;
        c->max_pixels = 4096 * 2304;
        c->thread_count = 3;
        c->thread_type = FF_THREAD_SLICE;
        if (allowHardware && type == 123 && download) {
            if (av_hwdevice_ctx_create(&c->hw_device_ctx, AV_HWDEVICE_TYPE_VAAPI, nullptr, nullptr, 0) == 0) {
                c->get_format = [](AVCodecContext*, const AVPixelFormat* formats) {
                    for (auto p = formats; *p != AV_PIX_FMT_NONE; ++p)
                        if (*p == AV_PIX_FMT_VAAPI) return *p;
                    return AV_PIX_FMT_NONE;
                };
            } else allowHardware = false;
        }
        if (avcodec_open2(c, nullptr, nullptr) < 0) return false;
        size = target;
        codec = type;
        return true;
    }

    bool convert(AVFrame* f) {
        if (f->width != size.x || f->height != size.y || f->decode_error_flags) return false;
        hardware = f->format == AV_PIX_FMT_VAAPI;
        auto space = f->colorspace;
        auto full = f->color_range == AVCOL_RANGE_JPEG;
        if (hardware) {
            av_frame_unref(download);
            if (av_hwframe_transfer_data(download, f, 0) < 0) return false;
            f = download;
        }
        converter = sws_getCachedContext(converter, size.x, size.y, AVPixelFormat(f->format),
                                        size.x, size.y, AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (!converter) return false;
        auto coeff = sws_getCoefficients(space == AVCOL_SPC_BT709 ? SWS_CS_ITU709 : SWS_CS_DEFAULT);
        sws_setColorspaceDetails(converter, coeff, full, coeff, 1, 0, 1 << 16, 1 << 16);
        pixels.resize(size_t(size.x) * size.y + 16);
        uint8_t* output[4]{reinterpret_cast<uint8_t*>(pixels.data())};
        int strides[4]{size.x * 4};
        return sws_scale(converter, f->data, f->linesize, 0, size.y, output, strides) == size.y;
    }

    bool decode(std::string_view unit, bool& produced) {
        if (!video.submit(unit)) return false;
        for (;;) {
            auto rc = avcodec_receive_frame(video.context, video.frame);
            if (rc == AVERROR(EAGAIN)) return true;
            if (rc < 0 || !convert(video.frame)) return false;
            produced = true;
        }
    }
};

// FFmpeg takes the frame timing from the bitstream.
VideoDecoder::VideoDecoder(bool allow, unsigned) : impl(std::make_unique<Impl>()) { impl->allowHardware = allow; }
VideoDecoder::~VideoDecoder() = default;
bool VideoDecoder::supportsHevc() const { return avcodec_find_decoder(AV_CODEC_ID_HEVC); }
bool VideoDecoder::hardwareActive() const { return impl->hardware; }
void VideoDecoder::reset() { impl->reset(); }

VideoResult VideoDecoder::submit(int type, std::string_view unit, bool keyframe, Point size, Frames& frames) {
    if ((type != 123 && type != 100) || unit.empty() || unit.size() > 13 * 1024 * 1024 ||
        size.x <= 0 || size.y <= 0 || size.x > 4096 || size.y > 4096 || size.x * size.y > 4096 * 2304)
        return VideoResult::NeedKeyframe;
    if ((type != impl->codec || size != impl->size) && !keyframe) return VideoResult::NeedKeyframe;
    for (;;) {
        bool produced = false;
        if (((type == impl->codec && size == impl->size) || impl->open(type, size)) &&
            impl->decode(unit, produced)) {
            if (!produced) return VideoResult::Buffered;
            bool wake = frames.publish(size.x, size.y, impl->pixels.data(), size.x, {{0, 0, size.x, size.y}});
            return wake ? VideoResult::PublishedAndWake : VideoResult::Published;
        }
        bool retry = impl->allowHardware && type == 123;
        if (retry) impl->allowHardware = false;
        impl->reset();
        if (!retry || !keyframe) return VideoResult::NeedKeyframe;
    }
}

namespace {
struct Speaker {
    snd_pcm_t* device{};
    uint64_t retry{};
    ~Speaker() { close(); }

    void close() {
        if (!device) return;
        snd_pcm_drop(device);
        snd_pcm_close(device);
        device = nullptr;
    }

    bool play(AVFrame* frame) {
        if (!device) {
            if (ticks() < retry) return false;
            retry = ticks() + 1000;
            if (snd_pcm_open(&device, "default", SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK) < 0) return false;
            if (snd_pcm_set_params(device, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED,
                                   2, 48000, 1, 80000) < 0) {
                close();
                return false;
            }
        }
        int16_t pcm[960];
        for (int ch = 0; ch < 2; ++ch) {
            auto plane = reinterpret_cast<const float*>(frame->data[ch]);
            for (int i = 0; i < 480; ++i)
                pcm[2 * i + ch] = int16_t(std::lrint(std::clamp(plane[i], -1.f, 1.f) * 32767));
        }
        auto n = snd_pcm_writei(device, pcm, 480);
        if (n == -EPIPE && snd_pcm_prepare(device) >= 0) n = snd_pcm_writei(device, pcm, 480);
        if (n == -EAGAIN || n > 0) return true;
        close();
        return false;
    }
};
} // namespace

struct RemoteAudio::Impl {
    Session& owner;
    std::mutex lock;
    std::condition_variable changed;
    std::deque<std::string> pending;
    bool muted{}, stop{};
    std::thread thread;

    explicit Impl(Session& session) : owner(session), muted(session.silent()) {
        try { thread = std::thread(&Impl::run, this); }
        catch (const std::system_error&) { owner.soundError = stop = true; }
    }
    ~Impl() {
        {
            std::lock_guard guard(lock);
            stop = true;
        }
        changed.notify_one();
        if (thread.joinable()) thread.join();
    }

    static bool open(Decoder& audio) {
        if (!audio.create(AV_CODEC_ID_AAC)) return false;
        // Same 48 kHz stereo AAC-ELD AudioSpecificConfig as the Windows decoder.
        constexpr uint8_t config[]{248, 230, 80, 0};
        auto c = audio.context;
        c->sample_rate = 48000;
        c->extradata = static_cast<uint8_t*>(av_mallocz(sizeof(config) + AV_INPUT_BUFFER_PADDING_SIZE));
        if (!c->extradata) return false;
        std::memcpy(c->extradata, config, sizeof(config));
        c->extradata_size = sizeof(config);
        return avcodec_open2(c, nullptr, nullptr) >= 0;
    }

    void run() {
        Decoder audio;
        Speaker speaker;
        unsigned failures = 0;
        bool paused = true;
        for (;;) {
            std::unique_lock guard(lock);
            changed.wait(guard, [&] { return stop || paused != muted || !pending.empty(); });
            if (stop) return;
            paused = muted;
            if (paused) speaker.close();
            if (pending.empty()) continue;
            auto packet = std::move(pending.front());
            pending.pop_front();
            guard.unlock();
            auto f = audio.frame;
            if ((!audio.context && !open(audio)) || !audio.submit(packet) ||
                avcodec_receive_frame(audio.context, f) < 0 || f->format != AV_SAMPLE_FMT_FLTP ||
                f->sample_rate != 48000 || f->nb_samples != 480 || channels(f) != 2) {
                audio.reset();
                if (++failures <= 3) continue;
                std::lock_guard done(lock);
                owner.soundError = stop = true;
                return;
            }
            failures = 0;
            if (!paused && !owner.silent())
                owner.audioOutput = speaker.play(f) ? AudioState::Playing : AudioState::OutputError;
            ++owner.audioFrames;
            owner.soundError = false;
        }
    }
};

RemoteAudio::RemoteAudio(Session& session) : impl(std::make_unique<Impl>(session)) {}
RemoteAudio::~RemoteAudio() = default;

void RemoteAudio::push(std::string_view packet) {
    if (packet.empty() || packet.size() > 4096) return;
    std::lock_guard guard(impl->lock);
    if (impl->stop) return;
    if (impl->pending.size() == 10) impl->pending.pop_front();
    impl->pending.emplace_back(packet);
    impl->changed.notify_one();
}

void RemoteAudio::setMuted(bool value) {
    std::lock_guard guard(impl->lock);
    if (value == impl->muted) return;
    impl->muted = value;
    impl->pending.clear();
    impl->changed.notify_one();
}
} // namespace fit::apple::media
