#include "data/anims.h"

#include <stdlib.h>

#include "core/pak.h"
#include "core/xml.h"
#include "platform/platform.h"

namespace data {

bool AnimDb::load(const core::Pak& pak) {
    const char* files[] = {"data/animations.xml", "data/dlcAnimations.xml"};
    for (const char* f : files) {
        core::XmlDoc doc;
        if (!doc.load(pak, f)) continue;
        const core::XmlNode* r = doc.ftl();
        for (const core::XmlNode* n = r->first(); n; n = n->next) {
            const char* name = n->attr("name");
            if (!name) continue;
            if (core::strEq(n->name, "animSheet")) {
                AnimSheet s;
                s.path = std::string("img/") + n->text;
                s.w = n->attrInt("w");
                s.h = n->attrInt("h");
                s.fw = n->attrInt("fw");
                s.fh = n->attrInt("fh");
                sheets_[name] = s;
            } else if (core::strEq(n->name, "anim")) {
                Anim a;
                a.sheet = n->childText("sheet", "");
                if (const core::XmlNode* d = n->first("desc")) {
                    a.length = d->attrInt("length", 1);
                    a.x = d->attrInt("x");
                    a.y = d->attrInt("y");
                }
                const char* t = n->childText("time");
                if (t) a.time = strtof(t, nullptr);
                anims_[name] = a;
            }
        }
    }
    plat::log("anims: %u sheets, %u anims", unsigned(sheets_.size()), unsigned(anims_.size()));
    return !sheets_.empty();
}

const AnimSheet* AnimDb::sheet(const char* name) const {
    auto it = sheets_.find(name);
    return it == sheets_.end() ? nullptr : &it->second;
}

const Anim* AnimDb::anim(const char* name) const {
    auto it = anims_.find(name);
    return it == anims_.end() ? nullptr : &it->second;
}

}  // namespace data
