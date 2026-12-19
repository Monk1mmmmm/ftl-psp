// Hangar (new run: choose the ship), laid out like the original's customize screen and adapted to
// 480x272 and the pad. The original's img/customizeUI art where it fits (hangar bay background,
// ship list buttons and miniships), the shared Skin widgets for the rest.
//   Centre: the selected ship with its rooms and crew (own ShipView + Ship, own texture cache).
//   Left:   RENAME + ship name, SHIP box (< LIST >, RANDOM SHIP), LAYOUT A / B / C, HIDE ROOMS,
//           the ship's 3 achievements ("Complete 2 for Layout B") and the victory trophy.
//   Right:  EASY / NORMAL / HARD, START, Advanced Edition Content DISABLED / ENABLED (remembered in
//           the settings; without it the Lanius and the Type C ships can't start), ship class and
//           description.
//   Bottom: system icons with their levels; CREW (CUSTOMIZE = rename), WEAPONS, DRONES, AUGMENTATIONS.
//   CHOOSE YOUR SHIP (LIST / TRIANGLE): grid of the 10 ship families, TYPE A / B / C tabs.
// Controls: D-pad moves the selection, X activates, L / R previous / next ship, TRIANGLE list,
// SQUARE hide rooms, START starts the run, O back. Locked ships can be viewed; START is refused
// and the unlock hint shows. docs/controls.md.
#pragma once
#include <stdint.h>

#include <string>
#include <vector>

#include "platform/platform.h"
#include "ui/item_info.h"
#include "ui/skin.h"

namespace core { class Pak; }
namespace data { class AchievementDb; class AnimDb; class Blueprints; class TextDb; }
namespace game { class Profile; class Ship; class ShipView; }
namespace gfx { class TextureCache; }

namespace ui {

struct Settings;

// Ship class name ("Kestrel Cruiser") of a player blueprint (the name itself if unknown).
std::string shipClassName(const data::TextDb& text, const data::Blueprints& bps, const std::string& bp);
// How to unlock a hangar ship layout: the game's hint texts plus progress (Type B: achievements done).
std::string shipUnlockHint(const data::TextDb& text, const data::Blueprints& bps, const game::Profile& profile,
                           const data::AchievementDb* achievements, int fam, int layout);

class Hangar {
public:
    Skin skin;  // main.cpp copies RunUi's; the hangar draws its art through its own cache while open
    const core::Pak* pak = nullptr;
    const data::Blueprints* bps = nullptr;
    const data::AnimDb* anims = nullptr;
    const data::TextDb* text = nullptr;
    const game::Profile* profile = nullptr;
    const data::AchievementDb* achievements = nullptr;
    Settings* settings = nullptr;  // difficulty, AE content (saved when changed)
    const char* sound = nullptr;   // UI sound requested this frame (main.cpp plays and clears it)

    enum class Result : uint8_t { None, Back, Start };

    ~Hangar() { close(); }
    // bp: the ship to show first (a player blueprint; "" = the Kestrel).
    void open(const std::string& bp);
    void close();  // frees the preview ship and the hangar's textures
    bool isOpen() const { return open_; }
    Result update(const plat::InputState& in);
    void draw();  // full screen, between beginFrame / endFrame

    // After Result::Start: the chosen blueprint, the ship's name ("" = unchanged) and the crew names
    // in blueprint crew order (as shown; the run gives its crew these names).
    const std::string& chosen() const { return bp_; }
    std::string shipName() const { return shipName_ == defaultName_ ? std::string() : shipName_; }
    const std::vector<std::string>& crewNames() const { return crewNames_; }

private:
    enum Widget : int {
        wRename, wPrev, wList, wNext, wRandom, wLayA, wLayB, wLayC, wHide, wAch0, wAch1, wAch2, wTrophy,
        wEasy, wNormal, wHard, wStart, wAeOff, wAeOn,
        wCrew0, wWeap0 = wCrew0 + 8, wDrone0 = wWeap0 + 4, wAug0 = wDrone0 + 4, kWidgets = wAug0 + 3
    };
    struct Rect {
        int x = 0, y = 0, w = 0, h = 0;
        bool on = false;
    };
    void select(int fam, int layout);  // shows that ship (loads the preview)
    void loadPreview();
    void layoutWidgets();
    void move(int dx, int dy);
    void activate(int w);
    void cycle(int dir);
    void randomShip();
    bool unlocked(int fam, int layout) const;
    // An Advanced Edition ship (Lanius, Type C) while AE content is set to DISABLED.
    bool aeBlocked(int fam, int layout) const;
    bool playable(int fam, int layout) const { return unlocked(fam, layout) && !aeBlocked(fam, layout); }
    bool exists(int fam, int layout) const;
    void startRename(int target);  // -1 ship name, else crew index
    void finishRename(const std::string& s);
    void updateKeyboard(const plat::InputState& in);
    void updateGrid(const plat::InputState& in);

    int lines(const gfx::Font& f, int x, int y, int w, const std::string& s, uint32_t c, int maxLines, int lh) const;
    void drawFrame(int x, int y, int w, int h, const char* title) const;
    void choice(const Rect& r, const char* label, bool chosen, bool enabled, bool focus, const gfx::Font* f = nullptr) const;
    void drawPreview();
    void drawSystems() const;
    void drawLeft() const;
    void drawRight() const;
    void drawBottom() const;
    void drawTooltip() const;
    void drawGrid() const;
    void drawKeyboard() const;
    std::string tx(const char* id, const char* fallback) const;
    std::string fit(const gfx::Font& f, const std::string& s, int w) const;
    void icon(const ItemCard& c, int x, int y, int w, int h) const;  // card icon scaled into a box

    bool open_ = false;
    gfx::TextureCache* tc_ = nullptr;  // preview ship + hangar art, freed on close
    game::ShipView* view_ = nullptr;
    game::Ship* sim_ = nullptr;
    bool previewOk_ = false;
    float viewScale_ = 0.375f, viewOx_ = 0, viewOy_ = 0;
    int fam_ = 0, layout_ = 0;
    std::string bp_, shipName_, defaultName_;
    std::vector<std::string> crewNames_;
    uint64_t nameSeed_ = 1, rng_ = 1;
    bool hideRooms_ = false;
    int focus_ = wStart;
    Rect r_[kWidgets];
    // CHOOSE YOUR SHIP grid
    bool grid_ = false;
    int gridType_ = 0, gridSel_ = 0;
    // Rename: system keyboard (PSP) or our own (desktop)
    int renameTarget_ = -2;  // -2 closed, -1 ship, >= 0 crew index
    bool osk_ = false;
    std::string nameBuf_;
    int keyX_ = 0, keyY_ = 0;
    float blink_ = 0;
};

}  // namespace ui
