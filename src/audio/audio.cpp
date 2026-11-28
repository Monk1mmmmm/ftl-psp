#include "audio/audio.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/pak.h"
#include "core/xml.h"
#include "platform/platform.h"

#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_PUSHDATA_API
#include "third_party/stb_vorbis.c"

namespace audio {

// Decoded sound: interleaved int16, immutable once handed to the mixer.
struct Pcm {
    int16_t* data = nullptr;
    int frames = 0, channels = 1, rate = plat::kAudioRate;
    uint32_t bytes() const { return uint32_t(frames) * uint32_t(channels) * 2u; }
    float seconds() const { return rate > 0 ? float(frames) / float(rate) : 0.0f; }
};

namespace {

// Single-producer / single-consumer index shared between the main and audio threads. The PSP
// is single-core: aligned 32-bit loads/stores plus a compiler barrier are enough there (and
// avoid instructions the Allegrex may lack); desktop uses acquire/release.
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

struct Cmd {
    enum Kind : uint8_t { Play, Music } kind = Play;
    const Pcm* pcm = nullptr;
    int volL = 0, volR = 0;  // 0..256
    stb_vorbis* dec[2] = {nullptr, nullptr};
};

struct Voice {
    const Pcm* pcm = nullptr;
    uint32_t pos = 0, step = 65536;  // 16.16 source frames
    int volL = 0, volR = 0;
};

constexpr int kVoices = 24;
constexpr uint32_t kCacheBudget = 4u << 20;  // decoded sound bytes kept (LRU beyond that)

}  // namespace

struct Mixer {
    Ring<Cmd, 64> cmds;
    Ring<stb_vorbis*, 16> retired;  // decoders the mixer no longer uses (main closes them)
    Voice voices[kVoices];
    stb_vorbis* music[2] = {nullptr, nullptr};  // explore, battle
    float musicGain[2] = {0, 0};                // current (ramped)
    SharedU32 targetGain[2];                    // x1000, set by the main thread
    SharedU32 sfxGain, active;                  // x1000; voices playing (for the overlay)
    SharedU32 loadPermille;
    uint64_t busyUs = 0, windowUs = 0;
    int16_t musicBuf[2][1024 * 2];
    int32_t acc[1024 * 2];

    void retire(stb_vorbis* v) {
        if (v && !retired.push(v)) {
            // Queue full (main thread stalled): leak rather than free on this thread.
        }
    }

    void mix(int16_t* out, int frames) {
        const uint64_t t0 = plat::timeUs();
        if (frames > 1024) frames = 1024;
        Cmd c;
        while (cmds.pop(c)) {
            if (c.kind == Cmd::Play) {
                int slot = -1;
                for (int i = 0; i < kVoices && slot < 0; ++i)
                    if (!voices[i].pcm) slot = i;
                if (slot < 0) slot = 0;  // all busy: steal the first
                Voice& v = voices[slot];
                v.pcm = c.pcm;
                v.pos = 0;
                v.step = uint32_t((uint64_t(c.pcm->rate) << 16) / plat::kAudioRate);
                v.volL = c.volL;
                v.volR = c.volR;
            } else {
                for (int k = 0; k < 2; ++k) {
                    retire(music[k]);
                    music[k] = c.dec[k];
                    musicGain[k] = 0;
                }
            }
        }
        memset(acc, 0, sizeof(int32_t) * size_t(frames) * 2);
        // Music: both layers decode in lockstep so the crossfade stays in sync.
        for (int k = 0; k < 2; ++k) {
            if (!music[k]) continue;
            int got = 0;
            while (got < frames) {
                int n = stb_vorbis_get_samples_short_interleaved(music[k], 2, musicBuf[k] + got * 2, (frames - got) * 2);
                if (n <= 0) {
                    if (!stb_vorbis_seek_start(music[k])) break;  // loop the track
                    n = stb_vorbis_get_samples_short_interleaved(music[k], 2, musicBuf[k] + got * 2, (frames - got) * 2);
                    if (n <= 0) break;
                }
                got += n;
            }
            for (int i = got * 2; i < frames * 2; ++i) musicBuf[k][i] = 0;
            const float target = float(targetGain[k].load()) / 1000.0f;
            const float g0 = musicGain[k];
            const float g1 = g0 + (target - g0) * 0.08f;  // ~1.3 s fade at 1024-frame blocks
            musicGain[k] = fabsf(g1 - target) < 0.002f ? target : g1;
            for (int i = 0; i < frames; ++i) {
                const float g = g0 + (musicGain[k] - g0) * float(i) / float(frames);
                const int gi = int(g * 256.0f);
                acc[i * 2] += musicBuf[k][i * 2] * gi >> 8;
                acc[i * 2 + 1] += musicBuf[k][i * 2 + 1] * gi >> 8;
            }
        }
        // Sound effects (nearest-sample resampling to the output rate).
        const int sg = int(sfxGain.load() * 256u / 1000u);
        int playing = 0;
        for (Voice& v : voices) {
            if (!v.pcm) continue;
            ++playing;
            const Pcm& p = *v.pcm;
            const int l = v.volL * sg >> 8, r = v.volR * sg >> 8;
            for (int i = 0; i < frames; ++i) {
                const int f = int(v.pos >> 16);
                if (f >= p.frames) {
                    v.pcm = nullptr;
                    break;
                }
                int sl, sr;
                if (p.channels == 2) {
                    sl = p.data[f * 2];
                    sr = p.data[f * 2 + 1];
                } else {
                    sl = sr = p.data[f];
                }
                acc[i * 2] += sl * l >> 8;
                acc[i * 2 + 1] += sr * r >> 8;
                v.pos += v.step;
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

// Minimal RIFF/WAVE reader: PCM 8 / 16 bit, mono / stereo.
bool decodeWav(const uint8_t* d, size_t n, Pcm& out) {
    if (n < 12 || memcmp(d, "RIFF", 4) != 0 || memcmp(d + 8, "WAVE", 4) != 0) return false;
    int channels = 0, rate = 0, bits = 0;
    size_t p = 12;
    while (p + 8 <= n) {
        const uint32_t len = uint32_t(d[p + 4]) | uint32_t(d[p + 5]) << 8 | uint32_t(d[p + 6]) << 16 | uint32_t(d[p + 7]) << 24;
        const uint8_t* c = d + p + 8;
        if (p + 8 + len > n) break;
        if (memcmp(d + p, "fmt ", 4) == 0 && len >= 16) {
            const int fmt = c[0] | c[1] << 8;
            channels = c[2] | c[3] << 8;
            rate = int(uint32_t(c[4]) | uint32_t(c[5]) << 8 | uint32_t(c[6]) << 16 | uint32_t(c[7]) << 24);
            bits = c[14] | c[15] << 8;
            if (fmt != 1) return false;  // PCM only
        } else if (memcmp(d + p, "data", 4) == 0 && channels > 0 && channels <= 2 && (bits == 8 || bits == 16)) {
            const int frames = int(len / uint32_t(channels * bits / 8));
            if (frames <= 0) return false;
            out.data = static_cast<int16_t*>(malloc(size_t(frames) * size_t(channels) * 2));
            if (!out.data) return false;
            for (int i = 0; i < frames * channels; ++i)
                out.data[i] = bits == 16 ? int16_t(c[i * 2] | c[i * 2 + 1] << 8) : int16_t((c[i] - 128) << 8);
            out.frames = frames;
            out.channels = channels;
            out.rate = rate > 0 ? rate : plat::kAudioRate;
            return true;
        }
        p += 8 + len + (len & 1);
    }
    return false;
}

}  // namespace

// ---------------------------------------------------------------------------
// Loader thread: decodes sounds (stb_vorbis setup costs ~0.2 s per file on the PSP) and opens
// music streams off the main thread. Decoded sounds are kept as raw mono PCM files in
// <dataDir>/sfxcache/ so only the first boot pays for decoding; after start-up the loader fills
// that cache in the background while idle.

namespace {
constexpr uint32_t kPcmMagic = 0x4D435046u;  // "FPCM"
constexpr uint32_t kPcmVersion = 1;

struct LoadReq {
    enum Kind : uint8_t { Sound, Music } kind = Sound;
    char file[112] = "", file2[112] = "";
    uint32_t gen = 0;
};
struct LoadDone {
    LoadReq::Kind kind = LoadReq::Sound;
    char file[112] = "";
    Pcm* pcm = nullptr;
    stb_vorbis* dec[2] = {nullptr, nullptr};
    uint32_t gen = 0;
};

void copyName(char* dst, size_t n, const std::string& s) { snprintf(dst, n, "%s", s.c_str()); }
}  // namespace

struct Loader {
    core::Pak pak;  // own handle: the main thread's Pak is not thread-safe
    std::string pakPath, cacheDir;
    std::vector<std::string> prefill;  // all sound files, filled before the thread starts
    Ring<LoadReq, 64> req;
    Ring<LoadDone, 64> done;
    volatile bool quit = false;
    uintptr_t thread = 0;

    std::string cachePath(const char* file) const {
        char b[32];
        snprintf(b, sizeof b, "%08x.pcm", unsigned(core::fnv1a32(file)));
        return cacheDir + b;
    }

    Pcm* readCache(const char* file, uint32_t srcSize) const {
        if (cacheDir.empty()) return nullptr;
        FILE* f = fopen(cachePath(file).c_str(), "rb");
        if (!f) return nullptr;
        uint32_t h[5];
        Pcm* p = nullptr;
        if (fread(h, sizeof h, 1, f) == 1 && h[0] == kPcmMagic && h[1] == kPcmVersion && h[2] == srcSize && h[4] > 0 &&
            h[4] < (64u << 20)) {
            int16_t* d = static_cast<int16_t*>(malloc(size_t(h[4]) * 2));
            if (d && fread(d, 2, h[4], f) == h[4]) {
                p = new Pcm();
                p->data = d;
                p->frames = int(h[4]);
                p->channels = 1;
                p->rate = int(h[3]);
            } else {
                free(d);
            }
        }
        fclose(f);
        return p;
    }

    void writeCache(const char* file, uint32_t srcSize, const Pcm& p) const {
        if (cacheDir.empty()) return;
        const std::string path = cachePath(file), tmp = path + ".tmp";
        FILE* f = fopen(tmp.c_str(), "wb");
        if (!f) return;
        const uint32_t h[5] = {kPcmMagic, kPcmVersion, srcSize, uint32_t(p.rate), uint32_t(p.frames)};
        const bool ok = fwrite(h, sizeof h, 1, f) == 1 && fwrite(p.data, 2, size_t(p.frames), f) == size_t(p.frames);
        fclose(f);
        remove(path.c_str());
        if (!ok || rename(tmp.c_str(), path.c_str()) != 0) remove(tmp.c_str());
    }

    // Decoded mono PCM of a sound file (cache file or decode + write the cache file).
    Pcm* get(const char* file) {
        const core::PakEntry* e = pak.find(file);
        if (!e) return nullptr;
        if (Pcm* p = readCache(file, e->rawSize)) return p;
        uint8_t* raw = static_cast<uint8_t*>(malloc(e->rawSize ? e->rawSize : 1));
        if (!raw || !pak.read(*e, raw)) {
            free(raw);
            return nullptr;
        }
        Pcm p;
        bool ok = false;
        const uint64_t t0 = plat::timeUs();
        const size_t n = strlen(file);
        if (n > 4 && strcmp(file + n - 4, ".wav") == 0) {
            ok = decodeWav(raw, e->rawSize, p);
        } else {
            short* out = nullptr;
            int ch = 0, rate = 0;
            const int frames = stb_vorbis_decode_memory(raw, int(e->rawSize), &ch, &rate, &out);
            if (frames > 0 && out && ch >= 1 && ch <= 2) {
                p.data = out;
                p.frames = frames;
                p.channels = ch;
                p.rate = rate;
                ok = true;
            } else {
                free(out);
            }
        }
        free(raw);
        if (!ok) {
            plat::log("audio: cannot decode %s", file);
            return nullptr;
        }
        if (p.channels == 2) {  // downmix: half the memory; panning happens in the mixer anyway
            for (int i = 0; i < p.frames; ++i) p.data[i] = int16_t((int(p.data[i * 2]) + int(p.data[i * 2 + 1])) / 2);
            p.channels = 1;
            if (void* s = realloc(p.data, size_t(p.frames) * 2)) p.data = static_cast<int16_t*>(s);
        }
        writeCache(file, e->rawSize, p);
        plat::log("audio: decoded %s (%d Hz, %.2f s, %u ms)", file, p.rate, double(p.seconds()),
                  unsigned((plat::timeUs() - t0) / 1000));
        return new Pcm(p);
    }

    stb_vorbis* openStream(const char* file) {
        const core::PakEntry* e = *file ? pak.find(file) : nullptr;
        if (!e || (e->flags & 1)) return nullptr;  // music must be stored uncompressed
        FILE* f = fopen(pakPath.c_str(), "rb");
        if (!f) return nullptr;
        if (fseek(f, long(e->offset), SEEK_SET) != 0) {
            fclose(f);
            return nullptr;
        }
        int err = 0;
        stb_vorbis* v = stb_vorbis_open_file_section(f, 1, &err, nullptr, e->size);
        if (!v) {
            fclose(f);
            plat::log("audio: cannot open %s (%d)", file, err);
            return nullptr;
        }
        const stb_vorbis_info info = stb_vorbis_get_info(v);
        if (info.sample_rate != unsigned(plat::kAudioRate) || info.channels != 2)
            plat::log("audio: %s is %u Hz %d ch (played as %d Hz stereo)", file, info.sample_rate, info.channels,
                      plat::kAudioRate);
        return v;
    }

    void run() {
        size_t pf = 0;
        while (!quit) {
            LoadReq r;
            if (req.pop(r)) {
                LoadDone d;
                d.kind = r.kind;
                d.gen = r.gen;
                copyName(d.file, sizeof d.file, r.file);
                if (r.kind == LoadReq::Sound) {
                    d.pcm = get(r.file);
                } else {
                    const uint64_t t0 = plat::timeUs();
                    d.dec[0] = openStream(r.file);
                    d.dec[1] = openStream(r.file2);
                    plat::log("audio: opened %s (%u ms)", r.file, unsigned((plat::timeUs() - t0) / 1000));
                }
                while (!done.push(d) && !quit) plat::sleepMs(5);
                continue;
            }
            if (pf < prefill.size()) {  // idle: make sure the next sound is in the PCM cache
                const char* file = prefill[pf++].c_str();
                const core::PakEntry* e = pak.find(file);
                if (e && !cacheDir.empty()) {
                    FILE* f = fopen(cachePath(file).c_str(), "rb");
                    if (f) {
                        fclose(f);
                    } else if (Pcm* p = get(file)) {
                        free(p->data);
                        delete p;
                    }
                }
                if (pf == prefill.size()) plat::log("audio: sound cache complete (%u files)", unsigned(prefill.size()));
                continue;
            }
            plat::sleepMs(8);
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
    char dir[256];
    snprintf(dir, sizeof dir, "%ssfxcache", plat::dataDir());
    if (const char* e = getenv("FTLPSP_SFXCACHE")) snprintf(dir, sizeof dir, "%s", e);
    if (*dir && plat::makeDir(dir)) loader_->cacheDir = std::string(dir) + "/";
    for (const auto& kv : sounds_) {
        bool dup = false;
        for (const std::string& f : loader_->prefill) dup |= f == kv.second.file;
        if (!dup) loader_->prefill.push_back(kv.second.file);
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
    loader_->thread = plat::threadStart(Loader::entry, loader_, 128, "sfxload");
    return true;
}

void Audio::shutdown() {
    if (loader_) {
        loader_->quit = true;
        plat::threadJoin(loader_->thread);
        LoadDone d;
        while (loader_->done.pop(d)) {
            if (d.pcm) {
                free(d.pcm->data);
                delete d.pcm;
            }
            for (stb_vorbis* v : d.dec)
                if (v) stb_vorbis_close(v);
        }
        delete loader_;
        loader_ = nullptr;
    }
    if (!mixer_) return;
    plat::audioStop();
    for (stb_vorbis* v : mixer_->music)
        if (v) stb_vorbis_close(v);
    stb_vorbis* r;
    while (mixer_->retired.pop(r)) stb_vorbis_close(r);
    Cmd c;
    while (mixer_->cmds.pop(c))
        for (stb_vorbis* v : c.dec)
            if (v) stb_vorbis_close(v);
    delete mixer_;
    mixer_ = nullptr;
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
    while (cacheBytes_ > kCacheBudget) {
        auto victim = cache_.end();
        for (auto it = cache_.begin(); it != cache_.end(); ++it) {
            const Cached& c = it->second;
            if (now_ - c.lastUse < double(c.pcm->seconds()) + 1.0) continue;  // may be in a voice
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
    if (it != sounds_.end()) request(it->second.file);
}

void Audio::start(const Pcm* p, float volume, float pan) {
    Cmd c;
    c.kind = Cmd::Play;
    c.pcm = p;
    const float v = volume * 256.0f;
    pan = pan < -1 ? -1 : pan > 1 ? 1 : pan;
    c.volL = int(v * (pan > 0 ? 1.0f - pan * 0.6f : 1.0f));
    c.volR = int(v * (pan < 0 ? 1.0f + pan * 0.6f : 1.0f));
    mixer_->cmds.push(c);
}

void Audio::play(const std::string& name, float pan) {
    if (!mixer_ || sfxVol_ <= 0) return;
    auto it = sounds_.find(name);
    if (it == sounds_.end()) return;
    auto c = cache_.find(it->second.file);
    if (c != cache_.end()) {
        c->second.lastUse = now_;
        start(c->second.pcm, it->second.volume, pan);
        return;
    }
    // Not decoded yet: ask the loader and play it if it arrives within a moment.
    request(it->second.file);
    if (late_.size() < 8) late_.push_back(Late{it->second.file, it->second.volume, pan, now_});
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

void Audio::tick(float dt) {
    now_ += double(dt);
    if (!mixer_) return;
    if (loader_) {
        LoadDone d;
        while (loader_->done.pop(d)) {
            if (d.kind == LoadReq::Sound) {
                pending_.erase(d.file);
                if (!d.pcm) continue;
                cache_[d.file] = Cached{d.pcm, now_};
                cacheBytes_ += d.pcm->bytes();
                for (size_t i = 0; i < late_.size(); ++i)
                    if (late_[i].file == d.file) {
                        if (now_ - late_[i].at < 0.35) start(d.pcm, late_[i].volume, late_[i].pan);
                        late_.erase(late_.begin() + long(i));
                        --i;
                    }
            } else if (d.gen != musicGen_) {  // a newer track was asked for meanwhile
                for (stb_vorbis* v : d.dec)
                    if (v) stb_vorbis_close(v);
            } else {
                Cmd c;
                c.kind = Cmd::Music;
                c.dec[0] = d.dec[0];
                c.dec[1] = d.dec[1];
                hasBattle_ = d.dec[1] != nullptr;
                if (!mixer_->cmds.push(c))
                    for (stb_vorbis* v : c.dec)
                        if (v) stb_vorbis_close(v);
                setBattle(battle_);
            }
        }
    }
    for (size_t i = 0; i < late_.size(); ++i)
        if (now_ - late_[i].at > 2.0) {  // loader failed / very late: forget it
            late_.erase(late_.begin() + long(i));
            --i;
        }
    stb_vorbis* r;
    while (mixer_->retired.pop(r)) stb_vorbis_close(r);
    evict();
    logT_ += dt;
    if (logT_ >= 10.0f) {
        logT_ = 0;
        plat::log("audio: mix %.1f%% cpu, %d voices, cache %u KB", double(mixLoad() * 100.0f), voices(),
                  unsigned(cacheBytes_ / 1024));
    }
}

int Audio::voices() const { return mixer_ ? int(mixer_->active.load()) : 0; }
float Audio::mixLoad() const { return mixer_ ? float(mixer_->loadPermille.load()) / 1000.0f : 0.0f; }

}  // namespace audio
