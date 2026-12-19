#include "gfx/texture_cache.h"

#include <stdio.h>
#include <string.h>

namespace gfx {

namespace {
char g_lang[12] = "";  // "" = English
constexpr int kMaxCaches = 8;
TextureCache* g_caches[kMaxCaches] = {};
}  // namespace

TextureCache::TextureCache(const core::Pak& pak) : pak_(pak) {
    for (TextureCache*& c : g_caches)
        if (!c) {
            c = this;
            break;
        }
}

TextureCache::~TextureCache() {
    clear();
    for (TextureCache*& c : g_caches)
        if (c == this) c = nullptr;
}

void TextureCache::setLanguage(const char* lang) {
    if (!lang || !strcmp(lang, "en")) lang = "";
    if (!strcmp(lang, g_lang)) return;
    snprintf(g_lang, sizeof g_lang, "%s", lang);
    for (TextureCache* c : g_caches)
        if (c) c->dropLocalized();
}

bool TextureCache::locName(const char* name, char* out, size_t n) const {
    if (!g_lang[0] || strncmp(name, "img/", 4) != 0) return false;
    snprintf(out, n, "img/loc-%s/%s", g_lang, name + 4);
    return pak_.find(out) != nullptr;
}

void TextureCache::dropLocalized() {
    char ln[256];
    for (auto it = map_.begin(); it != map_.end();) {
        Entry& e = it->second;
        if (!e.pins && (e.loc || locName(it->first.c_str(), ln, sizeof ln))) {
            bytes_ -= e.tex.bytes;
            freeTexture(e.tex);
            it = map_.erase(it);
        } else {
            ++it;
        }
    }
}

const Texture* TextureCache::get(const char* name) {
    auto it = map_.find(name);
    if (it == map_.end()) {
        Entry e;
        char ln[256];
        if (locName(name, ln, sizeof ln)) {
            loadTexture(pak_, ln, e.tex);
            e.loc = true;
        } else if (pak_.find(name)) {
            loadTexture(pak_, name, e.tex);
        }
        bytes_ += e.tex.bytes;
        it = map_.emplace(name, e).first;
    }
    it->second.lastUse = ++useClock_;
    return it->second.tex.valid() ? &it->second.tex : nullptr;
}

const Texture* TextureCache::acquire(const char* name) {
    const Texture* t = get(name);
    if (t) ++map_.find(name)->second.pins;
    return t;
}

void TextureCache::release(const Texture* t) {
    if (!t) return;
    for (auto& kv : map_)
        if (&kv.second.tex == t) {
            if (kv.second.pins) --kv.second.pins;
            return;
        }
}

uint32_t TextureCache::pinnedBytes() const {
    uint32_t n = 0;
    for (const auto& kv : map_)
        if (kv.second.pins) n += kv.second.tex.bytes;
    return n;
}

void TextureCache::trim(uint32_t maxBytes) {
    while (bytes_ > maxBytes) {
        auto oldest = map_.end();
        for (auto it = map_.begin(); it != map_.end(); ++it)
            if (it->second.tex.valid() && !it->second.pins &&
                (oldest == map_.end() || it->second.lastUse < oldest->second.lastUse))
                oldest = it;
        if (oldest == map_.end()) break;
        bytes_ -= oldest->second.tex.bytes;
        freeTexture(oldest->second.tex);
        map_.erase(oldest);
    }
}

void TextureCache::clear() {
    for (auto& kv : map_) freeTexture(kv.second.tex);
    map_.clear();
    bytes_ = 0;
}

}  // namespace gfx
