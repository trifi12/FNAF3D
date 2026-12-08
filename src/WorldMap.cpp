#include "WorldMap.h"

#ifdef _WIN32
#include <windows.h>
#endif
#include <GL/gl.h>

#include <algorithm>
#include <cmath>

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

void WorldMap::addDetailedTable(float cx, float cz) {
    const float tw = 2.4f, td = 1.2f;
    float x = cx - tw * 0.5f, z = cz - td * 0.5f;
    // Tablecloth top + 4 metal legs
    addBox(x, 0.72f, z, tw, 0.08f, td, 4, true);
    addBox(x + 0.1f, 0.f, z + 0.1f, 0.08f, 0.72f, 0.08f, 3, false);
    addBox(x + tw - 0.18f, 0.f, z + 0.1f, 0.08f, 0.72f, 0.08f, 3, false);
    addBox(x + 0.1f, 0.f, z + td - 0.18f, 0.08f, 0.72f, 0.08f, 3, false);
    addBox(x + tw - 0.18f, 0.f, z + td - 0.18f, 0.08f, 0.72f, 0.08f, 3, false);
    // Party plates & hats
    addBox(x + 0.45f, 0.80f, z + 0.25f, 0.24f, 0.03f, 0.24f, 5, false);
    addBox(x + 1.65f, 0.80f, z + 0.65f, 0.24f, 0.03f, 0.24f, 5, false);
    addBox(x + 1.10f, 0.80f, z + 0.45f, 0.18f, 0.24f, 0.18f, 1, false);
    // 4 Detailed 3D Chairs (legs, seat, backrest)
    for (float ox : {0.4f, 1.55f}) {
        for (int side : {-1, 1}) {
            float czPos = (side < 0) ? (z - 0.48f) : (z + td + 0.08f);
            addBox(x + ox, 0.42f, czPos, 0.44f, 0.06f, 0.40f, 2, true);
            addBox(x + ox + 0.02f, 0.f, czPos + 0.02f, 0.06f, 0.42f, 0.06f, 3, false);
            addBox(x + ox + 0.36f, 0.f, czPos + 0.32f, 0.06f, 0.42f, 0.06f, 3, false);
            float bz = (side < 0) ? czPos : (czPos + 0.34f);
            addBox(x + ox, 0.48f, bz, 0.44f, 0.46f, 0.06f, 2, false);
        }
    }
}

void WorldMap::buildFNAF1Pizzeria() {
    boxes_.clear();
    doors_.clear();
    fuses_.clear();

    const float T = 0.30f; // Standard 30cm wall thickness

    // 1. SHOW STAGE (7.16m x 2.29m: x=9.42..16.58, z=0.50..2.79)
    addWallSegment(9.12f, 0.20f, 16.88f, 0.50f, 1);
    addWallSegment(9.12f, 0.50f, 9.42f, 2.79f, 1);
    addWallSegment(16.58f, 0.50f, 16.88f, 2.79f, 1);
    addBox(9.42f, 0.f, 0.50f, 7.16f, 0.45f, 2.29f, 2, true); // Stage platform
    addBox(9.42f, 0.45f, 0.50f, 0.65f, 2.95f, 2.1f, 1, true); // Left draped curtain
    addBox(15.93f, 0.45f, 0.50f, 0.65f, 2.95f, 2.1f, 1, true); // Right draped curtain
    addBox(12.95f, 0.45f, 2.35f, 0.10f, 1.35f, 0.10f, 3, false); // Microphone stand

    // 2. DINING AREA (16.29m x 9.60m: x=4.85..21.14, z=2.79..12.39)
    // North walls flanking Show Stage
    addWallSegment(4.55f, 2.49f, 9.42f, 2.79f, 0);
    addWallSegment(16.58f, 2.49f, 21.44f, 2.79f, 0);
    // West wall with doorways to Backstage (z=4.35..6.15) & Pirate Cove (z=9.20..11.00)
    addWallSegment(4.55f, 2.79f, 4.85f, 4.35f, 0);
    addWallSegment(4.55f, 6.15f, 4.85f, 9.20f, 0);
    addWallSegment(4.55f, 11.00f, 4.85f, 12.39f, 0);
    // East wall with doorway to Bathroom Hallway (z=6.50..8.30)
    addWallSegment(21.14f, 2.79f, 21.44f, 6.50f, 0);
    addWallSegment(21.14f, 8.30f, 21.44f, 12.39f, 0);
    // South wall with openings to West Hall (7.40..9.60), East Hall (14.00..16.20), Kitchen (18.40..20.20)
    addWallSegment(4.55f, 12.39f, 7.40f, 12.69f, 0);
    addWallSegment(9.60f, 12.39f, 14.00f, 12.69f, 0);
    addWallSegment(16.20f, 12.39f, 18.40f, 12.69f, 0);
    addWallSegment(20.20f, 12.39f, 21.44f, 12.69f, 0);

    // 6 Detailed Dining Tables with Chairs
    addDetailedTable(9.2f, 5.8f);
    addDetailedTable(13.0f, 5.8f);
    addDetailedTable(16.8f, 5.8f);
    addDetailedTable(9.2f, 9.4f);
    addDetailedTable(13.0f, 9.4f);
    addDetailedTable(16.8f, 9.4f);

    // 3. BACKSTAGE (2.57m x 4.71m: x=1.98..4.55, z=2.79..7.50) - Withered Bonnie starts here!
    addWallSegment(1.68f, 2.49f, 4.55f, 2.79f, 0);
    addWallSegment(1.68f, 2.79f, 1.98f, 7.80f, 0);
    addWallSegment(1.98f, 7.50f, 4.55f, 7.80f, 0);
    addBox(2.05f, 0.f, 3.0f, 1.8f, 0.88f, 0.75f, 2, true); // Repair workbench
    addBox(2.05f, 0.f, 6.2f, 0.65f, 2.0f, 1.1f, 3, true); // Spare parts shelf

    // 4. PIRATE COVE (2.54m x 3.23m: x=2.01..4.55, z=8.40..11.63)
    addWallSegment(1.71f, 8.10f, 4.55f, 8.40f, 1);
    addWallSegment(1.71f, 8.40f, 2.01f, 11.93f, 1);
    addWallSegment(2.01f, 11.63f, 4.55f, 11.93f, 1);
    addBox(2.05f, 0.f, 8.6f, 1.8f, 0.35f, 2.8f, 2, true); // Pirate Cove Stage

    // 5. RESTROOMS (Hallway 1.91m x 7.94m: x=21.44..23.35, z=3.50..11.44; Stalls 1.88m x 1.88m)
    addWallSegment(21.44f, 3.20f, 23.65f, 3.50f, 0);
    addWallSegment(21.44f, 11.44f, 23.65f, 11.74f, 0);
    addWallSegment(23.35f, 3.50f, 23.65f, 4.40f, 0);
    addWallSegment(23.35f, 5.90f, 23.65f, 8.40f, 0);
    addWallSegment(23.35f, 9.90f, 23.65f, 11.44f, 0);
    // Restroom 1 & 2 (1.88m x 1.88m)
    addWallSegment(23.65f, 4.00f, 25.83f, 4.30f, 0);
    addWallSegment(25.53f, 4.30f, 25.83f, 6.18f, 0);
    addWallSegment(23.65f, 6.18f, 25.83f, 6.48f, 0);
    addWallSegment(23.65f, 8.00f, 25.83f, 8.30f, 0);
    addWallSegment(25.53f, 8.30f, 25.83f, 10.18f, 0);
    addWallSegment(23.65f, 10.18f, 25.83f, 10.48f, 0);

    // 6. KITCHEN (5.52m x 4.61m: x=16.60..22.12, z=12.69..17.30) - Chica sleeps here!
    addWallSegment(16.30f, 12.69f, 16.60f, 17.60f, 0);
    addWallSegment(22.12f, 12.69f, 22.42f, 17.60f, 0);
    addWallSegment(16.60f, 17.30f, 22.12f, 17.60f, 0);
    addBox(16.7f, 0.f, 15.8f, 3.5f, 0.92f, 0.85f, 3, true); // Steel kitchen counter

    // 7. WEST HALL (x=7.40..9.60, z=12.69..22.80) & SUPPLY CLOSET (2.51m x 4.71m: x=4.59..7.10, z=15.20..19.91)
    addWallSegment(7.10f, 12.69f, 7.40f, 16.60f, 0);
    addWallSegment(7.10f, 18.40f, 7.40f, 23.10f, 0);
    addWallSegment(9.60f, 12.69f, 9.90f, 19.90f, 0);
    addWallSegment(9.60f, 21.70f, 9.90f, 23.10f, 0);
    addWallSegment(7.40f, 22.80f, 9.90f, 23.10f, 0);
    // Supply Closet
    addWallSegment(4.29f, 14.90f, 7.10f, 15.20f, 0);
    addWallSegment(4.29f, 15.20f, 4.59f, 20.21f, 0);
    addWallSegment(4.59f, 19.91f, 7.10f, 20.21f, 0);
    addBox(4.7f, 0.f, 15.4f, 0.65f, 2.0f, 1.4f, 2, true);

    // 8. EAST HALL (x=14.00..16.20, z=12.69..22.80)
    addWallSegment(13.70f, 12.69f, 14.00f, 19.90f, 0);
    addWallSegment(13.70f, 21.70f, 14.00f, 23.10f, 0);
    addWallSegment(16.20f, 12.69f, 16.50f, 23.10f, 0);
    addWallSegment(13.70f, 22.80f, 16.50f, 23.10f, 0);
    addBox(15.4f, 1.2f, 19.0f, 0.1f, 1.0f, 0.7f, 5, false); // East Hall Rules Poster

    // 9. SECURITY OFFICE (2.73m x 4.08m: x=10.43..13.16, z=18.72..22.80)
    addWallSegment(9.90f, 18.42f, 13.70f, 18.72f, 0);
    addWallSegment(9.90f, 22.80f, 13.70f, 23.10f, 0);
    addWallSegment(9.90f, 18.72f, 10.43f, 19.90f, 0);
    addWallSegment(9.90f, 21.70f, 10.43f, 22.80f, 0);
    addWallSegment(13.16f, 18.72f, 13.70f, 19.90f, 0);
    addWallSegment(13.16f, 21.70f, 13.70f, 22.80f, 0);

    // Office Desk, 3 Monitors, Chair, Music Box, Fuse Box
    addBox(10.85f, 0.f, 18.85f, 1.90f, 0.78f, 0.75f, 2, true); // Security Desk
    addBox(11.00f, 0.78f, 18.92f, 0.42f, 0.36f, 0.32f, 3, false);
    addBox(11.58f, 0.78f, 18.92f, 0.42f, 0.36f, 0.32f, 3, false);
    addBox(12.16f, 0.78f, 18.92f, 0.42f, 0.36f, 0.32f, 3, false);
    addBox(11.55f, 0.f, 19.95f, 0.50f, 0.52f, 0.50f, 3, true); // Office Chair
    addBox(12.60f, 0.f, 22.10f, 0.50f, 1.50f, 0.50f, 3, true); // Office Fuse Box

    // Left & Right Interactive Blast Doors (1.80m wide, 2.85m high)
    doors_.push_back({10.16f, 20.80f, 1.80f, false, 0.f, "Left"});
    doors_.push_back({13.43f, 20.80f, 1.80f, false, 0.f, "Right"});

    // 5 Spare Fuses distributed across the Pizzeria
    fuses_.push_back({3.2f, 3.6f, false, 0.f, "Backstage"});
    fuses_.push_back({3.2f, 10.2f, false, 0.f, "Pirate Cove"});
    fuses_.push_back({5.5f, 17.5f, false, 0.f, "Supply Closet"});
    fuses_.push_back({19.2f, 14.5f, false, 0.f, "Kitchen"});
    fuses_.push_back({22.4f, 7.5f, false, 0.f, "Restrooms"});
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
            pushOut(d.x - 0.18f, d.x + 0.18f, d.z - d.width * 0.5f, d.z + d.width * 0.5f);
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
            if (!b.solid || b.sy < 1.8f) continue; // Only full walls block LOS
            if (px >= b.x && px <= b.x + b.sx && pz >= b.z && pz <= b.z + b.sz) return false;
        }
        for (const auto& d : doors_) {
            if (d.anim > 0.4f && px >= d.x - 0.2f && px <= d.x + 0.2f &&
                pz >= d.z - d.width * 0.5f && pz <= d.z + d.width * 0.5f) return false;
        }
    }
    return true;
}

void WorldMap::update(float dt) {
    for (auto& d : doors_) {
        float target = d.closed ? 1.f : 0.f;
        if (d.anim < target) d.anim = std::min(target, d.anim + 4.5f * dt);
        else if (d.anim > target) d.anim = std::max(target, d.anim - 4.5f * dt);
    }
    for (auto& f : fuses_) {
        if (f.collected) {
            f.respawnTimer -= dt;
            if (f.respawnTimer <= 0.f) f.collected = false;
        }
    }
}

void WorldMap::drawTexturedBox(float x, float y, float z, float sx, float sy, float sz, const sf::Texture& tex) const {
    sf::Texture::bind(&tex);
    float x1 = x + sx, y1 = y + sy, z1 = z + sz;
    glBegin(GL_QUADS);
    glNormal3f(0.f, 0.f, 1.f);
    glTexCoord2f(0.f, 1.f); glVertex3f(x, y, z1); glTexCoord2f(1.f, 1.f); glVertex3f(x1, y, z1);
    glTexCoord2f(1.f, 0.f); glVertex3f(x1, y1, z1); glTexCoord2f(0.f, 0.f); glVertex3f(x, y1, z1);
    glNormal3f(0.f, 0.f, -1.f);
    glTexCoord2f(0.f, 1.f); glVertex3f(x1, y, z); glTexCoord2f(1.f, 1.f); glVertex3f(x, y, z);
    glTexCoord2f(1.f, 0.f); glVertex3f(x, y1, z); glTexCoord2f(0.f, 0.f); glVertex3f(x1, y1, z);
    glNormal3f(-1.f, 0.f, 0.f);
    glTexCoord2f(0.f, 1.f); glVertex3f(x, y, z); glTexCoord2f(1.f, 1.f); glVertex3f(x, y, z1);
    glTexCoord2f(1.f, 0.f); glVertex3f(x, y1, z1); glTexCoord2f(0.f, 0.f); glVertex3f(x, y1, z);
    glNormal3f(1.f, 0.f, 0.f);
    glTexCoord2f(0.f, 1.f); glVertex3f(x1, y, z1); glTexCoord2f(1.f, 1.f); glVertex3f(x1, y, z);
    glTexCoord2f(1.f, 0.f); glVertex3f(x1, y1, z); glTexCoord2f(0.f, 0.f); glVertex3f(x1, y1, z1);
    glNormal3f(0.f, 1.f, 0.f);
    glTexCoord2f(0.f, 1.f); glVertex3f(x, y1, z1); glTexCoord2f(1.f, 1.f); glVertex3f(x1, y1, z1);
    glTexCoord2f(1.f, 0.f); glVertex3f(x1, y1, z); glTexCoord2f(0.f, 0.f); glVertex3f(x, y1, z);
    glEnd();
}

void WorldMap::render3D(float timeSec, float musicBoxLevel, bool) const {
    glColor3f(1.f, 1.f, 1.f);

    // Checkered floor (0..27m x 0..25m)
    sf::Texture::bind(&texFloor_);
    glBegin(GL_QUADS);
    glNormal3f(0.f, 1.f, 0.f);
    for (int gz = 0; gz < 25; ++gz) {
        for (int gx = 0; gx < 27; ++gx) {
            float x = static_cast<float>(gx), z = static_cast<float>(gz);
            glTexCoord2f(0.f, 0.f); glVertex3f(x, 0.f, z);
            glTexCoord2f(0.f, 1.f); glVertex3f(x, 0.f, z + 1.f);
            glTexCoord2f(1.f, 1.f); glVertex3f(x + 1.f, 0.f, z + 1.f);
            glTexCoord2f(1.f, 0.f); glVertex3f(x + 1.f, 0.f, z);
        }
    }
    glEnd();

    // Ceiling
    sf::Texture::bind(&texCeiling_);
    glBegin(GL_QUADS);
    glNormal3f(0.f, -1.f, 0.f);
    glTexCoord2f(0.f, 0.f); glVertex3f(0.f, kCeilingH, 0.f);
    glTexCoord2f(14.f, 0.f); glVertex3f(27.f, kCeilingH, 0.f);
    glTexCoord2f(14.f, 14.f); glVertex3f(27.f, kCeilingH, 25.f);
    glTexCoord2f(0.f, 14.f); glVertex3f(0.f, kCeilingH, 25.f);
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

    // Blast Doors + Switch LEDs
    for (const auto& d : doors_) {
        if (d.anim > 0.01f) {
            float h = 2.85f * d.anim;
            drawTexturedBox(d.x - 0.12f, 2.85f - h, d.z - d.width * 0.5f, 0.24f, h, d.width, texDoor_);
        }
        glDisable(GL_TEXTURE_2D);
        float emitD[4] = {d.closed ? 0.9f : 0.1f, d.closed ? 0.1f : 0.9f, 0.1f, 1.f};
        glMaterialfv(GL_FRONT, GL_EMISSION, emitD);
        glColor3f(emitD[0], emitD[1], emitD[2]);
        float lx = (d.x < 12.f) ? (d.x + 0.28f) : (d.x - 0.34f);
        glBegin(GL_QUADS);
        glVertex3f(lx, 1.25f, d.z + d.width * 0.5f + 0.05f);
        glVertex3f(lx + 0.08f, 1.25f, d.z + d.width * 0.5f + 0.05f);
        glVertex3f(lx + 0.08f, 1.45f, d.z + d.width * 0.5f + 0.05f);
        glVertex3f(lx, 1.45f, d.z + d.width * 0.5f + 0.05f);
        glEnd();
        glEnable(GL_TEXTURE_2D);
    }

    // Music Box Indicator & Fuse Box Indicator + Fuses
    glDisable(GL_TEXTURE_2D);
    float mbCol[4] = {musicBoxLevel < 25.f ? 0.95f : 0.15f, musicBoxLevel < 25.f ? 0.15f : 0.75f, 0.9f, 1.f};
    glMaterialfv(GL_FRONT, GL_EMISSION, mbCol);
    glColor3f(mbCol[0], mbCol[1], mbCol[2]);
    glBegin(GL_QUADS);
    glVertex3f(10.65f, 0.85f, 19.35f); glVertex3f(10.95f, 0.85f, 19.35f);
    glVertex3f(10.95f, 1.05f, 19.35f); glVertex3f(10.65f, 1.05f, 19.35f);
    glEnd();

    float fbCol[4] = {0.1f, 0.9f, 0.35f, 1.f};
    glMaterialfv(GL_FRONT, GL_EMISSION, fbCol);
    glColor3f(0.15f, 0.9f, 0.35f);
    glBegin(GL_QUADS);
    glVertex3f(12.70f, 1.15f, 22.08f); glVertex3f(12.95f, 1.15f, 22.08f);
    glVertex3f(12.95f, 1.35f, 22.08f); glVertex3f(12.70f, 1.35f, 22.08f);
    glEnd();

    float bob = std::sin(timeSec * 4.f) * 0.05f;
    float fCol[4] = {0.95f, 0.75f, 0.15f, 1.f};
    glMaterialfv(GL_FRONT, GL_EMISSION, fCol);
    glColor3f(1.f, 0.85f, 0.25f);
    for (const auto& f : fuses_) {
        if (f.collected) continue;
        float y = 0.65f + bob;
        glBegin(GL_QUADS);
        glVertex3f(f.x - 0.10f, y, f.z + 0.10f); glVertex3f(f.x + 0.10f, y, f.z + 0.10f);
        glVertex3f(f.x + 0.10f, y + 0.28f, f.z + 0.10f); glVertex3f(f.x - 0.10f, y + 0.28f, f.z + 0.10f);
        glEnd();
    }
    float zero[4] = {0.f, 0.f, 0.f, 1.f};
    glMaterialfv(GL_FRONT, GL_EMISSION, zero);
    glEnable(GL_TEXTURE_2D);
}

} // namespace fnn
