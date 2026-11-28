// User settings, persisted to <dataDir>/settings.ini (key=value lines).
#pragma once

namespace ui {

struct Settings {
    int cursorSpeed = 1;    // 0 slow, 1 normal, 2 fast
    bool showHints = true;  // context hint bar with button icons
    bool selectPowerBars = false;  // power-bar columns selectable (D-pad "Systems" mode) in addition to rooms
    bool debugOverlay = false;     // dev: ship name / memory / FPS lines over the HUD
    int musicVolume = 6, soundVolume = 8;  // 0..10
    int difficulty = 1;  // new runs: 0 Easy, 1 Normal, 2 Hard (hangar choice, remembered)

    float cursorPxPerFrame() const { return cursorSpeed == 0 ? 1.5f : cursorSpeed == 2 ? 4.0f : 2.5f; }
    bool load();
    bool save() const;
};

}  // namespace ui
