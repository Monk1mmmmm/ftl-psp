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
            if (id) map_[core::Str::intern(id)] = core::Str::intern(n->text);
        }
    }
    plat::log("text: %u strings", unsigned(map_.size()));
    return !map_.empty();
}

const char* TextDb::get(const char* id) const {
    const char* k = core::Str::find(id);
    auto it = k ? map_.find(k) : map_.end();
    return it == map_.end() ? id : it->second;
}

bool TextDb::has(const char* id) const {
    const char* k = core::Str::find(id);
    return k && map_.count(k) != 0;
}

}  // namespace data
