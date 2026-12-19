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

namespace {
const TextDb* g_text = nullptr;
}
const TextDb* TextDb::global() { return g_text; }
void TextDb::setGlobal(const TextDb* db) { g_text = db; }

// data/ui_text-<lang>.txt: lines "English<TAB>translation", "\\n" = newline.
void TextDb::loadUi(const core::Pak& pak) {
    ui_.clear();
    free(uiArena_);
    uiArena_ = nullptr;
    if (!strcmp(lang_, "en")) return;
    char path[64];
    snprintf(path, sizeof path, "data/ui_text-%s.txt", lang_);
    const core::PakEntry* e = pak.find(path);
    if (!e) return;
    uiArena_ = static_cast<char*>(malloc(e->rawSize + 1));
    if (!uiArena_ || !pak.read(*e, uiArena_)) {
        free(uiArena_);
        uiArena_ = nullptr;
        return;
    }
    uiArena_[e->rawSize] = 0;
    for (char* line = uiArena_; *line;) {
        char* end = strchr(line, '\n');
        char* next = end ? end + 1 : line + strlen(line);
        if (end) *end = 0;
        char* tab = strchr(line, '\t');
        if (tab) {
            *tab = 0;
            char* w = tab + 1;  // unescape \n in place
            for (const char* r = tab + 1; *r; ++r) {
                if (r[0] == '\\' && r[1] == 'n') {
                    *w++ = '\n';
                    ++r;
                } else {
                    *w++ = *r;
                }
            }
            *w = 0;
            // The key is unescaped the same way, then interned (it is looked up by its English text).
            w = line;
            for (const char* r = line; *r; ++r) {
                if (r[0] == '\\' && r[1] == 'n') {
                    *w++ = '\n';
                    ++r;
                } else {
                    *w++ = *r;
                }
            }
            *w = 0;
            ui_[core::Str::intern(line)] = tab + 1;
        }
        line = next;
    }
}

const char* TextDb::ui(const char* en) const {
    if (ui_.empty()) return en;
    const char* k = core::Str::find(en);
    auto it = k ? ui_.find(k) : ui_.end();
    return it == ui_.end() ? en : it->second;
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
    loadUi(pak);
    plat::log("text: %u strings (%s, %u translated, %u UI)", unsigned(english), lang_, translated, unsigned(ui_.size()));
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
