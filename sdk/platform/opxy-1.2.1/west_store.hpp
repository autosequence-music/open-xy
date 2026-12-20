#pragma once
#include "rack.h"
#include <stock.hpp>

namespace west_store {
using opxy::u32;
using opxy::u8;
using performer::Bank;
// The deserializer loads into the other project buffer. Never replace
// the playing project's rack on an unsuccessful or pending load.
struct Track {
    Bank banks[2];
    modular::SlotOrder order;
    volatile u32 published;
    u32 revision;
    const Bank& read() const { return banks[published]; }
    void publish(const Bank& patch) {
        unsigned next = published ^ 1u;
        banks[next] = patch;
        __asm__ volatile("" ::: "memory");
        published = next;
        if (!++revision) ++revision;
    }
};
struct Project {
    u32 owner;
    Track tracks[8];
};
extern Project projects[2];
inline u32 current() {
    return opxy::platform::word(0x840a0524);
}
inline Project* find(u32 id) {
    for (auto& p : projects)
        if (id && p.owner == id) return &p;
    return nullptr;
}
inline Project& prepare(u32 id) {
    Project* old = find(id);
    Project& p = old ? *old : projects[projects[0].owner == current() ? 1 : 0];
    Bank init;
    init.reset();
    for (auto& t : p.tracks) {
        t.order = {};
        t.publish(init);
    }
    p.owner = id;
    return p;
}
inline void clear_projects() {
    for (auto& rack : projects)
        if (rack.owner) prepare(rack.owner);
}
static inline Project& get(u32 id) {
    Project* p = find(id);
    return p ? *p : prepare(id);
}
extern volatile u32 songTick;
extern Track received[8];
extern volatile u8 capture[8][performer::MeterBytes], display[8][performer::MeterBytes];
inline volatile u8* meters(u32 t) {
    return t < 8 ? capture[t] : nullptr;
}
extern u32 muteTrack, muteCable;
void sync();
inline const Bank& audio(u32 track, const Bank& fallback) {
    return track < 8 && received[track].revision ? received[track].read() : fallback;
}
enum { bytes = 8 * (Bank::bytes + modular::SlotOrder::bytes) };
// Prefix plus closing quote and brace fit in 64 bytes.
static_assert(bytes * 2 + 64 <= 3584, "companion reservation");
} // namespace west_store
