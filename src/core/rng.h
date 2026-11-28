// Deterministic RNG (PCG32, O'Neill). Sim must use only this, never rand().
#pragma once
#include <stdint.h>

namespace core {

class Rng {
public:
    Rng(uint64_t seed = 0x853c49e6748fea9bULL, uint64_t stream = 0xda3e39cb94b95bdbULL) { seed_(seed, stream); }

    uint32_t next() {
        uint64_t old = state_;
        state_ = old * 6364136223846793005ULL + inc_;
        uint32_t xorshifted = uint32_t(((old >> 18u) ^ old) >> 27u);
        uint32_t rot = uint32_t(old >> 59u);
        return (xorshifted >> rot) | (xorshifted << ((32 - rot) & 31));
    }

    // Unbiased integer in [0, bound).
    uint32_t below(uint32_t bound) {
        if (bound <= 1) return 0;
        uint32_t threshold = (0u - bound) % bound;
        for (;;) {
            uint32_t r = next();
            if (r >= threshold) return r % bound;
        }
    }

    // Integer in [lo, hi] inclusive.
    int32_t range(int32_t lo, int32_t hi) { return lo + int32_t(below(uint32_t(hi - lo) + 1)); }

    uint64_t state() const { return state_; }
    uint64_t increment() const { return inc_; }
    void restore(uint64_t state, uint64_t inc) {  // save files
        state_ = state;
        inc_ = inc | 1u;
    }

private:
    void seed_(uint64_t seed, uint64_t stream) {
        state_ = 0;
        inc_ = (stream << 1u) | 1u;
        next();
        state_ += seed;
        next();
    }
    uint64_t state_ = 0, inc_ = 0;
};

}  // namespace core
