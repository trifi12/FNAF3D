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

struct NavNode {
    sf::Vector2f pos;
    std::vector<int> neighbors;
};

class WorldMap {
public:
    static constexpr float kCeilingH = 4.10f;
    static constexpr float kDoorH = 3.55f;

    bool loadTextures(const std::string& texDir);
    void buildFNAF1Pizzeria();

    void resolveCollision(float& x, float& z, float radius) const;
    bool hasLineOfSight(float x1, float z1, float x2, float z2) const;

    // A* Waypoint Navigation for free-roaming animatronics (Foxy & Freddy)
    int nearestNavNode(sf::Vector2f pos) const;
    sf::Vector2f nextNavTarget(sf::Vector2f from, sf::Vector2f goal) const;
    const std::vector<NavNode>& getNavNodes() const { return navNodes_; }

    void update(float dt, int foxyStage = 1);
    void render3D(float timeSec, float musicBoxLevel, bool flashlightOn) const;

    std::vector<BlastDoor>& getDoors() { return doors_; }
    const std::vector<BlastDoor>& getDoors() const { return doors_; }
    sf::Vector2f getPlayerSpawn() const { return {15.0f, 28.2f}; }
    sf::Vector2f getOfficeCenter() const { return {15.0f, 28.2f}; }
    sf::Vector2f getDeskPos() const { return {15.0f, 26.2f}; }
    sf::Vector2f getFuseBoxPos() const { return {17.1f, 30.6f}; }
    sf::Vector2f getMusicBoxPos() const { return {13.3f, 26.2f}; }
    std::vector<FusePickup>& getFuses() { return fuses_; }

private:
    std::vector<Box3D> boxes_;
    std::vector<BlastDoor> doors_;
    std::vector<FusePickup> fuses_;
    std::vector<NavNode> navNodes_;

    float curtainOpenAnim_ = 0.f; // 0.0 (Stage 1 closed), 0.28 (Stage 2), 0.90 (Stage 3/4 open)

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
    // Attach poster/sign/mirror flush against a wall surface (no floating)
    void addWallPoster(float wallX, float wallZ, int normalX, int normalZ, float yBottom, float width, float height, int texKind = 5);
    void addDetailedTable(float cx, float cz);
    void addArcadeCabinet(float x, float z, bool faceSouth);
    void addBathroomStall(float x, float z, float w, float d, bool doorEast);
    void buildNavGraph();
    void drawTexturedBox(float x, float y, float z, float sx, float sy, float sz, const sf::Texture& tex) const;
};

} // namespace fnn
