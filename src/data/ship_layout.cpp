#include "data/ship_layout.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/pak.h"
#include "core/xml.h"
#include "platform/platform.h"

namespace data {

const Room* ShipLayout::room(int id) const {
    for (int i = 0; i < roomCount; ++i)
        if (rooms[i].id == id) return &rooms[i];
    return nullptr;
}

void ShipLayout::roomBounds(int& x0, int& y0, int& x1, int& y1) const {
    x0 = y0 = 1 << 20;
    x1 = y1 = -(1 << 20);
    for (int i = 0; i < roomCount; ++i) {
        const Room& r = rooms[i];
        if (r.x < x0) x0 = r.x;
        if (r.y < y0) y0 = r.y;
        if (r.x + r.w > x1) x1 = r.x + r.w;
        if (r.y + r.h > y1) y1 = r.y + r.h;
    }
    if (roomCount == 0) x0 = y0 = x1 = y1 = 0;
}

void ShipLayout::shieldCenter(float& cx, float& cy) const {
    int x0, y0, x1, y1;
    roomBounds(x0, y0, x1, y1);
    cx = (x0 + x1) * 0.5f * kTile + float(ellipseX);
    cy = (y0 + y1) * 0.5f * kTile + float(ellipseY + vertical);
}

namespace {

// Whitespace tokenizer over a NUL-terminated buffer.
struct Tok {
    char* p;
    const char* next() {
        while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) ++p;
        if (!*p) return nullptr;
        char* s = p;
        while (*p && !(*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) ++p;
        if (*p) *p++ = 0;
        return s;
    }
    int num() {
        const char* t = next();
        return t ? int(strtol(t, nullptr, 10)) : 0;
    }
};

bool parseTxt(char* buf, ShipLayout& L) {
    Tok t{buf};
    while (const char* k = t.next()) {
        if (!strcmp(k, "X_OFFSET")) L.xOffset = t.num();
        else if (!strcmp(k, "Y_OFFSET")) L.yOffset = t.num();
        else if (!strcmp(k, "VERTICAL")) L.vertical = t.num();
        else if (!strcmp(k, "ELLIPSE")) {
            L.ellipseW = t.num();
            L.ellipseH = t.num();
            L.ellipseX = t.num();
            L.ellipseY = t.num();
        } else if (!strcmp(k, "ROOM")) {
            Room r;
            r.id = t.num();
            r.x = t.num();
            r.y = t.num();
            r.w = t.num();
            r.h = t.num();
            if (L.roomCount < kMaxRooms) L.rooms[L.roomCount++] = r;
        } else if (!strcmp(k, "DOOR")) {
            Door d;
            d.x = t.num();
            d.y = t.num();
            d.roomA = t.num();
            d.roomB = t.num();
            d.vertical = t.num() != 0;
            if (L.doorCount < kMaxDoors) L.doors[L.doorCount++] = d;
        }
        // unknown tokens ignored
    }
    return L.roomCount > 0;
}

char slideChar(const char* s) {
    if (!s || !*s) return 'n';
    return s[0] == 'n' ? 'n' : s[0];
}

}  // namespace

bool loadShipLayout(const core::Pak& pak, const char* name, ShipLayout& L) {
    L = ShipLayout{};
    char path[96];
    snprintf(path, sizeof path, "data/%s.txt", name);
    const core::PakEntry* e = pak.find(path);
    if (!e) {
        plat::log("layout: missing %s", path);
        return false;
    }
    char* buf = static_cast<char*>(malloc(e->rawSize + 1));
    if (!buf || !pak.read(*e, buf)) {
        free(buf);
        return false;
    }
    buf[e->rawSize] = 0;
    bool ok = parseTxt(buf, L);
    free(buf);
    if (!ok) return false;

    snprintf(path, sizeof path, "data/%s.xml", name);
    core::XmlDoc doc;
    if (!doc.load(pak, path)) return true;  // images optional (should not happen for real ships)
    const core::XmlNode* r = doc.ftl();
    if (const core::XmlNode* img = r->first("img")) {
        L.imgX = img->attrInt("x");
        L.imgY = img->attrInt("y");
        L.imgW = img->attrInt("w");
        L.imgH = img->attrInt("h");
    }
    if (const core::XmlNode* off = r->first("offsets")) {
        if (const core::XmlNode* f = off->first("floor")) {
            L.floorX = f->attrInt("x");
            L.floorY = f->attrInt("y");
        }
        if (const core::XmlNode* c = off->first("cloak")) {
            L.cloakX = c->attrInt("x");
            L.cloakY = c->attrInt("y");
        }
    }
    if (const core::XmlNode* wm = r->first("weaponMounts")) {
        for (const core::XmlNode* m = wm->first("mount"); m && L.mountCount < kMaxMounts; m = m->nextNamed("mount")) {
            Mount& o = L.mounts[L.mountCount++];
            o.x = m->attrInt("x");
            o.y = m->attrInt("y");
            o.rotate = m->attrBool("rotate");
            o.mirror = m->attrBool("mirror");
            o.gib = m->attrInt("gib");
            o.slide = slideChar(m->attr("slide"));
        }
    }
    // Explosion pieces <explosion><gib1>...: offset (hull image px), velocity, direction (deg), spin.
    if (const core::XmlNode* ex = r->first("explosion")) {
        for (int i = 1; i <= kMaxGibs; ++i) {
            char tag[8];
            snprintf(tag, sizeof tag, "gib%d", i);
            const core::XmlNode* g = ex->first(tag);
            if (!g) break;
            Gib& o = L.gibs[L.gibCount++];
            o.x = g->childInt("x");
            o.y = g->childInt("y");
            if (const core::XmlNode* v = g->first("velocity")) {
                o.vMin = v->attrFloat("min");
                o.vMax = v->attrFloat("max");
            }
            if (const core::XmlNode* d = g->first("direction")) {
                o.dirMin = d->attrFloat("min");
                o.dirMax = d->attrFloat("max");
            }
        }
    }
    return true;
}

}  // namespace data
