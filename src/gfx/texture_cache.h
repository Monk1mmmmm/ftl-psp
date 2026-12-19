// Name -> Texture cache. Missing textures are remembered (no repeated lookups).
// With a language set, get("img/x.png") loads the translated img/loc-<lang>/x.png when the PAK has it.
#pragma once
#include <string>
#include <unordered_map>

#include "gfx/texture.h"

namespace gfx {

class TextureCache {
public:
    explicit TextureCache(const core::Pak& pak);
    ~TextureCache();

    // Language of img/loc-<lang>/ art for every cache ("en" / nullptr = none). Evicts the unpinned
    // textures the switch changes, so callers must re-get() (like after trim()).
    static void setLanguage(const char* lang);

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
        bool loc = false;  // loaded from img/loc-<lang>/
    };
    bool locName(const char* name, char* out, size_t n) const;  // translated name, if the PAK has it
    void dropLocalized();
    std::unordered_map<std::string, Entry> map_;
    uint32_t bytes_ = 0;
    uint32_t useClock_ = 0;
};

}  // namespace gfx
