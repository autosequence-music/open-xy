#pragma once
#include "rack.h"

namespace west_ui {
struct Navigation : west::PanelState {
    bool chosen, armed, loading;
    unsigned preset, cursor;
    bool overview() const { return pos.slot == 10 && pos.page == 3 && mode == Edit; }
    bool factory() const { return pos.slot == 10 && pos.page == 2 && mode == Edit; }
    bool turn(west::Bank& b, unsigned k, int d) {
        if (assigning || audition || loading) return false;
        if (overview()) {
            if (!k && d && b.count)
                cursor = modular::clamp(int(cursor) + (d > 0 ? 1 : -1), 0, int(b.count) - 1);
            return false;
        }
        if (factory()) {
            if (!k && d) preset = modular::clamp(int(preset) + (d > 0 ? 1 : -1), 0, 5);
            message = nullptr;
            armed = false;
            return false;
        }
        return west::PanelState::turn(b, k, d);
    }
    bool click(west::Bank& b, unsigned k) {
        if (overview()) {
            if (k < 2 && cursor < b.count) {
                auto& c = b.cables[cursor];
                pos = locate(k ? c.to : c.from);
            }
            return false;
        }
        if (loading) {
            loading = false;
            unsigned id = pos.slot == 2 ? west::TypeB : west::TypeD;
            b.value[id] = modular::Byte(k * 100 / 3);
            message = "loaded";
            return true;
        }
        if (assigning) {
            assign(b, west::Map1, k);
            message = "assigned";
            return true;
        }
        if (factory()) {
            if (k) {
                armed = false;
                message = nullptr;
                return false;
            }
            if (!armed) {
                armed = true;
                message = "confirm";
                return false;
            }
            armed = false;
            west::load_sound(b, preset);
            message = "loaded";
            return true;
        }
        if (mode == Routes && k == 1) {
            unsigned i = link(b, index);
            if (i < b.count) {
                audition = i + 1;
                message = "muted";
            }
            return false;
        }
        if (mode == Edit && !pos.row) {
            unsigned id = page()->cell[0][k];
            if (id == west::TypeB || id == west::TypeD) {
                loading = true;
                message = "load";
                return false;
            }
            if (west::assignable(id) && west::West::adjust(id, b.value[id], 0) == b.value[id]) {
                assigning = id;
                message = "assign";
                return false;
            }
        }
        return press(b, k);
    }
    bool swallowed[50];
    void leave() {
        west::PanelState::leave();
        chosen = armed = loading = false;
    }
    bool ownsPage(unsigned stockPage) const { return pos.slot != 0 || stockPage == 0; }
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
        if ((key == 11 && !down) || (audition && down && key >= 6 && key <= 13 && key != 11)) {
            if (audition) cancelOverlay();
        }
        if (key < 50 && swallowed[key]) {
            if (!down) swallowed[key] = false;
            return true;
        }
        if (!b || !down) return false;
        unsigned number = slot(key);
        if ((shift || mode == Choose) && number) {
            armed = false;
            loading = false;
            select(number);
            chosen = shift;
        } else if (pos.slot && !shift && key >= 6 && key <= 9) {
            armed = false;
            if (loading) {
                loading = false;
                message = nullptr;
            } else
                mkey(key - 6);
            if (overview()) cursor = 0;
            if (factory()) preset = modular::clamp(b->value[west::Factory] / 16, 0, 5);
        } else if (pos.slot && !shift && key >= 10 && key <= 13) {
            dirty = click(*b, key - 10);
        } else
            return false;
        swallowed[key] = true;
        return true;
    }
};
} // namespace west_ui
