// Crew names from data/names.xml (English lists only: <nameList race="human" sex="...">
// without a language attribute). All races draw from these lists, as in the original.
#pragma once
#include <string>
#include <vector>

#include "core/rng.h"

namespace core { class Pak; struct XmlNode; }

namespace data {

class NameDb {
public:
    bool load(const core::Pak& pak);
    void addDocument(const core::XmlNode* ftl);  // tests
    // Random name for the given sex; "" if no names are loaded.
    std::string pick(core::Rng& rng, bool female) const;
    size_t size() const { return male_.size() + female_.size(); }

    static const NameDb* global();  // set by main after loading (nullptr in tests)
    static void setGlobal(const NameDb* db);

private:
    std::vector<std::string> male_, female_;
};

}  // namespace data
