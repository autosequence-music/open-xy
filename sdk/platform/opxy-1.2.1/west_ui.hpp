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
extern "C" const char* west_label(unsigned track, unsigned i) {
    if (track >= 8 || i >= 4 || !west_store::current()) return "";
    const west::Bank& b = west_store::get(west_store::current()).tracks[track].read();
    return west::caption(b, b.value[west::Map1 + i]);
}
bool selected() {
    const u32 track = byte(kSelectedTrack);
    const u32 screen_id = word(kScreen);
    // Shift can open the stock play settings (2) or sends (3). Never cover a picker or dialog.
    if (track < 8 && west_store::current() && byte(0x08023c48) && !word(0x840a0528) &&
        (screen_id == 0 || ((screen_id == 2 || screen_id == 3) && shift_held()))) {
        const u32 pattern = stock<u32(u32)>(0x8d587708)(track);
        if (pattern && word(pattern + 0x18) == reinterpret_cast<u32>(west_engine_id)) {
            if (owner != pattern) {
                nav.leave();
                west_store::muteCable = 0;
            }
            owner = pattern;
            // Leave stock Shift views and numbered keys untouched on M2 through M4.
            return nav.ownsPage(word(0x080238bc));
        }
    }
    nav.leave();
    west_store::muteCable = 0;
    owner = 0;
    return false;
}

using west::Bank;
using west::West;
bool redraw;
// Coalesce turns until the next frame. A key or page change always wins.
unsigned turned;
west_store::Track& track_state() {
    return west_store::get(west_store::current()).tracks[byte(kSelectedTrack)];
}
void commit(west_store::Track& track, const Bank& edit) {
    track.publish(edit);
    stock<void()>(0x8d585ee8)(); // Stock dirty notification, like a parameter edit.
}
void key(const u32* event) {
    bool active = selected(), dirty = false;
    const bool swapping = nav.moving && shift_held();
    Bank edit;
    if (active) edit = track_state().read();
    if (!nav.consume(event[0], event[1] != 0, shift_held(), active ? &edit : nullptr, dirty, active ? &track_state().order : nullptr))
        stock_key(event);
    else {
        west_store::muteCable = nav.audition;
        west_store::muteTrack = byte(kSelectedTrack);
        if (dirty && swapping) {
            // Key placement is local to the UI. No new DSP bank is needed.
            stock<void()>(0x8d585ee8)();
        } else if (dirty) commit(track_state(), edit);
        redraw = true;
    }
}
int motion(int value, const i32* event, unsigned range) {
    const unsigned unit = range == 100 ? 21474836u : 10737418u;
    const int next = stock<i32(i32, const i32*, i32, i32)>(0x8d4d6cc8)(value * unit, event, 3, -1);
    return int(((unsigned(next) >> 8) * range + (1u << 22)) >> 23) - value;
}
void turn(u32 knob, const i32* event) {
    if (knob < 4 && selected() && (nav.pos.slot || nav.menu(shift_held()))) {
        if (nav.menu(shift_held())) {
            if (!knob && event[1]) nav.scroll(modular::clamp(event[1], -10, 10), track_state().order);
        } else {
            auto& track = track_state();
            Bank edit = track.read();
            int d = modular::clamp(event[1], -100, 100);
            // Use the stock continuous editor with the same speed profile as
            // instrument controls. Lists and switches still use plain detents.
            bool cell = false, amount = false;
            bool hadMessage = nav.message != nullptr;
            if (nav.mode == Navigation::Edit && !nav.loading && !nav.factory() && !nav.overview()) {
                unsigned id = nav.page()->cell[0][knob];
                cell = west::continuous(id);
                if (cell) d = motion(edit.value[id], event, 100);
            } else if (nav.mode == Navigation::Routes && knob == 1) {
                unsigned i = nav.link(edit, nav.index);
                amount = i < edit.count;
                if (amount) d = motion(100 + edit.cables[i].amount, event, 200);
            }
            bool changed = nav.turn(edit, knob, d);
            if (changed) commit(track, edit);
            if ((!cell && !amount) || hadMessage) redraw = true;
            else if (changed) turned |= 1u << knob;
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
    unsigned ink(unsigned index) {
        char id[] = "ink0";
        id[3] += index;
        auto* swatch = screen::path_node(screen::find(&base, id));
        return swatch ? swatch->fill : 0;
    }
    void move(const char* id, int x, int y, int width = 1, int dy = 0, unsigned fill = 0) {
        auto* path = screen::path_node(screen::find(&base, id));
        if (path) {
            if (fill && path->fill != fill) {
                screen::set_fill(path, fill);
                screen::invalidate(path);
            }
            const i32 matrix[9] = {width * 1024, dy * 1024, 0, 0, 1024, 0, x * 1024, y * 1024, 1024};
            screen::set_matrix(&path->leaf, matrix);
        }
    }
};
Panel list, detail;
// After the first successful load, the opaque module screen completely
// covers the macro page. Keep stock selection and other overlays running.
extern "C" bool west_detail_visible() {
    return nav.pos.slot && detail.base.svg && !nav.loading && !nav.overview() &&
           !nav.menu(shift_held()) && selected() && nav.pos.slot;
}
int wave(unsigned id) {
    using namespace west;
    switch (id) {
    case Triangle:
    case ModTri:
        return 0;
    case Square:
    case ModSquare:
    case KeyGate:
        return 1;
    case Sine:
        return 2;
    case Main:
        return 3;
    case Saw:
        return 4;
    case Env:
    case AHDSR:
    case DAHR:
    case ADAR:
        return 5 + id - Env;
    default:
        return -1;
    }
}
__attribute__((noinline)) void tile(const Bank& b, unsigned r, unsigned k) {
    unsigned id = nav.page()->cell[r][k];
    bool tuning = nav.pos.slot == 5 && nav.pos.page == 1 && r == 1 && k == 1 && !nav.mapping && nav.mode == Navigation::Edit;
    bool on = (id || tuning) && (nav.mapping ? !r && west::continuous(id) : r == nav.pos.row);
    if (nav.mode == Navigation::Pick) on = on && nav.fits(id);
    if (nav.mode == Navigation::Routes) on = on && nav.jack == id;
    int x = 6 + 118 * k, y = r == 0 ? 34 : r == 1 ? 114 : 170;
    char suffix[] = {char('a' + 4 * r + k), 0};
    const char* name = "";
    Label value = {};
    unsigned count = 0, peer = 0;
    if (id && !r) {
        name = id == west::GlideSeq && nav.pos.slot == 3 ? "glide" : west::caption(b, id);
        unsigned displayId = !nav.pos.page && west::stepped(b, nav.pos.slot) ? west::Step1 + k : id;
        if (id == west::Ratio && b.value[west::RatioMode]) {
            int ratio = modular::clamp(b.value[id] * 4, 1, 400);
            value.number(ratio / 100);
            value.add(".");
            if (ratio % 100 < 10) value.add("0");
            value.number(ratio % 100);
            value.add("x");
        } else if (id == west::FxRate && west::effect(b.value[west::Effect]) != west::Bypass) {
            int rate = b.value[id];
            if (west::effect(b.value[west::Effect]) == west::Echo) {
                value.number(((3 + rate * 5 / 4) * 640 + 220) / 441);
                value.add(" ms");
            } else {
                int tenths = 5 + rate * rate;
                if (tenths >= 1000) {
                    value.number((tenths + 5) / 10);
                } else {
                    value.number(tenths / 10);
                    value.add(".");
                    value.number(tenths % 10);
                }
                value.add(" Hz");
            }
        } else West::format(value, displayId, id == west::Factory ? west::sounds[nav.preset].value : b.value[id]);
    } else if (tuning) {
        name = "tuning";
        value.add(b.value[west::RatioMode] ? "ratio" : "Hz");
    } else if (id) {
        name = west::portName(b, id);
        for (unsigned i = 0; i < b.count; ++i) {
            auto& c = b.cables[i];
            if (c.from == id || c.to == id) {
                ++count;
                peer = c.from == id ? c.to : c.from;
            }
        }
        if (count == 1)
            value.add(west::portName(b, peer));
        else if (count) {
            value.number(count);
            value.add(r == 1 ? " sources" : " dests");
        } else
            value.add("open");
    }
    bool dim = !on && (nav.mapping || nav.mode != Navigation::Edit);
    for (unsigned bright = 0; bright < 3; ++bright) {
        bool visible = (id || tuning) && (dim ? 2u : unsigned(on)) == bright;
        if (turned && !visible) continue;
        auto node = [&](const char* part) {
            Label a = {};
            a.add(bright == 2 ? "dim" : bright ? "on" : "off");
            a.add(part);
            a.add(suffix);
            return a;
        };
        if (!turned) {
            detail.move(node("bg").str, visible ? x : 600, y);
            detail.text(node("").str, visible ? name : "");
        }
        if (r < 2) detail.text(node("v").str, visible ? value.str : "");
    }
    auto shape = [&](const char* part) {
        Label id = {};
        id.add(part);
        id.add(suffix);
        return id;
    };
    bool present = id || tuning;
    unsigned fill = turned ? 0 : detail.ink(dim ? 2 : unsigned(on));
    if (!r) {
        static const signed char dot[51][2] = {
            {-8,8}, {-8,7}, {-9,6}, {-10,5}, {-10,4}, {-10,3}, {-11,2}, {-11,1}, {-11,0},
            {-11,-1}, {-11,-2}, {-11,-3}, {-10,-4}, {-10,-5}, {-9,-6}, {-9,-6}, {-8,-7}, {-8,-8},
            {-7,-9}, {-6,-9}, {-5,-10}, {-4,-10}, {-3,-11}, {-2,-11}, {-1,-11}, {0,-11}, {1,-11},
            {2,-11}, {3,-11}, {4,-10}, {5,-10}, {6,-9}, {7,-9}, {8,-8}, {8,-7}, {9,-6},
            {9,-6}, {10,-5}, {10,-4}, {11,-3}, {11,-2}, {11,-1}, {11,0}, {11,1}, {11,2},
            {10,3}, {10,4}, {10,5}, {9,6}, {8,7}, {8,8},
        };
        unsigned v = b.value[id];
        if (id == west::Factory) v = nav.preset * 100 / (west::SoundCount - 1);
        if (id == west::Length || id == west::Rotate) v = modular::clamp(v, 0, 7) * 100 / 7;
        if (id == west::SeqOrder) v = v <= 2 ? v * 50 : 0;
        if (west::role(id) == west::TypeB || id == west::TypeD) v = west::model(v) * 100 / (west::ModelCount - 1);
        unsigned step = (v + 1) >> 1;
        bool slider = nav.pos.slot == 1 && !nav.pos.page;
        if (!turned) {
            detail.move(shape("dial").str, present && !slider ? x + 27 : 600, y + 49, 1, 0, fill);
            detail.move(shape("rail").str, present && slider ? x + 27 : 600, y + 27, 1, 0, fill);
        }
        detail.move(shape("dot").str, present && !slider && !dim ? x + 27 + dot[step][0] : 600,
                    y + 49 + dot[step][1]);
        detail.move(shape("slide").str, present && slider ? x + 12 : 600, y + 66 - v * 39 / 100, 1, 0, fill);
    } else {
        detail.move(shape("ring").str, id ? x + 23 : 600, y + 25, 1, 0, fill);
        detail.move(shape("dot").str, count ? x + 23 : 600, y + 25, 1, 0, fill);
    }
    int w = r == 2 ? wave(id) : -1;
    if (w >= 0) {
        char id[] = "wave0";
        id[4] += w;
        detail.move(id, x + 46, y + 7, 1, 0, fill);
    }
}
void graph(const Bank& b) {
    using namespace west;
    bool large = nav.pos.page == 2;
    int x = 14, y = large ? 147 : 212, h = large ? 90 : 33, width = large ? 450 : 325;
    int length[] = {12 + b.value[Delay] * 3, 12 + b.value[Attack] * 2, 12 + b.value[Hold] * 3,
                    20 + b.value[Decay] * 8};
    int tail = 40 + b.value[Release] * 8;
    int total = length[0] + length[1] + length[2] + length[3] + tail;
    for (int i = 0; i < 4; ++i) {
        char pulse[] = "pulse0";
        pulse[5] = char('0' + i);
        detail.move(pulse, nav.pos.slot == 1 && large && nav.mode == Navigation::Edit ? 52 + 118 * i : 600,
                    177);
    }
    int px = x, py = y;
    for (int j = 0; j < 12; ++j) {
        Label id = {};
        id.add("line");
        id.number(j);
        bool show =
            nav.pos.slot == 1 && (nav.pos.page == 1 || nav.pos.page == 2) && nav.mode != Navigation::Routes;
        int nx = px, ny = py;
        if (j < 3) {
            nx += width * length[j] / total;
            if (j == 1) ny -= h;
        } else if (j < 11) {
            int t = (10 - j) * 100 / 8;
            t = t * (100 - b.value[Curve] + t * b.value[Curve] / 100) / 100;
            ny = y - h * (b.value[Sustain] + (100 - b.value[Sustain]) * t / 100) / 100;
            nx = x + width * (total - tail - length[3] * (10 - j) / 8) / total;
        } else {
            nx = x + width;
            ny = y;
        }
        if (j < 3 || j == 10) {
            char guide[] = "guide0";
            guide[5] = j == 10 ? '3' : char('0' + j);
            detail.move(guide, show && large ? nx : 600, 42);
        }
        detail.move(id.str, show ? px : 600, py, nx - px, ny - py);
        px = nx;
        py = ny;
    }
}
__attribute__((noinline)) void popup(const Bank& b) {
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
    bool selected = show && nav.index < n;
    int y = 95 + 37 * (nav.index - first);
    detail.move("cue0", selected ? x + 6 : 600, y);
    detail.move("cue1", selected ? x + 108 : 600, y);
    detail.move("cue2", selected ? x + 170 : 600, y);
    detail.move("zero", selected ? x + 135 : 600, y - 2);
    int depth = 0;
    detail.move("action", show && nav.index == n ? x + 4 : 600, 180);
    for (unsigned side = 0; side < 2; ++side) {
        bool visible = show && (side == (col < 2));
        char head[] = "ljack", add[] = "ladd";
        head[0] = add[0] = side ? 'r' : 'l';
        Label title = {};
        if (visible) {
            title.add(west::portName(b, nav.jack));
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
            int amount = 0;
            if (populated) {
                const auto& c = b.cables[nav.link(b, first + j)];
                amount = c.amount;
                unsigned peer = nav.peer(c);
                dest.number(track_state().order.key(west::baseSlot(nav.locate(peer).slot)) % 10);
                dest.add(" ");
                dest.add(west::portName(b, peer));
                if (c.amount >= 0) level.add("+");
                level.number(c.amount);
                level.add("%");
            }
            detail.text(to, dest.str);
            bool focus = populated && first + j == nav.index;
            detail.text(amt, level.str);
            if (side == (col < 2)) {
                char base[] = "base0", bar[] = "bar0";
                base[4] = bar[3] = char('0' + j);
                int dx = amount * 27 / 100;
                if (focus) depth = dx;
                detail.move(base, populated && !focus ? x + 108 : 600, 96 + 37 * j);
                detail.move(bar, dx && !focus ? x + 135 + (dx < 0 ? dx : 0) : 600,
                            96 + 37 * j, dx < 0 ? -dx : dx);
            }
            detail.text(del, populated ? "remove" : "");
        }
    }
    detail.move("depth", depth ? x + 135 + (depth < 0 ? depth : 0) : 600,
                y, depth < 0 ? -depth : depth);
}
// Keep decorative cap paths independent of row selection and patch focus.
__attribute__((noinline)) void caps(const Bank& b) {
    bool slide = nav.pos.slot == 1 && !nav.pos.page;
    for (int k = 0; k < 4; ++k) {
        int x = 6 + 118 * k;
        unsigned id = nav.page()->cell[0][k];
        char face[] = "facea", cap[] = "capa";
        face[4] += k;
        cap[3] += k;
        bool show = id && nav.mode == Navigation::Edit && (!nav.mapping || west::continuous(id));
        detail.move(face, show && !slide ? x + 27 : 600, 83);
        detail.move(cap, show && slide ? x + 14 : 600, 102 - b.value[id] * 39 / 100);
    }
}
void overlays(const Bank& b) {
    caps(b);
    bool factory = !nav.mapping && nav.factory();
    detail.text("preset", factory ? west::sounds[nav.preset].name : "");
    detail.text("load", !factory    ? ""
                        : nav.armed ? "press again to replace this rack"
                                    : "turn to browse  /  click to load");
}
__attribute__((noinline)) void animate(bool force) {
    using namespace west;
    static unsigned last, quiet;
    unsigned track = byte(kSelectedTrack);
    volatile u8* values = west_store::display[track];
    unsigned serial = values[0];
    bool changed = serial != last;
    last = serial;
    if (changed)
        quiet = 0;
    else if (quiet < 9)
        ++quiet;
    if (!force && !changed && quiet != 8) return;
    bool active = serial && quiet < 8 && !nav.mapping && !nav.loading && nav.mode == Navigation::Edit;
    auto cv = [&](unsigned id) {
        return active && id ? modular::clamp(int(values[id]) - 100, -100, 100) : 0;
    };
    for (unsigned k = 0; k < 4; ++k) {
        char id[] = "motion0";
        id[6] += k;
        unsigned in = nav.page()->cell[1][k], out = nav.page()->cell[2][k];
        int m = cv(in);
        int x = 6 + 118 * k;
        int span = m * 50 / 100;
        bool linked = in && West::jack(in).kind == modular::CV && nav.page()->cell[0][k];
        detail.move(id, linked && span ? x + 57 + (span < 0 ? span : 0) : 600, 105, span < 0 ? -span : span);
        for (unsigned r = 0; r < 2; ++r) {
            char bar[] = "vol0";
            bar[3] += k + 4 * r;
            unsigned port = r ? out : in;
            int n = cv(port);
            int len = (n < 0 ? -n : n) * 63 / 100;
            detail.move(bar, len && West::jack(port).kind != modular::Audio ? x + 43 : 600, r ? 216 : 162,
                        len);
        }
        char pos[] = "phase0";
        pos[5] += k;
        detail.move(pos, nav.pos.slot == 1 && nav.pos.page == 2 && cv(Stage1 + k) ? x + 4 : 600, 166);
    }
    bool scope =
        active && ((nav.pos.slot == 5 && nav.pos.page >= 2) || (nav.pos.slot == 10 && nav.pos.page != 1));
    for (int j = 0; j < 31; ++j) {
        Label id = {};
        id.add("trace");
        id.number(j);
        int y = scope ? 194 - (int(values[84 + j]) - 128) / 8 : 194;
        int next = scope ? 194 - (int(values[85 + j]) - 128) / 8 : 194;
        detail.move(id.str, scope ? 7 + 15 * j : 600, y, 15, next - y);
    }
}

__attribute__((noinline)) void refresh(const Bank& b) {
    Label title = {}, pg = {};
    title.number(track_state().order.key(west::baseSlot(nav.pos.slot)) % 10);
    title.add("  ");
    title.add(west::module(b, nav.pos.slot));
    title.add(" / ");
    if (!nav.pos.page && west::stepped(b, nav.pos.slot)) {
        auto type = west::model(b.value[west::generatorParam(nav.pos.slot)]);
        title.add(type == west::Gates ? "widths" : "voltages");
    } else title.add(nav.page()->title);
    pg.add("M");
    pg.number(1 + nav.pos.page);
    detail.text("title", title.str);
    detail.text("page", pg.str);
    Label pick = {};
    pick.add("map ");
    pick.number(nav.mapping);
    detail.text("mode", nav.message                      ? nav.message
                        : nav.mapping ? pick.str
                        : nav.mode == Navigation::Pick   ? (nav.pos.row == 1 ? "pick input" : "pick output")
                        : nav.mode == Navigation::Routes ? "routes"
                        : nav.pos.row == 1               ? "inputs"
                        : nav.pos.row == 2               ? "outputs"
                                                         : "controls");
    detail.move("row", 403, 8 + 7 * (nav.mapping ? 0 : nav.pos.row));
    for (char wave[] = "wave0"; wave[4] <= '8'; ++wave[4]) detail.move(wave, 600, 0);
    graph(b);
    for (unsigned r = 0; r < 3; ++r)
        for (unsigned k = 0; k < 4; ++k)
            tile(b, r, k);
    popup(b);
    overlays(b);
}
// Both pickers reuse the cable overview's five full-width rows.
__attribute__((noinline)) void rows(const Bank& b, bool show) {
    const bool loading = show && nav.loading;
    unsigned count = loading ? nav.rows() : b.count;
    unsigned focus = loading ? nav.loading - 1 : count ? modular::clamp(nav.cursor, 0, count - 1) : 0;
    unsigned first = loading ? modular::clamp(int(focus) - 2, 0, count > 5 ? count - 5 : 0)
                             : focus > 4 ? focus - 4 : 0;
    list.move("rowbar", show && count ? 6 : 600, 47 + 33 * (focus - first));
    if (show) {
        list.move("selected", 600, 0);
        Label title = {};
        if (loading) {
            title.add("load ");
            title.number(track_state().order.key(west::baseSlot(nav.pos.slot)) % 10);
            title.add("   /   ");
            title.add(nav.selector() == west::Effect && !nav.replacing ? "effects" : west::module(b, nav.pos.slot));
            title.add("    ");
        } else title.add("M4   cables     ");
        title.number(count ? focus + 1 : 0);
        title.add(" / ");
        title.number(count);
        list.text("heading", title.str);
        list.text("hint", !loading ? "1 source   2 dest" : nav.confirm ? "click to unplug" : "turn + click 1");
        for (unsigned i = 0; i < 10; ++i) {
            char id[] = "item0";
            id[4] += i;
            list.text(id, "");
        }
    }
    for (unsigned j = 0; j < 5; ++j) {
        Label a = {}, d = {}, amount = {};
        unsigned index = first + j;
        bool visible = show && index < count;
        if (visible && loading) {
            auto options = nav.options();
            bool restore = index == options.count;
            a.add(restore ? west::West::name(nav.replacing) : options.items[index].name);
            if (index == nav.currentChoice(b)) amount.add("now");
        } else if (visible) {
            const auto& c = b.cables[first + j];
            a.number(track_state().order.key(west::baseSlot(nav.locate(c.from).slot)) % 10);
            a.add("   ");
            a.add(west::portName(b, c.from));
            d.number(track_state().order.key(west::baseSlot(nav.locate(c.to).slot)) % 10);
            d.add("   ");
            d.add(west::portName(b, c.to));
            if (c.amount > 0) amount.add("+");
            amount.number(c.amount);
            amount.add("%");
        }
        auto cell = [&](const char* name, const char* value) {
            Label id = {};
            id.add(name);
            id.number(j);
            list.text(id.str, value);
        };
        cell("from", a.str);
        cell("to", d.str);
        cell("depth", amount.str);
        cell("arrow", visible && !loading ? "->" : "");
    }
}
} // namespace
void frame() {
    west_store::sync();
    if (!selected()) return;
    bool shift = shift_held();
    if (!shift) nav.chosen = false;
    static u32 prior = 0xffffffffu;
    static modular::SlotOrder priorOrder;
    static bool showing;
    if (!nav.mapping && (nav.loading || nav.overview()) && !nav.menu(shift)) {
        if (!list.load("westlist.svg")) return;
        if (redraw || !showing) rows(track_state().read(), true);
        showing = true;
        redraw = false;
        prior = 0xffffffffu;
        screen::draw(&list.base);
    } else if (nav.menu(shift)) {
        if (!list.load("westlist.svg")) return;
        if (showing || prior == 0xffffffffu) rows(track_state().read(), false);
        showing = false;
        const Bank& currentBank = track_state().read();
        u32 types = currentBank.value[west::TypeB] * 256 + currentBank.value[west::TypeD];
        const auto& order = track_state().order;
        static west::Byte previous[west::ExtraCount];
        types |= u32(currentBank.value[west::Expansion]) << 16;
        bool changed = prior != types;
        for (unsigned i = 0; i < west::ExtraCount; ++i) {
            auto type = currentBank.value[west::Extra + 8 * i + 4];
            if (previous[i] != type) changed = true;
            previous[i] = type;
        }
        for (unsigned i = 1; i <= 10; ++i)
            if (order.module(i) != priorOrder.module(i)) changed = true;
        if (changed) {
            priorOrder = order;
            for (unsigned i = 0; i < 10; ++i) {
                char id[] = "item0";
                id[4] = char('0' + i);
                Label label = {};
                label.number((i + 1) % 10);
                label.add(".  ");
                unsigned slot = west::activeSlot(currentBank.value, order.module(i + 1));
                label.add(west::module(currentBank, slot));
                if (slot == 2 || slot == 4) label.add(slot == 2 ? " B" : " D");
                list.text(id, label.str);
            }
            prior = types;
        }
        Label heading = {};
        heading.add("west");
        if (nav.moving) {
            heading.add("  /  swap ");
            heading.number(nav.moving % 10);
            heading.add(" with...");
        } else if (nav.mapping) {
            heading.add("  /  map M1 knob ");
            heading.number(nav.mapping);
        } else if (nav.mode == Navigation::Choose) {
            heading.add("  /  ");
            heading.add(west::portName(track_state().read(), nav.jack));
            heading.add("     M");
            heading.number(nav.pos.page + 1);
            heading.add(" back");
        } else if (nav.mode == Navigation::Edit) {
            heading.add("    click knob 1 to open");
        }
        unsigned current = nav.selection(order) - 1;
        list.move("selected", current < 5 ? 6 : 250, 47 + 33 * (current % 5));
        list.text("heading", heading.str);
        list.text("hint", nav.moving ? "release to cancel"
                          : nav.message ? nav.message
                          : nav.mapping ? "M1 cancel"
                          : nav.mode == Navigation::Choose
                              ? (nav.target() == 2 ? "select source" : "destination")
                          : nav.mode == Navigation::Edit ? (order.module(current + 1) == 5 ? "2 swap   fixed"
                                                           : order.module(current + 1) == 10 ? "2 swap   3 fx"
                                                                                           : "2 swap   3 load")
                          : nav.pos.slot ? "same key to exit"
                                         : "select module");
        screen::draw(&list.base);
    } else if (nav.pos.slot && detail.load("westpage.svg")) {
        bool force = redraw;
        if (redraw) {
            turned = 0;
            refresh(track_state().read());
            redraw = false;
        } else if (turned) {
            const Bank& b = track_state().read();
            if (nav.mode == Navigation::Routes) popup(b);
            else {
                for (unsigned k = 0; k < 4; ++k)
                    if (turned & (1u << k)) tile(b, 0, k);
                if (nav.pos.slot == 1) {
                    if (!nav.pos.page) caps(b);
                    if (nav.pos.page == 1) graph(b);
                }
            }
            turned = 0;
        }
        animate(force);
        screen::draw(&detail.base);
    }
}
} // namespace west_ui
