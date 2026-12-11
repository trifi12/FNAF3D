#include "WorldMap.h"

#include "GLESCompat.h" 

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
    ok &= texOfficePhoto_.loadFromFile(texDir + "/office_photo.jpg");
    texFloor_.setRepeated(true);
    texWall_.setRepeated(true);
    texCeiling_.setRepeated(true);
    texCurtain_.setRepeated(true);
    texStage_.setRepeated(true);
    texDoor_.setRepeated(true);
    texTablecloth_.setRepeated(true);
    for (sf::Texture* t : {&texFloor_, &texWall_, &texCeiling_, &texCurtain_, &texStage_, &texDoor_, &texTablecloth_, &texPoster_, &texOfficePhoto_}) {
        t->setSmooth(true);
        (void)t->generateMipmap();
    }
    return ok;
}

bool WorldMap::loadPropModels(const std::string& modelDir) {
    batteryModelLoaded_ = batteryModel_.loadFromFile(modelDir + "/battery.obj");
    return batteryModelLoaded_;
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
    const float tw = 2.30f, td = 1.25f;
    float x = cx - tw * 0.5f, z = cz - td * 0.5f;
    addBox(x, 0.76f, z, tw, 0.09f, td, 4, true);
    addBox(x + 0.1f, 0.f, z + 0.1f, 0.08f, 0.76f, 0.08f, 3, false);
    addBox(x + tw - 0.18f, 0.f, z + 0.1f, 0.08f, 0.76f, 0.08f, 3, false);
    addBox(x + 0.1f, 0.f, z + td - 0.18f, 0.08f, 0.76f, 0.08f, 3, false);
    addBox(x + tw - 0.18f, 0.f, z + td - 0.18f, 0.08f, 0.76f, 0.08f, 3, false);
    addBox(x + 0.38f, 0.85f, z + 0.25f, 0.24f, 0.03f, 0.24f, 5, false);
    addBox(x + 1.62f, 0.85f, z + 0.72f, 0.24f, 0.03f, 0.24f, 5, false);
    addBox(x + 1.06f, 0.85f, z + 0.48f, 0.18f, 0.24f, 0.18f, 1, false);
    for (float ox : {0.38f, 1.48f}) {
        for (int side : {-1, 1}) {
            float czPos = (side < 0) ? (z - 0.44f) : (z + td + 0.06f);
            addBox(x + ox, 0.44f, czPos, 0.42f, 0.06f, 0.38f, 2, true);
            addBox(x + ox + 0.02f, 0.f, czPos + 0.02f, 0.06f, 0.44f, 0.06f, 3, false);
            addBox(x + ox + 0.36f, 0.f, czPos + 0.02f, 0.06f, 0.44f, 0.06f, 3, false);
            addBox(x + ox + 0.02f, 0.f, czPos + 0.32f, 0.06f, 0.44f, 0.06f, 3, false);
            addBox(x + ox + 0.36f, 0.f, czPos + 0.32f, 0.06f, 0.44f, 0.06f, 3, false);
            float bz = (side < 0) ? czPos : (czPos + 0.34f);
            addBox(x + ox, 0.50f, bz, 0.44f, 0.48f, 0.06f, 2, false);
        }
    }
}

void WorldMap::addArcadeCabinet(float x, float z, bool faceSouth) {
    addBox(x, 0.f, z, 0.85f, 1.95f, 0.80f, 3, true);
    float screenZ = faceSouth ? (z + 0.78f) : (z - 0.03f);
    addBox(x + 0.12f, 1.05f, screenZ, 0.61f, 0.48f, 0.05f, 5, false);
    addBox(x + 0.08f, 1.65f, screenZ, 0.69f, 0.22f, 0.05f, 1, false);
}

void WorldMap::addBathroomStall(float x, float z, float w, float d, bool doorEast) {
    addBox(x, 0.f, z, w, 2.2f, 0.08f, 3, true);
    addBox(x, 0.f, z + d, w, 2.2f, 0.08f, 3, true);
    if (doorEast) {
        addBox(x, 0.f, z, 0.08f, 2.2f, d, 3, true);
    } else {
        addBox(x + w, 0.f, z, 0.08f, 2.2f, d, 3, true);
    }
    addBox(x + w * 0.35f, 0.f, z + d * 0.32f, 0.46f, 0.44f, 0.54f, 4, true);
    addBox(x + w * 0.35f, 0.44f, z + d * 0.20f, 0.46f, 0.42f, 0.20f, 4, false);
}

void WorldMap::clearBatteries() {
    batteries_.clear();
}

void WorldMap::resetBatteries() {
    batteries_.clear();
}

void WorldMap::spawnOutageFuses(std::mt19937& rng) {
    batteries_.clear();
    struct CandidateSpot {
        float x, z;
        const char* room;
    };
    static const std::vector<CandidateSpot> kPool = {
        {3.4f,  5.6f,  "Backstage"},
        {3.2f,  13.2f, "Pirate Cove"},
        {3.6f,  20.2f, "Playroom"},
        {6.2f,  27.8f, "Supply Closet"},
        {10.3f, 21.5f, "West Hall"},
        {19.7f, 21.5f, "East Hall"},
        {24.8f, 27.2f, "Party & Maint."},
        {25.5f, 19.8f, "Kitchen"},
        {32.2f, 4.4f,  "Arcade Room"},
        {30.2f, 13.0f, "Restrooms"},
        {34.6f, 22.8f, "Storage Warehouse"},
        {16.0f, 10.2f, "Dining Area"}
    };

    auto isSpotClear = [&](float cx, float cz) {
        for (const auto& b : boxes_) {
            if (!b.solid) continue;
            if (cx + 0.45f > b.x && cx - 0.45f < b.x + b.sx &&
                cz + 0.45f > b.z && cz - 0.45f < b.z + b.sz) {
                return false;
            }
        }
        return true;
    };

    std::vector<int> validIdx;
    for (int i = 0; i < static_cast<int>(kPool.size()); ++i) {
        if (isSpotClear(kPool[i].x, kPool[i].z)) {
            validIdx.push_back(i);
        }
    }

    std::vector<int> preferred;
    for (int idx : validIdx) {
        if (std::find(recentFuseSpots_.begin(), recentFuseSpots_.end(), idx) == recentFuseSpots_.end()) {
            preferred.push_back(idx);
        }
    }
    if (preferred.size() < 3) {
        preferred = validIdx;
    }

    std::shuffle(preferred.begin(), preferred.end(), rng);
    std::vector<int> chosen;
    for (int idx : preferred) {
        bool tooClose = false;
        for (int prev : chosen) {
            float d = std::hypot(kPool[idx].x - kPool[prev].x, kPool[idx].z - kPool[prev].z);
            if (d < 4.5f) { tooClose = true; break; }
        }
        if (!tooClose) {
            chosen.push_back(idx);
            if (chosen.size() == 3) break;
        }
    }
    while (chosen.size() < 3 && chosen.size() < validIdx.size()) {
        for (int idx : validIdx) {
            if (std::find(chosen.begin(), chosen.end(), idx) == chosen.end()) {
                chosen.push_back(idx);
                break;
            }
        }
    }

    recentFuseSpots_ = chosen;
    for (int idx : chosen) {
        batteries_.push_back({kPool[idx].x, kPool[idx].z, false, kPool[idx].room});
    }
}

void WorldMap::clearFlashlightBatteries() {
    flashlightBatteries_.clear();
    lastFlashlightSpot_ = -1;
}

bool WorldMap::spawnFlashlightBattery(std::mt19937& rng, sf::Vector2f playerPos, float playerYawDeg) {
    int activeCount = 0;
    for (const auto& b : flashlightBatteries_) {
        if (!b.collected) ++activeCount;
    }
    if (activeCount >= 3) return false;

    struct CandidateSpot {
        float x, z;
        const char* room;
    };
    static const std::vector<CandidateSpot> kFlashPool = {
        {3.5f,  5.8f,  "Backstage"},
        {4.2f,  14.8f, "Pirate Cove"},
        {4.2f,  19.8f, "Playroom"},
        {6.4f,  27.8f, "Supply Closet"},
        {10.3f, 20.5f, "West Hall"},
        {19.7f, 20.5f, "East Hall"},
        {24.6f, 27.0f, "Party & Maint."},
        {25.4f, 19.6f, "Kitchen"},
        {32.0f, 4.6f,  "Arcade Room"},
        {30.2f, 13.0f, "Restrooms"},
        {34.6f, 22.8f, "Storage Warehouse"},
        {16.0f, 10.2f, "Dining Area"},
        {8.0f,  9.2f,  "West Dining"},
        {24.0f, 9.2f,  "East Dining"}
    };

    float rad = playerYawDeg * (3.14159265359f / 180.f);
    float fwdX = std::sin(rad);
    float fwdZ = -std::cos(rad);

    auto isSpotValid = [&](float cx, float cz) {
        // Never inside Security Office
        if (cx >= 11.8f && cx <= 18.2f && cz >= 24.6f && cz <= 32.0f) return false;
        float dx = cx - playerPos.x;
        float dz = cz - playerPos.y;
        float dist = std::hypot(dx, dz);
        if (dist < 6.5f) return false;
        if (dist < 11.0f && dist > 1e-4f) {
            float dot = (dx / dist) * fwdX + (dz / dist) * fwdZ;
            if (dot > 0.65f) return false;
        }
        for (const auto& b : boxes_) {
            if (!b.solid || b.y > 1.75f) continue;
            if (cx + 0.55f > b.x && cx - 0.55f < b.x + b.sx &&
                cz + 0.55f > b.z && cz - 0.55f < b.z + b.sz) {
                return false;
            }
        }
        for (const auto& existing : flashlightBatteries_) {
            if (!existing.collected && std::hypot(existing.x - cx, existing.z - cz) < 2.0f) {
                return false;
            }
        }
        for (const auto& fuse : batteries_) {
            if (!fuse.collected && std::hypot(fuse.x - cx, fuse.z - cz) < 1.5f) {
                return false;
            }
        }
        return true;
    };

    std::vector<int> valid;
    for (int i = 0; i < static_cast<int>(kFlashPool.size()); ++i) {
        if (isSpotValid(kFlashPool[i].x, kFlashPool[i].z)) {
            valid.push_back(i);
        }
    }
    if (valid.empty()) return false;

    std::vector<int> nonRepeat;
    for (int idx : valid) {
        if (idx != lastFlashlightSpot_) nonRepeat.push_back(idx);
    }
    const std::vector<int>& pool = nonRepeat.empty() ? valid : nonRepeat;
    std::uniform_int_distribution<size_t> dist(0, pool.size() - 1);
    int chosenIdx = pool[dist(rng)];
    lastFlashlightSpot_ = chosenIdx;
    flashlightBatteries_.push_back({kFlashPool[chosenIdx].x, kFlashPool[chosenIdx].z, false, kFlashPool[chosenIdx].room});
    return true;
}

void WorldMap::buildFNAF1Pizzeria() {
    boxes_.clear();
    doors_.clear();
    batteries_.clear();
    curtainOpenAnim_ = 0.f;

    // 1. SHOW STAGE (x: 11.5..20.5, z: 0.4..3.5)
    addWallSegment(11.2f, 0.1f, 20.8f, 0.4f, 1);
    addWallSegment(11.2f, 0.4f, 11.5f, 3.5f, 1);
    addWallSegment(20.5f, 0.4f, 20.8f, 3.5f, 1);
    addBox(11.5f, 0.f, 0.4f, 9.0f, 0.48f, 3.1f, 2, true);
    addBox(11.5f, 0.48f, 0.4f, 0.75f, 4.00f, 2.8f, 1, true);
    addBox(19.75f, 0.48f, 0.4f, 0.75f, 4.00f, 2.8f, 1, true);
    addBox(15.95f, 0.48f, 3.0f, 0.10f, 1.45f, 0.10f, 3, false);

    // 2. DINING AREA (x: 6.0..26.0, z: 3.5..16.5)
    addWallSegment(5.7f, 3.2f, 11.5f, 3.5f, 0);
    addWallSegment(20.5f, 3.2f, 26.3f, 3.5f, 0);
    addWallSegment(5.7f, 3.5f, 6.0f, 5.3f, 0);
    addWallSegment(5.7f, 7.9f, 6.0f, 11.6f, 0);
    addWallSegment(5.7f, 14.2f, 6.0f, 16.5f, 0);
    addWallSegment(26.0f, 3.5f, 26.3f, 4.2f, 0);
    addWallSegment(26.0f, 6.5f, 26.3f, 11.5f, 0);
    addWallSegment(26.0f, 13.8f, 26.3f, 16.5f, 0);
    addWallSegment(5.7f, 16.5f, 6.2f, 16.8f, 0);
    addWallSegment(8.3f, 16.5f, 8.8f, 16.8f, 0);
    addWallSegment(11.8f, 16.5f, 18.2f, 16.8f, 0);
    addWallSegment(21.2f, 16.5f, 23.2f, 16.8f, 0);
    addWallSegment(25.8f, 16.5f, 26.3f, 16.8f, 0);

    addDetailedTable(9.8f, 7.0f);
    addDetailedTable(16.0f, 7.0f);
    addDetailedTable(22.2f, 7.0f);
    addDetailedTable(9.8f, 12.4f);
    addDetailedTable(16.0f, 12.4f);
    addWallPoster(6.0f, 9.8f, 1, 0, 1.35f, 1.1f, 1.4f, 5);
    addWallPoster(26.0f, 9.0f, -1, 0, 1.35f, 1.1f, 1.4f, 5);

    // 3. BACKSTAGE (x: 1.5..5.7, z: 3.5..9.5)
    addWallSegment(1.2f, 3.2f, 5.7f, 3.5f, 0);
    addWallSegment(1.2f, 3.5f, 1.5f, 9.8f, 0);
    addWallSegment(1.5f, 9.5f, 5.7f, 9.8f, 0);
    addBox(1.7f, 0.f, 3.8f, 2.2f, 0.88f, 0.85f, 2, true);
    addBox(1.7f, 0.f, 7.8f, 0.75f, 2.3f, 1.3f, 3, true);
    addWallPoster(1.5f, 6.2f, 1, 0, 1.4f, 0.9f, 1.2f, 5);

    // 4. PIRATE COVE (x: 1.5..5.7, z: 10.4..15.8)
    addWallSegment(1.2f, 10.1f, 5.7f, 10.4f, 1);
    addWallSegment(1.2f, 10.4f, 1.5f, 16.1f, 1);
    addWallSegment(1.5f, 15.8f, 5.7f, 16.1f, 1);
    addBox(1.7f, 0.f, 10.8f, 2.2f, 0.35f, 3.8f, 2, true);

    // 5. CHILDREN'S PLAYROOM (x: 0.5..6.0, z: 16.8..24.8)
    addWallSegment(0.2f, 16.5f, 5.7f, 16.8f, 0);
    addWallSegment(0.2f, 16.8f, 0.5f, 25.1f, 0);
    addWallSegment(0.5f, 24.8f, 6.2f, 25.1f, 0);
    addWallSegment(5.9f, 16.8f, 6.2f, 19.0f, 0);
    addWallSegment(5.9f, 21.4f, 6.2f, 24.8f, 0);
    addBox(0.9f, 0.f, 17.5f, 3.0f, 0.55f, 2.6f, 1, true);
    addBox(1.1f, 0.35f, 17.7f, 2.6f, 0.25f, 2.2f, 4, false);
    addBox(1.0f, 0.f, 21.8f, 1.6f, 1.65f, 1.4f, 2, true);
    addDetailedTable(3.9f, 22.9f);
    addWallPoster(0.5f, 20.5f, 1, 0, 1.3f, 1.3f, 1.1f, 5);

    // 6. ARCADE ROOM (x: 26.3..36.5, z: 0.5..8.5)
    addWallSegment(26.0f, 0.2f, 26.3f, 3.5f, 0); // Seal Arcade West Wall north of Dining Area
    addWallSegment(26.3f, 0.2f, 36.8f, 0.5f, 0);
    addWallSegment(36.5f, 0.5f, 36.8f, 8.8f, 0);
    addWallSegment(26.3f, 8.5f, 36.5f, 8.8f, 0);
    addArcadeCabinet(28.0f, 0.7f, true);
    addArcadeCabinet(29.3f, 0.7f, true);
    addArcadeCabinet(30.6f, 0.7f, true);
    addArcadeCabinet(32.5f, 0.7f, true);
    addArcadeCabinet(33.8f, 0.7f, true);
    addArcadeCabinet(35.1f, 0.7f, true);
    addBox(30.0f, 0.f, 6.5f, 4.5f, 0.95f, 1.0f, 4, true);
    addWallPoster(36.5f, 4.5f, -1, 0, 1.4f, 1.4f, 1.2f, 1);

    // 7. EXPANDED RESTROOMS (x: 26.3..36.5, z: 9.2..17.2)
    addWallSegment(26.3f, 8.9f, 36.8f, 9.2f, 0);
    addWallSegment(36.5f, 9.2f, 36.8f, 17.5f, 0);
    addWallSegment(26.3f, 17.2f, 29.5f, 17.5f, 0);
    addBathroomStall(33.8f, 9.6f, 2.4f, 1.8f, true);
    addBathroomStall(33.8f, 11.7f, 2.4f, 1.8f, true);
    addBathroomStall(33.8f, 13.8f, 2.4f, 1.8f, true);
    addBox(27.5f, 0.f, 9.25f, 4.2f, 0.85f, 0.65f, 3, true);
    addWallPoster(29.6f, 9.2f, 0, 1, 1.05f, 3.6f, 1.1f, 3);

    // 8. KITCHEN (x: 21.5..29.5, z: 16.8..24.0)
    addWallSegment(21.2f, 16.8f, 21.5f, 24.3f, 0);
    addWallSegment(29.5f, 16.8f, 29.8f, 20.0f, 0);
    addWallSegment(29.5f, 22.3f, 29.8f, 24.3f, 0);
    addWallSegment(21.5f, 24.0f, 29.5f, 24.3f, 0);
    addBox(22.0f, 0.f, 21.8f, 5.2f, 0.95f, 0.95f, 3, true);
    addBox(22.0f, 0.f, 18.0f, 0.9f, 2.1f, 1.6f, 3, true);

    // 9. STORAGE WAREHOUSE (x: 29.8..40.5, z: 17.5..27.5)
    addWallSegment(29.8f, 17.2f, 32.2f, 17.5f, 0);
    addWallSegment(34.6f, 17.2f, 40.8f, 17.5f, 0);
    addWallSegment(40.5f, 17.5f, 40.8f, 27.8f, 0);
    addWallSegment(29.8f, 27.5f, 40.8f, 27.8f, 0);
    addWallSegment(29.5f, 24.3f, 29.8f, 27.5f, 0);
    addBox(31.2f, 0.f, 24.8f, 3.8f, 2.4f, 0.9f, 3, true);
    addBox(36.2f, 0.f, 24.8f, 3.2f, 2.4f, 0.9f, 3, true);
    addBox(36.5f, 0.f, 19.5f, 1.2f, 0.9f, 1.2f, 2, true);
    addBox(37.9f, 0.f, 20.0f, 1.0f, 0.7f, 1.0f, 2, true);
    // Tucked safely against South Storage Rack so center Kitchen->Warehouse->Restrooms path is unobstructed
    addBox(30.1f, 0.f, 25.0f, 0.9f, 0.55f, 0.9f, 2, true);

    // 10. WEST HALL (x: 8.8..11.8, z: 16.8..36.8) & SUPPLY CLOSET
    addWallSegment(8.5f, 16.8f, 8.8f, 25.0f, 0);
    addWallSegment(8.5f, 27.3f, 8.8f, 36.8f, 0);
    addWallSegment(11.8f, 16.8f, 12.1f, 27.1f, 0);
    addWallSegment(11.8f, 29.5f, 12.1f, 33.2f, 0);
    addWallSegment(11.8f, 35.8f, 12.1f, 36.8f, 0); // Doorway to Power Room at z=33.2..35.8
    addWallSegment(8.5f, 36.8f, 12.1f, 37.1f, 0);  // West Hall South End
    // Supply Closet (x: 4.5..8.5, z: 24.5..30.5)
    addWallSegment(4.2f, 24.2f, 8.5f, 24.5f, 0);
    addWallSegment(4.2f, 24.5f, 4.5f, 30.8f, 0);
    addWallSegment(4.5f, 30.5f, 8.5f, 30.8f, 0);
    addBox(4.7f, 0.f, 25.0f, 0.8f, 2.3f, 2.0f, 2, true);
    addWallPoster(11.8f, 23.0f, -1, 0, 1.4f, 1.0f, 1.3f, 5);

    // 11. EAST HALL (x: 18.2..21.2, z: 16.8..36.8) & PARTY/MAINT ROOM
    addWallSegment(17.9f, 16.8f, 18.2f, 27.1f, 0);
    addWallSegment(17.9f, 29.5f, 18.2f, 33.2f, 0);
    addWallSegment(17.9f, 35.8f, 18.2f, 36.8f, 0); // Doorway to Power Room at z=33.2..35.8
    addWallSegment(21.2f, 16.8f, 21.5f, 26.0f, 0);
    addWallSegment(21.2f, 28.4f, 21.5f, 36.8f, 0);
    addWallSegment(17.9f, 36.8f, 21.5f, 37.1f, 0); // East Hall South End
    addWallPoster(21.2f, 22.0f, -1, 0, 1.4f, 1.0f, 1.3f, 5);
    // Party & Maintenance Room (x: 21.5..29.5, z: 24.8..32.5)
    addWallSegment(21.5f, 24.5f, 29.8f, 24.8f, 0);
    addWallSegment(29.5f, 27.5f, 29.8f, 32.8f, 0);
    addWallSegment(21.5f, 32.5f, 29.5f, 32.8f, 0);
    addDetailedTable(25.5f, 28.8f);
    addBox(27.8f, 0.f, 25.2f, 1.2f, 2.2f, 1.6f, 3, true);

    // 12. SECURITY OFFICE (x: 12.1..17.9, z: 25.0..31.5)
    addWallSegment(12.1f, 24.7f, 17.9f, 25.0f, 0);
    addWallSegment(12.1f, 31.5f, 17.9f, 31.8f, 0);
    addBox(13.6f, 0.f, 25.4f, 2.8f, 0.80f, 0.90f, 2, true); // Desk
    // Single decorative security monitor on the Office desk
    addBox(14.88f, 0.80f, 25.60f, 0.24f, 0.05f, 0.22f, 3, false); // Monitor base
    addBox(14.95f, 0.85f, 25.66f, 0.10f, 0.12f, 0.10f, 3, false); // Monitor neck
    addBox(14.64f, 0.97f, 25.54f, 0.72f, 0.46f, 0.24f, 3, false); // Monitor casing
    addBox(14.7f, 0.f, 27.0f, 0.52f, 0.52f, 0.52f, 3, true); // Chair

    // 13. DEDICATED POWER RESTORATION ROOM (x: 12.1..17.9, z: 32.8..37.6)
    addWallSegment(12.1f, 32.5f, 17.9f, 32.8f, 0);
    addWallSegment(11.8f, 36.8f, 12.1f, 37.9f, 0); // Seal SW Power Room corner
    addWallSegment(17.9f, 36.8f, 18.2f, 37.9f, 0); // Seal SE Power Room corner
    addWallSegment(12.1f, 37.6f, 17.9f, 37.9f, 0);
    // Realistic Fuse Box against South Wall (x=14.45..15.55, z=36.85..37.45)
    addBox(14.45f, 0.f, 36.85f, 1.10f, 1.55f, 0.58f, 3, true);
    addWallPoster(15.0f, 37.6f, 0, -1, 1.75f, 1.2f, 0.9f, 5);

    // Left & Right Interactive Blast Doors
    doors_.push_back({11.95f, 28.30f, 2.40f, false, DoorState::Open, 0.f, "LEFT DOOR"});
    doors_.push_back({18.05f, 28.30f, 2.40f, false, DoorState::Open, 0.f, "RIGHT DOOR"});
    // Solid wall headers above both Office Doors and Pirate Cove (kDoorH -> kCeilingH)
    addBox(11.80f, kDoorH + 0.24f, 27.08f, 0.30f, kCeilingH - (kDoorH + 0.24f), 2.44f, 0, true);
    addBox(17.90f, kDoorH + 0.24f, 27.08f, 0.30f, kCeilingH - (kDoorH + 0.24f), 2.44f, 0, true);
    addBox(5.70f, kDoorH, 11.55f, 0.30f, kCeilingH - kDoorH, 2.70f, 0, true);

    clearBatteries();
    clearFlashlightBatteries();
    buildNavGraph();
}

void WorldMap::buildNavGraph() {
    navNodes_.clear();
    const std::vector<sf::Vector2f> pts = {
        {16.0f, 4.7f},  // 0: Show Stage Front
        {7.3f,  9.7f},  // 1: West Dining
        {12.9f, 9.7f},  // 2: Center-West Dining Aisle
        {24.6f, 9.7f},  // 3: East Dining
        {4.65f, 12.9f}, // 4: Pirate Cove Inside
        {6.8f,  12.9f}, // 5: Pirate Cove Doorway
        {7.2f,  20.2f}, // 6: Playroom Doorway
        {4.75f, 20.2f}, // 7: Playroom Center
        {27.2f, 5.3f},  // 8: Arcade Doorway
        {32.0f, 4.8f},  // 9: Arcade Center
        {30.5f, 12.8f}, // 10: Restrooms Center
        {24.5f, 17.5f}, // 11: Kitchen Doorway
        {25.5f, 20.5f}, // 12: Kitchen Center
        {34.5f, 21.5f}, // 13: Warehouse Center
        {10.3f, 18.0f}, // 14: West Hall North
        {10.3f, 28.3f}, // 15: West Hall Office Door
        {19.7f, 18.0f}, // 16: East Hall North
        {19.7f, 28.3f}, // 17: East Hall Office Door
        {23.0f, 26.6f}, // 18: Party/Maint Center (clear of table)
        {15.0f, 28.3f}, // 19: Security Office Center
        {10.3f, 34.5f}, // 20: West Hall South (Power Room Door)
        {19.7f, 34.5f}, // 21: East Hall South (Power Room Door)
        {15.0f, 34.5f}, // 22: Power Restoration Room Center
        {3.4f,  6.2f},  // 23: Backstage Center
        {6.5f,  26.5f}, // 24: Supply Closet
        {12.9f, 5.0f},  // 25: Dining North-West Aisle
        {19.1f, 5.0f},  // 26: Dining North-East Aisle
        {19.1f, 9.7f},  // 27: Center-East Dining Aisle
        {12.9f, 15.1f}, // 28: Dining South-West Aisle
        {19.1f, 15.1f}, // 29: Dining South-East Aisle
        {24.5f, 15.1f}, // 30: Dining South-Far-East Aisle
        {5.85f, 6.6f},  // 31: Backstage Doorway Portal
        {25.0f, 5.35f}, // 32: East Dining <-> Arcade Approach
        {25.0f, 12.65f},// 33: East Dining <-> Restrooms Approach
        {33.4f, 17.35f},// 34: Restrooms <-> Warehouse Doorway Portal
        {10.3f, 16.55f},// 35: West Hall North Doorway Portal
        {8.65f, 26.15f},// 36: Supply Closet Doorway Portal
        {19.7f, 16.55f},// 37: East Hall North Doorway Portal
        {7.3f,  6.6f}  // 38: West Dining <-> Backstage Approach
    };
    navNodes_.resize(pts.size());
    for (size_t i = 0; i < pts.size(); ++i) navNodes_[i].pos = pts[i];

    auto link = [&](int a, int b) {
        navNodes_[a].neighbors.push_back(b);
        navNodes_[b].neighbors.push_back(a);
    };
    link(0, 25); link(0, 26);
    link(25, 26); link(25, 2); link(26, 27);
    link(1, 2); link(2, 27); link(27, 3);
    link(1, 38); link(38, 31); link(31, 23);
    link(1, 5); link(5, 4);
    link(1, 6); link(6, 7);
    link(2, 28); link(27, 29); link(28, 29); link(29, 30); link(3, 30);
    link(28, 35); link(35, 14);
    link(29, 37); link(37, 16);
    link(3, 32); link(32, 8); link(8, 9);
    link(3, 33); link(33, 10);
    link(10, 34); link(34, 13);
    link(30, 11); link(11, 12); link(12, 13);
    link(14, 15); link(15, 19);
    link(15, 36); link(36, 24);
    link(15, 20); link(20, 22);
    link(16, 17); link(17, 19);
    link(17, 18); link(17, 21); link(21, 22);
}

std::string WorldMap::getRoomName(sf::Vector2f pos) const {
    float x = pos.x, z = pos.y;
    if (x >= 11.2f && x <= 20.8f && z >= 0.0f && z < 3.6f) return "Show Stage";
    if (x >= 1.2f && x < 5.9f && z >= 3.2f && z < 10.0f) return "Backstage";
    if (x >= 1.2f && x < 5.9f && z >= 10.0f && z <= 16.2f) return "Pirate Cove";
    if (x >= 5.7f && x <= 26.3f && z >= 3.2f && z <= 16.8f) return "Dining Area";
    if (x >= 0.2f && x <= 6.3f && z > 16.2f && z <= 25.1f) return "Playroom";
    if (x > 26.0f && x <= 36.8f && z >= 0.2f && z < 9.0f) return "Arcade Room";
    if (x > 26.0f && x <= 36.8f && z >= 9.0f && z <= 17.4f) return "Restrooms";
    if (x >= 21.2f && x < 29.8f && z > 16.8f && z <= 24.3f) return "Kitchen";
    if (x >= 29.8f && x <= 40.8f && z > 17.4f && z <= 27.8f) return "Warehouse";
    if (x >= 4.2f && x < 8.7f && z >= 24.2f && z <= 30.8f) return "Supply Closet";
    if (x >= 21.2f && x <= 29.8f && z > 24.3f && z <= 32.8f) return "Party & Maint";
    if (x >= 12.1f && x <= 17.9f && z >= 24.7f && z <= 31.8f) return "Security Office";
    if (x >= 11.8f && x <= 18.2f && z >= 32.5f && z <= 37.9f) return "Power Room";
    if (x >= 8.5f && x <= 12.1f && z > 16.8f && z <= 37.1f) return "West Hall";
    if (x >= 17.9f && x <= 21.5f && z > 16.8f && z <= 37.1f) return "East Hall";
    return "Hallway";
}

bool WorldMap::isPositionClear(sf::Vector2f pos, float radius) const {
    float rx = pos.x, rz = pos.y;
    resolveCollision(rx, rz, radius);
    return std::hypot(rx - pos.x, rz - pos.y) < 0.04f;
}

int WorldMap::nearestNavNode(sf::Vector2f pos, float radius) const {
    int bestClear = -1;
    float bestClearD = std::numeric_limits<float>::max();
    int bestAny = 0;
    float bestAnyD = std::numeric_limits<float>::max();

    for (size_t i = 0; i < navNodes_.size(); ++i) {
        float dx = navNodes_[i].pos.x - pos.x;
        float dy = navNodes_[i].pos.y - pos.y;
        float d = dx * dx + dy * dy;
        if (d < bestAnyD) {
            bestAnyD = d;
            bestAny = static_cast<int>(i);
        }
        if (d < bestClearD && hasClearPath(pos.x, pos.y, navNodes_[i].pos.x, navNodes_[i].pos.y, radius * 0.8f)) {
            bestClearD = d;
            bestClear = static_cast<int>(i);
        }
    }
    return (bestClear >= 0) ? bestClear : bestAny;
}

sf::Vector2f WorldMap::nextNavTarget(sf::Vector2f from, sf::Vector2f goal, float radius) const {
    if (navNodes_.empty()) return goal;
    if (hasClearPath(from.x, from.y, goal.x, goal.y, radius)) return goal;

    int start = nearestNavNode(from, radius);
    int end = nearestNavNode(goal, radius);
    if (start == end) {
        if (std::hypot(navNodes_[end].pos.x - from.x, navNodes_[end].pos.y - from.y) < 0.85f) {
            return goal;
        }
        return navNodes_[end].pos;
    }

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

    // Reconstruct path from start -> end
    std::vector<int> path;
    int cur = end;
    while (cur != -1) {
        path.push_back(cur);
        if (cur == start) break;
        cur = parent[cur];
    }
    std::reverse(path.begin(), path.end());
    if (path.empty()) return navNodes_[start].pos;

    // String-pulling: pick furthest visible node along path so agents round corners smoothly
    int chosen = path.front();
    for (size_t i = path.size(); i-- > 0;) {
        int nid = path[i];
        if (hasClearPath(from.x, from.y, navNodes_[nid].pos.x, navNodes_[nid].pos.y, radius * 0.85f)) {
            chosen = nid;
            break;
        }
    }
    if (chosen == start && path.size() > 1 &&
        std::hypot(navNodes_[start].pos.x - from.x, navNodes_[start].pos.y - from.y) < 0.90f) {
        chosen = path[1];
    }
    return navNodes_[chosen].pos;
}

sf::Vector2f WorldMap::steerAroundObstacles(sf::Vector2f pos, sf::Vector2f target, float radius) const {
    float dx = target.x - pos.x;
    float dz = target.y - pos.y;
    float dist = std::sqrt(dx * dx + dz * dz);
    if (dist < 0.05f) return target;
    float baseAng = std::atan2(dz, dx);

    auto isClear = [&](float ang) {
        float probeDist = std::min(1.6f, dist);
        for (float d = 0.35f; d <= probeDist; d += 0.32f) {
            float tx = pos.x + std::cos(ang) * d;
            float tz = pos.y + std::sin(ang) * d;
            float rx = tx, rz = tz;
            resolveCollision(rx, rz, radius);
            if (std::hypot(rx - tx, rz - tz) > 0.05f) return false;
        }
        return true;
    };

    if (isClear(baseAng)) return target;
    const float offsets[] = {0.45f, -0.45f, 0.90f, -0.90f, 1.35f, -1.35f, 1.80f, -1.80f, 2.25f, -2.25f};
    for (float off : offsets) {
        if (isClear(baseAng + off)) {
            return {pos.x + std::cos(baseAng + off) * 2.2f, pos.y + std::sin(baseAng + off) * 2.2f};
        }
    }
    return target;
}

bool WorldMap::hasWalkableLine(float x1, float z1, float x2, float z2) const {
    float dx = x2 - x1, dz = z2 - z1;
    float dist = std::sqrt(dx * dx + dz * dz);
    int steps = std::max(1, static_cast<int>(dist / 0.30f));
    for (int i = 1; i < steps; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(steps);
        float px = x1 + dx * t, pz = z1 + dz * t;
        for (const auto& b : boxes_) {
            if (!b.solid || b.y > 1.75f) continue;
            if (px >= b.x && px <= b.x + b.sx && pz >= b.z && pz <= b.z + b.sz) return false;
        }
        for (const auto& d : doors_) {
            if (d.anim > 0.35f && px >= d.x - 0.24f && px <= d.x + 0.24f &&
                pz >= d.z - d.width * 0.5f && pz <= d.z + d.width * 0.5f) return false;
        }
    }
    return true;
}

bool WorldMap::hasClearPath(float x1, float z1, float x2, float z2, float radius) const {
    float dx = x2 - x1, dz = z2 - z1;
    float dist = std::sqrt(dx * dx + dz * dz);
    if (dist < 0.05f) return true;
    float nx = -dz / dist;
    float nz = dx / dist;
    float off = radius * 0.85f;
    return hasWalkableLine(x1, z1, x2, z2) &&
           hasWalkableLine(x1 + nx * off, z1 + nz * off, x2 + nx * off, z2 + nz * off) &&
           hasWalkableLine(x1 - nx * off, z1 - nz * off, x2 - nx * off, z2 - nz * off);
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

sf::Vector3f WorldMap::getDoorPanelPos(size_t idx) const {
    if (idx >= doors_.size()) return {15.0f, 1.35f, 28.3f};
    const auto& d = doors_[idx];
    bool isLeft = (d.x < 15.f);
    float px = isLeft ? 12.19f : 17.81f;
    float pz = d.z + d.width * 0.5f + 0.45f; // 29.95f, flush beside door frame
    return {px, 1.33f, pz};
}

void WorldMap::update(float dt, int foxyStage, bool leftDoorAudioPlaying, bool rightDoorAudioPlaying) {
    for (size_t i = 0; i < doors_.size(); ++i) {
        auto& d = doors_[i];
        bool soundPlaying = (i == 0) ? leftDoorAudioPlaying : rightDoorAudioPlaying;
        if (d.state == DoorState::Closing) {
            d.anim = std::min(1.f, d.anim + 4.8f * dt);
            d.closed = true;
            if (d.anim >= 1.f && !soundPlaying) {
                d.state = DoorState::Closed;
            }
        } else if (d.state == DoorState::Opening) {
            d.anim = std::max(0.f, d.anim - 4.8f * dt);
            if (d.anim <= 0.f && !soundPlaying) {
                d.closed = false;
                d.state = DoorState::Open;
            }
        } else if (d.state == DoorState::Closed) {
            d.anim = 1.f;
            d.closed = true;
        } else {
            d.anim = 0.f;
            d.closed = false;
        }
    }
    float targetCurtain = (foxyStage <= 1) ? 0.0f
                        : (foxyStage == 2) ? 0.26f
                        : (foxyStage == 3) ? 0.58f
                                           : 0.90f;
    curtainOpenAnim_ += (targetCurtain - curtainOpenAnim_) * std::min(1.f, dt * 3.5f);
}

void WorldMap::drawTexturedBox(float x, float y, float z, float sx, float sy, float sz, const sf::Texture& tex) const {
    sf::Texture::bind(&tex);
    const bool isWall = (&tex == &texWall_);
    const bool isDoor = (&tex == &texDoor_);
    #if defined(__ANDROID__) || defined(FNN_USE_GLES)
                const float kStep = (isWall || isDoor) ? 0.55f : 0.70f;
#else
                const float kStep = (isWall || isDoor) ? 0.24f : 0.36f;
#endif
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
        float v0 = isWall ? (1.f - cy0 / kCeilingH) : (1.f - static_cast<float>(iy) / ny);
        float v1 = isWall ? (1.f - cy1 / kCeilingH) : (1.f - static_cast<float>(iy + 1) / ny);
        for (int ix = 0; ix < nx; ++ix) {
            float cx0 = x + ix * dx, cx1 = cx0 + dx;
            float u0 = isWall ? (cx0 / kCeilingH) : (static_cast<float>(ix) / nx);
            float u1 = isWall ? (cx1 / kCeilingH) : (static_cast<float>(ix + 1) / nx);
            glTexCoord2f(u0, v0); glVertex3f(cx0, cy0, z1);
            glTexCoord2f(u1, v0); glVertex3f(cx1, cy0, z1);
            glTexCoord2f(u1, v1); glVertex3f(cx1, cy1, z1);
            glTexCoord2f(u0, v1); glVertex3f(cx0, cy1, z1);
        }
    }
    glNormal3f(0.f, 0.f, -1.f);
    for (int iy = 0; iy < ny; ++iy) {
        float cy0 = y + iy * dy, cy1 = cy0 + dy;
        float v0 = isWall ? (1.f - cy0 / kCeilingH) : (1.f - static_cast<float>(iy) / ny);
        float v1 = isWall ? (1.f - cy1 / kCeilingH) : (1.f - static_cast<float>(iy + 1) / ny);
        for (int ix = 0; ix < nx; ++ix) {
            float cx0 = x + ix * dx, cx1 = cx0 + dx;
            float u0 = isWall ? (cx1 / kCeilingH) : (1.f - static_cast<float>(ix + 1) / nx);
            float u1 = isWall ? (cx0 / kCeilingH) : (1.f - static_cast<float>(ix) / nx);
            glTexCoord2f(u0, v0); glVertex3f(cx1, cy0, z);
            glTexCoord2f(u1, v0); glVertex3f(cx0, cy0, z);
            glTexCoord2f(u1, v1); glVertex3f(cx0, cy1, z);
            glTexCoord2f(u0, v1); glVertex3f(cx1, cy1, z);
        }
    }
    glNormal3f(-1.f, 0.f, 0.f);
    for (int iy = 0; iy < ny; ++iy) {
        float cy0 = y + iy * dy, cy1 = cy0 + dy;
        float v0 = isWall ? (1.f - cy0 / kCeilingH) : (1.f - static_cast<float>(iy) / ny);
        float v1 = isWall ? (1.f - cy1 / kCeilingH) : (1.f - static_cast<float>(iy + 1) / ny);
        for (int iz = 0; iz < nz; ++iz) {
            float cz0 = z + iz * dz, cz1 = cz0 + dz;
            float u0 = isWall ? (cz0 / kCeilingH) : (static_cast<float>(iz) / nz);
            float u1 = isWall ? (cz1 / kCeilingH) : (static_cast<float>(iz + 1) / nz);
            glTexCoord2f(u0, v0); glVertex3f(x, cy0, cz0);
            glTexCoord2f(u1, v0); glVertex3f(x, cy0, cz1);
            glTexCoord2f(u1, v1); glVertex3f(x, cy1, cz1);
            glTexCoord2f(u0, v1); glVertex3f(x, cy1, cz0);
        }
    }
    glNormal3f(1.f, 0.f, 0.f);
    for (int iy = 0; iy < ny; ++iy) {
        float cy0 = y + iy * dy, cy1 = cy0 + dy;
        float v0 = isWall ? (1.f - cy0 / kCeilingH) : (1.f - static_cast<float>(iy) / ny);
        float v1 = isWall ? (1.f - cy1 / kCeilingH) : (1.f - static_cast<float>(iy + 1) / ny);
        for (int iz = 0; iz < nz; ++iz) {
            float cz0 = z + iz * dz, cz1 = cz0 + dz;
            float u0 = isWall ? (cz1 / kCeilingH) : (static_cast<float>(iz + 1) / nz);
            float u1 = isWall ? (cz0 / kCeilingH) : (static_cast<float>(iz) / nz);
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


#if defined(__ANDROID__) || defined(FNN_USE_GLES)
namespace {
struct WorldMeshVert { float x, y, z, nx, ny, nz, u, v; };
struct WorldKindBatch {
    std::vector<WorldMeshVert> verts;
    GLuint vbo = 0;
};

static std::vector<WorldMeshVert> s_floorVerts;
static GLuint s_floorVbo = 0;
static std::vector<WorldMeshVert> s_ceilVerts;
static GLuint s_ceilVbo = 0;
static WorldKindBatch s_boxBatches[6];
static size_t s_cachedBoxCount = 0;
static const Box3D* s_cachedBoxPtr = nullptr;

void ensureFloorVbo() {
    if (!s_floorVerts.empty()) return;
    const int maxX = 42, maxZ = 39;
    s_floorVerts.reserve(static_cast<size_t>(maxX * maxZ * 4 * 6));
    for (int gz = 0; gz < maxZ * 2; ++gz) {
        for (int gx = 0; gx < maxX * 2; ++gx) {
            float x = gx * 0.5f, z = gz * 0.5f;
            float u0 = (gx % 2) * 0.5f, v0 = (gz % 2) * 0.5f;
            WorldMeshVert a{x, 0.f, z, 0,1,0, u0, v0};
            WorldMeshVert b{x, 0.f, z + 0.5f, 0,1,0, u0, v0 + 0.5f};
            WorldMeshVert c{x + 0.5f, 0.f, z + 0.5f, 0,1,0, u0 + 0.5f, v0 + 0.5f};
            WorldMeshVert d{x + 0.5f, 0.f, z, 0,1,0, u0 + 0.5f, v0};
            s_floorVerts.push_back(a); s_floorVerts.push_back(b); s_floorVerts.push_back(c);
            s_floorVerts.push_back(a); s_floorVerts.push_back(c); s_floorVerts.push_back(d);
        }
    }
    s_floorVbo = 0; // client-side batched array
    if (s_floorVbo != 0) {
        glBindBuffer(GL_ARRAY_BUFFER, s_floorVbo);
        glBufferData(GL_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(s_floorVerts.size() * sizeof(WorldMeshVert)),
                     s_floorVerts.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        if (glGetError() != GL_NO_ERROR) {
            glDeleteBuffers(1, &s_floorVbo);
            s_floorVbo = 0;
        }
    }
}

void ensureCeilVbo(float ceilH) {
    if (!s_ceilVerts.empty()) return;
    const int maxX = 42, maxZ = 39;
    s_ceilVerts.reserve(static_cast<size_t>(maxX * maxZ * 6));
    for (int gz = 0; gz < maxZ; ++gz) {
        for (int gx = 0; gx < maxX; ++gx) {
            float x = static_cast<float>(gx), z = static_cast<float>(gz);
            WorldMeshVert a{x, ceilH, z, 0,-1,0, 0.f, 0.f};
            WorldMeshVert b{x + 1.f, ceilH, z, 0,-1,0, 1.f, 0.f};
            WorldMeshVert c{x + 1.f, ceilH, z + 1.f, 0,-1,0, 1.f, 1.f};
            WorldMeshVert d{x, ceilH, z + 1.f, 0,-1,0, 0.f, 1.f};
            s_ceilVerts.push_back(a); s_ceilVerts.push_back(b); s_ceilVerts.push_back(c);
            s_ceilVerts.push_back(a); s_ceilVerts.push_back(c); s_ceilVerts.push_back(d);
        }
    }
    s_ceilVbo = 0; // client-side batched array
    if (s_ceilVbo != 0) {
        glBindBuffer(GL_ARRAY_BUFFER, s_ceilVbo);
        glBufferData(GL_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(s_ceilVerts.size() * sizeof(WorldMeshVert)),
                     s_ceilVerts.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        if (glGetError() != GL_NO_ERROR) {
            glDeleteBuffers(1, &s_ceilVbo);
            s_ceilVbo = 0;
        }
    }
}

void ensureBoxBatches(const std::vector<Box3D>& boxes, float ceilH) {
    if (s_cachedBoxCount == boxes.size() && s_cachedBoxPtr == boxes.data()) return;
    s_cachedBoxCount = boxes.size();
    s_cachedBoxPtr = boxes.data();
    for (int k = 0; k < 6; ++k) {
        s_boxBatches[k].verts.clear();
        if (s_boxBatches[k].vbo != 0) {
            glDeleteBuffers(1, &s_boxBatches[k].vbo);
            s_boxBatches[k].vbo = 0;
        }
    }
    auto appendBox = [&](int kind, const Box3D& b) {
        auto& dst = s_boxBatches[kind].verts;
        const bool isWall = (kind == 0);
        const bool isDoor = (kind == 3);
        const float kStep = (isWall || isDoor) ? 0.55f : 0.70f;
        int nx = std::max(1, static_cast<int>(std::ceil(b.sx / kStep)));
        int ny = std::max(1, static_cast<int>(std::ceil(b.sy / kStep)));
        int nz = std::max(1, static_cast<int>(std::ceil(b.sz / kStep)));
        float dx = b.sx / static_cast<float>(nx);
        float dy = b.sy / static_cast<float>(ny);
        float dz = b.sz / static_cast<float>(nz);
        float x = b.x, y = b.y, z = b.z;
        float x1 = x + b.sx, y1 = y + b.sy, z1 = z + b.sz;
        auto pushQuad = [&](const WorldMeshVert& a, const WorldMeshVert& c0, const WorldMeshVert& c1, const WorldMeshVert& d) {
            dst.push_back(a); dst.push_back(c0); dst.push_back(c1);
            dst.push_back(a); dst.push_back(c1); dst.push_back(d);
        };
        for (int iy = 0; iy < ny; ++iy) {
            float cy0 = y + iy * dy, cy1 = cy0 + dy;
            float v0 = isWall ? (1.f - cy0 / ceilH) : (1.f - static_cast<float>(iy) / ny);
            float v1 = isWall ? (1.f - cy1 / ceilH) : (1.f - static_cast<float>(iy + 1) / ny);
            for (int ix = 0; ix < nx; ++ix) {
                float cx0 = x + ix * dx, cx1 = cx0 + dx;
                float u0 = isWall ? (cx0 / ceilH) : (static_cast<float>(ix) / nx);
                float u1 = isWall ? (cx1 / ceilH) : (static_cast<float>(ix + 1) / nx);
                pushQuad({cx0, cy0, z1, 0,0,1, u0,v0}, {cx1, cy0, z1, 0,0,1, u1,v0},
                         {cx1, cy1, z1, 0,0,1, u1,v1}, {cx0, cy1, z1, 0,0,1, u0,v1});
            }
        }
        for (int iy = 0; iy < ny; ++iy) {
            float cy0 = y + iy * dy, cy1 = cy0 + dy;
            float v0 = isWall ? (1.f - cy0 / ceilH) : (1.f - static_cast<float>(iy) / ny);
            float v1 = isWall ? (1.f - cy1 / ceilH) : (1.f - static_cast<float>(iy + 1) / ny);
            for (int ix = 0; ix < nx; ++ix) {
                float cx0 = x + ix * dx, cx1 = cx0 + dx;
                float u0 = isWall ? (cx1 / ceilH) : (1.f - static_cast<float>(ix + 1) / nx);
                float u1 = isWall ? (cx0 / ceilH) : (1.f - static_cast<float>(ix) / nx);
                pushQuad({cx1, cy0, z, 0,0,-1, u0,v0}, {cx0, cy0, z, 0,0,-1, u1,v0},
                         {cx0, cy1, z, 0,0,-1, u1,v1}, {cx1, cy1, z, 0,0,-1, u0,v1});
            }
        }
        for (int iy = 0; iy < ny; ++iy) {
            float cy0 = y + iy * dy, cy1 = cy0 + dy;
            float v0 = isWall ? (1.f - cy0 / ceilH) : (1.f - static_cast<float>(iy) / ny);
            float v1 = isWall ? (1.f - cy1 / ceilH) : (1.f - static_cast<float>(iy + 1) / ny);
            for (int iz = 0; iz < nz; ++iz) {
                float cz0 = z + iz * dz, cz1 = cz0 + dz;
                float u0 = isWall ? (cz0 / ceilH) : (static_cast<float>(iz) / nz);
                float u1 = isWall ? (cz1 / ceilH) : (static_cast<float>(iz + 1) / nz);
                pushQuad({x, cy0, cz0, -1,0,0, u0,v0}, {x, cy0, cz1, -1,0,0, u1,v0},
                         {x, cy1, cz1, -1,0,0, u1,v1}, {x, cy1, cz0, -1,0,0, u0,v1});
            }
        }
        for (int iy = 0; iy < ny; ++iy) {
            float cy0 = y + iy * dy, cy1 = cy0 + dy;
            float v0 = isWall ? (1.f - cy0 / ceilH) : (1.f - static_cast<float>(iy) / ny);
            float v1 = isWall ? (1.f - cy1 / ceilH) : (1.f - static_cast<float>(iy + 1) / ny);
            for (int iz = 0; iz < nz; ++iz) {
                float cz0 = z + iz * dz, cz1 = cz0 + dz;
                float u0 = isWall ? (cz1 / ceilH) : (static_cast<float>(iz + 1) / nz);
                float u1 = isWall ? (cz0 / ceilH) : (static_cast<float>(iz) / nz);
                pushQuad({x1, cy0, cz1, 1,0,0, u0,v0}, {x1, cy0, cz0, 1,0,0, u1,v0},
                         {x1, cy1, cz0, 1,0,0, u1,v1}, {x1, cy1, cz1, 1,0,0, u0,v1});
            }
        }
        for (int iz = 0; iz < nz; ++iz) {
            float cz0 = z + iz * dz, cz1 = cz0 + dz;
            for (int ix = 0; ix < nx; ++ix) {
                float cx0 = x + ix * dx, cx1 = cx0 + dx;
                pushQuad({cx0, y1, cz1, 0,1,0, 0,1}, {cx1, y1, cz1, 0,1,0, 1,1},
                         {cx1, y1, cz0, 0,1,0, 1,0}, {cx0, y1, cz0, 0,1,0, 0,0});
            }
        }
    };
    for (const auto& b : boxes) {
        int k = (b.texKind >= 0 && b.texKind < 6) ? b.texKind : 0;
        appendBox(k, b);
    }
    for (int k = 0; k < 6; ++k) {
        if (!s_boxBatches[k].verts.empty()) {
            s_boxBatches[k].vbo = 0; // client-side batched array
            if (s_boxBatches[k].vbo != 0) {
                glBindBuffer(GL_ARRAY_BUFFER, s_boxBatches[k].vbo);
                glBufferData(GL_ARRAY_BUFFER,
                             static_cast<GLsizeiptr>(s_boxBatches[k].verts.size() * sizeof(WorldMeshVert)),
                             s_boxBatches[k].verts.data(), GL_STATIC_DRAW);
                glBindBuffer(GL_ARRAY_BUFFER, 0);
                if (glGetError() != GL_NO_ERROR) {
                    glDeleteBuffers(1, &s_boxBatches[k].vbo);
                    s_boxBatches[k].vbo = 0;
                }
            }
        }
    }
}
} // namespace
#endif

void WorldMap::prewarmFloorCeilingGpu() const {
#if defined(__ANDROID__) || defined(FNN_USE_GLES)
    ensureFloorVbo();
    ensureCeilVbo(kCeilingH);
#endif
}

void WorldMap::prewarmBoxesGpu() const {
#if defined(__ANDROID__) || defined(FNN_USE_GLES)
    ensureBoxBatches(boxes_, kCeilingH);
#endif
}

void WorldMap::prewarmPropsGpu() const {
    if (batteryModelLoaded_) batteryModel_.prewarmGpu();
}

void WorldMap::renderFloorOnly(float alpha) const {
    glColor4f(1.f, 1.f, 1.f, alpha);
    const int maxX = 42;
    const int maxZ = 39;

    sf::Texture::bind(&texFloor_);
#if defined(__ANDROID__) || defined(FNN_USE_GLES)
    ensureFloorVbo();
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    if (s_floorVbo != 0) {
        glBindBuffer(GL_ARRAY_BUFFER, s_floorVbo);
        glVertexPointer(3, GL_FLOAT, sizeof(WorldMeshVert), reinterpret_cast<const void*>(0));
        glNormalPointer(GL_FLOAT, sizeof(WorldMeshVert), reinterpret_cast<const void*>(3 * sizeof(float)));
        glTexCoordPointer(2, GL_FLOAT, sizeof(WorldMeshVert), reinterpret_cast<const void*>(6 * sizeof(float)));
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(s_floorVerts.size()));
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    } else {
        const auto* base = s_floorVerts.data();
        glVertexPointer(3, GL_FLOAT, sizeof(WorldMeshVert), &base->x);
        glNormalPointer(GL_FLOAT, sizeof(WorldMeshVert), &base->nx);
        glTexCoordPointer(2, GL_FLOAT, sizeof(WorldMeshVert), &base->u);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(s_floorVerts.size()));
    }
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
#else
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
#endif
    glColor4f(1.f, 1.f, 1.f, 1.f);
}

bool WorldMap::raycastHit(sf::Vector3f origin, sf::Vector3f dir, float maxDist, sf::Vector3f& outHit) const {
    const float step = 0.28f;
    sf::Vector3f prev = origin;
    for (float d = 0.45f; d <= maxDist; d += step) {
        sf::Vector3f p{origin.x + dir.x * d, origin.y + dir.y * d, origin.z + dir.z * d};
        if (p.y <= 0.04f || p.y >= kCeilingH - 0.04f) {
            outHit = prev;
            return true;
        }
        for (const auto& b : boxes_) {
            if (!b.solid) continue;
            if (p.x >= b.x && p.x <= b.x + b.sx &&
                p.y >= b.y && p.y <= b.y + b.sy &&
                p.z >= b.z && p.z <= b.z + b.sz) {
                outHit = prev;
                return true;
            }
        }
        for (const auto& dr : doors_) {
            if (dr.anim > 0.35f &&
                p.x >= dr.x - 0.24f && p.x <= dr.x + 0.24f &&
                p.y >= 0.f && p.y <= kDoorH &&
                p.z >= dr.z - dr.width * 0.5f && p.z <= dr.z + dr.width * 0.5f) {
                outHit = prev;
                return true;
            }
        }
        prev = p;
    }
    return false;
}

void WorldMap::render3D(float timeSec, float musicBoxLevel, bool, bool powerOutage, int installedBatteries, bool drawFloor) const {
    glColor3f(1.f, 1.f, 1.f);

    const int maxX = 42;
    const int maxZ = 39;

    if (drawFloor) {
        renderFloorOnly(1.0f);
    }

    sf::Texture::bind(&texCeiling_);
#if defined(__ANDROID__) || defined(FNN_USE_GLES)
    {
        ensureCeilVbo(kCeilingH);
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_NORMAL_ARRAY);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        if (s_ceilVbo != 0) {
            glBindBuffer(GL_ARRAY_BUFFER, s_ceilVbo);
            glVertexPointer(3, GL_FLOAT, sizeof(WorldMeshVert), reinterpret_cast<const void*>(0));
            glNormalPointer(GL_FLOAT, sizeof(WorldMeshVert), reinterpret_cast<const void*>(3 * sizeof(float)));
            glTexCoordPointer(2, GL_FLOAT, sizeof(WorldMeshVert), reinterpret_cast<const void*>(6 * sizeof(float)));
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(s_ceilVerts.size()));
            glBindBuffer(GL_ARRAY_BUFFER, 0);
        } else {
            const auto* base = s_ceilVerts.data();
            glVertexPointer(3, GL_FLOAT, sizeof(WorldMeshVert), &base->x);
            glNormalPointer(GL_FLOAT, sizeof(WorldMeshVert), &base->nx);
            glTexCoordPointer(2, GL_FLOAT, sizeof(WorldMeshVert), &base->u);
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(s_ceilVerts.size()));
        }
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisableClientState(GL_NORMAL_ARRAY);
        glDisableClientState(GL_VERTEX_ARRAY);
    }
#else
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
#endif

    const float matteSpec[4] = {0.04f, 0.04f, 0.04f, 1.f};
    const float woodSpec[4]  = {0.14f, 0.13f, 0.12f, 1.f};
    const float metalSpec[4] = {0.58f, 0.60f, 0.65f, 1.f};

    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, matteSpec);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 6.f);

#if defined(__ANDROID__) || defined(FNN_USE_GLES)
    {
        ensureBoxBatches(boxes_, kCeilingH);
        const sf::Texture* textures[6] = {
            &texWall_, &texCurtain_, &texStage_, &texDoor_, &texTablecloth_, &texPoster_
        };
        glEnable(GL_TEXTURE_2D);
        glColor4f(1.f, 1.f, 1.f, 1.f);
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_NORMAL_ARRAY);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        for (int k = 0; k < 6; ++k) {
            if (s_boxBatches[k].verts.empty()) continue;
            if (k == 3) {
                glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, metalSpec);
                glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 56.f);
            } else if (k == 2) {
                glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, woodSpec);
                glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 16.f);
            } else {
                glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, matteSpec);
                glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 6.f);
            }
            sf::Texture::bind(textures[k]);
            if (s_boxBatches[k].vbo != 0) {
                glBindBuffer(GL_ARRAY_BUFFER, s_boxBatches[k].vbo);
                glVertexPointer(3, GL_FLOAT, sizeof(WorldMeshVert), reinterpret_cast<const void*>(0));
                glNormalPointer(GL_FLOAT, sizeof(WorldMeshVert), reinterpret_cast<const void*>(3 * sizeof(float)));
                glTexCoordPointer(2, GL_FLOAT, sizeof(WorldMeshVert), reinterpret_cast<const void*>(6 * sizeof(float)));
                glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(s_boxBatches[k].verts.size()));
                glBindBuffer(GL_ARRAY_BUFFER, 0);
            } else {
                const auto* base = s_boxBatches[k].verts.data();
                glVertexPointer(3, GL_FLOAT, sizeof(WorldMeshVert), &base->x);
                glNormalPointer(GL_FLOAT, sizeof(WorldMeshVert), &base->nx);
                glTexCoordPointer(2, GL_FLOAT, sizeof(WorldMeshVert), &base->u);
                glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(s_boxBatches[k].verts.size()));
            }
        }
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisableClientState(GL_NORMAL_ARRAY);
        glDisableClientState(GL_VERTEX_ARRAY);
    }
#else
    for (const auto& b : boxes_) {
        const sf::Texture* tex = &texWall_;
        if (b.texKind == 1) tex = &texCurtain_;
        else if (b.texKind == 2) tex = &texStage_;
        else if (b.texKind == 3) tex = &texDoor_;
        else if (b.texKind == 4) tex = &texTablecloth_;
        else if (b.texKind == 5) tex = &texPoster_;
        if (b.texKind == 3) {
            glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, metalSpec);
            glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 56.f);
        } else if (b.texKind == 2) {
            glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, woodSpec);
            glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 16.f);
        } else {
            glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, matteSpec);
            glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 6.f);
        }
        drawTexturedBox(b.x, b.y, b.z, b.sx, b.sy, b.sz, *tex, (b.texKind == 0));
    }
#endif

    // Dynamic Pirate Cove Curtains (z=11.6..14.2 at x=5.82) + top header wall to ceiling
    {
        glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, matteSpec);
        glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 6.f);
        float halfSpan = 1.35f;
        float panelW = std::max(0.20f, halfSpan * (1.f - curtainOpenAnim_));
        drawTexturedBox(5.78f, 0.f, 11.55f, 0.14f, kDoorH, panelW, texCurtain_);
        drawTexturedBox(5.78f, 0.f, 14.25f - panelW, 0.14f, kDoorH, panelW, texCurtain_);
    }

    // Framed Two-Men Photo above Security Office Desk (1:1 aspect ratio, un-tiled)
    {
        drawTexturedBox(14.37f, 1.37f, 25.00f, 1.26f, 1.26f, 0.03f, texStage_);
        glColor3f(1.f, 1.f, 1.f);
        sf::Texture::bind(&texOfficePhoto_);
        glBegin(GL_QUADS);
        glNormal3f(0.f, 0.f, 1.f);
        glTexCoord2f(0.f, 1.f); glVertex3f(14.425f, 1.425f, 25.035f);
        glTexCoord2f(1.f, 1.f); glVertex3f(15.575f, 1.425f, 25.035f);
        glTexCoord2f(1.f, 0.f); glVertex3f(15.575f, 2.575f, 25.035f);
        glTexCoord2f(0.f, 0.f); glVertex3f(14.425f, 2.575f, 25.035f);
        glEnd();
    }

    // Decorative monitor screen glass on Office desk
    {
        glDisable(GL_TEXTURE_2D);
        float zeroEmit[4] = {0.f, 0.f, 0.f, 1.f};
        float scrEmit[4] = {
            powerOutage ? 0.0f : 0.04f,
            powerOutage ? 0.0f : 0.07f,
            powerOutage ? 0.0f : 0.06f,
            1.f
        };
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, scrEmit);
        glColor3f(powerOutage ? 0.04f : 0.08f, powerOutage ? 0.04f : 0.13f, powerOutage ? 0.05f : 0.11f);
        glBegin(GL_QUADS);
        glNormal3f(0.f, 0.f, 1.f);
        glVertex3f(14.69f, 1.02f, 25.785f);
        glVertex3f(15.31f, 1.02f, 25.785f);
        glVertex3f(15.31f, 1.38f, 25.785f);
        glVertex3f(14.69f, 1.38f, 25.785f);
        glEnd();
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zeroEmit);
        glColor3f(1.f, 1.f, 1.f);
        glEnable(GL_TEXTURE_2D);
    }

    // Blast Doors + Steel Architectural Door Frames + Wall-Mounted Control Panels
    for (const auto& d : doors_) {
        glColor3f(1.f, 1.f, 1.f);
        const float zMin = d.z - d.width * 0.5f;
        const float zMax = d.z + d.width * 0.5f;
        const bool isLeft = (d.x < 15.f);

        // Structural steel door frame (north jamb, south jamb, lintel header, inner trim)
        glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, metalSpec);
        glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 60.f);
        drawTexturedBox(d.x - 0.19f, 0.f, zMin - 0.14f, 0.38f, kDoorH, 0.15f, texDoor_);
        drawTexturedBox(d.x - 0.19f, 0.f, zMax - 0.01f, 0.38f, kDoorH, 0.15f, texDoor_);
        drawTexturedBox(d.x - 0.21f, kDoorH, zMin - 0.16f, 0.42f, 0.24f, d.width + 0.32f, texDoor_);
        drawTexturedBox(d.x - 0.22f, 0.f, zMin - 0.02f, 0.44f, 0.03f, d.width + 0.04f, texDoor_);

        if (d.anim > 0.01f) {
            float h = kDoorH * d.anim;
            drawTexturedBox(d.x - 0.14f, kDoorH - h, zMin, 0.28f, h, d.width, texDoor_);
        }

        // Wall-mounted steel control panel anchored flush onto interior Office wall
        const float wallInnerX = isLeft ? 12.10f : 17.90f;
        const float boxX = isLeft ? wallInnerX : (wallInnerX - 0.08f);
        const float panelZ = zMax + 0.26f;
        // Main housing box & top/bottom structural brackets
        drawTexturedBox(boxX, 1.04f, panelZ, 0.08f, 0.64f, 0.38f, texDoor_);
        drawTexturedBox(isLeft ? wallInnerX : (wallInnerX - 0.095f), 1.66f, panelZ - 0.02f, 0.095f, 0.04f, 0.42f, texDoor_);
        drawTexturedBox(isLeft ? wallInnerX : (wallInnerX - 0.095f), 1.01f, panelZ - 0.02f, 0.095f, 0.04f, 0.42f, texDoor_);

        // Illuminated physical push-button & status LED on panel face
        glDisable(GL_TEXTURE_2D);
        float zeroEmit[4] = {0.f, 0.f, 0.f, 1.f};
        float emitD[4] = {
            powerOutage ? 0.04f : (d.closed ? 0.95f : 0.10f),
            powerOutage ? 0.04f : (d.closed ? 0.10f : 0.92f),
            powerOutage ? 0.04f : 0.14f,
            1.f
        };
        float faceX = isLeft ? (wallInnerX + 0.085f) : (wallInnerX - 0.085f);
        float btnDepth = isLeft ? 0.028f : -0.028f;
        float nrmX = isLeft ? 1.f : -1.f;

        // Recessed button bezel (dark metallic border)
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zeroEmit);
        glColor3f(0.14f, 0.14f, 0.16f);
        glBegin(GL_QUADS);
        glNormal3f(nrmX, 0.f, 0.f);
        glVertex3f(faceX, 1.15f, panelZ + 0.06f);
        glVertex3f(faceX, 1.15f, panelZ + 0.32f);
        glVertex3f(faceX, 1.47f, panelZ + 0.32f);
        glVertex3f(faceX, 1.47f, panelZ + 0.06f);
        glEnd();

        // Physical glowing button cap protruding slightly from bezel
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, emitD);
        glColor3f(emitD[0], emitD[1], emitD[2]);
        float btnX = faceX + btnDepth;
        float bz0 = panelZ + 0.09f, bz1 = panelZ + 0.29f;
        float by0 = 1.18f, by1 = 1.44f;
        glBegin(GL_QUADS);
        // Front face
        glNormal3f(nrmX, 0.f, 0.f);
        glVertex3f(btnX, by0, bz0); glVertex3f(btnX, by0, bz1);
        glVertex3f(btnX, by1, bz1); glVertex3f(btnX, by1, bz0);
        // Side caps
        glVertex3f(faceX, by0, bz0); glVertex3f(btnX, by0, bz0);
        glVertex3f(btnX, by1, bz0); glVertex3f(faceX, by1, bz0);
        glVertex3f(faceX, by0, bz1); glVertex3f(btnX, by0, bz1);
        glVertex3f(btnX, by1, bz1); glVertex3f(faceX, by1, bz1);
        glVertex3f(faceX, by1, bz0); glVertex3f(btnX, by1, bz0);
        glVertex3f(btnX, by1, bz1); glVertex3f(faceX, by1, bz1);
        glVertex3f(faceX, by0, bz0); glVertex3f(btnX, by0, bz0);
        glVertex3f(btnX, by0, bz1); glVertex3f(faceX, by0, bz1);
        glEnd();
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zeroEmit);
        glColor3f(1.f, 1.f, 1.f);
        glEnable(GL_TEXTURE_2D);
    }
    (void)musicBoxLevel;

    glDisable(GL_TEXTURE_2D);

    // Fuse Box Details in Power Restoration Room (matching image_ddfbff.png)
    {
        float fbx = 15.0f, fbz = 36.85f;
        // Beacon on top (Green when powered, pulsing Red when power is out!)
        float pulse = 0.5f + 0.5f * std::sin(timeSec * 6.f);
        float beacon[4] = {
            powerOutage ? (0.85f + 0.15f * pulse) : 0.12f,
            powerOutage ? 0.06f : 0.98f,
            0.12f,
            1.f
        };
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, beacon);
        glColor3f(beacon[0], beacon[1], beacon[2]);
        glBegin(GL_QUADS);
        glVertex3f(fbx - 0.14f, 1.56f, fbz + 0.12f); glVertex3f(fbx + 0.14f, 1.56f, fbz + 0.12f);
        glVertex3f(fbx + 0.14f, 1.78f, fbz + 0.12f); glVertex3f(fbx - 0.14f, 1.78f, fbz + 0.12f);
        glEnd();

        // Yellow warning triangle on front panel
        float warn[4] = {0.95f, 0.78f, 0.12f, 1.f};
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, warn);
        glColor3f(0.95f, 0.78f, 0.12f);
        glBegin(GL_TRIANGLES);
        glVertex3f(fbx - 0.24f, 0.88f, fbz - 0.02f);
        glVertex3f(fbx + 0.24f, 0.88f, fbz - 0.02f);
        glVertex3f(fbx, 1.32f, fbz - 0.02f);
        glEnd();

        // Lever on right side of fuse box
        float zero[4] = {0.f, 0.f, 0.f, 1.f};
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zero);
        glColor3f(0.18f, 0.18f, 0.20f);
        float leverY = powerOutage ? 0.72f : 1.38f;
        glBegin(GL_QUADS);
        glVertex3f(fbx + 0.56f, 1.05f, fbz + 0.20f);
        glVertex3f(fbx + 0.64f, 1.05f, fbz + 0.20f);
        glVertex3f(fbx + 0.64f, leverY, fbz + 0.20f);
        glVertex3f(fbx + 0.56f, leverY, fbz + 0.20f);
        glEnd();

        // 3 Battery Slot indicators (green if installed, dark red if empty)
        for (int s = 0; s < 3; ++s) {
            float sx = fbx - 0.30f + static_cast<float>(s) * 0.30f;
            bool filled = (s < installedBatteries) || !powerOutage;
            float sCol[4] = {filled ? 0.15f : 0.55f, filled ? 0.92f : 0.10f, 0.12f, 1.f};
            glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, sCol);
            glColor3f(sCol[0], sCol[1], sCol[2]);
            glBegin(GL_QUADS);
            glVertex3f(sx - 0.07f, 0.56f, fbz - 0.02f);
            glVertex3f(sx + 0.07f, 0.56f, fbz - 0.02f);
            glVertex3f(sx + 0.07f, 0.72f, fbz - 0.02f);
            glVertex3f(sx - 0.07f, 0.72f, fbz - 0.02f);
            glEnd();
            if (filled && batteryModelLoaded_) {
                glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zero);
                glPushMatrix();
                glTranslatef(sx, 0.34f, fbz - 0.12f);
                batteryModel_.renderProp(0.70f);
                glPopMatrix();
                glDisable(GL_TEXTURE_2D);
            }
        }
    }

    // 3 Collectible Battery Models in the pizzeria
    float bob = std::sin(timeSec * 3.5f) * 0.04f;
    float zero[4] = {0.f, 0.f, 0.f, 1.f};
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zero);
    for (const auto& b : batteries_) {
        if (b.collected) continue;
        if (batteryModelLoaded_) {
            float bEmit[4] = {0.10f, 0.32f, 0.12f, 1.f};
            glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, bEmit);
            glPushMatrix();
            glTranslatef(b.x, 0.35f + bob, b.z);
            glRotatef(timeSec * 38.f, 0.f, 1.f, 0.f);
            batteryModel_.renderProp(1.25f);
            glPopMatrix();
            glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zero);
        } else {
            glDisable(GL_TEXTURE_2D);
            float fCol[4] = {0.25f, 0.90f, 0.35f, 1.f};
            glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, fCol);
            glColor3f(0.25f, 0.90f, 0.35f);
            glBegin(GL_QUADS);
            glVertex3f(b.x - 0.12f, 0.5f + bob, b.z + 0.12f);
            glVertex3f(b.x + 0.12f, 0.5f + bob, b.z + 0.12f);
            glVertex3f(b.x + 0.12f, 0.8f + bob, b.z + 0.12f);
            glVertex3f(b.x - 0.12f, 0.8f + bob, b.z + 0.12f);
            glEnd();
        }
    }
    // Collectible Flashlight Batteries (spawned every 180s)
    for (const auto& b : flashlightBatteries_) {
        if (b.collected) continue;
        if (batteryModelLoaded_) {
            float fEmit[4] = {0.14f, 0.28f, 0.42f, 1.f};
            glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, fEmit);
            glPushMatrix();
            glTranslatef(b.x, 0.35f + bob, b.z);
            glRotatef(-timeSec * 42.f, 0.f, 1.f, 0.f);
            batteryModel_.renderProp(1.25f);
            glPopMatrix();
            glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zero);
        } else {
            glDisable(GL_TEXTURE_2D);
            float fCol[4] = {0.25f, 0.72f, 0.95f, 1.f};
            glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, fCol);
            glColor3f(0.25f, 0.72f, 0.95f);
            glBegin(GL_QUADS);
            glVertex3f(b.x - 0.12f, 0.5f + bob, b.z + 0.12f);
            glVertex3f(b.x + 0.12f, 0.5f + bob, b.z + 0.12f);
            glVertex3f(b.x + 0.12f, 0.8f + bob, b.z + 0.12f);
            glVertex3f(b.x - 0.12f, 0.8f + bob, b.z + 0.12f);
            glEnd();
        }
    }
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zero);
    glEnable(GL_TEXTURE_2D);
}

} // namespace fnn
