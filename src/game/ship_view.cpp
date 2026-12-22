#include "game/ship_view.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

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

// Frames along one axis of a sheet. Declared frame size can exceed the real image
// (e.g. bomblauncher_1_strip17.png is 50 px tall, sheet says fh=52): clamp to >= 1.
int gridCount(int total, int frame) { return frame > 0 && total >= frame ? total / frame : 1; }

}  // namespace

bool ShipView::load(const core::Pak& pak, const data::AnimDb& anims, const data::Blueprints& bps,
                    const data::ShipBlueprint& bp, gfx::TextureCache& tc) {
    releaseTextures();  // the previous ship's art may be trimmed from now on
    tc_ = &tc;
    bp_ = &bp;
    roomGfx_.clear();
    weapons_.clear();
    if (!data::loadShipLayout(pak, bp.layout.c_str(), layout_)) return false;

    char path[128];
    // Hull image: player ships use img/ship/<img>_base.png; enemies img/ships_glow/<img>_base.png.
    snprintf(path, sizeof path, "img/ship/%s_base.png", bp.img.c_str());
    hull_ = hold(path);
    if (!hull_) {
        snprintf(path, sizeof path, "img/ships_glow/%s_base.png", bp.img.c_str());
        hull_ = hold(path);
    }
    snprintf(path, sizeof path, "img/ship/%s_floor.png", bp.img.c_str());
    floor_ = hold(path);
    // Explosion pieces (same folder as the hull).
    for (int i = 0; i < data::kMaxGibs; ++i) gibs_[i] = nullptr;
    for (int i = 0; i < layout_.gibCount; ++i) {
        snprintf(path, sizeof path, "img/ship/%s_gib%d.png", bp.img.c_str(), i + 1);
        gibs_[i] = hold(path);
        if (!gibs_[i]) {
            snprintf(path, sizeof path, "img/ships_glow/%s_gib%d.png", bp.img.c_str(), i + 1);
            gibs_[i] = hold(path);
        }
    }
    destroyedT_ = 0;
    smoke_ = hold("img/effects/fire_smoke.png");
    doorSheet_ = hold("img/effects/door_sheet.png");
    o2Stripes_[0] = hold("img/effects/low_o2_stripes_2x2.png");
    o2Stripes_[1] = hold("img/effects/low_o2_stripes_2x1.png");
    o2Stripes_[2] = hold("img/effects/low_o2_stripes_1x2.png");
    // Cloak art: <cloakImage> override or the hull image name (all in img/ship/, enemies too).
    snprintf(path, sizeof path, "img/ship/%s_cloak.png", (bp.cloakImage.empty() ? bp.img : bp.cloakImage).c_str());
    cloak_ = hold(path);
    cloakT_ = 0;
    snprintf(path, sizeof path, "img/ship/%s_shields1.png", bp.img.c_str());
    shields_ = hold(path);
    if (!shields_ && bp.name.compare(0, 12, "PLAYER_SHIP_") != 0) shields_ = hold("img/ship/enemy_shields.png");

    // Weapons: blueprint weaponList order -> mount index.
    anims_ = &anims;
    tc_ = &tc;
    // Artillery guns (one per <artillery> system, in systemList order) sit on the mounts after the
    // weapon slots: Federation cruiser 4 slots + 1 gun = 5 mounts, flagship stages 4 + 4/3/2 = 8/7/6.
    artillery_.clear();
    for (const data::ShipSystemDef& s : bp.systems)
        if (s.id == data::SYS_ARTILLERY) artillery_.push_back(bps.weapon(s.weapon.c_str()));
    {
        std::vector<const data::WeaponBlueprint*> ws;
        for (const std::string& n : bp.weapons) ws.push_back(bps.weapon(n.c_str()));
        setWeapons(ws);
    }

    roomGfx_.resize(layout_.roomCount);
    for (const data::ShipSystemDef& s : bp.systems)
        if (s.start) setRoomSystem(s);

    // Crew art per race: walk + type anims for all four facings.
    races_.clear();
    anims_ = &anims;
    tc_ = &tc;
    doorT_.assign(layout_.doorCount, 0.0f);
    lockT_.assign(size_t(layout_.roomCount), 0.0f);
    pickLockdownArt(pak);
    selected_.clear();
    hoverRoom_ = -1;
    hoverDoor_ = -1;
    plat::log("ship %s: %d rooms, %d doors, tex %u KB", bp.name.c_str(), layout_.roomCount, layout_.doorCount,
              unsigned(tc.bytes() / 1024));
    return true;
}

void ShipView::addWeaponGfx(const data::WeaponBlueprint* wb, int mount, int idx) {
    if (!wb || mount < 0 || mount >= layout_.mountCount) return;
    const data::WeaponAnim* wa = anims_->weaponAnim(wb->weaponArt.c_str());
    const data::AnimSheet* sh = wa ? anims_->sheet(wa->sheet.c_str()) : nullptr;
    const gfx::Texture* t = sh ? hold(sh->path.c_str()) : nullptr;
    if (!t) return;
    WeaponGfx g;
    g.tex = t;
    g.cols = gridCount(t->origW, sh->fw);
    g.rows = gridCount(t->origH, sh->fh);
    g.anim = *wa;
    g.mount = layout_.mounts[mount];
    g.idx = idx;
    weapons_.push_back(g);
}

void ShipView::setWeapons(const std::vector<const data::WeaponBlueprint*>& ws) {
    weapons_.clear();
    for (size_t i = 0; i < ws.size(); ++i) addWeaponGfx(ws[i], int(i), int(i));
    // Artillery: mount weaponSlots + k (docs/mechanics/ship-rendering.md). If the layout has fewer
    // mounts than that, the last mounts. idx -1 - k keeps them out of weaponRect (weapon bar slots).
    const int n = int(artillery_.size());
    int first = bp_ ? bp_->weaponSlots : 4;
    if (first + n > layout_.mountCount) first = layout_.mountCount - n;
    for (int k = 0; k < n; ++k) addWeaponGfx(artillery_[size_t(k)], first + k, -1 - k);
}

// Room interior art + system icon for a system definition of the ship blueprint.
void ShipView::setRoomSystem(const data::ShipSystemDef& s) {
    char path[128];
    for (int i = 0; i < layout_.roomCount && i < int(roomGfx_.size()); ++i) {
        if (layout_.rooms[i].id != s.room) continue;
        RoomGfx& g = roomGfx_[size_t(i)];
        g.sys = s.id;
        if (!s.img.empty()) {
            snprintf(path, sizeof path, "img/ship/interior/%s.png", s.img.c_str());
            g.interior = hold(path);
        }
        snprintf(path, sizeof path, "img/icons/s_%s_overlay.png", data::systemName(s.id));
        g.icon = hold(path);
    }
}

void ShipView::syncWeapons(const Ship& s) {
    std::vector<const data::WeaponBlueprint*> ws;
    for (const WeaponState& w : s.weapons()) ws.push_back(w.bp);
    setWeapons(ws);
    // Systems bought in a store (blueprint entries with start="false") get their room art now.
    if (!bp_) return;
    for (const SystemState& st : s.systems()) {
        for (const data::ShipSystemDef& d : bp_->systems) {
            if (d.id != st.id) continue;
            for (int i = 0; i < layout_.roomCount && i < int(roomGfx_.size()); ++i)
                if (layout_.rooms[i].id == st.room && roomGfx_[size_t(i)].sys != st.id) {
                    data::ShipSystemDef def = d;
                    def.room = st.room;
                    setRoomSystem(def);
                }
            break;
        }
    }
}

const gfx::Texture* ShipView::hold(const char* path) const {
    const gfx::Texture* t = tc_ ? tc_->get(path) : nullptr;
    if (!t) return nullptr;
    for (const gfx::Texture* h : held_)
        if (h == t) return t;  // pinned once per view
    tc_->acquire(path);
    held_.push_back(t);
    return t;
}

void ShipView::releaseTextures() {
    if (tc_)
        for (const gfx::Texture* t : held_) tc_->release(t);
    held_.clear();
    races_.clear();  // their sheets were pinned through held_
}

const ShipView::RaceGfx* ShipView::race(const std::string& name) const {
    for (const RaceGfx& r : races_)
        if (r.name == name) return &r;
    RaceGfx g;
    g.name = name;
    // Female humans: same layout as the human sheet, own texture.
    auto texFor = [&](const data::AnimSheet* sh) -> const gfx::Texture* {
        const gfx::Texture* t = nullptr;
        if (sh && name == "female") {
            std::string p = sh->path;
            size_t k = p.find("human_base");
            if (k != std::string::npos) t = hold(p.replace(k, 5, "female").c_str());
        }
        if (!t) t = sh ? hold(sh->path.c_str()) : nullptr;
        return t;
    };
    auto fill = [&](AnimRef& r, const data::Anim* a) {
        const data::AnimSheet* sh = a ? anims_->sheet(a->sheet.c_str()) : nullptr;
        const gfx::Texture* t = texFor(sh);
        if (!t) return;
        r.tex = t;
        r.cols = gridCount(t->origW, sh->fw);
        r.rows = gridCount(t->origH, sh->fh);
        r.x = a->x;
        r.y = a->y;
        r.len = a->length > 0 ? a->length : 1;
        r.time = a->time > 0 ? a->time : 1.0f;
    };
    // Anim names from data/animations.xml: <race>_walk_<dir>, _type_<dir>, _shoot_<dir> (melee),
    // _punch_up / _punch_down (no left/right in the data: left/right/down use punch_down).
    // _fire_<dir> is the extinguisher (fire fighting); _repair has no direction (system / breach repair).
    static const char* kAct[6] = {"walk", "type", "shoot", "punch", "fire", "repair"};
    const char* raceName = name == "female" ? "human" : name.c_str();
    for (int act = 0; act < 6; ++act)
        for (int f = 0; f < 4; ++f) {
            const char* dir = act == 3 ? (Facing(f) == Facing::Up ? "up" : "down") : facingName(Facing(f));
            char an[64];
            if (act == 5) snprintf(an, sizeof an, "%s_repair", raceName);
            else snprintf(an, sizeof an, "%s_%s_%s", raceName, kAct[act], dir);
            const data::Anim* a = anims_->anim(an);
            if (!a && (act < 2 || act >= 4)) {  // walk / type / fire / repair: human art for races without their own
                if (act == 5) snprintf(an, sizeof an, "human_repair");
                else snprintf(an, sizeof an, "human_%s_%s", kAct[act], dir);
                a = anims_->anim(an);
            }
            fill(g.anim[act][f], a);  // missing shoot / punch / fire / repair fall back to type at draw time
        }
    fill(g.laser, anims_->anim("crewLaser"));
    races_.push_back(g);
    return &races_.back();
}

bool ShipView::hiddenRoom(int roomId) const {
    if (hidden_.empty()) return false;
    for (int i = 0; i < layout_.roomCount && i < int(hidden_.size()); ++i)
        if (layout_.rooms[i].id == roomId) return hidden_[size_t(i)] != 0;
    return false;
}

bool ShipView::hiddenTile(const Ship& ship, int tx, int ty) const {
    return !hidden_.empty() && hiddenRoom(ship.roomAtPoint((tx + 0.5f) * data::kTile, (ty + 0.5f) * data::kTile));
}

// Crystal lockdown art (UNVERIFIED which file the original uses, docs/mechanics/crew.md): the best
// match by name, first among data/animations.xml anims (crystal shards growing), else a still image
// under img/ with "lockdown" in its name. Lockdown bomb weapon art is skipped.
void ShipView::pickLockdownArt(const core::Pak& pak) {
    lockAnim_ = nullptr;
    lockSheet_ = nullptr;
    lockTex_ = nullptr;
    auto lower = [](std::string n) {
        for (char& ch : n) ch = char(ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch);
        return n;
    };
    auto has = [](const std::string& n, const char* w) { return n.find(w) != std::string::npos; };
    auto weaponish = [&](const std::string& n) {
        return has(n, "bomb") || has(n, "weapon") || has(n, "explosion") || has(n, "button") || has(n, "icon") ||
               has(n, "launcher") || has(n, "projectile");
    };
    int best = 0;
    std::string bestName;
    for (const auto& kv : anims_->anims()) {
        const std::string n = lower(kv.first);
        const bool lock = has(n, "lockdown");
        if (!(lock || (has(n, "crystal") && (has(n, "shard") || has(n, "lock")))) || weaponish(n)) continue;
        const data::AnimSheet* sh = anims_->sheet(kv.second.sheet.c_str());
        if (!sh || weaponish(lower(sh->path))) continue;
        const int sc = 10 + lock * 4 + has(lower(sh->path), "img/effects/") * 2 + has(n, "crystal");
        if (sc > best || (sc == best && (n.size() < bestName.size() || (n.size() == bestName.size() && n < bestName)))) {
            best = sc;
            bestName = n;
            lockAnim_ = &kv.second;
            lockSheet_ = sh;
        }
    }
    if (lockSheet_) lockTex_ = hold(lockSheet_->path.c_str());
    std::string img;
    if (!lockTex_) {
        lockAnim_ = nullptr;
        lockSheet_ = nullptr;
        for (int i = 0; i < pak.count(); ++i) {
            const char* raw = pak.name(pak.entry(i));
            const std::string n = lower(raw);
            if (n.compare(0, 4, "img/") != 0 || !has(n, "lockdown") || !has(n, ".png") || weaponish(n)) continue;
            if (img.empty() || n.size() < img.size() || (n.size() == img.size() && raw < img)) img = raw;
        }
        if (!img.empty()) lockTex_ = hold(img.c_str());
    }
    plat::log("lockdownart: %s%s%s", lockAnim_ ? bestName.c_str() : img.empty() ? "(none: drawn rim)" : img.c_str(),
              lockSheet_ ? " sheet " : "", lockSheet_ ? lockSheet_->path.c_str() : "");
}

// Shards encase the room: along all four walls, pointing inward, every ~12 ship px with a fixed
// per-room jitter; an anim grows over its length once, then holds its last frame,
// and runs back the last 0.5 s before the lockdown ends. Look UNVERIFIED (observed in the original:
// crystal clusters line the sealed room's walls).
void ShipView::drawLockdown(const View& v, const Ship& ship) const {
    if (!lockTex_) return;
    const gfx::Texture* t = lockTex_;
    int cols = 1, rows = 1, len = 1, col0 = 0, row = 0;
    float tm = 1.0f;
    if (lockAnim_ && lockSheet_) {
        cols = gridCount(t->origW, lockSheet_->fw);
        rows = gridCount(t->origH, lockSheet_->fh);
        len = lockAnim_->length > 0 ? lockAnim_->length : 1;
        col0 = lockAnim_->x;
        row = rows - 1 - lockAnim_->y;  // desc y counts rows from the bottom
        if (row < 0) row = 0;
        if (col0 + len > cols) len = cols - col0 > 0 ? cols - col0 : 1;
        tm = lockAnim_->time > 0 ? lockAnim_->time : 1.0f;
    }
    const float fu = float(t->w) / float(cols), fv = float(t->h) / float(rows);
    const float fw = float(t->origW) / float(cols), fh = float(t->origH) / float(rows);  // world px
    const float gx = gridX(), gy = gridY();
    // Art taller than a tile is a whole-room overlay: one copy stretched over the room.
    const bool overlay = fh > data::kTile * 1.2f || fw > data::kTile * 1.2f;
    plat::Sprite sp[96];
    int n = 0;
    for (int i = 0; i < layout_.roomCount && i < int(lockT_.size()); ++i) {
        const data::Room& r = layout_.rooms[i];
        const float left = ship.roomLockdown(r.id);
        if (left <= 0) continue;
        const float age = fminf(lockT_[size_t(i)], left < 0.5f ? left / 0.5f * tm : tm);
        int f = int(age / tm * float(len));
        f = f < 0 ? 0 : f >= len ? len - 1 : f;
        const float u0 = float(col0 + f) * fu, u1 = u0 + fu, v0 = float(row) * fv, v1 = v0 + fv;
        const float rx = gx + r.x * data::kTile, ry = gy + r.y * data::kTile;
        const float rw = r.w * data::kTile, rh = r.h * data::kTile;
        if (overlay) {
            if (n < 96) sp[n++] = plat::Sprite{v.sx(rx), v.sy(ry), rw * v.scale, rh * v.scale, u0, v0, u1, v1, 0xFFFFFFFF};
            continue;
        }
        // All four walls, art pointing into the room: as stored on the top wall, upside down on the
        // bottom, a quarter turn on the left / right walls (dst rect = final screen rect).
        const float stride = 12.0f, w = fw * v.scale, hh = fh * v.scale;
        uint32_t hs = uint32_t(r.id) * 2654435761u + 12345u;
        auto jit = [&hs] {
            hs = hs * 1103515245u + 12345u;
            return float((hs >> 16) % 6u);
        };
        for (float x = 0; x + fw * 0.5f <= rw && n < 92; x += stride) {
            const float sx = v.sx(rx + fmaxf(0.0f, fminf(rw - fw, x + jit())));
            sp[n++] = plat::Sprite{sx, v.sy(ry), w, hh, u0, v0, u1, v1, 0xFFFFFFFF};  // top
            plat::Sprite b{sx, v.sy(ry + rh) - hh, w, hh, u0, v0, u1, v1, 0xFFFFFFFF};
            b.rot = 2;  // half turn + mirror = upside down
            b.flipX = true;
            sp[n++] = b;
        }
        for (float y = fh * 0.5f; y + fw <= rh - fh * 0.5f && n < 92; y += stride) {
            const float sy = v.sy(ry + fmaxf(0.0f, fminf(rh - fw, y + jit())));
            plat::Sprite l{v.sx(rx), sy, hh, w, u0, v0, u1, v1, 0xFFFFFFFF};
            l.rot = 3;  // top-wall art turned so its base sits on the left wall
            sp[n++] = l;
            plat::Sprite rr{v.sx(rx + rw) - hh, sy, hh, w, u0, v0, u1, v1, 0xFFFFFFFF};
            rr.rot = 1;
            sp[n++] = rr;
        }
        if (n >= 64) {  // big rooms: draw this batch before the next room
            plat::drawSprites(t->handle, sp, n, true);
            n = 0;
        }
    }
    if (n) plat::drawSprites(t->handle, sp, n, true);
}

void ShipView::drawTileAnims(const View& v, const Ship& ship) const {
    struct Fx {
        const char* anim;
        bool fire;
    };
    static const Fx kFx[2] = {{"breach", false}, {"fire_large", true}};
    const float k = v.scale >= 0.7f ? 2.0f : 1.0f;
    const float gx = gridX(), gy = gridY();
    int x0, y0, x1, y1;
    layout_.roomBounds(x0, y0, x1, y1);
    for (const Fx& fx : kFx) {
        const data::Anim* a = anims_->anim(fx.anim);
        const data::AnimSheet* sh = a ? anims_->sheet(a->sheet.c_str()) : nullptr;
        const gfx::Texture* t = sh ? tc_->get(sh->path.c_str()) : nullptr;
        if (!t) continue;
        int cols = gridCount(t->origW, sh->fw), rows = gridCount(t->origH, sh->fh);
        float fu = float(t->w) / cols, fv = float(t->h) / rows;
        int frame = int(animClock_ / (a->time > 0 ? a->time : 1.0f) * a->length) % (a->length > 0 ? a->length : 1);
        int col = a->x + frame, row = rows - 1 - a->y;
        plat::Sprite sp[96];
        int n = 0;
        for (int ty = y0; ty < y1 && n < 96; ++ty)
            for (int tx = x0; tx < x1 && n < 96; ++tx) {
                const TileState* ts = ship.tile(tx, ty);
                if (!ts || (fx.fire ? ts->fire : ts->breach) <= 0 || hiddenTile(ship, tx, ty)) continue;
                float cx = v.sx(gx + (tx + 0.5f) * data::kTile), cy = v.sy(gy + (ty + 0.5f) * data::kTile);
                float w = fu * k, h = fv * k;
                float u0 = col * fu, u1 = (col + 1) * fu;
                if (!fx.fire) {  // breach: static, frames run small -> large; severity from repair progress
                    const int len = a->length > 0 ? a->length : 1;
                    int bf = int(ceilf(ts->breach / 100.0f * float(len))) - 1;
                    bf = bf < 0 ? 0 : bf >= len ? len - 1 : bf;
                    u0 = (a->x + bf) * fu;
                    u1 = u0 + fu;
                }
                // Fire: full strength while its health lasts, gone the moment it is out (observed in the
                // original: no fade while crew fight it; docs/mechanics/fire.md).
                const uint32_t tint = 0xFFFFFFFF;
                sp[n++] = plat::Sprite{floorf(cx - w / 2 + 0.5f), floorf(cy - h / 2 + 0.5f), w, h, u0, row * fv,
                                       u1, (row + 1) * fv, tint};
            }
        if (n) plat::drawSprites(t->handle, sp, n, false);
    }
    // Smoke puffs rising from burning tiles (fire_smoke.png: 7-frame strip, no anim entry; UNVERIFIED layout).
    if (smoke_) {
        const int frames = 7;
        float fu = float(smoke_->w) / frames, fv = float(smoke_->h);
        plat::Sprite sp[96];
        int n = 0;
        for (int ty = y0; ty < y1 && n < 96; ++ty)
            for (int tx = x0; tx < x1 && n < 96; ++tx) {
                const TileState* ts = ship.tile(tx, ty);
                if (!ts || ts->fire <= 0 || hiddenTile(ship, tx, ty)) continue;
                float ph = fmodf(animClock_ * 0.8f + float((tx * 7 + ty * 3) % 10) / 10.0f, 1.0f);  // 0..1 life
                int frame = int(ph * frames) % frames;
                float cx = v.sx(gx + (tx + 0.5f) * data::kTile), cy = v.sy(gy + (ty + 0.5f) * data::kTile) - ph * 10.0f * k;
                float w = fu * k, h = fv * k;
                int al = int(170 * (1.0f - ph));
                sp[n++] = plat::Sprite{floorf(cx - w / 2), floorf(cy - h), w, h, frame * fu, 0, (frame + 1) * fu, fv,
                                       uint32_t(al) * 0x01010101u};
            }
        if (n) plat::drawSprites(smoke_->handle, sp, n, false);
    }
}

void ShipView::drawGibs(const View& v) const {
    // Each piece drifts along its XML direction (degrees clockwise from up, UNVERIFIED) at
    // velocity × 70 + 6 px/s (UNVERIFIED), fading out from half of kWreckTime on. No free rotation on our sprites.
    const float t = destroyedT_;
    const float half = kWreckTime * 0.5f;
    int a = t < half ? 255 : t > kWreckTime ? 0 : int(255 * (kWreckTime - t) / half);
    if (a <= 0) return;
    for (int i = 0; i < layout_.gibCount; ++i) {
        const gfx::Texture* g = gibs_[i];
        if (!g) continue;
        const data::Gib& gb = layout_.gibs[i];
        float f = float((i * 37) % 100) / 100.0f;  // deterministic pick inside the ranges
        float vel = (gb.vMin + (gb.vMax - gb.vMin) * f) * 70.0f + 6.0f;
        float dir = (gb.dirMin + (gb.dirMax - gb.dirMin) * f) * 3.14159265f / 180.0f;
        float wx = gridX() + layout_.imgX + gb.x + sinf(dir) * vel * t;
        float wy = gridY() + layout_.imgY + gb.y - cosf(dir) * vel * t;
        drawTex(g, v, wx, wy, uint32_t(a) * 0x01010101u);
    }
}

void ShipView::tick(float dt, const Ship& ship) {
    animClock_ += dt;
    tickWeapons(dt, ship);
    destroyedT_ = ship.destroyed() ? destroyedT_ + dt : 0.0f;
    // Cloak fades in / out over kCloakFade s (UNVERIFIED timing, docs/mechanics/combat.md).
    const float kCloakFade = 0.5f;
    cloakT_ = fminf(1.0f, fmaxf(0.0f, cloakT_ + (ship.cloaked() && !ship.destroyed() ? dt : -dt) / kCloakFade));
    for (size_t i = 0; i < doorT_.size(); ++i) {
        float d = (ship.doorOpen(int(i)) ? 1.0f : -1.0f) * dt * 4.0f;  // ~0.25 s (UNVERIFIED)
        doorT_[i] = fminf(1.0f, fmaxf(0.0f, doorT_[i] + d));
    }
    for (int i = 0; i < layout_.roomCount && i < int(lockT_.size()); ++i)
        lockT_[size_t(i)] = ship.roomLockdown(layout_.rooms[i].id) > 0 ? lockT_[size_t(i)] + dt : 0.0f;
    for (DeathFx& f : deathFx_) f.t += dt;
    for (size_t i = 0; i < deathFx_.size();)
        if (deathFx_[i].t >= 0.5f) deathFx_.erase(deathFx_.begin() + long(i));
        else ++i;
    // Zoltan that were alive and are not any more explode.
    for (int uid : liveUid_) {
        const int i = ship.crewIndexByUid(uid);
        if (i < 0) continue;
        const Crew& c = ship.crew(i);
        if (!c.alive && c.race == "energy" && deathFx_.size() < 16) deathFx_.push_back({ship.crewDrawX(i), c.y, 0.0f, c.room});
    }
    liveUid_.clear();
    for (int i = 0; i < ship.crewCount(); ++i)
        if (ship.crew(i).alive) liveUid_.push_back(ship.crew(i).uid);
}

void ShipView::addTargets(const View& v, const Ship& ship, ui::TargetSet& ts) const {
    const float gx = gridX(), gy = gridY(), T = data::kTile * v.scale;
    for (int i = 0; i < layout_.roomCount; ++i) {
        const data::Room& r = layout_.rooms[i];
        ui::Target t;
        t.kind = ui::TargetKind::Room;
        t.id = r.id;
        t.sysId = roomGfx_[i].sys;
        t.x = v.sx(gx + r.x * data::kTile);
        t.y = v.sy(gy + r.y * data::kTile);
        t.w = r.w * T;
        t.h = r.h * T;
        t.priority = 0;
        ts.add(t);
    }
    for (int i = 0; i < layout_.doorCount; ++i) {
        const data::Door& d = layout_.doors[i];
        ui::Target t;
        t.kind = ui::TargetKind::Door;
        t.id = i;
        float ex = v.sx(gx + d.x * data::kTile), ey = v.sy(gy + d.y * data::kTile);
        float thin = 6, len = T * 0.8f;  // generous hit box around the door line
        if (d.vertical) { t.x = ex - thin / 2; t.y = ey + (T - len) / 2; t.w = thin; t.h = len; }
        else { t.x = ex + (T - len) / 2; t.y = ey - thin / 2; t.w = len; t.h = thin; }
        t.priority = 1;
        ts.add(t);
    }
    for (int i = 0; i < ship.crewCount(); ++i) {
        const Crew& c = ship.crew(i);
        if (!c.alive || ship.hostile(c)) continue;
        ui::Target t;
        t.kind = ui::TargetKind::Crew;
        t.id = i;
        float sz = T * 0.7f;
        t.x = v.sx(gx + c.x) - sz / 2;
        t.y = v.sy(gy + c.y) - sz / 2;
        t.w = t.h = sz;
        t.priority = 2;
        ts.add(t);
    }
}

void ShipView::addEnemyTargets(const View& v, ui::TargetSet& ts) const {
    const float gx = gridX(), gy = gridY(), T = data::kTile * v.scale;
    for (int i = 0; i < layout_.roomCount; ++i) {
        const data::Room& r = layout_.rooms[i];
        ui::Target t;
        t.kind = ui::TargetKind::EnemyRoom;
        t.id = r.id;
        t.x = v.sx(gx + r.x * data::kTile);
        t.y = v.sy(gy + r.y * data::kTile);
        t.w = r.w * T;
        t.h = r.h * T;
        t.priority = 0;
        ts.add(t);
    }
}

bool ShipView::mountWorld(int i, float& wx, float& wy) const {
    if (i < 0 || i >= layout_.mountCount) return false;
    wx = gridX() + layout_.imgX + layout_.mounts[i].x;
    wy = gridY() + layout_.imgY + layout_.mounts[i].y;
    return true;
}

bool ShipView::mountDir(int i, float& dx, float& dy) const {
    if (i < 0 || i >= layout_.mountCount) return false;
    dx = layout_.mounts[i].rotate ? 1.0f : 0.0f;
    dy = layout_.mounts[i].rotate ? 0.0f : -1.0f;
    return true;
}

// Centre of the hull image in grid pixels (the shield bubble is drawn around the hull, not the rooms).
void ShipView::hullCenter(float& cx, float& cy) const {
    const float w = hull_ ? float(hull_->origW) : float(layout_.imgW);
    const float h = hull_ ? float(hull_->origH) : float(layout_.imgH);
    cx = layout_.imgX + w * 0.5f;
    cy = layout_.imgY + h * 0.5f;
}

bool ShipView::shieldEllipse(float& cx, float& cy, float& a, float& b) const {
    if (layout_.ellipseW <= 0 || layout_.ellipseH <= 0) return false;
    hullCenter(cx, cy);
    cx += gridX();
    cy += gridY();
    a = float(layout_.ellipseW);
    b = float(layout_.ellipseH);
    return true;
}

bool ShipView::roomCenter(int roomId, float& wx, float& wy) const {
    const data::Room* r = layout_.room(roomId);
    if (!r) return false;
    wx = gridX() + (r->x + r->w * 0.5f) * data::kTile;
    wy = gridY() + (r->y + r->h * 0.5f) * data::kTile;
    return true;
}

void ShipView::bounds(float& x0, float& y0, float& x1, float& y1) const {
    x0 = gridX() + layout_.imgX;
    y0 = gridY() + layout_.imgY;
    x1 = x0 + (hull_ ? hull_->origW : layout_.imgW);
    y1 = y0 + (hull_ ? hull_->origH : layout_.imgH);
}

void ShipView::drawCentered(const gfx::Texture* t, const View& v, float wx, float wy, uint32_t tint) const {
    if (!t) return;
    float w = t->origW * v.scale, h = t->origH * v.scale;
    plat::Sprite s{floorf(v.sx(wx) - w / 2 + 0.5f), floorf(v.sy(wy) - h / 2 + 0.5f), w, h, 0, 0, float(t->w), float(t->h), tint};
    plat::drawSprites(t->handle, &s, 1, true);
}

void ShipView::drawTex(const gfx::Texture* t, const View& v, float wx, float wy, uint32_t tint) const {
    if (!t) return;
    plat::Sprite s{v.sx(wx), v.sy(wy), t->origW * v.scale, t->origH * v.scale, 0, 0, float(t->w), float(t->h), tint};
    plat::drawSprites(t->handle, &s, 1, true);
}

// Hull: the converter stores it at ~0.375 (or 0.75 when zoomed, drawn 2x). Draw it 1:1 on whole pixels
// with nearest filtering when the view scale matches, instead of a fractional bilinear stretch (blur).
void ShipView::drawHull(const View& v, float wx, float wy, uint32_t tint) const {
    const gfx::Texture* t = hull_;
    if (!t) return;
    const float want = t->origW * v.scale, have = float(t->w);
    const float px = floorf(v.sx(wx) + 0.5f), py = floorf(v.sy(wy) + 0.5f);
    if (fabsf(want - have) <= 1.0f) {
        plat::Sprite s{px, py, float(t->w), float(t->h), 0, 0, float(t->w), float(t->h), tint};
        plat::drawSprites(t->handle, &s, 1, false);
    } else if (fabsf(want - 2.0f * have) <= 2.0f) {
        plat::Sprite s{px, py, 2.0f * t->w, 2.0f * t->h, 0, 0, float(t->w), float(t->h), tint};
        plat::drawSprites(t->handle, &s, 1, true);
    } else {
        drawTex(t, v, wx, wy, tint);
    }
}

// Weapon art is vertical (barrel up). rotate=true turns it 90 deg clockwise (barrel right);
// mirror flips it across the barrel axis. mountPoint (art px) is placed on the mount (hull px).
// UNVERIFIED: anchor/mirror conventions, see docs/mechanics/ship-rendering.md.
plat::Sprite ShipView::weaponSprite(const View& v, const WeaponGfx& w, uint32_t tint, int frame) const {
    const float k = v.scale >= 0.7f ? 2.0f : 1.0f;
    const float fu = float(w.tex->w) / w.cols, fv = float(w.tex->h) / w.rows;
    const float artW = float(w.tex->origW) / w.cols, artH = float(w.tex->origH) / w.rows;
    const float px = fu / artW * k, py = fv / artH * k;  // screen px per art px (crisp native size)
    if (frame < 0 || frame >= w.anim.length) frame = 0;
    const int cell = w.anim.x + frame;  // frames run left to right, then wrap to the next row
    int col = cell % w.cols, row = w.rows - 1 - (w.anim.y + cell / w.cols);
    if (row < 0) col = w.anim.x, row = w.rows - 1 - w.anim.y;
    float mx = float(w.anim.mountX), my = float(w.anim.mountY);
    if (w.mount.mirror) mx = artW - mx;
    float sw = artW * px, sh = artH * py;  // unrotated screen size
    plat::Sprite s{0, 0, sw, sh, col * fu, row * fv, (col + 1) * fu, (row + 1) * fv, tint};
    s.flipX = w.mount.mirror;
    float ax = mx * px, ay = my * py;  // anchor inside unrotated sprite
    if (w.mount.rotate) {
        s.rot = 1;
        s.w = sh;
        s.h = sw;
        float rx = sh - ay, ry = ax;  // clockwise: (x,y) -> (H - y, x)
        ax = rx;
        ay = ry;
    }
    float hx = gridX() + layout_.imgX + w.mount.x, hy = gridY() + layout_.imgY + w.mount.y;
    s.x = floorf(v.sx(hx) - ax + 0.5f);
    s.y = floorf(v.sy(hy) - ay + 0.5f);
    return s;
}

// Charge look (weaponAnim frames 0..chargedFrame, docs/mechanics/ship-rendering.md): frame 0 idle,
// the charge walks the frames up to chargedFrame (ready). Each shot (every shot of a burst, in step
// with its launch sound and projectile) plays the frames fireFrame..end once (kFireFrameS each,
// UNVERIFIED pacing): fireFrame is the launch frame in the data, so the muzzle flash shows when the
// sound plays. 4 frames = 0.24 s, inside the 0.25 s between shots of a volley.
static constexpr float kFireFrameS = 0.06f;

static int fireStart(const data::WeaponAnim& a) {
    return a.fireFrame > a.chargedFrame && a.fireFrame < a.length ? a.fireFrame : a.chargedFrame + 1;
}

const WeaponState* ShipView::weaponState(const WeaponGfx& w, const Ship& ship) {
    const std::vector<WeaponState>& list = w.idx >= 0 ? ship.weapons() : ship.artillery();
    const size_t i = size_t(w.idx >= 0 ? w.idx : -1 - w.idx);
    return i < list.size() ? &list[i] : nullptr;
}

void ShipView::tickWeapons(float dt, const Ship& ship) {
    for (WeaponGfx& w : weapons_) {
        const WeaponState* ws = weaponState(w, ship);
        if (w.fireT >= 0.0f) {
            w.fireT += dt;
            if (w.fireT >= kFireFrameS * float(w.anim.length - fireStart(w.anim))) w.fireT = -1.0f;
        }
        if (!ws) continue;
        // A shot left this gun since the last tick (the sim's Fired event, which plays the launch sound).
        if (w.seen && ws->shotsFired != w.shotsSeen && w.anim.length > fireStart(w.anim)) w.fireT = 0.0f;
        w.shotsSeen = ws->shotsFired;
        w.seen = true;
    }
}

int ShipView::weaponFrame(const WeaponGfx& w, const Ship& ship) {
    const WeaponState* ws = weaponState(w, ship);
    if (!ws || w.anim.chargedFrame <= 0) return 0;
    if (w.fireT >= 0.0f) {
        const int f = fireStart(w.anim) + int(w.fireT / kFireFrameS);
        if (f < w.anim.length) return f;
    }
    if (ws->charged()) return w.anim.chargedFrame;
    const int f = int(ws->chargeFrac() * float(w.anim.chargedFrame));
    return f < w.anim.chargedFrame ? f : w.anim.chargedFrame - 1;
}

void ShipView::drawWeapons(const View& v, const Ship& ship, uint32_t tint) const {
    for (const WeaponGfx& w : weapons_) {
        const plat::Sprite s = weaponSprite(v, w, tint, weaponFrame(w, ship));
        plat::drawSprites(w.tex->handle, &s, 1, false);
    }
}

bool ShipView::weaponRect(const View& v, int i, float& x, float& y, float& w, float& h, bool& rotated) const {
    for (const WeaponGfx& g : weapons_) {
        if (g.idx != i) continue;
        const plat::Sprite s = weaponSprite(v, g, 0xFFFFFFFF);
        x = s.x;
        y = s.y;
        w = s.w;
        h = s.h;
        rotated = g.mount.rotate;
        return true;
    }
    return false;
}

void ShipView::draw(const View& v, gfx::QuadBatch& qb, const Ship& ship) const {
    const float gx = gridX(), gy = gridY();
    if (ship.destroyed() && layout_.gibCount > 0 && destroyedT_ > 0.35f) {  // blown apart
        drawGibs(v);
        return;
    }
    // Zoltan shield: an even, translucent green fill behind the hull (the rim is drawn over the
    // ship below with the bubble art). No green bubble in the game data; colours match screenshots.
    if (shields_ && shieldSuper_ && shieldAlpha_ > 0.0f) {
        float cx, cy;
        hullCenter(cx, cy);
        const float rx = (layout_.ellipseW > 0 ? float(layout_.ellipseW) : float(shields_->origW) * 0.5f) * v.scale;
        const float ry = (layout_.ellipseH > 0 ? float(layout_.ellipseH) : float(shields_->origH) * 0.5f) * v.scale;
        const float sx = v.sx(cx + gx), sy = v.sy(cy + gy);
        const uint32_t fill = rgba(60, 170, 120, int(shieldAlpha_ * 170));
        if (rx > 1 && ry > 1)
            for (int y = int(-ry); y <= int(ry); ++y) {
                const float t = float(y) / ry, k = 1.0f - t * t;
                const float hw = k > 0 ? rx * sqrtf(k) : 0;
                if (hw >= 1) qb.rect(int(sx - hw), int(sy) + y, int(2 * hw), 1, fill);
            }
        qb.flush();
    }
    // Cloak (reference screenshots of the original, docs/mechanics/combat.md "Cloak visuals"): the
    // hull fades out and the ship's <img>_cloak.png outline art fades in over it. Player: hull gone,
    // outline cyan, rooms stay. Enemy: hull stays half visible, outline white; rooms and system icons
    // stay, the interior goes dark (no vision while cloaked unless our crew is aboard; main.cpp updateVision).
    const bool own = ship.side() == 0;
    const float ck = cloak_ ? cloakT_ : 0.0f;
    const int hullA = int(255.0f * (1.0f - ck * (own ? 1.0f : 0.45f)));
    const uint32_t hullTint = uint32_t(hullA) * 0x01010101u;
    drawHull(v, gx + layout_.imgX, gy + layout_.imgY, hullTint);
    // Deployed (powered) state, drawn over the hull. Unpowered weapons retract along `slide`
    // under the hull (UNVERIFIED distance) - handled when power exists.
    drawWeapons(v, ship, hullTint);
    if (ck > 0.0f) {
        const int a = int(255.0f * ck);
        drawTex(cloak_, v, gx + layout_.imgX + layout_.cloakX, gy + layout_.imgY + layout_.cloakY,
                own ? rgba(130, 235, 255, a) : uint32_t(a) * 0x01010101u);
    }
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

    // Low oxygen: rooms tint red as O2 drops (PC look approximated).
    for (int i = 0; i < layout_.roomCount; ++i) {
        const data::Room& r = layout_.rooms[i];
        float o2 = ship.roomOxygen(r.id);
        if (o2 >= 99.0f || (i < int(hidden_.size()) && hidden_[size_t(i)])) continue;
        int a = int((100.0f - o2) * 1.6f);
        if (a > 160) a = 160;
        float x = v.sx(gx + r.x * data::kTile), y = v.sy(gy + r.y * data::kTile);
        qb.rect(int(lroundf(x)), int(lroundf(y)), int(lroundf(r.w * T)), int(lroundf(r.h * T)), rgba(255, 60, 60, a / 3));
        qb.flush();
        // Original art (img/effects/low_o2_stripes_*): pink / red stripes, tiled in 2x2 / 2x1 / 1x2 blocks;
        // only where the air is thin enough to suffocate crew (Ship kSuffocateBelow = 5 %), else just the tint.
        if (o2 >= 5.0f) continue;
        const int sa = 255;
        for (int cy = 0; cy < r.h; cy += 2)
            for (int cx = 0; cx < r.w; cx += 2) {
                const int bw = r.w - cx >= 2 ? 2 : 1, bh = r.h - cy >= 2 ? 2 : 1;
                const gfx::Texture* t = bw == 2 && bh == 2 ? o2Stripes_[0] : bw == 2 ? o2Stripes_[1] : o2Stripes_[2];
                if (!t) continue;
                const float wx = gx + (r.x + cx) * data::kTile, wy = gy + (r.y + cy) * data::kTile;
                const float vh = bw == 1 && bh == 1 ? 0.5f : 1.0f;  // 1x1: top half of the 1x2 art
                plat::Sprite sp{v.sx(wx), v.sy(wy), t->origW * v.scale, t->origH * v.scale * vh,
                                0, 0, float(t->w), float(t->h) * vh, uint32_t(sa) * 0x01010101u};
                plat::drawSprites(t->handle, &sp, 1, true);
            }
    }
    qb.flush();

    // Hovered room: light overlay (PSP UI choice).
    if (const data::Room* hr = layout_.room(hoverRoom_)) {
        float x = v.sx(gx + hr->x * data::kTile), y = v.sy(gy + hr->y * data::kTile);
        qb.rect(int(lroundf(x)), int(lroundf(y)), int(lroundf(hr->w * T)), int(lroundf(hr->h * T)), rgba(120, 200, 255, 90));
        qb.flush();
    }

    // Interior art (system rooms).
    for (int i = 0; i < layout_.roomCount; ++i) {
        const data::Room& r = layout_.rooms[i];
        drawTex(roomGfx_[i].interior, v, gx + r.x * data::kTile, gy + r.y * data::kTile);
    }
    // No sensor vision: rooms go dark (walls, doors and system icons stay visible).
    for (int i = 0; i < layout_.roomCount && i < int(hidden_.size()); ++i) {
        if (!hidden_[size_t(i)]) continue;
        const data::Room& r = layout_.rooms[i];
        float x = v.sx(gx + r.x * data::kTile), y = v.sy(gy + r.y * data::kTile);
        qb.rect(int(lroundf(x)), int(lroundf(y)), int(lroundf(r.w * T)), int(lroundf(r.h * T)), rgba(28, 32, 40, 225));
    }
    qb.flush();

    // Crystal lockdown: the game's crystal art over the sealed room (drawLockdown); a light-blue
    // coating under it, and the old drawn rim only when the data has no lockdown art.
    for (int i = 0; i < layout_.roomCount; ++i) {
        const data::Room& r = layout_.rooms[i];
        if (ship.roomLockdown(r.id) <= 0) continue;
        int x = int(lroundf(v.sx(gx + r.x * data::kTile))), y = int(lroundf(v.sy(gy + r.y * data::kTile)));
        int w = int(lroundf(r.w * T)), h = int(lroundf(r.h * T));
        qb.rect(x, y, w, h, rgba(110, 200, 255, lockTex_ ? 60 : 110));
        if (lockTex_) continue;
        qb.rect(x + 1, y + 1, w - 2, 2, rgba(200, 240, 255, 200));
        qb.rect(x + 1, y + h - 3, w - 2, 2, rgba(200, 240, 255, 200));
        qb.rect(x + 1, y + 3, 2, h - 6, rgba(200, 240, 255, 200));
        qb.rect(x + w - 3, y + 3, 2, h - 6, rgba(200, 240, 255, 200));
    }
    qb.flush();
    drawLockdown(v, ship);

    // Hacked room (docs/mechanics/hacking.md, look UNVERIFIED): a hacking drone on the room's system
    // rims it in the hacking purple (207,70,253, the colour of img/icons/s_hacked*.png); during a hack
    // pulse the room also fills with a pulsing purple veil.
    for (const SystemState& s : ship.systems()) {
        if (s.hacked <= 0 && !s.hackAttached) continue;
        const data::Room* r = layout_.room(s.room);
        if (!r) continue;
        int x = int(lroundf(v.sx(gx + r->x * data::kTile))), y = int(lroundf(v.sy(gy + r->y * data::kTile)));
        int w = int(lroundf(r->w * T)), h = int(lroundf(r->h * T));
        const int e = v.scale >= 0.7f ? 2 : 1;
        int ra = 150;
        if (s.hacked > 0) {
            const float ph = 0.5f + 0.5f * sinf(animClock_ * 6.0f);
            qb.rect(x, y, w, h, rgba(207, 70, 253, 50 + int(60.0f * ph)));
            ra = 200 + int(55.0f * ph);
        }
        const uint32_t rim = rgba(207, 70, 253, ra);
        qb.rect(x + 1, y + 1, w - 2, e, rim);
        qb.rect(x + 1, y + h - 1 - e, w - 2, e, rim);
        qb.rect(x + 1, y + 1 + e, e, h - 2 - 2 * e, rim);
        qb.rect(x + w - 1 - e, y + 1 + e, e, h - 2 - 2 * e, rim);
    }
    qb.flush();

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
            int frame = int(doorT_[i] * 4.0f + 0.5f);
            s = plat::Sprite{0, 0, T, T, frame * fu, 0, (frame + 1) * fu, fv, 0xFFFFFFFF};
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

    // Hovered door: bright outline around the door line (PSP UI choice).
    if (hoverDoor_ >= 0 && hoverDoor_ < layout_.doorCount) {
        const data::Door& d = layout_.doors[hoverDoor_];
        int ex = int(lroundf(v.sx(gx + d.x * data::kTile))), ey = int(lroundf(v.sy(gy + d.y * data::kTile)));
        int len = int(lroundf(T)), t = 2;
        uint32_t c = rgba(120, 220, 255);
        if (d.vertical) {
            qb.rect(ex - t - 1, ey - 1, 2 * t + 2, 1, c);
            qb.rect(ex - t - 1, ey + len, 2 * t + 2, 1, c);
            qb.rect(ex - t - 1, ey - 1, 1, len + 2, c);
            qb.rect(ex + t, ey - 1, 1, len + 2, c);
        } else {
            qb.rect(ex - 1, ey - t - 1, len + 2, 1, c);
            qb.rect(ex - 1, ey + t, len + 2, 1, c);
            qb.rect(ex - 1, ey - t - 1, 1, 2 * t + 2, c);
            qb.rect(ex + len, ey - t - 1, 1, 2 * t + 2, c);
        }
        qb.flush();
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
        // Status tint: red destroyed, orange damaged, blue ionized, purple hacked, else as drawn.
        uint32_t tint = 0xFFFFFFFF;
        if (const SystemState* s = ship.systemInRoom(r.id)) {
            if (s->damage > 0 && s->damage >= s->capacity) tint = rgba(255, 60, 50);
            else if (s->damage > 0) tint = rgba(255, 150, 40);
            else if (s->ion > 0) tint = rgba(90, 150, 255);
            else if (s->hacked > 0) tint = rgba(207, 70, 253);
        }
        plat::Sprite sp{floorf(v.sx(cx) - w / 2 + 0.5f), floorf(v.sy(cy) - h / 2 + 0.5f), w, h, 0, 0,
                        float(ic->w), float(ic->h), tint};
        plat::drawSprites(ic->handle, &sp, 1, false);
    }

    // Breaches and fires (per tile, anims from data/animations.xml, art at native 0.5 size).
    drawTileAnims(v, ship);

    // Crew: walk anim while moving, type anim while manning / working, shoot anim in melee, punch
    // anim breaking doors or sabotaging, walk frame 0 when idle. Crew sharing a tile with the
    // other side are drawn kShareOffset apart (Ship::crewDrawX).
    const float k = v.scale >= 0.7f ? 2.0f : 1.0f;
    static const std::string kFemale = "female";
    for (int i = 0; i < ship.crewCount(); ++i) {
        const Crew& c = ship.crew(i);
        if (!c.alive || (hiddenRoom(c.room) && !(lifeforms_ && c.owner != 0 && !c.traits.drone))) continue;
        const RaceGfx* rg = race(c.female ? kFemale : c.race);
        const bool job = c.working && !c.moving;
        const int act = c.fighting ? 2 : c.punching ? 3 : job && c.workKind == 1 ? 4 : job && c.workKind > 1 ? 5
                        : (c.manning || job) ? 1 : 0;
        const AnimRef* ap = &rg->anim[act][int(c.facing)];
        if (!ap->tex && act >= 2) ap = &rg->anim[1][int(c.facing)];
        if (!ap->tex) ap = &rg->anim[0][int(c.facing)];
        const AnimRef& a = *ap;
        if (!a.tex) continue;
        const bool animated = c.moving || act > 0;
        int frame = animated && c.stun <= 0 ? int(c.animTime / a.time * a.len) % a.len : 0;
        // Anim desc y counts rows from the BOTTOM of the sheet (docs/formats/animations.md).
        int col = a.x + frame, row = a.rows - 1 - a.y;
        float fu = float(a.tex->w) / a.cols, fv = float(a.tex->h) / a.rows;
        float w = fu * k, h = fv * k;
        float cx = v.sx(gx + ship.crewDrawX(i)), cy = v.sy(gy + c.y);
        // Boarders keep their normal colours (no owner tint).
        uint32_t tint = 0xFFFFFFFF;
        if (c.mind) tint = rgba(240, 140, 255);  // mind controlled (either way): purple
        if (c.stun > 0) tint = rgba(170, 170, 255);
        plat::Sprite s{floorf(cx - w / 2 + 0.5f), floorf(cy - h / 2 + 0.5f), w, h, col * fu, row * fv,
                       (col + 1) * fu, (row + 1) * fv, tint};
        plat::drawSprites(a.tex->handle, &s, 1, false);
        // Melee bolt (crewLaser): one shot per shoot cycle, flying from the shooter to its target
        // during the second half of the cycle (timing UNVERIFIED).
        if (act == 2 && c.stun <= 0 && rg->laser.tex && c.fightUid != 0) {
            const int ti = ship.crewIndexByUid(c.fightUid);
            float ph = fmodf(c.animTime / a.time, 1.0f);
            if (ti >= 0 && ph >= 0.5f) {
                const AnimRef& l = rg->laser;
                float tx = v.sx(gx + ship.crewDrawX(ti)), ty = v.sy(gy + ship.crew(ti).y);
                float t = (ph - 0.5f) * 2.0f;
                float bx = cx + (tx - cx) * t, by = cy + (ty - cy) * t;
                float lu = float(l.tex->w) / l.cols, lv = float(l.tex->h) / l.rows;
                int lr = l.rows - 1 - l.y;
                const bool horiz = fabsf(tx - cx) > fabsf(ty - cy);
                float lw = (horiz ? lv : lu) * k, lh = (horiz ? lu : lv) * k;  // dst rect turns with the art
                plat::Sprite b{floorf(bx - lw / 2 + 0.5f), floorf(by - lh / 2 + 0.5f), lw, lh, l.x * lu, lr * lv,
                               (l.x + 1) * lu, (lr + 1) * lv, 0xFFFFFFFF};
                b.rot = horiz ? 1 : 0;  // the bolt art is vertical
                plat::drawSprites(l.tex->handle, &b, 1, false);
            }
        }
        if (c.hp < c.traits.maxHp) {  // health bar above head
            int bw = int(w) - 2, bx = int(floorf(cx - bw / 2.0f)), by = int(floorf(cy - h / 2 - 2));
            if (ship.hostile(c) && ship.sharesTile(i)) by -= 3;  // shared tile: stagger the two bars
            float f = c.hp / c.traits.maxHp;
            qb.rect(bx - 1, by - 1, bw + 2, 3, rgba(0, 0, 0, 200));
            qb.rect(bx, by, int(bw * f + 0.5f), 1, f > 0.5f ? rgba(90, 230, 90) : f > 0.25f ? rgba(240, 200, 60) : rgba(240, 60, 50));
        }
        if (i < int(selected_.size()) && selected_[i]) {
            int x = int(floorf(cx - w / 2 + 0.5f)), y = int(floorf(cy - h / 2 + 0.5f)), s2 = int(w);
            uint32_t g = rgba(60, 255, 60);
            qb.rect(x, y, s2, 1, g);
            qb.rect(x, y + s2 - 1, s2, 1, g);
            qb.rect(x, y, 1, s2, g);
            qb.rect(x + s2 - 1, y, 1, s2, g);
        }
    }
    if (const gfx::Texture* t = deathFx_.empty() ? nullptr : tc_->get("img/effects/explosion_big1_strip10_green.png")) {
        // Fitted into the crewman's tile (the strip is a ship-explosion sheet, far bigger than a cell).
        const float fu = float(t->w) / 10.0f, fw = float(t->origW) / 10.0f, fh = float(t->origH);
        const float fit = fminf(1.0f, float(data::kTile) / fmaxf(1.0f, fmaxf(fw, fh)));
        const float w = fw * fit * v.scale, h = fh * fit * v.scale;
        for (const DeathFx& f : deathFx_) {
            if (hiddenRoom(f.room)) continue;
            const int fr = int(f.t / 0.5f * 10.0f) > 9 ? 9 : int(f.t / 0.5f * 10.0f);
            const float cx = v.sx(gx + f.x), cy = v.sy(gy + f.y);
            plat::Sprite s{floorf(cx - w / 2 + 0.5f), floorf(cy - h / 2 + 0.5f), w, h, fr * fu, 0, (fr + 1) * fu, float(t->h), 0xFFFFFFFF};
            plat::drawSprites(t->handle, &s, 1, true);
        }
    }
    // Internal drones (repair / anti-personnel): small marker in their room (art TODO).
    for (const DroneState& d : ship.drones()) {
        if (!d.deployed || !d.powered || d.room < 0 || hiddenRoom(d.room)) continue;
        const data::Room* r = layout_.room(d.room);
        if (!r) continue;
        int x = int(v.sx(gx + (r->x + r->w * 0.5f) * data::kTile)), y = int(v.sy(gy + (r->y + r->h * 0.5f) * data::kTile));
        uint32_t c = d.bp->kind == data::DroneType::Battle ? rgba(255, 120, 60) : rgba(120, 220, 255);
        qb.rect(x - 3, y - 3, 6, 6, rgba(0, 0, 0, 200));
        qb.rect(x - 2, y - 2, 4, 4, c);
    }
    qb.flush();

    // Shield bubble: ellipse image centred on the hull image (hullCenter), stretched to the ELLIPSE
    // semi-axes (player art is exactly 2a x 2b; the shared enemy_shields.png is not), so the
    // bubble matches where Battle stops shots.
    if (shields_ && shieldAlpha_ > 0.0f) {
        float cx, cy;
        hullCenter(cx, cy);
        cx += gx;
        cy += gy;
        float w = layout_.ellipseW > 0 ? 2.0f * layout_.ellipseW : float(shields_->origW);
        float h = layout_.ellipseH > 0 ? 2.0f * layout_.ellipseH : float(shields_->origH);
        int a = int(shieldAlpha_ * 255);
        // No green bubble in the game data: tint the blue art (rgba() premultiplies by a).
        const uint32_t tint = shieldSuper_ ? rgba(110, 255, 170, a) : uint32_t(a * 0x01010101u);
        plat::Sprite s{v.sx(cx - w * 0.5f), v.sy(cy - h * 0.5f), w * v.scale, h * v.scale, 0, 0, float(shields_->w),
                       float(shields_->h), tint};
        plat::drawSprites(shields_->handle, &s, 1, true);
    }
}

}  // namespace game
