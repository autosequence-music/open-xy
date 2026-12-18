#pragma once
#include "west_store.hpp"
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
    if (track < 8 && west_store::current() && byte(0x08023c48) && !word(0x840a0528) &&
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

using west::Bank;
using west::West;
bool redraw;
west_store::Track& track_state() {
    return west_store::get(west_store::current()).tracks[byte(kSelectedTrack)];
}
void commit(west_store::Track& track, const Bank& edit) {
    track.publish(edit);
    stock<void()>(0x8d585ee8)(); // Stock dirty notification, like a parameter edit.
}
void key(const u32* event) {
    bool active = selected(), dirty = false;
    Bank edit;
    if (active) edit = track_state().read();
    if (!nav.consume(event[0], event[1] != 0, shift_held(), active ? &edit : nullptr, dirty))
        stock_key(event);
    else {
        if (dirty) commit(track_state(), edit);
        redraw = true;
    }
}
void turn(u32 knob, const i32* event) {
    if (knob < 4 && selected() && (nav.pos.slot || nav.menu(shift_held()))) {
        if (!nav.menu(shift_held())) {
            auto& track = track_state();
            Bank edit = track.read();
            if (nav.turn(edit, knob, modular::clamp(event[1], -100, 100))) commit(track, edit);
            redraw = true;
        }
        return;
    }
    stock_turn(knob, event);
}
namespace {
struct Label {
    char str[44];
    unsigned n;
    void add(const char* s) {
        while (*s && n < sizeof(str) - 1)
            str[n++] = *s++;
        str[n] = 0;
    }
    void number(int x) {
        if (x < 0) {
            add("-");
            x = -x;
        }
        if (x > 9) number(x / 10);
        char d[] = {char('0' + x % 10), 0};
        add(d);
    }
};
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
    void move(const char* id, int x, int y, int width = 1) {
        auto* path = screen::path_node(screen::find(&base, id));
        if (path) {
            const i32 matrix[9] = {width * 1024, 0, 0, 0, 1024, 0, x * 1024, y * 1024, 1024};
            screen::set_matrix(&path->leaf, matrix);
        }
    }
};
Panel list, detail;
void tile(const Bank& b, unsigned r, unsigned k) {
    unsigned id = nav.page()->cell[r][k];
    bool on = id && r == nav.pos.row;
    if (nav.mode == Navigation::Pick) on = on && nav.fits(id);
    if (nav.mode == Navigation::Routes) on = on && nav.jack == id;
    int x = 6 + 118 * k, y = 36 + 61 * r;
    char suffix[] = {char('a' + r * 4 + k), 0};
    Label lit = {};
    lit.add("lit");
    lit.add(suffix);
    detail.move(lit.str, on ? x : 600, y);
    const char* name = "";
    Label value = {};
    if (!r) {
        const signed char dot[21][2] = {{-5, 5},  {-6, 4},  {-7, 2},  {-7, 1}, {-7, -1}, {-6, -3}, {-6, -4},
                                        {-5, -5}, {-3, -6}, {-2, -7}, {0, -7}, {2, -7},  {3, -6},  {5, -5},
                                        {6, -4},  {6, -3},  {7, -1},  {7, 1},  {7, 2},   {6, 4},   {5, 5}};
        unsigned step = id ? (b.value[id] + 2) / 5 : 0;
        Label dial = {}, meter = {};
        dial.add("dial");
        dial.add(suffix);
        meter.add("meter");
        meter.add(suffix);
        detail.move(dial.str, id ? x + 16 : 600, y + 37);
        detail.move(meter.str, id ? x + 16 + dot[step][0] : 600, y + 37 + dot[step][1]);
        if (id) {
            name = West::param(id).name;
            West::format(value, id, b.value[id]);
        }
    } else {
        Label ring = {}, dot = {};
        ring.add("ring");
        ring.add(suffix);
        dot.add("dot");
        dot.add(suffix);
        unsigned count = 0, peer = 0;
        if (id) {
            name = West::jack(id).name;
            for (unsigned i = 0; i < b.count; ++i) {
                const auto& c = b.cables[i];
                if (c.from == id || c.to == id) {
                    ++count;
                    peer = c.from == id ? c.to : c.from;
                }
            }
            if (count == 1 && r == 1)
                value.add(West::jack(peer).name);
            else if (count) {
                value.number(count);
                value.add(r == 1 ? " in" : " out");
            } else
                value.add("open");
        }
        detail.move(ring.str, id ? x + 15 : 600, y + 38);
        detail.move(dot.str, count ? x + 15 : 600, y + 38);
    }
    for (unsigned bright = 0; bright < 2; ++bright) {
        Label a = {}, v = {};
        a.add(bright ? "on" : "off");
        v = a;
        a.add(suffix);
        v.add("v");
        v.add(suffix);
        detail.text(a.str, on == bright ? name : "");
        detail.text(v.str, on == bright ? value.str : "");
    }
}
void popup(const Bank& b) {
    bool show = nav.mode == Navigation::Routes;
    unsigned col = 0;
    if (show)
        while (col < 4 && nav.page()->cell[nav.pos.row][col] != nav.jack)
            ++col;
    int x = col < 2 ? 242 : 6;
    detail.move("menu", show ? x : 600, 34);
    unsigned n = show ? nav.count(b) : 0;
    unsigned first = nav.index > 2 ? nav.index - 2 : 0;
    if (n >= 3 && first > n - 3) first = n - 3;
    detail.move("cursor", show ? x + 4 : 600, nav.index == n ? 176 : 65 + 35 * (nav.index - first));
    for (unsigned side = 0; side < 2; ++side) {
        bool visible = show && (side == (col < 2));
        char head[] = "ljack", add[] = "ladd";
        head[0] = add[0] = side ? 'r' : 'l';
        Label title = {};
        if (visible) {
            title.add(West::jack(nav.jack).name);
            title.add("  /  ");
            title.number(n);
            title.add(nav.pos.row == 1 ? " in" : " out");
        }
        detail.text(head, title.str);
        detail.text(add, visible ? (nav.pos.row == 1 ? "+ add source" : "+ add destination") : "");
        for (unsigned j = 0; j < 3; ++j) {
            char to[] = "lto0", amt[] = "lamt0", del[] = "ldel0";
            to[0] = amt[0] = del[0] = head[0];
            to[3] = amt[4] = del[4] = char('0' + j);
            Label dest = {}, level = {};
            bool populated = visible && first + j < n;
            if (populated) {
                const auto& c = b.cables[nav.link(b, first + j)];
                unsigned peer = nav.peer(c);
                dest.number(nav.locate(peer).slot % 10);
                dest.add(" ");
                dest.add(West::jack(peer).name);
                if (c.amount >= 0) level.add("+");
                level.number(c.amount);
                level.add("%");
            }
            detail.text(to, dest.str);
            detail.text(amt, level.str);
            detail.text(del, populated ? "remove" : "");
        }
    }
}
void refresh(const Bank& b) {
    Label title = {}, pg = {};
    title.number(nav.pos.slot % 10);
    title.add("  ");
    title.add(West::name(nav.pos.slot));
    title.add(" / ");
    title.add(nav.page()->title);
    pg.add("M");
    pg.number(1 + nav.pos.page);
    detail.text("title", title.str);
    detail.text("page", pg.str);
    detail.text("mode", nav.message                      ? nav.message
                        : nav.mode == Navigation::Pick   ? (nav.pos.row == 1 ? "pick input" : "pick output")
                        : nav.mode == Navigation::Routes ? "routes"
                        : nav.pos.row == 1               ? "inputs"
                        : nav.pos.row == 2               ? "outputs"
                                                         : "controls");
    for (unsigned r = 0; r < 3; ++r)
        for (unsigned k = 0; k < 4; ++k)
            tile(b, r, k);
    popup(b);
}
} // namespace
void frame() {
    west_store::sync();
    if (!selected()) return;
    bool shift = shift_held();
    if (!shift) nav.chosen = false;
    if (nav.menu(shift)) {
        if (!list.load("westlist.svg")) return;
        static bool initialized;
        if (!initialized) {
            for (unsigned i = 0; i < 10; ++i) {
                char id[] = "item0";
                id[4] = char('0' + i);
                Label label = {};
                label.number((i + 1) % 10);
                label.add(".  ");
                label.add(West::name(i + 1));
                list.text(id, label.str);
            }
            initialized = true;
        }
        Label heading = {};
        heading.add("west");
        if (nav.mode == Navigation::Choose) {
            heading.add("  /  ");
            heading.add(West::jack(nav.jack).name);
            heading.add("     M");
            heading.number(nav.pos.page + 1);
            heading.add(" back");
        }
        list.text("heading", heading.str);
        list.text("hint", nav.message ? nav.message
                          : nav.mode == Navigation::Choose
                              ? (nav.target() == 2 ? "select source" : "destination")
                          : nav.pos.slot ? "same key to exit"
                                         : "select module");
        screen::draw(&list.base);
    } else if (nav.pos.slot && detail.load("westpage.svg")) {
        if (redraw) {
            refresh(track_state().read());
            redraw = false;
        }
        screen::draw(&detail.base);
    }
}
} // namespace west_ui
