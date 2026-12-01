// Self-contained streaming SHA-256 (FIPS 180-4). No allocations.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace core {

class Sha256 {
public:
    Sha256() { reset(); }
    void reset();
    void update(const void* data, size_t n);
    void final(uint8_t out[32]);  // the object must be reset() before reuse

private:
    void block(const uint8_t* p);
    uint32_t h_[8];
    uint8_t buf_[64];
    uint64_t total_ = 0;
    uint32_t fill_ = 0;
};

void toHex(const uint8_t* d, int n, char* out);  // writes 2n chars + NUL
bool fromHex(const char* s, uint8_t* out, int n);  // exactly 2n hex digits

}  // namespace core
