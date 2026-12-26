#pragma once
#include "rack.h"

namespace west_ui {
struct Navigation : performer::PanelState {
    bool chosen, armed;
    unsigned preset,cursor,highlight,mapping,moving;
    // Count panel pages assigned to this key. Changing jack rows stays
    // within one page, and some modules put their fifth page on M4.
    template<class Text> void pageBadge(Text& out) const {
        const unsigned key = pageKey();
        unsigned current = 0, total = 0;
        for (unsigned i = 0; i < 9; ++i) {
            if (pageKey(i) != key || !performer::West::page(pos.slot, i)) continue;
            ++total;
            if (i == pos.page) current = total;
        }
        out.add("M");
        out.number(key + 1);
        if (total > 1) {
            out.add(" ");
            out.number(current);
            out.add("/");
            out.number(total);
        }
    }
    void dismiss() {message=nullptr;}
    unsigned selection(const modular::SlotOrder& order = {}) const {
        return highlight ? highlight : pos.slot ? order.key(performer::baseSlot(pos.slot)) : 1;
    }
    void scroll(int d, const modular::SlotOrder& order = {}) {
        highlight = modular::clamp(int(selection(order)) + d, 1, 10);
        message = nullptr;
    }
    bool mappingList() const { return mapping && !pos.slot; }
    bool mappedClick(performer::Bank& b, unsigned k) {
        unsigned id = page()->cell[0][k];
        if (!performer::continuous(id)) {
            message = "unavailable";
            return false;
        }
        assigning = id;
        assign(b, performer::Map1, mapping - 1);
        leave();
        return true;
    }
    bool overview() const { return pos.slot == 10 && pos.page == 3 && mode == Edit; }
    bool factory() const { return pos.slot == 10 && pos.page == 2 && mode == Edit; }
    bool turn(performer::Bank& b, unsigned k, int d) {
        if (mapping || audition) return false;
        if (overview()) {
            if (!k && d && b.count)
                cursor = modular::clamp(int(cursor) + (d > 0 ? 1 : -1), 0, int(b.count) - 1);
            return false;
        }
        if (factory()) {
            if (!k && d) preset = modular::clamp(int(preset) + (d > 0 ? 1 : -1), 0, performer::SoundCount - 1);
            message = nullptr;
            armed = false;
            return false;
        }
        return performer::PanelState::turn(b, k, d);
    }
    bool click(performer::Bank& b, unsigned k) {
        if (mapping) return mappedClick(b, k);
        if (overview()) {
            if (k < 2 && cursor < b.count) {
                auto& c = b.cables[cursor];
                pos = locate(k ? c.to : c.from);
            }
            return false;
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
            const auto voices = b.value[performer::PlayMode];
            performer::load_sound(b, preset);
            b.value[performer::PlayMode] = voices;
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
        return press(b, k);
    }
    unsigned momentary[4];
    bool releaseButtons(performer::Bank* patch) {
        bool changed = false;
        for (auto& id : momentary) {
            if (id && patch) {
                patch->value[id] = 0;
                changed = true;
            }
            id = 0;
        }
        return changed;
    }
    bool swallowed[50];
    void leave() {
        performer::PanelState::leave();
        chosen = armed = false;
        dismiss();
        mapping = highlight = moving = 0;
    }
    bool ownsPage(unsigned stockPage) const { return pos.slot != 0 || stockPage == 0; }
    bool menu(bool shift) const { return mappingList() || mode == Choose || (shift && !chosen); }

    static unsigned locateControl(unsigned id) {
        for (unsigned s = 1; s <= performer::West::slots; ++s)
            for (unsigned p = 0; p < 9; ++p) {
                auto pg = performer::West::page(s, p);
                if (!pg) break;
                for (unsigned k = 0; k < 4; ++k)
                    if (id && pg->cell[0][k] == id) return performer::baseSlot(s);
            }
        return 1;
    }
    static unsigned slot(unsigned key) {
        const unsigned char black[] = {27, 29, 31, 34, 36, 39, 41, 43, 46, 48};
        for (unsigned i = 0; i < 10; ++i)
            if (black[i] == key) return i + 1;
        return 0;
    }

    // Retain ownership of releases even after a track, page or Shift change.
    bool consume(unsigned key, bool down, bool shift, performer::Bank* b, bool& dirty, modular::SlotOrder* layout = nullptr) {
        dirty = false;
        if (!shift || (key == 55 && !down)) { chosen = false; moving = 0; }
        if (key == 55 && !down && mode != Choose && !mappingList()) highlight = 0;
        if ((key == 11 && !down) || (audition && down && key >= 6 && key <= 13 && key != 11)) {
            if (audition) cancelOverlay();
        }
        if (key < 50 && swallowed[key]) {
            if (!down) {
                swallowed[key] = false;
                if (key>=10 && key<=13 && momentary[key-10]) {
                    if (b) {
                        b->value[momentary[key-10]]=0;
                        dirty=true;
                    }
                    momentary[key-10]=0;
                }
            }
            return true;
        }
        if (!b || !down) return false;
        unsigned number = slot(key);
        modular::SlotOrder identity{};
        auto& order = layout ? *layout : identity;
        if (menu(shift) && key == 10) number = selection(order);
        // Only the ordinary Shift picker can edit the order. A source or
        // mapping picker always interprets numbers as a selection.
        if (shift && !chosen && layout && !mapping && mode == Edit && key == 11) {
            moving = moving ? 0 : selection(order);
            message = nullptr;
            swallowed[key] = true;
            return true;
        }
        if (shift && !chosen && !moving && !mapping && mode == Edit && key == 12) {
            dismiss();
            message = "fixed modules";
            swallowed[key] = true;
            return true;
        }
        if (moving && number) {
            dirty = moving != number;
            order.exchange(moving, number);
            moving = 0;
            highlight = number;
            message = nullptr;
            swallowed[key] = true;
            return true;
        }
        if ((shift || mode == Choose || mappingList()) && number) {
            highlight = 0;
            armed = false;
            dismiss();
            select(performer::activeSlot(b->value, order.module(number)));
            chosen = shift;
        } else if (!shift && mapping && key >= 6 && key <= 9 &&
                   (!pos.slot || (pageKey() == key - 6 && pos.slot != 3 && pos.slot != 10 &&
                                  !((pos.slot == 1 || pos.slot == 2) && pageKey() == 3)))) {
            leave();
        } else if (!shift && !pos.slot && !mapping && key >= 10 && key <= 13) {
            mapping = key - 9;
            highlight = order.key(locateControl(b->value[performer::Map1 + key - 10]));
        } else if (mappingList() && key >= 11 && key <= 13) {
            message = "use knob 1";
        } else if (pos.slot && !shift && key >= 6 && key <= 9) {
            armed = false;
            mkey(key-6);
            if (overview()) cursor = 0;
            if (factory()) preset = performer::soundIndex(b->value[performer::Factory]);
        } else if (pos.slot && !shift && key >= 10 && key <= 13) {
            unsigned id=page()->cell[0][key-10];
            if (mode==Edit && !mapping && performer::momentaryControl(id) &&
                (pos.row==modular::Controls || !page()->cell[pos.row][key-10])) {
                momentary[key-10]=id;
                b->value[id]=100;
                dirty=true;
            } else dirty = click(*b, key - 10);
        } else
            return false;
        swallowed[key] = true;
        return true;
    }
};
} // namespace west_ui
