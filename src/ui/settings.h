// User settings, persisted to <dataDir>/settings.ini (key=value lines).
#pragma once

namespace ui {

struct Settings {
    int cursorSpeed = 1;    // 0 slow, 1 normal, 2 fast
    bool showHints = true;
    bool nubBeamAim = true;  // beam direction pick: the nub points the beam (off: it moves the cursor)  // context hint bar with button icons
    bool debugOverlay = false;     // dev: ship name / memory / FPS lines over the HUD
    int musicVolume = 6, soundVolume = 8;  // 0..10
    int difficulty = 1;  // new runs: 0 Easy, 1 Normal, 2 Hard (hangar choice, remembered)
    bool advanced = true;  // new runs: Advanced Edition content (hangar choice, remembered)
    char language[12] = "en";  // game text language: en, de, es, fr, it, pl, pt, ru, ja, zh-Hans
    bool languageChosen = false;  // picked in Options; else the system language is used at each start

    // Normal = the old Slow (1.5); Slow / Fast keep the old ratios to Normal (0.6x / 1.6x).
    float cursorPxPerFrame() const { return cursorSpeed == 0 ? 0.9f : cursorSpeed == 2 ? 2.4f : 1.5f; }
    bool load();
    bool save() const;
};

}  // namespace ui
