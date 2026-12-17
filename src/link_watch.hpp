#pragma once

#include <cstdint>

namespace fit {

// Standard desktop only. A silent screen needs an explicit request. Both
// deadlines start with that request, including time spent refreshing.
class LinkWatch {
public:
    enum class Event { None, Probe, Pause, Timeout };

    void activity(uint64_t now) {
        if (!paused) restored(now);
    }

    void restored(uint64_t now) {
        paused = probing = false;
        next = now + 5000;
    }

    uint64_t deadline() const { return next; }

    Event poll(uint64_t now) {
        if (!next || now < next) return Event::None;
        if (!probing) {
            probing = true;
            sent = now;
            next = sent + 3000;
            return Event::Probe;
        }
        if (now >= sent + 15000) return Event::Timeout;
        paused = true;
        next = sent + 15000;
        return Event::Pause;
    }

private:
    uint64_t next{}, sent{};
    bool probing{}, paused{};
};

} // namespace fit
