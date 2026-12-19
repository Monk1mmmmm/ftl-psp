// Achievements from data/achievements.xml: id, English name / description (text_*.xml via
// <name id>/<desc id>), the ship family it belongs to (<ship>, empty = general) and its icon.
// Entries without a name text (unfinished ones in the data) are skipped.
#pragma once
#include <string>
#include <vector>

namespace core { class Pak; struct XmlNode; }

namespace data {

class TextDb;

struct AchievementDef {
    std::string id;
    std::string name, desc;
    std::string nameId, descId;  // text ids (for a language switch), "" = literal text
    std::string ship;  // base player blueprint (e.g. PLAYER_SHIP_HARD), "" = general
    std::string img;   // e.g. img/achievements/0.png
};

class AchievementDb {
public:
    bool load(const core::Pak& pak, const TextDb& text);
    void addDocument(const core::XmlNode* ftl, const TextDb* text);  // tests (text may be null)
    // Names / descriptions again from `text` (language switch); entries stay where they are.
    void relabel(const TextDb& text);
    const std::vector<AchievementDef>& all() const { return list_; }
    const AchievementDef* find(const std::string& id) const;
    // The ship-specific achievements of a family, in data order.
    std::vector<const AchievementDef*> forShip(const std::string& family) const;

private:
    std::vector<AchievementDef> list_;
};

}  // namespace data
