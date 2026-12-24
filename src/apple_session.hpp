#pragma once

#include "apple_clip.hpp"

#include "apple_wire.hpp"
#include <optional>

namespace fit::apple {

// RFB 3.889 adds a command bitmap to ServerInit and may offer sessions.
class Session {
public:
    bool readInit(Buffer& in, Buffer& out, bool advertiseClipboard, bool viewOnly);
    bool supports(unsigned code) const;
    void setMode(Buffer& out, bool viewOnly) const;
    void pushUpdates(Buffer& out, int w, int h, uint32_t interval) const;
    void setScale(Buffer& out, double scale) const;
    void setDisplay(Buffer& out, uint32_t id) const;
    void scroll(Buffer& out, int x, int y, int dx, int dy) const;
    int width{}, height{};
    bool clipboard{};

    void request(Buffer& out, uint32_t id, std::string upload, PasteType type = PasteType::Text);
    void drop(Buffer& out, uint32_t id);
    void cancel();

    enum class Read { Standard, Incomplete, Consumed };
    Read readMessage(Buffer& in, std::optional<ClipResult>& reply);

private:
    enum class Step { Init, Selection, Result, Ready };
    Step step = Step::Init;
    uint8_t commands[16]{};
    void viewerInfo(Buffer& out) const;

    uint32_t pending{}, pendingDrop{}, discard{};
    std::string expected;
    PasteType requested{};
};

} // namespace fit::apple
