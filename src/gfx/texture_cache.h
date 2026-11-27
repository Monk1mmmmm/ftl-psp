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
    uint32_t bytes() const { return bytes_; }

private:
    const core::Pak& pak_;
    std::unordered_map<std::string, Texture> map_;
    uint32_t bytes_ = 0;
};

}  // namespace gfx
