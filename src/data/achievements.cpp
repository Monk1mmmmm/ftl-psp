#include "data/achievements.h"

#include <string.h>

#include "core/xml.h"
#include "data/text_db.h"
#include "platform/platform.h"

namespace data {

void AchievementDb::addDocument(const core::XmlNode* ftl, const TextDb* text) {
    if (!ftl) return;
    for (const core::XmlNode* a = ftl->first("achievement"); a; a = a->nextNamed("achievement")) {
        AchievementDef d;
        d.id = a->attr("id", "");
        if (d.id.empty()) continue;
        auto txt = [&](const char* tag, std::string& idOut) -> std::string {
            const core::XmlNode* n = a->first(tag);
            if (!n) return std::string();
            const char* id = n->attr("id");
            if (id) {
                idOut = id;
                return text && text->has(id) ? std::string(text->get(id)) : std::string();
            }
            return n->text ? std::string(n->text) : std::string();
        };
        d.name = txt("name", d.nameId);
        d.desc = txt("desc", d.descId);
        if (text && d.name.empty()) continue;  // unfinished entry (no text)
        if (const core::XmlNode* s = a->first("ship"))
            if (s->text) d.ship = s->text;
        if (const core::XmlNode* im = a->first("img"))
            if (im->text) d.img = std::string("img/") + im->text;
        list_.push_back(d);
    }
}

bool AchievementDb::load(const core::Pak& pak, const TextDb& text) {
    core::XmlDoc doc;
    if (!doc.load(pak, "data/achievements.xml")) return false;
    addDocument(doc.ftl(), &text);
    plat::log("achievements: %u", unsigned(list_.size()));
    return !list_.empty();
}

void AchievementDb::relabel(const TextDb& text) {
    for (AchievementDef& d : list_) {
        if (!d.nameId.empty() && text.has(d.nameId.c_str())) d.name = text.get(d.nameId.c_str());
        if (!d.descId.empty() && text.has(d.descId.c_str())) d.desc = text.get(d.descId.c_str());
    }
}

const AchievementDef* AchievementDb::find(const std::string& id) const {
    for (const AchievementDef& d : list_)
        if (d.id == id) return &d;
    return nullptr;
}

std::vector<const AchievementDef*> AchievementDb::forShip(const std::string& family) const {
    std::vector<const AchievementDef*> r;
    for (const AchievementDef& d : list_)
        if (d.ship == family) r.push_back(&d);
    return r;
}

}  // namespace data
