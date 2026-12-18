#pragma once
#include "rack.h"

namespace west_ui {
struct Navigation : west::PanelState {
    bool chosen;
    bool swallowed[50];
    void leave() {
        west::PanelState::leave();
        chosen = false;
    }
    bool menu(bool shift) const { return mode == Choose || (shift && !chosen); }

    static unsigned slot(unsigned key) {
        const unsigned char black[] = {27, 29, 31, 34, 36, 39, 41, 43, 46, 48};
        for (unsigned i = 0; i < 10; ++i)
            if (black[i] == key) return i + 1;
        return 0;
    }

    // Retain ownership of releases even after a track, page or Shift change.
    bool consume(unsigned key, bool down, bool shift, west::Bank* b, bool& dirty) {
        dirty = false;
        if (!shift || (key == 55 && !down)) chosen = false;
        if (key < 50 && swallowed[key]) {
            if (!down) swallowed[key] = false;
            return true;
        }
        if (!b || !down) return false;
        unsigned number = slot(key);
        if ((shift || mode == Choose) && number) {
            select(number);
            chosen = shift;
        } else if (pos.slot && !shift && key >= 6 && key <= 9) {
            mkey(key - 6);
        } else if (pos.slot && !shift && key >= 10 && key <= 13) {
            dirty = press(*b, key - 10);
        } else
            return false;
        swallowed[key] = true;
        return true;
    }
};
} // namespace west_ui
