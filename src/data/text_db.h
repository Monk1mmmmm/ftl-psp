// Text lookup: <text name="id">value</text> from data/text_*.xml (English), overlaid with a
// translation's data/text-<lang>.xml when a language is chosen (docs/mechanics/language.md).
#pragma once
#include <stdlib.h>

#include <string>
#include <unordered_map>

#include "core/str.h"

namespace core { class Pak; }

namespace data {

class TextDb {
public:
    ~TextDb() { free(arena_); }
    // English, then the translation of `lang` ("de", "ja", "zh-Hans", ...; nullptr / "en" = English only)
    // over it. May be called again to switch: the previous translation is freed.
    bool load(const core::Pak& pak, const char* lang = nullptr);
    const char* language() const { return lang_; }
    // Returns text for id, or the id itself if missing (visible in UI = easy to spot).
    const char* get(const char* id) const;
    bool has(const char* id) const;
    void set(const std::string& id, const std::string& v) {  // tests
        map_[core::Str::intern(id.c_str())] = core::Str::intern(v.c_str());
    }
    size_t size() const { return map_.size(); }

private:
    // Interned id -> interned text (core::Str pool): no per-entry string headers, repeats stored once.
    // Translated values live in arena_ (one block per language, freed on a switch), not the shared pool.
    std::unordered_map<const char*, const char*, core::PtrHash> map_;
    char* arena_ = nullptr;
    char lang_[12] = "en";
};

}  // namespace data
