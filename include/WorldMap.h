#pragma once

#include "ObjModel.h"
#include <SFML/Graphics.hpp>
#include <array>
#include <random>
#include <string>
#include <vector>

namespace fnn {

struct Box3D {
    float x, y, z;
    float sx, sy, sz;
    int texKind; // 0=wall, 1=curtain, 2=stage_wood, 3=door_steel, 4=tablecloth, 5=poster, 6=metal_prop, 7=kitchen_steel, 8=cardboard, 9=wet_floor, 10=pizza_box, 11=counter_granite
    bool solid = true;       // blocks both Player and Animatronics
    bool playerOnly = false; // blocks Player physically without snagging Animatronic NavMesh paths
    bool invisible = false;  // collider-only AABB backing real 3D ObjModel props
};

struct PropInstance {
    int propId = 0;
    float x = 0.f, y = 0.f, z = 0.f;
    float yawDeg = 0.f;
    float pitchDeg = 0.f;
    float sx = 1.f, sy = 1.f, sz = 1.f;
    bool alphaBlend = false;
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
    float y = 0.35f; // Resting surface height (shelves, workbenches, counters, crates — never floating!)
};

struct NavNode {
    sf::Vector2f pos;
    std::vector<int> neighbors;
};

struct WorldVertex {
    float x, y, z;
    float u, v;
    float nx, ny, nz;
    float r, g, b, a;
};

struct WorldVboBatch {
    int texKind = 0; // 0=wall,1=curtain,2=stage,3=door,4=tablecloth,5=poster,6=floor,7=ceiling,8=office_photo
    std::vector<WorldVertex> vertices;
    mutable unsigned int vboId = 0;
    mutable unsigned int vboEpoch = 0;
    mutable size_t vboVertexCount = 0;
};

class WorldMap {
public:
    static constexpr float kCeilingH = 4.50f;
    static constexpr float kDoorH = 3.90f;

    ~WorldMap();

    bool loadTextures(const std::string& texDir);
    bool loadPropModels(const std::string& modelDir);
    void buildFNAF1Pizzeria();
    void applyAnisotropy(float maxAniso) const;
    static void bumpContextEpoch();
    static void bindWhiteTexture();

    void resolveCollision(float& x, float& z, float radius, bool isPlayer = false) const;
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
    float getCurtainOpenAnim() const { return curtainOpenAnim_; }
    float getCurtainPanelWidth() const { return std::max(0.20f, 1.35f * (1.f - curtainOpenAnim_)); }
    bool isCurtainPassable() const { return curtainOpenAnim_ >= 0.62f; }
    void renderFloorOnly(float alpha = 1.0f, bool preserveVertexColor = false) const;
    void render3D(float timeSec, float musicBoxLevel, bool flashlightOn, bool powerOutage, int installedBatteries, bool drawFloor = true, bool specularSheen = true, const sf::Vector3f* cullCamPos = nullptr, float cullCamYawDeg = 0.f, float maxPropDist = 999.f) const;
    void renderAtmosphericOverlays(float timeSec, sf::Vector3f camPos, sf::Vector3f flashlightDir, bool flashlightOn, bool powerOutage) const;
    void renderShadowGeometry() const;
    bool raycastHit(sf::Vector3f origin, sf::Vector3f dir, float maxDist, sf::Vector3f& outHit) const;

    std::vector<BlastDoor>& getDoors() { return doors_; }
    const std::vector<BlastDoor>& getDoors() const { return doors_; }
    sf::Vector3f getDoorPanelPos(size_t idx) const;
    sf::Vector2f getPlayerSpawn() const { return {15.0f, 28.2f}; }
    sf::Vector2f getOfficeCenter() const { return {15.0f, 28.2f}; }
    sf::Vector2f getDeskPos() const { return {15.0f, 26.2f}; }
    sf::Vector2f getFuseBoxPos() const { return {15.0f, 36.4f}; }
    sf::Vector2f getMusicBoxPos() const { return {13.3f, 26.2f}; }
    // Restrooms real-time planar mirror bounds (North wall above vanity counter, facing +Z)
    static constexpr float kMirrorMinX = 27.82f;
    static constexpr float kMirrorMaxX = 31.38f;
    static constexpr float kMirrorMinY = 1.06f;
    static constexpr float kMirrorMaxY = 2.14f;
    static constexpr float kMirrorPlaneZ = 9.235f;
    std::vector<BatteryPickup>& getBatteries() { return batteries_; }
    const std::vector<BatteryPickup>& getBatteries() const { return batteries_; }

private:
    enum PropId : int {
        PropWireSpanLong = 0,
        PropWireSpanMed,
        PropWireWallDrape,
        PropWireShortHook,
        PropWireDropCorner,
        PropWireClusterLoom,
        PropVentPanel,
        PropPartyCupPink,
        PropPartyCupAlt1,
        PropPartyCupAlt2,
        PropPartyPlate1,
        PropPartyPlate2,
        PropPartyPlate3,
        PropPartySaucer1,
        PropPartySaucer2,
        PropPartyHat1,
        PropPartyHat2,
        PropPartyHat3,
        PropPartyNapkins,
        PropPartyGiftBox1,
        PropPartyGiftBox2,
        PropMaintPanel,
        PropVendingA,
        PropVendingB,
        PropVendingC,
        PropBallPitDeluxe,
        PropBallPitDiscount,
        PropCrtTvMarty,
        PropCrtTvFizz,
        PropCrtTvLally,
        PropSponsorPoster1,
        PropSponsorPoster2,
        PropSponsorPoster3,
        PropSponsorCutout1,
        PropDrawing0,
        PropDrawing1,
        PropDrawing2,
        PropDrawing3,
        PropDrawing4,
        PropDrawing5,
        PropCoveLamps,
        PropDeskFan,
        PropKitchenStove,
        PropKitchenFridge,
        PropDiningTable,
        PropBlackboardMenu,
        PropCobweb,
        PropFnafPoster1,
        PropCeilingLamp,
        PropToilet,
        PropWetFloorSign,
        PropKuromi,
        PropCount
    };

    struct WaterPuddle {
        float x, z;
        float rx, rz;
        float seed;
    };

    struct VentSmokeEmitter {
        float x, y, z;
        float dirX, dirZ;
        float phase;
    };

    std::vector<Box3D> boxes_;
    std::vector<BlastDoor> doors_;
    std::vector<BatteryPickup> batteries_;
    std::vector<BatteryPickup> flashlightBatteries_;
    std::vector<NavNode> navNodes_;
    std::vector<PropInstance> propInstances_;
    std::vector<WaterPuddle> waterPuddles_;
    std::vector<VentSmokeEmitter> ventSmokes_;
    ObjModel batteryModel_;
    bool batteryModelLoaded_ = false;
    std::array<ObjModel, PropCount> propModels_;
    std::array<bool, PropCount> propLoaded_{};

    float curtainOpenAnim_ = 0.f; // 0.0 (Stage 1 closed), 0.28 (Stage 2), 0.90 (Stage 3/4 open)

    sf::Texture texFloor_;
    sf::Texture texWall_;
    sf::Texture texCeiling_;
    sf::Texture texCurtain_;
    sf::Texture texStage_;
    sf::Texture texDoor_;
    sf::Texture texMetalProp_;
    sf::Texture texKitchenSteel_;
    sf::Texture texCardboard_;
    sf::Texture texWetFloor_;
    sf::Texture texPizzaBox_;
    sf::Texture texCounterGranite_;
    sf::Texture texMirror_;
    sf::Texture texVentSmoke_;
    sf::Texture texTablecloth_;
    sf::Texture texPoster_;
    sf::Texture texOfficePhoto_;
    std::vector<int> recentFuseSpots_;
    int lastFlashlightSpot_ = -1;

    WorldVboBatch floorBatch_;
    WorldVboBatch ceilingBatch_;
    std::vector<WorldVboBatch> staticBatches_;

    void addBox(float x, float y, float z, float sx, float sy, float sz, int texKind, bool solid = true, bool playerOnly = false, bool invisible = false);
    void addCollider(float x, float y, float z, float sx, float sy, float sz, bool playerOnly = false);
    void addProp(int propId, float x, float y, float z, float yawDeg = 0.f,
                 float sx = 1.f, float sy = 1.f, float sz = 1.f,
                 float pitchDeg = 0.f, bool alphaBlend = false);
    void populatePizzeriaProps();
    void renderFuseCartridge(float x, float y, float z, float yawDeg, bool installed, bool glowing, float timeSec) const;
    void addWallSegment(float x1, float z1, float x2, float z2, int texKind = 0);
    void addWallPoster(float wallX, float wallZ, int normalX, int normalZ, float yBottom, float width, float height, int texKind = 5);
    void addDetailedTable(float cx, float cz);
    void addArcadeCabinet(float x, float z, bool faceSouth);
    void addBathroomStall(float x, float z, float w, float d, bool doorEast);
    void buildNavGraph();
    void buildStaticMeshCache();
    void ensureBatchVBO(const WorldVboBatch& batch) const;
    void drawBatch(const WorldVboBatch& batch, bool useVertexColor) const;
    void releaseVBOs();
    float computeFloorAO(float x, float z) const;
    void appendTexturedBox(std::vector<WorldVertex>& out, float x, float y, float z, float sx, float sy, float sz, int texKind) const;
    void appendSetDressingGeometry();
    void drawTexturedBox(float x, float y, float z, float sx, float sy, float sz, const sf::Texture& tex) const;
};

} // namespace fnn
