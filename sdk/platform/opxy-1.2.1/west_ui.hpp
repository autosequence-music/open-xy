#pragma once
#include "navigation.hpp"
#include "screen.hpp"

namespace west_ui {
using namespace opxy;
using namespace opxy::platform;
extern "C" {
extern const char west_engine_id[] __asm__("west_engine_id");
void stock_key(const u32*) __asm__("west_stock_key");
void stock_turn(u32, const i32*) __asm__("west_stock_turn");
void key(const u32*) __asm__("west_key");
void turn(u32, const i32*) __asm__("west_turn");
}

Navigation nav;
u32 owner;
bool selected() {
    const u32 track = byte(kSelectedTrack);
    const u32 screen_id = word(kScreen);
    // Shift can open the stock play settings (2) or sends (3). Never cover a picker or dialog.
    if (track < 8 && byte(0x08023c48) && !word(0x840a0528) &&
        (screen_id == 0 || ((screen_id == 2 || screen_id == 3) && shift_held()))) {
        const u32 pattern = stock<u32(u32)>(0x8d587708)(track);
        if (pattern && word(pattern + 0x18) == reinterpret_cast<u32>(west_engine_id)) {
            if (owner != pattern) nav.leave();
            owner = pattern;
            return true;
        }
    }
    nav.leave();
    owner = 0;
    return false;
}

void key(const u32* event) {
    if (!nav.consume(event[0], event[1] != 0, selected(), shift_held())) stock_key(event);
}

void turn(u32 knob, const i32* event) {
    if (knob < 4 && selected() && (nav.module || nav.menu(shift_held()))) return;
    stock_turn(knob, event);
}

namespace {
struct Panel {
    screen::Base base;
    bool constructed;
    bool load(const char* asset) {
        if (!constructed) {
            screen::base_construct(&base, 0, asset);
            constructed = true;
        }
        if (!base.svg) stock<void(void*)>(0x8d520ce0)(&base);
        return base.svg != nullptr;
    }
    void text(const char* id, const char* value) {
        auto* node = screen::text_node(screen::find(&base, id));
        if (node) screen::set_text(node, value);
    }
};
Panel list, detail;
}
void frame() {
    if (!selected()) return;
    const bool shift = shift_held();
    if (!shift) nav.chosen = false;
    if (nav.menu(shift)) {
        if (!list.load("westlist.svg")) return;
        list.text("hint", nav.module ? "same key to exit" : "select a module");
        screen::draw(&list.base);
    } else if (nav.module && detail.load("westpage.svg")) {
        const char* names[] = {"function A", "function B", "function C", "function D",
            "complex oscillator", "timbre", "low pass gate", "uncertainty", "processor", "shifter"};
        char number[] = "slot 0";
        number[5] += nav.module % 10;
        detail.text("slot", number);
        detail.text("name", names[nav.module - 1]);
        detail.text("page", nav.page == 0 ? "M1" : nav.page == 1 ? "M2" : nav.page == 2 ? "M3" : "M4");
        screen::draw(&detail.base);
    }
}
}
