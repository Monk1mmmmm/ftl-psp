#include "data/text_db.h"

#include <stdio.h>
#include <string.h>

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

bool TextDb::load(const core::Pak& pak, const char* lang) {
    map_.clear();
    free(arena_);
    arena_ = nullptr;
    snprintf(lang_, sizeof lang_, "%s", lang && *lang ? lang : "en");
    for (const char* f : kFiles) {
        core::XmlDoc doc;
        if (!doc.load(pak, f)) continue;
        for (const core::XmlNode* n = doc.ftl()->first("text"); n; n = n->nextNamed("text")) {
            const char* id = n->attr("name");
            if (id) map_[core::Str::intern(id)] = core::Str::intern(n->text);
        }
    }
    const size_t english = map_.size();
    unsigned translated = 0;
    if (strcmp(lang_, "en") != 0) {
        char path[64];
        snprintf(path, sizeof path, "data/text-%s.xml", lang_);
        core::XmlDoc doc;
        if (doc.load(pak, path)) {
            size_t bytes = 0;
            for (const core::XmlNode* n = doc.ftl()->first("text"); n; n = n->nextNamed("text"))
                if (n->attr("name")) bytes += strlen(n->text) + 1;
            arena_ = static_cast<char*>(malloc(bytes ? bytes : 1));
            char* w = arena_;
            for (const core::XmlNode* n = doc.ftl()->first("text"); n && arena_; n = n->nextNamed("text")) {
                const char* id = n->attr("name");
                if (!id) continue;
                const size_t len = strlen(n->text) + 1;
                memcpy(w, n->text, len);
                map_[core::Str::intern(id)] = w;
                w += len;
                ++translated;
            }
        } else {
            plat::log("text: no %s, English only", path);
            snprintf(lang_, sizeof lang_, "en");
        }
    }
    plat::log("text: %u strings (%s, %u translated)", unsigned(english), lang_, translated);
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
