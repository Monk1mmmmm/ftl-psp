// Run overlays (M6): star map, event dialog, store, sector select, game over.
// PSP-native layouts at 480x272; text via the game's bitmap fonts. Controls: docs/controls.md.
#pragma once
#include "audio/audio.h"
#include "game/run.h"
#include "gfx/button_icons.h"
#include "gfx/debug_text.h"
#include "gfx/font.h"
#include "gfx/texture_cache.h"
#include "platform/platform.h"
#include "ui/item_info.h"

namespace data { class TextDb; }

namespace ui {

class RunUi {
public:
    gfx::Font* title = nullptr;  // 12 bold
    gfx::Font* body = nullptr;   // 10
    gfx::Font* small = nullptr;  // 8
    gfx::ButtonIcons* icons = nullptr;
    gfx::TextureCache* tc = nullptr;
    audio::Audio* audio = nullptr;  // UI sounds (store, upgrades); may be null
    ItemInfoSources info;           // blueprints / text / animations for the item cards

    // Resource art from the game (statusUI counter boxes). kind: 0 scrap, 1 fuel, 2 missiles, 3 drone parts.
    // Box with the value printed in its right part (FTL top-bar style); returns width.
    int resBox(int kind, float x, float y, int value, bool low = false) const;
    // Text with {SCRAP} {FUEL} {MISSILES} {DRONES} icons, word-wrapped to maxW (0 = no wrap).
    // Returns lines drawn (measureOnly: count only).
    int drawRich(const gfx::Font& f, float x, float y, int maxW, const char* s, uint32_t color, bool measureOnly = false) const;
    // Line pitch drawRich uses for `s` (icon rows are kIconPx tall).
    int richPitch(const gfx::Font& f, const char* s) const;
    static constexpr int kIconPx = 16;  // ui_icons are 32 px art stored at 0.5

    bool mapOpen = false;
    float waitFlash = 0;  // seconds left of the red "Waiting..." text over the map after a wait
    bool sectorView = false;     // star map: R shows the run's sector map
    bool shipOpen = false;       // upgrades & cargo screen
    bool wantNewRun = false;     // game over: start again
    int fleeTarget = -1;         // set when the player jumps away mid-combat (main stops the fight)

    void openShip() {
        shipOpen = true;
        sel_ = 0;
    }
    // Reopen the store at the current beacon (menu entry; the star map's SQUARE does the same).
    void openStore(game::Run& run) {
        mapOpen = false;
        sel_ = 0;
        run.openStore();
    }
    // True while an overlay owns the input (event, store, map, sector select, game over).
    bool active(const game::Run& run) const;
    void update(game::Run& run, const plat::InputState& in);
    void draw(const game::Run& run, gfx::QuadBatch& qb, const game::Ship& ship) const;
    // Store / ship screen up: it darkens the screen; the caller redraws the hull + resource row on top.
    bool dimsHud(const game::Run& run) const {
        return run.active() && !mapOpen && (shipOpen || run.phase() == game::Run::Phase::Store);
    }

private:
    void updateMap(game::Run& run, const plat::InputState& in);
    void drawMap(const game::Run& run, gfx::QuadBatch& qb, const game::Ship& ship) const;
    void drawEvent(const game::Run& run, gfx::QuadBatch& qb) const;
    void drawFooter(int x, int y, int w, const char* hint, const std::string& toast) const;
    void windowFrame(gfx::QuadBatch& qb, int x, int y, int w, int h, uint32_t fill = 0) const;
    // Store / upgrade screen look (img/storeUI, img/upgradeUI): pale folder window with a title tab,
    // dark hex inner panels, the store's highlighted item bar.
    void folderFrame(gfx::QuadBatch& qb, int x, int y, int w, int h, const char* title) const;
    void hexPanel(gfx::QuadBatch& qb, int x, int y, int w, int h) const;
    void selectBar(gfx::QuadBatch& qb, int x, int y, int w, int h) const;
    void artSprite(const char* tex, float u0, float v0, float u1, float v1, int x, int y, int w, int h,
                   uint32_t col = 0xFFFFFFFF) const;
    // Outcome box centred on cx; returns its height (0 = nothing to show).
    int outcomeBox(gfx::QuadBatch& qb, int cx, int y, const std::string& summary, bool measureOnly) const;
    void drawStore(const game::Run& run, gfx::QuadBatch& qb, const game::Ship& ship) const;
    void drawSectorSelect(const game::Run& run, gfx::QuadBatch& qb) const;
    // The whole-run sector map; choosing = sector select (numbered choices, selection).
    void drawSectorMap(const game::Run& run, gfx::QuadBatch& qb, bool choosing) const;
    void drawResources(const game::Run& run, const game::Ship& ship, float x, float y, bool fuelOnly = false) const;
    int storeRows(const game::Run& run, const game::Ship& ship) const;
    // Ship screen rows: kind 0 reactor, 1 system(id), 2 unequip weapon(i), 3 unequip drone(i), 4 equip cargo(i),
    // 5 rename crew(crew index), 6 augment(i) (info only)
    // Item card panel (description, stats, icon) in the box x,y,w,h; `action` = what X does (may be null).
    void drawCard(gfx::QuadBatch& qb, const ItemCard& c, int x, int y, int w, int h) const;
    struct ShipRow {
        int kind, id;
    };
    int shipRows(const game::Run& run, ShipRow* out, int max) const;
    void updateShip(game::Run& run, const plat::InputState& in);
    void drawShip(const game::Run& run, gfx::QuadBatch& qb, const game::Ship& ship) const;
    // Crew rename: on-screen keyboard over the ship screen.
    void updateRename(game::Run& run, const plat::InputState& in);
    void drawRename(gfx::QuadBatch& qb) const;
    bool oskOpen_ = false;  // the system keyboard (PSP) is doing the rename
    int renameCrew_ = -1;  // crew index being renamed, -1 = keyboard closed
    std::string nameBuf_;
    int keyX_ = 0, keyY_ = 0;

    int sel_ = 0;
    int scroll_ = 0;
    int mapSel_ = -1;
    int lastPhase_ = -1;
    int lastDialog_ = -1;
};

}  // namespace ui
