#pragma once

#include "ObjModel.h"
#include <SFML/Graphics.hpp>
#include <random>
#include <string>
#include <vector>

namespace fnn {

struct Box3D {
    float x, y, z;
    float sx, sy, sz;
    int texKind; // 0=wall, 1=curtain, 2=stage_wood, 3=door_steel, 4=tablecloth, 5=poster
    bool solid = true;
};

enum class DoorState {
    Open = 0,
    Closing,
    Closed,
    Opening
};

struct BlastDoor {
    float x, z;
    float width;
    bool closed = false;
    DoorState state = DoorState::Open;
    float anim = 0.f;
    std::string sideName;
};

struct BatteryPickup {
    float x, z;
    bool collected = false;
    std::string roomName;
};

struct NavNode {
    sf::Vector2f pos;
    std::vector<int> neighbors;
};

class WorldMap {
public:
    static constexpr float kCeilingH = 4.50f;
    static constexpr float kDoorH = 3.90f;

    bool loadTextures(const std::string& texDir);
    bool loadPropModels(const std::string& modelDir);
    void buildFNAF1Pizzeria();
    void prewarmFloorCeilingGpu() const;
    void prewarmBoxesGpu() const;
    void prewarmPropsGpu() const;

    void resolveCollision(float& x, float& z, float radius) const;
    bool hasLineOfSight(float x1, float z1, float x2, float z2) const;
    bool hasWalkableLine(float x1, float z1, float x2, float z2) const;
    bool hasClearPath(float x1, float z1, float x2, float z2, float radius) const;
    sf::Vector2f steerAroundObstacles(sf::Vector2f pos, sf::Vector2f target, float radius) const;

    // A* Waypoint Navigation for free-roaming animatronics
    int nearestNavNode(sf::Vector2f pos, float radius = 0.74f) const;
    sf::Vector2f nextNavTarget(sf::Vector2f from, sf::Vector2f goal, float radius = 0.74f) const;
    const std::vector<NavNode>& getNavNodes() const { return navNodes_; }
    std::string getRoomName(sf::Vector2f pos) const;
    bool isPositionClear(sf::Vector2f pos, float radius) const;

    void resetBatteries();
    void clearBatteries();
    void spawnOutageFuses(std::mt19937& rng);

    // Periodic Flashlight Battery pickups
    void clearFlashlightBatteries();
    bool spawnFlashlightBattery(std::mt19937& rng, sf::Vector2f playerPos, float playerYawDeg);
    std::vector<BatteryPickup>& getFlashlightBatteries() { return flashlightBatteries_; }
    const std::vector<BatteryPickup>& getFlashlightBatteries() const { return flashlightBatteries_; }

    void update(float dt, int foxyStage = 1, bool leftDoorAudioPlaying = false, bool rightDoorAudioPlaying = false);
    void renderFloorOnly(float alpha = 1.0f) const;
    void render3D(float timeSec, float musicBoxLevel, bool flashlightOn, bool powerOutage, int installedBatteries, bool drawFloor = true) const;
    bool raycastHit(sf::Vector3f origin, sf::Vector3f dir, float maxDist, sf::Vector3f& outHit) const;

    std::vector<BlastDoor>& getDoors() { return doors_; }
    const std::vector<BlastDoor>& getDoors() const { return doors_; }
    sf::Vector3f getDoorPanelPos(size_t idx) const;
    sf::Vector2f getPlayerSpawn() const { return {15.0f, 28.2f}; }
    sf::Vector2f getOfficeCenter() const { return {15.0f, 28.2f}; }
    sf::Vector2f getDeskPos() const { return {15.0f, 26.2f}; }
    sf::Vector2f getFuseBoxPos() const { return {15.0f, 36.4f}; }
    sf::Vector2f getMusicBoxPos() const { return {13.3f, 26.2f}; }
    std::vector<BatteryPickup>& getBatteries() { return batteries_; }
    const std::vector<BatteryPickup>& getBatteries() const { return batteries_; }

private:
    std::vector<Box3D> boxes_;
    std::vector<BlastDoor> doors_;
    std::vector<BatteryPickup> batteries_;
    std::vector<BatteryPickup> flashlightBatteries_;
    std::vector<NavNode> navNodes_;
    ObjModel batteryModel_;
    bool batteryModelLoaded_ = false;

    float curtainOpenAnim_ = 0.f; // 0.0 (Stage 1 closed), 0.28 (Stage 2), 0.90 (Stage 3/4 open)

    sf::Texture texFloor_;
    sf::Texture texWall_;
    sf::Texture texCeiling_;
    sf::Texture texCurtain_;
    sf::Texture texStage_;
    sf::Texture texDoor_;
    sf::Texture texTablecloth_;
    sf::Texture texPoster_;
    sf::Texture texOfficePhoto_;
    std::vector<int> recentFuseSpots_;
    int lastFlashlightSpot_ = -1;

    void addBox(float x, float y, float z, float sx, float sy, float sz, int texKind, bool solid = true);
    void addWallSegment(float x1, float z1, float x2, float z2, int texKind = 0);
    void addWallPoster(float wallX, float wallZ, int normalX, int normalZ, float yBottom, float width, float height, int texKind = 5);
    void addDetailedTable(float cx, float cz);
    void addArcadeCabinet(float x, float z, bool faceSouth);
    void addBathroomStall(float x, float z, float w, float d, bool doorEast);
    void buildNavGraph();
    void drawTexturedBox(float x, float y, float z, float sx, float sy, float sz, const sf::Texture& tex) const;
};

} // namespace fnn
