// Main-thread audio clock: whole nanoseconds since Audio::init, advanced by the frame dt.
// Nanoseconds, not ms / us: a 1/60 s frame rounds to within 0.5 ns, so the clock keeps pace with
// the summed float dt for days (whole microseconds drift ~0.5 s a day; u64 ns wraps after 584 years).
// Integer so that comparisons near the thresholds below are exact and stay so however long the
// game runs (the old double-seconds clock: same rules, docs/mechanics/audio.md).
#pragma once
#include <stdint.h>

namespace audio {

using Nanos = uint64_t;

constexpr Nanos kLateStartNs = 350000000;     // a sound decoded within 0.35 s of play() still starts
constexpr Nanos kLateForgetNs = 2000000000;   // after 2 s the request is dropped (loader failed)
constexpr Nanos kJingleLoadNs = 5000000000;   // a jingle not decoded after 5 s is skipped
constexpr Nanos kEvictGraceNs = 1000000000;   // a cached sound stays 1 s past its length after last use

// Seconds (frame dt) -> nanoseconds, rounded; negative / NaN dt counts as 0.
inline Nanos secondsToNs(float s) { return s > 0 ? Nanos(double(s) * 1e9 + 0.5) : 0; }

// Length of `frames` at `rate` Hz, rounded up (a sound is never treated as shorter than it is).
inline Nanos framesToNs(uint32_t frames, uint32_t rate) {
    return rate ? (Nanos(frames) * 1000000000u + rate - 1) / rate : 0;
}

struct Clock {
    Nanos now = 0;
    void advance(float dt) { now += secondsToNs(dt); }
    Nanos since(Nanos t) const { return now >= t ? now - t : 0; }
};

// play() before the sound was decoded at `askedAt`: start it on arrival?
inline bool lateStillStarts(const Clock& c, Nanos askedAt) { return c.since(askedAt) < kLateStartNs; }
// ... or forget the request altogether.
inline bool lateExpired(const Clock& c, Nanos askedAt) { return c.since(askedAt) > kLateForgetNs; }
// A cached sound last started / touched at `lastUse` may still be read by a voice.
inline bool mayBeInVoice(const Clock& c, Nanos lastUse, Nanos lengthNs) {
    return c.since(lastUse) < lengthNs + kEvictGraceNs;
}

}  // namespace audio
