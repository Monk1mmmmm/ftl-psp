#include "data/text_db.h"

#include "core/pak.h"
#include "core/xml.h"
#include "platform/platform.h"

namespace data {

namespace {
const char* const kFiles[] = {
    "data/text_blueprints.xml", "data/text_events.xml",  "data/text_misc.xml",     "data/text_sectorname.xml",
    "data/text_tooltips.xml",   "data/text_tutorial.xml", "data/text_achievements.xml",
};
}

bool TextDb::load(const core::Pak& pak) {
    for (const char* f : kFiles) {
        core::XmlDoc doc;
        if (!doc.load(pak, f)) continue;
        for (const core::XmlNode* n = doc.ftl()->first("text"); n; n = n->nextNamed("text")) {
            const char* id = n->attr("name");
            if (id) map_[id] = n->text;
        }
    }
    plat::log("text: %u strings", unsigned(map_.size()));
    return !map_.empty();
}

const char* TextDb::get(const char* id) const {
    auto it = map_.find(id);
    return it == map_.end() ? id : it->second.c_str();
}

}  // namespace data
