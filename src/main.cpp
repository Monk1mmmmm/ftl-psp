// Dev apps: ship viewer (default) and PAK texture viewer. SELECT switches.
//
// Ship viewer:
//   Hybrid controls (docs/controls.md). Dev: Select+L/R prev/next ship, Select tap = next screen.
//
// Texture viewer:
//   L/R        prev/next texture (hold to scroll)
//   Up/Down    prev/next folder
//   Triangle   zoom 1x / 2x / original size (x 1/0.375 = 1280x720 space)
//   Square     background: checker / black / white
//   Circle     filter linear/nearest
//   Nub        pan    Cross: reset pan
//   Start+Select quit
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <string>

#include "core/owner.h"
#include "core/pak.h"
#include "audio/audio.h"
#include "data/achievements.h"
#include "data/anims.h"
#include "data/blueprints.h"
#include "data/text_db.h"
#include "game/battle.h"
#include "data/events.h"
#include "data/names.h"
#include "game/achievements.h"
#include "game/enemy_gen.h"
#include "game/profile.h"
#include "game/run.h"
#include "game/ship_view.h"
#include "ui/run_ui.h"
#include "ui/credits.h"
#include "ui/score_ui.h"
#include "ui/hangar.h"
#include "gfx/debug_text.h"
#include "gfx/font.h"
#include "gfx/texture.h"
#include "gfx/texture_cache.h"
#include "gfx/button_icons.h"
#include "ui/hybrid_input.h"
#include "ui/power_hud.h"
#include "ui/settings.h"
#include "platform/platform.h"
#include "core/memstat.h"

namespace {

// Premultiplied color helper.
uint32_t rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    r = uint8_t(r * a / 255);
    g = uint8_t(g * a / 255);
    b = uint8_t(b * a / 255);
    return uint32_t(r) | (uint32_t(g) << 8) | (uint32_t(b) << 16) | (uint32_t(a) << 24);
}
// Hacked systems (docs/mechanics/hacking.md): the purple of the game's own hacked art.
constexpr uint32_t kHackPurple = 0xFFFD46CFu;  // rgba(207, 70, 253)

const core::Pak* g_sortPak;
int cmpByName(const void* a, const void* b) {
    const core::Pak& p = *g_sortPak;
    return strcmp(p.name(p.entry(*static_cast<const int*>(a))), p.name(p.entry(*static_cast<const int*>(b))));
}

size_t dirLen(const char* s) {
    const char* slash = strrchr(s, '/');
    return slash ? size_t(slash - s) : 0;
}

struct Viewer {
    core::Pak& pak;
    explicit Viewer(core::Pak& p) : pak(p) {}
    int* list = nullptr;
    int n = 0, cur = -1, loaded = -1;
    gfx::Texture tex;
    uint64_t loadUs = 0;
    int zoom = 0;  // 0=1x 1=2x 2=orig
    int bg = 0;
    bool linear = true;
    float panX = 0, panY = 0;
    int repeat = 0;
    gfx::QuadBatch batch;
    plat::InputState in;
    uint32_t fps = 0;

    bool init() {
        list = static_cast<int*>(malloc(sizeof(int) * pak.count()));
        for (int i = 0; i < pak.count(); ++i)
            if (pak.entry(i).type == core::PAK_TEX) list[n++] = i;
        g_sortPak = &pak;
        qsort(list, n, sizeof(int), cmpByName);
        cur = 0;
        return n > 0;
    }

    const char* curName() const { return pak.name(pak.entry(list[cur])); }

    void jumpDir(int dir) {
        const char* s = curName();
        size_t dl = dirLen(s);
        int i = cur;
        if (dir > 0) {
            while (i < n - 1) {
                ++i;
                const char* t = pak.name(pak.entry(list[i]));
                if (dirLen(t) != dl || strncmp(s, t, dl) != 0) break;
            }
        } else {
            // go to start of previous folder
            while (i > 0) {
                const char* t = pak.name(pak.entry(list[i - 1]));
                if (dirLen(t) != dl || strncmp(s, t, dl) != 0) break;
                --i;
            }
            if (i > 0) {
                --i;
                const char* p = pak.name(pak.entry(list[i]));
                size_t pl = dirLen(p);
                while (i > 0) {
                    const char* t = pak.name(pak.entry(list[i - 1]));
                    if (dirLen(t) != pl || strncmp(p, t, pl) != 0) break;
                    --i;
                }
            }
        }
        cur = i;
    }

    void update() {
        int step = 0;
        if (in.pressed & plat::BTN_R) step = 1, repeat = 0;
        if (in.pressed & plat::BTN_L) step = -1, repeat = 0;
        if (in.held & (plat::BTN_L | plat::BTN_R)) {
            if (++repeat > 20 && (repeat % 3) == 0) step = (in.held & plat::BTN_R) ? 1 : -1;
        }
        cur = (cur + step + n) % n;
        if (in.pressed & plat::BTN_DOWN) jumpDir(1);
        if (in.pressed & plat::BTN_UP) jumpDir(-1);
        if (in.pressed & plat::BTN_TRIANGLE) zoom = (zoom + 1) % 3;
        if (in.pressed & plat::BTN_SQUARE) bg = (bg + 1) % 3;
        if (in.pressed & plat::BTN_CIRCLE) linear = !linear;
        if (in.pressed & plat::BTN_CROSS) panX = panY = 0;
        panX -= in.ax / 32.0f;
        panY -= in.ay / 32.0f;

        if (loaded != cur) {
            gfx::freeTexture(tex);
            uint64_t t0 = plat::timeUs();
            gfx::loadTexture(pak, curName(), tex);
            loadUs = plat::timeUs() - t0;
            loaded = cur;
        }
    }

    void draw() {
        plat::beginFrame(bg == 2 ? rgba(255, 255, 255) : rgba(0, 0, 0));
        batch.clear();
        if (bg == 0) {
            for (int y = 0; y < plat::kScreenH; y += 8)
                for (int x = ((y / 8) & 1) * 8; x < plat::kScreenW; x += 16) batch.rect(x, y, 8, 8, rgba(48, 48, 56));
            batch.flush();
        }
        if (tex.valid()) {
            float z = zoom == 0 ? 1.0f : zoom == 1 ? 2.0f : 1.0f / tex.sx();
            float w = tex.w * z, h = tex.h * z;
            plat::Sprite sp{(plat::kScreenW - w) / 2 + panX, (plat::kScreenH - h) / 2 + panY, w, h, 0, 0,
                            float(tex.w), float(tex.h), 0xFFFFFFFF};
            plat::drawSprites(tex.handle, &sp, 1, linear);
        }
        const uint32_t white = rgba(240, 240, 240), hi = rgba(255, 200, 60);
        batch.rect(0, 0, plat::kScreenW, 22, rgba(0, 0, 0, 180));
        gfx::debugTextf(batch, 4, 3, hi, 1, "%d/%d %s", cur + 1, n, curName());
        if (tex.valid())
            gfx::debugTextf(batch, 4, 12, white, 1, "%ux%u (ORIG %ux%u) %s %uKB  LOAD %uMS  FREE %uKB  FPS %u  Z%s %s",
                            tex.w, tex.h, tex.origW, tex.origH, gfx::psmName(tex.psm), unsigned(tex.bytes / 1024),
                            unsigned(loadUs / 1000), unsigned(plat::freeMemBytes() / 1024), unsigned(fps),
                            zoom == 0 ? "1" : zoom == 1 ? "2" : "ORIG", linear ? "LIN" : "NEAR");
        else
            gfx::debugText(batch, 4, 12, "LOAD FAILED", rgba(255, 80, 80), 1);
        batch.flush();
        plat::endFrame();
    }
};

// ---- Language (docs/mechanics/language.md) ----
// The game's translations: data/text-<code>.xml over the English text, img/loc-<code>/ art, crew name
// lists, and for Japanese / Chinese fallback fonts made from the game's CJK fonts by the converter.
struct Language {
    const char* code;
    const char* name;  // in its own language
};
constexpr Language kLanguages[] = {
    {"en", "English"},  {"de", "Deutsch"},   {"es", "Espa\u00f1ol"}, {"fr", "Fran\u00e7ais"},
    {"it", "Italiano"}, {"pl", "Polski"},    {"pt", "Portugu\u00eas"},
    {"ru", "\u0420\u0443\u0441\u0441\u043a\u0438\u0439"},
    {"ja", "\u65e5\u672c\u8a9e"},          {"zh-Hans", "\u7b80\u4f53\u4e2d\u6587"},
};
constexpr int kLanguageCount = int(sizeof kLanguages / sizeof kLanguages[0]);

int languageIndex(const char* code) {
    for (int i = 0; i < kLanguageCount; ++i)
        if (!strcmp(kLanguages[i].code, code)) return i;
    return 0;
}

// What a language switch touches. Set up in main().
// CJK fallbacks come in three sizes so their characters fit the line pitch the UI uses with each
// game font: ~8 px capitals (9-10 px pitch), JustinFont10 (12 px), JustinFont12Bold (12+ px).
struct LanguageState {
    const core::Pak* pak = nullptr;
    data::TextDb* text = nullptr;
    data::NameDb* names = nullptr;
    data::AchievementDb* achievements = nullptr;
    static constexpr int kTiers = 3;
    gfx::Font* fonts[kTiers][4] = {};  // game fonts per tier: small, body, title
    gfx::Font cjk[kTiers];
    gfx::Font langNames;  // just the characters of "日本語" / "简体中文" (the language menu)
};
LanguageState g_lang;

// Fonts only (text is loaded separately at boot).
void applyLanguageFonts(const char* code) {
    LanguageState& L = g_lang;
    if (!L.pak) return;
    if (!L.langNames.valid()) L.langNames.load(*L.pak, "fonts/lang_names.font");
    static const char* const kJa[LanguageState::kTiers] = {"fonts/ja/misaki_gothic.font", "fonts/ja/mplus10.font",
                                                           "fonts/ja/mplus12.font"};
    static const char* const kZh[LanguageState::kTiers] = {"fonts/zh-Hans/black10.font", "fonts/zh-Hans/black11.font",
                                                           "fonts/zh-Hans/black12.font"};
    const char* const* src = !strcmp(code, "ja") ? kJa : !strcmp(code, "zh-Hans") ? kZh : nullptr;
    const gfx::Font* names = L.langNames.valid() ? &L.langNames : nullptr;
    for (int t = 0; t < LanguageState::kTiers; ++t) {
        L.cjk[t].unload();
        if (src) L.cjk[t].load(*L.pak, src[t]);
    }
    for (int t = 0; t < LanguageState::kTiers; ++t) {
        // A character the small font lacks comes from the next size up, then the language names.
        const gfx::Font* next = names;
        for (int u = LanguageState::kTiers - 1; u > t; --u)
            if (L.cjk[u].valid()) next = &L.cjk[u];
        L.cjk[t].setFallback(next);
        const gfx::Font* fb = L.cjk[t].valid() ? &L.cjk[t] : names;
        for (gfx::Font* f : L.fonts[t])
            if (f) f->setFallback(fb);
    }
}

// Switch the whole game: text, crew names, achievement names, translated art, fonts.
void applyLanguage(const char* code) {
    LanguageState& L = g_lang;
    if (!L.pak || !L.text) return;
    const uint64_t t0 = plat::timeUs();
    L.text->load(*L.pak, code);
    if (L.names) L.names->load(*L.pak, code);
    if (L.achievements) L.achievements->relabel(*L.text);
    gfx::TextureCache::setLanguage(code);
    applyLanguageFonts(code);
    plat::log("language: %s (%u ms, free %u KB)", code, unsigned((plat::timeUs() - t0) / 1000),
              unsigned(plat::freeMemBytes() / 1024));
}

struct ShipViewer {
    core::Pak& pak;
    data::Blueprints& bps;
    data::AnimDb& anims;
    data::TextDb& text;
    gfx::TextureCache cache;
    game::ShipView ship;  // rendering
    game::Ship sim;       // simulation
    game::Battle battle;
    // Aiming at the enemy ship: weapon (slot in `targeting`), beam end room, hack drone, teleport.
    // Recall = the teleporter's "teleport from" picked (X confirms, nothing to aim at).
    enum class Aim : uint8_t { None, Weapon, Beam2, Hack, Teleport, Mind, Recall };
    Aim aim = Aim::None;
    int targeting = -1;  // weapon slot being aimed
    int lastWeaponSlot = -1;     // double click on a weapon key powers it off
    uint64_t lastWeaponUs = 0;
    bool dblClickHinted = false;
    float ftlWarnT = 0;  // seconds left of the "WARNING! NO PILOT" text by the FTL button
    int aimRoom1 = -1;   // beam start room
    float beamX0 = 0, beamY0 = 0;  // beam start, enemy grid px (exact cursor point)
    game::ShipView enemyView;
    uint32_t texBudget = 8u << 20;  // texture cache trims to this at fight / ship changes (set from the heap)
    game::Ship enemy;
    data::ShipBlueprint enemyBp;  // generated instance (ShipView keeps a pointer to it)
    game::View eview;
    int enemyCur = 0, enemyLoaded = -1;
    int sector = 1;
    bool enemyOk = false;
    bool autoplay = false;  // AI controls the player ship too (dev / automated tests)
    int lastCrewCount = -1;
    // Run (M6). runMode false = combat sandbox (dev menu).
    const data::EventDb* events = nullptr;
    game::Run run;
    ui::RunUi runUi;
    bool runMode = true, runStarted = false;
    uint64_t runSeed = 1;
    float autoTimer = 0;
    float autoDelay = 0.4f;  // autoplay: seconds per overlay decision (FTLPSP_AUTODELAY for screenshots)

    // ---- Save / continue (game/run.h: checkpoints; docs/formats/save.md) ----
    // Saves go through the platform savedata (on the PSP the system utility: XMB Saved Data).
    // Slots: RUN = the autosave written at every checkpoint (CONTINUE), SLOT1..8 = the player's
    // own saves (Menu > Save game, main menu LOAD), PROFILE = unlocks and achievements. One
    // operation runs at a time across frames; pumpSaves() starts the next queued one.
    bool allowContinue = true;  // boot resumes the saved run (off for seeded test runs)
    bool saveEnabled = true;
    game::Run::Phase lastRunPhase = game::Run::Phase::Event;
    static constexpr const char* kRunSlot = "RUN";
    static constexpr const char* kProfileSlot = "PROFILE";
    static const char* const* loadSlots() {
        static const char* const k[] = {"RUN", "SLOT1", "SLOT2", "SLOT3", "SLOT4", "SLOT5", "SLOT6", "SLOT7", "SLOT8", nullptr};
        return k;
    }
    static const char* const* saveSlots() { return loadSlots() + 1; }
    // Tests: FTLPSP_SAVE / FTLPSP_PROFILE=<path> use plain files instead (synchronous).
    bool runFile() const { return getenv("FTLPSP_SAVE") != nullptr; }
    bool profileFile() const { return getenv("FTLPSP_PROFILE") != nullptr; }
    std::string runBlob;             // what the RUN slot holds ("" = no run)
    std::string runTitle, runDetail;  // its description in the save list
    std::string continueBlob;        // a save picked with LOAD, resumed by startRun()
    std::string profileBlob;         // queued profile write
    std::string listSaveBlob, listSaveTitle, listSaveDetail;
    bool legacyRun = false, legacyProfile = false;  // old run.sav / profile.sav to remove once saved
    bool profileFound = false;                      // the PROFILE slot existed at boot
    enum class SaveJob : uint8_t { None, RunRead, ProfileRead, RunWrite, RunDelete, ProfileWrite, ListLoad, ListSave };
    SaveJob saveJob = SaveJob::None;
    bool wantRunWrite = false, wantRunDelete = false, wantProfileWrite = false, wantListLoad = false, wantListSave = false;
    bool savesBusy() const {
        return saveJob != SaveJob::None || wantRunWrite || wantRunDelete || wantProfileWrite || wantListLoad || wantListSave;
    }
    // The game pauses while a list dialog is up (or about to be).
    bool saveDialogPending() const {
        return wantListLoad || wantListSave || saveJob == SaveJob::ListLoad || saveJob == SaveJob::ListSave;
    }
    const char* legacyPath(const char* name) const {
        static char p[256];
        snprintf(p, sizeof p, "%s%s", plat::dataDir(), name);
        return p;
    }
    const char* savePath() const {
        static char p[256];
        if (const char* e = getenv("FTLPSP_SAVE")) return e;
        snprintf(p, sizeof p, "%srun.sav", plat::dataDir());
        return p;
    }
    static bool writeFile(const char* path, const std::string& s) {
        FILE* f = fopen(path, "wb");
        if (!f) return false;
        const bool ok = fwrite(s.data(), 1, s.size(), f) == s.size();
        return fclose(f) == 0 && ok;
    }
    // "Kestrel Cruiser A - Sector 3" / difficulty, hull, scrap... (the save list and the XMB).
    void describeRun(std::string& title, std::string& detail) const {
        char t[128], d[256];
        int crew = 0;  // living own crew aboard (not boarders, not the dead awaiting removal)
        for (int i = 0; i < sim.crewCount(); ++i) crew += sim.crew(i).alive && sim.crew(i).trueOwner() == 0 && !sim.crew(i).traits.drone;
        snprintf(t, sizeof t, "%s %c - Sector %d", shipClassName(run.shipName), char('A' + game::Profile::layoutOf(run.shipName)),
                 run.sector);
        snprintf(d, sizeof d, "%s\n%s%s\nHull %d/%d  Scrap %d  Fuel %d\nCrew %d  Jumps %d", run.sectorTitle().c_str(),
                 game::Run::difficultyName(run.difficulty), run.advanced ? "" : " (AE content off)", sim.hull(), sim.hullMax(), run.scrap, run.fuel, crew,
                 run.jumps);
        title = t;
        detail = d;
    }
    bool startSave(SaveJob job, plat::SaveOp op, const char* slot, const std::string* data, const std::string& title,
                   const std::string& detail) {
        plat::SaveRequest r;
        r.op = op;
        if (op == plat::SaveOp::ListLoad) r.slots = loadSlots();
        else if (op == plat::SaveOp::ListSave) r.slots = saveSlots();
        else r.slot = slot;
        if (data) {
            r.data = data->data();
            r.size = uint32_t(data->size());
        }
        r.title = title.c_str();
        r.detail = detail.c_str();
        if (!plat::saveStart(r)) {
            plat::log("save: could not start op %d (%s)", int(op), slot ? slot : "list");
            return false;
        }
        saveJob = job;
        return true;
    }
    // Every frame: finish the running save operation, start the next queued one.
    void pumpSaves() {
        if (saveJob != SaveJob::None) {
            const plat::SaveStatus st = plat::saveStatus();
            if (st == plat::SaveStatus::Busy) return;
            const SaveJob job = saveJob;
            saveJob = SaveJob::None;
            finishSave(job, st);
        }
        static const std::string kNone;
        if (wantListLoad) {
            wantListLoad = false;
            if (!startSave(SaveJob::ListLoad, plat::SaveOp::ListLoad, nullptr, nullptr, kNone, kNone)) say("Could not open the save list");
        } else if (wantListSave) {
            wantListSave = false;
            if (!startSave(SaveJob::ListSave, plat::SaveOp::ListSave, nullptr, &listSaveBlob, listSaveTitle, listSaveDetail))
                say("Could not open the save list");
        } else if (wantRunDelete) {
            wantRunDelete = false;
            startSave(SaveJob::RunDelete, plat::SaveOp::Delete, kRunSlot, nullptr, kNone, kNone);
        } else if (wantRunWrite) {
            wantRunWrite = false;
            static std::string title;
            title = "Autosave: " + runTitle;
            if (!startSave(SaveJob::RunWrite, plat::SaveOp::Write, kRunSlot, &runBlob, title, runDetail))
                finishSave(SaveJob::RunWrite, plat::SaveStatus::Failed);
        } else if (wantProfileWrite) {
            wantProfileWrite = false;
            static const std::string title = "Profile", detail = "Unlocked ships and achievements.";
            if (!startSave(SaveJob::ProfileWrite, plat::SaveOp::Write, kProfileSlot, &profileBlob, title, detail))
                finishSave(SaveJob::ProfileWrite, plat::SaveStatus::Failed);
        }
    }
    void finishSave(SaveJob job, plat::SaveStatus st) {
        using S = plat::SaveStatus;
        uint32_t n = 0;
        const uint8_t* p = st == S::Done ? plat::saveData(&n) : nullptr;
        const std::string data = p ? std::string(reinterpret_cast<const char*>(p), n) : std::string();
        switch (job) {
            case SaveJob::RunRead:
                if (!data.empty()) runBlob = data;
                break;
            case SaveJob::ProfileRead:
                if (!data.empty() && profile.load(data)) {
                    profileFound = true;
                    plat::log("profile: %d achievements", profile.achievementCount());
                }
                break;
            case SaveJob::RunWrite:
                if (st != S::Done) {  // keep the progress in the old file next to the EBOOT
                    plat::log("save: savedata write failed, writing run.sav instead");
                    legacyRun = writeFile(legacyPath("run.sav"), runBlob) || legacyRun;
                } else if (legacyRun && remove(legacyPath("run.sav")) == 0) {
                    legacyRun = false;
                    plat::log("save: run.sav moved to savedata");
                }
                break;
            case SaveJob::RunDelete:
                if (legacyRun && remove(legacyPath("run.sav")) == 0) legacyRun = false;
                break;
            case SaveJob::ProfileWrite:
                if (st != S::Done) {
                    plat::log("save: savedata write failed, writing profile.sav instead");
                    legacyProfile = writeFile(legacyPath("profile.sav"), profileBlob) || legacyProfile;
                } else if (legacyProfile && remove(legacyPath("profile.sav")) == 0) {
                    legacyProfile = false;
                    plat::log("save: profile.sav moved to savedata");
                }
                break;
            case SaveJob::ListLoad:
                if (st == S::Done) {
                    if (game::Run::savedShip(data).empty()) {
                        say("That save is damaged or from another version");
                        break;
                    }
                    plat::log("save: loading slot %s", plat::saveSlot());
                    continueBlob = data;
                    title = menuOpen = false;
                    pageDepth = 0;
                    runMode = true;
                    runStarted = false;
                    allowContinue = true;  // startRun() resumes continueBlob
                    loaded = -1;
                } else if (st == S::NoData) {
                    say("No saved games");
                } else if (st == S::Failed) {
                    say("Could not load the save");
                }
                break;
            case SaveJob::ListSave:
                if (st == S::Done) say("Game saved");
                else if (st == S::Failed) say("Could not save the game");
                break;
            case SaveJob::None: break;
        }
    }
    // Boot: the profile and the autosave are read before the main menu (a few frames).
    void waitSaves() {
        for (int i = 0; i < 1200 && savesBusy(); ++i) {
            pumpSaves();
            plat::beginFrame(0xFF000000);
            plat::endFrame();
        }
    }
    void bootSaves() {
        static const std::string kNone;
        if (!runFile()) {
            if (startSave(SaveJob::RunRead, plat::SaveOp::Read, kRunSlot, nullptr, kNone, kNone)) waitSaves();
            if (runBlob.empty() && readFile(legacyPath("run.sav"), runBlob)) {  // from before savedata
                legacyRun = true;
                plat::log("save: importing run.sav");
                if (saveEnabled) wantRunWrite = true;  // described when it is resumed (title below)
                runTitle = shipClassName(game::Run::savedShip(runBlob));
            }
        } else {
            readFile(savePath(), runBlob);
        }
    }
    static bool readFile(const char* path, std::string& out) {
        FILE* f = fopen(path, "rb");
        if (!f) return false;
        char buf[4096];
        size_t n;
        out.clear();
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
        fclose(f);
        return !out.empty();
    }
    void writeSave() {
        run.saveReady = false;
        if (!saveEnabled) return;
        runBlob = run.saveBlob;
        describeRun(runTitle, runDetail);
        if (runFile()) {
            const bool w = writeFile(savePath(), runBlob);
            plat::log("save: %u bytes%s", unsigned(runBlob.size()), w ? "" : " (WRITE FAILED)");
            return;
        }
        wantRunWrite = true;  // pumpSaves() writes the latest checkpoint
        wantRunDelete = false;
    }
    void deleteSave() {
        runBlob.clear();
        if (!saveEnabled) return;
        if (runFile()) {
            if (remove(savePath()) == 0) plat::log("save: deleted (run over)");
            return;
        }
        wantRunWrite = false;
        wantRunDelete = true;
        plat::log("save: deleting the autosave (run over)");
    }
    // Resumes a saved run (the autosave, or a save picked with LOAD). False: no / bad save
    // (caller starts a new run).
    bool continueRun() {
        std::string blob = continueBlob.empty() ? runBlob : continueBlob;
        const bool picked = !continueBlob.empty();
        continueBlob.clear();
        if (!events || blob.empty()) return false;
        std::string shipBp = game::Run::savedShip(blob);
        int idx = -1;
        for (int i = 0; i < int(bps.playerShips().size()); ++i)
            if (bps.playerShips()[size_t(i)] == shipBp) idx = i;
        const data::ShipBlueprint* bp = idx >= 0 ? bps.ship(shipBp.c_str()) : nullptr;
        if (!bp) {
            plat::log("save: unusable (ship '%s')", shipBp.c_str());
            return false;
        }
        cur = loaded = idx;
        sim.setSide(0);
        ok = ship.load(pak, anims, bps, *bp, cache) && sim.init(*bp, ship.layout(), &bps);
        if (!ok || !run.restore(blob, bps, *events, text, &sim)) {
            ok = false;
            return false;
        }
        ship.syncWeapons(sim);
        power.layout(sim);
        battle.stop();
        enemyOk = false;
        aim = Aim::None;
        targeting = -1;
        runUi.mapOpen = false;
        runUi.wantNewRun = false;
        runMode = runStarted = true;
        lastCrewCount = -1;
        runSeed = run.seed() + 1;
        lastRunPhase = run.phase();
        ach.reset();
        // The resumed run becomes the autosave (CONTINUE), with a proper description.
        run.saveBlob = blob;
        writeSave();
        say(picked ? "Game loaded" : "Run continued");
        return true;
    }

    void startRun() {
        if (!runStarted && allowContinue && runMode) {
            allowContinue = false;
            if (continueRun()) return;
            loaded = cur;
        }
        allowContinue = false;
        const data::ShipBlueprint* bp = bps.ship(bps.playerShips()[size_t(cur)].c_str());
        if (!bp || !events) return;
        sim.setSide(0);
        sim.seedNames(runSeed);
        ok = ship.load(pak, anims, bps, *bp, cache) && sim.init(*bp, ship.layout(), &bps);
        if (!ok) return;
        // The hangar's choices: its crew names (once) and the ship's name (kept for RESTART).
        if (bp->name == newRunBp) {
            for (int i = 0; i < sim.crewCount() && i < int(newRunCrew.size()); ++i)
                if (!newRunCrew[size_t(i)].empty()) sim.crewMut(i).name = newRunCrew[size_t(i)];
            run.shipDisplayName = newRunShipName;
        } else {
            run.shipDisplayName.clear();
        }
        newRunCrew.clear();
        power.layout(sim);
        battle.stop();
        enemyOk = false;
        aim = Aim::None;
        targeting = -1;
        runUi.mapOpen = false;
        runUi.wantNewRun = false;
        runUi.newHighScore = false;
        run.shipName = bp->name;
        run.difficulty = settings ? settings->difficulty : game::Run::kNormal;
        if (const char* e = getenv("FTLPSP_DIFFICULTY")) run.difficulty = atoi(e);  // tests
        run.advanced = settings ? settings->advanced : true;
        if (const char* e = getenv("FTLPSP_ADVANCED")) run.advanced = atoi(e) != 0;  // tests
        run.start(bps, *events, text, &sim, runSeed++);
        if (const char* e = getenv("FTLPSP_LASTSTAND"))  // tests: start in sector 8
            if (atoi(e) != 0) run.devGotoFinal();
        if (const char* e = getenv("FTLPSP_EVENT")) run.devEvent(e);  // tests / screenshots: e.g. MERCENARY
        ach.reset();
        lastRunPhase = run.phase();
        runMode = runStarted = true;
        lastCrewCount = -1;
        // Tests / screenshots: FTLPSP_GAMEOVER=1|2 ends the first run at once (defeat / victory); the
        // end is handled next frame like a real one (records, credits).
        if (const char* e = getenv("FTLPSP_GAMEOVER")) {
            static bool done = false;
            if (!done && atoi(e) != 0) run.devEndRun(atoi(e) == 2);
            done = true;
        }
    }

    // Drops a pending aim (weapon, beam, hack, teleport, mind control).
    void cancelAim() {
        aim = Aim::None;
        targeting = -1;
    }
    // Teleporter options right now (charge aside): send = own crew standing in the teleporter room
    // and an enemy to send them to; recall = own crew aboard the enemy (FTL lets you retrieve them
    // whoever stands in the teleporter room).
    bool teleportCanSend() const {
        const int tr = sim.teleporterRoom();
        if (tr < 0 || !enemyOk) return false;
        for (int i = 0; i < sim.crewCount(); ++i) {
            const game::Crew& c = sim.crew(i);
            if (c.alive && !sim.hostile(c) && !c.traits.drone && !c.moving && c.room == tr) return true;
        }
        return false;
    }
    bool teleportCanRecall() const { return sim.teleporterRoom() >= 0 && battle.crewAway(0) > 0; }
    // Power HUD teleporter buttons: bit 0 = "teleport to" (top) lit, bit 1 = "teleport from"
    // (bottom) lit. While one is picked only that one is lit; otherwise each one that can be used.
    int teleportButtons() const {
        if (aim == Aim::Teleport) return 1;
        if (aim == Aim::Recall) return 2;
        return (teleportCanSend() ? 1 : 0) | (teleportCanRecall() ? 2 : 0);
    }
    // A weapon being aimed at the enemy (not a heal / repair / lockdown bomb, which aims at our own rooms).
    bool aimingEnemyWeapon() const {
        if ((aim != Aim::Weapon && aim != Aim::Beam2) || targeting < 0 || targeting >= int(sim.weapons().size()))
            return false;
        const data::WeaponBlueprint* w = sim.weapons()[size_t(targeting)].bp;
        return !w->support() && !w->lockdown;
    }
    // Moving on to crew / systems drops the selected weapon.
    void dropWeaponAim() {
        if (aimingEnemyWeapon()) cancelAim();
    }
    // Weapon slot that can't fire for lack of missiles.
    bool noAmmo(int slot) const {
        if (slot < 0 || slot >= int(sim.weapons().size())) return false;
        const int cost = sim.weapons()[size_t(slot)].bp->missiles;
        return cost > 0 && sim.missiles() < cost;
    }
    void warnAmmo(int slot) {
        if (noAmmo(slot)) say(text.get("warning_no_missiles"));
    }

    // Beacon hazard without a fight (wiki "Environmental Hazards"): it lasts while you stay at the
    // beacon, enemy or not, so it carries on after the fight and at beacons without a ship. Stops on the jump.
    int hazardJump = -1;
    void syncHazard() {
        const std::string& env = runMode ? run.environment() : std::string();
        const bool want = runMode && !enemyOk && !battle.active() && !run.fighting() && !env.empty() && env != "nebula" &&
                          run.phase() != game::Run::Phase::GameOver && run.phase() != game::Run::Phase::SectorSelect;
        if (want && !(battle.hazardOnly() && hazardJump == run.jumps && battle.environment() == env)) {
            battle.startHazard(&sim, run.seed() * 131 + uint64_t(run.jumps), env, run.environmentTarget(), &bps);
            hazardJump = run.jumps;
            plat::log("run: hazard %s continues (no enemy)", env.c_str());
        } else if (!want && battle.hazardOnly()) {
            battle.stop();
            sim.setIonStorm(false);
            hazardJump = -1;
        }
    }

    // Loads the encounter's enemy and starts the fight.
    void startRunCombat() {
        cancelAim();  // fleeing mid-aim can lead straight into the next fight
        enemyBp = run.enemyBlueprint();
        enemy.setSide(1);
        // New fight: drop art not used lately (the player ship's stays pinned). Nothing else keeps
        // texture pointers across frames here (effects are cleared).
        fx.clear();
        enemyView.releaseTextures();
        cache.trim(texBudget);
        enemyOk = enemyView.load(pak, anims, bps, enemyBp, cache) && enemy.init(enemyBp, enemyView.layout(), &bps);
        sim.resetForCombat();
        lastCrewCount = -1;
        floats.clear();
        wasDestroyed[1] = false;
        if (enemyOk) {
            run.applyEnemyStatus(enemy);
            battle.start(&sim, &enemy, run.seed() * 977 + uint64_t(run.jumps), &bps);
            battle.setDifficulty(run.difficulty);
            battle.setAi(0, autoplay);
            battle.setEnvironment(run.environment(), run.environmentTarget());
            battle.setPowerSurge(game::Battle::surgeForShip(enemyBp.name));
            if (!run.environment().empty()) plat::log("run: hazard %s", run.environment().c_str());
        }
        run.combatLoaded();
        if (enemyOk) preloadFightSounds();
        plat::log("run: combat vs %s (%s)", enemyBp.name.c_str(), enemyOk ? "ok" : "LOAD FAILED");
    }

    // Autoplay upgrades: the first step of the plan that still applies is bought once affordable
    // (keeping a scrap reserve for fuel); cheaper later steps wait for it.
    void autoUpgrade() {
        const int kReserve = 25;
        for (int guard = 0; guard < 8; ++guard) {
            int demand = 2;  // oxygen + medbay
            for (const game::SystemState& st : sim.systems())
                if (st.id == data::SYS_SHIELDS || st.id == data::SYS_ENGINES || st.id == data::SYS_WEAPONS) demand += st.capacity;
            struct Step { data::SystemId id; int to; };
            static const Step kPlan[] = {{data::SYS_SHIELDS, 4}, {data::SYS_ENGINES, 3}, {data::SYS_WEAPONS, 4},
                                         {data::SYS_SHIELDS, 6}, {data::SYS_ENGINES, 5}, {data::SYS_PILOT, 2},
                                         {data::SYS_WEAPONS, 6}, {data::SYS_SHIELDS, 8}};
            bool bought = false, waiting = false;
            if (sim.reactorBase() < demand && run.reactorCost() >= 0) {  // power what we have first
                if (run.scrap - run.reactorCost() < kReserve) return;
                bought = run.upgradeReactor();
            }
            for (const Step& s : kPlan) {
                if (bought || waiting) break;
                const game::SystemState* st = sim.system(s.id);
                if (!st || st->capacity >= s.to) continue;
                const int c = run.upgradeCost(s.id);
                if (c < 0) continue;
                if (run.scrap - c < kReserve) waiting = true;
                else bought = run.upgrade(s.id);
            }
            if (!bought) return;
            plat::log("auto: upgrade, scrap left %d", run.scrap);
        }
    }

    // Autoplay: drives dialogs / map / stores so whole runs can be tested hands-free.
    int autoDialog = -1;
    void autoRun(float dt) {
        if (run.dialogId != autoDialog) {  // a new dialog: give it the full delay
            autoDialog = run.dialogId;
            autoTimer = autoDelay;
        }
        autoTimer -= dt;
        if (autoTimer > 0) return;
        autoTimer = autoDelay;
        using P = game::Run::Phase;
        switch (run.phase()) {
            case P::Event:
                for (int i = 0; i < int(run.choices().size()); ++i)
                    if (!run.choices()[size_t(i)].disabled) {
                        run.choose(i);
                        break;
                    }
                break;
            case P::Store:
                if (run.fuel < 6) run.buy(0);  // fuel
                if (sim.hull() < sim.hullMax() - 5) for (int k = 0; k < 5; ++k) run.buy(3);
                run.leaveStore();
                break;
            case P::SectorSelect: run.pickSector(0); break;
            case P::Map: {
                // Repair before moving on: send idle crew to damaged rooms, wait while anything is broken.
                int jobs[64], nj = 0;
                for (const game::SystemState& st : sim.systems())
                    if (st.damage > 0 && nj < 64) jobs[nj++] = st.room;
                for (int y = -40; y < 40; ++y)
                    for (int x = -40; x < 40; ++x)
                        if (const game::TileState* t = sim.tile(x, y))
                            if ((t->fire > 0 || t->breach > 0) && nj < 64)
                                jobs[nj++] = sim.roomAtPoint((x + 0.5f) * data::kTile, (y + 0.5f) * data::kTile);
                // Intruders (event boarders, no enemy ship): everyone gangs up on the first one's room.
                if (sim.intruderCount() > 0) {
                    int ir = -1;
                    for (int i = 0; i < sim.crewCount() && ir < 0; ++i)
                        if (sim.crew(i).alive && sim.hostile(sim.crew(i))) ir = sim.crew(i).room;
                    for (int i = 0; i < sim.crewCount() && ir >= 0; ++i) {
                        const game::Crew& c = sim.crew(i);
                        if (!c.alive || sim.hostile(c) || c.moving || c.fighting || c.room == ir) continue;
                        int st0 = c.stationRoom;
                        if (sim.moveCrew(i, ir)) sim.crewMut(i).stationRoom = st0;
                    }
                }
                // Hurt crew heal first (if there is a working medbay).
                // A damaged medbay does not heal: then hurt crew repair it (and the rest) first.
                const game::SystemState* med0 = sim.system(data::SYS_MEDBAY);
                const game::SystemState* med = med0 && med0->power > 0 && med0->damage == 0 ? med0 : nullptr;
                for (int i = 0; i < sim.crewCount(); ++i) {
                    const game::Crew& c = sim.crew(i);
                    if (med && c.alive && !sim.hostile(c) && c.hp < c.traits.maxHp * 0.5f &&
                        c.room != med->room && !c.moving) {
                        int st0 = c.stationRoom;
                        if (sim.moveCrew(i, med->room)) sim.crewMut(i).stationRoom = st0;
                    }
                }
                for (int j = 0; j < nj; ++j) {
                    bool someone = false;
                    for (int i = 0; i < sim.crewCount(); ++i) someone |= sim.crew(i).alive && sim.crew(i).room == jobs[j];
                    if (someone) continue;
                    for (int i = 0; i < sim.crewCount(); ++i) {
                        const game::Crew& c = sim.crew(i);
                        if (!c.alive || sim.hostile(c) || c.moving || c.working) continue;
                        if (med && c.hp < c.traits.maxHp * 0.5f) continue;  // healing
                        int st0 = c.stationRoom;
                        if (sim.moveCrew(i, jobs[j])) sim.crewMut(i).stationRoom = st0;
                        break;
                    }
                }
                if (nj > 0 || sim.intruderCount() > 0) {
                    static int waitTicks = 0;
                    if (++waitTicks % 25 == 0) {
                        char b[200];
                        size_t k = 0;
                        for (int j = 0; j < nj && k < 150; ++j) k += size_t(snprintf(b + k, sizeof b - k, " %d", jobs[j]));
                        plat::log("auto: waiting for repairs, rooms%s, intruders %d, crew %d", b, sim.intruderCount(), sim.livingCrew());
                        for (int i = 0; i < sim.crewCount(); ++i) {
                            const game::Crew& c = sim.crew(i);
                            plat::log("auto:   crew %d r%d alive %d mv %d wk %d hp %.0f hostile %d pos %.0f,%.0f tile %d,%d dest %d,%d owner %d", i, c.room, c.alive, c.moving, c.working, c.hp, sim.hostile(c), c.x, c.y, c.tileX, c.tileY, c.destX, c.destY, int(c.owner));
                        }
                    }
                    break;
                }
                sim.returnToStations();
                autoUpgrade();
                if (run.atExit()) { run.openSectorSelect(); break; }
                if (run.fuel <= 0) { run.waitForRescue(); break; }
                const auto& bs = run.beacons();
                const game::Beacon& c = bs[size_t(run.current())];
                int best = -1;
                float bx = -1;
                for (int l : c.links) {
                    float score = bs[size_t(l)].x + (bs[size_t(l)].visited ? -0.5f : 0.0f) + (bs[size_t(l)].exit ? 1.0f : 0.0f);
                    if (score > bx) { bx = score; best = l; }
                }
                if (best >= 0) run.jump(best);
                break;
            }
            default: break;
        }
    }
    char toast[192] = "";
    float toastT = 0;
    void say(const char* msg, float secs = 2.0f) {
        snprintf(toast, sizeof toast, "%s", tl(msg));
        toastT = secs;
        plat::log("toast: %s", msg);
    }
    // k-th own crew member (selection shortcuts skip intruders), -1 if none.
    int ownCrew(int k) const {
        for (int i = 0; i < sim.crewCount(); ++i)
            if (!sim.hostile(sim.crew(i)) && k-- == 0) return i;
        return -1;
    }
    ui::PowerHud power;
    gfx::QuadBatch batch;
    plat::InputState in;
    int cur = 0, loaded = -1;
    bool ok = false, paused = false;
    float panX = 0, panY = 0;
    uint64_t loadUs = 0;
    uint32_t fps = 0;
    float t = 0;
    ui::HybridInput input;
    ui::TargetSet targets;
    ui::CommandQueue cmds;
    game::View view;
    gfx::Font* font = nullptr;       // UI (12 bold)
    gfx::Font* small = nullptr;      // hints (8)
    gfx::Font* outlined = nullptr;   // HL2: the original's outlined status words (FTL "CHARGING")
    gfx::ButtonIcons* icons = nullptr;
    ui::Settings* settings = nullptr;
    char lastCmd[64] = "";
    // Menu overlay
    // Menu: page stack. Main -> Settings -> Controls settings; Controls help page.
    enum class Page : uint8_t { Main, Settings, SettingsControls, Help, Dev, Achievements };
    bool menuOpen = false, controlsOpen = false;
    // Main menu (title screen) at boot and from Menu > Main menu. Its sub-pages (hangar, stats,
    // options) are the menu pages above, drawn over the title art.
    bool title = true, titleHasSave = false, quitRequested = false;
    // Scene label for the RAM profile (core::mem).
    const char* memScene() const {
        if (credits.running()) return "credits";
        if (scoreUi.isOpen()) return "stats";
        if (title) return hangar.isOpen() ? "hangar" : "title";
        if (!runMode || !run.active()) return "sandbox";
        switch (run.phase()) {
        case game::Run::Phase::Map: return runUi.mapOpen ? "map" : "beacon";
        case game::Run::Phase::Event: return "event";
        case game::Run::Phase::Combat: return "combat";
        case game::Run::Phase::Store: return "store";
        case game::Run::Phase::SectorSelect: return "sectors";
        case game::Run::Phase::GameOver: return "gameover";
        }
        return "run";
    }
    ui::Credits credits;  // end credits: after the flagship falls, and from the main menu
    ui::ScoreUi scoreUi;  // stats screen: game over / victory STATS, main menu STATS
    // Hangar (new run: choose the ship). Opened from the main menu's NEW GAME, the pause menu's
    // HANGAR and the game over HANGAR button; START begins the run with its choices.
    ui::Hangar hangar;
    std::string newRunBp, newRunShipName;  // the hangar's ship name, kept for RESTART with that ship
    std::vector<std::string> newRunCrew;   // the hangar's crew names, used by the next startRun()
    void openHangar() {
        const int n = int(bps.playerShips().size());
        std::string bp = runMode && run.active() ? run.shipName : !newRunBp.empty() ? newRunBp
                         : n > 0 && cur >= 0 && cur < n ? bps.playerShips()[size_t(cur)] : std::string();
        hangar.open(bp);
    }
    // Every frame while the hangar is open (it has the whole screen).
    void updateHangar() {
        const ui::Hangar::Result r = hangar.update(in);
        if (hangar.sound) {
            sfx(hangar.sound);
            hangar.sound = nullptr;
        }
        if (r == ui::Hangar::Result::Back) {
            hangar.close();  // back to the main menu / pause menu underneath
        } else if (r == ui::Hangar::Result::Start) {
            const int idx = shipIndex(hangar.chosen());
            if (idx < 0) return;
            newRunBp = hangar.chosen();
            newRunShipName = hangar.shipName();
            newRunCrew = hangar.crewNames();
            hangar.close();
            cur = idx;
            runMode = true;
            loaded = -1;
            menuOpen = false;
            pageDepth = 0;
            title = false;          // from the main menu: New Game
            allowContinue = false;  // a new run replaces the saved one
            runStarted = true;      // startRun() via loaded != cur, no continue attempt
        }
    }
    // The ship's own name: as given in the hangar, else the blueprint's ("The Kestrel").
    std::string runShipName() const {
        if (!run.shipDisplayName.empty()) return run.shipDisplayName;
        const data::ShipBlueprint* sb = bps.ship(run.shipName.c_str());
        return sb && !sb->nameId.empty() ? text.get(sb->nameId.c_str()) : sb ? sb->nameText : run.shipName;
    }
    // The run just ended: score lists, session and crew records (docs/mechanics/score.md).
    void recordRunEnd() {
        runUi.newHighScore = false;
        if (run.devSkipped) return;  // developer skips leave no records
        run.updateCrewBest();
        game::ScoreEntry e;
        e.bp = run.shipName;
        e.shipName = runShipName();
        e.score = run.score();
        e.sector = run.sector;
        e.difficulty = run.difficulty;
        e.victory = run.won();
        e.advanced = run.advanced;
        const game::RunStats& st = run.stats;
        const int session[game::Profile::kSessionRecs] = {st.shipsDefeated, st.beaconsExplored, st.scrapCollected, st.crewHired};
        runUi.newHighScore = profile.recordRun(e, session) == 0;
        for (int k = 0; k < game::CrewBest::kCount; ++k) {
            const game::CrewBest& b = run.crewBest[k];
            if (b.value > 0) profile.recordCrew(k, game::CrewRecord{b.name, b.race, b.female, b.value});
        }
        saveProfile();
    }
    void openScores(bool fromRun) {
        ui::ScoreUi::Session s;
        if (fromRun) {
            s.valid = true;
            s.ships = run.stats.shipsDefeated;
            s.beacons = run.stats.beaconsExplored;
            s.scrap = run.stats.scrapCollected;
            s.crew = run.stats.crewHired;
            s.score = run.score();
        }
        scoreUi.open(fromRun ? run.shipName : std::string(), s);
    }
    // Game over / victory dialog buttons (RunUi::endAction); RESTART goes through wantNewRun.
    void handleEndAction() {
        const int a = runUi.endAction;
        runUi.endAction = ui::RunUi::kEndNone;
        switch (a) {
            case ui::RunUi::kEndStats: openScores(true); break;
            case ui::RunUi::kEndHangar:
                enterTitle();
                openHangar();
                break;
            case ui::RunUi::kEndMainMenu: enterTitle(); break;
            case ui::RunUi::kEndQuit: quitRequested = true; break;
            default: break;
        }
    }
    void openCredits(bool victory) {
        std::vector<std::string> crew;
        if (victory) crew = run.finalCrew;
        if (victory && crew.empty())  // FTLPSP_GAMEOVER=2: there was no last stage
            for (int i = 0; i < sim.crewCount(); ++i) {
                const game::Crew& c = sim.crew(i);
                if (c.alive && c.trueOwner() == 0 && !c.traits.drone && !c.name.empty()) crew.push_back(c.name);
            }
        credits.start(pak, text, victory, victory ? runShipName() : "", crew);
    }
    int titleSel = 1;
    Page pageStack[6] = {};
    int pageSel[6] = {};
    int pageDepth = 0;
    int pauseFocus = 0, pauseAch = 0;  // pause menu: 0 buttons, 1 the ship achievement icons (pauseAch)
    // The current (or chosen) ship's three achievements, for the pause menu.
    std::vector<const data::AchievementDef*> pauseShipAch() const {
        if (!achDb) return {};
        const std::string bp = runMode && run.active() ? run.shipName
                             : cur >= 0 && cur < int(bps.playerShips().size()) ? bps.playerShips()[size_t(cur)] : "";
        const int fam = game::Profile::familyOf(bp);
        if (fam < 0) return {};
        return achDb->forShip(game::Profile::family(fam).base);
    }
    int controlsScroll = 0;
    int controlsMax = 1 << 20;  // scroll limit: set by drawControls (content height - visible height)
    int wantMode = 0;  // dev: 1 textures, 2 fonts
    // D-pad mode cue: flash all targets of the new mode + toast for a moment after switching.
    int lastDpadMode = 0;
    int lastRoom = 0;  // last hovered room (dev hazard actions)
    float modeFlash = 0;

    ShipViewer(core::Pak& p, data::Blueprints& b, data::AnimDb& a, data::TextDb& tx)
        : pak(p), bps(b), anims(a), text(tx), cache(p) {
        power.scanArt(pak);
        scanTargetArt();
    }

    // Placed-target art for weapon aims: the game's own crosshair images found by name (a
    // "crosshair" + "placed" image outside img/mouse/, a green / friendly one for heal and repair
    // bombs on our ship), else the aiming cursor's crosshair. Logged as "targetart:".
    // targetArtNum[k]: the numbered placed-target art for weapon k+1 (img/misc/crosshairs_placed<k+1>.png
    // in the game data: the reticle with the weapon's number drawn in), empty if missing.
    std::string targetArt, targetArtOwn, targetArtNum[4];
    void scanTargetArt() {
        int best = 0, bestOwn = 0;
        for (int i = 0; i < pak.count(); ++i) {
            const char* raw = pak.name(pak.entry(i));
            std::string n(raw);
            for (char& ch : n) ch = char(ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch);
            if (n.compare(0, 4, "img/") != 0 || n.find("crosshair") == std::string::npos ||
                n.compare(0, 10, "img/mouse/") == 0 || n.find(".png") == std::string::npos)
                continue;
            const bool placed = n.find("placed") != std::string::npos;
            {
                const size_t p = n.rfind("placed");
                const char d = p != std::string::npos && p + 6 < n.size() ? n[p + 6] : 0;
                if (d >= '1' && d <= '4' && n.compare(p + 7, std::string::npos, ".png") == 0) {
                    targetArtNum[d - '1'] = raw;
                    continue;
                }
            }
            const bool green = n.find("green") != std::string::npos || n.find("friend") != std::string::npos;
            const bool odd = n.find("select") != std::string::npos || n.find("hover") != std::string::npos ||
                             n.find("invalid") != std::string::npos;
            const int sc = 10 + placed * 4 - odd * 6;
            auto take = [&](int& b, std::string& out) {
                if (sc > b || (sc == b && (n.size() < out.size() || (n.size() == out.size() && raw < out)))) {
                    b = sc;
                    out = raw;
                }
            };
            if (green) take(bestOwn, targetArtOwn);
            else take(best, targetArt);
        }
        if (targetArt.empty()) targetArt = targetArtNum[0].empty() ? "img/mouse/mouse_crosshairs_valid.png" : targetArtNum[0];
        int nums = 0;
        for (const std::string& a : targetArtNum) nums += !a.empty();
        plat::log("targetart: %s own=%s numbered=%d", targetArt.c_str(), targetArtOwn.empty() ? "(tinted)" : targetArtOwn.c_str(),
                  nums);
    }

    // Combat layout (PSP): player ship centered in the left ~62% of the screen, enemy ship in a
    // panel on the right. Both at world scale 0.375 (PC layout scaled).
    static constexpr int kEnemyPanelX = 300, kEnemyPanelY = 24, kEnemyPanelW = 176, kEnemyPanelH = 196;
    // Screen rect of a ship's view (projectile legs are only drawn inside their view).
    struct Rc {
        float x0, y0, x1, y1;
        bool has(float x, float y) const { return x >= x0 && x < x1 && y >= y0 && y < y1; }
        // Distance from (x,y) along unit (dx,dy) to the rect's edge.
        float exitDist(float x, float y, float dx, float dy) const {
            float L = 1000.0f;
            if (dx > 0.001f) L = fminf(L, (x1 - x) / dx);
            if (dx < -0.001f) L = fminf(L, (x0 - x) / dx);
            if (dy > 0.001f) L = fminf(L, (y1 - y) / dy);
            if (dy < -0.001f) L = fminf(L, (y0 - y) / dy);
            return fmaxf(L, 0.0f);
        }
    };
    static constexpr Rc kPlayerRc{0, 0, float(kEnemyPanelX), float(plat::kScreenH)};
    static constexpr Rc kEnemyRc{float(kEnemyPanelX), float(kEnemyPanelY), float(kEnemyPanelX + kEnemyPanelW),
                                 float(kEnemyPanelY + kEnemyPanelH)};
    void computeView() {
        view.scale = 0.375f;
        float x0, y0, x1, y1;
        ship.bounds(x0, y0, x1, y1);
        float cx = enemyOk ? 150.0f : plat::kScreenW / 2.0f;
        view.ox = floorf(cx - (x0 + x1) / 2 * view.scale + panX);
        view.oy = floorf(plat::kScreenH / 2 - 8 - (y0 + y1) / 2 * view.scale + panY);
        if (enemyOk) {
            eview.scale = 0.375f;
            enemyView.bounds(x0, y0, x1, y1);
            float fit = fminf(kEnemyPanelW / ((x1 - x0) * 0.375f), kEnemyPanelH / ((y1 - y0) * 0.375f));
            if (fit < 1.0f) eview.scale *= fit;  // big enemies (bosses) shrink to fit the panel
            eview.ox = floorf(kEnemyPanelX + kEnemyPanelW / 2 - (x0 + x1) / 2 * eview.scale);
            eview.oy = floorf(kEnemyPanelY + kEnemyPanelH / 2 - (y0 + y1) / 2 * eview.scale);
        }
    }

    // ---- Sensor vision (docs/mechanics/sensors.md; render only) ----
    // Effective level 1: all own rooms visible, else only rooms with own crew. 2: enemy interior
    // visible, else only enemy rooms where our crew are. 3: enemy weapon charge. 4: enemy power.
    // Manning adds one level (so 4 needs a manned level 3). Nebulas and hacking blind (0); the
    // flagship limits sensors to 2.
    int sensorLevel() const {
        static const char* force = getenv("FTLPSP_SENSORS");  // tests / screenshots: force the level
        if (force) return atoi(force);
        if (runMode && run.active() && run.inNebula()) return 0;
        const game::SystemState* s = sim.system(data::SYS_SENSORS);
        if (!s || s->hacked > 0) return 0;
        int p = s->power < s->usable() ? s->power : s->usable();
        if (p <= 0) return 0;
        if (s->manned && !s->hackAttached) ++p;  // a hacking drone removes the manning bonus
        if (p > 2 && enemyOk && enemyBp.name.compare(0, 5, "BOSS_") == 0) p = 2;
        return p;
    }
    static void hiddenRooms(const game::Ship& sh, std::vector<char>& out) {
        const data::ShipLayout& L = sh.layout();
        out.assign(size_t(L.roomCount), 1);
        for (int c = 0; c < sh.crewCount(); ++c) {
            const game::Crew& cr = sh.crew(c);
            if (!cr.alive || cr.owner != 0) continue;
            const data::Room* in = L.room(cr.room);
            const bool slug = cr.race == "slug";
            for (int i = 0; i < L.roomCount; ++i) {
                const data::Room& r = L.rooms[i];
                if (r.id == cr.room || (slug && in && roomsTouch(*in, r))) out[size_t(i)] = 0;
            }
        }
    }
    // Share at least one tile edge (door or not).
    static bool roomsTouch(const data::Room& a, const data::Room& b) {
        const int ox = (a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w) - (a.x > b.x ? a.x : b.x);
        const int oy = (a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h) - (a.y > b.y ? a.y : b.y);
        return (ox == 0 && oy > 0) || (oy == 0 && ox > 0);
    }
    // A living Slug of ours (either ship) or the Lifeform Scanner shows enemy lifeforms on both
    // ships, whatever the sensors do (nebula, hacked, destroyed). Not drones.
    bool lifeSense() const {
        if (sim.hasAugment("LIFE_SCANNER")) return true;
        for (int k = 0; k < (enemyOk ? 2 : 1); ++k) {
            const game::Ship& sh = k ? enemy : sim;
            for (int c = 0; c < sh.crewCount(); ++c)
                if (sh.crew(c).alive && sh.crew(c).owner == 0 && sh.crew(c).race == "slug") return true;
        }
        return false;
    }
    // A cloaked enemy hides from it unless we have crew aboard (wiki "Systems", Cloaking).
    bool enemyLifeSense() const {
        if (!lifeSense()) return false;
        if (!enemy.cloaked()) return true;
        for (int c = 0; c < enemy.crewCount(); ++c)
            if (enemy.crew(c).alive && enemy.crew(c).owner == 0) return true;
        return false;
    }
    std::vector<char> visTmp;
    void updateVision() {
        static const std::vector<char> kAll;
        const int lvl = sensorLevel();
        ship.setLifeforms(lifeSense());
        enemyView.setLifeforms(enemyOk && enemyLifeSense());
        if (lvl >= 1) ship.setHiddenRooms(kAll);
        else {
            hiddenRooms(sim, visTmp);
            ship.setHiddenRooms(visTmp);
        }
        if (!enemyOk) return;
        // Cloaked enemy: no view of its interior except rooms our crew are in (wiki "Cloaking").
        if (lvl >= 2 && !enemy.cloaked()) enemyView.setHiddenRooms(kAll);
        else {
            hiddenRooms(enemy, visTmp);
            enemyView.setHiddenRooms(visTmp);
        }
    }

    // Sensors 4: power pips under each enemy system icon, one per installed bar (green = powered,
    // grey = unpowered, blue = ionized, red = damaged; powered bars purple during our hack pulse).
    // onlyHacked: just the system our hacking drone sits on (shown at any sensor level).
    void drawEnemyPower(bool onlyHacked) {
        for (const game::SystemState& s : enemy.systems()) {
            float wx, wy;
            if (onlyHacked && !s.hackAttached && !s.sabotaged) continue;  // our boarders see what they break
            if (s.capacity <= 0 || !enemyView.roomCenter(s.room, wx, wy)) continue;
            const int usable = s.usable();
            const int on = s.subsystem ? usable : s.power < usable ? s.power : usable;
            const int pitch = s.capacity > 5 ? 2 : 3;  // long bars stay inside a 2-tile room
            const int w = s.capacity * pitch - 1;
            const int x = int(eview.sx(wx)) - w / 2, y = int(eview.sy(wy)) + 5;
            const uint32_t onCol = s.hacked > 0 ? kHackPurple : rgba(110, 230, 90);
            batch.rect(x - 1, y - 1, w + 2, 5, rgba(0, 0, 0, 220));
            for (int i = 0; i < s.capacity; ++i) {
                const uint32_t col = i >= s.capacity - s.damage ? rgba(240, 60, 50)
                                     : i >= s.capacity - s.damage - s.ionLost() ? rgba(90, 150, 255)
                                     : i < on ? onCol : rgba(110, 110, 120);
                batch.rect(x + i * pitch, y, pitch - 1, 3, col);
                // Repair progress: the first damaged pip fills bottom-up.
                if (s.damage > 0 && i == s.capacity - s.damage && s.repairProgress > 0) {
                    const int h = int(3 * s.repairProgress + 0.5f);
                    batch.rect(x + i * pitch, y + 3 - h, pitch - 1, h, rgba(110, 230, 90));
                }
                // Sabotage progress: the last working pip turns red top-down (the repair fill reversed).
                if (s.sabotaged && s.damage < s.capacity && i == s.capacity - s.damage - 1 && s.damageAcc > 0) {
                    const int h = int(3 * (s.damageAcc < 1.0f ? s.damageAcc : 1.0f) + 0.5f);
                    batch.rect(x + i * pitch, y, pitch - 1, h, rgba(240, 60, 50));
                }
            }
        }
        batch.flush();
    }

    // Ion timer ring around the icon of each ionized enemy system room (visible at any sensor
    // level). Drawn before the power pips so those stay on top.
    void drawEnemyIon() {
        for (const game::SystemState& s : enemy.systems()) {
            float wx, wy;
            if (s.ion <= 0 || !enemyView.roomCenter(s.room, wx, wy)) continue;
            ui::drawIonBadge(cache, batch, int(floorf(eview.sx(wx) + 0.5f)), int(floorf(eview.sy(wy) + 0.5f)),
                             s.ionTimer / ui::kIonBarTime, false);
        }
    }

    // Enemy weapon charge (sensors 3, or our hacking drone on the enemy weapons at any level): a small
    // bar beside each weapon's art on the hull, on the side away from the hull centre; vertical (fills
    // upwards) for barrels pointing up, horizontal (fills rightwards) for barrels pointing right.
    // Grey = unpowered, yellow = charging, green = ready, purple = hacked (the pulse drains the charge).
    void drawEnemyCharge() {
        const auto& ws = enemy.weapons();
        const game::SystemState* wsys = enemy.system(data::SYS_WEAPONS);
        const bool hacked = wsys && wsys->hacked > 0;
        float hcx, hcy;
        enemyView.hullCenter(hcx, hcy);
        const float cx = eview.sx(hcx), cy = eview.sy(hcy);
        for (int i = 0; i < int(ws.size()); ++i) {
            float x, y, w, h;
            bool rot;
            if (!enemyView.weaponRect(eview, i, x, y, w, h, rot)) continue;
            const game::WeaponState& wp = ws[size_t(i)];
            const uint32_t col = hacked ? kHackPurple : !wp.powered ? rgba(110, 110, 120)
                                 : wp.charged() ? rgba(90, 230, 90) : rgba(240, 200, 60);
            const float f = fmaxf(0.0f, fminf(1.0f, wp.chargeFrac()));
            const int len = int(fmaxf(8.0f, fminf(14.0f, rot ? w : h)));
            if (!rot) {  // barrel up: vertical bar left or right of the art
                const int bx = x + w / 2 < cx ? int(x) - 5 : int(x + w) + 1;
                const int by = int(y + h / 2) - len / 2 - 1;
                const int fh = int(float(len) * f + 0.5f);
                batch.rect(bx, by, 4, len + 2, rgba(0, 0, 0, 220));
                batch.rect(bx + 1, by + 1, 2, len, rgba(50, 55, 60));
                batch.rect(bx + 1, by + 1 + len - fh, 2, fh, col);
            } else {  // barrel right: horizontal bar above or below the art
                const int by = y + h / 2 < cy ? int(y) - 5 : int(y + h) + 1;
                const int bx = int(x + w / 2) - len / 2 - 1;
                batch.rect(bx, by, len + 2, 4, rgba(0, 0, 0, 220));
                batch.rect(bx + 1, by + 1, len, 2, rgba(50, 55, 60));
                batch.rect(bx + 1, by + 1, int(float(len) * f + 0.5f), 2, col);
            }
        }
        batch.flush();
    }

    // ---- Visual effects (render only, not part of the sim) ----
    struct Fx {
        const data::Anim* a = nullptr;
        const gfx::Texture* tex = nullptr;
        int cols = 1, rows = 1, side = 0;
        float gx = 0, gy = 0, t = 0;
        bool flash = false;  // shield hit ripple
    };
    std::vector<Fx> fx;
    // Floating combat text over the target ship (img/numbers): MISS on a dodge / stray shot, the
    // hull damage of a hit (Text_N_L digits), RESIST when Rock Plating negates it.
    struct FloatText {
        int side = 0, amount = 0;
        float gx = 0, gy = 0, t = 0;
        enum Kind { Miss, Resist, Damage } kind = Miss;
    };
    std::vector<FloatText> floats;
    static constexpr float kFloatLife = 1.2f;  // s (UNVERIFIED, docs/mechanics/combat.md "Floating text")
    void spawnFloat(int side, float gx, float gy, FloatText::Kind k, int amount = 0) {
        if (floats.size() >= 24) return;
        FloatText f;
        f.side = side;
        f.gx = gx;
        f.gy = gy;
        f.kind = k;
        f.amount = amount;
        floats.push_back(f);
    }
    bool wasDestroyed[2] = {false, false};
    uint32_t fxRng = 12345;
    int fxRand(int n) {
        fxRng = fxRng * 1103515245u + 12345u;
        return n > 0 ? int((fxRng >> 16) % uint32_t(n)) : 0;
    }

    void spawnFx(int side, float gx, float gy, const char* anim, float delay = 0) {
        if (fx.size() >= 48) return;
        Fx f;
        f.side = side;
        f.gx = gx;
        f.gy = gy;
        f.t = -delay;
        if (!anim) {
            f.flash = true;
        } else {
            f.tex = animTex(anim, f.a, f.cols, f.rows);
            if (!f.tex || !f.a) return;
        }
        fx.push_back(f);
    }

    static const char* explosionFor(const data::WeaponBlueprint* bp, int r) {
        // explosion_big3's later frames are wider than their 64 px cell, so the source art itself is
        // cut flat on both sides; random / destruction explosions use big1 and big2 only.
        static const char* kRandom[] = {"explosion_big1", "explosion_big2"};
        if (!bp) return "explosion1";
        if (bp->explosion == "explosion_random") return kRandom[r % 2];
        if (!bp->explosion.empty()) return bp->explosion.c_str();
        if (bp->kind == data::WeaponType::Missile || bp->kind == data::WeaponType::Bomb) return "explosion_missile1";
        if (bp->ion > 0) return "explosion_small_ion";
        return "explosion1";
    }

    void collectFx() {
        using E = game::Battle::Event;
        for (const E& e : battle.events()) {
            if (e.kind == E::HullHit) spawnFx(e.side, e.gx, e.gy, explosionFor(e.bp, fxRand(3)));
            if (e.kind == E::Miss) spawnFloat(e.side, e.gx, e.gy, FloatText::Miss);
            else if (e.kind == E::HullHit && e.resist) spawnFloat(e.side, e.gx, e.gy, FloatText::Resist);
            else if (e.kind == E::HullHit && e.amount > 0) spawnFloat(e.side, e.gx, e.gy, FloatText::Damage, e.amount);
            else if (e.kind == E::ShieldHit) spawnFx(e.side, e.gx, e.gy, nullptr);
            else if (e.kind == E::ShotDown) spawnFx(e.side, e.gx, e.gy, explosionFor(e.bp, fxRand(3)));  // defense drone kill
            // Sounds: weapon launch at the shooter, hits / misses at the target (player left, enemy right).
            if (!audio) continue;
            const float pan = e.side == 0 ? -0.4f : 0.5f;
            if (e.kind == E::AsbLock) sfx("environWarning");
            else if (e.kind == E::SolarFlare) sfx("solarFlare");
            else if (e.kind == E::Pulsar) sfx("pulsar");
            else if (e.kind == E::Boarded && e.side == 0) {  // intruders arrive on our ship: teleport + alarm
                sfx("teleport", pan);
                sfx("warning");
                say("INTRUDERS DETECTED!", 2.5f);
            }
            if (!e.bp) continue;
            if (e.kind == E::Fired || e.kind == E::Hazard) audio->playOne(e.bp->launchSounds, pan);
            else if (e.kind == E::HullHit) audio->playOne(e.bp->hitShipSounds, pan);
            else if (e.kind == E::ShieldHit) audio->playOne(e.bp->hitShieldSounds, pan);
            else if (e.kind == E::Miss) audio->playOne(e.bp->missSounds, pan);
        }
        // Ship destroyed: a chain of big explosions over its rooms (then ShipView shows the gibs).
        for (int s = 0; s < 2; ++s) {
            game::Ship& sh = s ? enemy : sim;
            if (s == 1 && !enemyOk) continue;
            bool d = sh.destroyed();
            if (d && !wasDestroyed[s]) {
                sfx(fxRand(2) ? "explosion1" : "explosion3", s == 0 ? -0.4f : 0.5f);
                sfx("explosion2", s == 0 ? -0.4f : 0.5f);
            }
            if (d && !wasDestroyed[s])
                for (int k = 0; k < 8; ++k) {
                    float x, y;
                    if (!sh.roomCenterPx(sh.randomRoom(), x, y)) continue;
                    static const char* kBig[] = {"explosion_big1", "explosion_big2"};
                    spawnFx(s, x + float(fxRand(30) - 15), y + float(fxRand(30) - 15), kBig[fxRand(2)], float(k) * 0.15f);
                }
            wasDestroyed[s] = d;
        }
    }

    void tickFx(float dt) {
        size_t n = 0;
        for (size_t i = 0; i < floats.size(); ++i) {
            floats[i].t += dt;
            if (floats[i].t < kFloatLife) floats[n++] = floats[i];
        }
        floats.resize(n);
        size_t k = 0;
        for (size_t i = 0; i < fx.size(); ++i) {
            Fx& f = fx[i];
            f.t += dt;
            float dur = f.flash ? 0.3f : (f.a->time > 0 ? f.a->time : 0.5f);
            if (f.t < dur) fx[k++] = f;
        }
        fx.resize(k);
    }

    // Floating text: rises from the impact point and fades out over its life (motion UNVERIFIED).
    // Art is converted at 0.5 (UI dir): drawn at stored size, x2 in the zoomed view.
    void drawFloats() {
        for (const FloatText& f : floats) {
            if (f.side == 1 && !enemyOk) continue;
            game::ShipView& sv = f.side == 0 ? ship : enemyView;
            const game::View& v = f.side == 0 ? view : eview;
            const float k = v.scale >= 0.7f ? 2.0f : 1.0f;
            const float life = f.t / kFloatLife;
            const float x = v.sx(sv.gridToWorldX(f.gx)), y = v.sy(sv.gridToWorldY(f.gy)) - 14.0f * k * life - 4.0f * k;
            const int a = life < 0.5f ? 255 : int(255.0f * (1.0f - life) * 2.0f);
            if (a <= 0) continue;
            const uint32_t tint = uint32_t(a) * 0x01010101u;
            auto put = [&](const char* path, float cx) {
                const gfx::Texture* t = cache.get(path);
                if (!t) return;
                const float w = float(t->w) * k, h = float(t->h) * k;
                plat::Sprite sp{floorf(cx - w / 2 + 0.5f), floorf(y - h / 2 + 0.5f), w, h, 0, 0, float(t->w), float(t->h), tint};
                plat::drawSprites(t->handle, &sp, 1, false);
            };
            if (f.kind == FloatText::Miss) put("img/numbers/text_miss.png", x);
            else if (f.kind == FloatText::Resist) put("img/numbers/text_resist.png", x);
            else {
                char d[8];
                const int nd = snprintf(d, sizeof d, "%d", f.amount > 99 ? 99 : f.amount);
                const float step = 8.0f * k;  // glyphs are ~16 px wide in a 64 px cell (original size)
                for (int i = 0; i < nd; ++i) {
                    char path[40];
                    snprintf(path, sizeof path, "img/numbers/Text_%c_L.png", d[i]);
                    put(path, x + (float(i) - float(nd - 1) * 0.5f) * step);
                }
            }
        }
    }

    void drawFx() {
        for (const Fx& f : fx) {
            if (f.t < 0) continue;
            if (f.side == 1 && !enemyOk) continue;
            game::ShipView& sv = f.side == 0 ? ship : enemyView;
            const game::View& v = f.side == 0 ? view : eview;
            float x = v.sx(sv.gridToWorldX(f.gx)), y = v.sy(sv.gridToWorldY(f.gy));
            float ecx, ecy, ea, eb;
            if (f.flash && sv.shieldEllipse(ecx, ecy, ea, eb)) {
                // Shield impact: white crescent along the bubble around the hit, glowing inwards,
                // plus a bright spot at the impact; fades over 0.3 s (approximation of the original).
                const Rc& rc = f.side == 0 ? kPlayerRc : kEnemyRc;
                const float life = 1.0f - f.t / 0.3f;
                if (life <= 0) continue;
                const float cx = v.sx(ecx), cy = v.sy(ecy), a = ea * v.scale, b = eb * v.scale;
                const float phi0 = atan2f((y - cy) / b, (x - cx) / a);
                const float span = 0.55f, step = 1.6f / (a > b ? a : b);
                for (int ring = 0; ring < 3; ++ring) {
                    const float k = 1.0f - 0.035f * float(ring);
                    for (float d = -span; d <= span; d += step) {
                        const float w = 1.0f - fabsf(d) / span;  // brightest at the impact
                        const int al = int(230.0f * life * w * w * (1.0f - 0.3f * float(ring)));
                        if (al <= 4) continue;
                        const float px = cx + cosf(phi0 + d) * a * k, py = cy + sinf(phi0 + d) * b * k;
                        if (!rc.has(px, py)) continue;
                        batch.rect(int(px), int(py), 2, 2, rgba(235, 245, 255, al));
                    }
                }
                const int al = int(255.0f * life);
                if (rc.has(x, y)) {
                    batch.rect(int(x) - 2, int(y) - 2, 5, 5, rgba(255, 255, 255, al));
                    batch.rect(int(x) - 1, int(y) - 3, 3, 7, rgba(255, 255, 255, al));
                    batch.rect(int(x) - 3, int(y) - 1, 7, 3, rgba(255, 255, 255, al));
                }
                batch.flush();
                continue;
            }
            if (f.flash) {  // no ellipse in the layout: expanding blue ripple
                float r = 3 + f.t * 30;
                int a = int(220 * (1.0f - f.t / 0.3f));
                uint32_t c = rgba(120, 190, 255, a > 0 ? a : 0);
                batch.rect(int(x - r), int(y - r), int(2 * r), 1, c);
                batch.rect(int(x - r), int(y + r), int(2 * r), 1, c);
                batch.rect(int(x - r), int(y - r), 1, int(2 * r), c);
                batch.rect(int(x + r), int(y - r), 1, int(2 * r) + 1, c);
                batch.flush();
                continue;
            }
            const float k = v.scale >= 0.7f ? 2.0f : 1.0f;
            float fu = float(f.tex->w) / f.cols, fv = float(f.tex->h) / f.rows;
            int len = f.a->length > 0 ? f.a->length : 1;
            float dur = f.a->time > 0 ? f.a->time : 0.5f;
            int frame = int(f.t / dur * len);
            if (frame >= len) frame = len - 1;
            int col = f.a->x + frame, row = f.rows - 1 - f.a->y;
            float w = fu * k, h = fv * k;
            // Fade over the last 40 %: several sheets (explosion1, big2) have late frames whose
            // smoke touches the cell edge, which reads as a hard vertical cut at full opacity.
            const float life = f.t / dur;
            int al = life < 0.6f ? 255 : int(255.0f * (1.0f - (life - 0.6f) / 0.4f));
            al = al < 0 ? 0 : al;
            plat::Sprite sp{floorf(x - w / 2), floorf(y - h / 2), w, h, col * fu, row * fv, (col + 1) * fu, (row + 1) * fv,
                            uint32_t(al) * 0x01010101u};
            plat::drawSprites(f.tex->handle, &sp, 1, false);
        }
    }

    // Autoplay diagnostics: one line per ship every 5 s.
    void logBattle() {
        for (int s = 0; s < 2; ++s) {
            const game::Ship& sh = s ? enemy : sim;
            char w[160] = "";
            size_t n = 0;
            for (const game::WeaponState& ws : sh.weapons())
                n += size_t(snprintf(w + n, sizeof w - n, " %s:%s%.0f%%t%d", ws.bp->name.c_str(), ws.powered ? "P" : "-",
                                     ws.chargeFrac() * 100, ws.targetRoom));
            char d[96] = "";
            size_t m = 0;
            for (const game::DroneState& ds : sh.drones())
                m += size_t(snprintf(d + m, sizeof d - m, " %s:%s%s", ds.bp->name.c_str(), ds.deployed ? "D" : "-", ds.powered ? "P" : "-"));
            plat::log("t=%.0f %s hull %d/%d sh %d/%d ev %d crew %d intr %d react %d/%d |%s |%s", t, s ? "ENEMY " : "PLAYER",
                      sh.hull(), sh.hullMax(), sh.shieldLayers(), sh.shieldMax(), sh.evasion(), sh.nativeCount(),
                      sh.intruderCount(), sh.reactorFree(), sh.reactorMax(), w, d);
            char sy[256] = "";
            size_t k = 0;
            for (const game::SystemState& st : sh.systems())
                k += size_t(snprintf(sy + k, sizeof sy - k, " %.4s:%d/%d/%d-d%d-i%d%s", data::systemName(st.id), st.power, st.want,
                                     st.capacity, st.damage, st.ion, st.manned ? "M" : ""));
            char cr[200] = "";
            size_t q = 0;
            for (int i = 0; i < sh.crewCount() && q < sizeof cr - 24; ++i) {
                const game::Crew& c = sh.crew(i);
                if (!c.alive) continue;
                q += size_t(snprintf(cr + q, sizeof cr - q, " r%d/s%d%s%s%s%.0f", c.room, c.stationRoom, c.moving ? "m" : "",
                                     c.working ? "w" : "", c.fighting ? "f" : "", c.hp));
            }
            const game::Battle::SideStats& bs = battle.stats(s);
            plat::log("      sys%s | crew%s | dodged %d/%d", sy, cr, bs.evaded, bs.evadeRolls);
        }
    }

    // Player crew the player can give orders to (not intruders, not mind controlled either way).
    bool orderable(int i) const {
        const game::Crew& c = sim.crew(i);
        return c.alive && !sim.hostile(c) && !c.mind;
    }
    // Player mind control on a room of ship `onShip` (0 own, 1 enemy).
    void mindAt(int onShip, int room) {
        aim = Aim::None;
        targeting = -1;
        if (onShip == 1 && sensorLevel() < 2 && !enemyLifeSense()) {  // needs sight of the room (own crew there counts)
            bool seen = false;
            for (int i = 0; i < enemy.crewCount(); ++i) seen |= enemy.crew(i).alive && enemy.crew(i).owner == 0 && enemy.crew(i).room == room;
            if (!seen) {
                say("Mind control: can't see into that room");
                return;
            }
        }
        using M = game::Battle::MindResult;
        switch (battle.mindControl(0, onShip, room)) {
            case M::Ok: say("Mind control!"); sfx("mindControl"); break;
            case M::Freed: say("Crewman freed from mind control"); sfx("mindControl"); break;
            case M::NotReady: say("Mind control not ready"); break;
            case M::NoTarget: say("No enemy crew to control there"); break;
            case M::Shielded: say("Blocked by the enemy's Zoltan shield"); break;
        }
    }

    // Our Crystal boarder in an enemy room (a ready one if any), -1 none. Boarders can't be selected.
    // Our crew aboard the enemy that take orders (boarding drones and mind-controlled crew don't).
    bool boardOrderable(int i) const {
        if (!enemyOk || i < 0 || i >= enemy.crewCount()) return false;
        const game::Crew& c = enemy.crew(i);
        return c.alive && c.owner == 0 && !c.mind && !c.traits.drone;
    }
    int boarderRoom() const {
        for (int i = 0; enemyOk && i < enemy.crewCount(); ++i)
            if (boardOrderable(i)) return enemy.crew(i).room;
        return -1;
    }
    // X on an enemy room (no aim): move the selected boarders there, else select (cycle) ours in it.
    void boardRoomAction(int room) {
        bool any = false;
        for (int i = 0; i < enemy.crewCount(); ++i) any |= enemyView.selected(i) && boardOrderable(i);
        if (any) {
            for (int i = 0; i < enemy.crewCount(); ++i)
                if (enemyView.selected(i) && boardOrderable(i)) enemy.moveCrew(i, room);
            enemyView.clearSelection();
            return;
        }
        static int lastPick = -1;
        const int n = enemy.crewCount();
        int pick = -1;
        for (int k = 1; k <= n && pick < 0; ++k) {
            const int i = (lastPick + k + n) % n;
            if (boardOrderable(i) && enemy.crew(i).room == room) pick = i;
        }
        if (pick < 0) return;
        ship.clearSelection();
        enemyView.setSelected(pick, true);
        lastPick = pick;
    }

    int crystalBoarder(int room) const {
        int pick = -1;
        for (int i = 0; enemyOk && i < enemy.crewCount(); ++i) {
            const game::Crew& c = enemy.crew(i);
            if (!c.alive || c.owner != 0 || c.mind || c.race != "crystal" || c.room != room) continue;
            if (pick < 0 || c.lockdownCd < enemy.crew(pick).lockdownCd) pick = i;
        }
        return pick;
    }

    // Crystal lockdown: on an enemy room, our boarder there; else all selected Crystals, else the
    // one under the cursor (crew or room).
    void crewPower(int hoverCrew, int hoverRoom) {
        if (hoverCrew == -2) {
            const int b = crystalBoarder(hoverRoom);
            if (b >= 0) {
                say(enemy.crystalLockdown(b) ? text.get("button_lockdown") : "Not Ready: Lockdown power charging");
                return;
            }
            hoverCrew = hoverRoom = -1;  // nobody of ours there: the selected crew still can
        }
        bool anySel = false;
        for (int i = 0; i < sim.crewCount(); ++i) anySel |= ship.selected(i) && orderable(i) && sim.crew(i).race == "crystal";
        int found = 0, fired = 0;
        for (int i = 0; i < sim.crewCount(); ++i) {
            if (!orderable(i) || sim.crew(i).race != "crystal") continue;
            if (anySel ? !ship.selected(i) : i != hoverCrew && sim.crew(i).room != hoverRoom) continue;
            ++found;
            if (sim.crystalLockdown(i)) ++fired;
            if (!anySel && fired) break;  // one is enough for a hovered room
        }
        if (fired) say(text.get("button_lockdown"));
        else say(found ? "Not Ready: Lockdown power charging" : "Select a Crystal crew member");
    }

    bool aimingLockdown() const {
        return aim == Aim::Weapon && targeting >= 0 && targeting < int(sim.weapons().size()) &&
               sim.weapons()[size_t(targeting)].bp->lockdown;
    }

    void apply(const ui::Command& c) {
        snprintf(lastCmd, sizeof lastCmd, "%s %d", ui::cmdName(c.type), c.a);
        plat::log("cmd %s", lastCmd);
        switch (c.type) {
            case ui::Cmd::TogglePause: paused = !paused; break;
            case ui::Cmd::OpenMenu:
                menuOpen = true;
                controlsOpen = false;
                pageDepth = 1;
                pageStack[0] = Page::Main;
                pageSel[0] = 0;
                break;
            case ui::Cmd::OpenShip:
                if (runMode && run.active() && (run.phase() == game::Run::Phase::Map || run.phase() == game::Run::Phase::Combat)) {
                    run.toast.clear();
                    runUi.openShip();
                }
                break;
            case ui::Cmd::BoardFocus:
                dropWeaponAim();
                ship.clearSelection();
                for (int i = 0; i < enemy.crewCount(); ++i) enemyView.setSelected(i, boardOrderable(i));
                say("Boarders selected: X on an enemy room moves them, L: back to your ship");
                break;
            case ui::Cmd::SelectCrew: {
                // b: 0 = k-th own crew (shortcut), 1 = add k-th own crew, 2 = direct crew index (cursor)
                int i = c.b == 2 ? c.a : ownCrew(c.a);
                if (i < 0 || i >= sim.crewCount() || !orderable(i)) break;
                dropWeaponAim();  // moving on to crew: the weapon is deselected
                enemyView.clearSelection();
                if (c.b != 1) ship.clearSelection();
                ship.setSelected(i, true);
                break;
            }
            case ui::Cmd::SelectAllCrew:
                dropWeaponAim();
                enemyView.clearSelection();
                for (int i = 0; i < sim.crewCount(); ++i) ship.setSelected(i, orderable(i));
                break;
            case ui::Cmd::Deselect:
                if (aim == Aim::Beam2) {  // back from the direction pick to the start pick
                    aim = Aim::Weapon;
                    break;
                }
                ship.clearSelection();
                enemyView.clearSelection();
                targeting = -1;
                aim = Aim::None;
                break;
            case ui::Cmd::ToggleWeapon: {
                // R+face: see ui::weaponPress.
                auto& ws = sim.weapons();
                if (c.a >= int(ws.size())) break;
                const uint64_t nowUs = plat::timeUs();
                const bool dbl = lastWeaponSlot == c.a && nowUs - lastWeaponUs < ui::kDoubleClickUs;
                lastWeaponSlot = c.a;
                lastWeaponUs = nowUs;
                const ui::WeaponPress press = ui::weaponPress(ws[size_t(c.a)].powered, dbl, enemyOk);
                if (press == ui::WeaponPress::PowerOff) lastWeaponSlot = -1;  // a third press starts over
                if (press == ui::WeaponPress::PowerOff) {
                    sim.setWeaponPowered(c.a, false);
                    sim.setWeaponTarget(c.a, -1);
                    targeting = -1;
                } else if (press == ui::WeaponPress::PowerOn && !sim.setWeaponPowered(c.a, true)) {
                    say("Not enough power for weapon");
                    break;
                } else {
                    targeting = enemyOk ? c.a : -1;
                }
                aim = targeting >= 0 ? Aim::Weapon : Aim::None;
                if (!enemyOk) {  // nothing to aim at: say what the press did
                    const data::WeaponBlueprint* w = ws[size_t(c.a)].bp;
                    char m[80];
                    snprintf(m, sizeof m, tl("%s: power %s"),
                             !w->shortId.empty() ? text.get(w->shortId.c_str()) : w->name.c_str(),
                             press == ui::WeaponPress::PowerOff ? tl("off") : tl("on"));
                    say(m);
                }
                if (press != ui::WeaponPress::PowerOff) warnAmmo(c.a);
                if (press == ui::WeaponPress::PowerOn && enemyOk && !dblClickHinted) {  // cue, once per session
                    dblClickHinted = true;
                    say("Tip: press a weapon key twice quickly to power it off");
                }
                break;
            }
            case ui::Cmd::TargetRoom:
                switch (aim) {
                    case Aim::Weapon:
                        if (targeting >= 0 && sim.weapons()[size_t(targeting)].bp->support()) {
                            say("Aim this bomb at a room on your own ship");
                            return;
                        }
                        if (targeting >= 0 && sim.weapons()[size_t(targeting)].bp->kind == data::WeaponType::Beam) {
                            aimRoom1 = c.a;
                            if (!cursorOnEnemy(beamX0, beamY0) || enemy.roomAtPoint(beamX0, beamY0) != c.a)
                                enemy.roomCenterPx(c.a, beamX0, beamY0);  // cursor not exactly in the room: its centre
                            aim = Aim::Beam2;
                            say(settings && !settings->nubBeamAim ? "Beam: aim the direction, X to confirm"
                                                                                  : "Beam: point the nub (or D-pad to a room), X to confirm");
                            return;
                        }
                        sim.setWeaponTarget(targeting, c.a);
                        warnAmmo(targeting);
                        break;
                    case Aim::Beam2: {
                        float cx, cy, ex, ey;
                        cursorOnEnemy(cx, cy);
                        const data::WeaponBlueprint* bw = sim.weapons()[size_t(targeting)].bp;
                        game::Ship::beamEnd(beamX0, beamY0, cx, cy, float(bw->length > 0 ? bw->length : 45), ex, ey);
                        sim.setBeamTarget(targeting, beamX0, beamY0, ex, ey, aimRoom1);
                        break;
                    }
                    case Aim::Hack:
                        say(battle.launchHack(0, c.a) ? "Hacking drone launched" : "Can't hack that (needs a system room + drone part)");
                        break;
                    case Aim::Mind: mindAt(1, c.a); return;
                    case Aim::Teleport: {
                        int n = battle.teleportSend(0, c.a);
                        if (n) sfx("teleport");
                        char m[48];
                        snprintf(m, sizeof m, n ? tl("Teleported %d crew") : tl("Teleport failed"), n);
                        say(m);
                        break;
                    }
                    case Aim::None: boardRoomAction(c.a); return;
                    case Aim::Recall: return;  // X goes to Cmd::TeleportRecall
                }
                aim = Aim::None;
                targeting = -1;
                break;
            case ui::Cmd::ToggleAutofire:
                sim.setAutofire(!sim.autofire());
                sfx(sim.autofire() ? "autofireOn" : "autofireOff");
                say(sim.autofire() ? "Autofire ON" : "Autofire OFF");
                break;
            case ui::Cmd::ToggleDrone: {
                const auto& ds = sim.drones();
                if (c.a >= int(ds.size())) break;
                bool on = !ds[size_t(c.a)].powered;
                if (!sim.setDronePowered(c.a, on))
                    say(sim.droneParts() <= 0 && !ds[size_t(c.a)].deployed ? text.get("warning_no_drones")
                                                                           : "Not enough drone power");
                break;
            }
            case ui::Cmd::Cloak:
                if (!sim.system(data::SYS_CLOAKING)) say("No cloaking system");
                else if (!sim.activateCloak()) say("Cloak not ready");
                else sfx("cloak");
                break;
            case ui::Cmd::Battery:
                if (!sim.system(data::SYS_BATTERY)) say("No backup battery");
                else if (!sim.activateBattery()) say("Battery not ready");
                else sfx("batteryStart");
                break;
            case ui::Cmd::Hack:
                if (!sim.system(data::SYS_HACKING)) say("No hacking system");
                else if (battle.hackAttached(0)) say(battle.hackPulse(0) ? "Hack pulse!" : "Hacking not charged");
                else if (battle.hackInFlight(0)) say("Hacking drone in flight");
                else if (enemyOk && sim.droneParts() <= 0) say(text.get("warning_no_drones"));
                else if (enemyOk) {
                    aim = Aim::Hack;
                    say("Hack: pick an enemy system room");
                }
                break;
            case ui::Cmd::TeleportSend: {
                // Hotkey: picks "teleport to" or "teleport from", whichever can be used (send first);
                // pressed again it cycles to the other one when both can.
                if (sim.teleporterRoom() < 0) { say("No teleporter"); break; }
                const bool canSend = teleportCanSend(), canRecall = teleportCanRecall();
                if (!sim.systemReady(data::SYS_TELEPORTER)) {
                    say("Teleporter not charged");
                    break;
                }
                const bool toRecall = aim == Aim::Teleport || !canSend;
                if (toRecall && canRecall) {
                    cancelAim();
                    aim = Aim::Recall;
                    say(canSend ? "Teleport from: X to retrieve crew, again for teleport to" : "Teleport from: X to retrieve crew");
                } else if (canSend) {
                    cancelAim();
                    aim = Aim::Teleport;
                    say(canRecall ? "Teleport to: pick an enemy room, again for teleport from" : "Teleport to: pick an enemy room");
                } else {
                    say("Move crew into the teleporter room first");
                }
                break;
            }
            case ui::Cmd::TeleportRecall: {
                if (aim != Aim::Recall) break;
                cancelAim();
                const int n = battle.teleportRecall(0);
                if (n) sfx("teleport");
                char m[48];
                snprintf(m, sizeof m, n ? tl("Retrieved %d crew") : tl("Teleport failed"), n);
                say(m);
                break;
            }
            case ui::Cmd::ReturnToStations:
                sim.returnToStations();
                say("Crew returning to stations");
                break;
            case ui::Cmd::SaveStations:
                sim.saveStations();
                say("Crew stations saved");
                if (runMode && run.active() && run.phase() == game::Run::Phase::Map) run.snapshot();
                break;
            case ui::Cmd::MindControl:
                if (!sim.system(data::SYS_MIND)) say("No mind control system");
                else if (!enemyOk || !battle.active()) say("Mind control: no fight");
                else if (!sim.systemReady(data::SYS_MIND)) say("Mind control not ready");
                else {
                    aim = Aim::Mind;
                    say("Mind control: pick a room with enemy crew (either ship)");
                }
                break;
            case ui::Cmd::Jump:
                if (!runMode) say("Star map: start a run (Menu > New run)");
                else if (run.phase() == game::Run::Phase::Combat && !sim.ftlReady()) say("FTL drive still charging");
                else if (run.active() && !sim.pilotReady()) {  // no jump without the pilot on his seat
                    ftlWarnT = 4.0f;
                    sfx("warning");
                    say("NO PILOT: man the pilot's seat to jump");
                } else runUi.mapOpen = true;
                break;
            case ui::Cmd::MoveCrew:
            case ui::Cmd::RoomAction: {
                bool any = false;
                if (aim == Aim::Mind) {  // mind control on our own ship: free our crew / take a boarder
                    mindAt(0, c.a);
                    break;
                }
                if (aim == Aim::Weapon && targeting >= 0 &&
                    (sim.weapons()[size_t(targeting)].bp->support() || sim.weapons()[size_t(targeting)].bp->lockdown)) {
                    sim.setWeaponTarget(targeting, c.a, -1, true);  // heal / repair / lockdown bomb on our own room
                    warnAmmo(targeting);
                    aim = Aim::None;
                    targeting = -1;
                    break;
                }
                for (int i = 0; i < sim.crewCount(); ++i) any |= ship.selected(i) && orderable(i);
                if (any) {
                    for (int i = 0; i < sim.crewCount(); ++i)
                        if (ship.selected(i) && orderable(i)) sim.moveCrew(i, c.a);
                    ship.clearSelection();
                } else if (c.type == ui::Cmd::RoomAction) {
                    // select next crew member in this room (cycles on repeated presses)
                    static int lastPick = -1;
                    int n = sim.crewCount(), pick = -1;
                    for (int k = 1; k <= n && pick < 0; ++k) {
                        int i = (lastPick + k + n) % n;
                        if (orderable(i) && sim.crew(i).room == c.a) pick = i;
                    }
                    if (pick >= 0) {
                        enemyView.clearSelection();
                        ship.setSelected(pick, true);
                        lastPick = pick;
                    }
                }
                break;
            }
            case ui::Cmd::CrewPower: crewPower(c.a, c.b); break;
            case ui::Cmd::ToggleDoor:
                if (!sim.toggleDoor(c.a)) {
                    say("Door system offline");
                    break;
                }
                sfx(sim.doorOpen(c.a) ? "doorOpen" : "doorClose");
                break;
            case ui::Cmd::OpenAllDoors:
                if (!sim.setAllDoors(true)) {
                    say("Door system offline");
                    break;
                }
                sfx("doorOpen");
                break;
            case ui::Cmd::CloseAllDoors:
                if (!sim.setAllDoors(false)) {
                    say("Door system offline");
                    break;
                }
                sfx("doorClose");
                break;
            case ui::Cmd::PowerUp:
                dropWeaponAim();  // moving on to systems: the weapon is deselected
                sfx(sim.powerUp(data::SystemId(c.a)) ? "powerUpSystem" : "powerUpFail");
                break;
            case ui::Cmd::PowerDown:
                dropWeaponAim();
                sfx(sim.powerDown(data::SystemId(c.a)) ? "powerDownSystem" : "powerUpFail");
                break;
            default: break;  // other commands need the sim (M4+)
        }
    }

    void update() {
        const int n = int(bps.playerShips().size());
        if (n == 0) return;
        tickAudio(1.0f / 60.0f);
        pumpSaves();
        if (saveDialogPending()) return;  // the system save dialog is up: everything waits
        if (scoreUi.isOpen()) {  // stats screen (O closes)
            scoreUi.update(in);
            return;
        }
        if (runUi.endAction != ui::RunUi::kEndNone) {
            handleEndAction();
            return;
        }
        if (credits.running()) {  // X held = fast forward, O / Start = skip
            const bool skip = in.pressed & (plat::BTN_CIRCLE | plat::BTN_START);
            if (skip) credits.finish();
            else credits.update(1.0f / 60.0f, in.held & plat::BTN_CROSS);
            return;
        }
        if (hangar.isOpen()) {
            updateHangar();
            return;
        }
        if (title) {
            if (menuOpen) updateMenu();
            else updateTitle();
            if (toastT > 0) toastT -= 1.0f / 60.0f;
            return;
        }
        // Dev: Select + L/R = previous/next ship.
        if (in.held & plat::BTN_SELECT) {
            if (in.pressed & plat::BTN_R) cur = (cur + 1) % n;
            if (in.pressed & plat::BTN_L) cur = (cur + n - 1) % n;
        }
        if (loaded != cur && runMode && events) {
            ship.releaseTextures();  // reloaded by startRun
            cache.trim(texBudget);
            uint64_t t0 = plat::timeUs();
            startRun();
            loadUs = plat::timeUs() - t0;
            loaded = cur;
        }
        if (loaded != cur) {
            // Keep shared art (icons, interiors, crew, doors) across ships; evict LRU above budget.
            ship.releaseTextures();
            cache.trim(texBudget);
            uint64_t t0 = plat::timeUs();
            const data::ShipBlueprint* bp = bps.ship(bps.playerShips()[cur].c_str());
            sim.setSide(0);
            ok = bp && ship.load(pak, anims, bps, *bp, cache) && sim.init(*bp, ship.layout(), &bps);
            aim = Aim::None;
            targeting = -1;
            enemyLoaded = -1;  // restart the fight with the new ship
            if (ok) power.layout(sim);
            loadUs = plat::timeUs() - t0;
            loaded = cur;
        }
        if (menuOpen) {
            updateMenu();
            if (toastT > 0) toastT -= 1.0f / 60.0f;
            return;
        }
        input.setCursorSpeed(settings ? settings->cursorPxPerFrame() : 1.5f);
        input.setBeamStickEnabled(!settings || settings->nubBeamAim);
        if (runMode && events) {
            if (!runStarted || runUi.wantNewRun) startRun();
            {  // checkpoints: back on the map, ship-screen changes, jumps (Run::snapshot)
                using P = game::Run::Phase;
                if (run.phase() == P::Map && lastRunPhase != P::Map) run.snapshot();
                if (run.phase() == P::GameOver) {
                    run.saveReady = false;
                    if (lastRunPhase != P::GameOver) {
                        deleteSave();
                        recordRunEnd();
                        if (run.won() && !run.devSkipped) {  // flagship destroyed: unlock chain, Crystal, achievements
                            profile.victory(run.shipName);
                            // "Beat the boss on Easy / Normal". A win on a harder difficulty also
                            // counts for the easier ones (UNVERIFIED: the original may not).
                            profile.award("ACH_WIN_EASY");
                            if (run.difficulty >= game::Run::kNormal) profile.award("ACH_WIN_NORMAL");
                            plat::log("run: victory with %s", run.shipName.c_str());
                            openCredits(true);  // the credits roll before the victory panel
                        }
                    }
                }
                lastRunPhase = run.phase();
                if (run.saveReady) writeSave();
            }
            if (run.shipChanged) {
                ship.syncWeapons(sim);
                power.layout(sim);
                run.shipChanged = false;
            }
            if (run.wantsCombat()) startRunCombat();
            {  // FTLPSP_OPENMAP=1: open the star map once the first dialog is over (screenshots only)
                static const bool openMap = getenv("FTLPSP_OPENMAP") != nullptr;
                if (openMap && run.phase() == game::Run::Phase::Map && t > 3.0f) runUi.mapOpen = true;
            }
            // Crew lost outside a fight (in a fight Battle reports PlayerCrewDead).
            if (ok && !enemyOk && run.active() && sim.nativeCount() == 0 && run.phase() != game::Run::Phase::GameOver) {
                plat::log("run: all crew dead outside combat");
                run.crewDied();
            }
            // Hull brought to 0 outside a fight (event damage, fire...): game over. In a fight Battle reports it.
            if (ok && run.active() && sim.destroyed() && run.phase() != game::Run::Phase::GameOver &&
                (!enemyOk || run.phase() != game::Run::Phase::Combat)) {
                plat::log("run: ship destroyed outside combat");
                run.shipDestroyed();
            }
            if (!run.fighting() && enemyOk) {
                // Own boarders come home when the fight ends (unless they went down with the ship).
                battle.releaseMind();  // mind control ends with the fight
                if (!enemy.destroyed()) {
                    const int tr = sim.teleporterRoom() >= 0 ? sim.teleporterRoom() : sim.randomRoom();
                    int back = 0;
                    for (int i = enemy.crewCount() - 1; i >= 0; --i) {
                        const game::Crew& c = enemy.crew(i);
                        if (!c.alive || c.trueOwner() != 0 || c.traits.drone) continue;
                        game::Crew moved = enemy.removeCrew(i);
                        if (sim.addCrew(moved, tr) >= 0 || sim.addCrew(moved, sim.randomRoom()) >= 0) ++back;
                    }
                    if (back) plat::log("run: %d boarders return home", back);
                }
                enemyOk = false;
                battle.stop();
                sim.setIonStorm(false);
                aim = Aim::None;
                targeting = -1;
            }
            // FTLPSP_STORE=1 or a section list ("crew,systems,weapons,drones"; also "augments") (dev, desktop
            // screenshots): open a fresh store at the start beacon. FTLPSP_STORE_SCRAP=n sets scrap,
            // FTLPSP_STORE_DAMAGE=n damages the hull first.
            if (static const char* devStore = getenv("FTLPSP_STORE"); devStore && run.jumps == 0 &&
                run.phase() != game::Run::Phase::Store && run.phase() != game::Run::Phase::Combat) {
                static bool done = false;
                if (!done) {
                    done = true;
                    run.forceStoreSlots.clear();
                    static const char* const kCat[][2] = {{"weapons", "4"}, {"drones", "5"}, {"augments", "6"}, {"crew", "7"}, {"systems", "8"}};
                    for (const auto& c : kCat)
                        if (const char* at = strstr(devStore, c[0])) run.forceStoreSlots.push_back(int(at - devStore) * 16 + atoi(c[1]));
                    std::sort(run.forceStoreSlots.begin(), run.forceStoreSlots.end());  // in the order given
                    for (int& k : run.forceStoreSlots) k %= 16;
                    if (const char* e = getenv("FTLPSP_STORE_SCRAP")) run.scrap = atoi(e);
                    if (const char* e = getenv("FTLPSP_STORE_DAMAGE")) sim.damageHull(atoi(e));
                    run.devStore();
                    run.forceStoreSlots.clear();
                }
            }
            if (runUi.active(run)) {
                // FTLPSP_HOLDSTORE=1 (screenshots): autoplay stops at the first store, the pad drives it.
                static const bool holdStore = getenv("FTLPSP_HOLDSTORE") != nullptr;
                if (autoplay && !(holdStore && run.phase() == game::Run::Phase::Store)) autoRun(1.0f / 60.0f);
                else {
                    const bool wasStore = run.phase() == game::Run::Phase::Store;
                    runUi.update(run, in);
                    if (wasStore && run.canOpenStore()) say("Store: reopen it from the menu (SELECT) while you stay here", 3.5f);
                }
                if (runUi.fleeTarget >= 0) {
                    battle.stop();
                    sim.setIonStorm(false);
                    enemyOk = false;
                    runUi.fleeTarget = -1;
                }
                metaTick(1.0f / 60.0f);
                if (toastT > 0) toastT -= 1.0f / 60.0f;
                computeView();
                return;  // the game is paused while an overlay is open
            }
            if (autoplay && run.phase() == game::Run::Phase::Map) autoRun(1.0f / 60.0f);
        }
        const int ne = int(bps.enemyShips().size());
        if (!runMode && ne && enemyLoaded != enemyCur) {
            enemyCur %= ne;
            const data::ShipBlueprint* eb = bps.ship(bps.enemyShips()[enemyCur].c_str());
            enemyOk = false;
            if (eb) {
                core::Rng grng(1234 + uint64_t(enemyCur) * 7919 + uint64_t(sector), 11);
                // Flagship: as in the Last Stand, unscaled
                enemyBp = eb->name.compare(0, 5, "BOSS_") == 0 ? *eb : game::generateEnemy(*eb, bps, sector, grng, sandboxDifficulty());
                if (eb->name.compare(0, 5, "BOSS_") == 0 && eb->name.size() > 5 && enemyBp.crewClasses.empty()) {
                    const int n = 12 - (eb->name[5] - '0');  // 11 / 10 / 9: no losses but the lost gunners
                    enemyBp.crewClasses.assign(size_t(n > 0 ? n : 0), "human");
                    enemyBp.crewCount = n;
                }
                enemy.setSide(1);
                enemyOk = enemyView.load(pak, anims, bps, enemyBp, cache) && enemy.init(enemyBp, enemyView.layout(), &bps);
                if (enemyOk && enemyBp.name.compare(0, 5, "BOSS_") == 0) {  // flagship stage as in the Last Stand
                    enemy.setAiTakeover(true);
                    if (enemyBp.name.compare(0, 6, "BOSS_3") == 0) enemy.setSuperShield(12, 12);
                    else enemy.capArtillery(3);
                }
            }
            enemyLoaded = enemyCur;
            targeting = -1;
            aim = Aim::None;
            if (ok && enemyOk) {
                const char* seedEnv = getenv("FTLPSP_SEED");  // test runs: vary the sandbox fight too
                battle.start(&sim, &enemy, 1234 + uint64_t(enemyCur) + (seedEnv ? uint64_t(atoll(seedEnv)) * 7919 : 0), &bps);
                battle.setDifficulty(sandboxDifficulty());
                battle.setAi(0, autoplay);
                battle.setPowerSurge(game::Battle::surgeForShip(enemyBp.name));
                if (const char* ev = getenv("FTLPSP_ENV")) {  // sandbox hazard, tests only: type[:target], e.g. PDS:enemy
                    const char* c = strchr(ev, ':');
                    battle.setEnvironment(c ? std::string(ev, size_t(c - ev)) : std::string(ev), c ? c + 1 : "player");
                }
                preloadFightSounds();
            } else {
                battle.stop();
            }
        }
        if (sim.crewCount() != lastCrewCount) {  // teleport / boarding changed crew indices
            ship.clearSelection();
            lastCrewCount = sim.crewCount();
        }
        if (toastT > 0) toastT -= 1.0f / 60.0f;
        if (ftlWarnT > 0) ftlWarnT -= 1.0f / 60.0f;
        // Every aim needs an enemy ship: drop one left over from a fight that ended any way.
        if (!enemyOk) cancelAim();
        // "Teleport from" lapses once there is nobody left to retrieve or the charge is gone.
        if (aim == Aim::Recall && (!teleportCanRecall() || !sim.systemReady(data::SYS_TELEPORTER))) cancelAim();
        if (aim == Aim::Teleport && !sim.systemReady(data::SYS_TELEPORTER)) cancelAim();
        // Heal / repair bombs aim at our own rooms: D-pad keeps its normal own-ship focus.
        const bool ownAim = aim == Aim::Weapon && targeting >= 0 && targeting < int(sim.weapons().size()) &&
                            sim.weapons()[size_t(targeting)].bp->support();
        input.setTargeting(aim != Aim::None && aim != Aim::Recall && !ownAim);
        input.setBeamAim(aim == Aim::Beam2, eview.sx(enemyView.gridToWorldX(beamX0)),
                         eview.sy(enemyView.gridToWorldY(beamY0)));
        input.setRecallArmed(aim == Aim::Recall);
        input.setBoarderRoom(boarderRoom());
        // Boarder selection: only our own crew aboard (recalled / dead ones drop out).
        for (int i = 0; i < enemy.crewCount(); ++i)
            if (enemyView.selected(i) && !boardOrderable(i)) enemyView.setSelected(i, false);
        computeView();
        targets.clear();
        if (ok) {
            ship.addTargets(view, sim, targets);
            if (enemyOk) enemyView.addEnemyTargets(eview, targets);
            if (runMode && run.active()) {  // FTL jump button (cursor + X)
                ui::Target b;
                b.kind = ui::TargetKind::Button;
                b.id = ui::kButtonJump;
                b.x = float(power.ftlX());
                b.y = float(power.ftlY());
                b.w = float(ui::PowerHud::kFtlW);
                b.h = float(ui::PowerHud::kFtlH);
                b.priority = 5;
                targets.add(b);
            }
        }
        cmds.clear();
        input.update(in, targets, cmds);
        for (int i = 0; i < cmds.count; ++i) apply(cmds.items[i]);
        // L moved the D-pad to our own ship (crew / rooms / systems): a weapon being aimed is deselected.
        if (input.ownFocus()) dropWeaponAim();
        computeView();
        if (int(input.dpadMode()) != lastDpadMode) {
            lastDpadMode = int(input.dpadMode());
            modeFlash = 1.2f;
        }
        if (modeFlash > 0) modeFlash -= 1.0f / 60.0f;
        int h = input.hovered();
        ship.setHoverRoom(h >= 0 && targets.items[h].kind == ui::TargetKind::Room ? targets.items[h].id : -1);
        if (h >= 0 && targets.items[h].kind == ui::TargetKind::Room) lastRoom = targets.items[h].id;
        ship.setHoverDoor(h >= 0 && targets.items[h].kind == ui::TargetKind::Door ? targets.items[h].id : -1);
        if (ok) updateVision();
        if (!paused && ok) {
            t += 1.0f / 60.0f;
            sim.tick(1.0f / 60.0f);
            ship.tick(1.0f / 60.0f, sim);
            if (enemyOk) {
                enemy.tick(1.0f / 60.0f);
                enemyView.tick(1.0f / 60.0f, enemy);
            }
            static const bool godMode = getenv("FTLPSP_GODMODE") != nullptr;  // tests / screenshots only
            if (godMode) sim.repairHull(100);
            static bool fireHookDone = false;  // FTLPSP_FIRE=room[:count]: tests / screenshots only
            if (!fireHookDone) {
                fireHookDone = true;
                if (const char* e = getenv("FTLPSP_FIRE")) {
                    const char* c = strchr(e, ':');
                    for (int k = 0, n = c ? atoi(c + 1) : 1; k < n; ++k) sim.startFire(atoi(e));
                }
                // FTLPSP_BOARD=room[:count]: put the first `count` (1) of our crew aboard the enemy in that
                // room (tests / screenshots only).
                if (const char* e = getenv("FTLPSP_BOARD"); e && enemyOk) {
                    const char* c = strchr(e, ':');
                    for (int k = 0, n = c ? atoi(c + 1) : 1; k < n && sim.crewCount() > 0; ++k)
                        enemy.addCrew(sim.removeCrew(0), atoi(e));
                    ship.clearSelection();
                }
            }
            game::Battle::Result before = battle.result();
            if (enemyOk) battle.tick(1.0f / 60.0f);
            syncHazard();
            battle.tickHazard(1.0f / 60.0f);
            metaTick(1.0f / 60.0f);  // reads this frame's battle events
            collectFx();
            tickFx(1.0f / 60.0f);
            battle.events().clear();
            if (before == game::Battle::Result::None && battle.result() != before) plat::log("battle result %d", int(battle.result()));
            if (runMode && enemyOk && run.tickCombat(1.0f / 60.0f, battle, enemy))
                plat::log("run: combat over, phase %d, hull %d", int(run.phase()), sim.hull());
            if (autoplay && enemyOk && (int(t * 60.0f + 0.5f) % 300) == 0) logBattle();
        }
        updateSfx(ok && !paused);
        float pulse = 0.55f + 0.1f * sinf(t * 3);
        // The bubble turns green while a Zoltan / super shield is up.
        ship.setShieldAlpha(ok && (sim.shieldLayers() > 0 || sim.superShield() > 0) ? pulse : 0, sim.superShield() > 0);
        enemyView.setShieldAlpha(enemyOk && (enemy.shieldLayers() > 0 || enemy.superShield() > 0) ? pulse : 0,
                                 enemy.superShield() > 0);
    }

    // One menu row; values are formatted into `label` by menuItems().
    struct Item {
        char label[96];  // UTF-8: translations take up to 3 bytes a character
        enum Kind : uint8_t { Action, Toggle, Choice, Sub } kind;
        int id;
        bool dim = false;    // locked / not achieved
        char note[256] = "";  // shown under the list while selected
    };
    enum : int {
        kResume, kOpenSettings, kOpenHelp, kOpenDev, kOpenSettingsControls,
        kCursorSpeed, kNubBeamAim, kHintBar, kControlsHelp, kDevTextures, kDevFonts,
        kDevFire, kDevBreach, kDevDamage, kDevReset, kDevNextEnemy, kDevPrevEnemy,
        kDevSector, kDevAutoplay, kDevRestart, kDevLastStand, kNewRun, kSandbox, kOpenHangar, kDevOverlay, kSaveStations, kDevKillEnemy,
        kOpenAchievements, kDevUnlockAll, kDevResetProfile, kMusicVolume, kSoundVolume, kMainMenu, kDifficulty, kSaveGame, kOpenStore, kCloseOptions, kLanguage,
        kHangarShip0 = 100,  // + player ship index
        kAchievement0 = 300, // + achievement index (info only)
    };

    // ---- Audio (audio/audio.h): sounds by sounds.xml name, sector music ----
    audio::Audio* audio = nullptr;
    void sfx(const char* name, float pan = 0) {
        if (audio) audio->play(name, pan);
    }
    std::string musicKey;  // sector the current track was picked for
    int lastJumps = -1, lastSector = -1;
    bool lastFtlReady = false, lastSurgeWarn = false;
    void tickAudio(float dt) {
        if (!audio) return;
        audio->tick(dt);
        if (settings) audio->setVolumes(settings->musicVolume, settings->soundVolume);
        // Frames that never got to updateSfx (dialogs, menus, credits, title) are silent.
        if (!sfxUpdated) stopLoops();
        sfxUpdated = false;
        // The flagship's last stage at hull 0: the victory jingle instead of the music, then the title track.
        const bool won = !title && runMode && run.flagshipFalling();
        // Decoded ahead when the end is near, so it starts at once.
        if (runMode && enemyOk && run.bossFight() && run.bossPhase() == 3 && enemy.hull() <= 8) audio->preload("victory");
        const bool jingle = audio->jingle("victory", won);
        // Music: a random track of the sector's <trackList> (sandbox: the first civilian one).
        char key[96];
        const bool titleTrack = title || won || credits.running();  // credits music: UNVERIFIED
        if (jingle) snprintf(key, sizeof key, "jingle");
        else if (titleTrack) snprintf(key, sizeof key, "title");
        else if (runMode && run.active()) snprintf(key, sizeof key, "%s#%d", run.sectorName().c_str(), run.sector);
        else snprintf(key, sizeof key, "sandbox");
        if (musicKey != key) {
            musicKey = key;
            std::string tr = jingle ? "" : titleTrack ? "title" : "civilian";
            if (!jingle && !titleTrack && runMode && run.active() && events)
                if (const data::SectorDesc* d = events->sector(run.sectorName().c_str()))
                    if (!d->tracks.empty()) tr = d->tracks[size_t(fxRand(int(d->tracks.size())))];
            audio->playTrack(tr);
        }
        audio->setBattle(enemyOk && !enemy.destroyed() && battle.result() == game::Battle::Result::None);
        if (runMode && run.active()) {
            if (lastJumps >= 0 && (run.jumps != lastJumps || run.sector != lastSector)) sfx("jumpLeave");
            lastJumps = run.jumps;
            lastSector = run.sector;
        }
        const bool ready = enemyOk && sim.ftlReady();
        if (ready && !lastFtlReady) sfx("jumpReady");
        lastFtlReady = ready;
        const bool warn = enemyOk && battle.active() && battle.surgeWarning();
        if (warn && !lastSurgeWarn) sfx("surgeWarning", 0.5f);
        lastSurgeWarn = warn;
    }
    // ---- Sounds the sim does not announce: polled once per frame (docs/mechanics/audio.md) ----
    std::vector<int> sfxAlive[2];  // uids of living (non-drone) crew last frame, per ship
    int sfxFires = 0, sfxBreaches[2] = {0, 0}, sfxShields[2] = {-1, -1};
    bool sfxLowHp = false;
    bool sfxDroneOut[8] = {};

    void deathSfx(const game::Crew& c, float pan) {
        if (!audio) return;
        static const std::vector<std::string> kHuman = {"death1", "death2"}, kFemale = {"femaleDeath1", "femaleDeath2", "femaleDeath3"};
        if (c.race == "human") audio->playOne(c.female ? kFemale : kHuman, pan);
        else if (c.race == "rock") sfx("rockDeath", pan);
        else if (c.race == "mantis") sfx("mantisDeath", pan);
        else if (c.race == "crystal") sfx("crystalDeath", pan);
        else if (c.race == "engi") sfx("engiDeath", pan);
        else if (c.race == "energy") sfx("energyDeath", pan);
        else audio->playOne(kHuman, pan);
    }

    std::vector<char> sfxHidden;
    bool sfxUpdated = false;  // updateSfx ran since the last tickAudio
    void stopLoops() {
        for (const char* n : {"fire", "extinguish", "repair", "airLeak", "brawling"}) audio->sustain(n, false);
    }
    void updateSfx(bool live) {
        if (!audio) return;
        sfxUpdated = true;
        if (!live || !ok) {  // paused / menus: loops stop
            stopLoops();
            return;
        }
        bool extinguish = false, repair = false, brawl = false;
        int fires = 0;
        float firePan = 0.5f;
        for (int s = 0; s < 2; ++s) {
            game::Ship& sh = s ? enemy : sim;
            if (s == 1 && !enemyOk) {
                sfxAlive[1].clear();
                sfxBreaches[1] = 0;
                sfxShields[1] = -1;
                continue;
            }
            const float pan = s == 0 ? -0.4f : 0.5f;
            // Enemy interior sounds (repair, fire, brawl, deaths, breaches) only where sensors / our crew
            // show the room (docs/mechanics/audio.md); hull-outside sounds (shields) stay.
            const bool seeAll = s == 0 || (sensorLevel() >= 2 && !enemy.cloaked());
            if (!seeAll) hiddenRooms(enemy, sfxHidden);
            auto seen = [&](int roomId) {
                if (seeAll) return true;
                const data::ShipLayout& L = sh.layout();
                for (int i = 0; i < L.roomCount; ++i)
                    if (L.rooms[i].id == roomId) return !sfxHidden[size_t(i)];
                return false;
            };
            // Crew deaths (a dead crewman stays in the list; teleported ones are removed, not dead).
            std::vector<int>& prev = sfxAlive[s];
            for (int i = 0; i < sh.crewCount(); ++i) {
                const game::Crew& c = sh.crew(i);
                if (c.traits.drone || c.alive || !seen(c.room)) continue;
                if (std::find(prev.begin(), prev.end(), c.uid) != prev.end()) deathSfx(c, pan);
            }
            prev.clear();
            for (int i = 0; i < sh.crewCount(); ++i)
                if (sh.crew(i).alive && !sh.crew(i).traits.drone) prev.push_back(sh.crew(i).uid);
            for (int i = 0; i < sh.crewCount(); ++i) {
                const game::Crew& c = sh.crew(i);
                if (!c.alive || c.traits.drone || c.stun > 0 || !seen(c.room)) continue;
                brawl |= c.fighting;
                if (c.working && !c.moving) {
                    extinguish |= c.workKind == 1;
                    repair |= c.workKind > 1;
                }
            }
            int f = sh.fireCount();
            if (!seeAll) {
                f = 0;
                const data::ShipLayout& L = sh.layout();
                for (int i = 0; i < L.roomCount; ++i)
                    if (!sfxHidden[size_t(i)]) f += sh.roomFires(L.rooms[i].id);
            }
            if (f > 0 && (fires == 0 || s == 0)) firePan = pan;
            fires += f;
            const int b = sh.breachCount();
            if (b > sfxBreaches[s] && seeAll) sfx("breach", pan);
            sfxBreaches[s] = b;
            // Shield bubble down / back up (only in a fight).
            const int sl = sh.shieldLayers();
            if (enemyOk && sfxShields[s] >= 0) {
                if (sfxShields[s] > 0 && sl == 0) sfx("shieldsDown", pan);
                else if (sfxShields[s] == 0 && sl > 0) sfx("shieldsUp", pan);
            }
            sfxShields[s] = sl;
        }
        audio->sustain("fire", fires > 0, firePan);
        audio->sustain("extinguish", extinguish, -0.2f);
        audio->sustain("repair", repair, -0.2f);
        audio->sustain("airLeak", sfxBreaches[0] > 0, -0.4f);
        audio->sustain("brawling", brawl, 0.0f);
        sfxFires = fires;
        // A player crewman about to die.
        bool low = false;
        for (int i = 0; i < sim.crewCount(); ++i) {
            const game::Crew& c = sim.crew(i);
            low |= c.alive && !c.traits.drone && !sim.hostile(c) && c.hp < c.traits.maxHp * 0.25f;
        }
        if (low && !sfxLowHp) sfx("lowCrewHealth", -0.4f);
        sfxLowHp = low;
        // Drones launching.
        for (int i = 0; i < int(sim.drones().size()) && i < 8; ++i) {
            const bool out = sim.drones()[size_t(i)].deployed;
            if (out && !sfxDroneOut[i]) sfx("droneLaunch", -0.4f);
            sfxDroneOut[i] = out;
        }
    }

    // Weapon sounds of a fight decoded up front (first play would decode mid-fight).
    void preloadFightSounds() {
        if (!audio) return;
        for (const game::Ship* s : {static_cast<const game::Ship*>(&sim), static_cast<const game::Ship*>(&enemy)})
            for (const auto* list : {&s->weapons(), &s->artillery()})
                for (const game::WeaponState& w : *list) {
                    if (!w.bp) continue;
                    for (const auto* l : {&w.bp->launchSounds, &w.bp->hitShipSounds, &w.bp->hitShieldSounds, &w.bp->missSounds})
                        for (const std::string& n : *l) audio->preload(n);
                }
        if (battle.powerSurge() != game::Battle::Surge::None) audio->preload("surgeWarning");
    }

    // ---- Profile: unlocks + achievements (game/profile.h) ----
    game::Profile profile;
    game::AchTracker ach;
    const data::AchievementDb* achDb = nullptr;
    float profileSaveT = 0;
    const char* profilePath() const {
        static char p[256];
        if (const char* e = getenv("FTLPSP_PROFILE")) return e;
        snprintf(p, sizeof p, "%sprofile.sav", plat::dataDir());
        return p;
    }
    void loadProfile() {
        profile.setAchievements(achDb);
        ach.bind(&profile, achDb);
        std::string s;
        if (profileFile()) {
            if (readFile(profilePath(), s) && profile.load(s))
                plat::log("profile: %d achievements", profile.achievementCount());
        } else {
            static const std::string kNone;
            if (startSave(SaveJob::ProfileRead, plat::SaveOp::Read, kProfileSlot, nullptr, kNone, kNone)) waitSaves();
            if (!profileFound && readFile(legacyPath("profile.sav"), s) && profile.load(s)) {  // from before savedata
                legacyProfile = true;
                plat::log("save: importing profile.sav (%d achievements)", profile.achievementCount());
                if (saveEnabled) {
                    profileBlob = profile.save();
                    wantProfileWrite = true;
                }
            }
        }
        profile.notes.clear();
        profile.dirty = false;
    }
    void saveProfile() {
        profile.dirty = false;
        if (!saveEnabled) return;
        if (profileFile()) {
            writeFile(profilePath(), profile.save());
            return;
        }
        profileBlob = profile.save();
        wantProfileWrite = true;
    }
    const char* shipClassName(const std::string& bpName) const {
        const data::ShipBlueprint* sb = bps.ship(bpName.c_str());
        if (!sb) return bpName.c_str();
        return !sb->classId.empty() ? text.get(sb->classId.c_str()) : sb->classText.c_str();
    }
    int shipIndex(const std::string& bpName) const {
        for (int i = 0; i < int(bps.playerShips().size()); ++i)
            if (bps.playerShips()[size_t(i)] == bpName) return i;
        return -1;
    }
    // How to unlock a hangar ship (the game's own hint texts).
    std::string unlockHint(int fam, int layout) const {
        return ui::shipUnlockHint(text, bps, profile, achDb, fam, layout);
    }
    // Every frame of a run: achievements, unlocks, their toasts, profile writes.
    void metaTick(float dt) {
        if (!runMode || !run.active() || !ok) return;
        if (!run.devSkipped) {  // a run skipped to sector 8 earns nothing
            ach.tick(dt, run, sim, enemyOk ? &enemy : nullptr, enemyOk ? &battle : nullptr, enemyBp.name);
            if (enemyOk && battle.active() && battle.result() == game::Battle::Result::None && sensorLevel() == 0) {
                hiddenRooms(enemy, visTmp);
                bool all = !visTmp.empty();
                for (char hidden : visTmp) all &= !hidden;
                if (all) ach.seesWholeEnemyBlind();
            }
        }
        if (!profile.notes.empty() && toastT <= 0.3f) {
            const game::Profile::Note nt = profile.notes.front();
            profile.notes.erase(profile.notes.begin());
            char m[sizeof toast];
            if (nt.kind == game::Profile::Note::Achievement) {
                const data::AchievementDef* d = achDb ? achDb->find(nt.id) : nullptr;
                snprintf(m, sizeof m, "%s %s", tr("ach_unlocked", "Achievement Unlocked!"),
                         d ? d->name.c_str() : nt.id.c_str());
            } else if (nt.kind == game::Profile::Note::Ship) {
                snprintf(m, sizeof m, "%s %s", tr("ship_unlocked", "Ship Unlocked!"), shipClassName(nt.id));
            } else {
                snprintf(m, sizeof m, "%s %s %c", tr("layout_unlocked", "Layout Unlocked!"), shipClassName(nt.id),
                         char('A' + game::Profile::layoutOf(nt.id)));
            }
            say(m, 3.5f);
            sfx(nt.kind == game::Profile::Note::Achievement ? "achievement" : "unlock");
        }
        profileSaveT -= dt;
        if (profile.dirty && profileSaveT <= 0) {
            saveProfile();
            profileSaveT = 3.0f;  // at most every 3 s
        }
    }

    // Game text by id, or our English when the game has none (labels of our own UI).
    const char* tr(const char* id, const char* en) const { return text.has(id) ? text.get(id) : en; }
    int langPick = -1;  // Options > Language: the language shown (LEFT / RIGHT), applied by X; -1 = current

    static constexpr int kMaxItems = 64;
    int menuItems(Page p, Item* out) const {
        static const char* kSpeed[3] = {"Slow", "Normal", "Fast"};
        int n = 0;
        auto add = [&](Item::Kind k, int id, const char* fmt, const char* v = nullptr) {
            if (n >= kMaxItems) return;
            Item& it = out[n++];
            it.kind = k;
            it.id = id;
            it.dim = false;
            it.note[0] = 0;
            snprintf(it.label, sizeof it.label, tl(fmt), v);
        };
        auto addNubBeam = [&]() {
            add(Item::Toggle, kNubBeamAim, "Nub aims beams: %s", settings->nubBeamAim ? tl("On") : tl("Off"));
            if (n > 0 && out[n - 1].id == kNubBeamAim)
                snprintf(out[n - 1].note, sizeof out[n - 1].note, "%s",
                         settings->nubBeamAim ? tl("Beams point where you push the nub (D-pad: at a room)")
                                              : tl("The nub moves the cursor to set the beam direction"));
        };
        switch (p) {
            case Page::Main:
                // Pause menu (the original's: CONTINUE, MAIN MENU, HANGAR, RESTART, OPTIONS, CONTROLS,
                // SAVE+QUIT), plus STORE when one is here and the developer page. Drawn as buttons.
                add(Item::Action, kResume, "%s", tr("escape_continue", "CONTINUE"));
                if (runMode && run.active() && run.canOpenStore()) add(Item::Action, kOpenStore, "%s", tr("button_store", "STORE"));
                add(Item::Action, kMainMenu, "%s", tr("escape_mainmenu", "MAIN MENU"));
                add(Item::Sub, kOpenHangar, "%s", tr("escape_hangar", "HANGAR"));
                add(Item::Action, kNewRun, "%s", tr("escape_reset", "RESTART"));
                add(Item::Sub, kOpenSettings, "%s", tr("escape_options", "OPTIONS"));
                add(Item::Sub, kOpenHelp, "%s", tr("escape_controls", "CONTROLS"));
                if (runMode && run.active() && !runBlob.empty() && saveEnabled) add(Item::Action, kSaveGame, "SAVE GAME");
                add(Item::Sub, kOpenDev, "DEVELOPER");
                break;
            case Page::Settings: {
                // Options window (drawOptions): CONTROLS panel, INTERFACE panel, AUDIO sliders, CLOSE.
                add(Item::Choice, kCursorSpeed, "Cursor speed: %s", tl(kSpeed[settings->cursorSpeed]));
                add(Item::Sub, kControlsHelp, "Button layout");
                addNubBeam();
                add(Item::Toggle, kHintBar, "Hint bar: %s", settings->showHints ? tl("On") : tl("Off"));
                add(Item::Toggle, kDevOverlay, "Debug info: %s", settings->debugOverlay ? tl("On") : tl("Off"));
                {
                    const int cur = languageIndex(text.language());
                    const int shown = langPick >= 0 ? langPick : cur;
                    char l[96];
                    snprintf(l, sizeof l, "%s: < %s >", tr("change_language", "Language"), kLanguages[shown].name);
                    add(Item::Choice, kLanguage, "%s", l);
                    snprintf(out[n - 1].note, sizeof out[n - 1].note, "%s",
                             shown != cur ? tl("X: switch to this language") : tl("LEFT / RIGHT: choose a language, X: switch"));
                }
                add(Item::Choice, kSoundVolume, "%s", tr("sound_volume", "Sound Volume"));
                add(Item::Choice, kMusicVolume, "%s", tr("music_volume", "Music Volume"));
                break;
            }
            case Page::SettingsControls:
                add(Item::Choice, kCursorSpeed, "Cursor speed: %s", tl(kSpeed[settings->cursorSpeed]));
                add(Item::Toggle, kHintBar, "Hint bar: %s", settings->showHints ? tl("On") : tl("Off"));
                addNubBeam();
                add(Item::Sub, kControlsHelp, "Button layout");
                break;
            case Page::Dev:
                if (enemyOk) add(Item::Action, kDevKillEnemy, "Destroy enemy ship (explosion test)");
                add(Item::Action, kDevFire, "Start fire in last room");
                add(Item::Action, kDevBreach, "Breach last room");
                add(Item::Action, kDevDamage, "Damage system in last room");
                add(Item::Action, kDevReset, "Reset ship");
                add(Item::Action, kDevNextEnemy, "Next enemy ship");
                add(Item::Action, kDevPrevEnemy, "Previous enemy ship");
                add(Item::Action, kDevRestart, "Restart fight");
                add(Item::Action, kSandbox, runMode ? "Combat sandbox (leave run)" : "Combat sandbox: on");
                {
                    char s[8];
                    snprintf(s, sizeof s, "%d", sector);
                    add(Item::Choice, kDevSector, "Enemy sector: %s", s);
                }
                add(Item::Toggle, kDevAutoplay, "AI plays my ship: %s", autoplay ? "On" : "Off");
                if (runMode) add(Item::Action, kDevLastStand, "Run: skip to the Last Stand (sector 8)");
                add(Item::Toggle, kDevOverlay, "Debug info (FPS, memory): %s", settings->debugOverlay ? tl("On") : tl("Off"));
                add(Item::Action, kDevTextures, "Texture viewer");
                add(Item::Action, kDevFonts, "Font viewer");
                add(Item::Action, kDevUnlockAll, "Unlock all ships and layouts");
                add(Item::Action, kDevResetProfile, "Reset unlocks and achievements");
                break;
            case Page::Achievements:
                if (achDb)
                    for (int i = 0; i < int(achDb->all().size()) && n < kMaxItems; ++i) {
                        const data::AchievementDef& d = achDb->all()[size_t(i)];
                        const bool got = profile.hasAchievement(d.id);
                        const int fam = d.ship.empty() ? -1 : game::Profile::familyOf(d.ship);
                        char lbl[96];
                        snprintf(lbl, sizeof lbl, "%s %.88s", got ? "+" : "-", d.name.c_str());
                        add(Item::Action, kAchievement0 + i, "%s", lbl);
                        Item& it = out[n - 1];
                        it.dim = !got;
                        snprintf(it.note, sizeof it.note, "%s%s%s", fam >= 0 ? game::Profile::family(fam).label : "",
                                 fam >= 0 ? ": " : "", d.desc.c_str());
                    }
                break;
            case Page::Help: break;
        }
        return n;
    }

    static const char* pageTitle(Page p) {
        switch (p) {
            case Page::Main: return "MENU";
            case Page::Settings: return "SETTINGS";
            case Page::SettingsControls: return "SETTINGS > CONTROLS";
            case Page::Dev: return "DEVELOPER";
            case Page::Achievements: return "ACHIEVEMENTS";
            case Page::Help: return "CONTROLS";
        }
        return "";
    }

    void pushPage(Page p) {
        if (p == Page::Help) {
            controlsOpen = true;
            controlsScroll = 0;
            return;
        }
        if (p == Page::Settings) langPick = -1;
        if (pageDepth < 6) {
            pageStack[pageDepth] = p;
            pageSel[pageDepth] = 0;
            ++pageDepth;
        }
    }

    void popPage() {
        if (--pageDepth <= 0) menuOpen = false;
    }

    void updateMenu() {
        using namespace plat;
        if (controlsOpen) {
            if (in.held & BTN_DOWN) controlsScroll += 2;
            if (in.held & BTN_UP) controlsScroll -= 2;
            if (controlsScroll > controlsMax) controlsScroll = controlsMax;
            if (controlsScroll < 0) controlsScroll = 0;
            if (in.pressed & (BTN_CIRCLE | BTN_SELECT)) controlsOpen = false;
            return;
        }
        if (in.pressed & BTN_START) {
            menuOpen = false;
            return;
        }
        if (pageStack[pageDepth - 1] == Page::Main) {  // pause menu: RIGHT moves into the ship achievements
            const int na = int(pauseShipAch().size());
            if (pauseFocus == 1) {
                if (in.pressed & BTN_RIGHT && pauseAch + 1 < na) ++pauseAch;
                if (in.pressed & BTN_LEFT) {
                    if (pauseAch > 0) --pauseAch;
                    else pauseFocus = 0;
                }
                if (in.pressed & (BTN_UP | BTN_DOWN | BTN_CIRCLE | BTN_SELECT) || na == 0) pauseFocus = 0;
                return;
            }
            if (in.pressed & BTN_RIGHT && na > 0) {
                pauseFocus = 1;
                pauseAch = 0;
                return;
            }
        }
        if (in.pressed & (BTN_CIRCLE | BTN_SELECT)) {
            popPage();
            return;
        }
        Page page = pageStack[pageDepth - 1];
        int& sel = pageSel[pageDepth - 1];
        static Item items[kMaxItems];  // static: large rows, keep them off the stack
        int n = menuItems(page, items);
        if (n == 0) return;
        if (in.pressed & BTN_DOWN) sel = (sel + 1) % n;
        if (in.pressed & BTN_UP) sel = (sel + n - 1) % n;
        int dir = (in.pressed & BTN_RIGHT) ? 1 : (in.pressed & BTN_LEFT) ? -1 : 0;
        bool act = in.pressed & BTN_CROSS;
        const Item& it = items[sel];
        bool valueKey = dir && (it.kind == Item::Toggle || it.kind == Item::Choice);
        bool enterKey = dir > 0 && it.kind == Item::Sub && page != Page::Main;
        if (!act && !valueKey && !enterKey) return;
        switch (it.id) {
            case kResume: menuOpen = false; break;
            case kCloseOptions: popPage(); break;
            case kOpenStore:
                menuOpen = false;
                run.toast.clear();
                runUi.openStore(run);
                break;
            case kMainMenu: enterTitle(); break;
            case kOpenSettings: pushPage(Page::Settings); break;
            case kOpenHelp: pushPage(Page::Help); break;
            case kOpenDev: pushPage(Page::Dev); break;
            case kOpenSettingsControls: pushPage(Page::SettingsControls); break;
            case kControlsHelp: pushPage(Page::Help); break;
            case kCursorSpeed:
                settings->cursorSpeed = (settings->cursorSpeed + (dir ? dir : 1) + 3) % 3;
                settings->save();
                break;
            case kHintBar:
                settings->showHints = !settings->showHints;
                settings->save();
                break;
            case kNubBeamAim:
                settings->nubBeamAim = !settings->nubBeamAim;
                settings->save();
                break;
            case kMusicVolume:
            case kSoundVolume: {
                int& v = it.id == kMusicVolume ? settings->musicVolume : settings->soundVolume;
                if (dir) v = v + dir < 0 ? 0 : v + dir > 10 ? 10 : v + dir;  // slider
                else v = (v + 1) % 11;                                     // X steps up and wraps
                settings->save();
                if (it.id == kSoundVolume) sfx("powerUpSystem");  // sample at the new volume
                break;
            }
            case kDifficulty:
                settings->difficulty = (settings->difficulty + (dir ? dir : 1) + 3) % 3;
                settings->save();
                break;
            case kLanguage: {
                const int cur = languageIndex(text.language());
                const int shown = langPick >= 0 ? langPick : cur;
                if (dir) {
                    langPick = (shown + dir + kLanguageCount) % kLanguageCount;
                } else if (shown != cur) {
                    snprintf(settings->language, sizeof settings->language, "%s", kLanguages[shown].code);
                    settings->languageChosen = true;
                    settings->save();
                    applyLanguage(settings->language);
                    langPick = -1;
                } else {
                    langPick = (cur + 1) % kLanguageCount;
                }
                break;
            }
            case kSaveGame:
                if (runBlob.empty()) break;
                listSaveBlob = runBlob;
                listSaveTitle = runTitle;
                listSaveDetail = runDetail;
                wantListSave = true;
                menuOpen = false;
                break;
            case kDevKillEnemy:
                if (enemyOk) enemy.damageHull(enemy.hull());
                menuOpen = false;
                break;
            case kDevOverlay:
                settings->debugOverlay = !settings->debugOverlay;
                settings->save();
                break;
            case kSaveStations:
                apply(ui::Command{ui::Cmd::SaveStations, 0, 0});
                menuOpen = false;
                break;
            case kDevFire: sim.startFire(lastRoom); menuOpen = false; break;
            case kDevBreach: sim.breachRoom(lastRoom); menuOpen = false; break;
            case kDevDamage: sim.damageSystemInRoom(lastRoom, 1); menuOpen = false; break;
            case kDevReset: loaded = -1; enemyLoaded = -1; menuOpen = false; break;
            case kDevNextEnemy: ++enemyCur; break;
            case kDevRestart: loaded = -1; enemyLoaded = -1; menuOpen = false; break;
            case kNewRun:
                runMode = true;
                loaded = -1;
                menuOpen = false;
                break;
            case kOpenHangar: openHangar(); break;
            case kOpenAchievements: pushPage(Page::Achievements); break;
            case kDevUnlockAll:
                profile.unlockAll();
                profile.notes.clear();
                saveProfile();
                say("All ships and layouts unlocked");
                break;
            case kDevResetProfile:
                profile.reset();
                saveProfile();
                say("Unlocks and achievements reset");
                break;
            default:
                break;
            case kSandbox:
                runMode = false;
                runUi.mapOpen = false;
                loaded = -1;
                enemyLoaded = -1;
                menuOpen = false;
                break;
            case kDevSector:
                sector = (sector - 1 + (dir ? dir : 1) + 8) % 8 + 1;
                enemyLoaded = -1;
                break;
            case kDevAutoplay:
                autoplay = !autoplay;
                battle.setAi(0, autoplay);
                break;
            case kDevLastStand:
                if (runMode && run.active() && !run.fighting()) {
                    run.devGotoFinal();
                    menuOpen = false;
                    say("Skipped to the Last Stand (+500 scrap; this run earns no unlocks)", 3.5f);
                }
                break;
            case kDevPrevEnemy: enemyCur = (enemyCur + int(bps.enemyShips().size()) - 1) % int(bps.enemyShips().size()); break;
            case kDevTextures: wantMode = 1; menuOpen = false; break;
            case kDevFonts: wantMode = 2; menuOpen = false; break;
        }
    }

    static void lockdownText(const game::Crew& c, char* out, size_t n) {
        if (c.lockdownCd > 0) snprintf(out, n, tl("LOCKDOWN %ds"), int(ceilf(c.lockdownCd)));
        else snprintf(out, n, tl("LOCKDOWN ready"));
    }

    // Context-sensitive hint line (rich text with button icons).
    void hintText(char* out, size_t n) const {
        using namespace plat;
        const bool L = in.held & BTN_L, R = in.held & BTN_R, S = in.held & BTN_SELECT;
        // Modifier layers: two lines ('\n'), the hint bar grows while the button is held.
        if (S) { snprintf(out, n, tl("{TRI}{X} Shields +/-  {SQ}{O} Engines +/-\n{UPDOWN} Oxygen +/-  {LEFTRIGHT} Medbay +/-")); return; }
        if (L && R) { snprintf(out, n, tl("{X} Jump  {SQ} Open doors  {O} Close doors  {TRI} Stations (hold: save)\n{UP} Cloak  {DOWN} Teleport  {LEFT} Hack  {RIGHT} Mind  {START} Battery")); return; }
        // R stays one line: the weapon bar under it is what you look at while holding R.
        if (R) { snprintf(out, n, tl("{X}{O}{SQ}{TRI} Weapons  {UP}{RIGHT}{DOWN} Drones  {LEFT} Autofire  {START} Upgrades")); return; }
        if (L) {
            char lk[48] = "";
            for (int i = 0; i < sim.crewCount(); ++i)  // selected Crystal first, else the first one
                if (orderable(i) && sim.crew(i).race == "crystal" && (!lk[0] || ship.selected(i)))
                    lockdownText(sim.crew(i), lk, sizeof lk);
            const int hv = input.hovered();  // cursor on our boarder's room: show that one
            if (hv >= 0 && hv < targets.count && targets.items[hv].kind == ui::TargetKind::EnemyRoom) {
                const int b = crystalBoarder(targets.items[hv].id);
                if (b >= 0) lockdownText(enemy.crew(b), lk, sizeof lk);
            }
            snprintf(out, n, tl("{X}{O}{SQ}{TRI} Crew 1-4  {DPAD} Crew 5-8\n{START} All crew  %s%s  Tap {L}: D-pad mode"),
                     lk[0] ? "{SELECT} " : "", lk);
            return;
        }
        if (aimingLockdown()) {
            snprintf(out, n, tl("{X} Lock room (either ship)  %s  {O} Cancel"),
                     input.ownFocus() ? tl("{R} Enemy ship") : tl("{L} Own ship"));
            return;
        }
        if (aim != Aim::None && input.ownFocus()) {  // L moved the D-pad home mid-aim
            snprintf(out, n, tl("{X} %s  {DPAD} Own rooms  {R} Enemy ship  {O} Cancel"),
                     aim == Aim::Mind ? tl("Free / take crew") : tl("Move / select crew"));
            return;
        }
        switch (aim) {
            case Aim::Weapon:
                if (targeting >= 0 && sim.weapons()[size_t(targeting)].bp->kind == data::WeaponType::Beam) {
                    snprintf(out, n, tl("{X} Set beam start (any point in a room)  {DPAD} Enemy rooms  {O} Cancel"));
                    return;
                }
                snprintf(out, n, tl("{X} Fire at room  {DPAD} Enemy rooms  {O} Cancel  {R}+same key twice: power off")); return;
            case Aim::Beam2:
                snprintf(out, n, "%s", settings && !settings->nubBeamAim
                                           ? tl("{X} Fire beam along this line  {NUB} Aim direction  {O} Back")
                                           : tl("{X} Fire beam along this line  {NUB} Point the beam  {DPAD} At a room  {O} Back"));
                return;
            case Aim::Hack: snprintf(out, n, tl("{X} Launch hacking drone at system  {O} Cancel")); return;
            case Aim::Teleport:
                snprintf(out, n, tl("{X} Teleport crew to room  %s{O} Cancel"),
                         teleportCanRecall() ? tl("{L}{R}{DOWN} Teleport from  ") : "");
                return;
            case Aim::Recall:
                snprintf(out, n, tl("{X} Retrieve crew from the enemy ship  %s{O} Cancel"),
                         teleportCanSend() ? tl("{L}{R}{DOWN} Teleport to  ") : "");
                return;
            case Aim::Mind: snprintf(out, n, tl("{X} Mind control a crewman in this room (either ship)  {O} Cancel")); return;
            case Aim::None: break;
        }
        int h = input.hovered();
        bool anySel = false;
        for (int i = 0; i < sim.crewCount(); ++i) anySel |= ship.selected(i);
        const char* tail = tl("  {L}{R} More  {SELECT} Menu");
        const char* mode = tl(ui::HybridInput::dpadModeName(input.dpadMode()));
        if (h < 0) {
            if (runMode && run.phase() == game::Run::Phase::Map)
                snprintf(out, n, tl("{L}+{R}+{X} Star map / jump  {DPAD} %s  {START} Pause%s"), mode, tail);
            else if (runMode && run.phase() == game::Run::Phase::Combat && sim.ftlReady())
                snprintf(out, n, tl("{L}+{R}+{X} FTL ready: escape  {DPAD} %s  {START} Pause%s"), mode, tail);
            else
                snprintf(out, n, tl("{NUB} Cursor  {DPAD} %s ({L} tap: switch)  {START} Pause%s"), mode, tail);
            return;
        }
        const ui::Target& t = targets.items[h];
        switch (t.kind) {
            case ui::TargetKind::Crew:
                if (t.id >= 0 && t.id < sim.crewCount()) {
                    const game::Crew& c = sim.crew(t.id);
                    const data::ItemInfo* ci = bps.crew(c.race.c_str());
                    const char* race = ci && !ci->titleId.empty() ? text.get(ci->titleId.c_str()) : c.race.c_str();
                    char lk[48] = "";
                    if (c.race == "crystal") lockdownText(c, lk, sizeof lk);
                    snprintf(out, n, tl("{X} Select %s (%s, %d/%d HP)  %s%s%s"), c.name.empty() ? race : c.name.c_str(),
                             race, int(c.hp + 0.5f), int(c.traits.maxHp), lk[0] ? "{L}+{SELECT} " : tl("{O} Deselect"), lk,
                             tail);
                    return;
                }
                snprintf(out, n, tl("{X} Select crew  {O} Deselect  {DPAD} %s%s"), mode, tail);
                return;
            case ui::TargetKind::Door: snprintf(out, n, tl("{X} Open/close door  {DPAD} %s%s"), mode, tail); return;
            case ui::TargetKind::System: snprintf(out, n, tl("{TRI} Power +  {SQ} Power -  {DPAD} %s%s"), mode, tail); return;
            case ui::TargetKind::Room:
                if (anySel) snprintf(out, n, tl("{X} Move crew here  {O} Deselect%s"), tail);
                else if (t.sysId >= 0) snprintf(out, n, tl("{X} Select crew in room  {TRI}{SQ} Power +/-%s"), tail);
                else snprintf(out, n, tl("{X} Select crew in room  {DPAD} %s%s"), mode, tail);
                return;
            case ui::TargetKind::Button:
                if (t.id != ui::kButtonJump) break;
                if (runMode && run.phase() == game::Run::Phase::Combat && !sim.ftlReady())
                    snprintf(out, n, tl("FTL drive charging: %d%%%s"), int(sim.ftlCharge() * 100), tail);
                else if (runMode && run.phase() == game::Run::Phase::Combat)
                    snprintf(out, n, tl("{X} FTL jump: escape the fight%s"), tail);
                else
                    snprintf(out, n, tl("{X} Star map / jump%s"), tail);
                return;
            case ui::TargetKind::EnemyRoom: {
                // Our boarders: same orders as crew at home (select in room / move selected).
                bool boardSel = false, boardHere = false;
                for (int i = 0; i < enemy.crewCount(); ++i) {
                    boardSel |= enemyView.selected(i) && boardOrderable(i);
                    boardHere |= boardOrderable(i) && enemy.crew(i).room == t.id;
                }
                const char* back = input.enemyFocus() ? tl("  {L} Own ship") : "";
                const int b = crystalBoarder(t.id);
                char lk[48] = "";
                if (b >= 0) lockdownText(enemy.crew(b), lk, sizeof lk);
                if (boardSel) snprintf(out, n, tl("{X} Move boarders here  {O} Deselect%s%s"), back, tail);
                else if (boardHere)
                    snprintf(out, n, tl("{X} Select boarder%s%s%s%s"), lk[0] ? "  {L}+{SELECT} " : "", lk, back, tail);
                else if (lk[0]) snprintf(out, n, "{L}+{SELECT} %s%s", lk, tail);
                else if (input.enemyFocus()) snprintf(out, n, tl("{DPAD} Enemy rooms%s%s"), back, tail);
                else break;
                return;
            }
            default: break;
        }
        snprintf(out, n, "%s", tail + 2);
    }

    // Hint lines wider than the screen (a long crew name, a Crystal's lockdown) lose their last
    // "  "-separated parts ("{SELECT} Menu", then "{L}{R} More") until they fit. nl: line break or null.
    void fitHint(char* hint, char*& nl) const {
        const int maxW = plat::kScreenW - 8;
        auto fit = [&](char* line, char* end) {  // [line, end) without the '\n'
            const char saved = *end;
            *end = 0;
            while (icons->measureRich(*small, line) > maxW) {
                char* cut = nullptr;
                for (char* q = strstr(line, "  "); q; q = strstr(q + 2, "  ")) cut = q;
                if (!cut) break;
                *cut = 0;
            }
            const size_t len = strlen(line);
            *end = saved;
            return len;
        };
        if (!nl) {
            fit(hint, hint + strlen(hint));
            return;
        }
        const size_t l1 = fit(hint, nl);
        char* second = nl + 1;
        const size_t l2 = fit(second, second + strlen(second));
        memmove(hint + l1 + 1, second, l2);  // close the gaps left by trimmed parts
        hint[l1] = '\n';
        hint[l1 + 1 + l2] = 0;
        nl = hint + l1;
    }

    void drawMenu() {
        const uint32_t white = rgba(240, 240, 240), dim = rgba(150, 155, 170), hi = rgba(255, 200, 60);
        batch.rect(0, 0, plat::kScreenW, plat::kScreenH, rgba(0, 0, 0, controlsOpen ? 235 : 205));
        batch.flush();
        if (controlsOpen) {
            drawControls();
            return;
        }
        Page page = pageStack[pageDepth - 1];
        int sel = pageSel[pageDepth - 1];
        static Item items[kMaxItems];  // static: large rows, keep them off the stack
        int n = menuItems(page, items);
        if (page == Page::Main) {
            drawPause(items, n, sel);
            return;
        }
        if (page == Page::Settings) {
            drawOptions(items, n, sel);
            return;
        }
        font->draw(120, 30, pageTitle(page), hi);
        // Scrolling window: rows between y=56 and the help line at 236 (or the note box).
        bool notes = false;
        for (int i = 0; i < n; ++i) notes |= items[i].note[0] != 0;
        const int listEnd = notes ? 200 : 236;
        // Long lists with notes (hangar, achievements) use the smaller body font: more rows.
        const gfx::Font* lf = notes && small ? small : font;
        const int x0 = notes ? 60 : 140;
        const int rowH = lf == font ? lf->lineHeight() + 2 : 12;  // small font: line box has empty top
        const int rows = rowH > 0 ? (listEnd - 56) / rowH : n;
        int first = 0;
        if (n > rows) {
            first = sel - rows / 2;
            if (first < 0) first = 0;
            if (first > n - rows) first = n - rows;
        }
        int y = 56;  // below the page title (y 30)
        for (int i = first; i < n && i < first + rows; ++i) {
            lf->draw(float(x0), float(y), items[i].label, i == sel ? hi : items[i].dim ? dim : white);
            if (items[i].kind == Item::Sub)
                lf->draw(float(x0 + lf->measure(items[i].label) + 6), float(y), ">", dim);
            if (i == sel) icons->draw("RIGHT", 5, float(x0 - 16), float(y + (lf == font ? 3 : 1)));
            y += rowH;
        }
        if (first > 0) lf->draw(float(x0 - 20), 56, "^", dim);
        if (first + rows < n) lf->draw(float(x0 - 20), float(56 + (rows - 1) * rowH), "v", dim);
        if (page == Page::Achievements && achDb && sel >= 0 && sel < n && items[sel].id >= kAchievement0) {
            const size_t ai = size_t(items[sel].id - kAchievement0);  // icon of the selected one
            if (ai < achDb->all().size())
                if (const gfx::Texture* t = cache.get(achDb->all()[ai].img.c_str())) {
                    const float s = t->w <= 40 ? 2.0f : 1.0f;  // stored at half size: draw 2x, nearest
                    plat::Sprite sp{390.0f, 70.0f, float(t->w) * s, float(t->h) * s, 0, 0, float(t->w), float(t->h),
                                    items[sel].dim ? 0xFF808080u : 0xFFFFFFFFu};
                    plat::drawSprites(t->handle, &sp, 1, false);
                }
        }
        if (notes && sel >= 0 && sel < n && items[sel].note[0]) {  // word-wrapped, up to 3 lines
            const char* s = items[sel].note;
            float ly = 204;
            for (int line = 0; line < 3 && *s; ++line) {
                char buf[256];
                int len = 0, lastSpace = -1;
                for (; s[len] && len < int(sizeof buf) - 1; ++len) {
                    buf[len] = s[len];
                    buf[len + 1] = 0;
                    if (s[len] == ' ') lastSpace = len;
                    if (small->measure(buf) > 440) break;
                }
                if (s[len] && lastSpace > 0) len = lastSpace;
                buf[len] = 0;
                small->draw(20, ly, buf, rgba(200, 205, 215));
                s += len;
                while (*s == ' ') ++s;
                ly += 11;
            }
        }
        icons->drawRich(*small, 70, 240, "{UPDOWN} Choose  {X} Open/change  {LEFTRIGHT} Change  {O} Back  {START} Close", dim);
    }

    // Pause menu like the original's: a column of buttons on the left; difficulty, AE content and the
    // current ship's achievements (RIGHT moves into them, tooltip below) on the right.
    void drawPause(const Item* items, int n, int sel) {
        ui::Skin sk = runUi.skin;
        sk.qb = &batch;
        if (!sk.ok()) return;
        using namespace ui::col;
        const int bx = 12, bw = 118, bh = 20, gap = 3;
        const int h = 10 + n * (bh + gap) + 6;
        sk.window(bx - 6, 12, bw + 12, h);
        int y = 18;
        for (int i = 0; i < n; ++i) {
            sk.button(bx, y, bw, bh, items[i].label, i == sel && pauseFocus == 0 ? 1 : 0);
            y += bh + gap + (i == 0 ? 6 : 0);  // CONTINUE stands apart, like the original
        }
        // Difficulty / AE content boxes and the ship's achievements (the original's info_difficulty,
        // info_dlc, info_achievements look, drawn larger so the labels fit at 480x272).
        const int rx = 152, ry = 14;
        const int diff = runMode && run.active() ? run.difficulty : settings->difficulty;
        auto labelBar = [&](int x, int y, int w, const char* label) {
            sk.box(x + 4, y + 4, w - 8, 15);
            const gfx::Font& f = sk.body->measure(label) <= w - 18 ? *sk.body : *small;  // long translations
            f.draw(float(x + (w - f.measure(label)) / 2), f.inkCenterY(label, float(y) + 11.5f), label, kText);
        };
        auto infoBox = [&](int x, const char* label, const char* value) {
            sk.window(x, ry, 104, 42);
            labelBar(x, ry, 104, label);
            sk.head->draw(float(x + (104 - sk.head->measure(value)) / 2), sk.head->inkCenterY(value, float(ry + 30)), value,
                          kHeadText);
        };
        static const char* const kDiffUp[3] = {"EASY", "NORMAL", "HARD"};
        infoBox(rx, tr("menu_status_difficulty", "Difficulty"), kDiffUp[diff < 0 ? 0 : diff > 2 ? 2 : diff]);
        const bool ae = runMode && run.active() ? run.advanced : settings->advanced;
        infoBox(rx + 110, tr("menu_status_ae_content", "AE Content"), ae ? "ENABLED" : "DISABLED");
        const int ay = ry + 48, aw = 214, ah = 66;
        sk.window(rx, ay, aw, ah);
        labelBar(rx, ay, aw, tr("menu_status_achievements", "Current Ship Achievements"));
        sk.panel(rx + 4, ay + 20, 150, 42);
        sk.panel(rx + 158, ay + 20, 52, 42);
        const std::vector<const data::AchievementDef*> ach = pauseShipAch();
        for (int i = 0; i < int(ach.size()) && i < 3; ++i) {
            const int ix = rx + 12 + i * 47, iy = ay + 25;
            const bool got = profile.hasAchievement(ach[size_t(i)]->id);
            if (const gfx::Texture* t = cache.get(ach[size_t(i)]->img.c_str())) {
                batch.flush();
                plat::Sprite sp{float(ix), float(iy), 32, 32, 0, 0, float(t->w), float(t->h), got ? 0xFFFFFFFFu : 0xFF707070u};
                plat::drawSprites(t->handle, &sp, 1, false);
            }
            const bool on = pauseFocus == 1 && pauseAch == i;
            const uint32_t e = on ? kSel : got ? kText : rgba(120, 120, 120);
            for (int r = 1; r <= (on ? 2 : 1); ++r) {
                batch.rect(ix - r, iy - r, 32 + 2 * r, 1, e);
                batch.rect(ix - r, iy + 31 + r, 32 + 2 * r, 1, e);
                batch.rect(ix - r, iy - r, 1, 32 + 2 * r, e);
                batch.rect(ix + 31 + r, iy - r, 1, 32 + 2 * r, e);
            }
            batch.flush();
        }
        {  // trophy: a flagship victory with this ship
            const std::string bp = runMode && run.active() ? run.shipName : "";
            const int fam = game::Profile::familyOf(bp);
            bool won = false;
            for (int l = 0; fam >= 0 && l < game::Profile::family(fam).layouts; ++l) won |= profile.won(game::Profile::blueprint(fam, l));
            const uint32_t c = won ? rgba(255, 210, 60) : rgba(110, 110, 110);
            const int tx = rx + 178, ty = ay + 30;  // cup: bowl, handles, stem, base
            batch.rect(tx, ty, 13, 8, c);
            batch.rect(tx + 2, ty + 8, 9, 2, c);
            batch.rect(tx + 5, ty + 10, 3, 5, c);
            batch.rect(tx + 2, ty + 15, 9, 3, c);
            batch.rect(tx - 3, ty + 1, 3, 2, c);
            batch.rect(tx - 3, ty + 1, 2, 5, c);
            batch.rect(tx + 13, ty + 1, 3, 2, c);
            batch.rect(tx + 14, ty + 1, 2, 5, c);
            batch.flush();
        }
        if (pauseFocus == 1 && pauseAch < int(ach.size())) {
            const data::AchievementDef& d = *ach[size_t(pauseAch)];
            std::string t = d.desc + (profile.hasAchievement(d.id) ? tl("\n\nUnlocked") : tl("\n\nNot unlocked yet"));
            sk.tooltip(rx, ay + ah + 4, 214, d.name.c_str(), t.c_str());
        }
        // PAUSED, faint, like the original's background text.
        // Under the info boxes (clear of the weapon bar), hidden while the achievement tooltip is up.
        const char* pz = "PAUSED";
        if (pauseFocus == 0) sk.head->draw(float(rx + (214 - sk.head->measure(pz)) / 2), 196, pz, rgba(110, 116, 116));
        icons->drawRich(*small, 8, 256,
                        pauseFocus ? "{LEFTRIGHT} Achievements  {O} Back  {START} Close"
                                   : "{UPDOWN} Choose  {X} Select  {RIGHT} Ship achievements  {START} Close",
                        rgba(190, 195, 205));
    }

    // Options window like the original's: tab "OPTIONS", panels CONTROLS / INTERFACE, AUDIO sliders, CLOSE.
    void drawOptions(const Item* items, int n, int sel) {
        ui::Skin sk = runUi.skin;
        sk.qb = &batch;
        if (!sk.ok()) return;
        using namespace ui::col;
        const int x = 10, y = 8, w = 460, h = 222;
        // Title tab + window.
        sk.window(x, y + 18, w, h - 18);
        const char* tab = tr("options_tab", "OPTIONS");
        const int tw = sk.head->measure(tab) + 34;
        for (int r = 0; r < 22; ++r) {
            const int l = r < 5 ? 5 - r : 0;
            batch.rect(x + 14 + l, y + r, tw + r - l, 1, kPale);
        }
        batch.flush();
        sk.heading(x + 28, y + 6, tab);
        // Panels: left CONTROLS (items 0..2: cursor, button layout, nub beam aim), right INTERFACE
        // (3..5: hints, debug, language), bottom AUDIO (6..7). No CLOSE button: O.
        const int pw = (w - 18) / 2, ph = 92, py = y + 44;
        sk.heading(x + 8, y + 28, tr("escape_controls", "CONTROLS"));
        sk.heading(x + 12 + pw, y + 28, "INTERFACE");
        auto brownPanel = [&](int px, int pyy, int pww, int phh) {
            batch.rect(px, pyy, pww, phh, rgba(150, 215, 222));
            batch.rect(px + 1, pyy + 1, pww - 2, phh - 2, rgba(104, 92, 92, 250));
            batch.flush();
        };
        brownPanel(x + 6, py, pw, ph);
        brownPanel(x + 12 + pw, py, pw, ph);
        // A translated label too long for its space drops to the small font, then loses its end.
        auto fitText = [&](float tx, float ty, const char* s, int maxW, uint32_t c) {
            if (sk.body->measure(s) <= maxW) {
                sk.body->draw(tx, ty, s, c);
                return;
            }
            std::string f = tl(s);
            if (small->measure(f.c_str()) > maxW) {
                while (f.size() > 1 && small->measure((f + ".").c_str()) > maxW) gfx::utf8PopBack(f);
                f += ".";
            }
            small->draw(tx, ty + 2, f.c_str(), c);
        };
        auto row = [&](int i, int rx, int ry) {
            if (i >= n) return;
            const bool on = i == sel;
            if (on) {
                batch.rect(rx - 4, ry - 1, pw - 8, 15, rgba(255, 216, 70, 60));
                batch.flush();
            }
            std::string l = items[i].label;
            if (items[i].kind == Item::Sub) l += "  >";
            fitText(float(rx), float(ry), l.c_str(), pw - 16, on ? kSel : kText);
        };
        for (int i = 0; i < 3; ++i) row(i, x + 16, py + 8 + i * 18);
        for (int i = 3; i < 6; ++i) row(i, x + 22 + pw, py + 8 + (i - 3) * 18);
        // Audio.
        const int ax = x + 110, ay = py + ph + 22, aw = 250, ah = 50;
        sk.heading(ax, ay - 16, tr("options_frame_audio", "AUDIO"));
        brownPanel(ax, ay, aw, ah);
        for (int i = 6; i < 8 && i < n; ++i) {
            const int ry = ay + 8 + (i - 6) * 20;
            const bool on = i == sel;
            fitText(float(ax + 10), float(ry), items[i].label, 96, on ? kSel : kText);
            const int v = items[i].id == kMusicVolume ? settings->musicVolume : settings->soundVolume;
            sk.slider(ax + 110, ry + 3, 120, v, 10, on);
        }
        if (sel >= 0 && sel < n && items[sel].note[0]) small->draw(16, 236, items[sel].note, rgba(200, 205, 215));
        icons->drawRich(*small, 16, 248, "{UPDOWN} Choose  {LEFTRIGHT} Change  {X} Select  {O} Close", rgba(190, 195, 205));
    }

    void drawControls() {
        static const char* kLines[] = {
            "#BASIC",
            "{NUB} Move cursor",
            "{DPAD} Jump cursor between rooms / doors",
            "{L} (tap) Switch D-pad between rooms and doors",
            "{X} Select crew / move crew to room / open-close door",
            "{X} on the FTL button (bottom) Star map / jump",
            "{O} Cancel, deselect",
            "{TRI} {SQ} Power +/- on hovered system",
            "{START} Pause     {SELECT} Menu (tap)",
            "#CREW (HOLD {L})",
            "{L}+{X}{O}{SQ}{TRI} Select crew 1-4",
            "{L}+{DPAD} Select crew 5-8     {L}+{START} Select all",
            "{L}+{SELECT} Crystal lockdown (selected / hovered)",
            "{L} alone or {L}+key (not {R}): cursor back to your ship",
            "    While aiming: {L} own rooms, {R} enemy rooms",
            "#WEAPONS (HOLD {R})",
            "{R}+{X}{O}{SQ}{TRI} Weapon 1-4: aim; press twice = power off",
            "    No enemy: switches weapon power on / off",
            "{R}+{UP}{RIGHT}{DOWN} Drone 1-3     {R}+{LEFT} Autofire",
            "{R}+{START} Ship upgrades & cargo",
            "#SHIP (HOLD {L}+{R})",
            "{X} FTL jump     {TRI} Return to stations (hold: save stations)",
            "{SQ} Open all doors     {O} Close all doors",
            "{UP} Cloak  {DOWN} Teleport  {LEFT} Hack  {RIGHT} Mind control",
            "{START} Battery",
            "#POWER (HOLD {SELECT})",
            "{TRI} {X} Shields +/-     {SQ} {O} Engines +/-",
            "{UPDOWN} Oxygen +/-     {LEFTRIGHT} Medbay +/-",
        };
        const uint32_t white = rgba(240, 240, 240), hi = rgba(255, 200, 60), dim = rgba(150, 155, 170);
        float y = 8 - controlsScroll;
        for (const char* l : kLines) {
            if (l[0] == '#') {
                y += 4;
                icons->drawRich(*font, 12, y, l + 1, hi);
                y += font->lineHeight();
            } else {
                icons->drawRich(*small, 20, y, l, white);
                y += small->lineHeight() - 3;
            }
        }
        // Stop when the last line is just above the footer bar (y 256).
        const int contentH = int(y) + controlsScroll - 8;
        controlsMax = contentH + 8 + 4 > 256 ? contentH + 8 + 4 - 256 : 0;
        batch.rect(0, 256, plat::kScreenW, 16, rgba(0, 0, 0, 220));
        batch.flush();
        icons->drawRich(*small, 160, 256, "{UPDOWN} Scroll   {O} Back", dim);
    }

    // ---- Combat HUD ----
    // UI texture at its stored size (statusUI art is converted at 0.5: drawn 1:1, nearest = crisp).
    const gfx::Texture* uiTex(const char* path, int x, int y, uint32_t tint = 0xFFFFFFFF) {
        const gfx::Texture* t = cache.get(path);
        if (!t) return nullptr;
        plat::Sprite sp{float(x), float(y), float(t->w), float(t->h), 0, 0, float(t->w), float(t->h), tint};
        plat::drawSprites(t->handle, &sp, 1, false);
        return t;
    }

    // UI texture widened to w: columns [0,l) and [tw-r,tw) at 1:1, the middle stretched (nearest).
    // For bar-shaped boxes whose middle is uniform horizontally.
    const gfx::Texture* uiTexSliced(const char* path, int x, int y, int w, int l, int r) {
        const gfx::Texture* t = cache.get(path);
        if (!t) return nullptr;
        const float tw = float(t->w), th = float(t->h);
        plat::Sprite sp[3] = {
            {float(x), float(y), float(l), th, 0, 0, float(l), th, 0xFFFFFFFF},
            {float(x + l), float(y), float(w - l - r), th, float(l), 0, tw - float(r), th, 0xFFFFFFFF},
            {float(x + w - r), float(y), float(r), th, tw - float(r), 0, tw, th, 0xFFFFFFFF},
        };
        plat::drawSprites(t->handle, sp, 3, false);
        return t;
    }

    // Player status, top-left, laid out like the original (img/statusUI art; offsets measured on
    // the art, docs/mechanics/ship-rendering.md "Status HUD"): hull box + 30-segment bar, scrap,
    // shields box with layer squares, fuel / missiles / drone parts, evade + O2 box.
    void drawStatusHud() {
        drawHullRow();
        const game::Ship& s = sim;
        // Store / ship screen up: their windows reach into the shields row; only the top row stays.
        if (!(runMode && runUi.dimsHud(run))) drawStatusHudRest(s);
    }

    // Top row: hull bar, scrap / fuel / missiles / drone parts. Also redrawn above the store and
    // ship screens, which darken everything else.
    void drawHullRow() {
        const game::Ship& s = sim;
        const bool inRun = runMode && run.active();
        // Hull (box art is 385x65 at 0.5; its frame starts ~y 10, so draw 4 px above the screen).
        const int hx = 2, hy = 0;
        const float f = s.hullMax() > 0 ? float(s.hull()) / float(s.hullMax()) : 0.0f;
        const bool crit = f <= 1.0f / 3.0f;
        uiTex(crit ? "img/statusUI/top_hull_red.png" : "img/statusUI/top_hull.png", hx, hy);
        if (const gfx::Texture* m = cache.get("img/statusUI/top_hull_bar_mask.png")) {
            int segs = s.hullMax() > 0 ? (s.hull() * 30 + s.hullMax() - 1) / s.hullMax() : 0;
            segs = segs < 0 ? 0 : segs > 30 ? 30 : segs;
            const float pitch = float(m->w) / 30.0f;
            const float mx = float(hx + 5), my = float(hy);
            plat::Sprite empty{mx, my, float(m->w), float(m->h), 0, 0, float(m->w), float(m->h), rgba(40, 46, 52)};
            plat::drawSprites(m->handle, &empty, 1, false);
            if (segs > 0) {
                float fw = floorf(pitch * float(segs) + 0.5f);
                uint32_t col = f > 2.0f / 3.0f ? rgba(120, 255, 120) : f > 1.0f / 3.0f ? rgba(255, 230, 70) : rgba(255, 80, 60);
                plat::Sprite full{mx, my, fw, float(m->h), 0, 0, fw, float(m->h), col};
                plat::drawSprites(m->handle, &full, 1, false);
            }
        }
        // Label tab (26x14 art: glow + rounded left edge in x 0..5, flat fill, sloped right edge from
        // x 11). Only a plain strip of the fill is stretched to fit "HULL": stretching the left
        // margin too would push the plate's edge in under the text.
        const float textW = small ? float(small->measure("HULL")) : 18.0f;
        if (const gfx::Texture* lt = cache.get(crit ? "img/statusUI/top_hull_red_label.png" : "img/statusUI/top_hull_label.png")) {
            const float cap = 5.0f, split = 11.0f, tw = float(lt->w), th = float(lt->h);
            const float mid = textW > split - cap + 3.0f ? textW - 3.0f : split - cap;  // slope clear of the last letter
            plat::Sprite sp[3] = {
                {float(hx), float(hy), cap, th, 0, 0, cap, th, 0xFFFFFFFF},
                {float(hx) + cap, float(hy), mid, th, cap, 0, split, th, 0xFFFFFFFF},
                {float(hx) + cap + mid, float(hy), tw - split, th, split, 0, tw, th, 0xFFFFFFFF}};
            plat::drawSprites(lt->handle, sp, 3, false);
        }
        if (small) small->draw(float(hx + 6), small->inkCenterY("HULL", float(hy) + 9.0f), "HULL", rgba(30, 40, 46));
        // One row right of the hull box: scrap (runs), then fuel (runs) / missiles / drone parts.
        // Art has ~3 px (scrap) / ~5 px (counters) of transparent glow left of the frame; counters
        // sit 4 px lower so both frames are centred on the hull bar (y ~16).
        float cx = 189;
        if (inRun) {
            cx += float(runUi.resBox(0, cx, 2, run.scrap)) + 2;
            cx += float(runUi.resBox(1, cx, 6, run.fuel, run.fuel <= 3)) + 1;
        }
        cx += float(runUi.resBox(2, cx, 6, s.missiles(), s.missiles() == 0)) + 1;
        runUi.resBox(3, cx, 6, s.droneParts(), s.droneParts() == 0);
    }

    void drawStatusHudRest(const game::Ship& s) {
        // Shields box right under the hull frame (art: frame y 3.5-22.5 of 26 at 0.5; hull frame
        // ends at y 23). Four layer squares (slot centres measured at x 45 + 23 i, y 20 of 135x52).
        const int sx = 2, sy = 21;
        uiTex("img/statusUI/top_shields4_on.png", sx, sy);
        for (int i = 0; i < s.shieldMax() && i < 4; ++i) {
            const int qx = sx + 15 + int(11.5f * float(i) + 0.5f), qy = sy + 2;
            const bool up = i < s.shieldLayers();
            // Hacked shields: the purple hacked squares (filled while the layer is still up).
            const game::SystemState* shs = s.system(data::SYS_SHIELDS);
            const bool hk = shs && shs->hacked > 0;
            const gfx::Texture* q = uiTex(hk ? (up ? "img/statusUI/top_shieldsquare1_hacked_charged.png" : "img/statusUI/top_shieldsquare1_hacked.png")
                                          : up ? "img/statusUI/top_shieldsquare1_on.png" : "img/statusUI/top_shieldsquare1_off.png",
                                          qx, qy);
            if (!up && i == s.shieldLayers() && q) {  // recharging layer: fill from the bottom
                int fh = int(float(q->h - 6) * s.shieldCharge());
                batch.rect(qx + 3, qy + q->h - 3 - fh, q->w - 6, fh, rgba(60, 120, 200, 200));
                batch.flush();
            }
        }
        if (s.superShieldMax() > 0) {  // Zoltan / energy shield: bar under the squares
            batch.rect(sx + 16, sy + 19, int(47.0f * float(s.superShield()) / float(s.superShieldMax())), 3, rgba(120, 255, 140));
            batch.flush();
        }
        // Evade / O2 box under the shields box (frames ~3 px apart).
        const int ex = 2, ey = sy + 23;
        float o2 = 0;
        const data::ShipLayout& L = s.layout();
        for (int i = 0; i < L.roomCount; ++i) o2 += s.roomOxygen(L.rooms[i].id);
        o2 = L.roomCount ? o2 / float(L.roomCount) : 100.0f;
        const bool evRed = s.evasion() <= 0, o2Red = o2 < 25.0f;
        // Art is 52 px wide at 0.5 with a 31 px text window: widened to 64 (icons + right cap kept
        // 1:1, the bar middle stretched) so "100%" fits beside the icons.
        const int ew = 64;
        uiTexSliced(evRed && o2Red ? "img/statusUI/top_evade_oxygen_both_red.png"
                    : evRed        ? "img/statusUI/top_evade_oxygen_up_red.png"
                    : o2Red        ? "img/statusUI/top_evade_oxygen_down_red.png"
                                   : "img/statusUI/top_evade_oxygen.png",
                    ex, ey, ew, 18, 5);
        if (const gfx::Font* f2 = small) {
            char b[16];
            snprintf(b, sizeof b, "%d%%", s.evasion());
            f2->draw(float(ex + ew - 7 - f2->measure(b)), f2->inkCenterY(b, float(ey) + 9.0f), b,
                     s.cloaked() ? rgba(150, 220, 255) : rgba(240, 240, 240));
            snprintf(b, sizeof b, "%d%%", int(o2 + 0.5f));
            f2->draw(float(ex + ew - 7 - f2->measure(b)), f2->inkCenterY(b, float(ey) + 19.5f), b, rgba(240, 240, 240));
        }
        // Activated systems readiness, right of the evade box.
        if (small) {
            // Systems with button art (power HUD) skip the text.
            static const data::SystemId kAct[] = {data::SYS_CLOAKING, data::SYS_TELEPORTER, data::SYS_HACKING,
                                                  data::SYS_MIND, data::SYS_BATTERY};
            static const char* kNm[] = {"CLOAK", "TELE", "HACK", "MIND", "BATT"};
            // Two columns, so even all four plus the clone queue end above the drone bar.
            const int lx = ex + ew + 4, colW = small->measure(tl("CLOAK READY")) + 8, rowH = 11;  // 8 pt ink + 3
            int ly = ey + 2, n = 0;
            for (int k = 0; k < 5; ++k) {
                const game::SystemState* st = s.system(kAct[k]);
                if (!st || power.hasButtonArt(kAct[k])) continue;
                char b2[64];
                if (st->active > 0) snprintf(b2, sizeof b2, "%s %ds", tl(kNm[k]), int(st->active + 0.99f));
                else if (st->charge >= 1.0f && (st->power > 0 || st->subsystem)) snprintf(b2, sizeof b2, tl("%s READY"), tl(kNm[k]));
                else snprintf(b2, sizeof b2, "%s %d%%", tl(kNm[k]), int(st->charge * 100));
                if (kAct[k] == data::SYS_HACKING && battle.hackAttached(0)) snprintf(b2 + strlen(b2), sizeof b2 - strlen(b2), "*");
                const int cx2 = lx + (n % 2) * colW, cy2 = ly + (n / 2) * rowH;
                ++n;
                batch.rect(cx2 - 2, cy2 + 1, small->measure(b2) + 4, rowH, rgba(0, 0, 0, 190));
                batch.flush();
                small->draw(float(cx2), float(cy2), b2, st->charge >= 1.0f ? rgba(120, 230, 120) : rgba(170, 175, 190));
            }
            ly += (n + 1) / 2 * rowH;
            // Clone bay queue: "Cloning N" + progress of the next clone (red while it can't run).
            if (s.cloneCount() > 0) {
                const game::SystemState* cb = s.system(data::SYS_CLONEBAY);
                const bool on = cb && cb->power > 0 && cb->usable() > 0 && cb->hacked <= 0;
                const uint32_t col = on ? rgba(120, 230, 120) : rgba(255, 90, 70);
                char b3[64];
                snprintf(b3, sizeof b3, tl("Cloning %d"), s.cloneCount());
                const int bx = lx + small->measure(b3) + 4;
                batch.rect(lx - 2, ly + 1, bx + 43 - lx, rowH, rgba(0, 0, 0, 190));
                batch.rect(bx - 1, ly + 2, 42, 6, rgba(0, 0, 0, 220));
                batch.rect(bx, ly + 3, 40, 4, rgba(50, 55, 60));
                batch.rect(bx, ly + 3, int(40 * s.cloneFrac()), 4, col);
                batch.flush();
                small->draw(float(lx), float(ly), b3, col);
            }
        }
    }

    void drawHullAndShields(int x, int y, const game::Ship& s, bool compact) {
        // Hull: one segment per point (compact: 2 px wide), green -> yellow -> red by fraction.
        int seg = compact ? 2 : 3;
        float f = s.hullMax() ? float(s.hull()) / s.hullMax() : 0;
        uint32_t col = f > 0.5f ? rgba(90, 230, 90) : f > 0.25f ? rgba(240, 200, 60) : rgba(240, 60, 50);
        batch.rect(x - 1, y - 1, s.hullMax() * seg + 1, 8, rgba(0, 0, 0, 200));
        for (int i = 0; i < s.hullMax(); ++i) batch.rect(x + i * seg, y, seg - 1, 6, i < s.hull() ? col : rgba(50, 55, 60));
        // Shields: one box per layer (blue = up, outline = recharging), charge sliver under the next one.
        int sy = y + 9;
        for (int i = 0; i < s.shieldMax(); ++i) {
            int sx = x + i * 12;
            bool up = i < s.shieldLayers();
            batch.rect(sx, sy, 10, 6, rgba(20, 30, 40, 220));
            if (up) batch.rect(sx + 1, sy + 1, 8, 4, rgba(90, 170, 255));
            else if (i == s.shieldLayers()) batch.rect(sx + 1, sy + 1, int(8 * s.shieldCharge()), 4, rgba(60, 100, 160));
        }
        // Zoltan super shield: green pips after the shield boxes.
        for (int i = 0; i < s.superShieldMax(); ++i) {
            int sx = x + s.shieldMax() * 12 + 4 + i * 5;
            batch.rect(sx, sy, 4, 6, i < s.superShield() ? rgba(120, 255, 140) : rgba(30, 50, 35, 200));
        }
        batch.flush();
        if (!compact && small) {
            char buf[96];
            snprintf(buf, sizeof buf, tl("EVADE %d%%%s"), s.evasion(), s.cloaked() ? tl("  CLOAKED") : "");
            small->draw(float(x), float(sy + 6), buf, s.cloaked() ? rgba(150, 220, 255) : rgba(200, 210, 230));
            // Missiles / drone parts counters (game art), like the original's top bar.
            int bx = x + small->measure(buf) + 8;
            bx += runUi.resBox(2, float(bx), float(sy + 2), s.missiles(), s.missiles() == 0) + 3;
            runUi.resBox(3, float(bx), float(sy + 2), s.droneParts(), s.droneParts() == 0);
            // Activated systems readiness.
            static const data::SystemId kAct[] = {data::SYS_CLOAKING, data::SYS_TELEPORTER, data::SYS_HACKING,
                                                  data::SYS_MIND, data::SYS_BATTERY};
            static const char* kNm[] = {"CLOAK", "TELE", "HACK", "MIND", "BATT"};
            int lx = x;
            for (int k = 0; k < 5; ++k) {
                const game::SystemState* st = s.system(kAct[k]);
                if (!st || power.hasButtonArt(kAct[k])) continue;
                char b2[64];
                if (st->active > 0) snprintf(b2, sizeof b2, "%s %ds", tl(kNm[k]), int(st->active + 0.99f));
                else if (st->charge >= 1.0f && (st->power > 0 || st->subsystem)) snprintf(b2, sizeof b2, tl("%s READY"), tl(kNm[k]));
                else snprintf(b2, sizeof b2, "%s %d%%", tl(kNm[k]), int(st->charge * 100));
                if (kAct[k] == data::SYS_HACKING && battle.hackAttached(0)) snprintf(b2 + strlen(b2), sizeof b2 - strlen(b2), "*");
                small->draw(float(lx), float(sy + 24), b2, st->charge >= 1.0f ? rgba(120, 230, 120) : rgba(170, 175, 190));
                lx += small->measure(b2) + 6;
            }
        }
    }

    // FTL jump button from the original art (img/buttons/FTL, 0.5): base box (frame 3.5-45.5 x
    // 3.5-24, interior 5-44 x 5-22), the 10 loading bars (37x15) fill its interior with the drive
    // charge, "FTL" / "JUMP" outlined on top. Red box when a jump is impossible (no fuel);
    // "READY!" art above it once the drive is charged in a fight. Cursor + X (or L+R+X) = Cmd::Jump.
    // Pilot / engines pull-out above the FTL button (img/buttons/FTL at 0.5, drawn flipped so its tab
    // opens onto the button), only while the pilot is off his seat or the engines are down: a lamp per
    // compartment, green when fine, red and blinking when not; plus a "WARNING!" line with a leader
    // to it after a jump was tried without a pilot, or with the engines destroyed (text_misc
    // "warning_engine"). Returns the top of what it drew (y when hidden).
    static constexpr int kFtlBaseW = 49;
    int drawFtlPullout(int x, int y) {
        const game::SystemState* eng = sim.system(data::SYS_ENGINES);
        const bool noPilot = !sim.pilotReady(), noEng = eng && eng->usable() <= 0;
        if (!noPilot && !noEng) return y;
        const gfx::Texture* pt = cache.get("img/buttons/FTL/ftl_pullout_red.png");
        const int pw = pt ? int(pt->w) : 38, ph = pt ? int(pt->h) : 25;
        const int px = x + (kFtlBaseW - pw) / 2, py = y + 4 - ph;  // mirror of the old y + 23 under the button
        if (pt) {
            plat::Sprite sp{float(px), float(py), float(pw), float(ph), 0, float(pt->h), float(pt->w), 0, 0xFFFFFFFFu};
            plat::drawSprites(pt->handle, &sp, 1, false);
        }
        const int ly = py + ph - 11;  // lamp centres: 11 px from the tab's open edge, as before
        const bool blink = int(t * 3.0f) & 1;
        const char* pl = !noPilot ? "FTL_pilot_on" : blink ? "FTL_pilot_off1" : "FTL_pilot_off2";
        const char* el = !noEng ? "FTL_engine_on" : blink ? "FTL_engine_off1" : "FTL_engine_off2";
        char path[64];
        snprintf(path, sizeof path, "img/buttons/FTL/%s.png", pl);
        if (const gfx::Texture* tx = cache.get(path)) uiTex(path, px + 11 - int(tx->w) / 2, ly - int(tx->h) / 2);
        snprintf(path, sizeof path, "img/buttons/FTL/%s.png", el);
        if (const gfx::Texture* tx = cache.get(path)) uiTex(path, px + 26 - int(tx->w) / 2, ly - int(tx->h) / 2);
        if (!small || !((noPilot && ftlWarnT > 0) || noEng)) return py;
        const char* msg = noEng ? text.get("warning_engine") : "NO PILOT";
        const char* head = text.get("warning_warning");
        const uint32_t red = rgba(255, 90, 70);
        const int tw = std::max(small->measure(head), small->measure(msg));
        const int tx = x - tw - 12, ty = ly - 24;  // left of the pull-out; the leader ends at its lamps
        for (int k = 0; k < 2; ++k) {
            const char* s = k ? msg : head;
            const int sx = tx + tw - small->measure(s), sy = ty + k * 14;
            for (int o = 0; o < 8; ++o) {
                static const int8_t kO[8][2] = {{-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};
                small->draw(float(sx + kO[o][0]), float(sy + kO[o][1]), s, rgba(20, 8, 8));
            }
            small->draw(float(sx), float(sy), s, red);
        }
        // Leader: rule under the headline, then a diagonal down to the pull-out.
        batch.rect(tx, ty + 12, tw + 2, 1, red);
        for (int k = 0; k < 12; ++k) batch.rect(tx + tw + 2 + k, ty + 12 + k, 1, 1, red);
        batch.flush();
        return py;
    }

    // Hover info like the original: "FTL Drive" over the 10-bar gauge (img/buttons/FTL loading bars at 2x)
    // and a green CHARGING / READY line.
    void drawFtlTooltip(int x, int y, float ftl, bool ready) {  // y: top of the button stack
        if (!small) return;
        const gfx::Texture* off = cache.get("img/buttons/FTL/FTL_loadingbars_off.png");
        const gfx::Texture* on = cache.get("img/buttons/FTL/FTL_loadingbars.png");
        if (!off || !on) return;
        const int bw = int(off->w) * 2, bh = int(off->h) * 2;
        const int pw = bw + 16, ph = bh + 42;
        int px = x + kFtlBaseW / 2 - pw / 2, py = y - ph - 4;
        px = std::max(2, std::min(px, 478 - pw));
        py = std::max(2, py);
        batch.rect(px, py, pw, ph, rgba(8, 10, 14, 235));
        batch.rect(px, py, pw, 1, rgba(70, 76, 84));
        batch.rect(px, py + ph - 1, pw, 1, rgba(70, 76, 84));
        batch.rect(px, py, 1, ph, rgba(70, 76, 84));
        batch.rect(px + pw - 1, py, 1, ph, rgba(70, 76, 84));
        batch.flush();
        const char* title = "FTL Drive";
        small->draw(float(px + (pw - small->measure(title)) / 2), float(py + 4), title, rgba(200, 205, 210));
        const int bx = px + 8, by = py + 17;
        plat::Sprite so{float(bx), float(by), float(bw), float(bh), 0, 0, float(off->w), float(off->h), 0xFFFFFFFFu};
        plat::drawSprites(off->handle, &so, 1, false);
        const float fw = floorf(float(on->w) * ftl + 0.5f);
        if (fw > 0) {
            plat::Sprite sp{float(bx), float(by), fw * 2, float(bh), 0, 0, fw, float(on->h), 0xFFFFFFFFu};
            plat::drawSprites(on->handle, &sp, 1, false);
        }
        const char* st = ready ? "READY" : "CHARGING";
        small->draw(float(px + (pw - small->measure(st)) / 2), float(by + bh + 5), st, rgba(110, 230, 90));
    }

    void drawFtlButton() {
        if (!runMode || !run.active()) return;
        const int x = power.ftlX(), y = power.ftlY();
        const float ftl = sim.ftlCharge() < 0 ? 0 : sim.ftlCharge() > 1 ? 1 : sim.ftlCharge();
        const bool ready = ftl >= 1.0f, combat = run.phase() == game::Run::Phase::Combat;
        const bool noFuel = run.fuel <= 0;
        const int h = input.hovered();
        const bool hover = h >= 0 && targets.items[h].kind == ui::TargetKind::Button && targets.items[h].id == ui::kButtonJump;
        if (noFuel && cache.get("img/buttons/FTL/FTL_base_red.png"))  // 110x67: 6 px of glow around the 98x55 box
            uiTex("img/buttons/FTL/FTL_base_red.png", x - 3, y - 3);
        else
            uiTex("img/buttons/FTL/FTL_base.png", x, y);
        int top = drawFtlPullout(x, y);
        // Charging: "CHARGING" in the original's outlined yellow over the button (and the pull-out).
        if (!ready) {
            const gfx::Font* f = outlined ? outlined : small;
            if (f) {
                const char* st = "CHARGING";
                const float lx = floorf(float(x) + 24.5f - float(f->measure(st)) / 2);
                const float ly = float(top - f->lineHeight() - 1);
                if (!outlined)
                    for (int k = 0; k < 8; ++k) {
                        static const int8_t kO[8][2] = {{-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};
                        f->draw(lx + kO[k][0], ly + kO[k][1], st, rgba(16, 24, 32));
                    }
                f->draw(lx, ly, st, rgba(255, 215, 60));
                top = int(ly) - 1;
            }
        }
        const int bx = x + 6, by = y + 6;
        // Bars not yet reached are left out (the box interior shows), not drawn greyed.
        if (const gfx::Texture* tex = cache.get("img/buttons/FTL/FTL_loadingbars.png")) {
            const float fw = floorf(float(tex->w) * ftl + 0.5f);
            if (fw > 0) {
                plat::Sprite sp{float(bx), float(by), fw, float(tex->h), 0, 0, fw, float(tex->h),
                                ready ? rgba(140, 255, 140) : 0xFFFFFFFFu};
                plat::drawSprites(tex->handle, &sp, 1, false);
            }
        }
        if (hover) {
            batch.rect(x + 5, y + 5, 39, 17, rgba(120, 200, 255, 70));
            batch.flush();
            if (combat) drawFtlTooltip(x, top, ftl, ready);
        }
        if (small && (ready || hover)) {
            // The game's own short label (ССД, SAUT, ワープ, ...); "FTL" if a translation is wider than the box.
            const char* lb = ready && text.has("button_jump") ? text.get("button_jump") : ready ? "JUMP" : "FTL";
            if (small->measure(lb) > 37) lb = "FTL";
            const uint32_t col = hover ? rgba(255, 230, 90) : noFuel ? rgba(255, 110, 90)
                               : ready ? rgba(140, 255, 140) : rgba(200, 210, 220);
            const float lx = floorf(float(x) + 24.5f - float(small->measure(lb)) / 2), ly = small->inkCenterY(lb, float(y) + 13.5f);
            for (int k = 0; k < 8; ++k) {  // dark outline: readable over lit and unlit bars
                static const int8_t kO[8][2] = {{-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};
                small->draw(lx + kO[k][0], ly + kO[k][1], lb, rgba(16, 24, 32));
            }
            small->draw(lx, ly, lb, col);
        }
        // "READY! Click to jump!" (art centred in a 128x128 texture: ink x 16-112, y 44-84).
        if (ready && combat && !noFuel && sim.pilotReady())
            if (const gfx::Texture* tex = cache.get("img/buttons/Top_FTL_ready.png")) {
                const float a = 0.75f + 0.25f * sinf(t * 5.0f);
                const int ia = int(255 * a);
                plat::Sprite sp{float(x + ui::PowerHud::kFtlW / 2 - int(tex->w) / 2), float(top - 1 - int(tex->h) * 84 / 128),
                                float(tex->w), float(tex->h), 0, 0, float(tex->w), float(tex->h), rgba(255, 255, 255, ia)};
                plat::drawSprites(tex->handle, &sp, 1, false);
            }
    }

    void drawDroneBar() {
        const auto& ds = sim.drones();
        if (ds.empty() || !small || !icons) return;
        if (!(in.held & plat::BTN_R)) return;  // drone panel only while R is held
        static const char* kKeys[3] = {"{UP}", "{RIGHT}", "{DOWN}"};
        // Same slot style as the weapon bar, one row above it.
        const int x0 = 268, y0 = 176, w = 51, h = 32;
        const bool noParts = sim.droneParts() <= 0;
        for (int i = 0; i < int(ds.size()) && i < 3; ++i) {
            const game::DroneState& d = ds[size_t(i)];
            const int x = x0 + i * (w + 1);
            const bool dry = noParts && !d.deployed && !d.powered;  // cannot be launched
            batch.rect(x, y0, w, h, rgba(15, 20, 28, 220));
            batch.rect(x, y0, w, 1, rgba(90, 100, 120));
            for (int p = 0; p < d.bp->power; ++p)
                batch.rect(x + w - 6 - p * 5, y0 + 3, 4, 4, d.powered ? rgba(110, 230, 90) : rgba(60, 60, 66));
            batch.rect(x + 2, y0 + h - 5, w - 4, 3, !d.powered ? rgba(70, 70, 75) : rgba(90, 230, 90));
            batch.flush();
            const char* nm = !d.bp->shortId.empty() ? text.get(d.bp->shortId.c_str()) : d.bp->shortText.c_str();
            char label[48];
            snprintf(label, sizeof label, "{R}%s", kKeys[i]);
            icons->drawRich(*small, float(x + 2), float(y0 - 2), label, rgba(200, 200, 210));
            const std::string nb = uiShort(nm, *small, kWeaponNameW);
            small->draw(float(x + 2), float(y0 + 10), nb.c_str(),
                        dry ? rgba(255, 90, 70) : d.powered ? rgba(235, 235, 235) : d.deployed ? rgba(170, 200, 170) : rgba(130, 130, 140));
        }
        if (noParts) small->draw(float(x0 + 2), float(y0 - 11), "NO DRONES", rgba(255, 90, 70));
        batch.flush();
    }

    // Cursor texture: the mode's art, else the plain pointer.
    const gfx::Texture* cursorTex() {
        const gfx::Texture* t = cache.get(cursorArt());
        return t ? t : cache.get("img/mouse/pointerValid.png");
    }
    // Cursor art per aiming mode (img/mouse); crosshairs light up over an enemy room.
    const char* cursorArt() const {
        const int h = input.hovered();
        const bool onEnemy = h >= 0 && targets.items[h].kind == ui::TargetKind::EnemyRoom;
        switch (aim) {
            case Aim::None: return "img/mouse/pointerValid.png";
            case Aim::Hack: return onEnemy ? "img/mouse/mouse_hacking_valid.png" : "img/mouse/mouse_hacking.png";
            case Aim::Mind: return onEnemy ? "img/mouse/mouse_mind_valid.png" : "img/mouse/mouse_mind.png";
            case Aim::Teleport: return "img/mouse/mouse_teleport_out1.png";
            case Aim::Recall: return "img/mouse/mouse_teleport_in1.png";
            default: return onEnemy ? "img/mouse/mouse_crosshairs_valid.png" : "img/mouse/mouse_crosshairs.png";
        }
    }

    void drawResultAndToast() {
        using R = game::Battle::Result;
        if (enemyOk && small && !battle.environment().empty()) {
            const std::string& e = battle.environment();
            const char* nm = e == "asteroid" ? "ASTEROID FIELD" : e == "sun" ? "SOLAR FLARES" : e == "pulsar" ? "PULSAR"
                           : e == "storm" ? "ION STORM: REACTOR HALVED" : e == "PDS" ? "ANTI-SHIP BATTERY"
                           : e == "nebula" ? "NEBULA" : e.c_str();
            // Original warning triangle (img/warnings/danger_*) before the name.
            const char* ic = e == "asteroid" ? "danger_asteroids" : e == "sun" ? "danger_star" : e == "pulsar" ? "danger_pulsar"
                           : e == "storm" ? "danger_storm" : e == "PDS" ? (battle.asbFriendly() ? "danger_pds_green" : "danger_pds") : e == "nebula" ? "danger_nebula" : nullptr;
            int tx = kEnemyPanelX + 4;
            if (ic) {
                char ip[64];
                snprintf(ip, sizeof ip, "img/warnings/%s.png", ic);
                if (const gfx::Texture* it = uiTex(ip, tx, kEnemyPanelY + 12 - 2)) tx += int(it->w) + 3;
            }
            small->draw(float(tx), float(kEnemyPanelY + 12), nm, rgba(255, 150, 90));
            if (battle.asbFriendly())  // friendly batteries: green note under the icon (text_misc warning_pds_allies)
                small->draw(float(tx), float(kEnemyPanelY + 24), text.get("warning_pds_allies"), rgba(120, 255, 140));
        }
        if (small && battle.asbLocked() && battle.asbTarget() == 0) {  // lock-on signal: a real shot is coming
            std::string m = text.get("warning_pds_locked");
            const bool on = (plat::timeUs() / 250000) & 1;
            int y = 30;
            for (size_t pos = 0; pos <= m.size();) {  // text has a literal "\n" (or newline) between the lines
                size_t e2 = m.find("\\n", pos), skip = 2;
                const size_t nl = m.find('\n', pos);
                if (nl != std::string::npos && (e2 == std::string::npos || nl < e2)) e2 = nl, skip = 1;
                if (e2 == std::string::npos) e2 = m.size(), skip = 0;
                const std::string line = m.substr(pos, e2 - pos);
                small->draw(float(plat::kScreenW / 2 - small->measure(line.c_str()) / 2), float(y), line.c_str(),
                            on ? rgba(255, 70, 50) : rgba(255, 190, 90));
                y += 11;
                pos = e2 + skip;
                if (!skip) break;
            }
        }
        const char* msg = nullptr;
        uint32_t col = rgba(120, 255, 140);
        // Sandbox only: in a run the outcome is shown by the run's dialogs / game over screen.
        switch (runMode || !enemyOk ? R::None : battle.result()) {
            case R::EnemyDestroyed: msg = "ENEMY DESTROYED"; break;
            case R::EnemyCrewDead: msg = "ENEMY CREW ELIMINATED"; break;
            case R::PlayerDestroyed: msg = "YOUR SHIP WAS DESTROYED"; col = rgba(255, 90, 70); break;
            case R::PlayerCrewDead: msg = "YOUR CREW IS DEAD"; col = rgba(255, 90, 70); break;
            case R::None: break;
        }
        if (msg && font) {
            int w = font->measure(msg);
            batch.rect(plat::kScreenW / 2 - w / 2 - 10, 100, w + 20, font->lineHeight() + 18, rgba(0, 0, 0, 210));
            batch.flush();
            font->draw(float(plat::kScreenW / 2 - w / 2), 103, msg, col);
            if (small) {
                const char* sub = "Menu > Developer: next enemy / restart";
                small->draw(float(plat::kScreenW / 2 - small->measure(sub) / 2), float(104 + font->lineHeight()), sub,
                            rgba(200, 200, 210));
            }
        }
        if (toastT > 0 && toast[0] && small) {
            int w = small->measure(toast);
            int a = toastT > 0.5f ? 255 : int(toastT * 510);
            batch.rect(plat::kScreenW / 2 - w / 2 - 6, 78, w + 12, 14, rgba(0, 0, 0, a * 200 / 255));
            batch.flush();
            small->draw(float(plat::kScreenW / 2 - w / 2), 77, toast, rgba(255, 220, 120, a));
        }
    }

    const gfx::Texture* animTex(const char* animName, const data::Anim*& a, int& cols, int& rows) {
        a = anims.anim(animName);
        const data::AnimSheet* sh = a ? anims.sheet(a->sheet.c_str()) : nullptr;
        const gfx::Texture* t = sh ? cache.get(sh->path.c_str()) : nullptr;
        if (!t) return nullptr;
        cols = sh->fw > 0 && t->origW >= sh->fw ? t->origW / sh->fw : 1;
        rows = sh->fh > 0 && t->origH >= sh->fh ? t->origH / sh->fh : 1;
        return t;
    }

    // Thick line out of small rects (no line primitive on the quad batch).
    void drawLine(float x0, float y0, float x1, float y1, uint32_t col, int thick) {
        float dx = x1 - x0, dy = y1 - y0;
        int steps = int(fmaxf(fabsf(dx), fabsf(dy))) + 1;
        if (steps > 600) steps = 600;
        for (int i = 0; i <= steps; i += 1) {
            float f = float(i) / float(steps);
            batch.rect(int(x0 + dx * f) - thick / 2, int(y0 + dy * f) - thick / 2, thick, thick, col);
        }
    }

    // Anti-aliased-looking beam: soft glow, solid core, bright centre. Drawn as 1-px strips
    // across the line so overlapping steps don't stack alpha. Colours premultiplied (rgba()).
    void drawBeam(float x0, float y0, float x1, float y1, bool blocked, float scale = 1.0f) {
        const uint32_t glow = blocked ? rgba(110, 160, 255, 70) : rgba(255, 30, 20, 80);
        const uint32_t core = blocked ? rgba(130, 180, 255, 220) : rgba(240, 40, 30, 240);
        const uint32_t hot = blocked ? rgba(220, 235, 255, 255) : rgba(255, 170, 150, 255);
        const int tg = scale >= 1.0f ? 7 : 5, tc = scale >= 1.0f ? 3 : 2;
        const float dx = x1 - x0, dy = y1 - y0;
        const bool xMajor = fabsf(dx) >= fabsf(dy);
        int steps = int(xMajor ? fabsf(dx) : fabsf(dy)) + 1;
        if (steps > 600) steps = 600;
        for (int pass = 0; pass < 3; ++pass) {
            const int t = pass == 0 ? tg : pass == 1 ? tc : 1;
            const uint32_t c = pass == 0 ? glow : pass == 1 ? core : hot;
            for (int i = 0; i <= steps; ++i) {
                const float f = float(i) / float(steps);
                const int x = int(x0 + dx * f), y = int(y0 + dy * f);
                if (xMajor) batch.rect(x, y - t / 2, 1, t, c);
                else batch.rect(x - t / 2, y, t, 1, c);
            }
        }
    }

    // Screen position of a space drone of `side` (combat drones orbit the enemy, defense drones their owner).
    bool droneScreenPos(int side, int slot, float& x, float& y) {
        game::Ship& own = side == 0 ? sim : enemy;
        const game::DroneState* dp = nullptr;
        if (slot >= game::Battle::kSurgeSlot) {  // flagship power surge drone
            const size_t i = size_t(slot - game::Battle::kSurgeSlot);
            if (i < battle.surgeDrones().size()) dp = &battle.surgeDrones()[i];
        } else if (slot >= 0 && slot < int(own.drones().size())) {
            dp = &own.drones()[size_t(slot)];
        }
        if (!dp) return false;
        const game::DroneState& d = *dp;
        bool attack = d.bp->kind == data::DroneType::Combat;
        int around = attack ? 1 - side : side;
        game::ShipView& sv = around == 0 ? ship : enemyView;
        const game::View& v = around == 0 ? view : eview;
        if (around == 1 && !enemyOk) return false;
        float x0, y0, x1, y1;
        sv.bounds(x0, y0, x1, y1);
        float cx = v.sx((x0 + x1) / 2), cy = v.sy((y0 + y1) / 2);
        float rx = (x1 - x0) * v.scale * 0.55f, ry = (y1 - y0) * v.scale * 0.55f;
        x = cx + cosf(d.angle) * rx;
        y = cy + sinf(d.angle) * ry;
        return true;
    }

    // One hacking drone sprite (31x49 art, legs pointing down in the art) centred at screen (x, y),
    // turned by `angle` (radians clockwise), at world scale `sc`. Frame of `anim` at time t (held on
    // the last frame), then optional same-size overlay art (lights) with opacity `ovA` 0..255.
    bool drawHackSprite(float x, float y, float angle, float sc, const char* anim, float t, const char* overlay, int ovA) {
        // `anim`: an anim name from data/dlcAnimations.xml, or a plain single-frame image path ("img/...").
        const data::Anim* a = nullptr;
        int cols = 1, rows = 1;
        const bool still = strncmp(anim, "img/", 4) == 0;
        const gfx::Texture* tex = still ? cache.get(anim) : animTex(anim, a, cols, rows);
        if (!tex || cols <= 0 || rows <= 0) return false;
        const float fu = float(tex->w) / cols, fv = float(tex->h) / rows;
        const float w = float(tex->origW) / cols * sc, h = float(tex->origH) / rows * sc;
        int col = 0, row = 0;
        if (a) {
            const int len = a->length > 0 ? a->length : 1;
            int frame = a->time > 0 ? int(t / a->time * len) : len - 1;
            if (frame >= len) frame = len - 1;
            if (frame < 0) frame = 0;
            col = a->x + frame;
            row = rows - 1 - a->y;
        }
        // Quarter turns (attached drones sit square on a wall): pixel-snapped, nearest filtering.
        const float q = angle / 1.57079633f;
        const int qi = int(lroundf(q));
        const bool square = fabsf(q - float(qi)) < 1e-3f;
        plat::Sprite sp{x - w / 2, y - h / 2, w, h, col * fu, row * fv, (col + 1) * fu, (row + 1) * fv, 0xFFFFFFFF};
        if (square) {
            sp.rot = uint8_t(qi & 3);
            if (sp.rot & 1) {  // dst rect = on-screen extents
                sp.w = h;
                sp.h = w;
            }
            sp.x = floorf(x - sp.w / 2 + 0.5f);
            sp.y = floorf(y - sp.h / 2 + 0.5f);
        } else {
            sp.angle = angle;
        }
        plat::drawSprites(tex->handle, &sp, 1, !square);
        if (overlay && ovA > 0) {
            if (const gfx::Texture* o = cache.get(overlay)) {
                plat::Sprite os = sp;
                os.u0 = os.v0 = 0;
                os.u1 = float(o->w);
                os.v1 = float(o->h);
                os.abgr = uint32_t(ovA > 255 ? 255 : ovA) * 0x01010101u;
                plat::drawSprites(o->handle, &os, 1, !square);
            }
        }
        return true;
    }

    // Attached hacking drones (both sides) on the wall of the hacked room: landing anim, legs
    // extending into the hull, then the drone at rest with blinking leg lights; during a hack pulse
    // the lit art (drone_hack_on) with the big glow. Timings / placement UNVERIFIED,
    // docs/mechanics/hacking.md.
    void drawHackDrones() {
        if (!enemyOk) return;
        for (int s = 0; s < 2; ++s) {
            const game::Battle::Hack& hk = battle.hack(s);
            if (!hk.attached) continue;
            const game::ShipView& target = s == 0 ? enemyView : ship;
            const game::View& tv = s == 0 ? eview : view;
            const game::Ship& own = s == 0 ? sim : enemy;
            const float ux = cosf(hk.angle), uy = sinf(hk.angle);
            // body (land art bottom 8.5 px below the art centre) on the wall; legs reach ~6 px past it
            const float x = tv.sx(target.gridToWorldX(hk.x)) + ux * 8.5f * tv.scale;
            const float y = tv.sy(target.gridToWorldY(hk.y)) + uy * 8.5f * tv.scale;
            const float ang = atan2f(ux, -uy);
            const game::SystemState* hs = own.system(data::SYS_HACKING);
            const bool pulse = hs && hs->active > 0;
            const float kLand = 0.3f, kExtend = 1.0f;  // anim times (data/dlcAnimations.xml)
            bool ok;
            if (hk.t < kLand) ok = drawHackSprite(x, y, ang, tv.scale, "drone_hack_land", hk.t, nullptr, 0);
            else if (hk.t < kLand + kExtend)
                ok = drawHackSprite(x, y, ang, tv.scale, "drone_hack_extend", hk.t - kLand, nullptr, 0);
            else if (pulse) {
                const int a = 170 + int(85.0f * sinf(t * 9.0f));
                ok = drawHackSprite(x, y, ang, tv.scale, "img/ship/drones/drone_hack_on.png", 0,
                                    "img/ship/drones/drone_hack_light2.png", a);
            } else {
                const int a = int(255.0f * (0.5f + 0.5f * sinf(t * 4.0f)));
                ok = drawHackSprite(x, y, ang, tv.scale, "img/ship/drones/drone_hack_base.png", 0,
                                    "img/ship/drones/drone_hack_light1.png", a);
            }
            if (!ok) {
                batch.rect(int(x) - 3, int(y) - 3, 6, 6, rgba(200, 120, 255));
                batch.flush();
            }
        }
    }

    void drawSpaceDrones() {
        drawHackDrones();
        for (int s = 0; s < 2; ++s) {
            if (s == 1 && !enemyOk) continue;
            game::Ship& own = s == 0 ? sim : enemy;
            const int nOwn = int(own.drones().size());
            const int nSurge = s == 1 ? int(battle.surgeDrones().size()) : 0;
            for (int k = 0; k < nOwn + nSurge; ++k) {
                const int i = k < nOwn ? k : game::Battle::kSurgeSlot + (k - nOwn);
                const game::DroneState& d = k < nOwn ? own.drones()[size_t(k)] : battle.surgeDrones()[size_t(k - nOwn)];
                // surge drones stay visible until their last shot lands
                const bool shown = k < nOwn ? d.deployed && d.powered : d.deployed || d.flash > 0;
                if (!shown) continue;
                if (d.bp->kind != data::DroneType::Combat && d.bp->kind != data::DroneType::Defense) continue;
                float x, y;
                if (!droneScreenPos(s, i, x, y)) continue;
                char path[96];
                snprintf(path, sizeof path, "img/ship/drones/%s_base.png", d.bp->droneImage.c_str());
                const gfx::Texture* t = cache.get(path);
                uint32_t tint = d.flash > 0 ? rgba(255, 255, 200) : 0xFFFFFFFF;
                if (t) {
                    float w = t->origW * 0.375f, h = t->origH * 0.375f;
                    plat::Sprite sp{floorf(x - w / 2), floorf(y - h / 2), w, h, 0, 0, float(t->w), float(t->h), tint};
                    sp.flipX = s == 1;
                    plat::drawSprites(t->handle, &sp, 1, true);
                } else {
                    batch.rect(int(x) - 3, int(y) - 3, 6, 6, s == 0 ? rgba(120, 220, 120) : rgba(230, 100, 90));
                    batch.flush();
                }
            }
        }
    }

    void drawProjectiles() {
        for (int pass = 0; pass < 2; ++pass)
        for (const game::Projectile& p : pass ? battle.fakeShots() : battle.projectiles()) {
            const bool fromPlayer = p.fromSide == 0;
            game::ShipView& shooter = fromPlayer ? ship : enemyView;
            game::ShipView& target = fromPlayer ? enemyView : ship;
            const game::View& sv = fromPlayer ? view : eview;
            const game::View& tv = fromPlayer ? eview : view;
            if (!enemyOk && !(battle.hazardOnly() && p.kind == game::ProjKind::Shot && !fromPlayer)) continue;
            float mx = 0, my = 0;  // hazard-only: rocks come from nowhere (outTime 0)
            float tx = target.gridToWorldX(p.tx), ty = target.gridToWorldY(p.ty);
            if (!enemyOk) {
            } else if (p.artRoom >= 0) shooter.roomCenter(p.artRoom, mx, my);  // artillery: out of its room
            else if (!shooter.mountWorld(p.weaponSlot, mx, my)) shooter.roomCenter(0, mx, my);
            float ax = sv.sx(mx), ay = sv.sy(my), bx = tv.sx(tx), by = tv.sy(ty);
            if (p.droneSlot >= 0 && p.kind != game::ProjKind::BoarderDrone) {
                float dx, dy;
                if (droneScreenPos(p.fromSide, p.droneSlot, dx, dy)) {  // drone shot: straight from the drone
                    float f = p.inTime > 0 ? fminf(1.0f, p.t / p.inTime) : 1.0f;
                    if (p.kind == game::ProjKind::Beam) {
                        if (!p.resolved) continue;
                    } else {
                        batch.rect(int(dx + (bx - dx) * f) - 1, int(dy + (by - dy) * f) - 1, 3, 3, rgba(255, 160, 80));
                        batch.flush();
                        continue;
                    }
                }
            }
            if (p.kind == game::ProjKind::Beam) {
                if (!p.resolved) continue;  // charging up / travelling: invisible
                float hx = tv.sx(target.gridToWorldX(p.tx + (p.bx1 - p.tx) * p.sweep));
                float hy = tv.sy(target.gridToWorldY(p.ty + (p.by1 - p.ty) * p.sweep));
                const Rc& dstRc = fromPlayer ? kEnemyRc : kPlayerRc;
                if (p.droneSlot < 0) {  // beam out of the gun along the barrel to the edge of the view
                    float dx = fromPlayer ? 1.0f : 0.0f, dy = fromPlayer ? 0.0f : -1.0f;
                    shooter.mountDir(p.weaponSlot, dx, dy);
                    const float L = (fromPlayer ? kPlayerRc : kEnemyRc).exitDist(ax, ay, dx, dy);
                    drawBeam(ax, ay, ax + dx * L, ay + dy * L, false);
                    // into the target's view: from its edge along the approach angle to the beam head
                    // (blocked: to where it meets the shield)
                    const float ex = p.blocked ? tv.sx(target.gridToWorldX(p.hx)) : hx;
                    const float ey = p.blocked ? tv.sy(target.gridToWorldY(p.hy)) : hy;
                    const float ux = cosf(p.inAngle), uy = sinf(p.inAngle);
                    const float L2 = dstRc.exitDist(ex, ey, ux, uy);
                    drawBeam(ex + ux * L2, ey + uy * L2, ex, ey, false, fromPlayer ? 0.8f : 1.0f);
                    if (p.blocked) {  // splash on the shield
                        batch.rect(int(ex) - 3, int(ey) - 3, 7, 7, rgba(140, 190, 255, 110));
                        batch.rect(int(ex) - 1, int(ey) - 1, 3, 3, rgba(230, 240, 255, 255));
                    }
                } else if (p.blocked) {
                    batch.rect(int(bx) - 1, int(by) - 1, 3, 3, rgba(230, 240, 255, 255));
                }
                // burn along the swept path, bright spot at the head
                if (!p.blocked) {
                    drawBeam(bx, by, hx, hy, false, fromPlayer ? 0.8f : 1.0f);
                    batch.rect(int(hx) - 2, int(hy) - 2, 5, 5, rgba(255, 60, 30, 120));
                    batch.rect(int(hx) - 1, int(hy) - 1, 2, 2, rgba(255, 200, 170, 255));
                }
                batch.flush();
                continue;
            }
            // Two legs, as in the original: out of the gun along the barrel until it leaves the
            // shooter's view, then into the target's view from p.inAngle (Battle::setApproach) straight
            // at the aim point; misses fly on. Each leg is only drawn inside its own view. The sprite
            // is rotated to the flight direction. docs/mechanics/combat.md "Projectile paths".
            const Rc& srcRc = fromPlayer ? kPlayerRc : kEnemyRc;
            const Rc& dstRc = fromPlayer ? kEnemyRc : kPlayerRc;
            float x, y, vx, vy;
            if (p.t < p.outTime) {
                float dx, dy;
                if (!shooter.mountDir(p.weaponSlot, dx, dy)) {
                    dx = fromPlayer ? 1.0f : 0.0f;
                    dy = fromPlayer ? 0.0f : -1.0f;
                }
                const float L = srcRc.exitDist(ax, ay, dx, dy) + 16.0f;  // ends just outside the view
                const float f = p.t / p.outTime;
                x = ax + dx * L * f;
                y = ay + dy * L * f;
                vx = dx;
                vy = dy;
                if (!srcRc.has(x, y)) continue;
            } else {
                const float f = p.inTime > 0 ? (p.t - p.outTime) / p.inTime : 1.0f;
                const float ux = cosf(p.inAngle), uy = sinf(p.inAngle);
                const float d = p.inDist * (1.0f - f);  // < 0 after the aim point (miss flying on)
                x = tv.sx(target.gridToWorldX(p.tx + ux * d));
                y = tv.sy(target.gridToWorldY(p.ty + uy * d));
                vx = -ux;
                vy = -uy;
                // A bomb meeting a Zoltan shield is caught on the bubble, not inside the room (Battle::bombRim).
                const game::Ship& tsim = fromPlayer ? enemy : sim;
                const game::Ship& ssim = fromPlayer ? sim : enemy;
                if (p.bp && p.bp->kind == data::WeaponType::Bomb && tsim.superShield() > 0 &&
                    !ssim.hasAugment("ZOLTAN_BYPASS")) {
                    x = tv.sx(target.gridToWorldX(p.hx));
                    y = tv.sy(target.gridToWorldY(p.hy));
                }
                if (p.inDist > 0 && !dstRc.has(x, y)) continue;
            }
            const float flyAngle = atan2f(vy, vx);
            if (!p.bp) {  // hacking / boarding drone in flight
                if (p.kind == game::ProjKind::HackDrone) {
                    // anim drone_hack_fly (legs folded), legs leading along the flight path
                    const float sc = p.t < p.outTime ? sv.scale : tv.scale;
                    if (!drawHackSprite(x, y, atan2f(-vx, vy), sc, "drone_hack_fly", 0.0f, nullptr, 0)) {
                        batch.rect(int(x) - 3, int(y) - 3, 6, 6, rgba(200, 120, 255));
                        batch.flush();
                    }
                    continue;
                }
                const gfx::Texture* dt = cache.get("img/ship/drones/boarder_engine.png");
                if (dt) {
                    float w = dt->origW * 0.375f, h = dt->origH * 0.375f;
                    plat::Sprite sp{floorf(x - w / 2), floorf(y - h / 2), w, h, 0, 0, float(dt->w), float(dt->h), 0xFFFFFFFF};
                    sp.flipX = !fromPlayer;
                    plat::drawSprites(dt->handle, &sp, 1, true);
                } else {
                    batch.rect(int(x) - 3, int(y) - 3, 6, 6, rgba(200, 120, 255));
                    batch.flush();
                }
                continue;
            }
            const data::Anim* a = nullptr;
            int cols = 1, rows = 1;
            const gfx::Texture* t = (p.fake ? p.bp->fakeImage : p.bp->image).empty() ? nullptr : animTex((p.fake ? p.bp->fakeImage : p.bp->image).c_str(), a, cols, rows);
            if (!t) {
                batch.rect(int(x) - 2, int(y) - 1, 5, 3, rgba(255, 120, 60));
                batch.flush();
                continue;
            }
            float fu = float(t->w) / cols, fv = float(t->h) / rows;
            int len = a->length > 0 ? a->length : 1;
            int frame = int(p.t / (a->time > 0 ? a->time : 0.5f) * len) % len;
            int col = a->x + frame, row = rows - 1 - a->y;
            // Laser art points right; missile art (frame taller than wide, nose up) points up, so it gets
            // a +90 deg offset. Rotated around its centre to the flight direction. Bombs (square art) don't turn.
            const bool tall = fv > fu * 1.2f;
            const bool bomb = p.bp->kind == data::WeaponType::Bomb;
            const float artAngle = bomb ? 0.0f : tall ? flyAngle + 1.5707963f : flyAngle;
            plat::Sprite sp{x - fu / 2, y - fv / 2, fu, fv, col * fu, row * fv, (col + 1) * fu, (row + 1) * fv, 0xFFFFFFFF};
            sp.angle = artAngle;
            const bool axis = fabsf(sinf(artAngle)) < 0.01f && cosf(artAngle) > 0;  // plain: keep it pixel-crisp
            if (axis) {
                sp.angle = 0;
                sp.x = floorf(sp.x);
                sp.y = floorf(sp.y);
            }
            plat::drawSprites(t->handle, &sp, 1, !axis);
        }
    }

    // Weapon / drone names for narrow UI slots: curated shorthands, then word abbreviations,
    // then trimmed to the pixel width (no ellipsis).
    static std::string uiShort(const char* s, const gfx::Font& f, int maxW) {
        if (f.measure(s) <= maxW) return s;
        static const char* const kWhole[][2] = {
            {"Burst Laser I", "Burst I"},   {"Burst Laser II", "Burst II"}, {"Burst L. III", "Burst III"},
            {"Heavy Laser I", "Heavy I"},   {"Heavy Laser II", "Heavy II"}, {"Heavy Pierce I", "Pierce I"},
            {"Basic Laser", "Laser"},       {"Dual Lasers", "Dual L."},     {"Hull Laser I", "Hull L. I"},
            {"Hull Laser II", "Hull L. II"}, {"Halberd Beam", "Halberd"},   {"Glaive Beam", "Glaive"},
            {"Pike Beam", "Pike"},          {"Anti-Bio Beam", "Bio Beam"},  {"Ion Blast II", "Ion II"},
            {"Ion Blast", "Ion I"},         {"Ion Stunner", "Stunner"},     {"Missile Drone", "Msl Drone"},
            {"Pegasus", "Pegas."},          {"Anti-Drone", "A-Drone"},      {"Anti-Pers.", "A-Pers."},
            {"Heavy Ion", "Hvy Ion"},       {"Charge L", "Chg Laser"},      {"Charge I.", "Chg Ion"},
            {"Crystal B. I", "Cryst I"},    {"Crystal B. II", "Cryst II"},  {"Crystal H. I", "CrystH I"},
            {"Crystal H. II", "CrystH II"}, {"Hull Repair", "Hull Rep"},
        };
        std::string r = s;
        for (const auto& p : kWhole)
            if (r == p[0]) {
                r = p[1];
                break;
            }
        if (f.measure(r.c_str()) <= maxW) return r;
        // Keep a trailing mark number (I, II, III, IV) intact; shorten only the base name.
        std::string num;
        size_t sp = r.rfind(' ');
        if (sp != std::string::npos) {
            std::string last = r.substr(sp + 1);
            if (last == "I" || last == "II" || last == "III" || last == "IV") {
                num = " " + last;
                r.resize(sp);
            }
        }
        static const char* const kWord[][2] = {
            {"Lasers", "L."}, {"Laser", "L."}, {"Beam", "Bm"}, {"Crystal", "Cryst"}, {"Heavy", "Hvy"},
            {"Missile", "Msl"}, {"Combat", "Cmbt"}, {"Defense", "Def"}, {"Repair", "Rep"}, {"Boarding", "Board"},
            {"Intruder", "Intr"}, {"Hacking", "Hack"}, {"Charge", "Chg"}, {"Artillery", "Art."}, {"Burst", "Bst"},
            {"Breach", "Brch"},
        };
        for (const auto& p : kWord) {
            if (f.measure((r + num).c_str()) <= maxW) break;
            size_t k = r.find(p[0]);
            if (k != std::string::npos) r.replace(k, strlen(p[0]), p[1]);
        }
        bool cut = false;
        while (r.size() > 1 && f.measure((r + (cut ? "." : "") + num).c_str()) > maxW) {
            gfx::utf8PopBack(r);
            cut = true;
        }
        while (!r.empty() && r.back() == ' ') r.pop_back();
        return r + (cut && r.back() != '.' ? "." : "") + num;
    }
    static constexpr int kWeaponNameW = 48;  // weapon slot text width (51 px slot, text at +2)

    void drawWeaponBar() {
        const auto& ws = sim.weapons();
        if (ws.empty()) return;
        static const char* kKeys[4] = {"{X}", "{O}", "{SQ}", "{TRI}"};
        const int x0 = 268, y0 = 222, w = 51, h = 32;
        for (int i = 0; i < int(ws.size()) && i < 4; ++i) {
            const game::WeaponState& wsi = ws[size_t(i)];
            int x = x0 + i * (w + 1);
            bool aiming = targeting == i && aim != Aim::None;
            batch.rect(x, y0, w, h, aiming ? rgba(60, 90, 140, 230) : rgba(15, 20, 28, 220));
            batch.rect(x, y0, w, 1, rgba(90, 100, 120));
            float f = wsi.chargeFrac();
            for (int b = 0; b < wsi.boost; ++b) batch.rect(x + 2 + b * 4, y0 + h - 9, 3, 3, rgba(255, 170, 60));  // chain boost
            if (wsi.bp->chargeLevels > 1)
                for (int b = 0; b < wsi.bp->chargeLevels; ++b)
                    batch.rect(x + w - 6 - b * 5, y0 + h - 9, 4, 3, b < wsi.chargedLevels ? rgba(90, 230, 90) : rgba(60, 60, 66));
            const bool dry = noAmmo(i);  // out of missiles: red, never "ready" green
            uint32_t barCol = !wsi.powered ? rgba(70, 70, 75) : dry ? rgba(240, 60, 50)
                              : wsi.charged() ? rgba(90, 230, 90) : rgba(240, 200, 60);
            batch.rect(x + 2, y0 + h - 5, w - 4, 3, rgba(0, 0, 0, 200));
            batch.rect(x + 2, y0 + h - 5, int((w - 4) * f), 3, barCol);
            for (int p = 0; p < wsi.bp->power; ++p)
                batch.rect(x + w - 6 - p * 5, y0 + 3, 4, 4, wsi.powered ? rgba(110, 230, 90) : rgba(60, 60, 66));
            batch.flush();
            const char* nm = !wsi.bp->shortId.empty() ? text.get(wsi.bp->shortId.c_str())
                           : !wsi.bp->shortText.empty() ? wsi.bp->shortText.c_str() : wsi.bp->name.c_str();
            char label[48];
            snprintf(label, sizeof label, "{R}%s", kKeys[i]);
            icons->drawRich(*small, float(x + 2), float(y0 - 2), label, rgba(200, 200, 210));
            const std::string nb = uiShort(nm, *small, kWeaponNameW);
            small->draw(float(x + 2), float(y0 + 10), nb.c_str(),
                        dry ? rgba(255, 90, 70) : wsi.powered ? rgba(235, 235, 235) : rgba(130, 130, 140));
            if (wsi.targetRoom >= 0) batch.rect(x + 2, y0 + 3, 3, 3, rgba(255, 80, 60));  // has a target
        }
        batch.flush();
    }

    // Cursor (screen) -> enemy ship grid px; false if the cursor is outside the enemy panel.
    bool cursorOnEnemy(float& gx, float& gy) const {
        const float cx = input.cursorX(), cy = input.cursorY();
        gx = enemyView.worldToGridX((cx - eview.ox) / eview.scale);
        gy = enemyView.worldToGridY((cy - eview.oy) / eview.scale);
        return kEnemyRc.has(cx, cy);
    }

    // Outline of enemy room `id` in screen px.
    void outlineEnemyRoom(int id, uint32_t col, int thick) {
        const data::Room* r = enemyView.layout().room(id);
        if (!r) return;
        const int x0 = int(eview.sx(enemyView.gridToWorldX(float(r->x * data::kTile))) + 0.5f);
        const int y0 = int(eview.sy(enemyView.gridToWorldY(float(r->y * data::kTile))) + 0.5f);
        const int x1 = int(eview.sx(enemyView.gridToWorldX(float((r->x + r->w) * data::kTile))) + 0.5f);
        const int y1 = int(eview.sy(enemyView.gridToWorldY(float((r->y + r->h) * data::kTile))) + 0.5f);
        batch.rect(x0, y0, x1 - x0, thick, col);
        batch.rect(x0, y1 - thick, x1 - x0, thick, col);
        batch.rect(x0, y0, thick, y1 - y0, col);
        batch.rect(x1 - thick, y0, thick, y1 - y0, col);
    }

    // A beam segment (enemy grid px) over the enemy ship: rooms it crosses outlined, line, start dot.
    // strong = the preview while aiming; else the faint plan kept while the weapon charges.
    void drawBeamPlan(float x0, float y0, float x1, float y1, bool strong) {
        int rooms[16];
        const int n = enemy.beamRooms(x0, y0, x1, y1, rooms, 16);
        const uint32_t col = strong ? rgba(255, 225, 40) : rgba(255, 225, 40, 110);
        for (int i = 0; i < n; ++i) outlineEnemyRoom(rooms[i], col, strong ? 2 : 1);
        const float sx = eview.sx(enemyView.gridToWorldX(x0)), sy = eview.sy(enemyView.gridToWorldY(y0));
        float ex = eview.sx(enemyView.gridToWorldX(x1)), ey = eview.sy(enemyView.gridToWorldY(y1));
        float dx = ex - sx, dy = ey - sy;
        const float len = sqrtf(dx * dx + dy * dy);
        if (len > 0.5f) {  // keep the line inside the enemy panel
            const float L = fminf(len, kEnemyRc.exitDist(sx, sy, dx / len, dy / len));
            ex = sx + dx / len * L;
            ey = sy + dy / len * L;
        } else {
            ex = sx;
            ey = sy;
        }
        drawLine(sx, sy, ex, ey, col, strong ? 2 : 1);
        batch.rect(int(sx) - 2, int(sy) - 2, 5, 5, strong ? rgba(255, 245, 160) : rgba(255, 225, 40, 150));
        batch.flush();
    }

    void drawBeamAim() {
        if (!enemyOk) return;
        if (aim == Aim::Beam2 && targeting >= 0 && targeting < int(sim.weapons().size())) {
            float cx, cy, ex, ey;
            cursorOnEnemy(cx, cy);
            const data::WeaponBlueprint* bw = sim.weapons()[size_t(targeting)].bp;
            game::Ship::beamEnd(beamX0, beamY0, cx, cy, float(bw->length > 0 ? bw->length : 45), ex, ey);
            drawBeamPlan(beamX0, beamY0, ex, ey, true);
        }
        for (int i = 0; i < int(sim.weapons().size()); ++i) {  // ordered beams stay planned while charging
            const game::WeaponState& w = sim.weapons()[size_t(i)];
            if (w.beam.set && w.targetRoom >= 0 && w.powered && !(aim == Aim::Beam2 && targeting == i))
                drawBeamPlan(w.beam.x0, w.beam.y0, w.beam.x1, w.beam.y1, false);
        }
    }

    // Marks each weapon's target room on the enemy ship (numbered by slot).
    void drawTargetMarkers() {
        if (!enemyOk) return;
        const auto& ws = sim.weapons();
        for (int i = 0; i < int(ws.size()); ++i) {
            float wx, wy;
            if (ws[size_t(i)].beam.set) continue;  // beams: drawBeamAim shows the planned segment
            if (!ws[size_t(i)].targetOwn && ws[size_t(i)].targetRoom >= 0 && ws[size_t(i)].bp->kind == data::WeaponType::Burst &&
                ws[size_t(i)].bp->radius > 0 && enemyView.roomCenter(ws[size_t(i)].targetRoom, wx, wy)) {
                // Flak: pieces land anywhere inside this circle (radius in ship px, centred on the room).
                const float rr = float(ws[size_t(i)].bp->radius);
                const uint32_t cc = ws[size_t(i)].powered ? rgba(255, 70, 50, 200) : rgba(150, 150, 150, 160);
                float px = eview.sx(wx + rr), py = eview.sy(wy);
                for (int k = 1; k <= 32; ++k) {
                    const float a = float(k) * 6.2831853f / 32.0f;
                    const float qx = eview.sx(wx + cosf(a) * rr), qy = eview.sy(wy + sinf(a) * rr);
                    drawLine(px, py, qx, qy, cc, 1);
                    px = qx;
                    py = qy;
                }
            }
            const bool own = ws[size_t(i)].targetOwn;  // heal / repair bomb on our ship
            if (ws[size_t(i)].targetRoom < 0) continue;
            if (own ? !ship.roomCenter(ws[size_t(i)].targetRoom, wx, wy)
                    : !enemyView.roomCenter(ws[size_t(i)].targetRoom, wx, wy)) continue;
            const auto& vw = own ? view : eview;
            // Centred on the room; only weapons sharing a room with an earlier marker fan out 3 px
            // each, the weapon's number (1-based, as on the weapon bar) tells them apart.
            int fan = 0;
            for (int j = 0; j < i; ++j)
                fan += !ws[size_t(j)].beam.set && ws[size_t(j)].targetRoom == ws[size_t(i)].targetRoom &&
                       ws[size_t(j)].targetOwn == ws[size_t(i)].targetOwn;
            const int cx = int(lroundf(vw.sx(wx))) + fan * 3, cy = int(lroundf(vw.sy(wy))) + fan * 3;
            const bool powered = ws[size_t(i)].powered;
            // The game's numbered reticle (number drawn in the art) for weapons 1-4; heal / repair bombs on
            // our ship keep the green art when there is one.
            const bool numbered = i < 4 && !targetArtNum[i].empty() && !(own && !targetArtOwn.empty());
            const std::string& art = numbered ? targetArtNum[i] : own && !targetArtOwn.empty() ? targetArtOwn : targetArt;
            const gfx::Texture* t = cache.get(art.c_str());
            uint32_t c = !powered ? rgba(150, 150, 150) : own ? rgba(90, 230, 120) : rgba(255, 90, 60);
            int half = 4;
            if (t) {
                batch.flush();
                // Art drawn 1:1 at its stored size (converted at 0.5, a clean 2:1 reduction) with no filtering,
                // so it stays sharp; only unexpectedly large art is scaled down (at most 28 px).
                const float sc = t->w > 28 ? 28.0f / float(t->w) : 1.0f;
                const float w = floorf(float(t->w) * sc), h = floorf(float(t->h) * sc);
                half = int(w / 2);
                // own-ship art missing: the red crosshair tinted green; unpowered: greyed
                const uint32_t tint = !powered ? rgba(140, 140, 140, 200)
                                    : own && targetArtOwn.empty() ? rgba(120, 255, 140) : 0xFFFFFFFFu;
                plat::Sprite sp{float(cx) - floorf(w / 2), float(cy) - floorf(h / 2), w, h, 0, 0, float(t->w), float(t->h), tint};
                plat::drawSprites(t->handle, &sp, 1, sc < 1.0f);
                if (numbered) continue;  // the number is part of the art
            } else {
                const int x = cx - 4, y = cy - 4;
                batch.rect(x, y, 8, 1, c);
                batch.rect(x, y + 7, 8, 1, c);
                batch.rect(x, y, 1, 8, c);
                batch.rect(x + 7, y, 1, 8, c);
            }
            if (small) {
                batch.flush();
                char num[4];
                snprintf(num, sizeof num, "%d", i + 1);
                // Fallback (no numbered art): the number with a 1 px dark outline, no box.
                const float nx = float(cx + half - 1), ny = float(cy - half - 6);
                const uint32_t o = rgba(0, 0, 0, 200);
                small->draw(nx - 1, ny, num, o);
                small->draw(nx + 1, ny, num, o);
                small->draw(nx, ny - 1, num, o);
                small->draw(nx, ny + 1, num, o);
                small->draw(nx, ny, num, c);
            }
        }
        batch.flush();
    }

    // Always-visible badge showing what the D-pad jumps between, plus a flash of every
    // target of that kind and a short toast right after the mode changes (L tap).
    void drawDpadCue() {
        const ui::TargetKind kinds[] = {ui::TargetKind::Room, ui::TargetKind::Door};
        const ui::TargetKind want = kinds[int(input.dpadMode())];
        const char* name = tl(ui::HybridInput::dpadModeName(input.dpadMode()));
        if (modeFlash > 0) {
            int a = int(255 * (modeFlash > 0.6f ? 1.0f : modeFlash / 0.6f));
            uint32_t c = rgba(120, 220, 255, a);
            for (int i = 0; i < targets.count; ++i) {
                const ui::Target& t = targets.items[i];
                if (t.kind != want) continue;
                int x = int(t.x), y = int(t.y), w = int(t.w + 0.5f), hh = int(t.h + 0.5f);
                batch.rect(x - 1, y - 1, w + 2, 1, c);
                batch.rect(x - 1, y + hh, w + 2, 1, c);
                batch.rect(x - 1, y, 1, hh, c);
                batch.rect(x + w, y, 1, hh, c);
            }
            batch.flush();
            char toast[64];
            snprintf(toast, sizeof toast, "{DPAD} %s", name);
            int tw = icons->measureRich(*font, toast);
            batch.rect(plat::kScreenW / 2 - tw / 2 - 8, 56, tw + 16, font->lineHeight() + 4, rgba(0, 0, 0, a * 200 / 255));
            batch.flush();
            icons->drawRich(*font, float(plat::kScreenW / 2 - tw / 2), 58, toast, rgba(120, 220, 255, a));
        }
        // Badge (top-right, under the header).
        char badge[64];
        snprintf(badge, sizeof badge, "{L} {DPAD} %s", name);
        int bw = icons->measureRich(*small, badge);
        int bx = plat::kScreenW - bw - 8;
        batch.rect(bx - 4, 9, bw + 8, 14, rgba(0, 0, 0, 170));
        batch.flush();
        icons->drawRich(*small, float(bx), 8, badge, rgba(120, 220, 255));
    }

    int sandboxDifficulty() const {
        if (const char* e = getenv("FTLPSP_DIFFICULTY")) return atoi(e);
        return settings ? settings->difficulty : game::Run::kNormal;
    }

    // ---- Backdrop: space background + planet behind the ships (docs/mechanics/events.md) ----
    // Picked once per beacon: hazard beacons use their hazard art, otherwise the beacon event's
    // <img back= planet=> lists (or <text planet=>), else the default BACKGROUND / PLANET lists.
    // Deterministic from the run seed + sector + beacon, so a continued run looks the same.
    struct Backdrop {
        uint64_t key = ~0ull;
        std::string back, planet;
        float px = 0, py = 0, pw = 0, ph = 0;  // planet rect, screen pixels
    } backdrop;
    static uint64_t mix64(uint64_t x) {
        x += 0x9E3779B97F4A7C15ull;
        x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
        x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
        return x ^ (x >> 31);
    }
    void pickBackdrop() {
        const bool inRun = runMode && run.active() && run.current() >= 0;
        const uint64_t key = inRun ? mix64(run.seed() ^ (uint64_t(run.sector) << 40) ^ uint64_t(run.current()))
                                   : mix64(0x5A4DB0ull + uint64_t(enemyCur));
        if (key == backdrop.key) return;
        backdrop = Backdrop{};
        backdrop.key = key;
        uint64_t h = key;
        auto roll = [&h](uint32_t n) { h = mix64(h); return n ? uint32_t(h % n) : 0u; };
        std::string backList = "BACKGROUND", planetList = "PLANET", env;
        if (inRun) {
            const game::Beacon& b = run.beacons()[size_t(run.current())];
            env = b.env.empty() && b.nebula ? "nebula" : b.env;
            if (events && b.event >= 0 && b.event < events->eventCount()) {
                const data::EventDef& e = events->event(b.event);
                if (!e.imgBack.empty()) backList = e.imgBack;
                if (!e.imgPlanet.empty()) planetList = e.imgPlanet;
                else if (!e.text.planet.empty()) planetList = e.text.planet;
            }
        }
        // Hazards: the game's single-image hazard backdrops, no planet. UNVERIFIED which art the
        // original uses at which detail level; these "low_" images match each hazard.
        if (env == "sun") backdrop.back = "img/stars/low_sun.png";
        else if (env == "pulsar") backdrop.back = "img/stars/low_pulsar.png";
        else if (env == "asteroid") backdrop.back = "img/stars/low_asteroid.png";
        else if (env == "storm") backdrop.back = "img/stars/low_storm.png";
        else if (env == "nebula") backdrop.back = "img/stars/low_nebula.png";
        if (!backdrop.back.empty()) return;
        const std::vector<data::ListImage>* bl = events ? events->imageList(backList.c_str()) : nullptr;
        if (!bl && events) bl = events->imageList("BACKGROUND");
        if (bl) backdrop.back = (*bl)[roll(uint32_t(bl->size()))].path;
        if (planetList == "NONE" || !events) return;
        const std::vector<data::ListImage>* pl = events->imageList(planetList.c_str());
        if (!pl) pl = events->imageList("PLANET");
        if (!pl) return;
        const data::ListImage& p = (*pl)[roll(uint32_t(pl->size()))];
        backdrop.planet = p.path;
        // Size from the list (1280x720 space -> screen), centre anywhere on screen with a margin.
        backdrop.pw = float(p.w) * plat::kScreenW / 1280.0f;
        backdrop.ph = float(p.h) * plat::kScreenH / 720.0f;
        backdrop.px = float(plat::kScreenW) * (0.15f + 0.70f * float(roll(1000)) / 1000.0f) - backdrop.pw / 2;
        backdrop.py = float(plat::kScreenH) * (0.20f + 0.60f * float(roll(1000)) / 1000.0f) - backdrop.ph / 2;
    }
    void drawBackdrop() {
        pickBackdrop();
        if (const gfx::Texture* bg = backdrop.back.empty() ? nullptr : cache.get(backdrop.back.c_str())) {
            plat::Sprite sp{0, 0, float(plat::kScreenW), float(plat::kScreenH), 0, 0, float(bg->w), float(bg->h), 0xFFFFFFFF};
            plat::drawSprites(bg->handle, &sp, 1, bg->w != plat::kScreenW || bg->h != plat::kScreenH);
        }
        if (const gfx::Texture* pt = backdrop.planet.empty() ? nullptr : cache.get(backdrop.planet.c_str())) {
            plat::Sprite sp{floorf(backdrop.px), floorf(backdrop.py), backdrop.pw, backdrop.ph, 0, 0, float(pt->w), float(pt->h),
                            0xFFFFFFFF};
            plat::drawSprites(pt->handle, &sp, 1, true);
        }
    }

    // ---- Main menu (title screen) ----
    // LOAD is ours (not in the original menu): its art is put together by the converter from
    // the other buttons' letters (tools/menu_art.py).
    enum TitleButton { kTContinue, kTLoad, kTNewGame, kTTutorial, kTStats, kTOptions, kTCredits, kTQuit, kTCount };
    static const char* titleArt(int b) {
        static const char* const k[kTCount] = {"continue", "load", "start", "tutorial", "stats", "options", "credits", "quit"};
        return k[b];
    }
    bool titleEnabled(int b) const {
        if (b == kTContinue) return titleHasSave;
        return b != kTTutorial;  // not implemented yet (M10)
    }
    void enterTitle() {
        titleHasSave = !game::Run::savedShip(runBlob).empty();
        titleSel = titleHasSave ? kTContinue : kTNewGame;
        title = true;
        menuOpen = controlsOpen = false;
        pageDepth = 0;
        battle.stop();
        enemyOk = false;
        aim = Aim::None;
        targeting = -1;
        runUi.mapOpen = false;
    }
    void openTitlePage(Page p) {
        menuOpen = true;
        pageDepth = 0;
        pushPage(p);
    }
    void updateTitle() {
        using namespace plat;
        const int dir = (in.pressed & BTN_DOWN) ? 1 : (in.pressed & BTN_UP) ? -1 : 0;
        if (dir) {
            int s = titleSel;
            for (int k = 0; k < kTCount; ++k) {
                s = (s + dir + kTCount) % kTCount;
                if (titleEnabled(s)) break;
            }
            if (s != titleSel) sfx("hoverBeep");
            titleSel = s;
        }
        if (!(in.pressed & (BTN_CROSS | BTN_START)) || !titleEnabled(titleSel)) return;
        switch (titleSel) {
            case kTContinue:
                title = false;
                runMode = true;
                runStarted = false;
                allowContinue = true;  // startRun() resumes the autosave
                continueBlob.clear();
                loaded = -1;
                break;
            case kTLoad: wantListLoad = true; break;  // the system save list (pumpSaves)
            case kTNewGame: openHangar(); break;
            case kTStats: openScores(false); break;
            case kTCredits: openCredits(false); break;
            case kTOptions: openTitlePage(Page::Settings); break;
            case kTQuit: quitRequested = true; break;
            default: break;
        }
    }
    void drawTitle() {
        plat::beginFrame(rgba(0, 0, 0));
        if (const gfx::Texture* bg = cache.get("img/main_menus/main_base2.png")) {
            plat::Sprite sp{0, 0, float(plat::kScreenW), float(plat::kScreenH), 0, 0, float(bg->w), float(bg->h), 0xFFFFFFFF};
            plat::drawSprites(bg->handle, &sp, 1, false);
        }
        // Buttons stacked under the logo (logo is part of the background art). States: _on =
        // normal, _select2 = focused (yellow), _off = disabled (grey).
        // 8 rows at 20 px (the art is 23 px tall with its glow; the original's 7 rows used 23).
        // Long translated buttons (NOUVELLE PARTIE, RICONOSCIMENTI) start further left to stay on screen.
        int x = 332;
        for (int b = 0; b < kTCount; ++b) {
            char path[64];
            snprintf(path, sizeof path, "img/main_menus/%s_on.png", titleArt(b));
            if (const gfx::Texture* t = cache.get(path)) x = std::min(x, plat::kScreenW - 2 - int(t->w));
        }
        int y = 92;
        for (int b = 0; b < kTCount; ++b, y += 20) {
            char path[64];
            const char* st = !titleEnabled(b) ? "off" : (b == titleSel && !menuOpen) ? "select2" : "on";
            snprintf(path, sizeof path, "img/main_menus/%s_%s.png", titleArt(b), st);
            // LOAD is our own button (art spelled from the game's button letters, img/loc-<lang>/ for
            // translations, tools/menu_art.py): with a PAK from before that art, plain text in the button colours.
            char ln[96];
            const bool loadText = b == kTLoad && strcmp(text.language(), "en") != 0 && !cache.locName(path, ln, sizeof ln);
            if (const gfx::Texture* t = loadText ? nullptr : cache.get(path)) {
                plat::Sprite sp{float(x), float(y), float(t->w), float(t->h), 0, 0, float(t->w), float(t->h), 0xFFFFFFFF};
                plat::drawSprites(t->handle, &sp, 1, false);
            } else if (font && b == kTLoad) {
                const uint32_t c = st[0] == 'o' && st[1] == 'f' ? rgba(120, 120, 120) : st[0] == 's' ? rgba(255, 230, 90)
                                                                                                       : rgba(240, 240, 245);
                font->draw(float(x + 3), float(y + 4), "LOAD", c);
            }
        }
        if (!menuOpen && small && icons) {  // hint in the bottom-left corner, clear of the buttons
            const char* h = "{UPDOWN} Choose  {X} Select";
            batch.clear();
            batch.rect(0, plat::kScreenH - 16, icons->measureRich(*small, h) + 8, 16, rgba(0, 0, 0, 170));
            batch.flush();
            icons->drawRich(*small, 4, plat::kScreenH - 17, h, rgba(225, 225, 230));
        }
        batch.clear();
        if (menuOpen) drawMenu();
        batch.flush();
        if (toastT > 0 && toast[0] && small) {
            int w = small->measure(toast);
            int a = toastT > 0.5f ? 255 : int(toastT * 510);
            batch.rect(plat::kScreenW / 2 - w / 2 - 6, 78, w + 12, 14, rgba(0, 0, 0, a * 200 / 255));
            batch.flush();
            small->draw(float(plat::kScreenW / 2 - w / 2), 77, toast, rgba(255, 220, 120, a));
        }
        plat::endFrame();
    }

    void drawCredits() {
        plat::beginFrame(rgba(0, 0, 0));
        credits.draw(batch, cache);
        if (small && icons) {
            const char* h = "{X} Hold: fast  {O} Skip";
            batch.clear();
            batch.rect(0, plat::kScreenH - 16, icons->measureRich(*small, h) + 8, 16, rgba(0, 0, 0, 170));
            batch.flush();
            icons->drawRich(*small, 4, plat::kScreenH - 17, h, rgba(225, 225, 230));
        }
        plat::endFrame();
    }

    void draw() {
        if (scoreUi.isOpen()) {
            plat::beginFrame(rgba(0, 0, 0));
            scoreUi.draw();
            plat::endFrame();
            return;
        }
        if (credits.running()) {
            drawCredits();
            return;
        }
        if (hangar.isOpen()) {
            plat::beginFrame(rgba(0, 0, 0));
            hangar.draw();
            plat::endFrame();
            return;
        }
        if (title) {
            drawTitle();
            return;
        }
        plat::beginFrame(rgba(8, 10, 20));
        drawBackdrop();
        batch.clear();
        if (enemyOk) {
            batch.rect(kEnemyPanelX, kEnemyPanelY, kEnemyPanelW, kEnemyPanelH, rgba(20, 30, 50, 200));
            batch.rect(kEnemyPanelX, kEnemyPanelY, kEnemyPanelW, 1, rgba(90, 110, 140));
            batch.rect(kEnemyPanelX, kEnemyPanelY + kEnemyPanelH - 1, kEnemyPanelW, 1, rgba(90, 110, 140));
            batch.rect(kEnemyPanelX, kEnemyPanelY, 1, kEnemyPanelH, rgba(90, 110, 140));
            batch.rect(kEnemyPanelX + kEnemyPanelW - 1, kEnemyPanelY, 1, kEnemyPanelH, rgba(90, 110, 140));
            batch.flush();
            enemyView.draw(eview, batch, enemy);
            batch.flush();
            // The ship actually loaded (runs: generated encounter; sandbox: the selected blueprint).
            const data::ShipBlueprint* eb = runMode ? &enemyBp : bps.ship(bps.enemyShips()[enemyCur].c_str());
            if (eb && small) {
                const char* cl = !eb->classId.empty() ? text.get(eb->classId.c_str()) : eb->classText.c_str();
                if (!cl || !*cl) cl = eb->name.c_str();
                small->draw(float(kEnemyPanelX + 4), float(kEnemyPanelY + 1), cl, rgba(210, 220, 235));
            }
        }
        if (ok) {
            ship.draw(view, batch, sim);
            drawTargetMarkers();
            drawBeamAim();
            if (battle.active()) {
                drawSpaceDrones();
                drawProjectiles();
            }
            drawFx();
            drawFloats();
            drawStatusHud();
            if (enemyOk) {
                if (!enemy.destroyed()) {
                    const int lvl = sensorLevel();
                    drawEnemyIon();
                    // Our hacking drone shows the hacked system's power (and the weapons' charge) at any level.
                    drawEnemyPower(lvl < 4);
                    const game::SystemState* ew = enemy.system(data::SYS_WEAPONS);
                    if (lvl >= 3 || (ew && ew->hackAttached)) drawEnemyCharge();
                }
                drawHullAndShields(kEnemyPanelX + 4, kEnemyPanelY + kEnemyPanelH - 18, enemy, true);
                if (enemy.ftlCharge() < 1.0f && small) {  // enemy charging its FTL drive to escape
                    const int bx = kEnemyPanelX + kEnemyPanelW - 74, by = kEnemyPanelY + kEnemyPanelH - 12;
                    batch.rect(bx - 1, by - 1, 68, 6, rgba(0, 0, 0, 220));
                    batch.rect(bx, by, int(66 * enemy.ftlCharge()), 4, (int(t * 4) & 1) ? rgba(255, 90, 60) : rgba(255, 170, 60));
                    batch.flush();
                    char b[24];
                    snprintf(b, sizeof b, tl("FTL %d%%"), int(enemy.ftlCharge() * 100));
                    small->draw(float(bx), float(by - 11), b, rgba(255, 170, 90));
                }
                if (battle.surgeWarning() && small && !enemy.destroyed()) {  // flagship power surge in < 5 s
                    char b[40];
                    snprintf(b, sizeof b, "%s %d", battle.surgeRestoresShield() ? "SHIELD SURGE" : "POWER SURGE",
                             int(ceilf(battle.surgeTimer())));
                    const float w = float(small->measure(b));
                    const float bx = float(kEnemyPanelX + kEnemyPanelW - 4) - w, by = float(kEnemyPanelY + 12);
                    batch.rect(int(bx) - 2, int(by) - 1, int(w) + 4, 11, rgba(0, 0, 0, 200));
                    batch.flush();
                    small->draw(bx, by, b, (int(t * 6) & 1) ? rgba(255, 70, 50) : rgba(255, 200, 80));
                }
            }
            drawWeaponBar();
            drawFtlButton();
            drawDroneBar();
            int h = input.hovered();
            int hs = h >= 0 && (targets.items[h].kind == ui::TargetKind::Room ||
                                targets.items[h].kind == ui::TargetKind::System)
                         ? targets.items[h].sysId
                         : -1;
            power.draw(sim, cache, batch, small, hs, teleportButtons());
        }
        batch.flush();
        const uint32_t white = rgba(240, 240, 240), hi = rgba(255, 200, 60);
        const bool dbg = settings && settings->debugOverlay;
        if (dbg) batch.rect(0, 0, plat::kScreenW, 22, rgba(0, 0, 0, 180));
        const int n = int(bps.playerShips().size());
        const data::ShipBlueprint* bp = n && dbg ? bps.ship(bps.playerShips()[cur].c_str()) : nullptr;
        if (bp) {
            const char* nm = !bp->nameId.empty() ? text.get(bp->nameId.c_str()) : bp->nameText.c_str();
            const char* cl = !bp->classId.empty() ? text.get(bp->classId.c_str()) : bp->classText.c_str();
            gfx::debugTextf(batch, 4, 3, hi, 1, "%d/%d %s  -  %s (%s)", cur + 1, n, bp->name.c_str(), nm, cl);
            if (runMode && run.active())
                gfx::debugTextf(batch, 4, 12, white, 1, "SECTOR %d  FUEL %d  SCRAP %d  FTL %d%%  TEX %uKB FREE %uKB FPS %u",
                                run.sector, run.fuel, run.scrap, int(sim.ftlCharge() * 100), unsigned(cache.bytes() / 1024),
                                unsigned(plat::freeMemBytes() / 1024), unsigned(fps));
            else
                gfx::debugTextf(batch, 4, 12, white, 1, "ROOMS %d DOORS %d CREW %d  TEX %uKB LOAD %uMS FREE %uKB FPS %u %s",
                                ship.layout().roomCount, ship.layout().doorCount, bp->crewCount,
                                unsigned(cache.bytes() / 1024), unsigned(loadUs / 1000),
                                unsigned(plat::freeMemBytes() / 1024), unsigned(fps), ok ? "" : "LOAD FAILED");
        }
        if (dbg) gfx::debugTextf(batch, 250, 3, rgba(120, 125, 140), 1, "%s", lastCmd);
        if (dbg && audio)
            gfx::debugTextf(batch, 4, 24, white, 1, "AUDIO %d%% CPU  %d VOICES  SFX %uKB  %s", int(audio->mixLoad() * 100),
                            audio->voices(), unsigned(audio->cacheBytes() / 1024), audio->track().c_str());
        batch.flush();
        // A run that just ended is handled by the next update(), which may roll the credits first.
        const bool endPending = run.phase() == game::Run::Phase::GameOver && lastRunPhase != run.phase();
        const bool overlay = runMode && !endPending && runUi.active(run);
        if (!menuOpen && !overlay) drawResultAndToast();
        if (!menuOpen && !overlay && small && icons) drawDpadCue();
        if (settings && settings->showHints && !menuOpen && !overlay && small && icons) {
            char hint[256];
            hintText(hint, sizeof hint);
            char* nl = strchr(hint, '\n');
            fitHint(hint, nl);
            const int lines = nl ? 2 : 1;
            batch.rect(0, plat::kScreenH - 16 * lines, plat::kScreenW, 16 * lines, rgba(0, 0, 0, 200));
            batch.flush();
            if (nl) {
                *nl = 0;
                icons->drawRich(*small, 4, plat::kScreenH - 33, hint, rgba(225, 225, 230));
                icons->drawRich(*small, 4, plat::kScreenH - 17, nl + 1, rgba(225, 225, 230));
            } else {
                icons->drawRich(*small, 4, plat::kScreenH - 17, hint, rgba(225, 225, 230));
            }
        }
        if (font && font->valid()) {
            if (paused) {
                const char* p = "PAUSED";
                int w = font->measure(p);
                batch.rect(plat::kScreenW / 2 - w / 2 - 6, 28, w + 12, font->lineHeight() + 4, rgba(0, 0, 0, 200));
                batch.flush();
                font->draw(float(plat::kScreenW / 2 - w / 2), 30, p, rgba(255, 255, 255));
            }
        }
        if (runMode && !menuOpen && !endPending) {
            runUi.draw(run, batch, sim);
            batch.flush();
            if (runUi.dimsHud(run)) drawHullRow();
        }
        if (menuOpen) {
            drawMenu();
        } else if (overlay) {
            // overlay: no cursor
        } else if (const gfx::Texture* cur = cursorTex()) {
            plat::Sprite sp{floorf(input.cursorX()), floorf(input.cursorY()), float(cur->w), float(cur->h), 0, 0,
                            float(cur->w), float(cur->h), 0xFFFFFFFF};
            plat::drawSprites(cur->handle, &sp, 1, false);
        }
        plat::endFrame();
    }
};

// Font check screen: every converted font at 1:1 with sample strings (written here, not game text).
struct FontViewer {
    static constexpr int kN = 8;
    const char* names[kN] = {"fonts/JustinFont8.font",  "fonts/JustinFont10.font", "fonts/JustinFont11Bold.font",
                             "fonts/JustinFont12Bold.font", "fonts/HL1.font", "fonts/HL2.font",
                             "fonts/c&cnew.font", "fonts/num_font.font"};
    gfx::Font fonts[kN];
    gfx::QuadBatch batch;
    plat::InputState in;
    int scroll = 0;
    bool loaded = false;

    void update(const core::Pak& pak) {
        if (!loaded) {
            for (int i = 0; i < kN; ++i) fonts[i].load(pak, names[i]);
            loaded = true;
        }
        if (in.held & plat::BTN_DOWN) scroll += 2;
        if (in.held & plat::BTN_UP) scroll -= 2;
        if (scroll < 0) scroll = 0;
    }

    void draw() {
        plat::beginFrame(rgba(16, 20, 28));
        float y = 4 - scroll;
        const uint32_t white = rgba(235, 235, 235), dim = rgba(140, 150, 165), hi = rgba(255, 200, 60);
        for (int i = 0; i < kN; ++i) {
            const gfx::Font& f = fonts[i];
            if (!f.valid()) continue;
            batch.clear();
            gfx::debugTextf(batch, 4, int(y), dim, 1, "%s  LH %d", names[i] + 6, f.lineHeight());
            batch.flush();
            y += 8;
            f.draw(4, y, "JUMP READY  SHIELDS 2/4  SCRAP 1234  FUEL 16", hi);
            y += f.lineHeight();
            y += f.drawWrapped(4, y, 470, "The quick brown fox jumps over the lazy dog. Pack my box with five dozen liquor jugs! 0123456789 (%) [?]", white) *
                 f.lineHeight();
            y += 4;
        }
        plat::endFrame();
    }
};

gfx::QuadBatch g_fatalBatch;

void fatalScreen(const char* msg) {
    gfx::QuadBatch& b = g_fatalBatch;
    plat::InputState in;
    while (!plat::shouldQuit()) {
        plat::pollInput(in);
        if (in.pressed & plat::BTN_START) break;
        plat::beginFrame(rgba(40, 0, 0));
        b.clear();
        gfx::debugText(b, 16, 16, msg, rgba(255, 255, 255), 2);
        gfx::debugText(b, 16, 250, "PRESS START TO EXIT", rgba(200, 200, 200), 1);
        b.flush();
        plat::endFrame();
    }
}

// Loading screen like the original (img/main_menus/Loading_main + Loading_bar ticks clipped to the
// progress). Art is stored at 0.5 and drawn 1:1 (crisp). Falls back to text if art is missing.
gfx::TextureCache* g_loadCache = nullptr;

void verifyProgress(uint64_t done, uint64_t total, void*) {
    gfx::QuadBatch& b = g_fatalBatch;
    plat::beginFrame(rgba(0, 0, 0));
    b.clear();
    const float frac = total ? float(double(done) / double(total)) : 0.f;
    const gfx::Texture* main = g_loadCache ? g_loadCache->get("img/main_menus/Loading_main.png") : nullptr;
    const gfx::Texture* bar = g_loadCache ? g_loadCache->get("img/main_menus/Loading_bar.png") : nullptr;
    if (main) {
        // Drawn at the art's original size (1280x720-space px, the old 2x-of-half size) from the
        // full-resolution copy: crisp. Integer screen scale k = sx/sy of the stored copy.
        const float k = main->sx() > 0 ? 1.0f / main->sx() : 1.0f;  // 1 (full-res PAK) or 2 (old 0.5 PAK)
        const float x = floorf((plat::kScreenW - main->w * k) / 2), y = floorf((plat::kScreenH - main->h * k) / 2);
        plat::Sprite sp{x, y, main->w * k, main->h * k, 0, 0, float(main->w), float(main->h), 0xFFFFFFFF};
        plat::drawSprites(main->handle, &sp, 1, false);
        if (bar) {
            // ticks span x 16..190, y 51..59 of the 256x128 sheet (original px), which overlays Loading_main at its origin
            const float bs = bar->sx() > 0 ? bar->sx() : 1.0f;  // original -> stored px
            const float tx0 = 16 * bs, tx1 = 190 * bs, ty0 = 51 * bs, ty1 = 59 * bs;
            const float cw = floorf((tx1 - tx0) * frac);
            const float kb = 1.0f / bs;  // stored -> screen (original size)
            if (cw >= 1) {
                // trough inside Loading_main: x 11..188, y 46..57 -> 174x8 ticks centred at (13, 48)
                plat::Sprite t{x + 13, y + 48, cw * kb, (ty1 - ty0) * kb, tx0, ty0, tx0 + cw, ty1, 0xFFFFFFFF};
                plat::drawSprites(bar->handle, &t, 1, false);
            }
        }
    } else {
        gfx::debugText(b, 16, 110, "Loading...", rgba(255, 255, 255), 2);
        b.rect(16, 140, int(448 * frac), 8, rgba(240, 200, 60));
    }
    b.flush();
    plat::endFrame();
}

// Owner check: the PAK only runs next to the user's own game executable (same install it was
// converted from). Returns true if the game may start.
bool ownerCheck(const core::Pak& pak) {
#ifdef FTLPSP_DESKTOP
    if (const char* e = getenv("FTLPSP_SKIP_OWNER_CHECK"))  // dev/test bypass, desktop builds only
        if (atoi(e) != 0) return true;
#endif
    verifyProgress(0, 1, nullptr);
    core::OwnerMeta meta;
    const uint64_t t0 = plat::timeUs();
    const core::OwnerResult r = core::checkOwner(pak, plat::dataDir(), meta, verifyProgress, nullptr);
    plat::log("owner check: %d, %u ms", int(r), unsigned((plat::timeUs() - t0) / 1000));
    if (r == core::OwnerResult::Ok) return true;
    char msg[512];
    const char* dir = *plat::dataDir() ? plat::dataDir() : "ms0:/PSP/GAME/FTLPSP/  (next to EBOOT.PBP)";
    switch (r) {
        case core::OwnerResult::NoMeta:
            snprintf(msg, sizeof msg,
                     "This FTLPSP.PAK is too old: it has no game-file check.\n\n"
                     "Re-run the converter (tools/convert.py) with your FTL install\n"
                     "and copy the new FTLPSP.PAK to:\n%s", dir);
            break;
        case core::OwnerResult::Missing:
            snprintf(msg, sizeof msg,
                     "%s not found.\n\n"
                     "Copy %s from your FTL install into:\n%s\n"
                     "(the same copy you converted FTLPSP.PAK from).", meta.name, meta.name, dir);
            break;
        default:
            snprintf(msg, sizeof msg,
                     "%s does not match this FTLPSP.PAK.\n\n"
                     "Copy %s from the same FTL install you converted from into:\n%s\n"
                     "or re-run the converter with this copy of the game.", meta.name, meta.name, dir);
            break;
    }
    gfx::QuadBatch& b = g_fatalBatch;
    plat::InputState in;
    while (!plat::shouldQuit()) {
        plat::pollInput(in);
        if (in.pressed & plat::BTN_START) break;
        plat::beginFrame(rgba(40, 0, 0));
        b.clear();
        gfx::debugText(b, 16, 16, "GAME FILES NOT VERIFIED", rgba(255, 255, 255), 2);
        gfx::debugText(b, 16, 50, msg, rgba(255, 255, 255), 1);
        gfx::debugText(b, 16, 250, "PRESS START TO EXIT", rgba(200, 200, 200), 1);
        b.flush();
        plat::endFrame();
    }
    return false;
}

}  // namespace

int main(int, char**) {
    if (!plat::init()) return 1;
    core::mem::checkpoint("init");
    static core::Pak pak;
    char path[256];
    snprintf(path, sizeof path, "%sFTLPSP.PAK", plat::dataDir());
    if (!pak.open(path)) {
        fatalScreen("FTLPSP.PAK NOT FOUND OR INVALID.\nRUN THE CONVERTER AND COPY IT\nNEXT TO EBOOT.PBP.");
        plat::shutdown();
        return 0;
    }
    core::mem::checkpoint("pak index");
    static gfx::TextureCache loadCache(pak);
    g_loadCache = &loadCache;
    if (!ownerCheck(pak)) {
        plat::shutdown();
        return 0;
    }
    uint64_t t0 = plat::timeUs();
    static data::Blueprints bps;
    static data::AnimDb anims;
    static data::TextDb text;
    static data::EventDb events;
    static ui::Settings settings;
    settings.load();
    // Until a language is picked in Options (older settings.ini files never mark one), follow the system's.
    if (!settings.languageChosen) snprintf(settings.language, sizeof settings.language, "%s", plat::systemLanguage());
    plat::log("language: system %s, %s", plat::systemLanguage(), settings.languageChosen ? "chosen in Options" : "following it");
    if (const char* e = getenv("FTLPSP_LANG")) snprintf(settings.language, sizeof settings.language, "%s", e);  // tests
    snprintf(settings.language, sizeof settings.language, "%s", kLanguages[languageIndex(settings.language)].code);
    gfx::TextureCache::setLanguage(settings.language);
    core::mem::checkpoint("owner check");
    bps.load(pak);
    core::mem::checkpoint("blueprints");
    anims.load(pak);
    core::mem::checkpoint("animations");
    text.load(pak, settings.language);
    core::mem::checkpoint("text");
    events.load(pak);
    core::mem::checkpoint("events");
    static data::NameDb names;
    names.load(pak, settings.language);
    data::NameDb::setGlobal(&names);
    data::TextDb::setGlobal(&text);
    gfx::Font::setTranslator(tl);
    if (const char* e = getenv("FTLPSP_TEXTCHECK"); e && atoi(e))
        gfx::Font::setChecks(true, strcmp(text.language(), "en") != 0);
    static data::AchievementDb achievements;
    achievements.load(pak, text);
    core::mem::checkpoint("names + achievements");
    plat::log("data load %u ms, free %u KB", unsigned((plat::timeUs() - t0) / 1000), unsigned(plat::freeMemBytes() / 1024));

    static Viewer tv(pak);
    static ShipViewer sv(pak, bps, anims, text);
    static gfx::Font uiFont, smallFont, bodyFont;
    static gfx::ButtonIcons icons;
    uiFont.load(pak, "fonts/JustinFont12Bold.font");
    smallFont.load(pak, "fonts/JustinFont8.font");
    bodyFont.load(pak, "fonts/JustinFont10.font");
    icons.init();
    sv.font = &uiFont;
    sv.small = &smallFont;
    static gfx::Font hl2Font;
    if (hl2Font.load(pak, "fonts/HL2.font") && hl2Font.valid()) sv.outlined = &hl2Font;
    sv.icons = &icons;
    sv.settings = &settings;
    sv.events = &events;
    sv.credits.label = &smallFont;
    sv.credits.name = bodyFont.valid() ? &bodyFont : &smallFont;
    sv.credits.big = &uiFont;
    sv.runUi.title = &uiFont;
    sv.runUi.body = bodyFont.valid() ? &bodyFont : &smallFont;
    sv.runUi.small = &smallFont;
    sv.runUi.icons = &icons;
    sv.runUi.tc = &sv.cache;
    sv.runUi.info = ui::ItemInfoSources{&bps, &text, &anims, &pak};
    sv.runUi.skin = ui::Skin{&sv.cache, sv.outlined ? sv.outlined : &uiFont, &uiFont, sv.runUi.body, &smallFont, &icons,
                             &sv.batch};
    sv.runUi.skin.anims = &anims;
    static gfx::Font wideFont;
    if (wideFont.load(pak, "fonts/c&cnew.font") && wideFont.valid()) sv.runUi.skin.wide = &wideFont;
    g_lang.pak = &pak;
    g_lang.text = &text;
    g_lang.names = &names;
    g_lang.achievements = &achievements;
    g_lang.fonts[0][0] = &smallFont;
    g_lang.fonts[0][1] = &hl2Font;
    g_lang.fonts[0][2] = &wideFont;
    g_lang.fonts[1][0] = &bodyFont;
    g_lang.fonts[2][0] = &uiFont;
    applyLanguageFonts(settings.language);
    core::mem::checkpoint("language fonts");
    if (const char* e = getenv("FTLPSP_SANDBOX")) sv.runMode = atoi(e) == 0;
    if (const char* e = getenv("FTLPSP_SEED")) {
        sv.runSeed = uint64_t(atoll(e));
        sv.allowContinue = getenv("FTLPSP_CONTINUE") != nullptr;  // seeded test runs start fresh
    } else {
        sv.runSeed = plat::timeUs() * 2654435761u + 1;  // new runs differ (time since boot)
    }
    if (const char* e = getenv("FTLPSP_NOSAVE")) sv.saveEnabled = atoi(e) == 0;
    sv.achDb = &achievements;
    sv.scoreUi.skin = sv.runUi.skin;
    sv.scoreUi.profile = &sv.profile;
    sv.scoreUi.achievements = &achievements;
    sv.scoreUi.text = &text;
    sv.scoreUi.bps = &bps;
    sv.hangar.skin = sv.runUi.skin;
    sv.hangar.pak = &pak;
    sv.hangar.bps = &bps;
    sv.hangar.anims = &anims;
    sv.hangar.text = &text;
    sv.hangar.profile = &sv.profile;
    sv.hangar.achievements = &achievements;
    sv.hangar.settings = &settings;
    sv.loadProfile();
    sv.bootSaves();
    static audio::Audio sound;
    {
        char pakPath[256];
        snprintf(pakPath, sizeof pakPath, "%sFTLPSP.PAK", plat::dataDir());
        if (sound.init(pak, pakPath)) {
            sv.audio = &sound;
            sv.runUi.audio = &sound;
        }
    }
    plat::log("after events: free %u KB", unsigned(plat::freeMemBytes() / 1024));
    // Dev/test hooks (desktop automation; harmless on PSP where getenv returns null).
    if (const char* e = getenv("FTLPSP_AUTOPLAY")) sv.autoplay = atoi(e) != 0;
    if (const char* e = getenv("FTLPSP_AUTODELAY")) sv.autoDelay = float(atof(e));
    if (getenv("FTLPSP_NAMES")) {  // dev: list UI shorthands of all weapon / drone names, hint widths
        static const uint32_t kLayers[] = {plat::BTN_SELECT, plat::BTN_L | plat::BTN_R, plat::BTN_R, plat::BTN_L};
        for (uint32_t m : kLayers) {
            sv.in.held = m;
            char h[256];
            sv.hintText(h, sizeof h);
            for (char* line = strtok(h, "\n"); line; line = strtok(nullptr, "\n"))
                plat::log("hint %03x: %d px (max %d): %s", unsigned(m), icons.measureRich(smallFont, line), plat::kScreenW - 8, line);
        }
        sv.in.held = 0;
        for (const data::WeaponBlueprint* w : bps.lootWeapons()) {
            const char* nm = !w->shortId.empty() ? text.get(w->shortId.c_str()) : w->shortText.c_str();
            const std::string u = ShipViewer::uiShort(nm, smallFont, ShipViewer::kWeaponNameW);
            plat::log("name: W %-16s -> %-12s (%d -> %d px)", nm, u.c_str(), smallFont.measure(nm), smallFont.measure(u.c_str()));
        }
        for (const data::DroneBlueprint* d : bps.lootDrones()) {
            const char* nm = !d->shortId.empty() ? text.get(d->shortId.c_str()) : d->shortText.c_str();
            plat::log("name: D %-16s -> %-12s", nm, ShipViewer::uiShort(nm, smallFont, 56).c_str());
        }
    }
    if (const char* e = getenv("FTLPSP_SECTOR")) sv.sector = atoi(e) >= 1 && atoi(e) <= 8 ? atoi(e) : 1;
    {  // starting ship: the Kestrel unless overridden (a saved run picks its own)
        const char* e = getenv("FTLPSP_SHIP");
        for (int i = 0; i < int(bps.playerShips().size()); ++i)
            if (bps.playerShips()[size_t(i)] == (e ? e : "PLAYER_SHIP_HARD")) sv.cur = i;
    }
    if (const char* e = getenv("FTLPSP_ENEMY"))
        for (int i = 0; i < int(bps.enemyShips().size()); ++i)
            if (bps.enemyShips()[size_t(i)] == e) sv.enemyCur = i;
    // Boot into the main menu, except for desktop test runs (seeded / sandbox / autoplay / Last
    // Stand); FTLPSP_TITLE=0/1 forces it.
    {
        bool showTitle = !getenv("FTLPSP_SEED") && !getenv("FTLPSP_SANDBOX") && !getenv("FTLPSP_AUTOPLAY") &&
                         !getenv("FTLPSP_LASTSTAND");
        if (const char* e = getenv("FTLPSP_TITLE")) showTitle = atoi(e) != 0;
        if (showTitle) sv.enterTitle();
        else sv.title = false;
        // Dev: FTLPSP_HANGAR=1 boots into the hangar (over the main menu; FTLPSP_SHIP picks the ship shown).
        if (const char* e = getenv("FTLPSP_HANGAR"))
            if (atoi(e) != 0) {
                sv.enterTitle();
                sv.openHangar();
            }
        // Dev: FTLPSP_CREDITS=1 starts the menu credits, =2 the victory credits (fake ship + crew); FTLPSP_CREDITS_AT=px skips ahead.
        // Dev: FTLPSP_STATS=1 opens the stats screen (as from the main menu).
        if (const char* e = getenv("FTLPSP_STATS"))
            if (atoi(e) != 0) sv.openScores(false);
        if (const char* e = getenv("FTLPSP_CREDITS")) {
            sv.credits.start(pak, text, atoi(e) == 2, "The Kestrel", {"Aisha", "Breckon", "Magne", "Charlie", "Slocknog", "Virus", "Ariadne", "Fleischy"});
            if (const char* at = getenv("FTLPSP_CREDITS_AT")) sv.credits.update(float(atoi(at)) / ui::Credits::kSpeed, false);
        }
    }
    static FontViewer fv;
    int mode = 0;  // 0 ship, 1 textures, 2 fonts
    if (const char* e = getenv("FTLPSP_FONTVIEW")) {  // dev: boot into the font check screen, scrolled by N px
        mode = 2;
        fv.scroll = atoi(e);
    }
    if (!tv.init()) plat::log("texture viewer: no textures");
    core::mem::checkpoint("ui + audio ready");
    {  // Cache budgets from the heap left after loading (PSP-1000: ~16 MB heap, 64 MB models ~48 MB).
        const uint32_t freeB = plat::freeMemBytes();
        if (freeB && freeB < (32u << 20)) {
            auto clampU = [](uint32_t v, uint32_t lo, uint32_t hi) { return v < lo ? lo : v > hi ? hi : v; };
            sv.texBudget = clampU(freeB / 4, 2u << 20, 8u << 20);
            sound.setCacheBudget(clampU(freeB / 12, 512u << 10, 3u << 20));
            plat::log("mem: small heap (%u KB free): texture budget %u KB, sound %u KB", unsigned(freeB / 1024),
                      unsigned(sv.texBudget / 1024), unsigned(clampU(freeB / 12, 512u << 10, 3u << 20) / 1024));
        }
        if (const char* e = getenv("FTLPSP_TEXBUDGET_KB")) sv.texBudget = uint32_t(atoi(e)) << 10;
    }
    core::mem::addSource("tex", [](const void* c) { return static_cast<const gfx::TextureCache*>(c)->bytes(); }, &sv.cache);
    core::mem::addSource("loadtex", [](const void* c) { return static_cast<const gfx::TextureCache*>(c)->bytes(); },
                         &loadCache);
    core::mem::addSource("snd", [](const void* c) { return static_cast<const audio::Audio*>(c)->cacheBytes(); }, &sound);

    uint64_t fpsT0 = plat::timeUs();
    uint32_t frames = 0, fps = 0;
    plat::InputState in;
    while (!plat::shouldQuit()) {
        plat::pollInput(in);
        if ((in.held & plat::BTN_START) && (in.held & plat::BTN_SELECT)) break;
        if (sv.quitRequested) break;  // main menu: Quit
        if (mode != 0 && (in.pressed & plat::BTN_SELECT)) mode = 0;  // dev screens: Select returns
        if (mode == 0 && sv.wantMode) {
            mode = sv.wantMode;
            sv.wantMode = 0;
        }
        if (mode == 1) {
            tv.in = in;
            tv.fps = fps;
            tv.update();
            tv.draw();
        } else if (mode == 2) {
            fv.in = in;
            fv.update(pak);
            fv.draw();
        } else {
            sv.in = in;
            sv.fps = fps;
            sv.update();
            sv.draw();
            core::mem::setScene(sv.memScene());
        }
        core::mem::tick();
        ++frames;
        uint64_t now = plat::timeUs();
        if (now - fpsT0 >= 1000000) {
            fps = frames;
            frames = 0;
            fpsT0 = now;
            static int fpsLog = 0;
            if (++fpsLog % 10 == 0) plat::log("perf: %u fps, heap %u KB, free %u KB", unsigned(fps), unsigned(plat::heapUsedBytes() / 1024),
                                               unsigned(plat::freeMemBytes() / 1024));
        }
    }
    // Write what is still queued (profile changes, the last checkpoint) before quitting.
    if (sv.profile.dirty) sv.saveProfile();
    sv.wantListLoad = sv.wantListSave = false;  // no new dialogs on the way out
    sv.waitSaves();
    core::mem::report();
    gfx::freeTexture(tv.tex);
    sv.cache.clear();
    sound.shutdown();
    plat::shutdown();
    return 0;
}
