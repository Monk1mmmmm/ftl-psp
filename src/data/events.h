// Event database: <event>, <eventList>, <textList>, <ship> encounters and sector descriptions
// from the game's event XML. Format notes: docs/formats/events.md.
// Events are stored in one pool; inline events (inside <choice>, <destroyed>, ...) get anonymous
// entries. References by name are resolved at load time (EventRef = pool index or list index).
#pragma once
#include <stdint.h>

#include <string>
#include <unordered_map>
#include <vector>

namespace core { class Pak; struct XmlNode; class Rng; }

namespace data {

class TextDb;

// Reference to an event or an event list. kind None = no event.
struct EventRef {
    enum Kind : uint8_t { None, Event, List, Named } kind = None;
    int index = -1;
    std::string name;  // unresolved name (Named) until link()
};

// Text: literal, text id, or random pick from a textList.
struct TextRef {
    std::string literal, id, list;
    std::string planet;  // <text planet=LIST>: backdrop planet image list (NONE = no planet)
    bool empty() const { return literal.empty() && id.empty() && list.empty(); }
};

struct ItemMod {
    std::string type;  // fuel / missiles / drones / scrap
    int min = 0, max = 0;
};

struct EventDamage {
    int amount = 0;           // hull damage (negative = repair)
    std::string system;       // "" / random / room / <system name>
    std::string effect;       // fire / breach / random
};

struct EventStatus {
    std::string type, target, system;  // limit/divide/loss/clear, player/enemy
    int amount = 0;
};

struct ChoiceDef {
    TextRef text;
    EventRef event;
    std::string req;  // system / race / blueprint / list name
    int lvl = 0, maxLvl = 0;
    int maxGroup = -1;  // max_group: of the choices sharing a group only the first valid one shows
    bool hidden = false, blue = true;
};

struct EventDef {
    std::string name;
    TextRef text;
    bool unique = false;
    std::string shipLoad;      // <ship load=...>
    bool hasShip = false;      // a <ship> tag is present (without load: changes hostility of the current ship)
    bool shipHostile = false;
    std::vector<ChoiceDef> choices;
    std::vector<ItemMod> items;
    bool itemsSteal = false;     // <item_modify steal="true">: takes what you have, never refused
    std::string rewardLevel, rewardType;  // <autoReward level>type</autoReward> (level LOW / MED / HIGH / RANDOM)
    std::vector<EventDamage> damage;
    int crewAmount = 0;          // <crewMember amount=> (-1 with class traitor: one of yours turns hostile)
    std::string crewClass;
    std::string crewNameId;      // <crewMember id=name_X>: a named crew member (text id)
    int crewSkills = 0;          // all_skills="N": every skill at level N
    int crewSkill[6] = {-1, -1, -1, -1, -1, -1};  // pilot= engines= shields= weapons= repair= combat= (-1 unset)
    std::string weapon, drone, augment;  // given items (may be "RANDOM" or a list name)
    std::string removeItem;      // <remove name=>: weapon / drone / augment taken away
    bool removeCrew = false;
    std::string removeCrewClass;  // <removeCrew class=>: that race if aboard
    bool removeCrewClone = false;  // <clone>true</clone>: a clone bay brings them back
    TextRef removeCrewCloneText;  // shown when the clone bay does
    int boardersMin = 0, boardersMax = 0;
    std::string boardersClass;
    std::string environment;     // nebula / asteroid / sun / pulsar / storm / PDS
    std::string envTarget;       // PDS target (player/enemy/all)
    bool store = false, repair = false, distress = false, revealMap = false, secretSector = false;
    int modifyPursuit = 0;
    std::vector<EventStatus> status;
    std::string quest;           // <quest event=...>
    std::string unlockShip;
    std::string upgradeSystem; int upgradeAmount = 0;
    std::string imgBack, imgPlanet;  // <img back=LIST planet=LIST> backdrop image lists ("" = default)
};

// One <imageList> entry: image path under img/ and the size to draw it at (original 1280x720 space).
struct ListImage {
    std::string path;  // e.g. "img/stars/planet_red.png"
    int w = 0, h = 0;
};

struct ShipEventDef {
    std::string name, autoBlueprint;  // blueprint name or blueprintList
    EventRef destroyed, deadCrew, surrender, escape, gotaway;
    float surrenderChance = 0, escapeChance = 0;
    int surrenderMin = 0, surrenderMax = 0, escapeMin = 0, escapeMax = 0;
    float escapeTimer = 0;  // >0: escapes after this many seconds regardless
    bool hasSurrender = false, hasEscape = false;
};

struct SectorEventCount {
    std::string name;
    int min = 0, max = 0;
};

struct SectorDesc {
    std::string name, nameId, shortId;
    int minSector = 0;
    bool unique = false;
    std::string startEvent;
    std::vector<SectorEventCount> events;
    std::vector<std::string> tracks;  // <trackList> music track names (data/sounds.xml <music>)
};

class EventDb {
public:
    bool load(const core::Pak& pak);
    // Parse one document (tests / mods). Call link() after the last one.
    void addDocument(const core::XmlNode* root);
    void link();

    EventRef find(const char* name) const;  // event or list by name
    // Picks a concrete event: lists choose a random entry (recursively).
    int resolve(const EventRef& r, core::Rng& rng) const;  // pool index or -1
    const EventDef& event(int i) const { return pool_[size_t(i)]; }
    int eventCount() const { return int(pool_.size()); }
    const ShipEventDef* ship(const char* name) const;
    const SectorDesc* sector(const char* name) const;
    const std::vector<std::string>* sectorType(const char* name) const;
    // <imageList> by name (BACKGROUND, PLANET, BG_DARK, ...); the iPad variants are skipped.
    const std::vector<ListImage>* imageList(const char* name) const;
    // Text: literal, id lookup or random textList entry.
    std::string text(const TextRef& t, const TextDb& db, core::Rng& rng) const;

private:
    int parseEvent(const core::XmlNode* n);  // returns pool index
    TextRef parseText(const core::XmlNode* n) const;
    EventRef parseRef(const core::XmlNode* n);  // <event load=> or inline <event>
    void linkRef(EventRef& r) const;

    std::vector<EventDef> pool_;
    std::unordered_map<std::string, int> byName_;                    // event name -> pool
    std::unordered_map<std::string, std::vector<EventRef>> lists_;   // eventList name -> entries
    std::unordered_map<std::string, std::vector<TextRef>> textLists_;
    std::unordered_map<std::string, ShipEventDef> ships_;
    std::unordered_map<std::string, SectorDesc> sectors_;
    std::unordered_map<std::string, std::vector<std::string>> sectorTypes_;
    std::unordered_map<std::string, std::vector<ListImage>> imageLists_;
    std::vector<std::string> listNames_;  // stable index for EventRef::List
};

}  // namespace data
