#include "game/ship_view.h"

#include <math.h>
#include <stdio.h>

#include "data/anims.h"
#include "platform/platform.h"

namespace game {

namespace {
uint32_t rgba(int r, int g, int b, int a = 255) {
    return uint32_t(r * a / 255) | (uint32_t(g * a / 255) << 8) | (uint32_t(b * a / 255) << 16) | (uint32_t(a) << 24);
}
// UNVERIFIED approximations of the PC colors (docs/mechanics/ship-rendering.md).
const uint32_t kFloor = rgba(230, 226, 219);
const uint32_t kTileLine = rgba(198, 194, 187);
const uint32_t kWall = rgba(0, 0, 0);

// Preferred crew placement order: manned stations first.
const data::SystemId kCrewOrder[] = {data::SYS_PILOT, data::SYS_ENGINES, data::SYS_WEAPONS, data::SYS_SHIELDS};
}  // namespace

bool ShipView::load(const core::Pak& pak, const data::AnimDb& anims, const data::ShipBlueprint& bp, gfx::TextureCache& tc) {
    bp_ = &bp;
    roomGfx_.clear();
    crew_.clear();
    if (!data::loadShipLayout(pak, bp.layout.c_str(), layout_)) return false;

    char path[128];
    // Hull image: player ships use img/ship/<img>_base.png; enemies img/ships_glow/<img>_base.png.
    snprintf(path, sizeof path, "img/ship/%s_base.png", bp.img.c_str());
    hull_ = tc.get(path);
    if (!hull_) {
        snprintf(path, sizeof path, "img/ships_glow/%s_base.png", bp.img.c_str());
        hull_ = tc.get(path);
    }
    snprintf(path, sizeof path, "img/ship/%s_floor.png", bp.img.c_str());
    floor_ = tc.get(path);
    doorSheet_ = tc.get("img/effects/door_sheet.png");

    roomGfx_.resize(layout_.roomCount);
    for (const data::ShipSystemDef& s : bp.systems) {
        if (!s.start) continue;
        for (int i = 0; i < layout_.roomCount; ++i) {
            if (layout_.rooms[i].id != s.room) continue;
            RoomGfx& g = roomGfx_[i];
            g.sys = s.id;
            if (!s.img.empty()) {
                snprintf(path, sizeof path, "img/ship/interior/%s.png", s.img.c_str());
                g.interior = tc.get(path);
            }
            snprintf(path, sizeof path, "img/icons/s_%s_overlay.png", data::systemName(s.id));
            g.icon = tc.get(path);
        }
    }

    // Crew: one per slot, manned stations first, then remaining rooms.
    std::vector<int> roomOrder;
    for (data::SystemId sid : kCrewOrder)
        if (const data::ShipSystemDef* s = bp.system(sid))
            if (s->start && layout_.room(s->room)) roomOrder.push_back(s->room);
    for (int i = 0; i < layout_.roomCount; ++i) {
        bool have = false;
        for (int r : roomOrder) have |= (r == layout_.rooms[i].id);
        if (!have) roomOrder.push_back(layout_.rooms[i].id);
    }
    std::vector<int> used(layout_.roomCount, 0);
    for (size_t c = 0; c < bp.crewClasses.size() && !roomOrder.empty(); ++c) {
        const std::string& race = bp.crewClasses[c];
        const data::Room* room = layout_.room(roomOrder[c % roomOrder.size()]);
        int idx = int(room - layout_.rooms);
        int slot = used[idx]++;
        if (slot >= room->w * room->h) continue;
        CrewGfx g;
        char an[64];
        snprintf(an, sizeof an, "%s_walk_down", race.c_str());
        const data::Anim* a = anims.anim(an);
        if (!a) a = anims.anim("human_walk_down");
        const data::AnimSheet* sh = a ? anims.sheet(a->sheet.c_str()) : nullptr;
        if (!sh) continue;
        g.tex = tc.get(sh->path.c_str());
        if (!g.tex) continue;
        g.cols = sh->fw ? g.tex->origW / sh->fw : 1;
        g.rows = sh->fh ? g.tex->origH / sh->fh : 1;
        g.animX = a->x;
        g.animY = a->y;
        g.animLen = a->length;
        g.animTime = a->time;
        int tx = room->x + slot % room->w, ty = room->y + slot / room->w;
        g.wx = gridX() + (tx + 0.5f) * data::kTile;
        g.wy = gridY() + (ty + 0.5f) * data::kTile;
        crew_.push_back(g);
        plat::log("  crew %s room %d at %.0f,%.0f sheet %dx%d", race.c_str(), room->id, g.wx, g.wy, g.cols, g.rows);
    }
    plat::log("ship %s: %d rooms, %d doors, %u crew, tex %u KB", bp.name.c_str(), layout_.roomCount, layout_.doorCount,
              unsigned(crew_.size()), unsigned(tc.bytes() / 1024));
    return true;
}

void ShipView::bounds(float& x0, float& y0, float& x1, float& y1) const {
    x0 = gridX() + layout_.imgX;
    y0 = gridY() + layout_.imgY;
    x1 = x0 + (hull_ ? hull_->origW : layout_.imgW);
    y1 = y0 + (hull_ ? hull_->origH : layout_.imgH);
}

void ShipView::drawTex(const gfx::Texture* t, const View& v, float wx, float wy, uint32_t tint) const {
    if (!t) return;
    plat::Sprite s{v.sx(wx), v.sy(wy), t->origW * v.scale, t->origH * v.scale, 0, 0, float(t->w), float(t->h), tint};
    plat::drawSprites(t->handle, &s, 1, true);
}

void ShipView::draw(const View& v, gfx::QuadBatch& qb, float timeSec) const {
    const float gx = gridX(), gy = gridY();
    drawTex(hull_, v, gx + layout_.imgX, gy + layout_.imgY);
    drawTex(floor_, v, gx + layout_.imgX + layout_.floorX, gy + layout_.imgY + layout_.floorY);

    // Room floors + tile grid.
    const float T = data::kTile * v.scale;
    for (int i = 0; i < layout_.roomCount; ++i) {
        const data::Room& r = layout_.rooms[i];
        float x = v.sx(gx + r.x * data::kTile), y = v.sy(gy + r.y * data::kTile);
        qb.rect(int(lroundf(x)), int(lroundf(y)), int(lroundf(r.w * T)), int(lroundf(r.h * T)), kFloor);
        for (int c = 1; c < r.w; ++c) qb.rect(int(lroundf(x + c * T)), int(lroundf(y)), 1, int(lroundf(r.h * T)), kTileLine);
        for (int c = 1; c < r.h; ++c) qb.rect(int(lroundf(x)), int(lroundf(y + c * T)), int(lroundf(r.w * T)), 1, kTileLine);
    }
    qb.flush();

    // Interior art (system rooms).
    for (int i = 0; i < layout_.roomCount; ++i) {
        const data::Room& r = layout_.rooms[i];
        drawTex(roomGfx_[i].interior, v, gx + r.x * data::kTile, gy + r.y * data::kTile);
    }

    // Walls: room outlines.
    const int wall = v.scale >= 0.7f ? 2 : 1;
    for (int i = 0; i < layout_.roomCount; ++i) {
        const data::Room& r = layout_.rooms[i];
        int x = int(lroundf(v.sx(gx + r.x * data::kTile))), y = int(lroundf(v.sy(gy + r.y * data::kTile)));
        int w = int(lroundf(r.w * T)), h = int(lroundf(r.h * T));
        qb.rect(x - wall / 2, y - wall / 2, w + wall, wall, kWall);
        qb.rect(x - wall / 2, y + h - wall / 2, w + wall, wall, kWall);
        qb.rect(x - wall / 2, y - wall / 2, wall, h + wall, kWall);
        qb.rect(x + w - wall / 2, y - wall / 2, wall, h + wall, kWall);
    }
    qb.flush();

    // Doors: frame (col 0 = closed, row 0) from 5x5 sheet of 35px frames, vertical art.
    if (doorSheet_) {
        const float fu = doorSheet_->w / 5.0f, fv = doorSheet_->h / 5.0f;
        plat::Sprite sp[data::kMaxDoors];
        int n = 0;
        for (int i = 0; i < layout_.doorCount; ++i) {
            const data::Door& d = layout_.doors[i];
            float wx = gx + d.x * data::kTile, wy = gy + d.y * data::kTile;
            plat::Sprite& s = sp[n++];
            s = plat::Sprite{0, 0, T, T, 0, 0, fu, fv, 0xFFFFFFFF};
            if (d.vertical) {  // on left edge of tile: centered on x
                s.x = v.sx(wx) - T / 2;
                s.y = v.sy(wy);
            } else {  // on top edge: rotate art 90 degrees, centered on y
                s.x = v.sx(wx);
                s.y = v.sy(wy) - T / 2;
                s.rot = 1;
            }
        }
        plat::drawSprites(doorSheet_->handle, sp, n, true);
    }

    // System icons, centered in room.
    for (int i = 0; i < layout_.roomCount; ++i) {
        const gfx::Texture* ic = roomGfx_[i].icon;
        if (!ic) continue;
        const data::Room& r = layout_.rooms[i];
        float cx = gx + (r.x + r.w * 0.5f) * data::kTile, cy = gy + (r.y + r.h * 0.5f) * data::kTile;
        // Icons are converted at 0.5 for legibility: draw at stored size (x2 when zoomed),
        // pixel-snapped, nearest filtering, instead of scaling with the world.
        int k = v.scale >= 0.7f ? 2 : 1;
        float w = float(ic->w * k), h = float(ic->h * k);
        plat::Sprite sp{floorf(v.sx(cx) - w / 2 + 0.5f), floorf(v.sy(cy) - h / 2 + 0.5f), w, h, 0, 0,
                        float(ic->w), float(ic->h), 0xFFFFFFFF};
        plat::drawSprites(ic->handle, &sp, 1, false);
    }

    // Crew (walk-down anim cycling in place for now).
    for (const CrewGfx& c : crew_) {
        int frame = c.animLen > 0 ? int(timeSec / c.animTime * c.animLen) % c.animLen : 0;
        // Anim desc y counts rows from the BOTTOM of the sheet (verified against frame
        // occupancy of people/human_base.png; see docs/formats/animations.md).
        int col = c.animX + frame, row = c.rows - 1 - c.animY;
        float fu = float(c.tex->w) / c.cols, fv = float(c.tex->h) / c.rows;
        // Crew sheets are converted at 0.5 (crisp pixel art) and drawn at stored size
        // (x2 when zoomed), centered on the tile, nearest filtering.
        float k = v.scale >= 0.7f ? 2.0f : 1.0f;
        float w = fu * k, h = fv * k;
        plat::Sprite s{floorf(v.sx(c.wx) - w / 2 + 0.5f), floorf(v.sy(c.wy) - h / 2 + 0.5f), w, h,
                       col * fu, row * fv, (col + 1) * fu, (row + 1) * fv, 0xFFFFFFFF};
        plat::drawSprites(c.tex->handle, &s, 1, false);
    }
}

}  // namespace game
