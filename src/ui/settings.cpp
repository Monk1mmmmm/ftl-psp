#include "ui/settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform/platform.h"

namespace ui {

namespace {
void path(char* out, size_t n) { snprintf(out, n, "%ssettings.ini", plat::dataDir()); }
}  // namespace

bool Settings::load() {
    char p[256];
    path(p, sizeof p);
    FILE* f = fopen(p, "r");
    if (!f) return false;
    char line[128];
    while (fgets(line, sizeof line, f)) {
        char* eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        int v = atoi(eq + 1);
        if (!strcmp(line, "language")) {
            char* val = eq + 1;
            val[strcspn(val, "\r\n ")] = 0;
            snprintf(language, sizeof language, "%s", *val ? val : "en");
            continue;
        }
        if (!strcmp(line, "language_chosen")) languageChosen = v != 0;
        else if (!strcmp(line, "cursor_speed")) cursorSpeed = v < 0 ? 0 : v > 2 ? 2 : v;
        else if (!strcmp(line, "show_hints")) showHints = v != 0;
        else if (!strcmp(line, "nub_beam_aim")) nubBeamAim = v != 0;
        else if (!strcmp(line, "debug_overlay")) debugOverlay = v != 0;
        else if (!strcmp(line, "music_volume")) musicVolume = v < 0 ? 0 : v > 10 ? 10 : v;
        else if (!strcmp(line, "sound_volume")) soundVolume = v < 0 ? 0 : v > 10 ? 10 : v;
        else if (!strcmp(line, "difficulty")) difficulty = v < 0 ? 0 : v > 2 ? 2 : v;
        else if (!strcmp(line, "advanced")) advanced = v != 0;
    }
    fclose(f);
    return true;
}

bool Settings::save() const {
    char p[256];
    path(p, sizeof p);
    FILE* f = fopen(p, "w");
    if (!f) {
        plat::log("settings: cannot write %s", p);
        return false;
    }
    fprintf(f, "cursor_speed=%d\nshow_hints=%d\ndebug_overlay=%d\nmusic_volume=%d\nsound_volume=%d\n"
               "difficulty=%d\nadvanced=%d\nlanguage=%s\nlanguage_chosen=%d\nnub_beam_aim=%d\n",
            cursorSpeed, showHints ? 1 : 0, debugOverlay ? 1 : 0, musicVolume, soundVolume,
            difficulty, advanced ? 1 : 0, language, languageChosen ? 1 : 0, nubBeamAim ? 1 : 0);
    fclose(f);
    return true;
}

}  // namespace ui
