// Audio (M8): sound effects by data/sounds.xml name, and sector music with an explore and a
// battle layer that crossfade. The converter has already decoded the game's audio: sounds are
// PCM16 (loaded on first use, LRU cache), music is IMA ADPCM streamed from the PAK file.
// Rules / numbers: docs/mechanics/audio.md.
//
// Threads: every method here is main-thread only. A low-priority loader thread reads sounds and
// keeps the music ring buffers filled; the mixer (platform audio thread) only reads immutable
// sound buffers and those rings, handed over through lock-free queues; buffers are freed after
// the mixer has let go (retire queue).
#pragma once
#include <stdint.h>

#include <map>
#include <set>
#include <string>
#include <vector>

#include "audio/audio_clock.h"

namespace core { class Pak; }

namespace audio {

struct Pcm;
struct Mixer;
struct Loader;
struct Stream;

class Audio {
public:
    ~Audio() { shutdown(); }
    // Parses sounds.xml / dlcSounds.xml and starts output. False = silent (no device / data).
    bool init(const core::Pak& pak, const char* pakPath);
    void shutdown();
    bool running() const { return mixer_ != nullptr; }

    void setVolumes(int music, int sfx);  // 0..10 each

    // Sound effect by name (e.g. "lightLaser1"); pan -1 left .. 1 right. Unknown names are ignored.
    void play(const std::string& name, float pan = 0);
    // One random name of a list (weapon launch / hit sounds).
    void playOne(const std::vector<std::string>& names, float pan = 0);
    // Decode now (e.g. weapon sounds at fight start); called every frame it also stays in the cache.
    void preload(const std::string& name);
    // Looping sound (sounds.xml loop="true": fire, repair, extinguish, air leak ...): call every frame
    // with whether it should sound; it starts on the first `true` (once decoded) and stops on `false`.
    void sustain(const std::string& name, bool on, float pan = 0);
    // One-shot jingle that takes the place of the music (sounds.xml <victory>): call every frame with
    // whether it is wanted. Starts once decoded; true while it loads or plays (keep the music silent),
    // false when it is over, muted or missing. `on` = false cuts it and arms it again.
    bool jingle(const std::string& name, bool on);

    // Music track from sounds.xml <music> by name ("civilian"); "" stops. Same track = no-op.
    void playTrack(const std::string& track);
    void setBattle(bool on);  // crossfade to the battle layer
    const std::string& track() const { return track_; }

    void tick(float dt);  // main thread, once per frame: retire buffers, cache budget

    // Debug overlay
    int voices() const;
    uint32_t cacheBytes() const { return cacheBytes_; }
    // Decoded sound bytes kept in RAM (LRU beyond that); set from the free heap at start.
    void setCacheBudget(uint32_t b) { cacheBudget_ = b; }
    float mixLoad() const;  // fraction of real time spent in the mixer (last second)

private:
    struct SoundDef {
        std::string file;  // audio/waves/...
        float volume = 1;  // sounds.xml volume / 10
    };
    struct TrackDef {
        std::string explore, combat;  // audio/music/...
    };
    struct Cached {
        Pcm* pcm = nullptr;
        Nanos lastUse = 0;  // clock_ time
    };
    struct Late {  // played before it was decoded: starts if it arrives within 0.35 s
        std::string file;
        float volume, pan;
        Nanos at;  // clock_ time of the play() call
    };
    void request(const std::string& file);
    void start(const Pcm* p, float volume, float pan, bool loop = false);
    std::map<std::string, bool> loops_;  // sustain(): name -> currently looping
    enum class Jingle : uint8_t { Idle, Loading, Playing, Done } jingle_ = Jingle::Idle;
    Nanos jingleEnd_ = 0;  // clock_ time: end of the jingle, or when to give up loading it
    void evict();
    void closeStream(Stream* s);  // hand a music stream back to the loader to free
    std::vector<Stream*> zombies_;  // close requests that didn't fit the queue yet

    const core::Pak* pak_ = nullptr;
    std::string pakPath_;
    Mixer* mixer_ = nullptr;
    Loader* loader_ = nullptr;
    std::map<std::string, SoundDef> sounds_;
    std::map<std::string, TrackDef> tracks_;
    std::map<std::string, Cached> cache_;  // by file
    std::set<std::string> pending_;         // asked from the loader
    std::vector<Late> late_;
    uint32_t cacheBytes_ = 0;
    uint32_t cacheBudget_ = 3u << 20;
    Clock clock_;          // main-thread time (tick dt), integer nanoseconds
    Nanos lastLog_ = 0;   // clock_ time of the last "audio:" log line
    std::string track_;
    uint32_t musicGen_ = 0;
    bool battle_ = false, hasBattle_ = false;
    float sfxVol_ = 0.8f, musicVol_ = 0.6f;
    uint32_t rng_ = 0x1234567u;
};

}  // namespace audio
