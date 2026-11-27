// PSP button icons (original pixel art generated in code) and rich text with
// inline icon tokens: {X} {O} {SQ} {TRI} {L} {R} {START} {SELECT} {DPAD} {UP}
// {DOWN} {LEFT} {RIGHT} {UPDOWN} {LEFTRIGHT} {NUB}.
#pragma once
#include <stdint.h>

#include "gfx/font.h"

namespace gfx {

class ButtonIcons {
public:
    bool init();  // builds the atlas texture
    void shutdown();
    // Draws icon by token name (without braces); returns width drawn (0 if unknown).
    int draw(const char* token, int len, float x, float y) const;
    int width(const char* token, int len) const;
    int height() const { return 11; }

    // Text with {TOKEN} icons. (x,y) = top-left of line; icons centered on font line.
    int drawRich(const Font& f, float x, float y, const char* s, uint32_t abgr) const;
    int measureRich(const Font& f, const char* s) const;

private:
    struct Icon {
        const char* name;
        int x, y, w, h;
    };
    const Icon* find(const char* token, int len) const;
    plat::TexHandle tex_ = 0;
    void* mem_ = nullptr;
};

}  // namespace gfx
