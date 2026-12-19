// Profile unlock rules, profile save round trip, achievements.xml parsing (synthetic data).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/xml.h"
#include "data/achievements.h"
#include "data/text_db.h"
#include "game/profile.h"

extern int g_fail, g_pass;
#define MCHECK(cond)                                                                                  \
    do {                                                                                              \
        if (cond) ++g_pass;                                                                           \
        else { ++g_fail; fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); } \
    } while (0)

namespace {

bool hasNote(const game::Profile& p, game::Profile::Note::Kind k, const char* id) {
    for (const game::Profile::Note& n : p.notes)
        if (n.kind == k && n.id == id) return true;
    return false;
}

}  // namespace

void testMeta() {
    using game::Profile;
    data::TextDb text;
    text.set("A1_name", "Ach one");
    text.set("A1_desc", "Do one");
    text.set("A2_name", "Ach two");
    text.set("A3_name", "Ach three");
    text.set("G_name", "General");
    const char* x =
        "<FTL><achievement id=\"A1\"><name id=\"A1_name\"/><desc id=\"A1_desc\"/><img>achievements/1.png</img>"
        "<ship>PLAYER_SHIP_HARD</ship></achievement>"
        "<achievement id=\"A2\"><name id=\"A2_name\"/><ship>PLAYER_SHIP_HARD</ship></achievement>"
        "<achievement id=\"A3\"><name id=\"A3_name\"/><ship>PLAYER_SHIP_HARD</ship></achievement>"
        "<achievement id=\"NOTEXT\"><name id=\"missing\"/></achievement>"
        "<achievement id=\"G\"><name id=\"G_name\"/></achievement></FTL>";
    core::XmlDoc doc;
    size_t n = strlen(x);
    char* buf = static_cast<char*>(malloc(n));
    memcpy(buf, x, n);
    doc.parse(buf, n);
    data::AchievementDb db;
    db.addDocument(doc.ftl(), &text);
    MCHECK(db.all().size() == 4);  // NOTEXT skipped
    MCHECK(db.find("A1") && db.find("A1")->name == "Ach one" && db.find("A1")->desc == "Do one");
    MCHECK(db.find("A1") && db.find("A1")->img == "img/achievements/1.png");
    MCHECK(db.forShip("PLAYER_SHIP_HARD").size() == 3 && db.find("G") && db.find("G")->ship.empty());
    {  // language switch: names / descriptions relabelled in place
        const data::AchievementDef* a1 = db.find("A1");
        text.set("A1_name", "Erfolg eins");
        db.relabel(text);
        MCHECK(db.find("A1") == a1 && a1->name == "Erfolg eins" && a1->desc == "Do one");
        text.set("A1_name", "Ach one");
        db.relabel(text);
    }

    MCHECK(Profile::familyOf("PLAYER_SHIP_HARD_2") == 0 && Profile::layoutOf("PLAYER_SHIP_HARD_2") == 1);
    MCHECK(Profile::familyOf("PLAYER_SHIP_EASY") < 0 && Profile::familyOf("PLAYER_SHIP_HARDX") < 0);

    Profile p;
    p.setAchievements(&db);
    MCHECK(p.unlocked("PLAYER_SHIP_HARD") && !p.unlocked("PLAYER_SHIP_HARD_2") && !p.unlocked("PLAYER_SHIP_CIRCLE"));
    // Engi: sector 5 with a Kestrel (any layout); not with sector 4.
    p.reachedSector("PLAYER_SHIP_HARD", 4);
    MCHECK(!p.unlocked("PLAYER_SHIP_CIRCLE"));
    p.reachedSector("PLAYER_SHIP_HARD", 5);
    MCHECK(p.unlocked("PLAYER_SHIP_CIRCLE") && hasNote(p, Profile::Note::Ship, "PLAYER_SHIP_CIRCLE"));
    // Layout B: 2 of 3 ship achievements.
    p.award("A1");
    MCHECK(!p.unlocked("PLAYER_SHIP_HARD_2"));
    p.award("A2");
    MCHECK(p.unlocked("PLAYER_SHIP_HARD_2") && hasNote(p, Profile::Note::Layout, "PLAYER_SHIP_HARD_2"));
    // Layout C: sector 8 with B only.
    p.reachedSector("PLAYER_SHIP_HARD", 8);
    MCHECK(!p.unlocked("PLAYER_SHIP_HARD_3"));
    p.reachedSector("PLAYER_SHIP_HARD_2", 8);
    MCHECK(p.unlocked("PLAYER_SHIP_HARD_3"));
    // Quests and the victory chain; Lanius after 4 ships besides the Kestrel.
    p.questUnlock(1);  // stealth
    MCHECK(p.unlocked("PLAYER_SHIP_STEALTH"));
    p.victory("PLAYER_SHIP_CIRCLE");  // Engi -> Federation
    MCHECK(p.unlocked("PLAYER_SHIP_FED") && !p.unlocked("PLAYER_SHIP_ANAEROBIC"));
    p.questUnlock(7);  // zoltan: Engi, Stealth, Fed, Zoltan = 4
    MCHECK(p.unlocked("PLAYER_SHIP_ENERGY") && p.unlocked("PLAYER_SHIP_ANAEROBIC"));
    MCHECK(!p.unlocked("PLAYER_SHIP_ANAEROBIC_3") && !p.unlocked("PLAYER_SHIP_CRYSTAL"));
    // Save / load round trip.
    const std::string s = p.save();
    Profile q;
    q.setAchievements(&db);
    MCHECK(q.load(s));
    MCHECK(q.unlocked("PLAYER_SHIP_HARD_3") && q.unlocked("PLAYER_SHIP_ANAEROBIC") && q.hasAchievement("A2"));
    MCHECK(!q.load("garbage") && q.unlocked("PLAYER_SHIP_HARD_3"));
    // Crystal: flagship wins with A and B of every ship except Lanius / Crystal.
    Profile c;
    for (int f = 0; f < Profile::familyCount(); ++f) {
        const std::string base = Profile::family(f).base;
        if (base == "PLAYER_SHIP_ANAEROBIC" || base == "PLAYER_SHIP_CRYSTAL") continue;
        c.victory(Profile::blueprint(f, 0));
        if (base != "PLAYER_SHIP_STEALTH") c.victory(Profile::blueprint(f, 1));
    }
    MCHECK(!c.unlocked("PLAYER_SHIP_CRYSTAL"));
    c.victory("PLAYER_SHIP_STEALTH_2");
    MCHECK(c.unlocked("PLAYER_SHIP_CRYSTAL") && c.hasAchievement("ACH_UNLOCK_ALL"));
    // Lifetime counters.
    c.addScrap(9999);
    MCHECK(!c.hasAchievement("ACH_SCRAP"));
    c.addScrap(1);
    MCHECK(c.hasAchievement("ACH_SCRAP") && c.scrapTotal() == 10000);
}
