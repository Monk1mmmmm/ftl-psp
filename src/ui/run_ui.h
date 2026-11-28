// Run overlays (M6): star map, event dialog, store, sector select, game over.
// PSP-native layouts at 480x272; text via the game's bitmap fonts. Controls: docs/controls.md.
#pragma once
#include "game/run.h"
#include "gfx/button_icons.h"
#include "gfx/debug_text.h"
#include "gfx/font.h"
#include "platform/platform.h"

namespace data { class TextDb; }

namespace ui {

class RunUi {
public:
    gfx::Font* title = nullptr;  // 12 bold
    gfx::Font* body = nullptr;   // 10
    gfx::Font* small = nullptr;  // 8
    gfx::ButtonIcons* icons = nullptr;

    bool mapOpen = false;
    bool shipOpen = false;       // upgrades & cargo screen
    bool wantNewRun = false;     // game over: start again
    int fleeTarget = -1;         // set when the player jumps away mid-combat (main stops the fight)

    void openShip() {
        shipOpen = true;
        sel_ = 0;
    }
    // True while an overlay owns the input (event, store, map, sector select, game over).
    bool active(const game::Run& run) const;
    void update(game::Run& run, const plat::InputState& in);
    void draw(const game::Run& run, gfx::QuadBatch& qb, const game::Ship& ship) const;

private:
    void updateMap(game::Run& run, const plat::InputState& in);
    void drawMap(const game::Run& run, gfx::QuadBatch& qb, const game::Ship& ship) const;
    void drawEvent(const game::Run& run, gfx::QuadBatch& qb) const;
    void drawStore(const game::Run& run, gfx::QuadBatch& qb, const game::Ship& ship) const;
    void drawSectorSelect(const game::Run& run, gfx::QuadBatch& qb) const;
    void drawResources(const game::Run& run, const game::Ship& ship, float x, float y) const;
    int storeRows(const game::Run& run, const game::Ship& ship) const;
    // Ship screen rows: kind 0 reactor, 1 system(id), 2 unequip weapon(i), 3 unequip drone(i), 4 equip cargo(i)
    struct ShipRow {
        int kind, id;
    };
    int shipRows(const game::Run& run, ShipRow* out, int max) const;
    void updateShip(game::Run& run, const plat::InputState& in);
    void drawShip(const game::Run& run, gfx::QuadBatch& qb, const game::Ship& ship) const;

    int sel_ = 0;
    int scroll_ = 0;
    int mapSel_ = -1;
    int lastPhase_ = -1;
    int lastDialog_ = -1;
};

}  // namespace ui
