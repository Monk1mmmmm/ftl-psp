// Crew names from data/names.xml: the <nameList race="human" sex="..."> lists of the chosen language
// (language="ja" etc.; English = no language attribute). All races draw from these lists, as in the original.
#pragma once
#include <string>
#include <vector>

#include "core/rng.h"

namespace core { class Pak; struct XmlNode; }

namespace data {

class NameDb {
public:
    // lang: nullptr / "en" = the English lists; a language without lists falls back to English.
    bool load(const core::Pak& pak, const char* lang = nullptr);
    void addDocument(const core::XmlNode* ftl, const char* lang = nullptr);  // tests
    // Random name for the given sex; "" if no names are loaded.
    std::string pick(core::Rng& rng, bool female) const;
    size_t size() const { return male_.size() + female_.size(); }

    static const NameDb* global();  // set by main after loading (nullptr in tests)
    static void setGlobal(const NameDb* db);

private:
    std::vector<std::string> male_, female_;
};

}  // namespace data
