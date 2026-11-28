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
        if (!strcmp(line, "cursor_speed")) cursorSpeed = v < 0 ? 0 : v > 2 ? 2 : v;
        else if (!strcmp(line, "show_hints")) showHints = v != 0;
        else if (!strcmp(line, "select_power_bars")) selectPowerBars = v != 0;
        else if (!strcmp(line, "debug_overlay")) debugOverlay = v != 0;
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
    fprintf(f, "cursor_speed=%d\nshow_hints=%d\nselect_power_bars=%d\ndebug_overlay=%d\n", cursorSpeed, showHints ? 1 : 0,
            selectPowerBars ? 1 : 0, debugOverlay ? 1 : 0);
    fclose(f);
    return true;
}

}  // namespace ui
