#pragma once

namespace west_ui {
struct Navigation {
    unsigned module, page;
    bool chosen;
    bool swallowed[50];

    void leave() { module = page = 0; chosen = false; }
    bool menu(bool shift) const { return shift && !chosen; }

    // Physical keyboard starts on F. Slot ten is printed as 0.
    static unsigned slot(unsigned key) {
        const unsigned char black[] = {27,29,31,34,36,39,41,43,46,48};
        for (unsigned i = 0; i < 10; ++i) if (black[i] == key) return i + 1;
        return 0;
    }

    bool consume(unsigned key, bool down, bool west, bool shift) {
        if (!shift || (key == 55 && !down)) chosen = false;
        // Keep ownership through release even across a screen or track change.
        if (key < 50 && swallowed[key]) {
            if (!down) swallowed[key] = false;
            return true;
        }
        if (!west || !down) return false;
        const unsigned number = slot(key);
        if (shift && number) {
            module = module == number ? 0 : number;
            page = 0;
            chosen = true;
        } else if (module && !shift && key >= 6 && key <= 9) {
            page = key - 6;
        } else if (!(module && key >= 10 && key <= 13)) {
            return false;
        }
        swallowed[key] = true;
        return true;
    }
};
}
