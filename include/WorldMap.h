#pragma once

#include <SFML/Graphics.hpp>
#include <string>
#include <vector>

namespace fnn {

struct Box3D {
    float x, y, z;
    float sx, sy, sz;
    int texKind; // 0=wall, 1=curtain, 2=stage_wood, 3=door_steel, 4=tablecloth, 5=poster
    bool solid = true;
};

struct BlastDoor {
    float x, z;
    float width;
    bool closed = false;
    float anim = 0.f;
    std::string sideName;
};

struct FusePickup {
    float x, z;
    bool collected = false;
    float respawnTimer = 0.f;
    std::string roomName;
};

class WorldMap {
public:
    static constexpr float kMapScale = 1.24f;
    static constexpr float kCeilingH = 4.10f;
    static constexpr float kDoorH = 3.55f;

    bool loadTextures(const std::string& texDir);
    void buildFNAF1Pizzeria();

    void resolveCollision(float& x, float& z, float radius) const;
    bool hasLineOfSight(float x1, float z1, float x2, float z2) const;

    void update(float dt);
    void render3D(float timeSec, float musicBoxLevel, bool flashlightOn) const;

    std::vector<BlastDoor>& getDoors() { return doors_; }
    const std::vector<BlastDoor>& getDoors() const { return doors_; }
    sf::Vector2f getPlayerSpawn() const { return {11.80f * kMapScale, 20.90f * kMapScale}; }
    sf::Vector2f getOfficeCenter() const { return {11.80f * kMapScale, 20.80f * kMapScale}; }
    sf::Vector2f getDeskPos() const { return {11.80f * kMapScale, 19.35f * kMapScale}; }
    sf::Vector2f getFuseBoxPos() const { return {12.95f * kMapScale, 22.35f * kMapScale}; }
    sf::Vector2f getMusicBoxPos() const { return {10.75f * kMapScale, 19.35f * kMapScale}; }
    std::vector<FusePickup>& getFuses() { return fuses_; }

private:
    std::vector<Box3D> boxes_;
    std::vector<BlastDoor> doors_;
    std::vector<FusePickup> fuses_;

    sf::Texture texFloor_;
    sf::Texture texWall_;
    sf::Texture texCeiling_;
    sf::Texture texCurtain_;
    sf::Texture texStage_;
    sf::Texture texDoor_;
    sf::Texture texTablecloth_;
    sf::Texture texPoster_;

    void addBox(float x, float y, float z, float sx, float sy, float sz, int texKind, bool solid = true);
    void addWallSegment(float x1, float z1, float x2, float z2, int texKind = 0);
    void addDetailedTable(float cx, float cz);
    void drawTexturedBox(float x, float y, float z, float sx, float sy, float sz, const sf::Texture& tex) const;
};

} // namespace fnn
