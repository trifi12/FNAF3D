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
    boxes_.push_back({x * kMapScale, y, z * kMapScale, sx * kMapScale, sy, sz * kMapScale, texKind, solid});
}

void WorldMap::addWallSegment(float x1, float z1, float x2, float z2, int texKind) {
    float minX = std::min(x1, x2), maxX = std::max(x1, x2);
    float minZ = std::min(z1, z2), maxZ = std::max(z1, z2);
    addBox(minX, 0.f, minZ, maxX - minX, kCeilingH, maxZ - minZ, texKind, true);
}

void WorldMap::addDetailedTable(float cx, float cz) {
    const float tw = 2.4f, td = 1.2f;
    float x = cx - tw * 0.5f, z = cz - td * 0.5f;
    addBox(x, 0.76f, z, tw, 0.09f, td, 4, true);
    addBox(x + 0.1f, 0.f, z + 0.1f, 0.08f, 0.76f, 0.08f, 3, false);
    addBox(x + tw - 0.18f, 0.f, z + 0.1f, 0.08f, 0.76f, 0.08f, 3, false);
    addBox(x + 0.1f, 0.f, z + td - 0.18f, 0.08f, 0.76f, 0.08f, 3, false);
    addBox(x + tw - 0.18f, 0.f, z + td - 0.18f, 0.08f, 0.76f, 0.08f, 3, false);
    addBox(x + 0.45f, 0.85f, z + 0.25f, 0.24f, 0.03f, 0.24f, 5, false);
    addBox(x + 1.65f, 0.85f, z + 0.65f, 0.24f, 0.03f, 0.24f, 5, false);
    addBox(x + 1.10f, 0.85f, z + 0.45f, 0.18f, 0.24f, 0.18f, 1, false);
    for (float ox : {0.4f, 1.55f}) {
        for (int side : {-1, 1}) {
            float czPos = (side < 0) ? (z - 0.48f) : (z + td + 0.08f);
            addBox(x + ox, 0.44f, czPos, 0.44f, 0.06f, 0.40f, 2, true);
            addBox(x + ox + 0.02f, 0.f, czPos + 0.02f, 0.06f, 0.44f, 0.06f, 3, false);
            addBox(x + ox + 0.36f, 0.f, czPos + 0.32f, 0.06f, 0.44f, 0.06f, 3, false);
            float bz = (side < 0) ? czPos : (czPos + 0.34f);
            addBox(x + ox, 0.50f, bz, 0.44f, 0.48f, 0.06f, 2, false);
        }
    }
}

void WorldMap::buildFNAF1Pizzeria() {
    boxes_.clear();
    doors_.clear();
    fuses_.clear();

    // 1. SHOW STAGE (expanded 1.24x)
    addWallSegment(9.12f, 0.20f, 16.88f, 0.50f, 1);
    addWallSegment(9.12f, 0.50f, 9.42f, 2.79f, 1);
    addWallSegment(16.58f, 0.50f, 16.88f, 2.79f, 1);
    addBox(9.42f, 0.f, 0.50f, 7.16f, 0.45f, 2.29f, 2, true);
    addBox(9.42f, 0.45f, 0.50f, 0.65f, 3.60f, 2.1f, 1, true);
    addBox(15.93f, 0.45f, 0.50f, 0.65f, 3.60f, 2.1f, 1, true);
    addBox(12.95f, 0.45f, 2.35f, 0.10f, 1.45f, 0.10f, 3, false);

    // 2. DINING AREA
    addWallSegment(4.55f, 2.49f, 9.42f, 2.79f, 0);
    addWallSegment(16.58f, 2.49f, 21.44f, 2.79f, 0);
    addWallSegment(4.55f, 2.79f, 4.85f, 4.35f, 0);
    addWallSegment(4.55f, 6.15f, 4.85f, 9.20f, 0);
    addWallSegment(4.55f, 11.00f, 4.85f, 12.39f, 0);
    addWallSegment(21.14f, 2.79f, 21.44f, 6.50f, 0);
    addWallSegment(21.14f, 8.30f, 21.44f, 12.39f, 0);
    addWallSegment(4.55f, 12.39f, 7.40f, 12.69f, 0);
    addWallSegment(9.60f, 12.39f, 14.00f, 12.69f, 0);
    addWallSegment(16.20f, 12.39f, 18.40f, 12.69f, 0);
    addWallSegment(20.20f, 12.39f, 21.44f, 12.69f, 0);

    addDetailedTable(9.2f, 5.8f);
    addDetailedTable(13.0f, 5.8f);
    addDetailedTable(16.8f, 5.8f);
    addDetailedTable(9.2f, 9.4f);
    addDetailedTable(13.0f, 9.4f);
    addDetailedTable(16.8f, 9.4f);

    // 3. BACKSTAGE (Withered Bonnie starts here)
    addWallSegment(1.68f, 2.49f, 4.55f, 2.79f, 0);
    addWallSegment(1.68f, 2.79f, 1.98f, 7.80f, 0);
    addWallSegment(1.98f, 7.50f, 4.55f, 7.80f, 0);
    addBox(2.05f, 0.f, 3.0f, 1.8f, 0.88f, 0.75f, 2, true);
    addBox(2.05f, 0.f, 6.2f, 0.65f, 2.2f, 1.1f, 3, true);

    // 4. PIRATE COVE
    addWallSegment(1.71f, 8.10f, 4.55f, 8.40f, 1);
    addWallSegment(1.71f, 8.40f, 2.01f, 11.93f, 1);
    addWallSegment(2.01f, 11.63f, 4.55f, 11.93f, 1);
    addBox(2.05f, 0.f, 8.6f, 1.8f, 0.35f, 2.8f, 2, true);

    // 5. RESTROOMS
    addWallSegment(21.44f, 3.20f, 23.65f, 3.50f, 0);
    addWallSegment(21.44f, 11.44f, 23.65f, 11.74f, 0);
    addWallSegment(23.35f, 3.50f, 23.65f, 4.40f, 0);
    addWallSegment(23.35f, 5.90f, 23.65f, 8.40f, 0);
    addWallSegment(23.35f, 9.90f, 23.65f, 11.44f, 0);
    addWallSegment(23.65f, 4.00f, 25.83f, 4.30f, 0);
    addWallSegment(25.53f, 4.30f, 25.83f, 6.18f, 0);
    addWallSegment(23.65f, 6.18f, 25.83f, 6.48f, 0);
    addWallSegment(23.65f, 8.00f, 25.83f, 8.30f, 0);
    addWallSegment(25.53f, 8.30f, 25.83f, 10.18f, 0);
    addWallSegment(23.65f, 10.18f, 25.83f, 10.48f, 0);

    // 6. KITCHEN (Chica sleeps here)
    addWallSegment(16.30f, 12.69f, 16.60f, 17.60f, 0);
    addWallSegment(22.12f, 12.69f, 22.42f, 17.60f, 0);
    addWallSegment(16.60f, 17.30f, 22.12f, 17.60f, 0);
    addBox(16.7f, 0.f, 15.8f, 3.5f, 0.92f, 0.85f, 3, true);

    // 7. WEST HALL & SUPPLY CLOSET
    addWallSegment(7.10f, 12.69f, 7.40f, 16.60f, 0);
    addWallSegment(7.10f, 18.40f, 7.40f, 23.10f, 0);
    addWallSegment(9.60f, 12.69f, 9.90f, 19.90f, 0);
    addWallSegment(9.60f, 21.70f, 9.90f, 23.10f, 0);
    addWallSegment(7.40f, 22.80f, 9.90f, 23.10f, 0);
    addWallSegment(4.29f, 14.90f, 7.10f, 15.20f, 0);
    addWallSegment(4.29f, 15.20f, 4.59f, 20.21f, 0);
    addWallSegment(4.59f, 19.91f, 7.10f, 20.21f, 0);
    addBox(4.7f, 0.f, 15.4f, 0.65f, 2.2f, 1.4f, 2, true);

    // 8. EAST HALL
    addWallSegment(13.70f, 12.69f, 14.00f, 19.90f, 0);
    addWallSegment(13.70f, 21.70f, 14.00f, 23.10f, 0);
    addWallSegment(16.20f, 12.69f, 16.50f, 23.10f, 0);
    addWallSegment(13.70f, 22.80f, 16.50f, 23.10f, 0);
    addBox(15.4f, 1.3f, 19.0f, 0.1f, 1.1f, 0.75f, 5, false);

    // 9. SECURITY OFFICE
    addWallSegment(9.90f, 18.42f, 13.70f, 18.72f, 0);
    addWallSegment(9.90f, 22.80f, 13.70f, 23.10f, 0);
    addWallSegment(9.90f, 18.72f, 10.43f, 19.90f, 0);
    addWallSegment(9.90f, 21.70f, 10.43f, 22.80f, 0);
    addWallSegment(13.16f, 18.72f, 13.70f, 19.90f, 0);
    addWallSegment(13.16f, 21.70f, 13.70f, 22.80f, 0);

    // Office Desk, 3 Monitors, Chair, Fuse Box
    addBox(10.85f, 0.f, 18.85f, 1.90f, 0.80f, 0.75f, 2, true);
    addBox(11.00f, 0.80f, 18.92f, 0.42f, 0.36f, 0.32f, 3, false);
    addBox(11.58f, 0.80f, 18.92f, 0.42f, 0.36f, 0.32f, 3, false);
    addBox(12.16f, 0.80f, 18.92f, 0.42f, 0.36f, 0.32f, 3, false);
    addBox(11.55f, 0.f, 19.95f, 0.50f, 0.52f, 0.50f, 3, true);
    addBox(12.60f, 0.f, 22.10f, 0.50f, 1.55f, 0.50f, 3, true);

    // Left & Right Interactive Blast Doors (scaled 1.24x -> 2.23m wide, 3.55m high)
    doors_.push_back({10.16f * kMapScale, 20.80f * kMapScale, 1.80f * kMapScale, false, 0.f, "LEFT DOOR"});
    doors_.push_back({13.43f * kMapScale, 20.80f * kMapScale, 1.80f * kMapScale, false, 0.f, "RIGHT DOOR"});

    // 5 Spare Fuses distributed across the Pizzeria
    fuses_.push_back({3.2f * kMapScale, 3.6f * kMapScale, false, 0.f, "Backstage"});
    fuses_.push_back({3.2f * kMapScale, 10.2f * kMapScale, false, 0.f, "Pirate Cove"});
    fuses_.push_back({5.5f * kMapScale, 17.5f * kMapScale, false, 0.f, "Supply Closet"});
    fuses_.push_back({19.2f * kMapScale, 14.5f * kMapScale, false, 0.f, "Kitchen"});
    fuses_.push_back({22.4f * kMapScale, 7.5f * kMapScale, false, 0.f, "Restrooms"});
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

void WorldMap::update(float dt) {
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
}

void WorldMap::drawTexturedBox(float x, float y, float z, float sx, float sy, float sz, const sf::Texture& tex) const {
    sf::Texture::bind(&tex);
    // Subdivide faces into ~0.58m tiles so OpenGL fixed-function spotlight (GL_LIGHT1) illuminates walls smoothly!
    const float kStep = 0.58f;
    int nx = std::max(1, static_cast<int>(std::ceil(sx / kStep)));
    int ny = std::max(1, static_cast<int>(std::ceil(sy / kStep)));
    int nz = std::max(1, static_cast<int>(std::ceil(sz / kStep)));

    float dx = sx / static_cast<float>(nx);
    float dy = sy / static_cast<float>(ny);
    float dz = sz / static_cast<float>(nz);
    float x1 = x + sx, y1 = y + sy, z1 = z + sz;

    glBegin(GL_QUADS);
    // +Z front face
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
    // -Z back face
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
    // -X left face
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
    // +X right face
    glNormal3f(1.f, 0.f, 0.f);
    for (int iy = 0; iy < ny; ++iy) {
        float cy0 = y + iy * dy, cy1 = cy0 + dy;
        float v0 = 1.f - static_cast<float>(iy) / ny, v1 = 1.f - static_cast<float>(iy + 1) / ny;
        for (int iz = 0; iz < nz; ++iz) {
            float cz0 = z + iz * dz, cz1 = cz0 + dz;
            float u0 = 1.f - static_cast<float>(iz + 1) / nz, u1 = 1.f - static_cast<float>(iz) / nz;
            glTexCoord2f(u0, v0); glVertex3f(x1, cy0, cz1);
            glTexCoord2f(u1, v0); glVertex3f(x1, cy0, cz0);
            glTexCoord2f(u1, v1); glVertex3f(x1, cy1, cz0);
            glTexCoord2f(u0, v1); glVertex3f(x1, cy1, cz1);
        }
    }
    // +Y top face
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

    const int maxX = 34;
    const int maxZ = 31;

    // Subdivided Checkered Floor (0.5m cells for crisp spotlight falloff)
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

    // Subdivided Ceiling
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
        float lx = (d.x < 12.f * kMapScale) ? (d.x + 0.34f) : (d.x - 0.44f);
        glBegin(GL_QUADS);
        glVertex3f(lx, 1.25f, d.z + d.width * 0.5f + 0.06f);
        glVertex3f(lx + 0.10f, 1.25f, d.z + d.width * 0.5f + 0.06f);
        glVertex3f(lx + 0.10f, 1.50f, d.z + d.width * 0.5f + 0.06f);
        glVertex3f(lx, 1.50f, d.z + d.width * 0.5f + 0.06f);
        glEnd();
        glEnable(GL_TEXTURE_2D);
    }

    // Music Box Indicator & Fuse Box Indicator + Fuses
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
