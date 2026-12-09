// English text lookup: <text name="id">value</text> from data/text_*.xml.
#pragma once
#include <string>
#include <unordered_map>

#include "core/str.h"

namespace core { class Pak; }

namespace data {

class TextDb {
public:
    bool load(const core::Pak& pak);
    // Returns text for id, or the id itself if missing (visible in UI = easy to spot).
    const char* get(const char* id) const;
    bool has(const char* id) const;
    void set(const std::string& id, const std::string& v) {  // tests
        map_[core::Str::intern(id.c_str())] = core::Str::intern(v.c_str());
    }
    size_t size() const { return map_.size(); }

private:
    // Interned id -> interned text (core::Str pool): no per-entry string headers, repeats stored once.
    std::unordered_map<const char*, const char*, core::PtrHash> map_;
};

}  // namespace data
