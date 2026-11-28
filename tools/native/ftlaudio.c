/* Converter helper (built by tools/audio.py, called through ctypes): decodes the game's Ogg
 * Vorbis / WAV audio, resamples (windowed sinc) and writes the engine's sound payload
 * (docs/formats/pak.md "Sound / music payload"): PCM16 for sound effects, IMA ADPCM for music. */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_NO_STDIO
#include "../../src/third_party/stb_vorbis.c"
#include "../../src/audio/ima_adpcm.h"

#define FA_BLOCK_FRAMES 2049
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#ifdef _WIN32
#define FA_API __declspec(dllexport)
#else
#define FA_API __attribute__((visibility("default")))
#endif

static int rd16(const uint8_t* p) { return p[0] | p[1] << 8; }
static uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* PCM WAV (8 / 16 bit) -> interleaved int16. */
static int decodeWav(const uint8_t* d, int n, int16_t** out, int* ch, int* rate) {
    int channels = 0, bits = 0, fmt = 0;
    size_t p = 12;
    if (n < 12 || memcmp(d, "RIFF", 4) || memcmp(d + 8, "WAVE", 4)) return -1;
    while (p + 8 <= (size_t)n) {
        uint32_t len = rd32(d + p + 4);
        const uint8_t* c = d + p + 8;
        if (p + 8 + len > (size_t)n) len = (uint32_t)(n - p - 8);
        if (!memcmp(d + p, "fmt ", 4) && len >= 16) {
            fmt = rd16(c);
            channels = rd16(c + 2);
            *rate = (int)rd32(c + 4);
            bits = rd16(c + 14);
        } else if (!memcmp(d + p, "data", 4)) {
            if (fmt != 1 || channels < 1 || channels > 2 || (bits != 8 && bits != 16)) return -1;
            int frames = (int)(len / (uint32_t)(channels * bits / 8)), i;
            int16_t* o = (int16_t*)malloc((size_t)frames * channels * 2 + 2);
            if (!o) return -1;
            for (i = 0; i < frames * channels; ++i) o[i] = bits == 16 ? (int16_t)rd16(c + i * 2) : (int16_t)((c[i] - 128) << 8);
            *out = o;
            *ch = channels;
            return frames;
        }
        p += 8 + len + (len & 1);
    }
    return -1;
}

/* Windowed-sinc resampler: 16 taps per side, Blackman window, cutoff 0.95 x the lower Nyquist,
 * coefficients precomputed for 256 fractional phases (normalized to unity gain). */
#define RS_TAPS 16
#define RS_PHASES 256
static int16_t* resample(const int16_t* in, int frames, int ch, int inRate, int outRate, int* outFrames) {
    const double ratio = (double)inRate / outRate, fc = 0.95 * (outRate < inRate ? (double)outRate / inRate : 1.0);
    const int n = (int)((double)frames / ratio);
    static float table[RS_PHASES + 1][2 * RS_TAPS];
    int16_t* out;
    int i, c, k, ph;
    for (ph = 0; ph <= RS_PHASES; ++ph) {
        const double frac = (double)ph / RS_PHASES;
        double sum = 0;
        for (k = 0; k < 2 * RS_TAPS; ++k) {
            const double x = frac - (k - RS_TAPS + 1); /* distance from tap k (base - 15 .. base + 16) */
            const double sx = fc * x;
            const double sinc = fabs(sx) < 1e-9 ? 1.0 : sin(M_PI * sx) / (M_PI * sx);
            const double w = fabs(x) < RS_TAPS ? 0.42 + 0.5 * cos(M_PI * x / RS_TAPS) + 0.08 * cos(2 * M_PI * x / RS_TAPS) : 0.0;
            table[ph][k] = (float)(sinc * w);
            sum += sinc * w;
        }
        for (k = 0; k < 2 * RS_TAPS; ++k) table[ph][k] = (float)(table[ph][k] / (sum != 0 ? sum : 1));
    }
    out = (int16_t*)malloc((size_t)(n > 0 ? n : 1) * ch * 2);
    if (!out) return NULL;
    for (i = 0; i < n; ++i) {
        const double t = i * ratio;
        const int base = (int)floor(t);
        const float* h = table[(int)((t - base) * RS_PHASES + 0.5)];
        for (c = 0; c < ch; ++c) {
            float acc = 0;
            for (k = 0; k < 2 * RS_TAPS; ++k) {
                int kk = base - RS_TAPS + 1 + k;
                kk = kk < 0 ? 0 : kk >= frames ? frames - 1 : kk;
                acc += in[kk * ch + c] * h[k];
            }
            acc = acc > 32767 ? 32767 : acc < -32768 ? -32768 : acc;
            out[i * ch + c] = (int16_t)lrintf(acc);
        }
    }
    *outFrames = n;
    return out;
}

/* Converts one file. mode 0: sound effect (mono PCM16), mode 1: music (stereo IMA ADPCM).
 * Returns the payload size (>0) and sets *out (free with fa_free), or <0 on error. */
FA_API int fa_convert(const uint8_t* in, int len, int isWav, int outRate, int mode, uint8_t** out) {
    int16_t* pcm = NULL;
    int ch = 0, rate = 0, frames, outCh, i;
    uint8_t* buf;
    size_t size;
    *out = NULL;
    frames = isWav ? decodeWav(in, len, &pcm, &ch, &rate) : stb_vorbis_decode_memory(in, len, &ch, &rate, &pcm);
    if (frames <= 0 || !pcm || ch < 1 || ch > 2 || rate <= 0) {
        free(pcm);
        return -1;
    }
    outCh = mode == 0 ? 1 : 2;
    if (ch != outCh) { /* downmix or duplicate */
        int16_t* m = (int16_t*)malloc((size_t)frames * outCh * 2);
        if (!m) return -2;
        for (i = 0; i < frames; ++i) {
            if (outCh == 1) m[i] = (int16_t)(((int)pcm[i * 2] + pcm[i * 2 + 1]) / 2);
            else m[i * 2] = m[i * 2 + 1] = pcm[i];
        }
        free(pcm);
        pcm = m;
    }
    if (outRate > 0 && outRate != rate) {
        int nf = 0;
        int16_t* r = resample(pcm, frames, outCh, rate, outRate, &nf);
        free(pcm);
        if (!r) return -2;
        pcm = r;
        frames = nf;
        rate = outRate;
    }
    if (mode == 0) {
        size = 32 + (size_t)frames * 2;
    } else {
        const int blocks = (frames + FA_BLOCK_FRAMES - 1) / FA_BLOCK_FRAMES;
        size = 32 + (size_t)blocks * outCh * imaChannelBytes(FA_BLOCK_FRAMES);
    }
    buf = (uint8_t*)calloc(1, size);
    if (!buf) {
        free(pcm);
        return -2;
    }
    memcpy(buf, "FSND", 4);
    buf[4] = 1; /* version */
    buf[6] = (uint8_t)mode; /* codec: 0 PCM16, 1 IMA ADPCM */
    buf[7] = (uint8_t)outCh;
    wr32(buf + 8, (uint32_t)rate);
    wr32(buf + 12, (uint32_t)frames);
    wr32(buf + 24, 32);
    if (mode == 0) {
        for (i = 0; i < frames; ++i) {
            buf[32 + i * 2] = (uint8_t)pcm[i];
            buf[33 + i * 2] = (uint8_t)((uint16_t)pcm[i] >> 8);
        }
    } else {
        const int cb = imaChannelBytes(FA_BLOCK_FRAMES), bb = cb * outCh;
        int b, c;
        wr32(buf + 16, FA_BLOCK_FRAMES);
        wr32(buf + 20, (uint32_t)bb);
        for (b = 0; b * FA_BLOCK_FRAMES < frames; ++b) {
            const int f0 = b * FA_BLOCK_FRAMES;
            const int nf = frames - f0 < FA_BLOCK_FRAMES ? frames - f0 : FA_BLOCK_FRAMES;
            for (c = 0; c < outCh; ++c)
                imaEncodeChannel(pcm + (size_t)f0 * outCh + c, nf, outCh, FA_BLOCK_FRAMES, buf + 32 + (size_t)b * bb + c * cb);
        }
    }
    free(pcm);
    *out = buf;
    return (int)size;
}

FA_API void fa_free(void* p) { free(p); }

/* Test hook: decodes an ADPCM block (the engine's decoder) for round-trip tests. */
FA_API void fa_decode_block(const uint8_t* blk, int ch, int bf, int16_t* out) { imaDecodeBlock(blk, ch, bf, out); }
