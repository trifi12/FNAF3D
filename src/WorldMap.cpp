#include "WorldMap.h"

#ifdef _WIN32
#include <windows.h>
#endif
#include <GL/gl.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace fnn {

bool WorldMap::loadTextures(const std::string& texDir) {
    bool ok = true;
    ok &= texFloor_.loadFromFile(texDir + "/floor_checker.png");
    ok &= texWall_.loadFromFile(texDir + "/wall_pizzeria.png");
    ok &= texCeiling_.loadFromFile(texDir + "/ceiling_tile.png");
    ok &= texCurtain_.loadFromFile(texDir + "/curtain_purple.png");
    ok &= texStage_.loadFromFile(texDir + "/stage_wood.png");
    ok &= texDoor_.loadFromFile(texDir + "/door_steel.png");
    ok &= texTablecloth_.loadFromFile(texDir + "/tablecloth.png");
    ok &= texPoster_.loadFromFile(texDir + "/poster_rules.png");
    return ok;
}

void WorldMap::addBox(float x, float y, float z, float sx, float sy, float sz, int texKind, bool solid) {
    boxes_.push_back({x, y, z, sx, sy, sz, texKind, solid});
}

void WorldMap::addWallSegment(float x1, float z1, float x2, float z2, int texKind) {
    float minX = std::min(x1, x2), maxX = std::max(x1, x2);
    float minZ = std::min(z1, z2), maxZ = std::max(z1, z2);
    addBox(minX, 0.f, minZ, maxX - minX, kCeilingH, maxZ - minZ, texKind, true);
}

void WorldMap::addWallPoster(float wallX, float wallZ, int normalX, int normalZ, float yBottom, float width, float height, int texKind) {
    const float thick = 0.03f;
    if (normalX != 0) {
        float x = (normalX > 0) ? wallX : (wallX - thick);
        addBox(x, yBottom, wallZ - width * 0.5f, thick, height, width, texKind, false);
    } else {
        float z = (normalZ > 0) ? wallZ : (wallZ - thick);
        addBox(wallX - width * 0.5f, yBottom, z, width, height, thick, texKind, false);
    }
}

void WorldMap::addDetailedTable(float cx, float cz) {
    const float tw = 2.6f, td = 1.3f;
    float x = cx - tw * 0.5f, z = cz - td * 0.5f;
    addBox(x, 0.76f, z, tw, 0.09f, td, 4, true);
    addBox(x + 0.1f, 0.f, z + 0.1f, 0.08f, 0.76f, 0.08f, 3, false);
    addBox(x + tw - 0.18f, 0.f, z + 0.1f, 0.08f, 0.76f, 0.08f, 3, false);
    addBox(x + 0.1f, 0.f, z + td - 0.18f, 0.08f, 0.76f, 0.08f, 3, false);
    addBox(x + tw - 0.18f, 0.f, z + td - 0.18f, 0.08f, 0.76f, 0.08f, 3, false);
    addBox(x + 0.45f, 0.85f, z + 0.25f, 0.24f, 0.03f, 0.24f, 5, false);
    addBox(x + 1.85f, 0.85f, z + 0.75f, 0.24f, 0.03f, 0.24f, 5, false);
    addBox(x + 1.20f, 0.85f, z + 0.50f, 0.18f, 0.24f, 0.18f, 1, false);
    for (float ox : {0.45f, 1.70f}) {
        for (int side : {-1, 1}) {
            float czPos = (side < 0) ? (z - 0.50f) : (z + td + 0.10f);
            addBox(x + ox, 0.44f, czPos, 0.44f, 0.06f, 0.40f, 2, true);
            addBox(x + ox + 0.02f, 0.f, czPos + 0.02f, 0.06f, 0.44f, 0.06f, 3, false);
            addBox(x + ox + 0.36f, 0.f, czPos + 0.32f, 0.06f, 0.44f, 0.06f, 3, false);
            float bz = (side < 0) ? czPos : (czPos + 0.34f);
            addBox(x + ox, 0.50f, bz, 0.44f, 0.48f, 0.06f, 2, false);
        }
    }
}

void WorldMap::addArcadeCabinet(float x, float z, bool faceSouth) {
    addBox(x, 0.f, z, 0.85f, 1.95f, 0.80f, 3, true);
    float screenZ = faceSouth ? (z + 0.78f) : (z - 0.03f);
    addBox(x + 0.12f, 1.05f, screenZ, 0.61f, 0.48f, 0.05f, 5, false); // CRT screen
    addBox(x + 0.08f, 1.65f, screenZ, 0.69f, 0.22f, 0.05f, 1, false); // Neon marquee
}

void WorldMap::addBathroomStall(float x, float z, float w, float d, bool doorEast) {
    addBox(x, 0.f, z, w, 2.2f, 0.08f, 3, true);
    addBox(x, 0.f, z + d, w, 2.2f, 0.08f, 3, true);
    if (doorEast) {
        addBox(x, 0.f, z, 0.08f, 2.2f, d, 3, true);
    } else {
        addBox(x + w, 0.f, z, 0.08f, 2.2f, d, 3, true);
    }
    // Toilet bowl + tank
    addBox(x + w * 0.35f, 0.f, z + d * 0.32f, 0.46f, 0.44f, 0.54f, 4, true);
    addBox(x + w * 0.35f, 0.44f, z + d * 0.20f, 0.46f, 0.42f, 0.20f, 4, false);
}

void WorldMap::buildFNAF1Pizzeria() {
    boxes_.clear();
    doors_.clear();
    fuses_.clear();
    curtainOpenAnim_ = 0.f;

    // ---------------------------------------------------------
    // 1. SHOW STAGE (x: 11.5..20.5, z: 0.4..3.5)
    // ---------------------------------------------------------
    addWallSegment(11.2f, 0.1f, 20.8f, 0.4f, 1);
    addWallSegment(11.2f, 0.4f, 11.5f, 3.5f, 1);
    addWallSegment(20.5f, 0.4f, 20.8f, 3.5f, 1);
    addBox(11.5f, 0.f, 0.4f, 9.0f, 0.48f, 3.1f, 2, true);
    addBox(11.5f, 0.48f, 0.4f, 0.75f, 3.60f, 2.8f, 1, true);
    addBox(19.75f, 0.48f, 0.4f, 0.75f, 3.60f, 2.8f, 1, true);
    addBox(15.95f, 0.48f, 3.0f, 0.10f, 1.45f, 0.10f, 3, false);

    // ---------------------------------------------------------
    // 2. DINING AREA (x: 6.0..26.0, z: 3.5..16.5)
    // ---------------------------------------------------------
    addWallSegment(5.7f, 3.2f, 11.5f, 3.5f, 0);
    addWallSegment(20.5f, 3.2f, 26.3f, 3.5f, 0);
    // West Dining Wall: doors to Backstage (z=5.5..7.7), Pirate Cove (z=11.8..14.0)
    addWallSegment(5.7f, 3.5f, 6.0f, 5.5f, 0);
    addWallSegment(5.7f, 7.7f, 6.0f, 11.8f, 0);
    addWallSegment(5.7f, 14.0f, 6.0f, 16.5f, 0);
    // East Dining Wall: doors to Arcade (z=4.2..6.5) & Restrooms (z=11.5..13.8)
    addWallSegment(26.0f, 3.5f, 26.3f, 4.2f, 0);
    addWallSegment(26.0f, 6.5f, 26.3f, 11.5f, 0);
    addWallSegment(26.0f, 13.8f, 26.3f, 16.5f, 0);
    // South Dining Wall: doors to Playroom Corridor (x=6.0..8.3), West Hall (x=8.8..11.8), East Hall (x=18.2..21.2), Kitchen (x=23.4..25.6)
    addWallSegment(5.7f, 16.5f, 6.2f, 16.8f, 0);
    addWallSegment(8.3f, 16.5f, 8.8f, 16.8f, 0);
    addWallSegment(11.8f, 16.5f, 18.2f, 16.8f, 0);
    addWallSegment(21.2f, 16.5f, 23.4f, 16.8f, 0);
    addWallSegment(25.6f, 16.5f, 26.3f, 16.8f, 0);

    addDetailedTable(10.5f, 7.0f);
    addDetailedTable(16.0f, 7.0f);
    addDetailedTable(21.5f, 7.0f);
    addDetailedTable(10.5f, 11.5f);
    addDetailedTable(16.0f, 11.5f);
    addDetailedTable(21.5f, 11.5f);
    addWallPoster(6.0f, 9.8f, 1, 0, 1.35f, 1.1f, 1.4f, 5);
    addWallPoster(26.0f, 9.0f, -1, 0, 1.35f, 1.1f, 1.4f, 5);

    // ---------------------------------------------------------
    // 3. BACKSTAGE (x: 1.5..5.7, z: 3.5..9.5) — Withered Bonnie
    // ---------------------------------------------------------
    addWallSegment(1.2f, 3.2f, 5.7f, 3.5f, 0);
    addWallSegment(1.2f, 3.5f, 1.5f, 9.8f, 0);
    addWallSegment(1.5f, 9.5f, 5.7f, 9.8f, 0);
    addBox(1.7f, 0.f, 3.8f, 2.2f, 0.88f, 0.85f, 2, true);
    addBox(1.7f, 0.f, 7.8f, 0.75f, 2.3f, 1.3f, 3, true);
    addWallPoster(1.5f, 6.2f, 1, 0, 1.4f, 0.9f, 1.2f, 5);

    // ---------------------------------------------------------
    // 4. PIRATE COVE (x: 1.5..5.7, z: 10.4..15.8) — Foxy 4 Stages
    // ---------------------------------------------------------
    addWallSegment(1.2f, 10.1f, 5.7f, 10.4f, 1);
    addWallSegment(1.2f, 10.4f, 1.5f, 16.1f, 1);
    addWallSegment(1.5f, 15.8f, 5.7f, 16.1f, 1);
    addBox(1.7f, 0.f, 10.8f, 2.2f, 0.35f, 3.8f, 2, true);

    // ---------------------------------------------------------
    // 5. CHILDREN'S PLAYROOM (x: 0.5..6.0, z: 16.8..24.8) — CAM 9
    // ---------------------------------------------------------
    addWallSegment(0.2f, 16.5f, 5.7f, 16.8f, 0);
    addWallSegment(0.2f, 16.8f, 0.5f, 25.1f, 0);
    addWallSegment(0.5f, 24.8f, 6.2f, 25.1f, 0);
    addWallSegment(5.9f, 16.8f, 6.2f, 19.0f, 0);
    addWallSegment(5.9f, 21.4f, 6.2f, 24.8f, 0);
    // Ball Pit + Play Slide + Kids Tables
    addBox(0.9f, 0.f, 17.5f, 3.0f, 0.55f, 2.6f, 1, true);
    addBox(1.1f, 0.35f, 17.7f, 2.6f, 0.25f, 2.2f, 4, false); // Ball pit fill
    addBox(1.0f, 0.f, 21.8f, 1.6f, 1.65f, 1.4f, 2, true);    // Play tower
    addDetailedTable(4.2f, 22.8f);
    addWallPoster(0.5f, 20.5f, 1, 0, 1.3f, 1.3f, 1.1f, 5);

    // ---------------------------------------------------------
    // 6. ARCADE ROOM (x: 26.3..36.5, z: 0.5..8.5) — CAM 8
    // ---------------------------------------------------------
    addWallSegment(26.3f, 0.2f, 36.8f, 0.5f, 0);
    addWallSegment(36.5f, 0.5f, 36.8f, 8.8f, 0);
    addWallSegment(26.3f, 8.5f, 36.5f, 8.8f, 0);
    // 6 Arcade Cabinets + Prize Counter
    addArcadeCabinet(28.0f, 0.7f, true);
    addArcadeCabinet(29.3f, 0.7f, true);
    addArcadeCabinet(30.6f, 0.7f, true);
    addArcadeCabinet(32.5f, 0.7f, true);
    addArcadeCabinet(33.8f, 0.7f, true);
    addArcadeCabinet(35.1f, 0.7f, true);
    addBox(30.0f, 0.f, 6.5f, 4.5f, 0.95f, 1.0f, 4, true); // Prize Counter
    addWallPoster(36.5f, 4.5f, -1, 0, 1.4f, 1.4f, 1.2f, 1);

    // ---------------------------------------------------------
    // 7. EXPANDED RESTROOMS (x: 26.3..36.5, z: 9.2..17.2) — CAM 7
    // ---------------------------------------------------------
    addWallSegment(26.3f, 8.9f, 36.8f, 9.2f, 0);
    addWallSegment(36.5f, 9.2f, 36.8f, 17.5f, 0);
    addWallSegment(26.3f, 17.2f, 32.2f, 17.5f, 0);
    addWallSegment(34.6f, 17.2f, 36.5f, 17.5f, 0); // Door south to Warehouse at x=32.2..34.6
    // Stalls along East wall & Washbasins + Mirrors along North wall
    addBathroomStall(33.8f, 9.6f, 2.4f, 1.8f, true);
    addBathroomStall(33.8f, 11.7f, 2.4f, 1.8f, true);
    addBathroomStall(33.8f, 13.8f, 2.4f, 1.8f, true);
    addBox(27.5f, 0.f, 9.25f, 4.2f, 0.85f, 0.65f, 3, true); // Washbasin counter
    addWallPoster(29.6f, 9.2f, 0, 1, 1.05f, 3.6f, 1.1f, 3); // Flush bathroom mirror!

    // ---------------------------------------------------------
    // 8. KITCHEN (x: 21.5..29.5, z: 16.8..24.0) — CAM 6 (Live 3D!)
    // ---------------------------------------------------------
    addWallSegment(21.2f, 16.8f, 21.5f, 24.3f, 0);
    addWallSegment(29.5f, 16.8f, 29.8f, 20.0f, 0);
    addWallSegment(29.5f, 22.3f, 29.8f, 24.3f, 0); // Door east to Warehouse at z=20.0..22.3
    addWallSegment(21.5f, 24.0f, 29.5f, 24.3f, 0);
    addBox(22.0f, 0.f, 21.8f, 5.2f, 0.95f, 0.95f, 3, true); // Steel kitchen counter
    addBox(22.0f, 0.f, 18.0f, 0.9f, 2.1f, 1.6f, 3, true);  // Kitchen fridge

    // ---------------------------------------------------------
    // 9. STORAGE WAREHOUSE (x: 29.8..40.5, z: 17.5..27.5) — CAM 10
    // ---------------------------------------------------------
    addWallSegment(29.8f, 17.2f, 32.2f, 17.5f, 0);
    addWallSegment(34.6f, 17.2f, 40.8f, 17.5f, 0);
    addWallSegment(40.5f, 17.5f, 40.8f, 27.8f, 0);
    addWallSegment(29.8f, 27.5f, 40.8f, 27.8f, 0);
    addWallSegment(29.5f, 24.3f, 29.8f, 27.5f, 0);
    // Heavy storage shelves, cardboard boxes, disassembled spare robot parts
    addBox(31.2f, 0.f, 24.8f, 3.8f, 2.4f, 0.9f, 3, true);
    addBox(36.2f, 0.f, 24.8f, 3.2f, 2.4f, 0.9f, 3, true);
    addBox(36.5f, 0.f, 19.5f, 1.2f, 0.9f, 1.2f, 2, true); // Crates
    addBox(37.9f, 0.f, 20.0f, 1.0f, 0.7f, 1.0f, 2, true);
    addBox(32.5f, 0.f, 21.0f, 1.6f, 0.45f, 0.9f, 3, true); // Abandoned endoskeleton frame

    // ---------------------------------------------------------
    // 10. WEST HALL (x: 8.8..11.8, z: 16.8..32.5) & SUPPLY CLOSET (CAM 3)
    // ---------------------------------------------------------
    addWallSegment(8.5f, 16.8f, 8.8f, 25.0f, 0);
    addWallSegment(8.5f, 27.3f, 8.8f, 32.8f, 0); // Door to Supply Closet at z=25.0..27.3
    addWallSegment(11.8f, 16.8f, 12.1f, 27.1f, 0);
    addWallSegment(11.8f, 29.5f, 12.1f, 32.8f, 0);
    addWallSegment(8.8f, 32.5f, 12.1f, 32.8f, 0);
    // Supply Closet (x: 4.5..8.5, z: 24.5..30.5)
    addWallSegment(4.2f, 24.2f, 8.5f, 24.5f, 0);
    addWallSegment(4.2f, 24.5f, 4.5f, 30.8f, 0);
    addWallSegment(4.5f, 30.5f, 8.5f, 30.8f, 0);
    addBox(4.7f, 0.f, 25.0f, 0.8f, 2.3f, 2.0f, 2, true);
    addWallPoster(11.8f, 23.0f, -1, 0, 1.4f, 1.0f, 1.3f, 5); // Flush West Hall poster

    // ---------------------------------------------------------
    // 11. EAST HALL (x: 18.2..21.2, z: 16.8..32.5) & PARTY / MAINTENANCE ROOM (CAM 11)
    // ---------------------------------------------------------
    addWallSegment(17.9f, 16.8f, 18.2f, 27.1f, 0);
    addWallSegment(17.9f, 29.5f, 18.2f, 32.8f, 0);
    addWallSegment(21.2f, 16.8f, 21.5f, 26.0f, 0);
    addWallSegment(21.2f, 28.4f, 21.5f, 32.8f, 0); // Door to Party/Maintenance at z=26.0..28.4
    addWallSegment(18.2f, 32.5f, 21.5f, 32.8f, 0);
    addWallPoster(21.2f, 22.0f, -1, 0, 1.4f, 1.0f, 1.3f, 5); // Flush East Hall Rules Poster!
    // Party & Maintenance Room (x: 21.5..29.5, z: 24.8..32.5)
    addWallSegment(21.5f, 24.5f, 29.8f, 24.8f, 0);
    addWallSegment(29.5f, 24.8f, 29.8f, 32.8f, 0);
    addWallSegment(21.5f, 32.5f, 29.5f, 32.8f, 0);
    addDetailedTable(25.5f, 28.8f);
    addBox(27.8f, 0.f, 25.2f, 1.2f, 2.2f, 1.6f, 3, true); // Electrical panel cabinet

    // ---------------------------------------------------------
    // 12. SECURITY OFFICE (x: 12.1..17.9, z: 25.0..31.5)
    // ---------------------------------------------------------
    addWallSegment(12.1f, 24.7f, 17.9f, 25.0f, 0);
    addWallSegment(12.1f, 31.5f, 17.9f, 31.8f, 0);
    addBox(13.6f, 0.f, 25.4f, 2.8f, 0.80f, 0.90f, 2, true); // Desk
    addBox(13.8f, 0.80f, 25.5f, 0.45f, 0.36f, 0.32f, 3, false);
    addBox(14.7f, 0.80f, 25.5f, 0.45f, 0.36f, 0.32f, 3, false);
    addBox(15.6f, 0.80f, 25.5f, 0.45f, 0.36f, 0.32f, 3, false);
    addBox(14.7f, 0.f, 27.0f, 0.52f, 0.52f, 0.52f, 3, true); // Chair
    addBox(16.8f, 0.f, 30.6f, 0.65f, 1.60f, 0.65f, 3, true); // Fuse Box
    addWallPoster(15.0f, 25.0f, 0, 1, 1.45f, 1.2f, 1.0f, 5); // Flush CELEBRATE poster

    // Left & Right Interactive Blast Doors
    doors_.push_back({11.95f, 28.30f, 2.40f, false, 0.f, "LEFT DOOR"});
    doors_.push_back({18.05f, 28.30f, 2.40f, false, 0.f, "RIGHT DOOR"});

    // 6 Spare Fuses distributed across the expanded pizzeria
    fuses_.push_back({4.2f, 5.6f, false, 0.f, "Backstage"});
    fuses_.push_back({4.6f, 20.2f, false, 0.f, "Playroom"});
    fuses_.push_back({6.6f, 27.5f, false, 0.f, "Supply Closet"});
    fuses_.push_back({25.2f, 19.6f, false, 0.f, "Kitchen"});
    fuses_.push_back({31.5f, 4.2f, false, 0.f, "Arcade Room"});
    fuses_.push_back({34.2f, 23.0f, false, 0.f, "Storage Warehouse"});

    buildNavGraph();
}

void WorldMap::buildNavGraph() {
    navNodes_.clear();
    // Waypoints at room centers & doorway thresholds (guarantees smooth wall-free navigation!)
    // 0: Show Stage / North Dining
    // 1: West Dining
    // 2: Center Dining
    // 3: East Dining
    // 4: Pirate Cove Inside
    // 5: Pirate Cove Doorway
    // 6: Playroom Doorway
    // 7: Playroom Center
    // 8: Arcade Doorway
    // 9: Arcade Center
    // 10: Restrooms Center
    // 11: Kitchen Doorway
    // 12: Kitchen Center
    // 13: Warehouse Center
    // 14: West Hall North
    // 15: West Hall South
    // 16: East Hall North
    // 17: East Hall South
    // 18: Party/Maintenance Center
    // 19: Security Office Center
    const std::vector<sf::Vector2f> pts = {
        {16.0f, 4.8f},  // 0
        {8.0f,  9.2f},  // 1
        {16.0f, 9.2f},  // 2
        {24.0f, 9.2f},  // 3
        {3.8f,  12.9f}, // 4
        {6.8f,  12.9f}, // 5
        {7.2f,  20.2f}, // 6
        {3.5f,  20.2f}, // 7
        {27.2f, 5.3f},  // 8
        {32.0f, 4.8f},  // 9
        {30.5f, 12.8f}, // 10
        {24.5f, 17.5f}, // 11
        {25.5f, 20.5f}, // 12
        {34.5f, 21.5f}, // 13
        {10.3f, 18.0f}, // 14
        {10.3f, 28.3f}, // 15
        {19.7f, 18.0f}, // 16
        {19.7f, 28.3f}, // 17
        {24.8f, 27.2f}, // 18
        {15.0f, 28.3f}  // 19
    };
    navNodes_.resize(pts.size());
    for (size_t i = 0; i < pts.size(); ++i) navNodes_[i].pos = pts[i];

    auto link = [&](int a, int b) {
        navNodes_[a].neighbors.push_back(b);
        navNodes_[b].neighbors.push_back(a);
    };
    link(0, 1); link(0, 2); link(0, 3);
    link(1, 2); link(2, 3);
    link(1, 5); link(5, 4);
    link(1, 14); link(1, 6); link(6, 7);
    link(3, 8); link(8, 9);
    link(3, 10); link(10, 13);
    link(3, 11); link(11, 12); link(12, 13);
    link(2, 14); link(2, 16);
    link(14, 15); link(15, 19);
    link(16, 17); link(17, 19);
    link(17, 18);
}

int WorldMap::nearestNavNode(sf::Vector2f pos) const {
    int best = 0;
    float bestD = std::numeric_limits<float>::max();
    for (size_t i = 0; i < navNodes_.size(); ++i) {
        float dx = navNodes_[i].pos.x - pos.x;
        float dy = navNodes_[i].pos.y - pos.y;
        float d = dx * dx + dy * dy;
        if (d < bestD) {
            bestD = d;
            best = static_cast<int>(i);
        }
    }
    return best;
}

sf::Vector2f WorldMap::nextNavTarget(sf::Vector2f from, sf::Vector2f goal) const {
    if (navNodes_.empty()) return goal;
    if (hasLineOfSight(from.x, from.y, goal.x, goal.y)) return goal;

    int start = nearestNavNode(from);
    int end = nearestNavNode(goal);
    if (start == end) return navNodes_[end].pos;

    size_t n = navNodes_.size();
    std::vector<float> gScore(n, std::numeric_limits<float>::max());
    std::vector<int> parent(n, -1);
    using P = std::pair<float, int>;
    std::priority_queue<P, std::vector<P>, std::greater<P>> pq;

    auto heur = [&](int idx) {
        float dx = navNodes_[idx].pos.x - navNodes_[end].pos.x;
        float dy = navNodes_[idx].pos.y - navNodes_[end].pos.y;
        return std::sqrt(dx * dx + dy * dy);
    };

    gScore[start] = 0.f;
    pq.push({heur(start), start});

    while (!pq.empty()) {
        auto [f, u] = pq.top();
        pq.pop();
        if (u == end) break;
        if (f > gScore[u] + heur(u) + 0.5f) continue;

        for (int v : navNodes_[u].neighbors) {
            float dx = navNodes_[v].pos.x - navNodes_[u].pos.x;
            float dy = navNodes_[v].pos.y - navNodes_[u].pos.y;
            float ng = gScore[u] + std::sqrt(dx * dx + dy * dy);
            if (ng < gScore[v]) {
                gScore[v] = ng;
                parent[v] = u;
                pq.push({ng + heur(v), v});
            }
        }
    }

    int cur = end;
    while (cur != -1 && parent[cur] != start && parent[cur] != -1) {
        cur = parent[cur];
    }
    return (cur != -1) ? navNodes_[cur].pos : navNodes_[start].pos;
}

void WorldMap::resolveCollision(float& x, float& z, float radius) const {
    auto pushOut = [&](float rx0, float rx1, float rz0, float rz1) {
        float cx = std::clamp(x, rx0, rx1);
        float cz = std::clamp(z, rz0, rz1);
        float dx = x - cx, dz = z - cz;
        float d2 = dx * dx + dz * dz;
        if (d2 < radius * radius) {
            if (d2 > 1e-6f) {
                float d = std::sqrt(d2);
                x += (dx / d) * (radius - d);
                z += (dz / d) * (radius - d);
            } else {
                float dl = std::abs(x - rx0), dr = std::abs(rx1 - x);
                float dt = std::abs(z - rz0), db = std::abs(rz1 - z);
                float m = std::min({dl, dr, dt, db});
                if (m == dl) x = rx0 - radius;
                else if (m == dr) x = rx1 + radius;
                else if (m == dt) z = rz0 - radius;
                else z = rz1 + radius;
            }
        }
    };

    for (const auto& b : boxes_) {
        if (!b.solid || b.y > 1.75f) continue;
        pushOut(b.x, b.x + b.sx, b.z, b.z + b.sz);
    }
    for (const auto& d : doors_) {
        if (d.anim > 0.35f) {
            pushOut(d.x - 0.22f, d.x + 0.22f, d.z - d.width * 0.5f, d.z + d.width * 0.5f);
        }
    }
}

bool WorldMap::hasLineOfSight(float x1, float z1, float x2, float z2) const {
    float dx = x2 - x1, dz = z2 - z1;
    float dist = std::sqrt(dx * dx + dz * dz);
    int steps = std::max(1, static_cast<int>(dist / 0.35f));
    for (int i = 1; i < steps; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(steps);
        float px = x1 + dx * t, pz = z1 + dz * t;
        for (const auto& b : boxes_) {
            if (!b.solid || b.sy < 1.8f) continue;
            if (px >= b.x && px <= b.x + b.sx && pz >= b.z && pz <= b.z + b.sz) return false;
        }
        for (const auto& d : doors_) {
            if (d.anim > 0.4f && px >= d.x - 0.24f && px <= d.x + 0.24f &&
                pz >= d.z - d.width * 0.5f && pz <= d.z + d.width * 0.5f) return false;
        }
    }
    return true;
}

void WorldMap::update(float dt, int foxyStage) {
    for (auto& d : doors_) {
        float target = d.closed ? 1.f : 0.f;
        if (d.anim < target) d.anim = std::min(target, d.anim + 4.8f * dt);
        else if (d.anim > target) d.anim = std::max(target, d.anim - 4.8f * dt);
    }
    for (auto& f : fuses_) {
        if (f.collected) {
            f.respawnTimer -= dt;
            if (f.respawnTimer <= 0.f) f.collected = false;
        }
    }
    float targetCurtain = (foxyStage <= 1) ? 0.0f : (foxyStage == 2 ? 0.28f : 0.88f);
    curtainOpenAnim_ += (targetCurtain - curtainOpenAnim_) * std::min(1.f, dt * 3.5f);
}

void WorldMap::drawTexturedBox(float x, float y, float z, float sx, float sy, float sz, const sf::Texture& tex) const {
    sf::Texture::bind(&tex);
    const float kStep = 0.62f;
    int nx = std::max(1, static_cast<int>(std::ceil(sx / kStep)));
    int ny = std::max(1, static_cast<int>(std::ceil(sy / kStep)));
    int nz = std::max(1, static_cast<int>(std::ceil(sz / kStep)));

    float dx = sx / static_cast<float>(nx);
    float dy = sy / static_cast<float>(ny);
    float dz = sz / static_cast<float>(nz);
    float x1 = x + sx, y1 = y + sy, z1 = z + sz;

    glBegin(GL_QUADS);
    glNormal3f(0.f, 0.f, 1.f);
    for (int iy = 0; iy < ny; ++iy) {
        float cy0 = y + iy * dy, cy1 = cy0 + dy;
        float v0 = 1.f - static_cast<float>(iy) / ny, v1 = 1.f - static_cast<float>(iy + 1) / ny;
        for (int ix = 0; ix < nx; ++ix) {
            float cx0 = x + ix * dx, cx1 = cx0 + dx;
            float u0 = static_cast<float>(ix) / nx, u1 = static_cast<float>(ix + 1) / nx;
            glTexCoord2f(u0, v0); glVertex3f(cx0, cy0, z1);
            glTexCoord2f(u1, v0); glVertex3f(cx1, cy0, z1);
            glTexCoord2f(u1, v1); glVertex3f(cx1, cy1, z1);
            glTexCoord2f(u0, v1); glVertex3f(cx0, cy1, z1);
        }
    }
    glNormal3f(0.f, 0.f, -1.f);
    for (int iy = 0; iy < ny; ++iy) {
        float cy0 = y + iy * dy, cy1 = cy0 + dy;
        float v0 = 1.f - static_cast<float>(iy) / ny, v1 = 1.f - static_cast<float>(iy + 1) / ny;
        for (int ix = 0; ix < nx; ++ix) {
            float cx0 = x + ix * dx, cx1 = cx0 + dx;
            float u0 = 1.f - static_cast<float>(ix + 1) / nx, u1 = 1.f - static_cast<float>(ix) / nx;
            glTexCoord2f(u0, v0); glVertex3f(cx1, cy0, z);
            glTexCoord2f(u1, v0); glVertex3f(cx0, cy0, z);
            glTexCoord2f(u1, v1); glVertex3f(cx0, cy1, z);
            glTexCoord2f(u0, v1); glVertex3f(cx1, cy1, z);
        }
    }
    glNormal3f(-1.f, 0.f, 0.f);
    for (int iy = 0; iy < ny; ++iy) {
        float cy0 = y + iy * dy, cy1 = cy0 + dy;
        float v0 = 1.f - static_cast<float>(iy) / ny, v1 = 1.f - static_cast<float>(iy + 1) / ny;
        for (int iz = 0; iz < nz; ++iz) {
            float cz0 = z + iz * dz, cz1 = cz0 + dz;
            float u0 = static_cast<float>(iz) / nz, u1 = static_cast<float>(iz + 1) / nz;
            glTexCoord2f(u0, v0); glVertex3f(x, cy0, cz0);
            glTexCoord2f(u1, v0); glVertex3f(x, cy0, cz1);
            glTexCoord2f(u1, v1); glVertex3f(x, cy1, cz1);
            glTexCoord2f(u0, v1); glVertex3f(x, cy1, cz0);
        }
    }
    glNormal3f(1.f, 0.f, 0.f);
    for (int iy = 0; iy < ny; ++iy) {
        float cy0 = y + iy * dy, cy1 = cy0 + dy;
        float v0 = 1.f - static_cast<float>(iy) / ny, v1 = 1.f - static_cast<float>(iy + 1) / ny;
        for (int iz = 0; iz < nz; ++iz) {
            float cz0 = z + iz * dz, cz1 = cz0 + dz;
            float u0 = static_cast<float>(iz + 1) / nz, u1 = static_cast<float>(iz) / nz;
            glTexCoord2f(u0, v0); glVertex3f(x1, cy0, cz1);
            glTexCoord2f(u1, v0); glVertex3f(x1, cy0, cz0);
            glTexCoord2f(u1, v1); glVertex3f(x1, cy1, cz0);
            glTexCoord2f(u0, v1); glVertex3f(x1, cy1, cz1);
        }
    }
    glNormal3f(0.f, 1.f, 0.f);
    for (int iz = 0; iz < nz; ++iz) {
        float cz0 = z + iz * dz, cz1 = cz0 + dz;
        for (int ix = 0; ix < nx; ++ix) {
            float cx0 = x + ix * dx, cx1 = cx0 + dx;
            glTexCoord2f(0.f, 1.f); glVertex3f(cx0, y1, cz1);
            glTexCoord2f(1.f, 1.f); glVertex3f(cx1, y1, cz1);
            glTexCoord2f(1.f, 0.f); glVertex3f(cx1, y1, cz0);
            glTexCoord2f(0.f, 0.f); glVertex3f(cx0, y1, cz0);
        }
    }
    glEnd();
}

void WorldMap::render3D(float timeSec, float musicBoxLevel, bool) const {
    glColor3f(1.f, 1.f, 1.f);

    const int maxX = 42;
    const int maxZ = 34;

    sf::Texture::bind(&texFloor_);
    glBegin(GL_QUADS);
    glNormal3f(0.f, 1.f, 0.f);
    for (int gz = 0; gz < maxZ * 2; ++gz) {
        for (int gx = 0; gx < maxX * 2; ++gx) {
            float x = gx * 0.5f, z = gz * 0.5f;
            float u0 = (gx % 2) * 0.5f, v0 = (gz % 2) * 0.5f;
            glTexCoord2f(u0, v0); glVertex3f(x, 0.f, z);
            glTexCoord2f(u0, v0 + 0.5f); glVertex3f(x, 0.f, z + 0.5f);
            glTexCoord2f(u0 + 0.5f, v0 + 0.5f); glVertex3f(x + 0.5f, 0.f, z + 0.5f);
            glTexCoord2f(u0 + 0.5f, v0); glVertex3f(x + 0.5f, 0.f, z);
        }
    }
    glEnd();

    sf::Texture::bind(&texCeiling_);
    glBegin(GL_QUADS);
    glNormal3f(0.f, -1.f, 0.f);
    for (int gz = 0; gz < maxZ; ++gz) {
        for (int gx = 0; gx < maxX; ++gx) {
            float x = static_cast<float>(gx), z = static_cast<float>(gz);
            glTexCoord2f(0.f, 0.f); glVertex3f(x, kCeilingH, z);
            glTexCoord2f(1.f, 0.f); glVertex3f(x + 1.f, kCeilingH, z);
            glTexCoord2f(1.f, 1.f); glVertex3f(x + 1.f, kCeilingH, z + 1.f);
            glTexCoord2f(0.f, 1.f); glVertex3f(x, kCeilingH, z + 1.f);
        }
    }
    glEnd();

    for (const auto& b : boxes_) {
        const sf::Texture& t = (b.texKind == 1) ? texCurtain_
                             : (b.texKind == 2) ? texStage_
                             : (b.texKind == 3) ? texDoor_
                             : (b.texKind == 4) ? texTablecloth_
                             : (b.texKind == 5) ? texPoster_
                                                : texWall_;
        drawTexturedBox(b.x, b.y, b.z, b.sx, b.sy, b.sz, t);
    }

    // Dynamic Pirate Cove Curtains (z=11.8..14.0 at x=5.82)
    {
        float halfSpan = 1.15f;
        float panelW = std::max(0.18f, halfSpan * (1.f - curtainOpenAnim_));
        drawTexturedBox(5.78f, 0.f, 11.75f, 0.14f, kDoorH, panelW, texCurtain_);
        drawTexturedBox(5.78f, 0.f, 14.05f - panelW, 0.14f, kDoorH, panelW, texCurtain_);
    }

    // Blast Doors + Illuminated Wall Buttons
    for (const auto& d : doors_) {
        if (d.anim > 0.01f) {
            float h = kDoorH * d.anim;
            drawTexturedBox(d.x - 0.14f, kDoorH - h, d.z - d.width * 0.5f, 0.28f, h, d.width, texDoor_);
        }
        glDisable(GL_TEXTURE_2D);
        float emitD[4] = {d.closed ? 0.95f : 0.10f, d.closed ? 0.10f : 0.95f, 0.12f, 1.f};
        glMaterialfv(GL_FRONT, GL_EMISSION, emitD);
        glColor3f(emitD[0], emitD[1], emitD[2]);
        float lx = (d.x < 15.f) ? (d.x + 0.34f) : (d.x - 0.44f);
        glBegin(GL_QUADS);
        glVertex3f(lx, 1.25f, d.z + d.width * 0.5f + 0.06f);
        glVertex3f(lx + 0.10f, 1.25f, d.z + d.width * 0.5f + 0.06f);
        glVertex3f(lx + 0.10f, 1.50f, d.z + d.width * 0.5f + 0.06f);
        glVertex3f(lx, 1.50f, d.z + d.width * 0.5f + 0.06f);
        glEnd();
        glEnable(GL_TEXTURE_2D);
    }

    glDisable(GL_TEXTURE_2D);
    sf::Vector2f mb = getMusicBoxPos();
    float mbCol[4] = {musicBoxLevel < 25.f ? 0.95f : 0.15f, musicBoxLevel < 25.f ? 0.15f : 0.75f, 0.9f, 1.f};
    glMaterialfv(GL_FRONT, GL_EMISSION, mbCol);
    glColor3f(mbCol[0], mbCol[1], mbCol[2]);
    glBegin(GL_QUADS);
    glVertex3f(mb.x - 0.15f, 0.88f, mb.y); glVertex3f(mb.x + 0.15f, 0.88f, mb.y);
    glVertex3f(mb.x + 0.15f, 1.08f, mb.y); glVertex3f(mb.x - 0.15f, 1.08f, mb.y);
    glEnd();

    sf::Vector2f fb = getFuseBoxPos();
    float fbCol[4] = {0.1f, 0.9f, 0.35f, 1.f};
    glMaterialfv(GL_FRONT, GL_EMISSION, fbCol);
    glColor3f(0.15f, 0.9f, 0.35f);
    glBegin(GL_QUADS);
    glVertex3f(fb.x - 0.25f, 1.15f, fb.y - 0.35f); glVertex3f(fb.x, 1.15f, fb.y - 0.35f);
    glVertex3f(fb.x, 1.38f, fb.y - 0.35f); glVertex3f(fb.x - 0.25f, 1.38f, fb.y - 0.35f);
    glEnd();

    float bob = std::sin(timeSec * 4.f) * 0.05f;
    float fCol[4] = {0.95f, 0.75f, 0.15f, 1.f};
    glMaterialfv(GL_FRONT, GL_EMISSION, fCol);
    glColor3f(1.f, 0.85f, 0.25f);
    for (const auto& f : fuses_) {
        if (f.collected) continue;
        float y = 0.65f + bob;
        glBegin(GL_QUADS);
        glVertex3f(f.x - 0.11f, y, f.z + 0.11f); glVertex3f(f.x + 0.11f, y, f.z + 0.11f);
        glVertex3f(f.x + 0.11f, y + 0.30f, f.z + 0.11f); glVertex3f(f.x - 0.11f, y + 0.30f, f.z + 0.11f);
        glEnd();
    }
    float zero[4] = {0.f, 0.f, 0.f, 1.f};
    glMaterialfv(GL_FRONT, GL_EMISSION, zero);
    glEnable(GL_TEXTURE_2D);
}

} // namespace fnn
