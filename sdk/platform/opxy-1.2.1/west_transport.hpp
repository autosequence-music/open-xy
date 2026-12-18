#pragma once
#include "west_store.hpp"

// Existing SDK queue and codec, reversed snapshot direction. A complete
// patch fits one packet. No file, queue, or parsing work in render().
namespace west_store {
namespace wire = opxy_transport::telemetry;
Track received[8];
volatile u32 ack[8];
volatile u8 capture[8][96], display[8][96];
u32 muteTrack, muteCable;
static_assert(west::Ports <= 63, "meter capacity");
const u32 tag = 0x57455354; // WEST
const u32 words = (Bank::bytes + 3) / 4;
static_assert(words <= wire::fragment_words, "one packet per rack");
extern "C" const char west_engine_id[] __asm__("west_engine_id");
inline wire::u16 engine() {
    return wire::u16(reinterpret_cast<opxy::platform::Address>(west_engine_id));
}
// Lossy visual telemetry. The audio callback only publishes bytes. The
// background service sends at most one frame per 30 ms, after patch traffic.
const u32 meterTag = 0x57565343;
inline void scope_service(u32 now) {
    static u32 last, next, serial;
    static u8 sent[8];
    if (now - last < 30) return;
    last = now;
    for (unsigned n = 0; n < 8; ++n) {
        unsigned t = (next + n) & 7;
        volatile u8* src = capture[t];
        if (sent[t] == src[63]) continue;
        u32 data[24];
        u32 token = wire::xy_enter(nullptr);
        for (unsigned i = 0; i < 24; ++i) {
            volatile u8* q = src + 4 * i;
            data[i] = q[0] | (u32(q[1]) << 8) | (u32(q[2]) << 16) | (u32(q[3]) << 24);
        }
        sent[t] = src[63];
        wire::xy_leave(nullptr, token);
        if (!++serial) ++serial;
        wire::Header h = {
            wire::Kind::Snapshot, wire::Mode::Persistent, {engine(), u8(t), 1}, serial, meterTag, 24, 0, 24};
        wire::Packet packet;
        wire::XYQueue queue;
        if (wire::encode(h, data, packet)) wire::try_send(queue, packet);
        next = (t + 1) & 7;
        return;
    }
}
inline void scope_receive(const wire::Header& h, const u8* bytes) {
    if (h.key.track >= 8 || h.kind != wire::Kind::Snapshot || h.total != 24 || h.offset || h.count != 24)
        return;
    volatile u8* dest = display[h.key.track];
    for (unsigned i = 0; i < 96; ++i)
        dest[i] = bytes[wire::header_bytes + i];
}
inline bool matches(const wire::Header& h) {
    return h.key.track < 8 && h.key.engine == engine() && h.command == tag && h.total == words &&
           h.key.generation == 1 && h.mode == wire::Mode::Persistent;
}
inline bool deliver(wire::Packet& p) {
    wire::Header h;
    if (!wire::decode(p.bytes, p.size, h) || !matches(h) || h.kind != wire::Kind::Snapshot) return false;
    u32 t = h.key.track;
    Track& dst = received[t];
    if (!dst.revision || wire::newer(h.sequence, dst.revision)) {
        Bank b;
        if (!b.decode(p.bytes + wire::header_bytes)) return true;
        dst.publish(b);
        dst.revision = h.sequence;
    }
    h.kind = wire::Kind::Ack;
    h.count = 0;
    wire::XYQueue queue;
    if (wire::encode(h, nullptr, p)) wire::try_send(queue, p);
    return true;
}
// Coalesce edits and retry unacknowledged snapshots, one per GUI frame.
// A project swap republishes all tracks, including those off screen.
void sync() {
    static u32 owner, serial, next, revision[8], sent[8], retry[8], muted[8];
    u32 id = current();
    if (!id) return;
    Project& project = get(id);
    if (owner != id) {
        owner = id;
        for (unsigned i = 0; i < 8; ++i)
            revision[i] = 0;
    }
    for (unsigned k = 0; k < 8; ++k) {
        unsigned t = (k + next) & 7;
        Track& src = project.tracks[t];
        unsigned skip = muteTrack == t ? muteCable : 0;
        if (revision[t] != src.revision || muted[t] != skip) {
            muted[t] = skip;
            revision[t] = src.revision;
            if (!++serial) ++serial;
            sent[t] = serial;
            retry[t] = 0;
        }
        if (ack[t] == sent[t]) continue;
        if (retry[t]) {
            --retry[t];
            continue;
        }
        u32 data[words] = {};
        Bank patch = src.read();
        if (skip) patch.remove(skip - 1);
        for (unsigned i = 0; i < Bank::bytes; ++i)
            data[i / 4] |= u32(patch.encode(i)) << (8 * (i % 4));
        wire::Header h = {wire::Kind::Snapshot,
                          wire::Mode::Persistent,
                          {engine(), u8(t), 1},
                          sent[t],
                          tag,
                          words,
                          0,
                          words};
        wire::Packet packet;
        wire::XYQueue queue;
        if (wire::encode(h, data, packet) && wire::try_send(queue, packet)) retry[t] = 8;
        next = (t + 1) & 7;
        return;
    }
}
} // namespace west_store
