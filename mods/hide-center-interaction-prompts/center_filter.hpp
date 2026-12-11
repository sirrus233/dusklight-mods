#pragma once

// Dusklight 2.0.3 updates the corner HUD before move2DContents selects up
// to two emphasized center prompts. Mask only the candidates for that call.
// This also frees the slot for another button and lets existing prompts fade.
namespace center_prompts {
class ScopedEmphasis {
    u8* field;
    u8 saved;
public:
    ScopedEmphasis(u8& value, bool suppress)
        : field(suppress ? &value : nullptr), saved(value) {
        if (field) *field = 0;
    }
    ~ScopedEmphasis() {
        if (field) *field = saved;
    }
    ScopedEmphasis(const ScopedEmphasis&) = delete;
    ScopedEmphasis& operator=(const ScopedEmphasis&) = delete;
};

inline void update(dMeter2_c* meter, bool hideA, bool hideCarryR,
                   void (*original)(dMeter2_c*)) {
    auto* draw = meter->getMeterDrawPtr();
    if (!draw) {
        original(meter);
        return;
    }

    // The physical A button uses mDoStatus. mAStatus belongs to B.
    // Every standard A action, including dynamic messages, uses this flag.
    ScopedEmphasis a(draw->field_0x761, hideA && draw->isEmphasisA());

    // R has its own, sometimes unique, instructions. Retain the existing
    // carry exceptions for the two actions routed through setWallGrabStatus.
    const bool carry = meter->mRStatus == BUTTON_STATUS_GRAB ||
                       meter->mRStatus == BUTTON_STATUS_PICK_UP;
    ScopedEmphasis r(draw->field_0x768[2], hideCarryR && carry && draw->isEmphasisR());
    original(meter);
}
} // namespace center_prompts
