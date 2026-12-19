// Minimal dependency-free test runner.
#include <stdio.h>

#include <stdlib.h>
#include <string.h>

#include "core/rng.h"
#include "core/str.h"
#include "core/xml.h"
#include "ui/hybrid_input.h"
#include <math.h>

int g_fail = 0, g_pass = 0;
void testSim();
void testCrewSlots();
void testCombat();
void testRun();
void testRunFixes();
void testShipScreen();
void testSectorTree();
void testMeta();
void testOwner();
void testProgression();
void testScore();
void testAdvanced();
void testAudioClock();
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (cond) ++g_pass;                                               \
        else { ++g_fail; fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); } \
    } while (0)

static void testStr() {
    using core::Str;
    Str a("RANDOM"), b(std::string("RAN") + "DOM"), e, z("");
    CHECK(a == b && a.c_str() == b.c_str());  // interned: one copy
    CHECK(a == "RANDOM" && a != "random" && "RANDOM" == a);
    CHECK(e.empty() && z.empty() && e == z && e == "");
    CHECK(Str::find("never interned xyz") == nullptr && Str::find("RANDOM") == a.c_str());
    std::string s = a;
    CHECK(s == "RANDOM" && a.size() == 6 && a + "_X" == "RANDOM_X");
    char big[20000];
    memset(big, 'q', sizeof big - 1);
    big[sizeof big - 1] = 0;
    Str c(big);  // larger than a pool chunk
    CHECK(c.size() == sizeof big - 1 && Str(big) == c);
    for (int i = 0; i < 5000; ++i) {  // table growth keeps earlier entries
        char n[16];
        snprintf(n, sizeof n, "k%d", i);
        Str k(n);
        CHECK(k == n);
    }
    CHECK(Str::find("k17") && strcmp(Str::find("k17"), "k17") == 0 && Str("RANDOM") == a);
}

static void testPcgReference() {
    // Reference values from pcg32-demo with srandom(42, 54).
    core::Rng r(42, 54);
    const uint32_t expect[] = {0xa15c02b7, 0x7b47f409, 0xba1d3330, 0x83d2f293, 0xbfa4784b, 0xcbed606e};
    for (uint32_t e : expect) CHECK(r.next() == e);
}

static void testRange() {
    core::Rng r(1, 1);
    for (int i = 0; i < 10000; ++i) {
        int v = r.range(-3, 5);
        CHECK(v >= -3 && v <= 5);
    }
    CHECK(r.below(1) == 0);
}

static core::XmlDoc* parseStr(core::XmlDoc& d, const char* src) {
    size_t n = strlen(src);
    char* b = static_cast<char*>(malloc(n));
    memcpy(b, src, n);
    d.parse(b, n);
    return &d;
}

static void testXml() {
    core::XmlDoc d;
    parseStr(d,
             "\xEF\xBB\xBF<?xml version=\"1.0\"?>\n<!-- c <x> -->\n<FTL>\n"
             "<a x=\"1\" y= \"-2\" flag=true>  hello &amp; bye  </a>\n"
             "<!-- <a x=\"9\"/> commented out -->\n"
             "<b><c n='q'/><c n=\"r\">t</c></b>\n"
             "<bad><inner>v</bad>\n"  // missing </inner>
             "</stray>\n"
             "<after/>\n"
             "</FTL>\n<second k=\"v\"/>");
    const core::XmlNode* f = d.ftl();
    CHECK(core::strEq(f->name, "FTL"));
    const core::XmlNode* a = f->first("a");
    CHECK(a && a->attrInt("x") == 1 && a->attrInt("y") == -2 && a->attrBool("flag"));
    CHECK(a && core::strEq(a->text, "hello & bye"));
    CHECK(a && !a->nextNamed("a"));  // commented-out duplicate ignored
    const core::XmlNode* b = f->first("b");
    const core::XmlNode* c = b ? b->first("c") : nullptr;
    CHECK(c && core::strEq(c->attr("n"), "q"));
    CHECK(c && c->nextNamed("c") && core::strEq(c->nextNamed("c")->text, "t"));
    const core::XmlNode* bad = f->first("bad");
    CHECK(bad && bad->first("inner") && core::strEq(bad->childText("inner"), "v"));
    CHECK(f->first("after") != nullptr);
    CHECK(d.root()->first("second") && core::strEq(d.root()->first("second")->attr("k"), "v"));
}

// D-pad snap: two rooms side by side under one wide room. Left/right moves between the bottom
// rooms; the wide room (closer by centre) isn't beside either of them.
static void testDpadSnap() {
    ui::TargetSet t;
    auto room = [&](int id, float x, float y, float w, float h) {
        ui::Target g;
        g.kind = ui::TargetKind::Room;
        g.id = id;
        g.x = x;
        g.y = y;
        g.w = w;
        g.h = h;
        t.add(g);
    };
    room(0, 0, 0, 105, 35);   // wide room on top
    room(1, 0, 35, 35, 35);   // bottom left
    room(2, 70, 35, 40, 70);  // bottom right (taller)
    room(3, 0, 70, 35, 35);   // under the bottom left
    ui::HybridInput hi;
    ui::CommandQueue q;
    hi.setCursor(17.5f, 52.5f);  // centre of the bottom-left room
    uint32_t prev = 0;
    auto press = [&](uint32_t b) {
        plat::InputState in{};
        in.released = prev;
        hi.update(in, t, q);  // release
        in.released = 0;
        in.held = in.pressed = b;
        prev = b;
        hi.update(in, t, q);
        q.clear();
        return hi.hovered() >= 0 ? t.items[hi.hovered()].id : -1;
    };
    CHECK(press(plat::BTN_RIGHT) == 2);
    CHECK(press(plat::BTN_LEFT) == 1);
    CHECK(press(plat::BTN_UP) == 0);
    CHECK(press(plat::BTN_DOWN) == 1);
    CHECK(press(plat::BTN_DOWN) == 3);
    // L tap from the enemy panel: Doors mode, cursor on the nearest own door.
    ui::Target d;
    d.kind = ui::TargetKind::Door;
    d.id = 7;
    d.x = 100;
    d.y = 30;
    d.w = 10;
    d.h = 10;
    t.add(d);
    hi.setCursor(400, 100);
    press(plat::BTN_L);
    press(0);  // release completes the tap
    CHECK(hi.dpadMode() == ui::HybridInput::DpadMode::Doors);
    CHECK(hi.hovered() >= 0 && t.items[hi.hovered()].id == 7 && hi.cursorX() < 200);
    press(plat::BTN_L);
    press(0);
    CHECK(hi.dpadMode() == ui::HybridInput::DpadMode::Rooms);  // no Crew mode; Systems off
}

// L = own ship (on release, unless R was involved), R = back to the enemy while aiming.
static void testShipFocus() {
    ui::TargetSet t;
    auto add = [&](ui::TargetKind k, int id, float x) {
        ui::Target g;
        g.kind = k;
        g.id = id;
        g.x = x;
        g.y = 100;
        g.w = g.h = 20;
        t.add(g);
    };
    add(ui::TargetKind::Room, 1, 100);
    add(ui::TargetKind::Room, 2, 140);
    add(ui::TargetKind::EnemyRoom, 9, 350);
    ui::HybridInput hi;
    ui::CommandQueue q;
    uint32_t prev = 0;
    auto hold = [&](uint32_t b) {  // one frame with exactly these buttons down
        plat::InputState in{};
        in.held = b;
        in.pressed = b & ~prev;
        in.released = prev & ~b;
        prev = b;
        q.clear();
        hi.update(in, t, q);
    };
    auto at = [&] { return hi.hovered() >= 0 ? t.items[hi.hovered()].id : -1; };
    auto onEnemy = [&] { hi.setCursor(360, 110), hold(0); };
    using namespace plat;

    // Every L combo acts, then comes home on release.
    const uint32_t keys[] = {BTN_CROSS, BTN_CIRCLE, BTN_SQUARE, BTN_TRIANGLE, BTN_UP, BTN_DOWN,
                             BTN_LEFT,  BTN_RIGHT,  BTN_START,  BTN_SELECT};
    for (uint32_t k : keys) {
        onEnemy();
        hold(BTN_L);
        CHECK(at() == 9);  // nothing moves while held
        hold(BTN_L | k);
        CHECK(q.count == 1);
        CHECK(q.items[0].type == (k == BTN_SELECT  ? ui::Cmd::CrewPower
                                  : k == BTN_START ? ui::Cmd::SelectAllCrew
                                                   : ui::Cmd::SelectCrew));
        if (k == BTN_SELECT) CHECK(q.items[0].a == -2 && q.items[0].b == 9);  // boarder lockdown
        hold(BTN_L);
        hold(0);
        CHECK(at() == 2);
        CHECK(q.count == 0);  // no menu from the Select chord
    }
    // Already on the own ship: an L combo leaves the cursor alone.
    hi.setCursor(110, 110);
    hold(BTN_L);
    hold(BTN_L | BTN_CROSS);
    hold(0);
    CHECK(at() == 1);
    // L + R in either order moves nothing.
    const uint32_t shoulders[] = {BTN_L, BTN_R};
    for (uint32_t first : shoulders) {
        onEnemy();
        hold(first);
        hold(BTN_L | BTN_R);
        hold(first);
        hold(0);
        CHECK(at() == 9);
        CHECK(hi.dpadMode() == ui::HybridInput::DpadMode::Rooms);
    }
    // R alone does not move the cursor outside an own-ship aim.
    hi.setCursor(110, 110);
    hold(BTN_R);
    hold(0);
    CHECK(at() == 1);

    // Aiming: L -> own rooms (stays there on repeat), R -> enemy rooms.
    hi.setTargeting(true);
    for (int i = 0; i < 2; ++i) {
        hold(BTN_L);
        hold(0);
        CHECK(hi.ownFocus() && t.items[hi.hovered()].kind == ui::TargetKind::Room);
    }
    CHECK(hi.dpadMode() == ui::HybridInput::DpadMode::Rooms);
    hold(BTN_LEFT);
    CHECK(at() == 1);
    hold(0);
    hold(BTN_R);
    hold(0);
    CHECK(!hi.ownFocus() && at() == 9);
    // A new ship-action aim starts on the enemy; ending the aim drops the own focus.
    hold(BTN_L);
    hold(0);
    hold(BTN_L | BTN_R);
    hold(BTN_L | BTN_R | BTN_LEFT);
    CHECK(!hi.ownFocus() && q.count == 1 && q.items[0].type == ui::Cmd::Hack);
    hold(0);
    hold(BTN_L);
    hold(0);
    hi.setTargeting(false);
    CHECK(!hi.ownFocus());

    // R + Start opens the ship screen: one command (no pause), and R's release does not refocus the enemy.
    hold(0);
    hold(BTN_R);
    hold(BTN_R | BTN_START);
    CHECK(q.count == 1 && q.items[0].type == ui::Cmd::OpenShip);
    hold(0);
    hi.setCursor(110, 110);
    hold(0);
    hi.setTargeting(true);
    hold(BTN_L);
    hold(0);
    CHECK(hi.ownFocus() && at() == 1);
    hold(BTN_R);
    hold(BTN_R | BTN_START);
    CHECK(q.count == 1 && q.items[0].type == ui::Cmd::OpenShip);
    hold(BTN_R);
    hold(0);
    CHECK(hi.ownFocus() && at() == 1);  // stayed on the own ship
    hi.setTargeting(false);
    // Start alone is still the pause; L+R+Start still the battery.
    hold(BTN_START);
    CHECK(q.count == 1 && q.items[0].type == ui::Cmd::TogglePause);
    hold(0);
    hold(BTN_L | BTN_R);
    hold(BTN_L | BTN_R | BTN_START);
    CHECK(q.count == 1 && q.items[0].type == ui::Cmd::Battery);
    hold(0);
}

// R + face: what the press does, with and without an enemy; a dropped aim leaves no D-pad state.
static void testWeaponPress() {
    using ui::WeaponPress;
    using ui::weaponPress;
    CHECK(weaponPress(false, false, true) == WeaponPress::PowerOn);
    CHECK(weaponPress(true, false, true) == WeaponPress::Aim);
    CHECK(weaponPress(true, true, true) == WeaponPress::PowerOff);   // double click
    CHECK(weaponPress(false, true, true) == WeaponPress::PowerOn);   // unpowered: always on first
    CHECK(weaponPress(false, false, false) == WeaponPress::PowerOn);
    CHECK(weaponPress(true, false, false) == WeaponPress::PowerOff);  // no enemy: never a silent no-op

    ui::TargetSet t;
    ui::HybridInput hi;
    ui::CommandQueue q;
    plat::InputState in{};
    hi.setTargeting(true);
    in.held = in.pressed = plat::BTN_R;
    hi.update(in, t, q);
    in.held = plat::BTN_R | plat::BTN_CROSS;
    in.pressed = plat::BTN_CROSS;
    hi.update(in, t, q);
    CHECK(q.count == 1 && q.items[0].type == ui::Cmd::ToggleWeapon && q.items[0].a == 0);
    hi.setTargeting(false);
    CHECK(!hi.targeting() && !hi.ownFocus());
}

// Cursor on the HUD's FTL button + X = Jump; it wins over a room underneath it.
static void testJumpButton() {
    ui::TargetSet t;
    ui::Target r;
    r.kind = ui::TargetKind::Room;
    r.id = 4;
    r.x = 180;
    r.y = 200;
    r.w = r.h = 60;
    t.add(r);
    ui::Target b;
    b.kind = ui::TargetKind::Button;
    b.id = ui::kButtonJump;
    b.x = 206;
    b.y = 226;
    b.w = 49;
    b.h = 28;
    b.priority = 5;
    t.add(b);
    ui::HybridInput hi;
    ui::CommandQueue q;
    hi.setCursor(230, 240);
    plat::InputState in{};
    in.held = in.pressed = plat::BTN_CROSS;
    hi.update(in, t, q);
    CHECK(q.count == 1 && q.items[0].type == ui::Cmd::Jump);
    q.clear();
    hi.setCursor(185, 205);  // room only
    in.held = 0;
    in.pressed = 0;
    in.released = plat::BTN_CROSS;
    hi.update(in, t, q);
    in.held = in.pressed = plat::BTN_CROSS;
    in.released = 0;
    hi.update(in, t, q);
    CHECK(q.count == 1 && q.items[0].type == ui::Cmd::RoomAction && q.items[0].a == 4);
}

// Beam direction pick: the nub points the beam (cursor on the line from the start), once it was centred.
static void testBeamStick() {
    ui::TargetSet t;
    ui::HybridInput hi;
    ui::CommandQueue q;
    plat::InputState in{};
    hi.setCursor(300, 100);
    hi.setTargeting(true);
    in.ax = 127;  // still held from moving to the start: ignored, the cursor stays
    hi.setBeamAim(true, 300, 100);
    hi.update(in, t, q);
    CHECK(hi.cursorX() == 300 && hi.cursorY() == 100 && !hi.beamStick());
    in.ax = 0;
    hi.update(in, t, q);
    in.ax = 0;
    in.ay = -127;  // straight up
    hi.update(in, t, q);
    CHECK(hi.beamStick() && fabsf(hi.cursorX() - 300) < 0.01f && fabsf(hi.cursorY() - (100 - 44)) < 0.01f);
    in.ax = 6;  // ~3 degrees off: no snapping, the beam follows it
    for (int i = 0; i < 30; ++i) hi.update(in, t, q);
    CHECK(hi.cursorX() > 301 && hi.cursorX() < 304);
    in.ax = 90;  // up-right ~35 degrees from up, follows (smoothed) and stays after release
    in.ay = -90;
    for (int i = 0; i < 30; ++i) hi.update(in, t, q);
    in.ax = in.ay = 0;
    hi.update(in, t, q);
    CHECK(fabsf((hi.cursorX() - 300) + (hi.cursorY() - 100)) < 0.1f && hi.cursorX() > 320);
    in.ax = 40;  // small push (below the aim threshold): no change, no free cursor drift
    const float x = hi.cursorX();
    hi.update(in, t, q);
    CHECK(hi.cursorX() == x);
    in.ax = 127;  // right, start near the screen edge: the radius shrinks to stay on screen
    in.ay = 0;
    hi.setBeamAim(true, 470, 100);
    for (int i = 0; i < 30; ++i) hi.update(in, t, q);
    CHECK(hi.cursorY() == 100 && hi.cursorX() > 470 && hi.cursorX() <= plat::kScreenW - 1);
    in.held = in.pressed = plat::BTN_CROSS;  // X off the enemy rooms confirms
    hi.update(in, t, q);
    CHECK(q.count == 1 && q.items[0].type == ui::Cmd::TargetRoom && q.items[0].a == -1);
    hi.setBeamStickEnabled(false);  // option off: the nub moves the cursor freely
    q.clear();
    in = plat::InputState{};
    in.ax = 127;
    hi.setCursor(400, 100);
    hi.update(in, t, q);
    CHECK(hi.cursorX() > 400 && !hi.beamStick());
    hi.setBeamStickEnabled(true);
    hi.setBeamAim(false);
    hi.setTargeting(false);
    in = plat::InputState{};
    in.ax = 127;  // normal cursor again
    hi.update(in, t, q);
    CHECK(hi.cursorX() > x || hi.cursorX() >= plat::kScreenW - 1);
}

int main() {
    testWeaponPress();
    testJumpButton();
    testBeamStick();
    testXml();
    testDpadSnap();
    testShipFocus();
    testSim();
    testCrewSlots();
    testCombat();
    testRun();
    testRunFixes();
    testShipScreen();
    testSectorTree();
    testMeta();
    testOwner();
    testProgression();
    testScore();
    testAdvanced();
    testAudioClock();
    testStr();
    testPcgReference();
    testRange();
    printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
