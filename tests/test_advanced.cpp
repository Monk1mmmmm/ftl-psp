// Advanced Edition content on / off (docs/mechanics/advanced-edition.md): OVERRIDE_ lists, AE-only
// names and loot, sector types, profile Type C unlock, score entries. Synthetic data only.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

#include "core/pak.h"
#include "core/rng.h"
#include "core/xml.h"
#include "data/blueprints.h"
#include "data/events.h"
#include "game/profile.h"

extern int g_fail, g_pass;
#define ACHECK(cond)                                                                                  \
    do {                                                                                              \
        if (cond) ++g_pass;                                                                           \
        else { ++g_fail; fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); } \
    } while (0)

namespace {

const char* kBaseBp =
    "<FTL>"
    "<blueprintList name=\"WEAPONS_X\"><name>BASE_W</name></blueprintList>"
    "<weaponBlueprint name=\"BASE_W\"><type>LASER</type><cost>10</cost><rarity>1</rarity></weaponBlueprint>"
    "<augBlueprint name=\"BASE_AUG\"><cost>20</cost><rarity>1</rarity></augBlueprint>"
    "<shipBlueprint name=\"PLAYER_SHIP_HARD\" layout=\"kestral\" img=\"kestral\"/>"
    "</FTL>";
const char* kDlcBp =
    "<FTL>"
    "<blueprintList name=\"OVERRIDE_WEAPONS_X\"><name>BASE_W</name><name>AE_W</name></blueprintList>"
    "<weaponBlueprint name=\"AE_W\"><type>LASER</type><cost>10</cost><rarity>1</rarity></weaponBlueprint>"
    "<augBlueprint name=\"AE_AUG\"><cost>20</cost><rarity>1</rarity></augBlueprint>"
    "<shipBlueprint name=\"PLAYER_SHIP_ANAEROBIC\" layout=\"anaerobic_cruiser\" img=\"anaerobic_cruiser\"/>"
    "</FTL>";
const char* kDlcOverwrite =
    "<FTL><shipBlueprint name=\"PLAYER_SHIP_HARD_3\" layout=\"kestral_3\" img=\"kestral_3\"/></FTL>";

// Writes a PAK of uncompressed data entries (docs/formats/pak.md).
bool writePak(const char* path, const std::vector<std::pair<std::string, std::string>>& files) {
    struct E {
        core::PakEntry e;
        std::string name, data;
    };
    std::vector<E> es;
    std::string names;
    for (const auto& f : files) {
        E x{};
        x.name = f.first;
        x.data = f.second;
        x.e.hash = core::fnv1a32(f.first.c_str());
        x.e.nameOff = uint32_t(names.size());
        names += f.first;
        names += '\0';
        es.push_back(x);
    }
    std::sort(es.begin(), es.end(), [](const E& a, const E& b) { return a.e.hash < b.e.hash; });
    const uint32_t toc = 32, nameOff = toc + uint32_t(es.size() * sizeof(core::PakEntry));
    uint32_t off = nameOff + uint32_t(names.size());
    for (E& x : es) {
        off = (off + 63) & ~63u;
        x.e.offset = off;
        x.e.size = x.e.rawSize = uint32_t(x.data.size());
        x.e.type = core::PAK_DATA;
        x.e.flags = 0;
        off += x.e.size;
    }
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    const uint32_t head[7] = {1, uint32_t(es.size()), toc, nameOff, uint32_t(names.size()), 0, 0};
    fwrite("FPAK", 1, 4, f);
    fwrite(head, sizeof head, 1, f);
    for (const E& x : es) fwrite(&x.e, sizeof x.e, 1, f);
    fwrite(names.data(), 1, names.size(), f);
    long pos = long(nameOff + names.size());
    for (const E& x : es) {
        while (pos < long(x.e.offset)) {
            fputc(0, f);
            ++pos;
        }
        fwrite(x.data.data(), 1, x.data.size(), f);
        pos += long(x.data.size());
    }
    fclose(f);
    return true;
}

bool hasWeapon(const data::Blueprints& b, const char* n) {
    for (const data::WeaponBlueprint* w : b.lootWeapons())
        if (w->name == n) return true;
    return false;
}

void testBlueprints() {
    const char* path = "test_advanced.pak";
    ACHECK(writePak(path, {{"data/blueprints.xml", kBaseBp},
                           {"data/dlcBlueprints.xml", kDlcBp},
                           {"data/dlcBlueprintsOverwrite.xml", kDlcOverwrite}}));
    static data::Blueprints bps;
    {
        core::Pak pak;
        ACHECK(pak.open(path));
        ACHECK(bps.load(pak));
        pak.close();
    }
    remove(path);
    // AE-only names: what only the dlc files define.
    ACHECK(bps.isAdvancedOnly("AE_W") && bps.isAdvancedOnly("PLAYER_SHIP_ANAEROBIC") && bps.isAdvancedOnly("PLAYER_SHIP_HARD_3"));
    ACHECK(!bps.isAdvancedOnly("BASE_W") && !bps.isAdvancedOnly("PLAYER_SHIP_HARD") && !bps.isAdvancedOnly("WEAPONS_X"));
    // AE on (default): OVERRIDE_WEAPONS_X replaces WEAPONS_X; all loot.
    ACHECK(bps.advanced());
    const std::vector<std::string>* l = bps.list("WEAPONS_X");
    ACHECK(l && l->size() == 2);
    ACHECK(hasWeapon(bps, "AE_W") && hasWeapon(bps, "BASE_W"));
    ACHECK(bps.lootAugments().size() == 2);
    // AE off: the base list, base loot only.
    bps.setAdvanced(false);
    l = bps.list("WEAPONS_X");
    ACHECK(l && l->size() == 1 && (*l)[0] == "BASE_W");
    ACHECK(!hasWeapon(bps, "AE_W") && hasWeapon(bps, "BASE_W"));
    ACHECK(bps.lootAugments().size() == 1 && bps.lootAugments()[0]->name == "BASE_AUG");
    ACHECK(bps.list("OVERRIDE_WEAPONS_X") != nullptr);  // still reachable by its own name
    bps.setAdvanced(true);
    ACHECK(data::Blueprints::advancedSystem(data::SYS_HACKING) && data::Blueprints::advancedSystem(data::SYS_CLONEBAY) &&
           data::Blueprints::advancedSystem(data::SYS_MIND) && data::Blueprints::advancedSystem(data::SYS_BATTERY));
    ACHECK(!data::Blueprints::advancedSystem(data::SYS_MEDBAY) && !data::Blueprints::advancedSystem(data::SYS_SHIELDS));
}

void testEvents() {
    const char* xml =
        "<FTL>"
        "<event name=\"BASE_A\"><text>a</text></event>"
        "<event name=\"AE_B\"><text>b</text></event>"
        "<event name=\"FED_ASSIST\"><text>base assist</text></event>"
        "<event name=\"AE_ASSIST\"><text>ae assist</text></event>"
        "<eventList name=\"HOSTILE1\"><event load=\"BASE_A\"/></eventList>"
        "<eventList name=\"OVERRIDE_HOSTILE1\"><event load=\"AE_B\"/></eventList>"
        "<eventList name=\"OVERRIDE_FED_ASSIST\"><event load=\"AE_ASSIST\"/></eventList>"
        "<eventList name=\"OUTER\"><event load=\"HOSTILE1\"/></eventList>"
        "<sectorType name=\"HOSTILE\"><sector>REBEL_SECTOR</sector></sectorType>"
        "<sectorType name=\"OVERRIDE_HOSTILE\"><sector>REBEL_SECTOR</sector><sector>LANIUS_SECTOR</sector></sectorType>"
        "</FTL>";
    static data::EventDb db;
    core::XmlDoc doc;
    const size_t n = strlen(xml);
    char* buf = static_cast<char*>(malloc(n));  // the document owns it
    memcpy(buf, xml, n);
    doc.parse(buf, n);
    db.addDocument(doc.ftl());
    db.link();
    core::Rng rng(1, 2);
    auto text = [&](const char* name) {
        const int i = db.resolve(db.find(name), rng);
        return i >= 0 ? std::string(db.event(i).text.literal.c_str()) : std::string();
    };
    // AE on: lists and events are replaced by their OVERRIDE_ version, also inside other lists.
    ACHECK(text("HOSTILE1") == "b");
    ACHECK(text("OUTER") == "b");
    ACHECK(text("FED_ASSIST") == "ae assist");
    ACHECK(text("BASE_A") == "a");
    const std::vector<core::Str>* st = db.sectorType("HOSTILE");
    ACHECK(st && st->size() == 2);
    // AE off: the base game's.
    db.setAdvanced(false);
    ACHECK(text("HOSTILE1") == "a");
    ACHECK(text("OUTER") == "a");
    ACHECK(text("FED_ASSIST") == "base assist");
    st = db.sectorType("HOSTILE");
    ACHECK(st && st->size() == 1);
    db.setAdvanced(true);
}

void testProfile() {
    // Type C: sector 8 with Type B counts only with AE content on.
    game::Profile p;
    p.reachedSector("PLAYER_SHIP_HARD_2", 8, false);
    ACHECK(!p.unlocked("PLAYER_SHIP_HARD_3"));
    p.reachedSector("PLAYER_SHIP_HARD_2", 8, true);
    ACHECK(p.unlocked("PLAYER_SHIP_HARD_3"));
    // Score entries keep the AE flag; entries from before it read as AE on.
    game::ScoreEntry e;
    e.bp = "PLAYER_SHIP_HARD";
    e.shipName = "Kestrel";
    e.score = 123;
    e.advanced = false;
    game::Profile q;
    q.recordRun(e, nullptr);
    game::Profile r;
    ACHECK(r.load(q.save()));
    ACHECK(!r.topScores().empty() && !r.topScores()[0].advanced && r.topScores()[0].score == 123);
    std::string old = q.save();
    const size_t k = old.find(" 123 ");
    if (k != std::string::npos) {  // drop the trailing advanced value of the entry line
        const size_t eol = old.find('\n', k);
        const size_t sp = old.rfind(' ', eol);
        old.erase(sp, eol - sp);
    }
    game::Profile s;
    ACHECK(s.load(old));
    ACHECK(!s.topScores().empty() && s.topScores()[0].advanced);
}

}  // namespace

void testAdvanced() {
    testBlueprints();
    testEvents();
    testProfile();
}
