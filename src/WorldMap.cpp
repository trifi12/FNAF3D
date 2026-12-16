#include "WorldMap.h"
#include "GLCompat.h"

#include <SFML/Window/Context.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <queue>

namespace fnn {

namespace {
constexpr unsigned int kGLArrayBuffer = 0x8892u;
constexpr unsigned int kGLStaticDraw  = 0x88E4u;
constexpr GLenum kGLTextureMaxAnisotropyExt = 0x84FE;
constexpr GLenum kGLMaxTextureMaxAnisotropyExt = 0x84FF;

using PFN_GenBuffers    = void(FNN_GL_API*)(GLsizei, GLuint*);
#if defined(FNN_GLES)
using PFN_BindBuffer    = void(FNN_GL_API*)(GLenum, GLuint);
using PFN_BufferData    = void(FNN_GL_API*)(GLenum, GLsizeiptr, const GLvoid*, GLenum);
#else
using PFN_BindBuffer    = void(FNN_GL_API*)(unsigned int, GLuint);
using PFN_BufferData    = void(FNN_GL_API*)(unsigned int, std::ptrdiff_t, const void*, unsigned int);
#endif
using PFN_DeleteBuffers = void(FNN_GL_API*)(GLsizei, const GLuint*);

unsigned int g_worldContextEpoch = 1;

bool isValidWMProc(sf::GlFunctionPointer fn) {
    auto v = reinterpret_cast<std::uintptr_t>(fn);
    return v > 3u && v != static_cast<std::uintptr_t>(-1);
}

struct WorldGLProcs {
    PFN_GenBuffers    genBuffers = nullptr;
    PFN_BindBuffer    bindBuffer = nullptr;
    PFN_BufferData    bufferData = nullptr;
    PFN_DeleteBuffers deleteBuffers = nullptr;
    unsigned int      epoch = 0;
    bool              supported = false;
    bool              anisoChecked = false;
    bool              anisoSupported = false;
    float             maxAnisoHw = 1.f;
};

WorldGLProcs& getWorldGLProcs() {
    static WorldGLProcs p;
    if (p.epoch != g_worldContextEpoch) {
        p.epoch = g_worldContextEpoch;
#if defined(FNN_GLES)
        p.genBuffers    = &glGenBuffers;
        p.bindBuffer    = &glBindBuffer;
        p.bufferData    = &glBufferData;
        p.deleteBuffers = &glDeleteBuffers;
        p.supported     = true;
#else
        auto fGen  = sf::Context::getFunction("glGenBuffers");
        auto fBind = sf::Context::getFunction("glBindBuffer");
        auto fData = sf::Context::getFunction("glBufferData");
        auto fDel  = sf::Context::getFunction("glDeleteBuffers");
        if (isValidWMProc(fGen) && isValidWMProc(fBind) && isValidWMProc(fData) && isValidWMProc(fDel)) {
            p.genBuffers    = reinterpret_cast<PFN_GenBuffers>(fGen);
            p.bindBuffer    = reinterpret_cast<PFN_BindBuffer>(fBind);
            p.bufferData    = reinterpret_cast<PFN_BufferData>(fData);
            p.deleteBuffers = reinterpret_cast<PFN_DeleteBuffers>(fDel);
            p.supported = true;
        } else {
            p.genBuffers = nullptr;
            p.bindBuffer = nullptr;
            p.bufferData = nullptr;
            p.deleteBuffers = nullptr;
            p.supported = false;
        }
#endif
        p.anisoChecked = false;
        p.anisoSupported = false;
        p.maxAnisoHw = 1.f;
    }
    if (!p.anisoChecked && sf::Context::getActiveContext() != nullptr) {
        p.anisoChecked = true;
        const char* exts = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
        if (exts != nullptr && std::strstr(exts, "GL_EXT_texture_filter_anisotropic") != nullptr) {
            GLfloat maxVal = 1.f;
            glGetFloatv(kGLMaxTextureMaxAnisotropyExt, &maxVal);
            if (maxVal >= 1.f) {
                p.anisoSupported = true;
                p.maxAnisoHw = maxVal;
            }
        }
    }
    return p;
}

void applyAnisoToTexture(const sf::Texture& tex, float maxAniso) {
    if (tex.getSize().x == 0 || tex.getSize().y == 0) return;
    const auto& glp = getWorldGLProcs();
    if (!glp.anisoSupported) return;
    float clamped = std::clamp(maxAniso, 1.f, glp.maxAnisoHw);
    sf::Texture::bind(&tex);
    glTexParameterf(GL_TEXTURE_2D, kGLTextureMaxAnisotropyExt, clamped);
}
bool loadWorldTex(sf::Texture& tex, const std::string& path) {
#if defined(FNN_MOBILE)
    sf::Image img;
    if (!img.loadFromFile(path)) return false;
#if defined(FNN_ANDROID)
    constexpr unsigned int kMaxWorldTexDim = 512u;
#else
    constexpr unsigned int kMaxWorldTexDim = 1024u;
#endif
    while (img.getSize().x > kMaxWorldTexDim || img.getSize().y > kMaxWorldTexDim) {
        const auto sz = img.getSize();
        const unsigned int nw = std::max(1u, sz.x / 2u);
        const unsigned int nh = std::max(1u, sz.y / 2u);
        const std::uint8_t* src = img.getPixelsPtr();
        std::vector<std::uint8_t> dst(static_cast<size_t>(nw) * nh * 4u);
        for (unsigned int y = 0; y < nh; ++y) {
            const unsigned int sy0 = y * 2u;
            const unsigned int sy1 = std::min(sz.y - 1u, sy0 + 1u);
            const std::uint8_t* row0 = src + static_cast<size_t>(sy0) * sz.x * 4u;
            const std::uint8_t* row1 = src + static_cast<size_t>(sy1) * sz.x * 4u;
            std::uint8_t* outRow = dst.data() + static_cast<size_t>(y) * nw * 4u;
            for (unsigned int x = 0; x < nw; ++x) {
                const unsigned int sx0 = x * 2u;
                const unsigned int sx1 = std::min(sz.x - 1u, sx0 + 1u);
                const std::uint8_t* p00 = row0 + static_cast<size_t>(sx0) * 4u;
                const std::uint8_t* p10 = row0 + static_cast<size_t>(sx1) * 4u;
                const std::uint8_t* p01 = row1 + static_cast<size_t>(sx0) * 4u;
                const std::uint8_t* p11 = row1 + static_cast<size_t>(sx1) * 4u;
                outRow[x * 4u + 0u] = static_cast<std::uint8_t>((p00[0] + p10[0] + p01[0] + p11[0] + 2u) >> 2);
                outRow[x * 4u + 1u] = static_cast<std::uint8_t>((p00[1] + p10[1] + p01[1] + p11[1] + 2u) >> 2);
                outRow[x * 4u + 2u] = static_cast<std::uint8_t>((p00[2] + p10[2] + p01[2] + p11[2] + 2u) >> 2);
                outRow[x * 4u + 3u] = static_cast<std::uint8_t>((p00[3] + p10[3] + p01[3] + p11[3] + 2u) >> 2);
            }
        }
        img = sf::Image(sf::Vector2u{nw, nh}, dst.data());
    }
    return tex.loadFromImage(img);
#else
    return tex.loadFromFile(path);
#endif
}
} // namespace

WorldMap::~WorldMap() {
    releaseVBOs();
}

void WorldMap::bumpContextEpoch() {
    ++g_worldContextEpoch;
}

void WorldMap::bindWhiteTexture() {
    static sf::Texture s_whiteTex;
    static bool s_whiteReady = false;
    if (!s_whiteReady) {
        sf::Image img({1u, 1u}, sf::Color::White);
        s_whiteReady = s_whiteTex.loadFromImage(img);
    }
    if (s_whiteReady) {
        sf::Texture::bind(&s_whiteTex);
    }
}

void WorldMap::applyAnisotropy(float maxAniso) const {
    for (const sf::Texture* t : {&texFloor_, &texWall_, &texCeiling_, &texCurtain_, &texStage_,
                                 &texDoor_, &texMetalProp_, &texKitchenSteel_, &texCardboard_,
                                 &texWetFloor_, &texPizzaBox_, &texCounterGranite_, &texMirror_,
                                 &texTablecloth_, &texPoster_, &texOfficePhoto_}) {
        applyAnisoToTexture(*t, maxAniso);
    }
    for (int i = 0; i < PropCount; ++i) {
        if (propLoaded_[static_cast<size_t>(i)]) {
            propModels_[static_cast<size_t>(i)].applyAnisotropy(maxAniso);
        }
    }
    sf::Texture::bind(nullptr);
}

void WorldMap::releaseVBOs() {
    const auto& glp = getWorldGLProcs();
    auto del = [&](WorldVboBatch& b) {
        if (b.vboId != 0 && b.vboEpoch == g_worldContextEpoch &&
            glp.supported && sf::Context::getActiveContext() != nullptr) {
            GLuint id = static_cast<GLuint>(b.vboId);
            glp.deleteBuffers(1, &id);
        }
        b.vboId = 0;
        b.vboEpoch = 0;
        b.vboVertexCount = 0;
    };
    del(floorBatch_);
    del(ceilingBatch_);
    for (auto& b : staticBatches_) del(b);
}

void WorldMap::ensureBatchVBO(const WorldVboBatch& batch) const {
    if (batch.vboEpoch == g_worldContextEpoch || batch.vertices.empty()) return;
    batch.vboEpoch = g_worldContextEpoch;
    batch.vboId = 0;
    batch.vboVertexCount = batch.vertices.size();
    const auto& glp = getWorldGLProcs();
    if (!glp.supported) return;

    while (glGetError() != GL_NO_ERROR) {}
    GLuint id = 0;
    glp.genBuffers(1, &id);
    if (id != 0) {
        glp.bindBuffer(kGLArrayBuffer, id);
        glp.bufferData(kGLArrayBuffer,
                       static_cast<std::ptrdiff_t>(batch.vertices.size() * sizeof(WorldVertex)),
                       batch.vertices.data(),
                       kGLStaticDraw);
        glp.bindBuffer(kGLArrayBuffer, 0);
        if (glGetError() == GL_NO_ERROR) {
            batch.vboId = static_cast<unsigned int>(id);
#if defined(FNN_MOBILE)
            auto& mutVerts = const_cast<std::vector<WorldVertex>&>(batch.vertices);
            mutVerts.clear();
            mutVerts.shrink_to_fit();
#endif
        } else {
            glp.deleteBuffers(1, &id);
            batch.vboId = 0;
        }
    }
}

void WorldMap::drawBatch(const WorldVboBatch& batch, bool useVertexColor) const {
    const size_t vCount = (batch.vboId != 0 && batch.vboVertexCount > 0) ? batch.vboVertexCount : batch.vertices.size();
    if (vCount == 0) return;
    ensureBatchVBO(batch);
    const auto& glp = getWorldGLProcs();

#if !defined(FNN_GLES)
    glDisableClientState(GL_INDEX_ARRAY);
    glDisableClientState(GL_EDGE_FLAG_ARRAY);
#endif
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    if (useVertexColor) {
        glEnableClientState(GL_COLOR_ARRAY);
    } else {
        glDisableClientState(GL_COLOR_ARRAY);
    }

    if (batch.vboId != 0 && glp.supported) {
        glp.bindBuffer(kGLArrayBuffer, static_cast<GLuint>(batch.vboId));
        glVertexPointer(3, GL_FLOAT, sizeof(WorldVertex), reinterpret_cast<const void*>(offsetof(WorldVertex, x)));
        glTexCoordPointer(2, GL_FLOAT, sizeof(WorldVertex), reinterpret_cast<const void*>(offsetof(WorldVertex, u)));
        glNormalPointer(GL_FLOAT, sizeof(WorldVertex), reinterpret_cast<const void*>(offsetof(WorldVertex, nx)));
        if (useVertexColor) {
            glColorPointer(4, GL_FLOAT, sizeof(WorldVertex), reinterpret_cast<const void*>(offsetof(WorldVertex, r)));
        }
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch.vboVertexCount > 0 ? batch.vboVertexCount : batch.vertices.size()));
        glp.bindBuffer(kGLArrayBuffer, 0);
    } else if (!batch.vertices.empty()) {
        const auto* ptr = batch.vertices.data();
        glVertexPointer(3, GL_FLOAT, sizeof(WorldVertex), &ptr->x);
        glTexCoordPointer(2, GL_FLOAT, sizeof(WorldVertex), &ptr->u);
        glNormalPointer(GL_FLOAT, sizeof(WorldVertex), &ptr->nx);
        if (useVertexColor) {
            glColorPointer(4, GL_FLOAT, sizeof(WorldVertex), &ptr->r);
        }
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch.vertices.size()));
    }

    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
}

bool WorldMap::loadTextures(const std::string& texDir) {
    bool ok = true;
    ok &= loadWorldTex(texFloor_, texDir + "/floor_checker.png");
    ok &= loadWorldTex(texWall_, texDir + "/wall_pizzeria.png");
    ok &= loadWorldTex(texCeiling_, texDir + "/ceiling_tile.png");
    // Prefer authentic Pirate Cove curtain; keep clean seamless HD tileable textures for wood/metal/granite/mirror
    if (!loadWorldTex(texCurtain_, texDir + "/curtain_fnaf_cove.png")) {
        ok &= loadWorldTex(texCurtain_, texDir + "/curtain_purple.png");
    }
    ok &= loadWorldTex(texStage_, texDir + "/stage_wood.png");
    ok &= loadWorldTex(texDoor_, texDir + "/door_steel.png");
    if (!loadWorldTex(texMetalProp_, texDir + "/metal_prop.png")) {
        (void)loadWorldTex(texMetalProp_, texDir + "/door_steel.png");
    }
    if (!loadWorldTex(texKitchenSteel_, texDir + "/kitchen_steel.png")) {
        (void)loadWorldTex(texKitchenSteel_, texDir + "/metal_prop.png");
    }
    if (!loadWorldTex(texCardboard_, texDir + "/cardboard_crate.png")) {
        (void)loadWorldTex(texCardboard_, texDir + "/stage_wood.png");
    }
    if (!loadWorldTex(texWetFloor_, texDir + "/wet_floor_yellow.png")) {
        (void)loadWorldTex(texWetFloor_, texDir + "/poster_rules.png");
    }
    if (!loadWorldTex(texPizzaBox_, texDir + "/pizza_box.png")) {
        (void)loadWorldTex(texPizzaBox_, texDir + "/tablecloth.png");
    }
    if (!loadWorldTex(texCounterGranite_, texDir + "/counter_granite.png")) {
        (void)loadWorldTex(texCounterGranite_, texDir + "/kitchen_steel.png");
    }
    if (!loadWorldTex(texMirror_, texDir + "/restroom_mirror.png")) {
        (void)loadWorldTex(texMirror_, texDir + "/kitchen_steel.png");
    }
    (void)loadWorldTex(texVentSmoke_, texDir + "/vent_smoke.png");
    texVentSmoke_.setSmooth(true);
    ok &= loadWorldTex(texTablecloth_, texDir + "/tablecloth.png");
    ok &= loadWorldTex(texPoster_, texDir + "/poster_rules.png");
    ok &= loadWorldTex(texOfficePhoto_, texDir + "/office_photo.jpg");
    texFloor_.setRepeated(true);
    texWall_.setRepeated(true);
    texCeiling_.setRepeated(true);
    texCurtain_.setRepeated(true);
    texStage_.setRepeated(true);
    texDoor_.setRepeated(true);
    texMetalProp_.setRepeated(true);
    texKitchenSteel_.setRepeated(true);
    texCardboard_.setRepeated(true);
    texCounterGranite_.setRepeated(true);
    texTablecloth_.setRepeated(true);
    for (sf::Texture* t : {&texFloor_, &texWall_, &texCeiling_, &texCurtain_, &texStage_,
                           &texDoor_, &texMetalProp_, &texKitchenSteel_, &texCardboard_,
                           &texWetFloor_, &texPizzaBox_, &texCounterGranite_, &texMirror_,
                           &texTablecloth_, &texPoster_, &texOfficePhoto_}) {
        t->setSmooth(true);
        (void)t->generateMipmap();
    }
    return ok;
}

bool WorldMap::loadPropModels(const std::string& modelDir) {
    batteryModelLoaded_ = batteryModel_.loadFromFile(modelDir + "/battery.obj");
    static const std::array<const char*, PropCount> kPropFiles = {
        "props/wire_span_long.obj",
        "props/wire_span_med.obj",
        "props/wire_wall_drape.obj",
        "props/wire_short_hook.obj",
        "props/wire_drop_corner.obj",
        "props/wire_cluster_loom.obj",
        "props/vent_panel.obj",
        "props/party_cup_pink.obj",
        "props/party_cup_alt1.obj",
        "props/party_cup_alt2.obj",
        "props/party_plate_1.obj",
        "props/party_plate_2.obj",
        "props/party_plate_3.obj",
        "props/party_saucer_1.obj",
        "props/party_saucer_2.obj",
        "props/party_hat_1.obj",
        "props/party_hat_2.obj",
        "props/party_hat_3.obj",
        "props/party_napkins.obj",
        "props/party_giftbox_1.obj",
        "props/party_giftbox_2.obj",
        "props/maint_panel.obj",
        "props/vending_a.obj",
        "props/vending_b.obj",
        "props/vending_c.obj",
        "props/ballpit_deluxe.obj",
        "props/ballpit_discount.obj",
        "props/crt_tv_marty.obj",
        "props/crt_tv_fizz.obj",
        "props/crt_tv_lally.obj",
        "props/sponsor_poster_1.obj",
        "props/sponsor_poster_2.obj",
        "props/sponsor_poster_3.obj",
        "props/sponsor_cutout_1.obj",
        "props/drawing_0.obj",
        "props/drawing_1.obj",
        "props/drawing_2.obj",
        "props/drawing_3.obj",
        "props/drawing_4.obj",
        "props/drawing_5.obj",
        "props/cove_lamps.obj",
        "props/desk_fan.obj",
        "props/kitchen_stove.obj",
        "props/kitchen_fridge.obj",
        "props/dining_table.obj",
        "props/blackboard_menu.obj",
        "props/cobweb.obj",
        "props/fnaf_poster_1.obj",
        "props/ceiling_lamp.obj",
        "props/toilet_prop.obj",
        "props/wet_floor_sign.obj",
        "props/kuromi.obj"
    };
    for (int i = 0; i < PropCount; ++i) {
#if defined(FNN_ANDROID)
        // vent_panel.obj is 21.1 MB / 82,232 tris instanced 17x (~1.4M tris/frame!);
        // on Android we render a crisp lightweight 3D metal vent grille box instead to prevent GPU/OOM crash.
        if (i == PropVentPanel) {
            propLoaded_[static_cast<size_t>(i)] = false;
            continue;
        }
#endif
        propLoaded_[static_cast<size_t>(i)] = propModels_[static_cast<size_t>(i)].loadFromFile(
            modelDir + "/" + kPropFiles[static_cast<size_t>(i)]);
    }
    return batteryModelLoaded_;
}

void WorldMap::addBox(float x, float y, float z, float sx, float sy, float sz, int texKind, bool solid, bool playerOnly, bool invisible) {
    boxes_.push_back({x, y, z, sx, sy, sz, texKind, solid, playerOnly, invisible});
}

void WorldMap::addCollider(float x, float y, float z, float sx, float sy, float sz, bool playerOnly) {
    boxes_.push_back({x, y, z, sx, sy, sz, 6, !playerOnly, playerOnly, true});
}

void WorldMap::addProp(int propId, float x, float y, float z, float yawDeg,
                       float sx, float sy, float sz, float pitchDeg, bool alphaBlend) {
    if (propId < 0 || propId >= PropCount) return;
    propInstances_.push_back({propId, x, y, z, yawDeg, pitchDeg, sx, sy, sz, alphaBlend});
}

void WorldMap::addWallSegment(float x1, float z1, float x2, float z2, int texKind) {
    float minX = std::min(x1, x2), maxX = std::max(x1, x2);
    float minZ = std::min(z1, z2), maxZ = std::max(z1, z2);
    addBox(minX, 0.f, minZ, maxX - minX, kCeilingH, maxZ - minZ, texKind, true);
}

void WorldMap::addWallPoster(float wallX, float wallZ, int normalX, int normalZ, float yBottom, float width, float height, int texKind) {
    const float thick = 0.025f;
    const float eps = 0.008f; // 8mm standoff prevents wall Z-fighting
    if (normalX != 0) {
        float x = (normalX > 0) ? (wallX + eps) : (wallX - thick - eps);
        addBox(x, yBottom, wallZ - width * 0.5f, thick, height, width, texKind, false);
    } else {
        float z = (normalZ > 0) ? (wallZ + eps) : (wallZ - thick - eps);
        addBox(wallX - width * 0.5f, yBottom, z, width, height, thick, texKind, false);
    }
}

void WorldMap::addDetailedTable(float cx, float cz) {
    // Real FNAF 1 3D Dining Table with draped checkered fabric tablecloth (2.30m x 0.85m x 1.26m)
    // Backed by an exact solid invisible collider so collision & NavMesh aisles remain 100% consistent
    const float tw = 2.30f, td = 1.25f;
    float x = cx - tw * 0.5f, z = cz - td * 0.5f;
    addProp(PropDiningTable, cx, 0.f, cz, 0.f);
    addCollider(x, 0.f, z, tw, 0.85f, td, false);
    // 4 flanking pizzeria chairs (seamless dark oak wood + brushed gunmetal legs)
    for (float ox : {0.38f, 1.48f}) {
        for (int side : {-1, 1}) {
            float czPos = (side < 0) ? (z - 0.44f) : (z + td + 0.06f);
            addBox(x + ox, 0.44f, czPos, 0.42f, 0.06f, 0.38f, 2, true);
            addBox(x + ox + 0.02f, 0.f, czPos + 0.02f, 0.06f, 0.44f, 0.06f, 6, false);
            addBox(x + ox + 0.36f, 0.f, czPos + 0.02f, 0.06f, 0.44f, 0.06f, 6, false);
            addBox(x + ox + 0.02f, 0.f, czPos + 0.32f, 0.06f, 0.44f, 0.06f, 6, false);
            addBox(x + ox + 0.36f, 0.f, czPos + 0.32f, 0.06f, 0.44f, 0.06f, 6, false);
            float bz = (side < 0) ? czPos : (czPos + 0.34f);
            addBox(x + ox, 0.50f, bz, 0.44f, 0.48f, 0.06f, 2, false);
        }
    }
}

void WorldMap::addArcadeCabinet(float x, float z, bool faceSouth) {
    addBox(x, 0.f, z, 0.85f, 1.95f, 0.80f, 6, true);
    float screenZ = faceSouth ? (z + 0.78f) : (z - 0.03f);
    addBox(x + 0.12f, 1.05f, screenZ, 0.61f, 0.48f, 0.05f, 5, false);
    addBox(x + 0.08f, 1.65f, screenZ, 0.69f, 0.22f, 0.05f, 1, false);
}

void WorldMap::addBathroomStall(float x, float z, float w, float d, bool doorEast) {
    addBox(x, 0.f, z, w, 2.2f, 0.08f, 6, true);
    addBox(x, 0.f, z + d, w, 2.2f, 0.08f, 6, true);
    if (doorEast) {
        addBox(x, 0.f, z + 0.08f, 0.08f, 2.2f, std::max(0.08f, d - 0.08f), 6, true);
    } else {
        addBox(x + w, 0.f, z + 0.08f, 0.08f, 2.2f, std::max(0.08f, d - 0.08f), 6, true);
    }
    // Real 3D toilet_prop model + solid collider placed inside stall (replaces old blocky white toilet boxes!)
    float tx = x + w * 0.52f;
    float tz = z + d * 0.50f;
    addProp(PropToilet, tx, 0.f, tz, -90.f);
    addCollider(tx - 0.36f, 0.f, tz - 0.36f, 0.72f, 0.78f, 0.72f, false);
}

void WorldMap::clearBatteries() {
    batteries_.clear();
}

void WorldMap::resetBatteries() {
    batteries_.clear();
}

void WorldMap::spawnOutageFuses(std::mt19937& rng) {
    batteries_.clear();
    // Surface-grounded realistic industrial fuse placement spots (workbenches, counters, crates, shelves, tables)
    // Never floating in mid-air, never overlapping, always easily reachable via [E] (< 2.6m)
    struct CandidateSpot {
        float x, y, z;
        const char* room;
    };
    static const std::vector<CandidateSpot> kPool = {
        {3.15f,  0.885f, 4.25f,  "Backstage Workbench"},
        {6.38f,  0.685f, 15.25f, "Pirate Cove Crate"},
        {4.40f,  0.855f, 22.85f, "Playroom Table"},
        {5.12f,  0.825f, 28.05f, "Supply Closet Bench"},
        {28.35f, 0.855f, 28.45f, "Maintenance Desk"},
        {24.20f, 1.005f, 22.25f, "Kitchen Counter"},
        {32.10f, 0.955f, 7.00f,  "Arcade Prize Counter"},
        {28.80f, 0.855f, 9.55f,  "Restrooms Vanity"},
        {37.10f, 0.905f, 20.10f, "Warehouse Crate"},
        {16.25f, 0.855f, 12.35f, "Dining Area Table"},
        {10.05f, 0.855f, 7.05f,  "Dining West Table"},
        {22.15f, 0.855f, 7.05f,  "Dining East Table"}
    };

    std::vector<int> validIdx;
    for (int i = 0; i < static_cast<int>(kPool.size()); ++i) {
        validIdx.push_back(i);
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
            if (d < 5.2f) { tooClose = true; break; }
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
        batteries_.push_back({kPool[idx].x, kPool[idx].z, false, kPool[idx].room, kPool[idx].y});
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
            if ((!b.solid && !b.playerOnly) || b.y > 1.75f) continue;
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
    propInstances_.clear();
    curtainOpenAnim_ = 0.f;

    // 1. SHOW STAGE (x: 11.5..20.5, z: 0.4..3.5)
    addWallSegment(11.2f, 0.1f, 20.8f, 0.4f, 1);
    addWallSegment(11.2f, 0.4f, 11.5f, 3.2f, 1);
    addWallSegment(20.5f, 0.4f, 20.8f, 3.2f, 1);
    addBox(11.5f, 0.f, 0.4f, 9.0f, 0.48f, 3.1f, 2, true);
    addBox(11.5f, 0.48f, 0.4f, 0.75f, 4.00f, 2.8f, 1, true);
    addBox(19.75f, 0.48f, 0.4f, 0.75f, 4.00f, 2.8f, 1, true);
    addBox(15.95f, 0.48f, 3.0f, 0.10f, 1.45f, 0.10f, 6, false);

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
    addWallSegment(26.0f, 16.8f, 26.3f, 17.5f, 0); // Seal Dining SE <-> Kitchen <-> Restrooms 0.4m vertical wall gap

    addDetailedTable(9.8f, 7.0f);
    addDetailedTable(16.0f, 7.0f);
    addDetailedTable(22.2f, 7.0f);
    addDetailedTable(9.8f, 12.4f);
    addDetailedTable(16.0f, 12.4f);
    addWallPoster(6.0f, 9.8f, 1, 0, 1.35f, 1.1f, 1.4f, 5);
    addWallPoster(26.0f, 9.0f, -1, 0, 1.35f, 1.1f, 1.4f, 5);

    // 3. BACKSTAGE (x: 1.5..5.7, z: 3.5..9.5)
    addWallSegment(1.2f, 3.2f, 5.7f, 3.5f, 0);
    addWallSegment(1.2f, 3.5f, 1.5f, 10.1f, 0); // Extended cleanly to meet Pirate Cove NW corner (0 gap)
    addWallSegment(1.5f, 9.5f, 5.7f, 9.8f, 0);
    addBox(1.7f, 0.f, 3.8f, 2.2f, 0.88f, 0.85f, 2, true);
    addBox(1.7f, 0.f, 7.8f, 0.75f, 2.3f, 1.3f, 6, true);
    addWallPoster(1.5f, 6.2f, 1, 0, 1.4f, 0.9f, 1.2f, 5);

    // 4. PIRATE COVE (x: 1.5..5.7, z: 10.4..15.8)
    addWallSegment(1.2f, 10.1f, 5.7f, 10.4f, 1);
    addWallSegment(1.2f, 10.4f, 1.5f, 16.5f, 1); // Extended cleanly to meet Playroom North wall (0 gap)
    addWallSegment(1.5f, 15.8f, 5.7f, 16.1f, 1);
    addBox(1.7f, 0.f, 10.8f, 2.2f, 0.35f, 3.8f, 2, true);
    // Wooden crate tucked beside Pirate Cove outer SW wall (always reachable for fuses even when curtain is closed)
    addBox(6.05f, 0.f, 14.90f, 0.66f, 0.68f, 0.70f, 2, false, true);

    // 5. CHILDREN'S PLAYROOM (x: 0.5..6.0, z: 16.8..24.8)
    addWallSegment(0.2f, 16.5f, 5.7f, 16.8f, 0);
    addWallSegment(0.2f, 16.8f, 0.5f, 25.1f, 0);
    addWallSegment(0.5f, 24.8f, 4.2f, 25.1f, 0);
    addWallSegment(4.5f, 24.8f, 6.2f, 25.1f, 0);
    addWallSegment(5.9f, 16.8f, 6.2f, 19.0f, 0);
    addWallSegment(5.9f, 21.4f, 6.2f, 24.2f, 0);
    addWallSegment(5.9f, 24.5f, 6.2f, 24.8f, 0);
    // Replaced old placeholder blocky ball pit with real 3D ballpit_deluxe + ballpit_discount (with solid colliders!) in populatePizzeriaProps()
    addDetailedTable(3.9f, 22.9f);
    addWallPoster(0.5f, 20.5f, 1, 0, 1.3f, 1.3f, 1.1f, 5);

    // 6. ARCADE ROOM (x: 26.3..36.5, z: 0.5..8.5)
    addWallSegment(26.0f, 0.2f, 26.3f, 3.2f, 0); // Seal Arcade West Wall north of Dining Area
    addWallSegment(26.3f, 0.2f, 36.8f, 0.5f, 0);
    addWallSegment(36.5f, 0.5f, 36.8f, 8.9f, 0); // Extended cleanly to meet Restrooms NE corner (0 gap)
    addWallSegment(26.3f, 8.5f, 36.5f, 8.8f, 0);
    addArcadeCabinet(28.0f, 0.7f, true);
    addArcadeCabinet(29.3f, 0.7f, true);
    addArcadeCabinet(30.6f, 0.7f, true);
    addArcadeCabinet(32.5f, 0.7f, true);
    addArcadeCabinet(33.8f, 0.7f, true);
    addArcadeCabinet(35.1f, 0.7f, true);
    // Prize Counter upgraded with real granite countertop (texKind=11) + wooden cabinet base
    addBox(30.0f, 0.f, 6.5f, 4.5f, 0.87f, 1.0f, 2, true);
    addBox(29.96f, 0.87f, 6.46f, 4.58f, 0.08f, 1.08f, 11, false);
    addWallPoster(36.5f, 4.5f, -1, 0, 1.4f, 1.4f, 1.2f, 1);

    // 7. EXPANDED RESTROOMS (x: 26.3..36.5, z: 9.2..17.2)
    addWallSegment(26.3f, 8.9f, 36.8f, 9.2f, 0);
    addWallSegment(36.5f, 9.2f, 36.8f, 17.2f, 0);
    addWallSegment(26.3f, 17.2f, 29.5f, 17.5f, 0);
    addBathroomStall(33.8f, 9.6f, 2.4f, 1.8f, true);
    addBathroomStall(33.8f, 11.7f, 2.4f, 1.8f, true);
    addBathroomStall(33.8f, 13.8f, 2.4f, 1.8f, true);
    // Restroom vanity upgraded with real seamless granite countertop (texKind=11) + real-time mirror bezel frame
    // (Real-time stencil planar reflection renders inside x=27.82..31.38, y=1.06..2.14, z=9.235 in Game::render3DWorld!)
    addBox(27.5f, 0.f, 9.25f, 4.2f, 0.78f, 0.65f, 6, true);
    addBox(27.46f, 0.78f, 9.23f, 4.28f, 0.07f, 0.69f, 11, false);
    // Metallic bezel framing the real-time Restrooms mirror
    addBox(27.74f, 1.00f, 9.20f, 3.72f, 0.06f, 0.055f, 6, false); // Bottom bezel
    addBox(27.74f, 2.14f, 9.20f, 3.72f, 0.06f, 0.055f, 6, false); // Top bezel
    addBox(27.74f, 1.06f, 9.20f, 0.08f, 1.08f, 0.055f, 6, false); // Left bezel
    addBox(31.38f, 1.06f, 9.20f, 0.08f, 1.08f, 0.055f, 6, false); // Right bezel

    // 8. KITCHEN (x: 21.5..29.5, z: 16.8..24.0)
    // Kitchen West Wall shared seamlessly with East Hall East Wall (x=21.2..21.5, z=16.8..26.0)
    addWallSegment(29.5f, 17.2f, 29.8f, 20.0f, 0); // Flush T-junction with Restrooms South & Warehouse North
    addWallSegment(29.5f, 22.3f, 29.8f, 24.3f, 0);
    addWallSegment(21.5f, 24.0f, 29.5f, 24.3f, 0);
    // Kitchen Counter upgraded with seamless granite countertop (texKind=11) + cabinet base (east end holds real 3D kitchen_stove!)
    addBox(22.0f, 0.f, 21.8f, 3.85f, 0.90f, 0.95f, 2, true);
    addBox(21.96f, 0.90f, 21.76f, 3.93f, 0.10f, 1.03f, 11, false);
    // Solid invisible collider for real 3D Commercial Refrigerator (PropKitchenFridge)
    addCollider(22.0f, 0.f, 18.0f, 0.94f, 2.12f, 1.60f, false);

    // 9. STORAGE WAREHOUSE (x: 29.8..40.5, z: 17.5..27.5)
    addWallSegment(29.8f, 17.2f, 32.2f, 17.5f, 0);
    addWallSegment(34.6f, 17.2f, 40.8f, 17.5f, 0);
    addWallSegment(40.5f, 17.5f, 40.8f, 27.5f, 0);
    addWallSegment(29.8f, 27.5f, 40.8f, 27.8f, 0);
    addWallSegment(29.5f, 24.3f, 29.8f, 27.5f, 0);
    addBox(31.2f, 0.f, 24.8f, 3.8f, 2.4f, 0.9f, 6, true);
    addBox(36.2f, 0.f, 24.8f, 3.2f, 2.4f, 0.9f, 6, true);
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
    addWallSegment(8.5f, 36.8f, 11.8f, 37.1f, 0);  // West Hall South End
    // Supply Closet (x: 4.5..8.5, z: 24.5..30.5)
    addWallSegment(4.2f, 24.2f, 8.5f, 24.5f, 0);
    addWallSegment(4.2f, 24.5f, 4.5f, 30.8f, 0);
    addWallSegment(4.5f, 30.5f, 8.5f, 30.8f, 0);
    addBox(4.7f, 0.f, 25.0f, 0.8f, 2.3f, 2.0f, 2, true);
    addBox(4.65f, 0.f, 27.30f, 0.85f, 0.82f, 1.55f, 2, true); // Supply Closet work bench (holds fuse & supplies)
    addWallPoster(11.8f, 23.0f, -1, 0, 1.4f, 1.0f, 1.3f, 5);

    // 11. EAST HALL (x: 18.2..21.2, z: 16.8..36.8) & PARTY/MAINT ROOM
    addWallSegment(17.9f, 16.8f, 18.2f, 27.1f, 0);
    addWallSegment(17.9f, 29.5f, 18.2f, 33.2f, 0);
    addWallSegment(17.9f, 35.8f, 18.2f, 36.8f, 0); // Doorway to Power Room at z=33.2..35.8
    addWallSegment(21.2f, 16.8f, 21.5f, 26.0f, 0);
    addWallSegment(21.2f, 28.4f, 21.5f, 36.8f, 0);
    addWallSegment(18.2f, 36.8f, 21.5f, 37.1f, 0); // East Hall South End
    addWallPoster(21.2f, 22.0f, -1, 0, 1.4f, 1.0f, 1.3f, 5);
    // Party & Maintenance Room (x: 21.5..29.5, z: 24.8..32.5)
    addWallSegment(21.5f, 24.5f, 29.5f, 24.8f, 0);
    addWallSegment(29.5f, 27.5f, 29.8f, 32.8f, 0);
    addWallSegment(21.5f, 32.5f, 29.5f, 32.8f, 0);
    addDetailedTable(25.5f, 28.8f);
    addBox(27.8f, 0.f, 25.2f, 1.2f, 2.2f, 1.6f, 6, true);
    // Dedicated Maintenance Desk against East wall (holds real FNAF 3 Maintenance Panel + fuse spot)
    addBox(27.85f, 0.f, 27.6f, 1.15f, 0.85f, 1.65f, 2, true);

    // 12. SECURITY OFFICE (x: 12.1..17.9, z: 25.0..31.5)
    addWallSegment(12.1f, 24.7f, 17.9f, 25.0f, 0);
    addWallSegment(12.1f, 31.5f, 17.9f, 31.8f, 0);
    addBox(13.6f, 0.f, 25.4f, 2.8f, 0.74f, 0.90f, 2, true); // Desk body (wood_fnaf_pizzeria)
    addBox(13.56f, 0.74f, 25.36f, 2.88f, 0.06f, 0.98f, 11, false); // Granite/slate desk top surface
    // Single decorative security monitor on the Office desk (clean gunmetal casing, no hazard stripes)
    addBox(14.88f, 0.80f, 25.60f, 0.24f, 0.05f, 0.22f, 6, false); // Monitor base
    addBox(14.95f, 0.85f, 25.66f, 0.10f, 0.12f, 0.10f, 6, false); // Monitor neck
    addBox(14.64f, 0.97f, 25.54f, 0.72f, 0.46f, 0.24f, 6, false); // Monitor casing
    addBox(14.7f, 0.f, 27.0f, 0.52f, 0.52f, 0.52f, 6, true); // Chair

    // 13. DEDICATED POWER RESTORATION ROOM (x: 12.1..17.9, z: 32.8..37.6)
    addWallSegment(12.1f, 32.5f, 17.9f, 32.8f, 0);
    addWallSegment(11.8f, 36.8f, 12.1f, 37.9f, 0); // Seal SW Power Room corner
    addWallSegment(17.9f, 36.8f, 18.2f, 37.9f, 0); // Seal SE Power Room corner
    addWallSegment(12.1f, 37.6f, 17.9f, 37.9f, 0);
    // Realistic Fuse Box against South Wall (x=14.40..15.60, z=36.90..37.55) + Maintenance Console Stand beside it
    addBox(14.40f, 0.f, 36.90f, 1.20f, 1.65f, 0.65f, 6, true);
    addBox(13.10f, 0.f, 36.75f, 0.95f, 0.92f, 0.75f, 2, true); // Side stand holding FNAF 3 Maintenance Panel
    addWallPoster(15.0f, 37.6f, 0, -1, 1.85f, 1.2f, 0.9f, 5);

    // Left & Right Interactive Blast Doors
    doors_.push_back({11.95f, 28.30f, 2.40f, false, DoorState::Open, 0.f, "LEFT DOOR"});
    doors_.push_back({18.05f, 28.30f, 2.40f, false, DoorState::Open, 0.f, "RIGHT DOOR"});
    // Solid wall headers above both Office Doors and Pirate Cove (exact opening widths to prevent Z-fighting)
    addBox(11.80f, kDoorH + 0.24f, 27.10f, 0.30f, kCeilingH - (kDoorH + 0.24f), 2.40f, 0, true);
    addBox(17.90f, kDoorH + 0.24f, 27.10f, 0.30f, kCeilingH - (kDoorH + 0.24f), 2.40f, 0, true);
    addBox(5.70f, kDoorH, 11.60f, 0.30f, kCeilingH - kDoorH, 2.60f, 0, true);

    populatePizzeriaProps();
    clearBatteries();
    clearFlashlightBatteries();
    buildNavGraph();
    buildStaticMeshCache();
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

namespace {
bool segmentIntersectsAABB2D(float x1, float z1, float x2, float z2,
                             float rx0, float rx1, float rz0, float rz1) {
    float dx = x2 - x1;
    float dz = z2 - z1;
    float tmin = 0.f;
    float tmax = 1.f;
    if (std::abs(dx) < 1e-6f) {
        if (x1 < rx0 || x1 > rx1) return false;
    } else {
        float tx0 = (rx0 - x1) / dx;
        float tx1 = (rx1 - x1) / dx;
        if (tx0 > tx1) std::swap(tx0, tx1);
        tmin = std::max(tmin, tx0);
        tmax = std::min(tmax, tx1);
        if (tmin > tmax) return false;
    }
    if (std::abs(dz) < 1e-6f) {
        if (z1 < rz0 || z1 > rz1) return false;
    } else {
        float tz0 = (rz0 - z1) / dz;
        float tz1 = (rz1 - z1) / dz;
        if (tz0 > tz1) std::swap(tz0, tz1);
        tmin = std::max(tmin, tz0);
        tmax = std::min(tmax, tz1);
        if (tmin > tmax) return false;
    }
    return tmax >= 0.f && tmin <= 1.f;
}
} // namespace

bool WorldMap::hasWalkableLine(float x1, float z1, float x2, float z2) const {
    for (const auto& b : boxes_) {
        if (!b.solid || b.y > 1.75f) continue;
        if (segmentIntersectsAABB2D(x1, z1, x2, z2, b.x, b.x + b.sx, b.z, b.z + b.sz)) return false;
    }
    for (const auto& d : doors_) {
        if (d.anim > 0.35f &&
            segmentIntersectsAABB2D(x1, z1, x2, z2,
                                    d.x - 0.24f, d.x + 0.24f,
                                    d.z - d.width * 0.5f, d.z + d.width * 0.5f)) {
            return false;
        }
    }
    // Dynamic Pirate Cove Curtain collision (synced 1:1 with curtainOpenAnim_)
    {
        float panelW = getCurtainPanelWidth();
        if (panelW > 0.01f) {
            if (segmentIntersectsAABB2D(x1, z1, x2, z2, 5.74f, 5.96f, 11.55f, 11.55f + panelW) ||
                segmentIntersectsAABB2D(x1, z1, x2, z2, 5.74f, 5.96f, 14.25f - panelW, 14.25f)) {
                return false;
            }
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

void WorldMap::resolveCollision(float& x, float& z, float radius, bool isPlayer) const {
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

    // 2-pass corner-safe solver: prevents clipping into adjacent wall/prop corners
    for (int pass = 0; pass < 2; ++pass) {
        for (const auto& b : boxes_) {
            bool blocks = b.solid || (isPlayer && b.playerOnly);
            if (!blocks || b.y > 1.75f) continue;
            pushOut(b.x, b.x + b.sx, b.z, b.z + b.sz);
        }
        for (const auto& d : doors_) {
            if (d.anim > 0.35f) {
                pushOut(d.x - 0.22f, d.x + 0.22f, d.z - d.width * 0.5f, d.z + d.width * 0.5f);
            }
        }
        // Dynamic Pirate Cove Curtain physical collision (blocks player & Foxy when closed, retracts cleanly when open)
        {
            float panelW = getCurtainPanelWidth();
            pushOut(5.76f, 5.94f, 11.55f, 11.55f + panelW);
            pushOut(5.76f, 5.94f, 14.25f - panelW, 14.25f);
        }
    }
}

bool WorldMap::hasLineOfSight(float x1, float z1, float x2, float z2) const {
    for (const auto& b : boxes_) {
        if (!b.solid || b.sy < 1.8f) continue;
        if (segmentIntersectsAABB2D(x1, z1, x2, z2, b.x, b.x + b.sx, b.z, b.z + b.sz)) return false;
    }
    for (const auto& d : doors_) {
        if (d.anim > 0.4f &&
            segmentIntersectsAABB2D(x1, z1, x2, z2,
                                    d.x - 0.24f, d.x + 0.24f,
                                    d.z - d.width * 0.5f, d.z + d.width * 0.5f)) {
            return false;
        }
    }
    {
        float panelW = getCurtainPanelWidth();
        if (panelW > 0.01f) {
            if (segmentIntersectsAABB2D(x1, z1, x2, z2, 5.74f, 5.96f, 11.55f, 11.55f + panelW) ||
                segmentIntersectsAABB2D(x1, z1, x2, z2, 5.74f, 5.96f, 14.25f - panelW, 14.25f)) {
                return false;
            }
        }
    }
    return true;
}

sf::Vector3f WorldMap::getDoorPanelPos(size_t idx) const {
    if (idx >= doors_.size()) return {15.0f, 1.35f, 28.3f};
    const auto& d = doors_[idx];
    bool isLeft = (d.x < 15.f);
    // Centered on the physical flush-mounted Office Door control button face
    float px = isLeft ? 12.18f : 17.82f;
    float pz = d.z + d.width * 0.5f + 0.43f; // 29.93f, beside Office inner door jamb
    return {px, 1.32f, pz};
}

void WorldMap::update(float dt, int foxyStage, bool leftDoorAudioPlaying, bool rightDoorAudioPlaying) {
    (void)leftDoorAudioPlaying;
    (void)rightDoorAudioPlaying;
    for (size_t i = 0; i < doors_.size(); ++i) {
        auto& d = doors_[i];
        if (d.state == DoorState::Closing) {
            d.anim = std::min(1.f, d.anim + 3.4f * dt);
            d.closed = (d.anim > 0.35f);
            if (d.anim >= 1.f) {
                d.anim = 1.f;
                d.closed = true;
                d.state = DoorState::Closed;
            }
        } else if (d.state == DoorState::Opening) {
            d.anim = std::max(0.f, d.anim - 3.4f * dt);
            d.closed = (d.anim > 0.35f);
            if (d.anim <= 0.f) {
                d.anim = 0.f;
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
                        : (foxyStage == 2) ? 0.24f
                        : (foxyStage == 3) ? 0.68f
                                           : 0.92f;
    curtainOpenAnim_ += (targetCurtain - curtainOpenAnim_) * std::min(1.f, dt * 3.8f);
}

float WorldMap::computeFloorAO(float x, float z) const {
    float minDist = 1.25f;
    for (const auto& b : boxes_) {
        if ((!b.solid && !b.playerOnly) || b.y > 1.35f) continue;
        float cx = std::clamp(x, b.x, b.x + b.sx);
        float cz = std::clamp(z, b.z, b.z + b.sz);
        float d = std::hypot(x - cx, z - cz);
        if (d < minDist) {
            minDist = d;
            if (minDist <= 0.02f) break;
        }
    }
    float t = std::clamp(minDist / 0.85f, 0.f, 1.f);
    return 0.54f + 0.46f * (t * (2.f - t));
}

void WorldMap::appendTexturedBox(std::vector<WorldVertex>& out, float x, float y, float z, float sx, float sy, float sz, int texKind) const {
    const bool isWall = (texKind == 0);
    const bool isDoor = (texKind == 3);
    const float kStep = (isWall || isDoor) ? 0.52f : 0.68f;
    int nx = std::max(1, static_cast<int>(std::ceil(sx / kStep)));
    int ny = std::max(1, static_cast<int>(std::ceil(sy / kStep)));
    int nz = std::max(1, static_cast<int>(std::ceil(sz / kStep)));

    float dx = sx / static_cast<float>(nx);
    float dy = sy / static_cast<float>(ny);
    float dz = sz / static_cast<float>(nz);
    float x1 = x + sx, y1 = y + sy, z1 = z + sz;

    auto vertAO = [&](float py) -> float {
        if (isWall) {
            float bot = std::clamp(py / 0.46f, 0.f, 1.f);
            float top = std::clamp((kCeilingH - py) / 0.44f, 0.f, 1.f);
            return (0.60f + 0.40f * bot) * (0.74f + 0.26f * top);
        }
        float h = std::clamp(py / 0.50f, 0.f, 1.f);
        return 0.72f + 0.28f * h;
    };

    auto pushQuad = [&](const WorldVertex& a, const WorldVertex& b, const WorldVertex& c, const WorldVertex& d) {
        out.push_back(a); out.push_back(b); out.push_back(c);
        out.push_back(a); out.push_back(c); out.push_back(d);
    };

    for (int iy = 0; iy < ny; ++iy) {
        float cy0 = y + iy * dy, cy1 = cy0 + dy;
        float v0 = isWall ? (1.f - cy0 / kCeilingH) : (1.f - static_cast<float>(iy) / ny);
        float v1 = isWall ? (1.f - cy1 / kCeilingH) : (1.f - static_cast<float>(iy + 1) / ny);
        float ao0 = vertAO(cy0), ao1 = vertAO(cy1);
        for (int ix = 0; ix < nx; ++ix) {
            float cx0 = x + ix * dx, cx1 = cx0 + dx;
            float u0 = isWall ? (cx0 / kCeilingH) : (static_cast<float>(ix) / nx);
            float u1 = isWall ? (cx1 / kCeilingH) : (static_cast<float>(ix + 1) / nx);
            pushQuad({cx0, cy0, z1, u0, v0, 0.f, 0.f, 1.f, ao0, ao0, ao0, 1.f},
                     {cx1, cy0, z1, u1, v0, 0.f, 0.f, 1.f, ao0, ao0, ao0, 1.f},
                     {cx1, cy1, z1, u1, v1, 0.f, 0.f, 1.f, ao1, ao1, ao1, 1.f},
                     {cx0, cy1, z1, u0, v1, 0.f, 0.f, 1.f, ao1, ao1, ao1, 1.f});
            float bu0 = isWall ? (cx1 / kCeilingH) : (1.f - static_cast<float>(ix + 1) / nx);
            float bu1 = isWall ? (cx0 / kCeilingH) : (1.f - static_cast<float>(ix) / nx);
            pushQuad({cx1, cy0, z, bu0, v0, 0.f, 0.f, -1.f, ao0, ao0, ao0, 1.f},
                     {cx0, cy0, z, bu1, v0, 0.f, 0.f, -1.f, ao0, ao0, ao0, 1.f},
                     {cx0, cy1, z, bu1, v1, 0.f, 0.f, -1.f, ao1, ao1, ao1, 1.f},
                     {cx1, cy1, z, bu0, v1, 0.f, 0.f, -1.f, ao1, ao1, ao1, 1.f});
        }
    }
    for (int iy = 0; iy < ny; ++iy) {
        float cy0 = y + iy * dy, cy1 = cy0 + dy;
        float v0 = isWall ? (1.f - cy0 / kCeilingH) : (1.f - static_cast<float>(iy) / ny);
        float v1 = isWall ? (1.f - cy1 / kCeilingH) : (1.f - static_cast<float>(iy + 1) / ny);
        float ao0 = vertAO(cy0), ao1 = vertAO(cy1);
        for (int iz = 0; iz < nz; ++iz) {
            float cz0 = z + iz * dz, cz1 = cz0 + dz;
            float u0 = isWall ? (cz0 / kCeilingH) : (static_cast<float>(iz) / nz);
            float u1 = isWall ? (cz1 / kCeilingH) : (static_cast<float>(iz + 1) / nz);
            pushQuad({x, cy0, cz0, u0, v0, -1.f, 0.f, 0.f, ao0, ao0, ao0, 1.f},
                     {x, cy0, cz1, u1, v0, -1.f, 0.f, 0.f, ao0, ao0, ao0, 1.f},
                     {x, cy1, cz1, u1, v1, -1.f, 0.f, 0.f, ao1, ao1, ao1, 1.f},
                     {x, cy1, cz0, u0, v1, -1.f, 0.f, 0.f, ao1, ao1, ao1, 1.f});
            float ru0 = isWall ? (cz1 / kCeilingH) : (static_cast<float>(iz + 1) / nz);
            float ru1 = isWall ? (cz0 / kCeilingH) : (static_cast<float>(iz) / nz);
            pushQuad({x1, cy0, cz1, ru0, v0, 1.f, 0.f, 0.f, ao0, ao0, ao0, 1.f},
                     {x1, cy0, cz0, ru1, v0, 1.f, 0.f, 0.f, ao0, ao0, ao0, 1.f},
                     {x1, cy1, cz0, ru1, v1, 1.f, 0.f, 0.f, ao1, ao1, ao1, 1.f},
                     {x1, cy1, cz1, ru0, v1, 1.f, 0.f, 0.f, ao1, ao1, ao1, 1.f});
        }
    }
    float topAO = vertAO(y1);
    for (int iz = 0; iz < nz; ++iz) {
        float cz0 = z + iz * dz, cz1 = cz0 + dz;
        for (int ix = 0; ix < nx; ++ix) {
            float cx0 = x + ix * dx, cx1 = cx0 + dx;
            pushQuad({cx0, y1, cz1, 0.f, 1.f, 0.f, 1.f, 0.f, topAO, topAO, topAO, 1.f},
                     {cx1, y1, cz1, 1.f, 1.f, 0.f, 1.f, 0.f, topAO, topAO, topAO, 1.f},
                     {cx1, y1, cz0, 1.f, 0.f, 0.f, 1.f, 0.f, topAO, topAO, topAO, 1.f},
                     {cx0, y1, cz0, 0.f, 0.f, 0.f, 1.f, 0.f, topAO, topAO, topAO, 1.f});
        }
    }
}

void WorldMap::buildStaticMeshCache() {
    releaseVBOs();
    floorBatch_ = WorldVboBatch{};
    floorBatch_.texKind = 6;
    ceilingBatch_ = WorldVboBatch{};
    ceilingBatch_.texKind = 7;
    staticBatches_.clear();
    staticBatches_.resize(7);
    for (int i = 0; i < 7; ++i) staticBatches_[static_cast<size_t>(i)].texKind = i;

    const int maxX = 42;
    const int maxZ = 39;

    // 1. Floor mesh (0.5m tiles with baked contact AO under walls & furniture)
    const int gxCount = maxX * 2;
    const int gzCount = maxZ * 2;
    std::vector<float> aoGrid(static_cast<size_t>((gxCount + 1) * (gzCount + 1)), 1.f);
    for (int gz = 0; gz <= gzCount; ++gz) {
        for (int gx = 0; gx <= gxCount; ++gx) {
            aoGrid[static_cast<size_t>(gz * (gxCount + 1) + gx)] = computeFloorAO(gx * 0.5f, gz * 0.5f);
        }
    }
    floorBatch_.vertices.reserve(static_cast<size_t>(gxCount * gzCount * 6));
    for (int gz = 0; gz < gzCount; ++gz) {
        for (int gx = 0; gx < gxCount; ++gx) {
            float x = gx * 0.5f, z = gz * 0.5f;
            float u0 = (gx % 2) * 0.5f, v0 = (gz % 2) * 0.5f;
            float a00 = aoGrid[static_cast<size_t>(gz * (gxCount + 1) + gx)];
            float a01 = aoGrid[static_cast<size_t>((gz + 1) * (gxCount + 1) + gx)];
            float a11 = aoGrid[static_cast<size_t>((gz + 1) * (gxCount + 1) + (gx + 1))];
            float a10 = aoGrid[static_cast<size_t>(gz * (gxCount + 1) + (gx + 1))];
            WorldVertex v00{x, 0.f, z, u0, v0, 0.f, 1.f, 0.f, a00, a00, a00, 1.f};
            WorldVertex v01{x, 0.f, z + 0.5f, u0, v0 + 0.5f, 0.f, 1.f, 0.f, a01, a01, a01, 1.f};
            WorldVertex v11{x + 0.5f, 0.f, z + 0.5f, u0 + 0.5f, v0 + 0.5f, 0.f, 1.f, 0.f, a11, a11, a11, 1.f};
            WorldVertex v10{x + 0.5f, 0.f, z, u0 + 0.5f, v0, 0.f, 1.f, 0.f, a10, a10, a10, 1.f};
            floorBatch_.vertices.push_back(v00);
            floorBatch_.vertices.push_back(v01);
            floorBatch_.vertices.push_back(v11);
            floorBatch_.vertices.push_back(v00);
            floorBatch_.vertices.push_back(v11);
            floorBatch_.vertices.push_back(v10);
        }
    }

    // 2. Ceiling mesh (1.0m tiles with subtle wall-edge AO)
    ceilingBatch_.vertices.reserve(static_cast<size_t>(maxX * maxZ * 6));
    for (int gz = 0; gz < maxZ; ++gz) {
        for (int gx = 0; gx < maxX; ++gx) {
            float x = static_cast<float>(gx), z = static_cast<float>(gz);
            float c00 = 0.78f + 0.22f * computeFloorAO(x, z);
            float c10 = 0.78f + 0.22f * computeFloorAO(x + 1.f, z);
            float c11 = 0.78f + 0.22f * computeFloorAO(x + 1.f, z + 1.f);
            float c01 = 0.78f + 0.22f * computeFloorAO(x, z + 1.f);
            WorldVertex v00{x, kCeilingH, z, 0.f, 0.f, 0.f, -1.f, 0.f, c00, c00, c00, 1.f};
            WorldVertex v10{x + 1.f, kCeilingH, z, 1.f, 0.f, 0.f, -1.f, 0.f, c10, c10, c10, 1.f};
            WorldVertex v11{x + 1.f, kCeilingH, z + 1.f, 1.f, 1.f, 0.f, -1.f, 0.f, c11, c11, c11, 1.f};
            WorldVertex v01{x, kCeilingH, z + 1.f, 0.f, 1.f, 0.f, -1.f, 0.f, c01, c01, c01, 1.f};
            ceilingBatch_.vertices.push_back(v00);
            ceilingBatch_.vertices.push_back(v10);
            ceilingBatch_.vertices.push_back(v11);
            ceilingBatch_.vertices.push_back(v00);
            ceilingBatch_.vertices.push_back(v11);
            ceilingBatch_.vertices.push_back(v01);
        }
    }

    // 3. All static boxes grouped by texKind (0..12) + static Office Photo frame, clean steel door frames & rich Pizzeria set dressing
    if (staticBatches_.size() < 13) {
        size_t oldSz = staticBatches_.size();
        staticBatches_.resize(13);
        for (size_t k = oldSz; k < 13; ++k) staticBatches_[k].texKind = static_cast<int>(k);
    }
    for (const auto& b : boxes_) {
        if (b.invisible) continue; // Collider-only AABB backing real 3D ObjModel props
        int tk = std::clamp(b.texKind, 0, 12);
        appendTexturedBox(staticBatches_[static_cast<size_t>(tk)].vertices, b.x, b.y, b.z, b.sx, b.sy, b.sz, tk);
    }
    // Static wooden frame around Office Photo
    appendTexturedBox(staticBatches_[2].vertices, 14.37f, 1.37f, 25.004f, 1.26f, 1.26f, 0.03f, 2);
    // Static blast door steel frames & flush wall-mounted Office Door control boxes + steel conduit
    for (const auto& d : doors_) {
        const float zMin = d.z - d.width * 0.5f;
        const float zMax = d.z + d.width * 0.5f;
        const bool isLeft = (d.x < 15.f);
        auto& frameMetal = staticBatches_[6].vertices;
        appendTexturedBox(frameMetal, d.x - 0.19f, 0.f, zMin - 0.14f, 0.38f, kDoorH, 0.15f, 6);
        appendTexturedBox(frameMetal, d.x - 0.19f, 0.f, zMax - 0.01f, 0.38f, kDoorH, 0.15f, 6);
        appendTexturedBox(frameMetal, d.x - 0.21f, kDoorH, zMin - 0.16f, 0.42f, 0.24f, d.width + 0.32f, 6);
        appendTexturedBox(frameMetal, d.x - 0.22f, 0.f, zMin - 0.02f, 0.44f, 0.03f, d.width + 0.04f, 6);

        // Flush industrial steel control box anchored directly on the Office interior wall face (x=12.10 / x=17.90)
        const float wallInnerX = isLeft ? 12.100f : 17.900f;
        const float panelZ = zMax + 0.25f; // z = 29.75..30.11 (center 29.93f)
        const float boxW = 0.068f;
        const float boxX = isLeft ? wallInnerX : (wallInnerX - boxW);
        // Back mounting flange seated flush on wall
        appendTexturedBox(frameMetal, isLeft ? wallInnerX : (wallInnerX - 0.016f), 1.03f, panelZ - 0.02f, 0.016f, 0.58f, 0.40f, 6);
        // Main bevelled steel control box
        appendTexturedBox(frameMetal, boxX, 1.06f, panelZ, boxW, 0.52f, 0.36f, 6);
        // Protective upper & lower shroud lips
        appendTexturedBox(frameMetal, isLeft ? wallInnerX : (wallInnerX - 0.086f), 1.565f, panelZ - 0.01f, 0.086f, 0.028f, 0.38f, 6);
        appendTexturedBox(frameMetal, isLeft ? wallInnerX : (wallInnerX - 0.082f), 1.045f, panelZ - 0.01f, 0.082f, 0.025f, 0.38f, 6);
        // Vertical electrical conduit pipe running straight from box top into ceiling
        appendTexturedBox(frameMetal, isLeft ? (wallInnerX + 0.004f) : (wallInnerX - 0.038f), 1.59f, panelZ + 0.16f, 0.034f, kCeilingH - 1.59f, 0.034f, 6);
        // Lower conduit drop connecting box into wall molding
        appendTexturedBox(frameMetal, isLeft ? (wallInnerX + 0.004f) : (wallInnerX - 0.034f), 0.72f, panelZ + 0.165f, 0.030f, 0.325f, 0.030f, 6);
    }

    appendSetDressingGeometry();
}

void WorldMap::populatePizzeriaProps() {
    // =========================================================================
    // FULL PIZZERIA SET DRESSING USING REAL EXTRACTED 3D ASSETS FROM newmodels/
    // - Zero self-created cups/plates/hats/cakes/staircase wires!
    // - Solid / playerOnly invisible colliders backing all floor-level props
    // - 100% NavMesh-safe across all 39 waypoints (Freddy, Bonnie, Chica, Foxy)
    // =========================================================================

    // --- 1. SHOW STAGE (x: 11.5..20.5, z: 0.4..3.5) ---
    addProp(PropCeilingLamp,   13.8f, kCeilingH, 2.2f, 0.f,   1.3f, 1.2f, 1.3f);
    addProp(PropCeilingLamp,   18.2f, kCeilingH, 2.2f, 0.f,   1.3f, 1.2f, 1.3f);
    addProp(PropWireSpanLong,  16.0f, 4.49f, 0.50f, 0.f,      1.60f, 0.80f, 1.1f);
    addProp(PropWireShortHook, 11.62f, 4.48f, 1.55f, 90.f,    1.10f, 0.80f, 1.0f);
    addProp(PropCobweb,        11.9f, kCeilingH, 0.78f, 35.f, 1.25f, 1.15f, 1.25f, 0.f, true);
    addProp(PropCobweb,        20.1f, kCeilingH, 0.78f, -40.f,1.20f, 1.10f, 1.20f, 0.f, true);

    // --- 2. DINING AREA (x: 6.0..26.0, z: 3.5..16.5) ---
    // 5 Real 3D Dining Tables (2.30m wide along X: cx +/- 1.15, 1.25m deep along Z: cz +/- 0.625)
    // Every plate, cup, saucer, party hat, napkin & party blower sits strictly inside [cx +/- 0.86, cz +/- 0.36] (ZERO overhang!)
    // Leaves fuse spots (10.05, 7.05), (22.15, 7.05), (16.25, 12.35) completely clear!
    {
        const float topY = 0.854f;
        // Table 0: (9.8, 7.0) -> X[8.65..10.95], Z[6.38..7.62] (fuse spot 10.05, 7.05 clear!)
        addProp(PropPartyPlate1,    9.12f, topY, 6.72f,  18.f);
        addProp(PropPartyCupPink,   9.42f, topY, 6.66f,  42.f);
        addProp(PropPartyHat1,      9.05f, topY, 7.26f, -25.f);
        addProp(PropPartyPlate2,   10.52f, topY, 7.24f,  64.f);
        addProp(PropPartyCupAlt1,  10.48f, topY, 6.70f, -15.f);
        addProp(PropPartyNapkins,   9.55f, topY, 7.28f,  28.f);
        addProp(PropPartyGiftBox1,  9.52f, topY, 6.95f,  14.f, 0.85f, 0.85f, 0.85f);

        // Table 1: (16.0, 7.0) -> X[14.85..17.15], Z[6.38..7.62]
        addProp(PropPartyPlate3,   15.22f, topY, 6.74f, -12.f);
        addProp(PropPartyPlate1,   16.65f, topY, 7.22f,  48.f);
        addProp(PropPartySaucer1,  15.58f, topY, 7.20f,   0.f);
        addProp(PropPartyCupAlt2,  15.58f, topY + 0.012f, 7.20f, 32.f);
        addProp(PropPartyHat2,     16.12f, topY, 6.68f,  55.f);
        addProp(PropPartyHat3,     16.72f, topY, 6.74f, -38.f);
        addProp(PropPartyGiftBox2, 15.96f, topY, 7.12f, -22.f, 0.85f, 0.85f, 0.85f);
        addProp(PropPartyCupPink,  16.32f, topY, 7.26f,  10.f);
        addProp(PropPartyNapkins,  15.68f, topY, 6.74f, -45.f);

        // Table 2: (22.2, 7.0) -> X[21.05..23.35], Z[6.38..7.62] (fuse spot 22.15, 7.05 clear!)
        addProp(PropPartyPlate2,   21.46f, topY, 6.76f,  30.f);
        addProp(PropPartyCupAlt1,  21.80f, topY, 6.68f, -60.f);
        addProp(PropPartyHat3,     21.48f, topY, 7.26f,  19.f);
        addProp(PropPartySaucer2,  22.85f, topY, 7.22f,  15.f);
        addProp(PropPartyCupPink,  22.85f, topY + 0.012f, 7.22f, -18.f);
        addProp(PropPartyPlate3,   22.72f, topY, 6.74f,  40.f);
        addProp(PropPartyGiftBox1, 21.74f, topY, 7.18f,  36.f, 0.85f, 0.85f, 0.85f);

        // Table 3: (9.8, 12.4) -> X[8.65..10.95], Z[11.78..13.02]
        addProp(PropPartyPlate1,    9.18f, topY, 12.14f, -24.f);
        addProp(PropPartyPlate3,   10.48f, topY, 12.66f,  11.f);
        addProp(PropPartyCupAlt2,   9.54f, topY, 12.10f,  75.f);
        addProp(PropPartyCupPink,  10.12f, topY, 12.68f, -14.f);
        addProp(PropPartyHat1,     10.46f, topY, 12.12f,  42.f);
        addProp(PropPartyGiftBox2,  9.32f, topY, 12.64f,  16.f, 0.85f, 0.85f, 0.85f);
        addProp(PropPartyNapkins,   9.88f, topY, 12.34f,  60.f);

        // Table 4: (16.0, 12.4) -> X[14.85..17.15], Z[11.78..13.02] (fuse spot 16.25, 12.35 clear!)
        addProp(PropPartyPlate2,   15.26f, topY, 12.16f,  44.f);
        addProp(PropPartyCupAlt1,  15.62f, topY, 12.12f, -35.f);
        addProp(PropPartyHat2,     15.32f, topY, 12.68f,  25.f);
        addProp(PropPartyPlate3,   16.72f, topY, 12.62f, -18.f);
        addProp(PropPartyNapkins,  16.68f, topY, 12.14f,  12.f);
        addProp(PropPartyCupAlt2,  15.72f, topY, 12.64f,  80.f);
    }

    // Dining Area: 2 Real Unused Vending Machines tucked flush along South-Center wall (x=13.5..16.5, z=15.95)
    // Clear of NavNodes 28 (12.9,15.1) & 29 (19.1,15.1); playerOnly collider stops player clipping!
    addProp(PropVendingA, 14.35f, 0.f, 15.92f, 180.f, 0.96f, 0.96f, 0.96f);
    addCollider(13.86f, 0.f, 15.28f, 0.98f, 1.90f, 1.24f, true);
    addProp(PropVendingB, 15.65f, 0.f, 15.92f, 180.f, 0.96f, 0.96f, 0.96f);
    addCollider(15.16f, 0.f, 15.28f, 0.98f, 1.90f, 1.24f, true);

    // Dining Area Wall Art: Real Blackboard Menu, Children's Drawings, Sponsor Posters, FNAF Poster & Real Vent Panels!
    addProp(PropBlackboardMenu, 23.2f, 2.25f, 3.52f,  0.f,   1.05f, 1.05f, 1.0f);
    addProp(PropSponsorCutout1,  8.6f, 2.20f, 3.52f,  0.f,   0.95f, 0.95f, 1.0f, 0.f, true);
    addProp(PropDrawing0,        6.02f, 1.75f, 4.45f, 90.f,  1.05f, 1.05f, 1.0f, 0.f, true);
    addProp(PropDrawing1,        6.02f, 1.82f, 8.75f, 90.f,  1.10f, 1.10f, 1.0f, 0.f, true);
    addProp(PropDrawing2,        6.02f, 1.65f, 10.75f,90.f,  1.05f, 1.05f, 1.0f, 0.f, true);
    addProp(PropDrawing3,       25.98f, 1.78f, 7.60f,-90.f,  1.05f, 1.05f, 1.0f, 0.f, true);
    addProp(PropDrawing4,       25.98f, 1.84f, 10.35f,-90.f, 1.10f, 1.10f, 1.0f, 0.f, true);
    addProp(PropSponsorPoster1, 25.98f, 1.85f, 14.95f,-90.f, 1.10f, 1.10f, 1.0f, 0.f, true);
    addProp(PropFnafPoster1,    17.25f, 2.05f, 16.48f, 180.f, 1.15f, 1.15f, 1.0f);
    // Real Aluminium Louvre Vent Panels on Dining Walls
    addProp(PropVentPanel,  6.01f, 3.68f, 9.60f,  90.f, 1.05f, 1.05f, 1.0f);
    addProp(PropVentPanel, 25.99f, 3.68f, 15.10f,-90.f, 1.05f, 1.05f, 1.0f);
    addProp(PropVentPanel, 13.00f, 3.72f, 16.49f,180.f, 0.95f, 0.95f, 1.0f);
    // Dining Area Ceiling Lamps & Diverse Overhead Electrical Wires (non-repeating lengths/angles/heights)
    for (float lx : {9.8f, 16.0f, 22.2f}) {
        addProp(PropCeilingLamp, lx, kCeilingH, 7.0f,  0.f, 1.25f, 1.2f, 1.25f);
        addProp(PropCeilingLamp, lx, kCeilingH, 12.6f, 0.f, 1.25f, 1.2f, 1.25f);
    }
    addProp(PropWireSpanLong,  8.4f,  4.49f, 4.05f,  14.f, 1.45f, 0.78f, 1.1f);
    addProp(PropWireSpanMed,  23.6f,  4.49f, 5.40f, -22.f, 1.25f, 0.80f, 1.0f);
    addProp(PropWireWallDrape, 6.06f, 4.48f, 9.80f,  90.f, 1.15f, 0.80f, 1.0f);
    addProp(PropWireShortHook,25.92f, 4.48f, 8.95f, -90.f, 1.25f, 0.82f, 1.0f);
    addProp(PropWireSpanMed,  16.0f,  4.49f, 16.38f,  0.f, 1.40f, 0.78f, 1.0f);
    addProp(PropCobweb,        6.35f, kCeilingH, 3.85f,  45.f, 1.30f, 1.20f, 1.30f, 0.f, true);
    addProp(PropCobweb,       25.65f, kCeilingH, 3.85f, -45.f, 1.30f, 1.20f, 1.30f, 0.f, true);

    // --- 3. BACKSTAGE / BONNIE'S WAREHOUSE (x: 1.5..5.7, z: 3.5..9.5) ---
    // Keeps Bonnie's Stage 1-4 corridor (x=2.6..5.2, z=5.5..7.2) & camera sightline behind Bonnie 100% clear!
    addProp(PropCrtTvMarty,    4.92f, 1.84f + 0.36f * 0.72f, 3.92f, -18.f, 0.72f, 0.72f, 0.72f);
    addProp(PropVentPanel,     1.51f, 3.55f, 6.30f,  90.f, 0.92f, 0.92f, 1.0f);
    // Logical wiring anchored high above workbench & south storage shelving (never dangling behind Bonnie's head!)
    addProp(PropWireClusterLoom, 3.50f, 4.49f, 3.58f, 0.f, 1.15f, 0.78f, 1.0f);
    addProp(PropWireSpanMed,     3.60f, 4.49f, 9.42f, 0.f, 1.05f, 0.75f, 1.0f);
    addProp(PropWireDropCorner,  5.54f, 4.49f, 9.38f, -45.f, 0.95f, 0.85f, 1.0f);
    addProp(PropCeilingLamp,     3.55f, kCeilingH, 6.40f, 0.f, 1.10f, 1.1f, 1.10f);
    addProp(PropCobweb,          1.85f, kCeilingH, 9.15f, 125.f, 1.35f, 1.25f, 1.35f, 0.f, true);
    // Solid colliders for Backstage floor crates & NE shelving rack (playerOnly so Bonnie never catches)
    addCollider(2.70f, 0.f, 8.35f, 0.80f, 1.12f, 0.80f, true);
    addCollider(3.70f, 0.f, 8.58f, 0.64f, 0.55f, 0.64f, true);
    addCollider(4.28f, 0.f, 3.55f, 1.30f, 2.40f, 0.72f, true);

    // --- 4. PIRATE COVE (x: 1.5..5.7, z: 10.4..15.8) ---
    addProp(PropCoveLamps,     3.85f, kCeilingH, 12.90f, 90.f, 1.15f, 1.15f, 1.15f);
    addProp(PropWireShortHook, 1.56f, 4.48f, 11.20f, 90.f, 1.00f, 0.82f, 1.0f);
    addProp(PropWireDropCorner,1.64f, 4.49f, 15.58f, 45.f, 1.00f, 0.92f, 1.0f);
    addProp(PropCobweb,        1.85f, kCeilingH, 10.75f, 45.f, 1.40f, 1.30f, 1.40f, 0.f, true);
    addProp(PropCobweb,        5.35f, kCeilingH, 15.45f,-135.f,1.25f, 1.20f, 1.25f, 0.f, true);

    // --- 5. CHILDREN'S PLAYROOM (x: 0.5..6.0, z: 16.8..24.8) ---
    // Real Deluxe Ball Pit tucked in NW corner (x=0.62..3.00, z=17.05..19.45) + Discount Ball Pit in SW corner!
    // Keeps NavNode 7 (4.75, 20.2) & Doorway 6 (7.2, 20.2) 100% clear!
    addProp(PropBallPitDeluxe,   1.92f, 0.f, 18.28f, 0.f, 0.90f, 1.15f, 0.90f);
    addCollider(0.75f, 0.f, 17.10f, 2.34f, 0.50f, 2.36f, true);
    addProp(PropBallPitDiscount, 1.38f, 0.f, 23.68f, 18.f, 0.95f, 1.00f, 0.95f);
    addCollider(0.78f, 0.f, 23.08f, 1.20f, 0.72f, 1.20f, true);
    // Playroom Table (3.9, 22.9) -> X[2.75..5.05], Z[22.28..23.52] (fuse spot 4.40, 22.85 clear!)
    addProp(PropPartyPlate1,   3.18f, 0.854f, 22.64f,  22.f);
    addProp(PropPartyHat1,     3.24f, 0.854f, 23.16f, -15.f);
    addProp(PropPartyHat2,     4.68f, 0.854f, 23.18f,  35.f);
    addProp(PropPartyCupPink,  3.56f, 0.854f, 22.62f,  10.f);
    addProp(PropPartyGiftBox2, 3.72f, 0.854f, 23.12f, -18.f, 0.85f, 0.85f, 0.85f);
    // Playroom Walls: Kids' Drawings, Sponsor Poster, Vent Panel & Ceiling Lights
    addProp(PropDrawing5,       0.52f, 1.65f, 18.40f,  90.f, 1.15f, 1.15f, 1.0f, 0.f, true);
    addProp(PropDrawing0,       0.52f, 1.72f, 22.60f,  90.f, 1.10f, 1.10f, 1.0f, 0.f, true);
    addProp(PropDrawing3,       2.95f, 1.75f, 16.82f,   0.f, 1.15f, 1.15f, 1.0f, 0.f, true);
    addProp(PropSponsorPoster2, 3.10f, 1.85f, 24.78f, 180.f, 1.15f, 1.15f, 1.0f, 0.f, true);
    addProp(PropVentPanel,      0.51f, 3.62f, 21.80f,  90.f, 0.95f, 0.95f, 1.0f);
    addProp(PropCeilingLamp,    3.25f, kCeilingH, 20.60f, 0.f, 1.25f, 1.2f, 1.25f);
    addProp(PropWireSpanMed,    3.20f, 4.49f, 17.10f,  12.f, 1.15f, 0.80f, 1.0f);
    addProp(PropCobweb,         0.85f, kCeilingH, 24.45f, 135.f, 1.20f, 1.15f, 1.20f, 0.f, true);

    // --- 6. ARCADE ROOM (x: 26.3..36.5, z: 0.5..8.5) ---
    // Real Vending Machine against East wall (clear of NavNode 9 (32.0, 4.8)) + CRT TV on Prize Counter!
    addProp(PropVendingC,      35.88f, 0.f, 3.45f, -90.f, 0.96f, 0.96f, 0.96f);
    addCollider(35.24f, 0.f, 2.95f, 1.24f, 1.90f, 0.98f, true);
    // Prize Counter (x=30.0..34.5, z=6.5..7.5, top y=0.95) — fuse spot (32.10, 7.00) kept clear!
    addProp(PropCrtTvFizz,     30.65f, 0.952f + 0.36f * 0.72f, 6.95f,  22.f, 0.72f, 0.72f, 0.72f);
    addProp(PropPartyGiftBox1, 33.45f, 0.952f, 6.92f, -15.f, 1.05f, 1.05f, 1.05f);
    addProp(PropPartyGiftBox2, 33.92f, 0.952f, 7.02f,  28.f, 1.00f, 1.00f, 1.00f);
    addProp(PropPartyHat3,     31.35f, 0.952f, 6.85f, -20.f);
    addProp(PropPartyCupAlt2,  32.85f, 0.952f, 7.15f,  45.f);
    // Arcade Wall Posters, Drawings, Vent & Overhead Wires
    addProp(PropSponsorPoster3, 36.48f, 1.90f, 6.30f, -90.f, 1.20f, 1.20f, 1.0f, 0.f, true);
    addProp(PropFnafPoster1,    26.32f, 1.95f, 2.25f,  90.f, 1.15f, 1.15f, 1.0f);
    addProp(PropDrawing2,       28.40f, 1.75f, 8.48f, 180.f, 1.10f, 1.10f, 1.0f, 0.f, true);
    addProp(PropVentPanel,      36.49f, 3.68f, 2.10f, -90.f, 1.00f, 1.00f, 1.0f);
    addProp(PropCeilingLamp,    30.20f, kCeilingH, 4.40f, 0.f, 1.25f, 1.2f, 1.25f);
    addProp(PropCeilingLamp,    34.20f, kCeilingH, 4.40f, 0.f, 1.25f, 1.2f, 1.25f);
    addProp(PropWireSpanLong,   31.80f, 4.49f, 0.85f,   2.f, 1.45f, 0.78f, 1.0f);
    addProp(PropWireShortHook,  36.42f, 4.48f, 4.80f, -90.f, 1.15f, 0.82f, 1.0f);

    // --- 7. RESTROOMS (x: 26.3..36.5, z: 9.2..17.2) ---
    // Toilets are already added inside addBathroomStall(); add real Vent, Lamps, Wet Floor Sign & Colliders!
    addProp(PropVentPanel,      31.80f, 3.65f, 9.21f,    0.f, 0.95f, 0.95f, 1.0f);
    addProp(PropCeilingLamp,    30.20f, kCeilingH, 13.0f, 0.f, 1.20f, 1.15f, 1.20f);
    addProp(PropWetFloorSign,   32.45f, 0.f, 15.80f, -35.f, 1.0f, 1.0f, 1.0f);
    addProp(PropCobweb,         36.15f, kCeilingH, 16.85f,-135.f, 1.25f, 1.20f, 1.25f, 0.f, true);
    // Solid playerOnly colliders for Restrooms Trash Bin & Wet Floor Sign
    addCollider(26.60f, 0.f, 9.40f, 0.50f, 0.60f, 0.50f, true);
    addCollider(32.22f, 0.f, 15.58f, 0.46f, 0.64f, 0.46f, true);

    // --- 8. KITCHEN (x: 21.5..29.5, z: 16.8..24.0) ---
    // Real 3D Commercial Refrigerator + Real 3D Commercial Stove beside shortened granite counter!
    // Keeps Chica's corner (27.2, 20.6), NavNode 12 (25.5, 20.5) & Warehouse doorway (x=29.5, z=20.0..22.3) 100% clear!
    addProp(PropKitchenFridge,  22.47f, 0.f, 18.80f, 0.f, 1.0f, 1.0f, 1.0f);
    addProp(PropKitchenStove,   26.68f, 0.f, 22.32f, 180.f, 0.96f, 0.96f, 0.96f);
    addCollider(26.02f, 0.f, 21.64f, 1.32f, 1.20f, 1.36f, true);
    // Real Rockstar ceramic plates & saucers stacked neatly on left granite prep counter (fuse spot 24.20, 22.25 clear!)
    addProp(PropPartyPlate1,    22.55f, 1.005f, 22.22f,  12.f, 1.08f, 1.08f, 1.08f);
    addProp(PropPartyPlate2,    22.56f, 1.022f, 22.24f,  48.f, 1.08f, 1.08f, 1.08f);
    addProp(PropPartyPlate3,    22.54f, 1.039f, 22.21f, -22.f, 1.08f, 1.08f, 1.08f);
    addProp(PropPartySaucer1,   22.96f, 1.005f, 22.15f,   0.f, 1.10f, 1.10f, 1.10f);
    addProp(PropPartySaucer2,   22.97f, 1.020f, 22.16f,  35.f, 1.10f, 1.10f, 1.10f);
    addProp(PropPartyCupAlt1,   23.28f, 1.005f, 22.30f, -15.f);
    // Kitchen Exhaust Vent, Overhead Thick Wires & Ceiling Lamp
    addProp(PropVentPanel,      25.50f, 3.68f, 23.98f, 180.f, 1.10f, 1.10f, 1.0f);
    addProp(PropCeilingLamp,    25.40f, kCeilingH, 20.40f, 0.f, 1.25f, 1.2f, 1.25f);
    addProp(PropWireSpanMed,    24.80f, 4.49f, 17.50f,  15.f, 1.15f, 0.85f, 1.0f);
    addProp(PropWireDropCorner, 21.62f, 4.49f, 23.82f, 135.f, 1.00f, 0.95f, 1.0f);
    // PlayerOnly collider for Kitchen East Shelving Rack (x=28.70..29.40, z=17.45..19.65 — clear of Chica & Doorway!)
    addCollider(28.70f, 0.f, 17.45f, 0.72f, 2.15f, 2.20f, true);

    // --- 9. STORAGE WAREHOUSE (x: 29.8..40.5, z: 17.5..27.5) ---
    addProp(PropCrtTvLally,     38.40f, 0.705f + 0.36f * 0.75f, 20.50f, -35.f, 0.75f, 0.75f, 0.75f);
    addProp(PropVentPanel,      40.48f, 3.65f, 21.80f, -90.f, 1.15f, 1.15f, 1.0f);
    addProp(PropVentPanel,      35.50f, 3.65f, 27.48f, 180.f, 1.10f, 1.10f, 1.0f);
    addProp(PropWireClusterLoom,34.80f, 4.49f, 20.20f,  22.f, 1.45f, 0.90f, 1.1f);
    addProp(PropWireSpanLong,   35.40f, 4.49f, 24.40f,  -8.f, 1.50f, 0.85f, 1.1f);
    addProp(PropWireWallDrape,  40.42f, 4.48f, 19.20f, -90.f, 1.15f, 0.85f, 1.0f);
    addProp(PropCeilingLamp,    35.00f, kCeilingH, 21.50f, 0.f, 1.30f, 1.2f, 1.30f);
    addProp(PropCobweb,         40.10f, kCeilingH, 17.90f,-45.f, 1.45f, 1.35f, 1.45f, 0.f, true);
    addProp(PropCobweb,         30.20f, kCeilingH, 27.10f,135.f, 1.40f, 1.30f, 1.40f, 0.f, true);

    // --- 10. WEST HALL (x: 8.8..11.8, z: 16.8..36.8) & SUPPLY CLOSET (x: 4.5..8.5, z: 24.5..30.5) ---
    addProp(PropVentPanel,       8.81f, 3.55f, 22.60f,  90.f, 0.95f, 0.95f, 1.0f);
    addProp(PropVentPanel,      11.79f, 3.58f, 31.60f, -90.f, 0.90f, 0.90f, 1.0f);
    addProp(PropDrawing1,        8.82f, 1.72f, 19.60f,  90.f, 1.05f, 1.05f, 1.0f, 0.f, true);
    addProp(PropDrawing4,       11.78f, 1.78f, 20.80f, -90.f, 1.05f, 1.05f, 1.0f, 0.f, true);
    addProp(PropSponsorPoster1,  8.82f, 1.85f, 31.20f,  90.f, 1.05f, 1.05f, 1.0f, 0.f, true);
    // Ceiling lamp power feed & hallway corner cable drop
    addProp(PropWireSpanMed,    10.30f, 4.49f, 21.00f,  90.f, 1.05f, 0.72f, 1.0f);
    addProp(PropWireShortHook,  11.74f, 4.48f, 32.00f, -90.f, 0.95f, 0.75f, 1.0f);
    addProp(PropCeilingLamp,    10.30f, kCeilingH, 21.0f, 0.f, 1.15f, 1.1f, 1.15f);
    addProp(PropCeilingLamp,    10.30f, kCeilingH, 32.0f, 0.f, 1.15f, 1.1f, 1.15f);
    addProp(PropWetFloorSign,    9.18f, 0.f, 21.30f,  22.f, 1.0f, 1.0f, 1.0f);
    // Supply Closet Props + Mop Bucket collider (bench fuse spot 5.12, 28.05 kept clear!)
    addProp(PropWireDropCorner,  4.62f, 4.49f, 30.32f, 135.f, 0.95f, 0.95f, 1.0f);
    addProp(PropCobweb,          4.85f, kCeilingH, 24.85f, 45.f, 1.30f, 1.25f, 1.30f, 0.f, true);
    addCollider(4.92f, 0.f, 29.62f, 0.46f, 0.55f, 0.46f, true); // Mop bucket collider
    addCollider(8.96f, 0.f, 21.08f, 0.46f, 0.64f, 0.46f, true); // West Hall Wet Floor Sign collider

    // --- 11. EAST HALL (x: 18.2..21.2, z: 16.8..36.8) & PARTY / MAINT ROOM (x: 21.5..29.5, z: 24.8..32.5) ---
    addProp(PropVentPanel,      21.19f, 3.55f, 23.20f, -90.f, 0.95f, 0.95f, 1.0f);
    addProp(PropVentPanel,      18.21f, 3.58f, 31.60f,  90.f, 0.90f, 0.90f, 1.0f);
    addProp(PropDrawing5,       18.22f, 1.76f, 21.20f,  90.f, 1.05f, 1.05f, 1.0f, 0.f, true);
    addProp(PropSponsorPoster2, 21.18f, 1.85f, 31.20f, -90.f, 1.05f, 1.05f, 1.0f, 0.f, true);
    addProp(PropWireSpanMed,    19.70f, 4.49f, 21.00f,  90.f, 1.05f, 0.72f, 1.0f);
    addProp(PropWireShortHook,  18.26f, 4.48f, 32.00f,  90.f, 0.95f, 0.75f, 1.0f);
    addProp(PropCeilingLamp,    19.70f, kCeilingH, 21.0f, 0.f, 1.15f, 1.1f, 1.15f);
    addProp(PropCeilingLamp,    19.70f, kCeilingH, 32.0f, 0.f, 1.15f, 1.1f, 1.15f);
    addProp(PropWetFloorSign,   20.78f, 0.f, 22.80f, -24.f, 1.0f, 1.0f, 1.0f);
    addCollider(20.56f, 0.f, 22.58f, 0.46f, 0.64f, 0.46f, true); // East Hall Wet Floor Sign collider

    // Party & Maintenance Room: Real FNAF 3 Maintenance Panel on East Desk (fuse spot 28.35, 28.45 clear!)
    // Party Table (25.5, 28.8) -> X[24.35..26.65], Z[28.18..29.42] — all props strictly inside table bounds!
    addProp(PropMaintPanel,     28.42f, 0.855f, 27.95f, -90.f, 1.08f, 1.08f, 1.08f);
    addProp(PropPartyPlate1,    24.85f, 0.854f, 28.56f,  25.f);
    addProp(PropPartyPlate3,    26.12f, 0.854f, 29.06f, -18.f);
    addProp(PropPartyCupPink,   25.22f, 0.854f, 28.52f,  50.f);
    addProp(PropPartyHat2,      26.18f, 0.854f, 28.56f, -30.f);
    addProp(PropPartyGiftBox1,  25.18f, 0.854f, 29.04f,  15.f, 0.85f, 0.85f, 0.85f);
    addProp(PropDrawing0,       25.50f, 1.75f, 32.48f, 180.f, 1.10f, 1.10f, 1.0f, 0.f, true);
    addProp(PropFnafPoster1,    29.48f, 1.98f, 30.80f, -90.f, 1.10f, 1.10f, 1.0f);
    addProp(PropVentPanel,      25.40f, 3.65f, 24.81f,   0.f, 1.00f, 1.00f, 1.0f);
    addProp(PropWireClusterLoom,27.80f, 4.49f, 27.20f,  75.f, 1.05f, 0.85f, 1.0f);
    addProp(PropCeilingLamp,    25.50f, kCeilingH, 28.60f, 0.f, 1.20f, 1.15f, 1.20f);

    // --- 12. SECURITY OFFICE (x: 12.1..17.9, z: 25.0..31.5) ---
    // Real FNAF Desk Fan + Kuromi Desk Figurine + Rockstar Soda Cup + Napkins on Security Desk!
    addProp(PropDeskFan,        15.86f, 0.802f, 25.92f, -22.f, 1.05f, 1.05f, 1.05f);
    addProp(PropKuromi,         14.48f, 0.802f, 25.78f,  16.f, 1.00f, 1.00f, 1.00f); // Cute Kuromi sitting neatly on Office desk (clear of monitor/cup/buttons!)
    addProp(PropPartyCupPink,   13.92f, 0.802f, 26.02f,  18.f, 1.12f, 1.12f, 1.12f);
    addProp(PropPartyNapkins,   14.22f, 0.802f, 26.15f, -28.f, 1.15f, 1.15f, 1.15f);
    // Real Vent Panel, Children's Drawings, Sponsor Poster, Ceiling Lamp & Thick Overhead Office Cables!
    addProp(PropVentPanel,      15.00f, 3.74f, 25.01f,   0.f, 1.08f, 1.05f, 1.0f);
    addProp(PropDrawing2,       13.25f, 1.85f, 25.02f,   0.f, 0.95f, 0.95f, 1.0f, 0.f, true);
    addProp(PropDrawing4,       16.75f, 1.82f, 25.02f,   0.f, 0.95f, 0.95f, 1.0f, 0.f, true);
    addProp(PropSponsorPoster3, 15.00f, 1.95f, 31.48f, 180.f, 1.10f, 1.10f, 1.0f, 0.f, true);
    addProp(PropCeilingLamp,    15.00f, kCeilingH, 28.20f, 0.f, 1.25f, 1.20f, 1.25f);
    // Logical Office ceiling cables running from Security Desk wall & Blast Door conduit headers (never random mid-wall loops)
    addProp(PropWireSpanLong,   15.00f, 4.49f, 25.12f,   0.f, 1.55f, 0.65f, 1.0f);
    addProp(PropWireDropCorner, 12.22f, 4.49f, 25.14f,  45.f, 0.85f, 0.85f, 1.0f);
    addProp(PropWireDropCorner, 17.78f, 4.49f, 25.14f, -45.f, 0.85f, 0.85f, 1.0f);
    addProp(PropCobweb,         12.42f, kCeilingH, 25.35f,  45.f, 1.15f, 1.10f, 1.15f, 0.f, true);
    addProp(PropCobweb,         17.58f, kCeilingH, 25.35f, -45.f, 1.15f, 1.10f, 1.15f, 0.f, true);

    // --- 13. POWER RESTORATION ROOM (x: 12.1..17.9, z: 32.8..37.6) ---
    // Real FNAF 3 Maintenance Panel on side stand (x=13.55, y=0.92, z=37.10) + Heavy Fuse Box Wire Looms + Drum Colliders!
    addProp(PropMaintPanel,     13.55f, 0.922f, 37.12f, 180.f, 1.18f, 1.18f, 1.18f);
    addProp(PropVentPanel,      15.00f, 3.70f, 32.81f,   0.f, 1.00f, 1.00f, 1.0f);
    addProp(PropWireClusterLoom,15.00f, 4.49f, 37.28f,   0.f, 1.45f, 0.95f, 1.1f);
    addProp(PropWireDropCorner, 12.32f, 4.49f, 37.38f,  45.f, 1.05f, 1.05f, 1.0f);
    addProp(PropWireDropCorner, 17.68f, 4.49f, 37.38f, -45.f, 1.05f, 1.05f, 1.0f);
    addProp(PropWireSpanMed,    15.00f, 4.49f, 35.10f,  90.f, 1.10f, 0.72f, 1.0f);
    addProp(PropCeilingLamp,    15.00f, kCeilingH, 35.10f, 0.f, 1.25f, 1.20f, 1.25f);
    addCollider(12.26f, 0.f, 36.06f, 0.78f, 0.56f, 0.78f, true); // Power Room wooden cable drum collider
    addCollider(16.98f, 0.f, 36.08f, 0.72f, 0.58f, 0.72f, true); // Power Room steel cable drum collider

    // --- 14. TRANSPARENT GLOSSY REFLECTIVE WATER PUDDLES (beside Wet Floor signs, Kitchen & Restrooms) ---
    waterPuddles_.clear();
    waterPuddles_.push_back({9.62f,  21.42f, 0.72f, 0.56f, 1.1f});  // West Hall puddle beside Wet Floor Sign
    waterPuddles_.push_back({20.28f, 22.68f, 0.70f, 0.58f, 2.4f});  // East Hall puddle beside Wet Floor Sign
    waterPuddles_.push_back({32.52f, 15.22f, 0.92f, 0.74f, 3.7f});  // Restrooms leaking puddle beside Wet Floor Sign
    waterPuddles_.push_back({25.55f, 20.95f, 0.78f, 0.60f, 4.9f});  // Kitchen spilled water near stove/counter
    waterPuddles_.push_back({23.35f, 18.85f, 0.55f, 0.45f, 6.2f});  // Kitchen small drip beside fridge
    waterPuddles_.push_back({13.15f,  9.65f, 0.65f, 0.52f, 7.5f});  // Dining Area soda/water spill

    // --- 15. SUBTLE DRIFTING COLD VENT MIST / VAPOR EMITTERS (6 atmospheric vents) ---
    ventSmokes_.clear();
    ventSmokes_.push_back({15.00f, 3.74f, 25.08f,  0.f,  1.f, 0.0f}); // Security Office front vent
    ventSmokes_.push_back({ 8.88f, 3.55f, 22.60f,  1.f,  0.f, 1.3f}); // West Hall vent
    ventSmokes_.push_back({21.12f, 3.55f, 23.20f, -1.f,  0.f, 2.6f}); // East Hall vent
    ventSmokes_.push_back({ 6.08f, 3.68f,  9.60f,  1.f,  0.f, 3.9f}); // Dining Area west vent
    ventSmokes_.push_back({25.50f, 3.68f, 23.90f,  0.f, -1.f, 5.1f}); // Kitchen exhaust vent
    ventSmokes_.push_back({40.40f, 3.65f, 21.80f, -1.f,  0.f, 6.4f}); // Storage Warehouse vent
}

void WorldMap::appendSetDressingGeometry() {
    auto pushTri = [](std::vector<WorldVertex>& out, const WorldVertex& a, const WorldVertex& b, const WorldVertex& c) {
        out.push_back(a); out.push_back(b); out.push_back(c);
    };
    auto pushQuad = [&](std::vector<WorldVertex>& out, const WorldVertex& a, const WorldVertex& b, const WorldVertex& c, const WorldVertex& d) {
        pushTri(out, a, b, c);
        pushTri(out, a, c, d);
    };

    // Rotated box helper (Y-axis yaw + optional slight Z tilt for natural lived-in clutter)
    auto addRotBox = [&](int tk, float cx, float y0, float cz, float sx, float sy, float sz,
                         float yawDeg, float rCol = 1.f, float gCol = 1.f, float bCol = 1.f) {
        auto& out = staticBatches_[static_cast<size_t>(tk)].vertices;
        float rad = yawDeg * (3.14159265f / 180.f);
        float c = std::cos(rad), s = std::sin(rad);
        float hx = sx * 0.5f, hz = sz * 0.5f;
        auto xform = [&](float lx, float ly, float lz) -> sf::Vector3f {
            return {cx + lx * c + lz * s, y0 + ly, cz - lx * s + lz * c};
        };
        auto nform = [&](float nx, float ny, float nz) -> sf::Vector3f {
            return {nx * c + nz * s, ny, -nx * s + nz * c};
        };
        auto face = [&](sf::Vector3f p0, sf::Vector3f p1, sf::Vector3f p2, sf::Vector3f p3, sf::Vector3f n) {
            pushQuad(out,
                     {p0.x, p0.y, p0.z, 0.f, 1.f, n.x, n.y, n.z, rCol, gCol, bCol, 1.f},
                     {p1.x, p1.y, p1.z, 1.f, 1.f, n.x, n.y, n.z, rCol, gCol, bCol, 1.f},
                     {p2.x, p2.y, p2.z, 1.f, 0.f, n.x, n.y, n.z, rCol, gCol, bCol, 1.f},
                     {p3.x, p3.y, p3.z, 0.f, 0.f, n.x, n.y, n.z, rCol, gCol, bCol, 1.f});
        };
        sf::Vector3f b00 = xform(-hx, 0.f, -hz), b10 = xform(hx, 0.f, -hz), b11 = xform(hx, 0.f, hz), b01 = xform(-hx, 0.f, hz);
        sf::Vector3f t00 = xform(-hx, sy, -hz),  t10 = xform(hx, sy, -hz),  t11 = xform(hx, sy, hz),  t01 = xform(-hx, sy, hz);
        face(b01, b11, t11, t01, nform(0.f, 0.f, 1.f));
        face(b10, b00, t00, t10, nform(0.f, 0.f, -1.f));
        face(b00, b01, t01, t00, nform(-1.f, 0.f, 0.f));
        face(b11, b10, t10, t11, nform(1.f, 0.f, 0.f));
        face(t01, t11, t10, t00, {0.f, 1.f, 0.f});
        face(b00, b10, b11, b01, {0.f, -1.f, 0.f});
    };

    // Cylinder helper (plates, pots, pans, cups, cans, endoskeleton limbs, fan cage, cable drums)
    auto addCyl = [&](int tk, float cx, float y0, float cz, float rBot, float rTop, float h, int segs,
                      float rCol = 1.f, float gCol = 1.f, float bCol = 1.f) {
        auto& out = staticBatches_[static_cast<size_t>(tk)].vertices;
        constexpr float kTwoPi = 6.2831853f;
        for (int i = 0; i < segs; ++i) {
            float a0 = (static_cast<float>(i) / static_cast<float>(segs)) * kTwoPi;
            float a1 = (static_cast<float>(i + 1) / static_cast<float>(segs)) * kTwoPi;
            float c0 = std::cos(a0), s0 = std::sin(a0);
            float c1 = std::cos(a1), s1 = std::sin(a1);
            float u0 = static_cast<float>(i) / static_cast<float>(segs);
            float u1 = static_cast<float>(i + 1) / static_cast<float>(segs);
            WorldVertex b0{cx + c0 * rBot, y0,     cz + s0 * rBot, u0, 1.f, c0, 0.f, s0, rCol, gCol, bCol, 1.f};
            WorldVertex b1{cx + c1 * rBot, y0,     cz + s1 * rBot, u1, 1.f, c1, 0.f, s1, rCol, gCol, bCol, 1.f};
            WorldVertex t1{cx + c1 * rTop, y0 + h, cz + s1 * rTop, u1, 0.f, c1, 0.f, s1, rCol, gCol, bCol, 1.f};
            WorldVertex t0{cx + c0 * rTop, y0 + h, cz + s0 * rTop, u0, 0.f, c0, 0.f, s0, rCol, gCol, bCol, 1.f};
            pushQuad(out, b0, b1, t1, t0);
            if (rTop > 0.004f) {
                WorldVertex ctr{cx, y0 + h, cz, 0.5f, 0.5f, 0.f, 1.f, 0.f, rCol, gCol, bCol, 1.f};
                WorldVertex ct0{cx + c0 * rTop, y0 + h, cz + s0 * rTop, 0.5f + c0 * 0.5f, 0.5f + s0 * 0.5f, 0.f, 1.f, 0.f, rCol, gCol, bCol, 1.f};
                WorldVertex ct1{cx + c1 * rTop, y0 + h, cz + s1 * rTop, 0.5f + c1 * 0.5f, 0.5f + s1 * 0.5f, 0.f, 1.f, 0.f, rCol, gCol, bCol, 1.f};
                pushTri(out, ctr, ct1, ct0);
            }
        }
    };

    // -------------------------------------------------------------------------
    // A. KITCHEN — Exhaust Hood, Hanging Pot Rack & Supply Shelving
    //    (Real 3D Fridge, Kitchen Stove, plates/cups/saucers, Vent Panel & glossy Water Puddles live in populatePizzeriaProps()!)
    // -------------------------------------------------------------------------
    {
        // Stainless exhaust range hood centered directly above real 3D kitchen_stove (x=26.68, z=22.32)
        addRotBox(7, 26.68f, 2.75f, 22.32f, 1.68f, 0.46f, 1.15f, 0.f, 0.78f, 0.82f, 0.86f);
        addRotBox(7, 26.68f, 3.21f, 22.32f, 0.44f, 1.28f, 0.44f, 0.f, 0.65f, 0.68f, 0.72f);

        // Wooden cutting board + pizza boxes on granite prep counter (keeps fuse spot 24.20, 22.25 clear!)
        addRotBox(2, 23.62f, 1.005f, 22.30f, 0.44f, 0.03f, 0.32f, 8.f, 0.95f, 0.88f, 0.78f);
        addRotBox(10, 25.18f, 1.005f, 22.24f, 0.42f, 0.055f, 0.42f, -11.f);
        addRotBox(10, 25.20f, 1.062f, 22.26f, 0.42f, 0.055f, 0.42f, 6.f);

        // Overhead hanging steel pot rack (y=2.85m) with suspended pans & utensils
        addRotBox(6, 24.05f, 2.86f, 22.28f, 2.40f, 0.05f, 0.48f, 0.f, 0.32f, 0.34f, 0.38f);
        addCyl(6, 23.05f, 2.91f, 22.28f, 0.018f, 0.018f, 1.58f, 6, 0.40f, 0.42f, 0.46f);
        addCyl(6, 25.05f, 2.91f, 22.28f, 0.018f, 0.018f, 1.58f, 6, 0.40f, 0.42f, 0.46f);
        for (int u = 0; u < 5; ++u) {
            float ux = 23.20f + u * 0.42f;
            addRotBox(7, ux, 2.46f, 22.28f, 0.025f, 0.40f, 0.025f, 0.f, 0.78f, 0.80f, 0.84f);
            if (u % 2 == 0) {
                addRotBox(6, ux, 2.26f, 22.28f, 0.24f, 0.24f, 0.035f, 12.f * (u - 2), 0.28f, 0.28f, 0.32f);
            } else {
                addRotBox(7, ux, 2.30f, 22.28f, 0.09f, 0.16f, 0.02f, 0.f, 0.82f, 0.84f, 0.86f);
            }
        }

        // Industrial Kitchen Supply Shelving along East Wall (x=28.9, z=17.4..19.7 — clear of Chica corner 27.2,20.6!)
        for (float sy : {0.55f, 1.20f, 1.85f}) {
            addRotBox(7, 29.05f, sy, 18.55f, 0.62f, 0.045f, 2.10f, 0.f, 0.70f, 0.74f, 0.78f);
        }
        for (float pz : {17.55f, 19.55f}) {
            addCyl(6, 28.78f, 0.f, pz, 0.025f, 0.025f, 2.15f, 6, 0.45f, 0.48f, 0.52f);
            addCyl(6, 29.32f, 0.f, pz, 0.025f, 0.025f, 2.15f, 6, 0.45f, 0.48f, 0.52f);
        }
        addRotBox(8, 29.05f, 0.595f, 18.00f, 0.46f, 0.38f, 0.52f, 6.f);
        addRotBox(8, 29.05f, 1.245f, 18.95f, 0.44f, 0.34f, 0.48f, -9.f);
        for (int c = 0; c < 4; ++c) {
            addCyl(7, 28.95f, 1.245f, 17.75f + c * 0.22f, 0.07f, 0.07f, 0.18f, 8, 0.82f, 0.74f, 0.68f);
        }
    }

    // -------------------------------------------------------------------------
    // B. BONNIE'S BACKSTAGE / STORAGE WAREHOUSE — Shelving, Crates, Spare Parts & Workbench Tools
    // -------------------------------------------------------------------------
    {
        for (float sy : {0.50f, 1.15f, 1.80f, 2.38f}) {
            addRotBox(6, 2.08f, sy, 8.45f, 0.78f, 0.04f, 1.38f, 0.f, 0.46f, 0.48f, 0.52f);
            addRotBox(6, 4.92f, sy, 3.92f, 1.22f, 0.04f, 0.66f, 0.f, 0.46f, 0.48f, 0.52f);
        }
        addRotBox(8, 2.08f, 0.54f, 8.15f, 0.48f, 0.42f, 0.48f, 9.f);
        addRotBox(8, 2.10f, 1.19f, 8.72f, 0.44f, 0.36f, 0.46f, -14.f);
        addRotBox(8, 2.06f, 1.84f, 8.30f, 0.50f, 0.40f, 0.50f, 5.f);
        addRotBox(2, 3.10f, 0.00f, 8.75f, 0.72f, 0.64f, 0.72f, 11.f, 0.78f, 0.70f, 0.58f);
        addRotBox(8, 3.12f, 0.64f, 8.72f, 0.52f, 0.44f, 0.52f, -18.f);
        addRotBox(8, 4.02f, 0.00f, 8.88f, 0.58f, 0.48f, 0.56f, -7.f);
        addRotBox(8, 4.95f, 0.54f, 3.92f, 0.52f, 0.42f, 0.46f, 12.f);
        addRotBox(8, 4.82f, 1.19f, 3.94f, 0.46f, 0.36f, 0.44f, -8.f);

        // Mechanic's Workbench tools (leaves fuse spot 3.15, 4.25 clear!)
        addRotBox(6, 2.25f, 0.885f, 4.18f, 0.34f, 0.36f, 0.32f, 24.f, 0.62f, 0.64f, 0.68f);
        addCyl(6, 2.18f, 1.08f, 4.34f, 0.045f, 0.045f, 0.06f, 8, 0.10f, 0.10f, 0.12f);
        addCyl(6, 2.33f, 1.08f, 4.30f, 0.045f, 0.045f, 0.06f, 8, 0.10f, 0.10f, 0.12f);
        addCyl(6, 2.68f, 0.89f, 4.08f, 0.055f, 0.055f, 0.40f, 8, 0.52f, 0.54f, 0.58f);
        addRotBox(1, 3.62f, 0.885f, 4.22f, 0.44f, 0.22f, 0.24f, -15.f, 0.92f, 0.24f, 0.24f);
        addRotBox(6, 3.62f, 1.105f, 4.22f, 0.20f, 0.04f, 0.04f, -15.f, 0.72f, 0.74f, 0.78f);
        addCyl(7, 1.86f, 0.885f, 4.30f, 0.07f, 0.07f, 0.19f, 8, 0.78f, 0.58f, 0.28f);
    }

    // -------------------------------------------------------------------------
    // C. SECURITY OFFICE SMALL DESK CLUTTER
    // -------------------------------------------------------------------------
    {
        addRotBox(10, 14.52f, 0.805f, 26.18f, 0.065f, 0.050f, 0.065f, 32.f, 0.90f, 0.88f, 0.82f);
        addRotBox(10, 15.46f, 0.805f, 26.20f, 0.055f, 0.045f, 0.055f, -40.f, 0.88f, 0.86f, 0.80f);
        addRotBox(10, 13.45f, 0.005f, 26.85f, 0.08f, 0.06f, 0.08f, 21.f, 0.86f, 0.84f, 0.78f);
    }

    // -------------------------------------------------------------------------
    // D. RESTROOMS, SUPPLY CLOSET, WAREHOUSE & POWER ROOM MICRO-PROPS
    //    (Real 3D Wet Floor Signs & crystal-clear reflective Water Puddles rendered separately!)
    // -------------------------------------------------------------------------
    {
        // Restrooms: 3 porcelain sinks + chrome faucets + trash bin
        for (float sx : {28.3f, 29.6f, 30.9f}) {
            addCyl(10, sx, 0.855f, 9.56f, 0.22f, 0.24f, 0.05f, 10, 0.90f, 0.92f, 0.94f);
            addCyl(7,  sx, 0.88f,  9.34f, 0.022f, 0.022f, 0.16f, 6, 0.86f, 0.88f, 0.92f);
        }
        addCyl(6, 26.85f, 0.f, 9.65f, 0.20f, 0.24f, 0.58f, 10, 0.32f, 0.34f, 0.38f);

        // Supply Closet: Leaning mop handle, bucket & shelf box
        addCyl(1, 5.15f, 0.f, 29.85f, 0.16f, 0.20f, 0.34f, 10, 0.22f, 0.42f, 0.74f);
        addRotBox(2, 5.20f, 0.15f, 29.85f, 0.04f, 1.45f, 0.04f, 15.f, 0.82f, 0.74f, 0.58f);
        addRotBox(8, 5.05f, 2.31f, 25.75f, 0.52f, 0.42f, 0.56f, 8.f);

        // Storage Warehouse: extra stacked cardboard boxes on high racks (leaves Warehouse Crate fuse spot 37.10, 20.10 clear!)
        addRotBox(8, 32.1f, 2.41f, 25.25f, 0.62f, 0.48f, 0.60f, 12.f);
        addRotBox(8, 33.4f, 2.41f, 25.20f, 0.58f, 0.44f, 0.56f, -9.f);
        addRotBox(8, 37.2f, 2.41f, 25.22f, 0.66f, 0.52f, 0.62f, 6.f);

        // Power Room: Industrial cable drums flanking Fuse Box (backed by playerOnly colliders!)
        addCyl(2, 12.65f, 0.f, 36.45f, 0.36f, 0.36f, 0.48f, 12, 0.68f, 0.58f, 0.46f);
        addCyl(6, 17.35f, 0.f, 36.45f, 0.32f, 0.32f, 0.52f, 12, 0.34f, 0.36f, 0.40f);
    }
}

void WorldMap::drawTexturedBox(float x, float y, float z, float sx, float sy, float sz, const sf::Texture& tex) const {
    sf::Texture::bind(&tex);
    const bool isWall = (&tex == &texWall_);
    const bool isDoor = (&tex == &texDoor_);
    const float kStep = (isWall || isDoor) ? 0.24f : 0.36f;
    int nx = std::max(1, static_cast<int>(std::ceil(sx / kStep)));
    int ny = std::max(1, static_cast<int>(std::ceil(sy / kStep)));
    int nz = std::max(1, static_cast<int>(std::ceil(sz / kStep)));

    float dx = sx / static_cast<float>(nx);
    float dy = sy / static_cast<float>(ny);
    float dz = sz / static_cast<float>(nz);
    float x1 = x + sx, y1 = y + sy, z1 = z + sz;

    static thread_local std::vector<WorldVertex> verts;
    verts.clear();
    auto pushQuad = [&](float nxv, float nyv, float nzv,
                        float ax, float ay, float az, float au, float av,
                        float bx, float by, float bz, float bu, float bv,
                        float cx, float cy, float cz, float cu, float cv,
                        float ex, float ey, float ez, float eu, float ev) {
        // WorldVertex field order: x, y, z, u, v, nx, ny, nz, r, g, b, a!
        WorldVertex a{ax, ay, az, au, av, nxv, nyv, nzv, 1.f, 1.f, 1.f, 1.f};
        WorldVertex b{bx, by, bz, bu, bv, nxv, nyv, nzv, 1.f, 1.f, 1.f, 1.f};
        WorldVertex c{cx, cy, cz, cu, cv, nxv, nyv, nzv, 1.f, 1.f, 1.f, 1.f};
        WorldVertex e{ex, ey, ez, eu, ev, nxv, nyv, nzv, 1.f, 1.f, 1.f, 1.f};
        verts.push_back(a); verts.push_back(b); verts.push_back(c);
        verts.push_back(a); verts.push_back(c); verts.push_back(e);
    };

    for (int iy = 0; iy < ny; ++iy) {
        float cy0 = y + iy * dy, cy1 = cy0 + dy;
        float v0 = isWall ? (1.f - cy0 / kCeilingH) : (1.f - static_cast<float>(iy) / ny);
        float v1 = isWall ? (1.f - cy1 / kCeilingH) : (1.f - static_cast<float>(iy + 1) / ny);
        for (int ix = 0; ix < nx; ++ix) {
            float cx0 = x + ix * dx, cx1 = cx0 + dx;
            float u0 = isWall ? (cx0 / kCeilingH) : (static_cast<float>(ix) / nx);
            float u1 = isWall ? (cx1 / kCeilingH) : (static_cast<float>(ix + 1) / nx);
            pushQuad(0.f, 0.f, 1.f,
                     cx0, cy0, z1, u0, v0, cx1, cy0, z1, u1, v0,
                     cx1, cy1, z1, u1, v1, cx0, cy1, z1, u0, v1);
        }
    }
    for (int iy = 0; iy < ny; ++iy) {
        float cy0 = y + iy * dy, cy1 = cy0 + dy;
        float v0 = isWall ? (1.f - cy0 / kCeilingH) : (1.f - static_cast<float>(iy) / ny);
        float v1 = isWall ? (1.f - cy1 / kCeilingH) : (1.f - static_cast<float>(iy + 1) / ny);
        for (int ix = 0; ix < nx; ++ix) {
            float cx0 = x + ix * dx, cx1 = cx0 + dx;
            float u0 = isWall ? (cx1 / kCeilingH) : (1.f - static_cast<float>(ix + 1) / nx);
            float u1 = isWall ? (cx0 / kCeilingH) : (1.f - static_cast<float>(ix) / nx);
            pushQuad(0.f, 0.f, -1.f,
                     cx1, cy0, z, u0, v0, cx0, cy0, z, u1, v0,
                     cx0, cy1, z, u1, v1, cx1, cy1, z, u0, v1);
        }
    }
    for (int iy = 0; iy < ny; ++iy) {
        float cy0 = y + iy * dy, cy1 = cy0 + dy;
        float v0 = isWall ? (1.f - cy0 / kCeilingH) : (1.f - static_cast<float>(iy) / ny);
        float v1 = isWall ? (1.f - cy1 / kCeilingH) : (1.f - static_cast<float>(iy + 1) / ny);
        for (int iz = 0; iz < nz; ++iz) {
            float cz0 = z + iz * dz, cz1 = cz0 + dz;
            float u0 = isWall ? (cz0 / kCeilingH) : (static_cast<float>(iz) / nz);
            float u1 = isWall ? (cz1 / kCeilingH) : (static_cast<float>(iz + 1) / nz);
            pushQuad(-1.f, 0.f, 0.f,
                     x, cy0, cz0, u0, v0, x, cy0, cz1, u1, v0,
                     x, cy1, cz1, u1, v1, x, cy1, cz0, u0, v1);
        }
    }
    for (int iy = 0; iy < ny; ++iy) {
        float cy0 = y + iy * dy, cy1 = cy0 + dy;
        float v0 = isWall ? (1.f - cy0 / kCeilingH) : (1.f - static_cast<float>(iy) / ny);
        float v1 = isWall ? (1.f - cy1 / kCeilingH) : (1.f - static_cast<float>(iy + 1) / ny);
        for (int iz = 0; iz < nz; ++iz) {
            float cz0 = z + iz * dz, cz1 = cz0 + dz;
            float u0 = isWall ? (cz1 / kCeilingH) : (static_cast<float>(iz + 1) / nz);
            float u1 = isWall ? (cz0 / kCeilingH) : (static_cast<float>(iz) / nz);
            pushQuad(1.f, 0.f, 0.f,
                     x1, cy0, cz1, u0, v0, x1, cy0, cz0, u1, v0,
                     x1, cy1, cz0, u1, v1, x1, cy1, cz1, u0, v1);
        }
    }
    for (int iz = 0; iz < nz; ++iz) {
        float cz0 = z + iz * dz, cz1 = cz0 + dz;
        for (int ix = 0; ix < nx; ++ix) {
            float cx0 = x + ix * dx, cx1 = cx0 + dx;
            pushQuad(0.f, 1.f, 0.f,
                     cx0, y1, cz1, 0.f, 1.f, cx1, y1, cz1, 1.f, 1.f,
                     cx1, y1, cz0, 1.f, 0.f, cx0, y1, cz0, 0.f, 0.f);
        }
    }
    if (!verts.empty()) {
        glDisableClientState(GL_COLOR_ARRAY);
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_NORMAL_ARRAY);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        const auto* ptr = verts.data();
        glVertexPointer(3, GL_FLOAT, sizeof(WorldVertex), &ptr->x);
        glTexCoordPointer(2, GL_FLOAT, sizeof(WorldVertex), &ptr->u);
        glNormalPointer(GL_FLOAT, sizeof(WorldVertex), &ptr->nx);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(verts.size()));
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisableClientState(GL_NORMAL_ARRAY);
        glDisableClientState(GL_VERTEX_ARRAY);
    }
}

void WorldMap::renderFloorOnly(float alpha, bool preserveVertexColor) const {
    sf::Texture::bind(&texFloor_);
    if (alpha >= 0.999f || preserveVertexColor) {
        glColor4f(1.f, 1.f, 1.f, alpha);
        drawBatch(floorBatch_, true);
    } else {
        glColor4f(0.88f, 0.88f, 0.90f, alpha);
        drawBatch(floorBatch_, false);
    }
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
        {
            float panelW = getCurtainPanelWidth();
            if (p.x >= 5.74f && p.x <= 5.96f && p.y >= 0.f && p.y <= kDoorH &&
                ((p.z >= 11.55f && p.z <= 11.55f + panelW) ||
                 (p.z >= 14.25f - panelW && p.z <= 14.25f))) {
                outHit = prev;
                return true;
            }
        }
        prev = p;
    }
    return false;
}

void WorldMap::renderShadowGeometry() const {
    // Fast depth-only geometry pass for Flashlight Shadow Map (walls, props, dynamic doors & curtains)
    drawBatch(floorBatch_, false);
    drawBatch(ceilingBatch_, false);
    for (size_t i = 0; i < staticBatches_.size(); ++i) {
        if (!staticBatches_[i].vertices.empty() || staticBatches_[i].vboVertexCount > 0) {
            drawBatch(staticBatches_[i], false);
        }
    }
    // Dynamic Pirate Cove curtains cast accurate shadows!
    float panelW = getCurtainPanelWidth();
    drawTexturedBox(5.78f, 0.f, 11.55f, 0.14f, kDoorH, panelW, texCurtain_);
    drawTexturedBox(5.78f, 0.f, 14.25f - panelW, 0.14f, kDoorH, panelW, texCurtain_);
    // Dynamic Blast Door panels cast shadows & block flashlight 100%
    for (const auto& d : doors_) {
        if (d.anim > 0.01f) {
            float h = kDoorH * d.anim;
            drawTexturedBox(d.x - 0.14f, kDoorH - h, d.z - d.width * 0.5f, 0.28f, h, d.width, texDoor_);
        }
    }
}

void WorldMap::render3D(float timeSec, float musicBoxLevel, bool, bool powerOutage, int installedBatteries, bool drawFloor, bool specularSheen, const sf::Vector3f* cullCamPos, float cullCamYawDeg, float maxPropDist) const {
    glc::color3f(1.f, 1.f, 1.f);

    const float noSpec[4]    = {0.0f, 0.0f, 0.0f, 1.f};
    const float floorSpec[4] = {0.34f, 0.34f, 0.38f, 1.f};
    const float matteSpec[4] = {0.04f, 0.04f, 0.04f, 1.f};
    const float woodSpec[4]  = {0.16f, 0.14f, 0.12f, 1.f};
    const float metalSpec[4] = {0.62f, 0.65f, 0.70f, 1.f};

    auto applySpec = [&](const float spec[4], float shininess) {
        if (specularSheen) {
            glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, spec);
            glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, shininess);
        } else {
            glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, noSpec);
            glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 0.f);
        }
    };

    if (drawFloor) {
        applySpec(floorSpec, 32.f);
        renderFloorOnly(1.0f, true);
    }

    applySpec(matteSpec, 6.f);
    sf::Texture::bind(&texCeiling_);
    drawBatch(ceilingBatch_, true);

    // Draw all baked static VBO batches (0..12 including seamless granite countertops texKind=11 & restroom mirror texKind=12)
    const sf::Texture* batchTex[13] = {
        &texWall_, &texCurtain_, &texStage_, &texDoor_, &texTablecloth_, &texPoster_,
        &texMetalProp_, &texKitchenSteel_, &texCardboard_, &texWetFloor_, &texPizzaBox_,
        &texCounterGranite_, &texMirror_
    };
    const float propMetalSpec[4] = {0.26f, 0.27f, 0.30f, 1.f};
    const float stainlessSpec[4] = {0.48f, 0.50f, 0.54f, 1.f};
    const float graniteSpec[4]   = {0.38f, 0.38f, 0.42f, 1.f};
    const float mirrorSpec[4]    = {0.72f, 0.76f, 0.80f, 1.f};
    for (size_t i = 0; i < staticBatches_.size() && i < 13; ++i) {
        if (staticBatches_[i].vertices.empty() && staticBatches_[i].vboVertexCount == 0) continue;
        if (i == 3) {
            applySpec(metalSpec, 52.f);
        } else if (i == 12) {
            applySpec(mirrorSpec, 68.f);
        } else if (i == 7) {
            applySpec(stainlessSpec, 42.f);
        } else if (i == 11) {
            applySpec(graniteSpec, 36.f);
        } else if (i == 6) {
            applySpec(propMetalSpec, 28.f);
        } else if (i == 2) {
            applySpec(woodSpec, 18.f);
        } else {
            applySpec(matteSpec, 6.f);
        }
        sf::Texture::bind(batchTex[i]);
        drawBatch(staticBatches_[i], true);
    }

    // Draw all real 3D ObjModel Props extracted from newmodels/ (opaque pass first, then alpha-blended decals/cobwebs)
    if (!propInstances_.empty()) {
        const float maxDist2 = maxPropDist * maxPropDist;
        const float camYawRad = cullCamYawDeg * (3.14159265359f / 180.f);
        const float camFwdX = std::sin(camYawRad);
        const float camFwdZ = -std::cos(camYawRad);

        applySpec(woodSpec, 18.f);
        glc::color3f(1.f, 1.f, 1.f);
        for (int pass = 0; pass < 2; ++pass) {
            const bool alphaPass = (pass == 1);
            if (alphaPass) {
                glDepthMask(GL_FALSE);
            }
            for (const auto& pi : propInstances_) {
                if (pi.alphaBlend != alphaPass) continue;
                if (pi.propId < 0 || pi.propId >= PropCount) continue;
                if (cullCamPos != nullptr) {
                    float dx = pi.x - cullCamPos->x;
                    float dz = pi.z - cullCamPos->z;
                    float d2 = dx * dx + dz * dz;
                    if (d2 > maxDist2) continue;
                    if (d2 > 10.24f) { // > 3.2m away: skip props well behind the camera
                        float invD = 1.f / std::sqrt(d2);
                        float dot = (dx * invD) * camFwdX + (dz * invD) * camFwdZ;
                        if (dot < -0.25f) continue;
                    }
                }
                if (!propLoaded_[static_cast<size_t>(pi.propId)]) {
#if defined(FNN_ANDROID)
                    if (pi.propId == PropVentPanel && !alphaPass) {
                        glPushMatrix();
                        glTranslatef(pi.x, pi.y, pi.z);
                        if (std::abs(pi.yawDeg) > 0.01f) glRotatef(pi.yawDeg, 0.f, 1.f, 0.f);
                        if (std::abs(pi.pitchDeg) > 0.01f) glRotatef(pi.pitchDeg, 1.f, 0.f, 0.f);
                        glDisable(GL_TEXTURE_2D);
                        bindWhiteTexture();
                        glc::color3f(0.24f, 0.26f, 0.29f);
                        glc::drawSolidBox(-0.34f * pi.sx, -0.22f * pi.sy, -0.025f * pi.sz,
                                           0.68f * pi.sx,  0.44f * pi.sy,  0.050f * pi.sz);
                        glc::color3f(0.08f, 0.09f, 0.10f);
                        glc::drawSolidBox(-0.28f * pi.sx, -0.16f * pi.sy, -0.032f * pi.sz,
                                           0.56f * pi.sx,  0.32f * pi.sy,  0.064f * pi.sz);
                        glc::color3f(1.f, 1.f, 1.f);
                        glEnable(GL_TEXTURE_2D);
                        glPopMatrix();
                    }
#endif
                    continue;
                }
                glPushMatrix();
                glTranslatef(pi.x, pi.y, pi.z);
                if (std::abs(pi.yawDeg) > 0.01f) glRotatef(pi.yawDeg, 0.f, 1.f, 0.f);
                if (std::abs(pi.pitchDeg) > 0.01f) glRotatef(pi.pitchDeg, 1.f, 0.f, 0.f);
                if (pi.propId == PropDiningTable) {
                    applySpec(matteSpec, 4.f);
#if defined(FNN_ANDROID)
                    propModels_[static_cast<size_t>(pi.propId)].renderProp(pi.sx, pi.sy, pi.sz, false);
#else
                    propModels_[static_cast<size_t>(pi.propId)].renderClothProp(pi.sx, pi.sy, pi.sz, timeSec, pi.x * 0.7f + pi.z * 0.5f);
#endif
                    applySpec(woodSpec, 18.f);
                } else {
                    propModels_[static_cast<size_t>(pi.propId)].renderProp(pi.sx, pi.sy, pi.sz, alphaPass);
                }
                glPopMatrix();
            }
            if (alphaPass) {
                glDepthMask(GL_TRUE);
            }
        }
        glEnable(GL_TEXTURE_2D);
        glc::color3f(1.f, 1.f, 1.f);
    }

    // Dynamic Pirate Cove Curtains (z=11.6..14.2 at x=5.82)
    {
        applySpec(matteSpec, 6.f);
        float halfSpan = 1.35f;
        float panelW = std::max(0.20f, halfSpan * (1.f - curtainOpenAnim_));
        drawTexturedBox(5.78f, 0.f, 11.55f, 0.14f, kDoorH, panelW, texCurtain_);
        drawTexturedBox(5.78f, 0.f, 14.25f - panelW, 0.14f, kDoorH, panelW, texCurtain_);
    }

    // Framed Two-Men Photo canvas above Security Office Desk (frame is baked in staticBatches_[2])
    {
        applySpec(woodSpec, 14.f);
        glc::color3f(1.f, 1.f, 1.f);
        sf::Texture::bind(&texOfficePhoto_);
        glc::drawTexturedQuad(0.f, 0.f, 1.f,
                              14.425f, 1.425f, 25.039f, 0.f, 1.f,
                              15.575f, 1.425f, 25.039f, 1.f, 1.f,
                              15.575f, 2.575f, 25.039f, 1.f, 0.f,
                              14.425f, 2.575f, 25.039f, 0.f, 0.f);
    }

    // Decorative monitor screen glass on Office desk
    {
        glDisable(GL_TEXTURE_2D);
        bindWhiteTexture();
        float zeroEmit[4] = {0.f, 0.f, 0.f, 1.f};
        float scrEmit[4] = {
            powerOutage ? 0.0f : 0.05f,
            powerOutage ? 0.0f : 0.09f,
            powerOutage ? 0.0f : 0.08f,
            1.f
        };
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, scrEmit);
        glc::color3f(powerOutage ? 0.04f : 0.08f, powerOutage ? 0.04f : 0.13f, powerOutage ? 0.05f : 0.11f);
        glc::drawSolidQuad(0.f, 0.f, 1.f,
                           14.69f, 1.02f, 25.785f,
                           15.31f, 1.02f, 25.785f,
                           15.31f, 1.38f, 25.785f,
                           14.69f, 1.38f, 25.785f);
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zeroEmit);
        glc::color3f(1.f, 1.f, 1.f);
        glEnable(GL_TEXTURE_2D);
    }

    // Dynamic Blast Door Panels & Illuminated Control Buttons (frames/housings baked into VBO)
    for (const auto& d : doors_) {
        glc::color3f(1.f, 1.f, 1.f);
        const float zMin = d.z - d.width * 0.5f;
        const float zMax = d.z + d.width * 0.5f;
        const bool isLeft = (d.x < 15.f);

        applySpec(metalSpec, 60.f);
        if (d.anim > 0.01f) {
            float h = kDoorH * d.anim;
            drawTexturedBox(d.x - 0.14f, kDoorH - h, zMin, 0.28f, h, d.width, texDoor_);
        }

        const float wallInnerX = isLeft ? 12.100f : 17.900f;
        const float panelZ = zMax + 0.25f; // z = 29.75..30.11 (center 29.93f)

        // Flush wall-mounted industrial Door Control Button (proper CCW winding for both Left +X & Right -X faces!)
        glDisable(GL_TEXTURE_2D);
        bindWhiteTexture();
        float zeroEmit[4] = {0.f, 0.f, 0.f, 1.f};
        float pulseClosed = 0.84f + 0.16f * std::sin(timeSec * 5.2f);
        float emitD[4] = {
            powerOutage ? 0.03f : (d.closed ? (0.98f * pulseClosed) : 0.08f),
            powerOutage ? 0.03f : (d.closed ? 0.08f : 0.96f),
            powerOutage ? 0.03f : (d.closed ? 0.10f : 0.24f),
            1.f
        };
        float faceX = isLeft ? (wallInnerX + 0.070f) : (wallInnerX - 0.070f);
        float nrmX = isLeft ? 1.f : -1.f;
        auto drawWallQuad = [&](float qx, float y0, float y1, float z0, float z1) {
            if (isLeft) {
                glc::drawSolidQuad(1.f, 0.f, 0.f,
                                   qx, y0, z1, qx, y0, z0, qx, y1, z0, qx, y1, z1);
            } else {
                glc::drawSolidQuad(-1.f, 0.f, 0.f,
                                   qx, y0, z0, qx, y0, z1, qx, y1, z1, qx, y1, z0);
            }
        };

        // Dark recessed control faceplate seated flush on the steel control box
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zeroEmit);
        glc::color3f(0.08f, 0.09f, 0.11f);
        drawWallQuad(faceX, 1.09f, 1.54f, panelZ + 0.04f, panelZ + 0.32f);

        // 4 subtle brushed-steel corner screws on faceplate
        float screwX = faceX + nrmX * 0.005f;
        glc::color3f(0.32f, 0.34f, 0.38f);
        for (float sy : {1.115f, 1.505f}) {
            for (float sz : {panelZ + 0.06f, panelZ + 0.285f}) {
                drawWallQuad(screwX, sy, sy + 0.016f, sz, sz + 0.016f);
            }
        }

        // Clean chamfered metallic button collar (centered nicely — NO double stacked green bars!)
        float collarX = faceX + nrmX * 0.006f;
        glc::color3f(0.22f, 0.24f, 0.27f);
        drawWallQuad(collarX, 1.17f, 1.46f, panelZ + 0.075f, panelZ + 0.285f);

        // Single clean tactile illuminated push-button cap (Green = OPEN, Pulsing Red = CLOSED; depresses when closed!)
        float pressDepth = d.closed ? 0.013f : 0.030f;
        float btnOuterX = faceX + nrmX * pressDepth;
        float bz0 = panelZ + 0.095f, bz1 = panelZ + 0.265f;
        float by0 = 1.19f, by1 = 1.44f;
        float bx0 = std::min(faceX, btnOuterX), bx1 = std::max(faceX, btnOuterX);
        float btnEmit[4] = {emitD[0] * 0.90f, emitD[1] * 0.90f, emitD[2] * 0.90f, 1.f};
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, btnEmit);
        glc::color3f(btnEmit[0], btnEmit[1], btnEmit[2]);
        glc::drawSolidBox(bx0, by0, bz0, bx1 - bx0, by1 - by0, bz1 - bz0);

        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zeroEmit);
        glc::color3f(1.f, 1.f, 1.f);
        glEnable(GL_TEXTURE_2D);
    }
    (void)musicBoxLevel;

    glDisable(GL_TEXTURE_2D);
    bindWhiteTexture();

    // Redesigned Industrial 3-Bay Fuse Box Rack in Power Restoration Room (z=36.90..37.55, front face at z=36.90 facing -Z!)
    {
        float fbx = 15.0f, frontZ = 36.885f;
        float zero[4] = {0.f, 0.f, 0.f, 1.f};

        // Top industrial status beacon (Green when powered, pulsing Red during Power Outage)
        float pulse = 0.5f + 0.5f * std::sin(timeSec * 6.f);
        float beacon[4] = {
            powerOutage ? (0.90f + 0.10f * pulse) : 0.12f,
            powerOutage ? 0.06f : 0.98f,
            0.12f,
            1.f
        };
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, beacon);
        glc::color3f(beacon[0], beacon[1], beacon[2]);
        glc::drawSolidBox(fbx - 0.12f, 1.66f, 37.12f, 0.24f, 0.18f, 0.22f);

        // Recessed inner bay faceplate on front of steel cabinet (facing -Z toward room center)
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zero);
        glc::color3f(0.11f, 0.12f, 0.14f);
        glc::drawSolidQuad(0.f, 0.f, -1.f,
                           fbx + 0.50f, 0.52f, frontZ,
                           fbx - 0.50f, 0.52f, frontZ,
                           fbx - 0.50f, 1.52f, frontZ,
                           fbx + 0.50f, 1.52f, frontZ);

        // Yellow high-voltage warning badge above fuse bays
        float warn[4] = {0.92f, 0.76f, 0.14f, 1.f};
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, warn);
        glc::color3f(0.92f, 0.76f, 0.14f);
        {
            const float triPos[9] = {
                fbx + 0.16f, 1.24f, frontZ - 0.008f,
                fbx - 0.16f, 1.24f, frontZ - 0.008f,
                fbx,         1.48f, frontZ - 0.008f
            };
            const float triNrm[9] = {0.f, 0.f, -1.f, 0.f, 0.f, -1.f, 0.f, 0.f, -1.f};
            glEnableClientState(GL_VERTEX_ARRAY);
            glEnableClientState(GL_NORMAL_ARRAY);
            glVertexPointer(3, GL_FLOAT, 0, triPos);
            glNormalPointer(GL_FLOAT, 0, triNrm);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            glDisableClientState(GL_NORMAL_ARRAY);
            glDisableClientState(GL_VERTEX_ARRAY);
        }

        // Heavy breaker throw-lever on right side of Fuse Box (down during outage, up when restored)
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zero);
        glc::color3f(0.24f, 0.25f, 0.28f);
        float leverY0 = powerOutage ? 0.76f : 1.06f;
        float leverY1 = powerOutage ? 1.08f : 1.40f;
        glc::drawSolidBox(fbx + 0.60f, leverY0, 37.14f, 0.09f, leverY1 - leverY0, 0.08f);
        glc::color3f(0.78f, 0.16f, 0.16f);
        glc::drawSolidBox(fbx + 0.58f, powerOutage ? 0.72f : 1.38f, 37.10f, 0.14f, 0.09f, 0.16f);

        // 3 Distinct Industrial Fuse Bays with copper clips, LED status indicators & seated cartridge fuses!
        for (int s = 0; s < 3; ++s) {
            float sx = fbx - 0.30f + static_cast<float>(s) * 0.30f;
            bool filled = (s < installedBatteries) || !powerOutage;

            // Copper contact clips top & bottom of each fuse socket
            glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zero);
            glc::color3f(0.76f, 0.48f, 0.22f);
            glc::drawSolidBox(sx - 0.045f, 0.62f, frontZ - 0.045f, 0.09f, 0.045f, 0.05f);
            glc::drawSolidBox(sx - 0.045f, 0.94f, frontZ - 0.045f, 0.09f, 0.045f, 0.05f);

            // Status LED directly above each bay (Green = Seated, Pulsing Red = Missing Fuse)
            float sCol[4] = {filled ? 0.12f : (0.72f + 0.24f * pulse), filled ? 0.95f : 0.10f, 0.14f, 1.f};
            glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, sCol);
            glc::color3f(sCol[0], sCol[1], sCol[2]);
            glc::drawSolidBox(sx - 0.045f, 1.06f, frontZ - 0.025f, 0.09f, 0.055f, 0.03f);

            if (filled) {
                renderFuseCartridge(sx, 0.65f, frontZ - 0.035f, 0.f, true, false, timeSec);
            }
        }
    }

    // 3 Collectible Industrial Cartridge Fuses resting flush on real surfaces (workbenches/counters/crates/tables — never floating!)
    float zero[4] = {0.f, 0.f, 0.f, 1.f};
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zero);
    for (size_t i = 0; i < batteries_.size(); ++i) {
        const auto& b = batteries_[i];
        if (b.collected) continue;
        float yaw = 18.f + static_cast<float>(i) * 41.f;
        renderFuseCartridge(b.x, b.y, b.z, yaw, false, true, timeSec);
    }

    // Collectible Flashlight Batteries (spawned every 180s)
    float bob = std::sin(timeSec * 3.5f) * 0.035f;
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
            glc::color3f(0.25f, 0.72f, 0.95f);
            glc::drawSolidBox(b.x - 0.06f, 0.30f + bob, b.z - 0.06f, 0.12f, 0.22f, 0.12f);
        }
    }
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zero);
    // Restore neutral specular so animatronics do not inherit blast-door steel sheen
    const float animSpec[4] = {0.18f, 0.18f, 0.20f, 1.f};
    applySpec(animSpec, 20.f);
    glEnable(GL_TEXTURE_2D);
}

void WorldMap::renderFuseCartridge(float x, float y, float z, float yawDeg, bool installed, bool glowing, float timeSec) const {
    glDisable(GL_TEXTURE_2D);
    bindWhiteTexture();
    float zero[4] = {0.f, 0.f, 0.f, 1.f};
    float pulse = 0.65f + 0.35f * std::sin(timeSec * 4.4f + x + z);

    glPushMatrix();
    glTranslatef(x, y, z);
    if (!installed) {
        // Lay horizontally flush on workbench/table/crate surface (radius ~0.042m)
        glRotatef(yawDeg, 0.f, 1.f, 0.f);
        glTranslatef(0.f, 0.045f, 0.f);
        glRotatef(90.f, 0.f, 0.f, 1.f);
    } else {
        // Seated vertically between Fuse Box copper contact clips (y=0.65..0.95)
        glTranslatef(0.f, 0.15f, 0.f);
    }

    // Bottom & Top Brass/Copper Cartridge End Caps
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zero);
    glc::color3f(0.84f, 0.56f, 0.22f);
    glc::drawSolidBox(-0.046f, -0.145f, -0.046f, 0.092f, 0.052f, 0.092f);
    glc::drawSolidBox(-0.046f,  0.093f, -0.046f, 0.092f, 0.052f, 0.092f);

    // Central Ceramic/Glass Fuse Cartridge Body
    float bodyEmit[4] = {
        glowing ? (0.14f * pulse) : 0.02f,
        glowing ? (0.58f * pulse) : 0.18f,
        glowing ? (0.26f * pulse) : 0.06f,
        1.f
    };
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, bodyEmit);
    glc::color3f(glowing ? 0.26f : 0.22f, glowing ? 0.88f : 0.72f, glowing ? 0.40f : 0.30f);
    glc::drawSolidBox(-0.038f, -0.093f, -0.038f, 0.076f, 0.186f, 0.076f);

    // High-visibility amber-green filament strip running along cartridge so it's readable in dark rooms
    float stripEmit[4] = {
        glowing ? (0.45f * pulse) : 0.08f,
        glowing ? (0.98f * pulse) : 0.65f,
        glowing ? (0.35f * pulse) : 0.18f,
        1.f
    };
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, stripEmit);
    glc::color3f(stripEmit[0], stripEmit[1], stripEmit[2]);
    glc::drawSolidBox(-0.042f, -0.060f, -0.014f, 0.084f, 0.120f, 0.028f);
    glc::drawSolidBox(-0.014f, -0.060f, -0.042f, 0.028f, 0.120f, 0.084f);

    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, zero);
    glPopMatrix();
}

void WorldMap::renderAtmosphericOverlays(float timeSec,
                                         sf::Vector3f camPos,
                                         sf::Vector3f flashlightDir,
                                         bool flashlightOn,
                                         bool powerOutage) const {
    const GLboolean lightWas = glIsEnabled(GL_LIGHTING);
    const GLboolean texWas   = glIsEnabled(GL_TEXTURE_2D);
    const GLboolean blendWas = glIsEnabled(GL_BLEND);

    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glDepthMask(GL_FALSE);

    // =========================================================================
    // 1. TRANSPARENT GLOSSY REFLECTIVE WATER PUDDLES (Fresnel + Blinn-Phong Flashlight Glare!)
    //    - Checkered floor & mirror reflection remain crystal-clear through the water
    //    - Subtle animated surface ripples shimmer & bounce flashlight beams realistically!
    // =========================================================================
    if (!waterPuddles_.empty()) {
        glDisable(GL_TEXTURE_2D);
        bindWhiteTexture();

        static thread_local std::vector<float> pPos;
        static thread_local std::vector<float> pCol;
        auto pushTriCol = [&](sf::Vector3f a, const float ca[4],
                              sf::Vector3f b, const float cb[4],
                              sf::Vector3f c, const float cc[4]) {
            pPos.insert(pPos.end(), {a.x, a.y, a.z, b.x, b.y, b.z, c.x, c.y, c.z});
            pCol.insert(pCol.end(), {ca[0], ca[1], ca[2], ca[3], cb[0], cb[1], cb[2], cb[3], cc[0], cc[1], cc[2], cc[3]});
        };

        auto puddleShape = [](float ang, float seed) -> float {
            return 0.78f + 0.13f * std::sin(ang * 2.f + seed)
                         + 0.08f * std::cos(ang * 3.f - seed * 1.4f)
                         + 0.04f * std::sin(ang * 5.f + seed * 2.1f);
        };

        constexpr int kSegs = 32;
        constexpr float kTwoPi = 6.2831853f;
        const float yWater = 0.007f;

        // Pass A: Crystal-clear translucent wet film (smooth feathered edges, zero harsh black edges!)
        pPos.clear();
        pCol.clear();
        for (const auto& wp : waterPuddles_) {
            float dCam = std::hypot(wp.x - camPos.x, wp.z - camPos.z);
            if (dCam > 19.0f) continue;

            sf::Vector3f ctr{wp.x, yWater, wp.z};
            const float cInner[4] = {0.06f, 0.12f, 0.17f, 0.24f};
            const float cMid[4]   = {0.08f, 0.14f, 0.19f, 0.17f};
            const float cEdge[4]  = {0.14f, 0.20f, 0.26f, 0.00f};

            for (int i = 0; i < kSegs; ++i) {
                float a0 = (static_cast<float>(i) / kSegs) * kTwoPi;
                float a1 = (static_cast<float>(i + 1) / kSegs) * kTwoPi;
                float s0 = puddleShape(a0, wp.seed);
                float s1 = puddleShape(a1, wp.seed);
                sf::Vector3f m0{wp.x + std::cos(a0) * wp.rx * s0 * 0.68f, yWater, wp.z + std::sin(a0) * wp.rz * s0 * 0.68f};
                sf::Vector3f m1{wp.x + std::cos(a1) * wp.rx * s1 * 0.68f, yWater, wp.z + std::sin(a1) * wp.rz * s1 * 0.68f};
                sf::Vector3f e0{wp.x + std::cos(a0) * wp.rx * s0,         yWater, wp.z + std::sin(a0) * wp.rz * s0};
                sf::Vector3f e1{wp.x + std::cos(a1) * wp.rx * s1,         yWater, wp.z + std::sin(a1) * wp.rz * s1};
                pushTriCol(ctr, cInner, m1, cMid, m0, cMid);
                pushTriCol(m0, cMid, m1, cMid, e1, cEdge);
                pushTriCol(m0, cMid, e1, cEdge, e0, cEdge);
            }
        }
        if (!pPos.empty()) {
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glEnableClientState(GL_VERTEX_ARRAY);
            glEnableClientState(GL_COLOR_ARRAY);
            glVertexPointer(3, GL_FLOAT, 0, pPos.data());
            glColorPointer(4, GL_FLOAT, 0, pCol.data());
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(pPos.size() / 3));
            glDisableClientState(GL_COLOR_ARRAY);
            glDisableClientState(GL_VERTEX_ARRAY);
        }

        // Pass B: Real-time Additive Fresnel & Flashlight Specular Water Glint + Calm Ripple Shimmer!
        pPos.clear();
        pCol.clear();
        auto evalWaterGlint = [&](sf::Vector3f p, float radialFactor, float outCol[4]) {
            float vx = camPos.x - p.x, vy = camPos.y - p.y, vz = camPos.z - p.z;
            float vLen = std::max(0.05f, std::sqrt(vx * vx + vy * vy + vz * vz));
            float invV = 1.f / vLen;
            vx *= invV; vy *= invV; vz *= invV;

            // Gentle animated water surface micro-ripple normal
            float ripX = std::sin(p.x * 16.f + timeSec * 1.9f) * 0.045f
                       + std::cos(p.z * 21.f - timeSec * 1.4f) * 0.025f;
            float ripZ = std::cos(p.z * 17.f + timeSec * 1.6f) * 0.045f
                       + std::sin(p.x * 19.f + timeSec * 1.3f) * 0.025f;
            float nLen = std::sqrt(ripX * ripX + 1.f + ripZ * ripZ);
            float nx = ripX / nLen, ny = 1.f / nLen, nz = ripZ / nLen;

            float ndv = std::clamp(nx * vx + ny * vy + nz * vz, 0.f, 1.f);
            float fresnel = 0.08f + 0.92f * std::pow(1.f - ndv, 3.6f);

            // Subtle ambient wet ceiling reflection (even without flashlight)
            float ambSheen = (powerOutage ? 0.05f : 0.14f) * fresnel;

            // Real Blinn-Phong flashlight specular glare bouncing off the water surface!
            float flashSpec = 0.f;
            if (flashlightOn) {
                float spotCos = (-vx) * flashlightDir.x + (-vy) * flashlightDir.y + (-vz) * flashlightDir.z;
                float cone = std::clamp((spotCos - 0.80f) / (0.985f - 0.80f), 0.f, 1.f);
                cone = cone * cone * (3.f - 2.f * cone);
                float atten = 1.f / (1.f + 0.055f * vLen * vLen);
                // Specular highlight & ripple sparkle when flashlight illuminates the water
                float specSharp = std::pow(ndv, 10.f) * 0.55f + fresnel * 0.85f;
                float rippleGlint = 0.72f + 0.28f * std::sin(p.x * 26.f + p.z * 22.f + timeSec * 3.2f);
                flashSpec = cone * atten * specSharp * rippleGlint * 1.25f;
            }

            float edgeFade = std::clamp(1.f - radialFactor * radialFactor, 0.f, 1.f);
            float rimSparkle = (radialFactor > 0.65f && radialFactor < 0.98f) ? (0.14f * (1.f - std::abs(radialFactor - 0.84f) / 0.16f)) : 0.f;
            float total = std::clamp((ambSheen + flashSpec) * edgeFade + (ambSheen * 0.5f + flashSpec * 0.7f) * rimSparkle, 0.f, 0.92f);

            outCol[0] = 0.74f * total + 0.22f * flashSpec * edgeFade;
            outCol[1] = 0.86f * total + 0.14f * flashSpec * edgeFade;
            outCol[2] = 0.96f * total + 0.06f * flashSpec * edgeFade;
            outCol[3] = total;
        };

        for (const auto& wp : waterPuddles_) {
            float dCam = std::hypot(wp.x - camPos.x, wp.z - camPos.z);
            if (dCam > 19.0f) continue;

            sf::Vector3f ctr{wp.x, yWater + 0.002f, wp.z};
            float cCtr[4], cM0[4], cM1[4], cE0[4], cE1[4];
            evalWaterGlint(ctr, 0.f, cCtr);

            for (int i = 0; i < kSegs; ++i) {
                float a0 = (static_cast<float>(i) / kSegs) * kTwoPi;
                float a1 = (static_cast<float>(i + 1) / kSegs) * kTwoPi;
                float s0 = puddleShape(a0, wp.seed);
                float s1 = puddleShape(a1, wp.seed);
                sf::Vector3f m0{wp.x + std::cos(a0) * wp.rx * s0 * 0.72f, yWater + 0.002f, wp.z + std::sin(a0) * wp.rz * s0 * 0.72f};
                sf::Vector3f m1{wp.x + std::cos(a1) * wp.rx * s1 * 0.72f, yWater + 0.002f, wp.z + std::sin(a1) * wp.rz * s1 * 0.72f};
                sf::Vector3f e0{wp.x + std::cos(a0) * wp.rx * s0,         yWater + 0.002f, wp.z + std::sin(a0) * wp.rz * s0};
                sf::Vector3f e1{wp.x + std::cos(a1) * wp.rx * s1,         yWater + 0.002f, wp.z + std::sin(a1) * wp.rz * s1};
                evalWaterGlint(m0, 0.72f, cM0);
                evalWaterGlint(m1, 0.72f, cM1);
                evalWaterGlint(e0, 1.00f, cE0);
                evalWaterGlint(e1, 1.00f, cE1);
                pushTriCol(ctr, cCtr, m1, cM1, m0, cM0);
                pushTriCol(m0, cM0, m1, cM1, e1, cE1);
                pushTriCol(m0, cM0, e1, cE1, e0, cE0);
            }
        }
        if (!pPos.empty()) {
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            glEnableClientState(GL_VERTEX_ARRAY);
            glEnableClientState(GL_COLOR_ARRAY);
            glVertexPointer(3, GL_FLOAT, 0, pPos.data());
            glColorPointer(4, GL_FLOAT, 0, pCol.data());
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(pPos.size() / 3));
            glDisableClientState(GL_COLOR_ARRAY);
            glDisableClientState(GL_VERTEX_ARRAY);
        }
    }

    // =========================================================================
    // 2. SUBTLE DRIFTING COLD MIST / SMOKE WISPS FROM SELECTED VENT PANELS
    // =========================================================================
    if (!ventSmokes_.empty() && texVentSmoke_.getSize().x > 0) {
        glEnable(GL_TEXTURE_2D);
        sf::Texture::bind(&texVentSmoke_);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        // Extract camera right & up vectors from current ModelView matrix for smooth camera-facing mist puffs
        float mv[16] = {};
        glGetFloatv(GL_MODELVIEW_MATRIX, mv);
        sf::Vector3f camRight{mv[0], mv[4], mv[8]};
        sf::Vector3f camUp{mv[1], mv[5], mv[9]};

        static thread_local std::vector<float> sPos;
        static thread_local std::vector<float> sUv;
        static thread_local std::vector<float> sCol;
        sPos.clear(); sUv.clear(); sCol.clear();

        constexpr int kPuffsPerVent = 5;
        constexpr float kLifeSec = 4.6f;

        for (const auto& vs : ventSmokes_) {
            float dCam = std::hypot(vs.x - camPos.x, vs.z - camPos.z);
            if (dCam > 18.0f || dCam < 0.45f) continue;

            // Slight pale highlight if flashlight points near the vent mist
            float dx = vs.x - camPos.x, dy = vs.y - camPos.y, dz = vs.z - camPos.z;
            float invD = 1.f / std::max(0.1f, std::sqrt(dx * dx + dy * dy + dz * dz));
            float flBoost = 0.f;
            if (flashlightOn) {
                float dotF = (dx * invD) * flashlightDir.x + (dy * invD) * flashlightDir.y + (dz * invD) * flashlightDir.z;
                flBoost = std::clamp((dotF - 0.78f) / 0.20f, 0.f, 1.f) * (1.f / (1.f + 0.04f * dCam * dCam));
            }

            for (int k = 0; k < kPuffsPerVent; ++k) {
                float age = std::fmod(timeSec + vs.phase + static_cast<float>(k) * (kLifeSec / kPuffsPerVent), kLifeSec);
                float u = age / kLifeSec; // 0..1 normalized lifetime

                // Drift gently out of vent louvers, curl slightly downward (cool AC vapor) then dissipate
                float outDist = 0.06f + u * 0.92f;
                float curlLat = std::sin(age * 1.45f + vs.phase + static_cast<float>(k) * 1.7f) * (0.06f + u * 0.22f);
                float driftY  = -0.05f * u - 0.16f * u * u + std::cos(age * 1.1f + k) * 0.04f;
                float perpX = -vs.dirZ, perpZ = vs.dirX;

                sf::Vector3f c{
                    vs.x + vs.dirX * outDist + perpX * curlLat,
                    vs.y + driftY,
                    vs.z + vs.dirZ * outDist + perpZ * curlLat
                };
                float halfSz = 0.16f + u * 0.44f;

                // Smooth fade in & slow dissipate — super subtle, never blocks gameplay view!
                float fadeIn  = std::clamp(u / 0.22f, 0.f, 1.f);
                float fadeOut = std::clamp((1.f - u) / 0.55f, 0.f, 1.f);
                float baseAlpha = (powerOutage ? 0.065f : 0.105f) + flBoost * 0.11f;
                float alpha = fadeIn * fadeOut * fadeOut * baseAlpha;
                if (alpha < 0.004f) continue;

                float r = 0.72f + flBoost * 0.22f;
                float g = 0.78f + flBoost * 0.18f;
                float b = 0.85f + flBoost * 0.12f;

                sf::Vector3f p0{c.x - (camRight.x + camUp.x) * halfSz, c.y - (camRight.y + camUp.y) * halfSz, c.z - (camRight.z + camUp.z) * halfSz};
                sf::Vector3f p1{c.x + (camRight.x - camUp.x) * halfSz, c.y + (camRight.y - camUp.y) * halfSz, c.z + (camRight.z - camUp.z) * halfSz};
                sf::Vector3f p2{c.x + (camRight.x + camUp.x) * halfSz, c.y + (camRight.y + camUp.y) * halfSz, c.z + (camRight.z + camUp.z) * halfSz};
                sf::Vector3f p3{c.x - (camRight.x - camUp.x) * halfSz, c.y - (camRight.y - camUp.y) * halfSz, c.z - (camRight.z - camUp.z) * halfSz};

                sPos.insert(sPos.end(), {p0.x, p0.y, p0.z, p1.x, p1.y, p1.z, p2.x, p2.y, p2.z,
                                         p0.x, p0.y, p0.z, p2.x, p2.y, p2.z, p3.x, p3.y, p3.z});
                sUv.insert(sUv.end(), {0.f, 1.f, 1.f, 1.f, 1.f, 0.f,
                                       0.f, 1.f, 1.f, 0.f, 0.f, 0.f});
                for (int q = 0; q < 6; ++q) {
                    sCol.insert(sCol.end(), {r, g, b, alpha});
                }
            }
        }
        if (!sPos.empty()) {
            glEnableClientState(GL_VERTEX_ARRAY);
            glEnableClientState(GL_TEXTURE_COORD_ARRAY);
            glEnableClientState(GL_COLOR_ARRAY);
            glVertexPointer(3, GL_FLOAT, 0, sPos.data());
            glTexCoordPointer(2, GL_FLOAT, 0, sUv.data());
            glColorPointer(4, GL_FLOAT, 0, sCol.data());
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(sPos.size() / 3));
            glDisableClientState(GL_COLOR_ARRAY);
            glDisableClientState(GL_TEXTURE_COORD_ARRAY);
            glDisableClientState(GL_VERTEX_ARRAY);
        }
    }

    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (!blendWas) glDisable(GL_BLEND);
    if (lightWas)  glEnable(GL_LIGHTING);
    if (texWas)    glEnable(GL_TEXTURE_2D);
    glc::color3f(1.f, 1.f, 1.f);
}

} // namespace fnn
