#include "gfx/texture_cache.h"

namespace gfx {

const Texture* TextureCache::get(const char* name) {
    auto it = map_.find(name);
    if (it == map_.end()) {
        Texture t;
        if (pak_.find(name)) loadTexture(pak_, name, t);
        bytes_ += t.bytes;
        it = map_.emplace(name, t).first;
    }
    return it->second.valid() ? &it->second : nullptr;
}

void TextureCache::clear() {
    for (auto& kv : map_) freeTexture(kv.second);
    map_.clear();
    bytes_ = 0;
}

}  // namespace gfx
