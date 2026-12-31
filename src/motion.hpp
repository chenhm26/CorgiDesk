#pragma once

#include <algorithm>
#include <cstdint>

namespace fit {

inline float easeOut(uint64_t now, uint64_t end, uint64_t duration) {
    if (now >= end) return 1.f;
    float remaining = std::min(1.f, float(end - now) / duration);
    return 1.f - remaining * remaining * remaining;
}

// Only the paint position moves. Selection and input always use the new target.
struct MotionValue {
    float from{}, target{};
    uint64_t end{}, duration{};
    bool initialized{};

    float at(uint64_t now) const {
        if (now >= end) return target;
        return from + (target - from) * easeOut(now, end, duration);
    }
    void move(float next, uint64_t now, uint64_t ms) {
        if (!initialized || !ms) {
            initialized = true;
            target = next;
            end = 0;
        } else if (target != next) {
            from = at(now);
            target = next;
            duration = ms;
            end = now + ms;
        }
    }
};

struct Slide {
    static constexpr uint64_t duration = 150;
    uint64_t end{};
    float from{};

    float at(bool on, uint64_t now) const {
        return from + (float(on) - from) * easeOut(now, end, duration);
    }
    void start(bool before, uint64_t now) {
        from = at(before, now); // Reverse a fast second click without a jump.
        end = now + duration;
    }
};

// Rest, hover and press use 0, 1 and -1. Keep the current position when
// changing direction, even when the pointer travels across buttons quickly.
struct IconMotion {
    float from{}, target{};
    uint64_t end{}, reboundEnd{};

    float position(uint64_t now) const {
        if (now >= end) return target;
        return from + (target - from) * easeOut(now, end, target < 0 ? 75 : 140);
    }
    float at(uint64_t now) const {
        float value = position(now);
        if (now < reboundEnd) {
            float t = float(reboundEnd - now) / 210;
            value += 2.4f * t * (1 - t);
        }
        return value;
    }
    void move(float next, uint64_t now) {
        if (target == next) return;
        from = position(now);
        target = next;
        end = now + (target < 0 ? 75 : 140);
    }
    void play(uint64_t now) {
        // A quick click or a key press may have no intervening paint.
        from = -1;
        end = now + 140;
        reboundEnd = now + 210;
    }
    uint64_t until() const { return std::max(end, reboundEnd); }
};

} // namespace fit
