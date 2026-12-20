#pragma once
#include "west_store.hpp"

// Existing SDK queue and codec, reversed snapshot direction. A complete
// patch fits one packet. No file, queue, or parsing work in render().
namespace west_store {
namespace wire = opxy_transport::telemetry;
Track received[8];
volatile u32 ack[8];
volatile u8 capture[8][performer::MeterBytes], display[8][performer::MeterBytes];
u32 muteTrack, muteCable;
constexpr unsigned meterWords = performer::MeterBytes / 4;
static_assert(meterWords <= wire::fragment_words, "one packet per meter frame");
const u32 tag = 0x57455354; // WEST
const u32 words = (Bank::bytes + 3) / 4;
static_assert(words <= wire::fragment_words, "one packet per rack");
extern "C" const char performer_engine_id[] __asm__("performer_engine_id");
inline wire::u16 engine() {
    return wire::u16(reinterpret_cast<opxy::platform::Address>(performer_engine_id));
}
// OS 1.2.1 exposes the sequencer position on the GUI processor only.
// Send short absolute anchors on the existing telemetry link, behind edits.
// Audio service extrapolates between frames. Render only reads the result.
const u32 clockTag = 0x57434c4b;
volatile u32 songTick;
static u32 anchor, receivedAt, lastMs;
static bool anchored;
inline bool clock_packet(const wire::Header& h) {
    return h.key.engine == engine() && h.command == clockTag && h.kind == wire::Kind::Snapshot &&
           h.total == 1 && h.count == 1 && !h.offset;
}
inline void advance_clock(u32 now) {
    if (!anchored || now == lastMs) return;
    lastMs = now;
    u32 age = now - receivedAt;
    if (age > 250) {
        anchored = false;
        songTick = 0;
        return;
    }
    u32 bpm = opxy::platform::audio_bpm_x10();
    if (!bpm) bpm = 1200;
    songTick = 1 + anchor + (age * bpm * 96 + 300000) / 600000;
}
inline void send_clock(const Project& project) {
    using namespace opxy::platform;
    static u32 last, serial;
    static unsigned stops;
    bool active = false;
    if (byte(kPlaying) || byte(kPlaying + 1)) {
        for (auto& track : project.tracks) {
            const auto* p = track.read().value;
            if (p[performer::Expansion]) {
                for (unsigned i = 0; i < performer::ExtraCount; ++i)
                    if ((p[performer::Expansion] & (1u << i)) && p[performer::Extra + i * 8 + 7] >= 50) active = true;
                if (active) break;
            }
            if (p[performer::PhaseB] >= 50 || p[performer::PhaseD] >= 50 ||
                p[performer::PhaseSeq] >= 50 || p[performer::PhaseEnv] >= 50) {
                active = true;
                break;
            }
        }
    }
    if (!active && !stops) return;
    u32 now = wire::xy_now_ms();
    if (now - last < 16) return;
    u32 data = active ? 1 + word(kTicks96) : 0;
    if (!++serial) ++serial;
    wire::Header h = {wire::Kind::Snapshot, wire::Mode::Persistent, {engine(), 0, 1},
                      serial, clockTag, 1, 0, 1};
    wire::Packet packet;
    wire::XYQueue queue;
    if (wire::encode(h, &data, packet) && wire::try_send(queue, packet)) {
        last = now;
        stops = active ? 3 : stops - 1;
    }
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
        if (sent[t] == src[0]) continue;
        u32 data[meterWords];
        u32 token = wire::xy_enter(nullptr);
        for (unsigned i = 0; i < meterWords; ++i) {
            volatile u8* q = src + 4 * i;
            data[i] = q[0] | (u32(q[1]) << 8) | (u32(q[2]) << 16) | (u32(q[3]) << 24);
        }
        sent[t] = src[0];
        wire::xy_leave(nullptr, token);
        if (!++serial) ++serial;
        wire::Header h = {
            wire::Kind::Snapshot, wire::Mode::Persistent, {engine(), u8(t), 1}, serial, meterTag, meterWords, 0, meterWords};
        wire::Packet packet;
        wire::XYQueue queue;
        if (wire::encode(h, data, packet)) wire::try_send(queue, packet);
        next = (t + 1) & 7;
        return;
    }
}
inline void scope_receive(const wire::Header& h, const u8* bytes) {
    if (h.key.track >= 8 || h.kind != wire::Kind::Snapshot || h.total != meterWords || h.offset || h.count != meterWords)
        return;
    volatile u8* dest = display[h.key.track];
    for (unsigned i = 0; i < performer::MeterBytes; ++i)
        dest[i] = bytes[wire::header_bytes + i];
}
inline bool matches(const wire::Header& h) {
    return h.key.track < 8 && h.key.engine == engine() && h.command == tag && h.total == words &&
           h.key.generation == 1 && h.mode == wire::Mode::Persistent;
}
inline bool deliver(wire::Packet& p, u32 now) {
    wire::Header h;
    if (!wire::decode(p.bytes, p.size, h)) return false;
    if (clock_packet(h)) {
        const auto* q = p.bytes + wire::header_bytes;
        u32 tick = q[0] | u32(q[1]) << 8 | u32(q[2]) << 16 | u32(q[3]) << 24;
        anchored = tick != 0;
        anchor = tick - 1;
        receivedAt = lastMs = now;
        songTick = tick;
        return true;
    }
    if (!matches(h) || h.kind != wire::Kind::Snapshot) return false;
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
    send_clock(project);
}
} // namespace west_store
