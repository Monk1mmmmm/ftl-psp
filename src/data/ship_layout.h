// Ship layout: rooms/doors (data/<layout>.txt) + image placement (data/<layout>.xml).
// Format notes: docs/formats/ship-layout.md.
#pragma once
#include <stdint.h>

namespace core { class Pak; }

namespace data {

constexpr int kTile = 35;  // original pixels per tile
constexpr int kMaxRooms = 48;
constexpr int kMaxDoors = 96;
constexpr int kMaxMounts = 16;

struct Room {
    int id, x, y, w, h;  // tiles, relative to layout grid origin
};

struct Door {
    int x, y;          // tile
    int roomA, roomB;  // -1 = outside (airlock)
    bool vertical;     // true: on left edge of tile (x,y); false: on top edge
};

struct Mount {
    int x, y;
    bool rotate, mirror;
    int gib;
    char slide;  // 'u','d','l','r','n'
};

constexpr int kMaxGibs = 8;

struct Gib {
    int x = 0, y = 0;  // offset of gib image inside the hull image (original px)
    float vMin = 0, vMax = 0, dirMin = 0, dirMax = 0;  // drift speed (UNVERIFIED units) and direction in degrees
};

struct ShipLayout {
    // .txt
    int xOffset = 0, yOffset = 0;  // tiles
    int vertical = 0;  // VERTICAL px (enemy ships; also shifts the shield ellipse, see shieldCenter)
    int ellipseW = 0, ellipseH = 0, ellipseX = 0, ellipseY = 0;  // ELLIPSE semi-axes + offset
    int roomCount = 0, doorCount = 0;
    Room rooms[kMaxRooms];
    Door doors[kMaxDoors];
    // .xml (original pixels, relative to grid origin)
    int imgX = 0, imgY = 0, imgW = 0, imgH = 0;
    int floorX = 0, floorY = 0, cloakX = 0, cloakY = 0;
    int mountCount = 0;
    Mount mounts[kMaxMounts];
    int gibCount = 0;
    Gib gibs[kMaxGibs];

    const Room* room(int id) const;
    // Bounding box of rooms in tiles.
    void roomBounds(int& x0, int& y0, int& x1, int& y1) const;
    // Shield ellipse centre in grid px: room-bounds centre + ELLIPSE offset + (0, VERTICAL).
    // UNVERIFIED fit: enemy layouts have ELLIPSE y ~ -VERTICAL, which centres the bubble on the
    // hull only with VERTICAL added (docs/mechanics/combat.md "Projectile paths").
    void shieldCenter(float& cx, float& cy) const;
};

// Loads data/<name>.txt and data/<name>.xml. Returns false if .txt is missing.
bool loadShipLayout(const core::Pak& pak, const char* name, ShipLayout& out);

}  // namespace data
