/* IMA ADPCM, block-based (shared by the converter helper, C, and the engine, C++).
 * Block of `bf` frames, per channel: int16 predictor (= the block's first sample), uint8 step index,
 * uint8 0, then (bf - 1) 4-bit codes packed low nibble first; channels follow each other inside
 * the block. Format: docs/formats/pak.md "Sound / music payload". */
#ifndef FTLPSP_IMA_ADPCM_H
#define FTLPSP_IMA_ADPCM_H
#include <stdint.h>

static const int16_t kImaStep[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,
    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
    130,   143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,
    544,   598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
    2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,
    9493,  10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
static const int8_t kImaIndex[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};

/* Bytes of one channel's part of a block. */
static inline int imaChannelBytes(int bf) { return 4 + (bf - 1 + 1) / 2; }

static inline int imaDecodeNibble(int code, int* pred, int* index) {
    const int step = kImaStep[*index];
    int diff = step >> 3;
    if (code & 4) diff += step;
    if (code & 2) diff += step >> 1;
    if (code & 1) diff += step >> 2;
    int p = *pred + ((code & 8) ? -diff : diff);
    p = p > 32767 ? 32767 : p < -32768 ? -32768 : p;
    int i = *index + kImaIndex[code];
    *index = i < 0 ? 0 : i > 88 ? 88 : i;
    *pred = p;
    return p;
}

/* Encodes one channel of `n` (<= bf) samples (stride `stride`) into `out` (imaChannelBytes(bf)). */
static inline void imaEncodeChannel(const int16_t* in, int n, int stride, int bf, uint8_t* out) {
    int pred = n > 0 ? in[0] : 0, index = 0;
    /* Start with a step index matching the first difference (fewer artifacts per block). */
    if (n > 1) {
        int d = in[stride] - in[0];
        d = d < 0 ? -d : d;
        while (index < 88 && kImaStep[index] < d) ++index;
    }
    out[0] = (uint8_t)(pred & 0xFF);
    out[1] = (uint8_t)((pred >> 8) & 0xFF);
    out[2] = (uint8_t)index;
    out[3] = 0;
    uint8_t* data = out + 4;
    const int codes = bf - 1;
    for (int i = 0; i < (codes + 1) / 2; ++i) data[i] = 0;
    for (int k = 0; k < codes; ++k) {
        const int s = k + 1 < n ? in[(k + 1) * stride] : pred; /* pad with the last value */
        const int step = kImaStep[index];
        int diff = s - pred, code = 0;
        if (diff < 0) {
            code = 8;
            diff = -diff;
        }
        if (diff >= step) {
            code |= 4;
            diff -= step;
        }
        if (diff >= step >> 1) {
            code |= 2;
            diff -= step >> 1;
        }
        if (diff >= step >> 2) code |= 1;
        imaDecodeNibble(code, &pred, &index); /* track the decoder exactly */
        data[k >> 1] |= (uint8_t)((k & 1) ? code << 4 : code);
    }
}

/* Decodes a whole block (`ch` channels, `bf` frames) into interleaved int16 `out`. */
static inline void imaDecodeBlock(const uint8_t* blk, int ch, int bf, int16_t* out) {
    const int cb = imaChannelBytes(bf);
    for (int c = 0; c < ch; ++c) {
        const uint8_t* p = blk + c * cb;
        int pred = (int16_t)(p[0] | p[1] << 8), index = p[2] > 88 ? 88 : p[2];
        out[c] = (int16_t)pred;
        const uint8_t* data = p + 4;
        for (int k = 0; k < bf - 1; ++k) {
            const int code = (k & 1) ? data[k >> 1] >> 4 : data[k >> 1] & 15;
            out[(k + 1) * ch + c] = (int16_t)imaDecodeNibble(code, &pred, &index);
        }
    }
}

#endif
