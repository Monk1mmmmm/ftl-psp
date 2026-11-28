// English text lookup: <text name="id">value</text> from data/text_*.xml.
#pragma once
#include <string>
#include <unordered_map>

namespace core { class Pak; }

namespace data {

class TextDb {
public:
    bool load(const core::Pak& pak);
    // Returns text for id, or the id itself if missing (visible in UI = easy to spot).
    const char* get(const char* id) const;
    bool has(const char* id) const { return map_.count(id) != 0; }
    void set(const std::string& id, const std::string& v) { map_[id] = v; }  // tests
    size_t size() const { return map_.size(); }

private:
    std::unordered_map<std::string, std::string> map_;
};

}  // namespace data
