#include "audio/audio.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/ima_adpcm.h"
#include "core/pak.h"
#include "core/xml.h"
#include "platform/platform.h"

namespace audio {

namespace {

// Payload header written by tools/native/ftlaudio.c (docs/formats/pak.md).
struct SndHeader {
    uint8_t codec = 0, channels = 0;  // codec 0 PCM16, 1 IMA ADPCM
    uint32_t rate = 0, frames = 0, blockFrames = 0, blockBytes = 0, dataOff = 0;
};
uint32_t rd32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
bool parseHeader(const uint8_t* p, size_t n, SndHeader& h) {
    if (n < 32 || memcmp(p, "FSND", 4) != 0 || p[4] != 1) return false;
    h.codec = p[6];
    h.channels = p[7];
    h.rate = rd32(p + 8);
    h.frames = rd32(p + 12);
    h.blockFrames = rd32(p + 16);
    h.blockBytes = rd32(p + 20);
    h.dataOff = rd32(p + 24);
    if (h.channels < 1 || h.channels > 2 || h.rate < 4000 || h.rate > 96000 || h.dataOff < 32) return false;
    if (h.codec == 1 && (h.blockFrames < 2 || h.blockFrames > 8192 ||
                         h.blockBytes != uint32_t(imaChannelBytes(int(h.blockFrames)) * h.channels)))
        return false;
    return h.codec <= 1;
}

}  // namespace

// Decoded sound: mono / stereo int16, immutable once handed to the mixer.
struct Pcm {
    int16_t* data = nullptr;
    int frames = 0, channels = 1, rate = plat::kAudioRate;
    uint32_t bytes() const { return uint32_t(frames) * uint32_t(channels) * 2u; }
};

namespace {

// Single-producer / single-consumer index shared between threads. The PSP is single-core:
// aligned 32-bit loads/stores plus a compiler barrier are enough there (and avoid instructions
// the Allegrex may lack); desktop uses acquire/release.
struct SharedU32 {
    volatile uint32_t v = 0;
    uint32_t load() const {
#if defined(__psp__)
        uint32_t x = v;
        __atomic_signal_fence(__ATOMIC_SEQ_CST);
        return x;
#else
        return __atomic_load_n(&v, __ATOMIC_ACQUIRE);
#endif
    }
    void store(uint32_t x) {
#if defined(__psp__)
        __atomic_signal_fence(__ATOMIC_SEQ_CST);
        v = x;
#else
        __atomic_store_n(&v, x, __ATOMIC_RELEASE);
#endif
    }
};

template <typename T, int N>
struct Ring {  // SPSC, N power of two
    T items[N];
    SharedU32 head, tail;  // producer writes head, consumer writes tail
    bool push(const T& t) {
        const uint32_t h = head.load();
        if (h - tail.load() >= uint32_t(N)) return false;
        items[h & (N - 1)] = t;
        head.store(h + 1);
        return true;
    }
    bool pop(T& t) {
        const uint32_t tl = tail.load();
        if (tl == head.load()) return false;
        t = items[tl & (N - 1)];
        tail.store(tl + 1);
        return true;
    }
};

constexpr int kVoices = 24;
constexpr int kRingBlocks = 48;              // music read-ahead per layer (~4.5 s at 22 kHz)

}  // namespace

// One music layer: the loader thread reads ADPCM blocks from the PAK into `ring`; the mixer
// decodes them. Loops at the end of the track.
struct Stream {
    // set up by the loader before hand-over, then read-only
    FILE* f = nullptr;
    SndHeader h;
    uint32_t blocks = 0;
    uint8_t* ring = nullptr;  // kRingBlocks * h.blockBytes
    SharedU32 written, read;  // blocks; loader writes `written`, mixer writes `read`
    uint32_t nextBlock = 0;   // loader only
    // mixer only
    int16_t* cur = nullptr;   // decoded block, interleaved
    uint32_t curBlock = 0, curFrames = 0;
    uint32_t pos = 0;         // 16.16 position in `cur`
    bool have = false;

    bool fill() {  // loader: top up the ring; false on a read error
        bool any = false;
        while (written.load() - read.load() < uint32_t(kRingBlocks)) {
            const uint32_t w = written.load();
            uint8_t* dst = ring + size_t(w % kRingBlocks) * h.blockBytes;
            if (fseek(f, long(h.dataOff + nextBlock * h.blockBytes), SEEK_SET) != 0 ||
                fread(dst, 1, h.blockBytes, f) != h.blockBytes)
                return false;
            nextBlock = (nextBlock + 1) % blocks;
            written.store(w + 1);
            any = true;
        }
        (void)any;
        return true;
    }
    // mixer: next stereo frame at the output rate (linear interpolation); false = underrun
    inline bool frame(uint32_t step, int& l, int& r) {
        while (!have || (pos >> 16) >= curFrames) {
            if (have) pos -= curFrames << 16;
            const uint32_t rd = read.load();
            if (rd == written.load()) {
                have = false;
                pos = 0;
                return false;
            }
            const uint32_t b = curBlock;
            imaDecodeBlock(ring + size_t(rd % kRingBlocks) * h.blockBytes, h.channels, int(h.blockFrames), cur);
            read.store(rd + 1);
            curBlock = (b + 1) % blocks;
            const uint32_t first = b * h.blockFrames;
            curFrames = first + h.blockFrames <= h.frames ? h.blockFrames : h.frames - first;
            if (curFrames == 0) curFrames = 1;
            have = true;
        }
        const uint32_t i = pos >> 16;
        const int fr = int((pos & 0xFFFF) >> 1);  // 15 bits: |diff| * fr fits in 32 bits
        const uint32_t j = i + 1 < curFrames ? i + 1 : i;
        const int ch = h.channels;
        const int l0 = cur[i * ch], l1 = cur[j * ch];
        const int r0 = cur[i * ch + ch - 1], r1 = cur[j * ch + ch - 1];
        l = l0 + (((l1 - l0) * fr) >> 15);
        r = r0 + (((r1 - r0) * fr) >> 15);
        pos += step;
        return true;
    }
    void destroy() {
        if (f) fclose(f);
        free(ring);
        free(cur);
        delete this;
    }
};

namespace {
struct Cmd {
    enum Kind : uint8_t { Play, Music, Stop } kind = Play;  // Stop: end the voices of `pcm`
    const Pcm* pcm = nullptr;
    bool loop = false;       // Stop: only looping voices (else every voice of `pcm`)
    int volL = 0, volR = 0;  // 0..256
    Stream* st[2] = {nullptr, nullptr};
};

struct Voice {
    const Pcm* pcm = nullptr;
    // Source position: whole frames + 16-bit fraction. (A single 16.16 uint32 wraps at 65536
    // frames, ~3 s at 22 kHz: longer sounds such as the jump looped their start forever.)
    uint32_t frame = 0, frac = 0, step = 65536;
    int volL = 0, volR = 0;
    bool loop = false;  // sustained sounds (fire, repair ...): wraps until a Stop command
};
}  // namespace

struct Mixer {
    Ring<Cmd, 64> cmds;
    Ring<Stream*, 16> retired;  // streams the mixer no longer reads (main hands them to the loader)
    Voice voices[kVoices];
    Stream* music[2] = {nullptr, nullptr};  // explore, battle
    float musicGain[2] = {0, 0};            // current (ramped)
    SharedU32 targetGain[2];                // x1000, set by the main thread
    SharedU32 sfxGain, active, underruns;
    SharedU32 loadPermille;
    uint64_t busyUs = 0, windowUs = 0;
    int32_t acc[1024 * 2];

    void mix(int16_t* out, int frames) {
        const uint64_t t0 = plat::timeUs();
        if (frames > 1024) frames = 1024;
        Cmd c;
        while (cmds.pop(c)) {
            if (c.kind == Cmd::Stop) {
                for (Voice& v : voices)
                    if (v.pcm == c.pcm && (v.loop || !c.loop)) v.pcm = nullptr;
            } else if (c.kind == Cmd::Play) {
                int slot = -1;
                for (int i = 0; i < kVoices && slot < 0; ++i)
                    if (!voices[i].pcm) slot = i;
                if (slot < 0) slot = 0;  // all busy: steal the first
                Voice& v = voices[slot];
                v.pcm = c.pcm;
                v.frame = v.frac = 0;
                v.step = uint32_t((uint64_t(c.pcm->rate) << 16) / plat::kAudioRate);
                v.volL = c.volL;
                v.volR = c.volR;
                v.loop = c.loop;
            } else {
                for (int k = 0; k < 2; ++k) {
                    if (music[k] && !retired.push(music[k])) {
                        // retire queue full (main stalled): keep the old one rather than leak it
                        continue;
                    }
                    music[k] = c.st[k];
                    musicGain[k] = 0;
                }
            }
        }
        memset(acc, 0, sizeof(int32_t) * size_t(frames) * 2);
        // Music: both layers advance together so the crossfade stays in sync.
        for (int k = 0; k < 2; ++k) {
            Stream* s = music[k];
            if (!s) continue;
            const float target = float(targetGain[k].load()) / 1000.0f;
            const float g0 = musicGain[k];
            const float g1 = g0 + (target - g0) * 0.08f;  // ~1.3 s fade at 1024-frame blocks
            musicGain[k] = fabsf(g1 - target) < 0.002f ? target : g1;
            const uint32_t step = uint32_t((uint64_t(s->h.rate) << 16) / plat::kAudioRate);
            // Gain ramp in 16.16 fixed point (no per-sample float math: slow on the PSP FPU).
            int32_t g = int32_t(g0 * 65536.0f);
            const int32_t dg = (int32_t(musicGain[k] * 65536.0f) - g) / frames;
            for (int i = 0; i < frames; ++i) {
                int l, r;
                if (!s->frame(step, l, r)) {
                    underruns.store(underruns.load() + 1);
                    break;
                }
                const int gi = g >> 8;  // 0..256
                acc[i * 2] += l * gi >> 8;
                acc[i * 2 + 1] += r * gi >> 8;
                g += dg;
            }
        }
        // Sound effects (linear interpolation to the output rate).
        const int sg = int(sfxGain.load() * 256u / 1000u);
        int playing = 0;
        for (Voice& v : voices) {
            if (!v.pcm) continue;
            ++playing;
            const Pcm& p = *v.pcm;
            const int l = v.volL * sg >> 8, r = v.volR * sg >> 8;
            const int ch = p.channels;
            for (int i = 0; i < frames; ++i) {
                int f = int(v.frame);
                if (f >= p.frames) {
                    if (v.loop && p.frames > 0) {
                        f -= p.frames;
                        v.frame = uint32_t(f);
                    } else {
                        v.pcm = nullptr;
                        break;
                    }
                }
                const int g = f + 1 < p.frames ? f + 1 : f, fr = int(v.frac >> 1);  // 15 bits
                const int a0 = p.data[f * ch], a1 = p.data[g * ch];
                const int b0 = p.data[f * ch + ch - 1], b1 = p.data[g * ch + ch - 1];
                const int sl = a0 + ((a1 - a0) * fr >> 15), sr = b0 + ((b1 - b0) * fr >> 15);
                acc[i * 2] += sl * l >> 8;
                acc[i * 2 + 1] += sr * r >> 8;
                v.frac += v.step;
                v.frame += v.frac >> 16;
                v.frac &= 0xFFFF;
            }
        }
        active.store(uint32_t(playing));
        for (int i = 0; i < frames * 2; ++i) {  // soft knee above 24000, then clamp
            int s = acc[i];
            if (s > 24000) s = 24000 + (s - 24000) / 4;
            else if (s < -24000) s = -24000 + (s + 24000) / 4;
            out[i] = int16_t(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
        }
        const uint64_t t1 = plat::timeUs();
        busyUs += t1 - t0;
        windowUs += uint64_t(frames) * 1000000u / plat::kAudioRate;
        if (windowUs >= 1000000u) {
            loadPermille.store(uint32_t(busyUs * 1000u / windowUs));
            busyUs = windowUs = 0;
        }
    }
};

namespace {
void mixCallback(int16_t* out, int frames, void* user) {
    Mixer* m = static_cast<Mixer*>(user);
    while (frames > 0) {
        const int n = frames > 1024 ? 1024 : frames;
        m->mix(out, n);
        out += n * 2;
        frames -= n;
    }
}

const char* childText(const core::XmlNode* n, const char* tag) {
    const core::XmlNode* c = n->first(tag);
    return c && c->text ? c->text : "";
}

struct LoadReq {
    enum Kind : uint8_t { Sound, Music, Close } kind = Sound;
    char file[112] = "", file2[112] = "";
    uint32_t gen = 0;
    Stream* st = nullptr;  // Close
};
struct LoadDone {
    LoadReq::Kind kind = LoadReq::Sound;
    char file[112] = "";
    Pcm* pcm = nullptr;
    Stream* st[2] = {nullptr, nullptr};
    uint32_t gen = 0;
};

void copyName(char* dst, size_t n, const std::string& s) { snprintf(dst, n, "%s", s.c_str()); }
}  // namespace

// Loader thread (low priority): reads sounds out of the PAK and keeps the music streams' ring
// buffers filled, so the main and audio threads never wait on the memory stick.
struct Loader {
    core::Pak pak;  // own handle: the main thread's Pak is not thread-safe
    std::string pakPath;
    Ring<LoadReq, 64> req;
    Ring<LoadDone, 64> done;
    Stream* streams[8] = {};  // being filled (loader only)
    volatile bool quit = false;
    uintptr_t thread = 0;

    Pcm* loadSound(const char* file) {
        const core::PakEntry* e = pak.find(file);
        if (!e) return nullptr;
        uint8_t* raw = static_cast<uint8_t*>(malloc(e->rawSize ? e->rawSize : 1));
        SndHeader h;
        if (!raw || !pak.read(*e, raw) || !parseHeader(raw, e->rawSize, h) || h.codec != 0 ||
            h.dataOff + size_t(h.frames) * h.channels * 2 > e->rawSize) {
            plat::log("audio: bad sound %s (re-run the converter?)", file);
            free(raw);
            return nullptr;
        }
        Pcm* p = new Pcm();
        p->frames = int(h.frames);
        p->channels = h.channels;
        p->rate = int(h.rate);
        // Move the samples to the front of the buffer and drop the header.
        memmove(raw, raw + h.dataOff, size_t(h.frames) * h.channels * 2);
        p->data = reinterpret_cast<int16_t*>(raw);
        if (void* s = realloc(raw, p->bytes() ? p->bytes() : 2)) p->data = static_cast<int16_t*>(s);
        return p;
    }

    Stream* openStream(const char* file) {
        const core::PakEntry* e = *file ? pak.find(file) : nullptr;
        if (!e || (e->flags & 1)) return nullptr;  // music must be stored uncompressed
        FILE* f = fopen(pakPath.c_str(), "rb");
        if (!f) return nullptr;
        uint8_t hb[32];
        SndHeader h;
        if (fseek(f, long(e->offset), SEEK_SET) != 0 || fread(hb, 1, 32, f) != 32 || !parseHeader(hb, 32, h) ||
            h.codec != 1 || h.frames == 0) {
            fclose(f);
            plat::log("audio: bad music %s (re-run the converter?)", file);
            return nullptr;
        }
        Stream* s = new Stream();
        s->f = f;
        s->h = h;
        s->h.dataOff += e->offset;  // absolute file offset
        s->blocks = (h.frames + h.blockFrames - 1) / h.blockFrames;
        s->ring = static_cast<uint8_t*>(malloc(size_t(kRingBlocks) * h.blockBytes));
        s->cur = static_cast<int16_t*>(malloc(size_t(h.blockFrames) * h.channels * 2));
        if (!s->ring || !s->cur || !s->fill()) {
            s->destroy();
            return nullptr;
        }
        return s;
    }

    void run() {
        while (!quit) {
            LoadReq r;
            bool busy = false;
            while (req.pop(r)) {
                busy = true;
                if (r.kind == LoadReq::Close) {
                    for (Stream*& s : streams)
                        if (s == r.st) s = nullptr;
                    r.st->destroy();
                    continue;
                }
                LoadDone d;
                d.kind = r.kind;
                d.gen = r.gen;
                copyName(d.file, sizeof d.file, r.file);
                if (r.kind == LoadReq::Sound) {
                    d.pcm = loadSound(r.file);
                } else {
                    const uint64_t t0 = plat::timeUs();
                    d.st[0] = openStream(r.file);
                    d.st[1] = openStream(r.file2);
                    for (Stream* s : d.st)
                        for (Stream*& slot : streams)
                            if (s && !slot) {
                                slot = s;
                                break;
                            }
                    plat::log("audio: opened %s (%u ms)", r.file, unsigned((plat::timeUs() - t0) / 1000));
                }
                while (!done.push(d) && !quit) plat::sleepMs(5);
            }
            for (Stream* s : streams)
                if (s && !s->fill()) plat::log("audio: music read error");
            if (!busy) plat::sleepMs(10);
        }
    }
    static void entry(void* self) { static_cast<Loader*>(self)->run(); }
};

bool Audio::init(const core::Pak& pak, const char* pakPath) {
    pak_ = &pak;
    pakPath_ = pakPath ? pakPath : "";
    for (const char* f : {"data/sounds.xml", "data/dlcSounds.xml"}) {
        core::XmlDoc doc;
        if (!doc.load(pak, f)) continue;
        for (const core::XmlNode* n = doc.ftl() ? doc.ftl()->first(nullptr) : nullptr; n; n = n->next) {
            if (!n->name) continue;
            if (strcmp(n->name, "music") == 0) {
                for (const core::XmlNode* t = n->first("track"); t; t = t->nextNamed("track")) {
                    TrackDef d;
                    if (*childText(t, "explore")) d.explore = std::string("audio/music/") + childText(t, "explore");
                    if (*childText(t, "combat")) d.combat = std::string("audio/music/") + childText(t, "combat");
                    tracks_[childText(t, "name")] = d;
                }
                continue;
            }
            if (!n->text || !*n->text) continue;
            SoundDef s;
            s.file = std::string("audio/waves/") + n->text;
            s.volume = float(n->attrInt("volume", 10)) / 10.0f;
            sounds_[n->name] = s;
        }
    }
    plat::log("audio: %u sounds, %u tracks", unsigned(sounds_.size()), unsigned(tracks_.size()));
    if (sounds_.empty() || pakPath_.empty()) return false;
    loader_ = new Loader();
    loader_->pakPath = pakPath_;
    if (!loader_->pak.open(pakPath_.c_str())) {
        delete loader_;
        loader_ = nullptr;
        return false;
    }
    mixer_ = new Mixer();
    setVolumes(6, 8);
    if (!plat::audioStart(mixCallback, mixer_)) {
        plat::log("audio: no output, running silent");
        delete mixer_;
        mixer_ = nullptr;
        delete loader_;
        loader_ = nullptr;
        return false;
    }
    loader_->thread = plat::threadStart(Loader::entry, loader_, 32, "audioload");
    return true;
}

void Audio::shutdown() {
    if (mixer_) plat::audioStop();  // mixer stops reading streams / sounds
    if (loader_) {
        loader_->quit = true;
        plat::threadJoin(loader_->thread);
        for (Stream* s : loader_->streams)
            if (s) s->destroy();  // includes the mixer's current streams (all are in this list)
        LoadDone d;
        while (loader_->done.pop(d)) {
            if (d.pcm) {
                free(d.pcm->data);
                delete d.pcm;
            }
        }
        delete loader_;
        loader_ = nullptr;
    }
    if (mixer_) {
        delete mixer_;
        mixer_ = nullptr;
    }
    for (auto& kv : cache_) {
        free(kv.second.pcm->data);
        delete kv.second.pcm;
    }
    cache_.clear();
    cacheBytes_ = 0;
}

void Audio::setVolumes(int music, int sfx) {
    musicVol_ = float(music < 0 ? 0 : music > 10 ? 10 : music) / 10.0f;
    sfxVol_ = float(sfx < 0 ? 0 : sfx > 10 ? 10 : sfx) / 10.0f;
    if (!mixer_) return;
    mixer_->sfxGain.store(uint32_t(sfxVol_ * 1000.0f));
    setBattle(battle_);
}

void Audio::request(const std::string& file) {
    if (!loader_ || cache_.count(file) || pending_.count(file)) return;
    LoadReq r;
    r.kind = LoadReq::Sound;
    copyName(r.file, sizeof r.file, file);
    if (loader_->req.push(r)) pending_.insert(file);
}

// Frees least recently used sounds over budget that cannot still be playing.
void Audio::evict() {
    while (cacheBytes_ > cacheBudget_) {
        auto victim = cache_.end();
        for (auto it = cache_.begin(); it != cache_.end(); ++it) {
            const Cached& c = it->second;
            if (mayBeInVoice(clock_, c.lastUse, framesToNs(uint32_t(c.pcm->frames), uint32_t(c.pcm->rate)))) continue;
            if (victim == cache_.end() || c.lastUse < victim->second.lastUse) victim = it;
        }
        if (victim == cache_.end()) return;
        cacheBytes_ -= victim->second.pcm->bytes();
        free(victim->second.pcm->data);
        delete victim->second.pcm;
        cache_.erase(victim);
    }
}

void Audio::preload(const std::string& name) {
    auto it = sounds_.find(name);
    if (it == sounds_.end()) return;
    auto c = cache_.find(it->second.file);
    if (c != cache_.end()) c->second.lastUse = clock_.now;
    else request(it->second.file);
}

void Audio::sustain(const std::string& name, bool on, float pan) {
    if (!mixer_) return;
    auto it = sounds_.find(name);
    if (it == sounds_.end()) return;
    bool& active = loops_[name];
    auto c = cache_.find(it->second.file);
    if (on && sfxVol_ > 0) {
        if (c == cache_.end()) {  // not decoded yet: ask, start on a later call
            request(it->second.file);
            return;
        }
        c->second.lastUse = clock_.now;  // keeps it out of eviction while a voice may read it
        if (!active) {
            start(c->second.pcm, it->second.volume, pan, true);
            active = true;
        }
    } else if (active) {
        if (c != cache_.end()) {
            Cmd s;
            s.kind = Cmd::Stop;
            s.pcm = c->second.pcm;
            s.loop = true;
            c->second.lastUse = clock_.now;
            if (!mixer_->cmds.push(s)) return;  // queue full: still looping, the next call tries again
        }
        active = false;
    }
}

bool Audio::jingle(const std::string& name, bool on) {
    if (!mixer_) return false;
    auto it = sounds_.find(name);
    if (it == sounds_.end()) return false;
    auto c = cache_.find(it->second.file);
    if (!on || sfxVol_ <= 0) {
        if (jingle_ == Jingle::Playing && c != cache_.end()) {
            Cmd s;
            s.kind = Cmd::Stop;
            s.pcm = c->second.pcm;
            if (!mixer_->cmds.push(s)) return false;  // queue full: the next call tries again
        }
        jingle_ = on ? Jingle::Done : Jingle::Idle;
        return false;
    }
    if (jingle_ == Jingle::Idle) {
        request(it->second.file);
        jingle_ = Jingle::Loading;
        jingleEnd_ = clock_.now + kJingleLoadNs;
    }
    if (jingle_ == Jingle::Loading && c != cache_.end()) {
        const Pcm* p = c->second.pcm;
        c->second.lastUse = clock_.now;
        start(p, it->second.volume, 0);
        jingle_ = Jingle::Playing;
        jingleEnd_ = clock_.now + framesToNs(uint32_t(p->frames), uint32_t(p->rate));
        plat::log("audio: jingle %s", name.c_str());
    }
    if (jingle_ != Jingle::Done && clock_.now >= jingleEnd_) jingle_ = Jingle::Done;
    return jingle_ != Jingle::Done;
}

void Audio::start(const Pcm* p, float volume, float pan, bool loop) {
    Cmd c;
    c.kind = Cmd::Play;
    c.loop = loop;
    c.pcm = p;
    const float v = volume * 256.0f;
    pan = pan < -1 ? -1 : pan > 1 ? 1 : pan;
    c.volL = int(v * (pan > 0 ? 1.0f - pan * 0.6f : 1.0f));
    c.volR = int(v * (pan < 0 ? 1.0f + pan * 0.6f : 1.0f));
    mixer_->cmds.push(c);
}

void Audio::play(const std::string& name, float pan) {
    static const bool trace = getenv("FTLPSP_SFXLOG") != nullptr;  // debugging: every sound played
    if (trace) plat::log("sfx %s", name.c_str());
    if (!mixer_ || sfxVol_ <= 0) return;
    auto it = sounds_.find(name);
    if (it == sounds_.end()) return;
    auto c = cache_.find(it->second.file);
    if (c != cache_.end()) {
        c->second.lastUse = clock_.now;
        start(c->second.pcm, it->second.volume, pan);
        return;
    }
    // Not in RAM yet: ask the loader and play it if it arrives within a moment.
    request(it->second.file);
    if (late_.size() < 8) late_.push_back(Late{it->second.file, it->second.volume, pan, clock_.now});
}

void Audio::playOne(const std::vector<std::string>& names, float pan) {
    if (names.empty()) return;
    rng_ = rng_ * 1103515245u + 12345u;
    play(names[(rng_ >> 16) % names.size()], pan);
}

void Audio::playTrack(const std::string& track) {
    if (track == track_) return;
    track_ = track;
    if (!mixer_ || !loader_) return;
    ++musicGen_;
    auto it = tracks_.find(track);
    LoadReq r;
    r.kind = LoadReq::Music;
    r.gen = musicGen_;
    if (it != tracks_.end()) {
        copyName(r.file, sizeof r.file, it->second.explore);
        copyName(r.file2, sizeof r.file2, it->second.combat);
    }
    loader_->req.push(r);
}

void Audio::setBattle(bool on) {
    battle_ = on;
    if (!mixer_) return;
    const uint32_t g = uint32_t(musicVol_ * 1000.0f);
    const bool b = on && hasBattle_;  // tracks without a battle layer keep the explore layer
    mixer_->targetGain[0].store(b ? 0 : g);
    mixer_->targetGain[1].store(b ? g : 0);
}

void Audio::closeStream(Stream* s) {
    if (!s || !loader_) return;
    LoadReq r;
    r.kind = LoadReq::Close;
    r.st = s;
    if (!loader_->req.push(r)) zombies_.push_back(s);  // retry next frame
}

void Audio::tick(float dt) {
    clock_.advance(dt);
    if (!mixer_ || !loader_) return;
    LoadDone d;
    while (loader_->done.pop(d)) {
        if (d.kind == LoadReq::Sound) {
            pending_.erase(d.file);
            if (!d.pcm) continue;
            cache_[d.file] = Cached{d.pcm, clock_.now};
            cacheBytes_ += d.pcm->bytes();
            for (size_t i = 0; i < late_.size(); ++i)
                if (late_[i].file == d.file) {
                    if (lateStillStarts(clock_, late_[i].at)) start(d.pcm, late_[i].volume, late_[i].pan);
                    late_.erase(late_.begin() + long(i));
                    --i;
                }
        } else if (d.gen != musicGen_) {  // a newer track was asked for meanwhile
            for (Stream* s : d.st) closeStream(s);
        } else {
            Cmd c;
            c.kind = Cmd::Music;
            c.st[0] = d.st[0];
            c.st[1] = d.st[1];
            hasBattle_ = d.st[1] != nullptr;
            if (!mixer_->cmds.push(c))
                for (Stream* s : c.st) closeStream(s);
            setBattle(battle_);
        }
    }
    for (size_t i = 0; i < late_.size(); ++i)
        if (lateExpired(clock_, late_[i].at)) {  // loader failed / very late: forget it
            late_.erase(late_.begin() + long(i));
            --i;
        }
    std::vector<Stream*> z;
    z.swap(zombies_);
    for (Stream* s : z) closeStream(s);
    Stream* r;
    while (mixer_->retired.pop(r)) closeStream(r);
    evict();
    if (clock_.since(lastLog_) >= 10000000000ull) {
        lastLog_ = clock_.now;
        plat::log("audio: mix %.1f%% cpu, %d voices, cache %u KB, underruns %u", double(mixLoad() * 100.0f), voices(),
                  unsigned(cacheBytes_ / 1024), unsigned(mixer_->underruns.load()));
    }
}

int Audio::voices() const { return mixer_ ? int(mixer_->active.load()) : 0; }
float Audio::mixLoad() const { return mixer_ ? float(mixer_->loadPermille.load()) / 1000.0f : 0.0f; }

}  // namespace audio
