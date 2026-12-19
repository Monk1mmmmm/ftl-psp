#include "data/events.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/pak.h"
#include "core/rng.h"
#include "core/xml.h"
#include "data/text_db.h"
#include "platform/platform.h"

namespace data {

namespace {
// Load order: later files override events with the same name (dlcEventsOverwrite last).
const char* const kFiles[] = {
    "data/events_imageList.xml", "data/events.xml",          "data/newEvents.xml",       "data/events_ships.xml",   "data/events_boss.xml",
    "data/events_crystal.xml",  "data/events_engi.xml",     "data/events_fuel.xml",    "data/events_mantis.xml",
    "data/events_nebula.xml",   "data/events_pirate.xml",   "data/events_rebel.xml",   "data/events_rock.xml",
    "data/events_slug.xml",     "data/events_zoltan.xml",   "data/nameEvents.xml",     "data/dlcEvents.xml",
    "data/dlcEvents_anaerobic.xml", "data/sector_data.xml", "data/dlcEventsOverwrite.xml",
};

core::Str str(const char* s) { return core::Str(s); }
// Interned key for a lookup, or nullptr if the name was never seen (then it is in no map).
const char* key(const char* s) { return core::Str::find(s); }
bool is(const core::XmlNode* n, const char* name) { return strcmp(n->name, name) == 0; }
}  // namespace

TextRef EventDb::parseText(const core::XmlNode* n) const {
    TextRef t;
    if (!n) return t;
    if (const char* id = n->attr("id")) t.id = id;
    else if (const char* l = n->attr("load")) t.list = l;
    else t.literal = str(n->text);
    t.planet = str(n->attr("planet"));
    return t;
}

EventRef EventDb::parseRef(const core::XmlNode* n) {
    EventRef r;
    if (!n) return r;
    if (const char* l = n->attr("load")) {
        r.kind = EventRef::Named;
        r.name = l;
        return r;
    }
    r.kind = EventRef::Event;
    r.index = parseEvent(n);  // the node itself is the (anonymous) event
    return r;
}

int EventDb::parseEvent(const core::XmlNode* n) {
    EventDef e;
    e.name = str(n->attr("name"));
    e.unique = n->attrBool("unique");
    // Reserve the slot first: nested events push to the pool while we parse.
    int idx = int(pool_.size());
    pool_.push_back(EventDef{});
    for (const core::XmlNode* c = n->first(); c; c = c->next) {
        if (is(c, "text")) e.text = parseText(c);
        else if (is(c, "img")) {
            e.imgBack = str(c->attr("back"));
            e.imgPlanet = str(c->attr("planet"));
        } else if (is(c, "ship")) {
            e.shipLoad = str(c->attr("load"));
            e.hasShip = true;
            e.shipHostile = c->attrBool("hostile");
        } else if (is(c, "choice")) {
            ChoiceDef ch;
            ch.text = parseText(c->first("text"));
            ch.event = parseRef(c->first("event"));
            ch.req = str(c->attr("req"));
            ch.lvl = c->attrInt("lvl");
            ch.maxLvl = c->attrInt("max_lvl");
            ch.maxGroup = c->attr("max_group") ? c->attrInt("max_group") : -1;
            ch.hidden = c->attrBool("hidden");  // (one event spells it "hiiden"; the game ignores that too)
            const char* blue = c->attr("blue");
            ch.blue = !(blue && strcmp(blue, "false") == 0);
            e.choices.push_back(ch);
        } else if (is(c, "item_modify")) {
            e.itemsSteal = c->attrBool("steal");
            for (const core::XmlNode* it = c->first("item"); it; it = it->nextNamed("item")) {
                ItemMod m;
                m.type = str(it->attr("type"));
                if (m.type == "missile") m.type = "missiles";
                m.min = it->attrInt("min");
                m.max = it->attrInt("max", m.min);
                e.items.push_back(m);
            }
        } else if (is(c, "autoReward")) {
            // Levels in the files: LOW / MED / HIGH / RANDOM, also "low" and "MEDIUM".
            std::string lvl = c->attr("level") ? c->attr("level") : "";
            for (char& ch : lvl) ch = char(toupper(ch));
            if (lvl == "MEDIUM") lvl = "MED";
            e.rewardLevel = lvl;
            e.rewardType = str(c->text);
        } else if (is(c, "damage")) {
            EventDamage d;
            d.amount = c->attrInt("amount");
            d.system = str(c->attr("system"));
            d.effect = str(c->attr("effect"));
            e.damage.push_back(d);
        } else if (is(c, "crewMember")) {
            e.crewAmount = c->attrInt("amount", 1);
            e.crewClass = str(c->attr("class"));
            e.crewNameId = str(c->attr("id"));
            e.crewSkills = c->attrInt("all_skills");
            static const char* const kSk[6] = {"pilot", "engines", "shields", "weapons", "repair", "combat"};
            for (int k = 0; k < 6; ++k)
                if (c->attr(kSk[k])) e.crewSkill[k] = c->attrInt(kSk[k]);
        } else if (is(c, "weapon")) e.weapon = str(c->attr("name"));
        else if (is(c, "drone")) e.drone = str(c->attr("name"));
        else if (is(c, "augment")) e.augment = str(c->attr("name"));
        else if (is(c, "remove")) e.removeItem = str(c->attr("name"));
        else if (is(c, "removeCrew")) {
            e.removeCrew = true;
            e.removeCrewClass = str(c->attr("class"));
            const char* cl = c->childText("clone");
            e.removeCrewClone = cl && strstr(cl, "true");
            e.removeCrewCloneText = parseText(c->first("text"));
        }
        else if (is(c, "boarders")) {
            e.boardersMin = c->attrInt("min");
            e.boardersMax = c->attrInt("max", e.boardersMin);
            e.boardersClass = str(c->attr("class"));
        } else if (is(c, "environment")) {
            e.environment = str(c->attr("type"));
            e.envTarget = str(c->attr("target"));
        } else if (is(c, "store")) e.store = true;
        else if (is(c, "repair")) e.repair = true;
        else if (is(c, "distressBeacon")) e.distress = true;
        else if (is(c, "reveal_map")) e.revealMap = true;
        else if (is(c, "secretSector")) e.secretSector = true;
        else if (is(c, "modifyPursuit")) e.modifyPursuit = c->attrInt("amount");
        else if (is(c, "status")) {
            EventStatus s;
            s.type = str(c->attr("type"));
            s.target = str(c->attr("target"));
            s.system = str(c->attr("system"));
            if (s.system == "engine") s.system = "engines";  // one event's spelling
            s.amount = c->attrInt("amount");
            e.status.push_back(s);
        } else if (is(c, "quest")) e.quest = str(c->attr("event"));
        else if (is(c, "unlockShip")) e.unlockShip = str(c->attr("id"));
        else if (is(c, "upgrade")) {
            e.upgradeSystem = str(c->attr("system"));
            e.upgradeAmount = c->attrInt("amount", 1);
        }
    }
    e.choices.shrink_to_fit();
    e.items.shrink_to_fit();
    e.damage.shrink_to_fit();
    e.status.shrink_to_fit();
    pool_[size_t(idx)] = std::move(e);
    return idx;
}

void EventDb::addDocument(const core::XmlNode* root) {
    for (const core::XmlNode* n = root->first(); n; n = n->next) {
        if (is(n, "event")) {
            int idx = parseEvent(n);
            if (!pool_[size_t(idx)].name.empty()) byName_[pool_[size_t(idx)].name.c_str()] = idx;
        } else if (is(n, "eventList")) {
            const char* nm = n->attr("name");
            if (!nm) continue;
            std::vector<EventRef> l;
            for (const core::XmlNode* e = n->first("event"); e; e = e->nextNamed("event")) l.push_back(parseRef(e));
            l.shrink_to_fit();
            lists_[core::Str::intern(nm)] = std::move(l);
        } else if (is(n, "textList")) {
            const char* nm = n->attr("name");
            if (!nm) continue;
            std::vector<TextRef> l;
            for (const core::XmlNode* t = n->first("text"); t; t = t->nextNamed("text")) l.push_back(parseText(t));
            l.shrink_to_fit();
            textLists_[core::Str::intern(nm)] = std::move(l);
        } else if (is(n, "ship")) {
            const char* nm = n->attr("name");
            if (!nm) continue;
            ShipEventDef s;
            s.name = nm;
            s.autoBlueprint = str(n->attr("auto_blueprint"));
            for (const core::XmlNode* c = n->first(); c; c = c->next) {
                if (is(c, "destroyed")) s.destroyed = parseRef(c);
                else if (is(c, "deadCrew")) s.deadCrew = parseRef(c);
                else if (is(c, "gotaway")) s.gotaway = parseRef(c);
                else if (is(c, "surrender")) {
                    s.surrender = parseRef(c);
                    s.hasSurrender = true;
                    s.surrenderChance = c->attrFloat("chance", 1.0f);
                    s.surrenderMin = c->attrInt("min");
                    s.surrenderMax = c->attrInt("max", s.surrenderMin);
                } else if (is(c, "escape")) {
                    s.escape = parseRef(c);
                    s.hasEscape = true;
                    s.escapeChance = c->attrFloat("chance", 1.0f);
                    s.escapeMin = c->attrInt("min");
                    s.escapeMax = c->attrInt("max", s.escapeMin);
                    s.escapeTimer = c->attrFloat("timer");
                }
            }
            ships_[core::Str::intern(nm)] = std::move(s);
        } else if (is(n, "sectorDescription")) {
            SectorDesc d;
            d.name = str(n->attr("name"));
            d.minSector = n->attrInt("minSector");
            d.unique = n->attrBool("unique");
            if (const core::XmlNode* nl = n->first("nameList"))
                if (const core::XmlNode* nm = nl->first("name")) {
                    d.nameId = str(nm->attr("id"));
                    d.shortId = str(nm->attr("short"));
                }
            d.startEvent = str(n->childText("startEvent"));
            if (const core::XmlNode* tl = n->first("trackList"))
                for (const core::XmlNode* t = tl->first("track"); t; t = t->nextNamed("track"))
                    if (t->text && *t->text) d.tracks.push_back(t->text);
            for (const core::XmlNode* e = n->first("event"); e; e = e->nextNamed("event")) {
                SectorEventCount c;
                c.name = str(e->attr("name"));
                c.min = e->attrInt("min");
                c.max = e->attrInt("max", c.min);
                d.events.push_back(c);
            }
            sectors_[d.name.c_str()] = std::move(d);
        } else if (is(n, "imageList")) {
            const char* nm = n->attr("name");
            if (!nm || n->attr("ui")) continue;  // ui="ipad": other screen layout
            std::vector<ListImage>& l = imageLists_[core::Str::intern(nm)];
            l.clear();
            for (const core::XmlNode* i = n->first("img"); i; i = i->nextNamed("img")) {
                if (!i->text || !*i->text) continue;
                ListImage li;
                li.path = std::string("img/") + i->text;
                li.w = i->attrInt("w");
                li.h = i->attrInt("h", li.w);
                l.push_back(std::move(li));
            }
        } else if (is(n, "sectorType")) {
            const char* nm = n->attr("name");
            if (!nm) continue;
            std::vector<core::Str>& l = sectorTypes_[core::Str::intern(nm)];
            l.clear();
            for (const core::XmlNode* s = n->first("sector"); s; s = s->nextNamed("sector")) l.push_back(str(s->text));
        }
    }
}

void EventDb::linkRef(EventRef& r) const {
    if (r.kind != EventRef::Named) return;
    auto it = byName_.find(r.name.c_str());
    if (it != byName_.end()) {
        r.kind = EventRef::Event;
        r.index = it->second;
    } else if (lists_.count(r.name.c_str())) {
        r.kind = EventRef::List;
    }
    // else stays Named (missing; resolve() returns -1)
}

void EventDb::link() {
    for (EventDef& e : pool_)
        for (ChoiceDef& c : e.choices) linkRef(c.event);
    for (auto& kv : lists_)
        for (EventRef& r : kv.second) linkRef(r);
    for (auto& kv : ships_) {
        ShipEventDef& s = kv.second;
        linkRef(s.destroyed);
        linkRef(s.deadCrew);
        linkRef(s.surrender);
        linkRef(s.escape);
        linkRef(s.gotaway);
    }
}

bool EventDb::load(const core::Pak& pak) {
    int files = 0;
    for (const char* f : kFiles) {
        core::XmlDoc doc;
        if (!doc.load(pak, f)) continue;
        addDocument(doc.ftl());
        ++files;
    }
    link();
    pool_.shrink_to_fit();
    plat::log("events: %d files, %u events (%u named), %u lists, %u ships, %u sectors", files, unsigned(pool_.size()),
              unsigned(byName_.size()), unsigned(lists_.size()), unsigned(ships_.size()), unsigned(sectors_.size()));
    return !pool_.empty();
}

EventRef EventDb::overrideOf(const core::Str& name) const {
    EventRef o;
    if (!advanced_ || name.empty() || strncmp(name.c_str(), "OVERRIDE_", 9) == 0) return o;
    char buf[96];
    snprintf(buf, sizeof buf, "OVERRIDE_%s", name.c_str());
    const char* k = key(buf);  // never interned: no file defines it
    if (!k || (!byName_.count(k) && !lists_.count(k))) return o;
    o.kind = EventRef::Named;
    o.name = k;
    linkRef(o);
    return o;
}

EventRef EventDb::find(const char* name) const {
    EventRef r;
    r.kind = EventRef::Named;
    r.name = name;
    linkRef(r);
    return r;
}

int EventDb::resolve(const EventRef& r0, core::Rng& rng) const {
    EventRef r = r0;
    for (int depth = 0; depth < 8; ++depth) {
        if (r.kind == EventRef::Named) linkRef(r);
        if (advanced_ && !r.name.empty()) {  // AE: OVERRIDE_<name> replaces a named event / list
            const EventRef o = overrideOf(r.name);
            if (o.kind == EventRef::Event || o.kind == EventRef::List) r = o;
        }
        if (r.kind == EventRef::Event) return r.index;
        if (r.kind != EventRef::List) return -1;
        auto it = lists_.find(r.name.c_str());
        if (it == lists_.end() || it->second.empty()) return -1;
        r = it->second[rng.below(uint32_t(it->second.size()))];
    }
    return -1;
}

const ShipEventDef* EventDb::ship(const char* name) const {
    auto it = ships_.find(key(name));
    return it == ships_.end() ? nullptr : &it->second;
}

const SectorDesc* EventDb::sector(const char* name) const {
    auto it = sectors_.find(key(name));
    return it == sectors_.end() ? nullptr : &it->second;
}

const std::vector<core::Str>* EventDb::sectorType(const char* name) const {
    if (advanced_ && strncmp(name, "OVERRIDE_", 9) != 0) {  // AE: OVERRIDE_HOSTILE (adds the Lanius sector)
        char buf[96];
        snprintf(buf, sizeof buf, "OVERRIDE_%s", name);
        auto o = sectorTypes_.find(key(buf));
        if (o != sectorTypes_.end() && !o->second.empty()) return &o->second;
    }
    auto it = sectorTypes_.find(key(name));
    return it == sectorTypes_.end() ? nullptr : &it->second;
}

const std::vector<ListImage>* EventDb::imageList(const char* name) const {
    auto it = imageLists_.find(key(name));
    return it == imageLists_.end() || it->second.empty() ? nullptr : &it->second;
}

std::string EventDb::text(const TextRef& t, const TextDb& db, core::Rng& rng) const {
    if (!t.literal.empty()) return t.literal;
    if (!t.id.empty()) return db.get(t.id.c_str());
    if (!t.list.empty()) {
        auto it = textLists_.find(t.list.c_str());
        if (it != textLists_.end() && !it->second.empty()) {
            const TextRef& pick = it->second[rng.below(uint32_t(it->second.size()))];
            if (pick.list != t.list) return text(pick, db, rng);
        }
    }
    return std::string();
}

}  // namespace data
