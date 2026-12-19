#include "data/names.h"

#include <string.h>

#include "core/xml.h"
#include "platform/platform.h"

namespace data {

namespace {
const NameDb* g_names = nullptr;
}

const NameDb* NameDb::global() { return g_names; }
void NameDb::setGlobal(const NameDb* db) { g_names = db; }

void NameDb::addDocument(const core::XmlNode* ftl, const char* lang) {
    if (!ftl) return;
    if (lang && (!*lang || !strcmp(lang, "en"))) lang = nullptr;
    bool any = false;  // does the language have lists?
    for (const core::XmlNode* l = ftl->first("nameList"); l && lang; l = l->nextNamed("nameList"))
        if (const char* a = l->attr("language")) any = any || !strcmp(a, lang);
    if (!any) lang = nullptr;
    for (const core::XmlNode* l = ftl->first("nameList"); l; l = l->nextNamed("nameList")) {
        const char* a = l->attr("language");
        if (lang ? !a || strcmp(a, lang) != 0 : a != nullptr) continue;  // another language
        const char* sex = l->attr("sex", "male");
        std::vector<std::string>& dst = strcmp(sex, "female") == 0 ? female_ : male_;
        for (const core::XmlNode* n = l->first("name"); n; n = n->nextNamed("name")) {
            // Long names have a short form for tight UI (e.g. "Mortraven" -> "Mort").
            const char* s = n->attr("short");
            const char* t = s && strlen(n->text) > 10 ? s : n->text;
            if (t && *t) dst.push_back(t);
        }
    }
}

bool NameDb::load(const core::Pak& pak, const char* lang) {
    male_.clear();
    female_.clear();
    core::XmlDoc doc;
    if (!doc.load(pak, "data/names.xml")) return false;
    addDocument(doc.ftl(), lang);
    plat::log("names: %u male, %u female", unsigned(male_.size()), unsigned(female_.size()));
    return size() > 0;
}

std::string NameDb::pick(core::Rng& rng, bool female) const {
    const std::vector<std::string>& l = female && !female_.empty() ? female_ : male_.empty() ? female_ : male_;
    if (l.empty()) return std::string();
    return l[rng.below(uint32_t(l.size()))];
}

}  // namespace data
