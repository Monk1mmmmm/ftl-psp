// Name -> Texture cache. Missing textures are remembered (no repeated lookups).
#pragma once
#include <string>
#include <unordered_map>

#include "gfx/texture.h"

namespace gfx {

class TextureCache {
public:
    explicit TextureCache(const core::Pak& pak) : pak_(pak) {}
    ~TextureCache() { clear(); }

    // Returns nullptr if the texture doesn't exist in the PAK.
    const Texture* get(const char* name);
    void clear();
    // get() + pin: the texture survives trim() until release(). For pointers kept across frames
    // (ShipView); everything else must re-get() each frame.
    const Texture* acquire(const char* name);
    void release(const Texture* t);  // undo one acquire (nullptr ok)
    // Evict least-recently-requested unpinned textures until total <= maxBytes. Invalidates
    // pointers to evicted textures: callers must re-get() what they hold afterwards.
    void trim(uint32_t maxBytes);
    uint32_t pinnedBytes() const;
    uint32_t bytes() const { return bytes_; }

private:
    const core::Pak& pak_;
    struct Entry {
        Texture tex;
        uint32_t lastUse = 0;
        uint16_t pins = 0;
    };
    std::unordered_map<std::string, Entry> map_;
    uint32_t bytes_ = 0;
    uint32_t useClock_ = 0;
};

}  // namespace gfx
