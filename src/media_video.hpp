#pragma once
#include "session.hpp"

namespace fit::apple::media {

// Buffered accepts more input without announcing a picture or requesting a new keyframe.
enum class VideoResult { NeedKeyframe, Buffered, Published, PublishedAndWake };

// Media Foundation uses 100 ns ticks. Round frame boundaries, not each
// duration, so fractional ticks never accumulate over a long session.
inline constexpr int64_t videoSampleTime(int64_t frame, unsigned hz) {
    return frame * 10'000'000 / hz;
}

// Created, used and released on the network thread.
class VideoDecoder {
public:
    explicit VideoDecoder(bool allowHardware = true, unsigned refreshHz = minimumVirtualHz);
    bool hardwareActive() const;
    ~VideoDecoder();
    bool supportsHevc() const;
    void reset();
    VideoResult submit(int type, std::string_view unit, bool keyframe, Point size, Frames& frames);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace fit::apple::media
