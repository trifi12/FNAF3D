#include "Game.h"
#include "GLCompat.h"
#include "Platform.h"

#include <SFML/Window/Context.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace fnn {

namespace {
constexpr float kPi = 3.14159265359f;

void setPerspective(float fovDeg, float aspect, float zNear, float zFar) {
    float fH = std::tan(fovDeg * kPi / 360.f) * zNear;
    float fW = fH * aspect;
    glc::frustum(-fW, fW, -fH, fH, zNear, zFar);
}

void logStage(const char* stage) {
    Platform::setCrashStage(stage);
    Platform::logMessage("STAGE", stage);
}

bool isValidGLProc(sf::GlFunctionPointer fn) {
    auto v = reinterpret_cast<std::uintptr_t>(fn);
    return v > 3u && v != static_cast<std::uintptr_t>(-1);
}

void mulMat4ColMajor(const float* a, const float* b, float* out) {
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            float s = 0.f;
            for (int k = 0; k < 4; ++k) {
                s += a[k * 4 + row] * b[col * 4 + k];
            }
            out[col * 4 + row] = s;
        }
    }
}

void invertRigidMat4ColMajor(const float* m, float* inv) {
    // m is orthonormal rotation R + translation t in column-major layout
    for (int c = 0; c < 3; ++c) {
        for (int r = 0; r < 3; ++r) {
            inv[c * 4 + r] = m[r * 4 + c];
        }
        inv[c * 4 + 3] = 0.f;
    }
    const float tx = m[12], ty = m[13], tz = m[14];
    inv[12] = -(inv[0] * tx + inv[4] * ty + inv[8]  * tz);
    inv[13] = -(inv[1] * tx + inv[5] * ty + inv[9]  * tz);
    inv[14] = -(inv[2] * tx + inv[6] * ty + inv[10] * tz);
    inv[15] = 1.f;
}

const char* kWorldVertShaderSrc = R"GLSL(
#version 120
uniform mat4 uEyeToLightClip;
varying vec3 vViewPos;
varying vec3 vNormal;
varying vec2 vUV;
varying vec4 vColor;
varying vec4 vLightClip;
void main() {
    vec4 eyePos = gl_ModelViewMatrix * gl_Vertex;
    vViewPos = eyePos.xyz;
    vNormal = normalize(gl_NormalMatrix * gl_Normal);
    vUV = gl_MultiTexCoord0.xy;
    vColor = gl_Color;
    vLightClip = uEyeToLightClip * eyePos;
    gl_ClipVertex = eyePos;
    gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;
}
)GLSL";

const char* kWorldFragShaderSrc = R"GLSL(
#version 120
uniform sampler2D uTex;
uniform sampler2D uShadowMap;
uniform float uUseFlashlight;
uniform float uUseShadow;
uniform float uShadowTexel;
uniform float uUseBounce;
uniform int uRoomLightCount;
uniform float uSpecEnabled;
uniform float uCameraLightMode;
uniform float uAlphaOverride;
uniform float uFogEnabled;
uniform float uBumpStrength;
uniform vec4 uClipPlaneEye;

varying vec3 vViewPos;
varying vec3 vNormal;
varying vec2 vUV;
varying vec4 vColor;
varying vec4 vLightClip;

vec3 evalPointLight(vec3 lPos, vec3 lDiff, vec3 lSpec, float cAtt, float lAtt, float qAtt,
                    vec3 P, vec3 N, vec3 V, vec3 albedo, vec3 specCol, float shininess) {
    vec3 Lvec = lPos - P;
    float d = length(Lvec);
    vec3 L = Lvec / max(d, 0.0001);
    float att = 1.0 / (cAtt + lAtt * d + qAtt * d * d);
    float ndl = max(dot(N, L), 0.0);
    vec3 res = albedo * lDiff * ndl;
    if (uSpecEnabled > 0.5 && ndl > 0.0 && shininess > 0.5) {
        vec3 H = normalize(L + V);
        float sp = pow(max(dot(N, H), 0.0), shininess);
        res += specCol * lSpec * sp;
    }
    return res * att;
}

float evalFlashlightShadow(float ndl) {
    if (uUseShadow < 0.5) return 1.0;
    if (vLightClip.w <= 0.001) return 0.0;
    vec3 proj = vLightClip.xyz / vLightClip.w;
    proj = proj * 0.5 + 0.5;
    if (proj.x < 0.002 || proj.x > 0.998 || proj.y < 0.002 || proj.y > 0.998 || proj.z <= 0.0 || proj.z >= 1.0) {
        return 0.0;
    }
    float bias = max(0.0018 * (1.0 - ndl), 0.00055);
    float curDepth = proj.z - bias;
    float vis = 0.0;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            vec2 off = vec2(float(dx), float(dy)) * uShadowTexel;
            float mapDepth = texture2D(uShadowMap, proj.xy + off).r;
            vis += (curDepth <= mapDepth) ? 1.0 : 0.0;
        }
    }
    return vis / 9.0;
}

void main() {
    if (dot(vec4(vViewPos, 1.0), uClipPlaneEye) < 0.0) discard;
    vec4 texel = texture2D(uTex, vUV);
    vec3 albedo = texel.rgb * vColor.rgb;
    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) N = -N;
    vec3 V = normalize(-vViewPos);
    vec3 specCol = gl_FrontMaterial.specular.rgb;
    float shininess = max(gl_FrontMaterial.shininess, 1.0);

    // Subtle micro-detail roughness modulation + procedural 3D micro-bump from HD texture luminance
    float lum = dot(texel.rgb, vec3(0.299, 0.587, 0.114));
    float specMod = 0.72 + 0.42 * lum;
    if (uBumpStrength > 0.01) {
        const float uvStep = 1.0 / 1024.0;
        float hR = dot(texture2D(uTex, vUV + vec2(uvStep, 0.0)).rgb, vec3(0.299, 0.587, 0.114));
        float hU = dot(texture2D(uTex, vUV + vec2(0.0, uvStep)).rgb, vec3(0.299, 0.587, 0.114));
        float dHdu = (hR - lum);
        float dHdv = (hU - lum);
        if (abs(dHdu) + abs(dHdv) > 0.002) {
            vec3 dp1 = dFdx(vViewPos);
            vec3 dp2 = dFdy(vViewPos);
            vec2 duv1 = dFdx(vUV);
            vec2 duv2 = dFdy(vUV);
            vec3 dp2perp = cross(dp2, N);
            vec3 dp1perp = cross(N, dp1);
            vec3 T = dp2perp * duv1.x + dp1perp * duv2.x;
            vec3 B = dp2perp * duv1.y + dp1perp * duv2.y;
            float invMax = max(dot(T, T), dot(B, B));
            if (invMax > 1e-8) {
                float s = inversesqrt(invMax);
                N = normalize(N - (T * (dHdu * s) + B * (dHdv * s)) * uBumpStrength);
            }
        }
    }

    // Base ambient + dim global world fill (GL_LIGHT0)
    vec3 lit = albedo * gl_LightModel.ambient.rgb;
    {
        vec3 Lvec0 = gl_LightSource[0].position.xyz - vViewPos;
        float d0 = length(Lvec0);
        vec3 L0 = Lvec0 / max(d0, 0.0001);
        float ndl0 = max(dot(N, L0), 0.0) * 0.65 + 0.35;
        lit += albedo * gl_LightSource[0].diffuse.rgb * ndl0;
    }

    // Physically calibrated smooth circular Flashlight Spotlight (GL_LIGHT1) + Real 3x3 PCF Shadows
    if (uUseFlashlight > 0.5) {
        vec3 Lvec = gl_LightSource[1].position.xyz - vViewPos;
        float d = length(Lvec);
        vec3 L = Lvec / max(d, 0.0001);
        vec3 spotDir = normalize(gl_LightSource[1].spotDirection);
        float cosAng = dot(-L, spotDir);
        float outerCos = (uCameraLightMode > 0.5) ? 0.76 : 0.80;
        float innerCos = (uCameraLightMode > 0.5) ? 0.93 : 0.96;
        float sWide = smoothstep(outerCos, innerCos, cosAng);
        sWide = sWide * sWide * (3.0 - 2.0 * sWide);
        float sCore = pow(smoothstep(0.87, 0.996, cosAng), 1.65);
        float spot = sWide * 0.70 + sCore * 0.34;

        if (spot > 0.001) {
            float ndl = max(dot(N, L), 0.0);
            float shadow = evalFlashlightShadow(ndl);
            if (shadow > 0.001) {
                float att = 1.0 / (gl_LightSource[1].constantAttenuation
                                 + gl_LightSource[1].linearAttenuation * d
                                 + gl_LightSource[1].quadraticAttenuation * d * d);
                vec3 fl = albedo * gl_LightSource[1].diffuse.rgb * ndl;
                if (uSpecEnabled > 0.5 && ndl > 0.0 && shininess > 0.5) {
                    vec3 H = normalize(L + V);
                    float sp = pow(max(dot(N, H), 0.0), shininess);
                    fl += specCol * gl_LightSource[1].specular.rgb * sp * specMod * 0.85;
                }
                lit += fl * spot * att * shadow;
            }
        }
    }

    // Per-pixel indirect ray-bounce light (GL_LIGHT2) — strictly zero when flashlight OFF
    if (uUseBounce > 0.5 && uUseFlashlight > 0.5) {
        lit += evalPointLight(gl_LightSource[2].position.xyz, gl_LightSource[2].diffuse.rgb, gl_LightSource[2].specular.rgb,
                              gl_LightSource[2].constantAttenuation, gl_LightSource[2].linearAttenuation, gl_LightSource[2].quadraticAttenuation,
                              vViewPos, N, V, albedo, specCol * specMod, shininess);
    }

    // Practical room lights (GL_LIGHT3..5, compile-time constant indices for Intel/AMD/NVIDIA GLSL 1.20)
    if (uRoomLightCount > 0) {
        lit += evalPointLight(gl_LightSource[3].position.xyz, gl_LightSource[3].diffuse.rgb, gl_LightSource[3].specular.rgb,
                              gl_LightSource[3].constantAttenuation, gl_LightSource[3].linearAttenuation, gl_LightSource[3].quadraticAttenuation,
                              vViewPos, N, V, albedo, specCol * specMod, shininess);
    }
    if (uRoomLightCount > 1) {
        lit += evalPointLight(gl_LightSource[4].position.xyz, gl_LightSource[4].diffuse.rgb, gl_LightSource[4].specular.rgb,
                              gl_LightSource[4].constantAttenuation, gl_LightSource[4].linearAttenuation, gl_LightSource[4].quadraticAttenuation,
                              vViewPos, N, V, albedo, specCol * specMod, shininess);
    }
    if (uRoomLightCount > 2) {
        lit += evalPointLight(gl_LightSource[5].position.xyz, gl_LightSource[5].diffuse.rgb, gl_LightSource[5].specular.rgb,
                              gl_LightSource[5].constantAttenuation, gl_LightSource[5].linearAttenuation, gl_LightSource[5].quadraticAttenuation,
                              vViewPos, N, V, albedo, specCol * specMod, shininess);
    }

    // Soft filmic shoulder prevents blown-out white clipping on close photos, monitors & animatronic faces
    lit = lit / (vec3(1.0) + lit * 0.44);

    // Emissive contribution (animatronic eye sockets, LEDs, fuse box beacon, monitor glass)
    vec3 em = gl_FrontMaterial.emission.rgb;
    lit += em;

    // Per-pixel radial exponential fog (strong emissives pierce smoothly through darkness)
    if (uFogEnabled > 0.5) {
        float dist = length(vViewPos);
        float f = clamp(exp(-pow(gl_Fog.density * dist, 2.0)), 0.0, 1.0);
        float emPierce = clamp(dot(em, vec3(1.0)) * 0.88, 0.0, 1.0);
        f = mix(f, 1.0, emPierce);
        lit = mix(gl_Fog.color.rgb, lit, f);
    }

    float outAlpha = (uAlphaOverride < 0.999) ? uAlphaOverride : (texel.a * vColor.a);
    gl_FragColor = vec4(clamp(lit, 0.0, 1.0), outAlpha);
}
)GLSL";
} // namespace

Game::Game()
    : rng_(std::random_device{}()) {
    lastCrashBanner_ = Platform::consumeLastCrashSummary();
    if (!lastCrashBanner_.empty()) {
        Platform::logMessage("PREV_CRASH", lastCrashBanner_);
    }
    logStage("Game::loadSave");
    loadSave();
    loadGraphicsSettings();
    logStage("Game::applyDisplayMode");
    applyDisplayMode(displayMode_);

    fontLoaded_ = font_.openFromFile(Platform::assetPath("assets/fonts/DejaVuSans-Bold.ttf"));
    if (!fontLoaded_) fontLoaded_ = font_.openFromFile(Platform::assetPath("assets/fonts/DejaVuSans.ttf"));
    monoLoaded_ = monoFont_.openFromFile(Platform::assetPath("assets/fonts/DejaVuSansMono-Bold.ttf"));
    if (!monoLoaded_) monoLoaded_ = monoFont_.openFromFile(Platform::assetPath("assets/fonts/DejaVuSansMono.ttf"));
    if (fontLoaded_ && !monoLoaded_) {
        monoFont_ = font_;
        monoLoaded_ = true;
    } else if (monoLoaded_ && !fontLoaded_) {
        font_ = monoFont_;
        fontLoaded_ = true;
    }

    auto drawBootProgress = [&](float pct, const char* label) {
        if (!window_.isOpen()) return;
        while (const auto ev = window_.pollEvent()) {
            if (ev->is<sf::Event::Resized>()) {
                setupViewport();
            }
        }
        window_.clear(sf::Color(5, 4, 7));
        window_.setView(uiView_);
        drawFullScreenBg(sf::Color(6, 5, 9));

        const float barW = 540.f, barH = 14.f;
        const float barX = 640.f - barW * 0.5f, barY = 392.f;
        sf::RectangleShape track({barW, barH});
        track.setPosition({barX, barY});
        track.setFillColor(sf::Color(22, 24, 34));
        track.setOutlineThickness(1.5f);
        track.setOutlineColor(sf::Color(110, 32, 38));
        window_.draw(track);

        sf::RectangleShape fill({barW * std::clamp(pct, 0.04f, 1.f), barH});
        fill.setPosition({barX, barY});
        fill.setFillColor(sf::Color(225, 36, 48));
        window_.draw(fill);

        if (fontLoaded_) {
            sf::Text title(font_, "FIVE NIGHTS AT NIGHTMARES", 36);
            title.setFillColor(sf::Color(238, 240, 246));
            sf::FloatRect tb = title.getLocalBounds();
            title.setPosition({640.f - tb.size.x * 0.5f - tb.position.x, 310.f - tb.position.y});
            window_.draw(title);

            sf::Text sub(monoLoaded_ ? monoFont_ : font_,
                         std::string(label) + "  [" + std::to_string(static_cast<int>(pct * 100.f)) + "%]", 15);
            sub.setFillColor(sf::Color(185, 192, 206));
            sf::FloatRect sb = sub.getLocalBounds();
            sub.setPosition({640.f - sb.size.x * 0.5f - sb.position.x, 424.f - sb.position.y});
            window_.draw(sub);
        }
        window_.display();
    };

    drawBootProgress(0.08f, "INITIALIZING UI & SHADERS");
    (void)menuBgTex_.loadFromFile(Platform::assetPath("assets/textures/menu_bg.png"));
    if (staticTex_.loadFromFile(Platform::assetPath("assets/textures/static_noise.png"))) {
        staticTex_.setRepeated(true);
    }
    initProceduralVignette();

    logStage("Game::loadAudio");
    drawBootProgress(0.18f, "LOADING 3D AUDIO");
    audio_.loadAll(Platform::assetPath("assets/audio"));

    logStage("Game::loadWorldTextures");
    drawBootProgress(0.32f, "LOADING ENVIRONMENT TEXTURES");
    world_.loadTextures(Platform::assetPath("assets/textures"));

    logStage("Game::loadPropModels");
    drawBootProgress(0.48f, "LOADING PIZZERIA PROPS");
    world_.loadPropModels(Platform::assetPath("assets/models"));
    world_.buildFNAF1Pizzeria();
    cameras_.init(Platform::assetPath("assets/textures"));

    logStage("Game::loadAnimatronics");
    drawBootProgress(0.64f, "LOADING ANIMATRONICS");
    animatronics_.loadModelsAndTextures(Platform::assetPath("assets/models"), Platform::assetPath("assets/textures"));

    logStage("Game::loadCharacters");
    drawBootProgress(0.78f, "LOADING PLAYER & CHARACTERS");
    flashlightModelLoaded_ = flashlightModel_.loadFromFile(Platform::assetPath("assets/models/flashlight.obj"));
    hutaoLoaded_ = hutaoModel_.loadFromFile(Platform::assetPath("assets/models/props/hutao.obj"));
#if !defined(FNN_ANDROID)
    fredbearLoaded_ = fredbearModel_.loadFromFile(Platform::assetPath("assets/models/props/fredbear.obj"));

    drawBootProgress(0.88f, "LOADING VENT & FOREST ASSETS");
    {
        bool v1 = vent4mModel_.loadFromFile(Platform::assetPath("assets/models/props/vent_4m.obj"));
        bool v2 = vent2mModel_.loadFromFile(Platform::assetPath("assets/models/props/vent_2m.obj"));
        bool v3 = ventCornerModel_.loadFromFile(Platform::assetPath("assets/models/props/vent_corner.obj"));
        bool v4 = ventGrateModel_.loadFromFile(Platform::assetPath("assets/models/props/vent_grate.obj"));
        bool v5 = ventFanModel_.loadFromFile(Platform::assetPath("assets/models/props/vent_fan.obj"));
        ventPackLoaded_ = v1 && v2 && v3 && v4 && v5;
    }
    forestTreesLoaded_[0] = forestTreeModels_[0].loadFromFile(Platform::assetPath("assets/models/props/tree_large_a.obj"));
    forestTreesLoaded_[1] = forestTreeModels_[1].loadFromFile(Platform::assetPath("assets/models/props/tree_large_b.obj"));
    forestTreesLoaded_[2] = forestTreeModels_[2].loadFromFile(Platform::assetPath("assets/models/props/tree_med_a.obj"));
    forestTreesLoaded_[3] = forestTreeModels_[3].loadFromFile(Platform::assetPath("assets/models/props/tree_bush.obj"));
#endif
    drawBootProgress(1.00f, "READY");
    applyAnisotropySettings();

    std::uniform_real_distribution<float> rx(2.f, 39.f), ry(0.4f, 3.6f), rz(1.f, 37.f), rv(-0.08f, 0.08f);
    const int dustCount = Platform::isAndroid() ? 40 : 180;
    for (int i = 0; i < dustCount; ++i) {
        dust_.push_back({rx(rng_), ry(rng_), rz(rng_), rv(rng_), rv(rng_) * 0.4f, rv(rng_)});
    }

    for (size_t i = 0; i < mainMenuRects_.size(); ++i) {
        mainMenuRects_[i] = sf::FloatRect({66.f, 296.f + static_cast<float>(i) * 42.f}, {510.f, 38.f});
    }
    for (size_t i = 0; i < chapterCardRects_.size(); ++i) {
        chapterCardRects_[i] = sf::FloatRect({62.f + static_cast<float>(i) * 394.f, 148.f}, {368.f, 468.f});
    }
    for (size_t i = 0; i < extrasTabRects_.size(); ++i) {
        extrasTabRects_[i] = sf::FloatRect({62.f + static_cast<float>(i) * 230.f, 114.f}, {218.f, 36.f});
    }
    // Settings Left Panel: 3 streamlined Audio sliders (0..2) + 2 Camera/Controls sliders (3=FOV, 4=MouseSens)
    sliderRects_[0] = sf::FloatRect({92.f, 210.f}, {420.f, 22.f});
    sliderRects_[1] = sf::FloatRect({92.f, 282.f}, {420.f, 22.f});
    sliderRects_[2] = sf::FloatRect({92.f, 354.f}, {420.f, 22.f});
    sliderRects_[3] = sf::FloatRect({92.f, 474.f}, {420.f, 22.f}); // FOV 60..100
    sliderRects_[4] = sf::FloatRect({92.f, 546.f}, {420.f, 22.f}); // Mouse Sens 0.05..0.40

    // Settings Right Panel: 7 Display/Graphics rows (0..6 -> settingsRow 5..11) + 3 Immersion rows (7..9 -> settingsRow 12..14)
    for (size_t i = 0; i < 7; ++i) {
        settingsToggleRects_[i] = sf::FloatRect({664.f, 168.f + static_cast<float>(i) * 39.f}, {534.f, 33.f});
    }
    for (size_t i = 0; i < 3; ++i) {
        settingsToggleRects_[7 + i] = sf::FloatRect({664.f, 496.f + static_cast<float>(i) * 41.f}, {534.f, 34.f});
    }
    updateSafeAreaTouchLayout();

    // Tutorial 3 clickable chapter tabs
    for (size_t i = 0; i < tutorialTabRects_.size(); ++i) {
        tutorialTabRects_[i] = sf::FloatRect({62.f + static_cast<float>(i) * 392.f, 112.f}, {376.f, 38.f});
    }
    for (size_t i = 0; i < 4; ++i) {
        float colX = 96.f + static_cast<float>(i) * 284.f;
        customPortraitRects_[i] = sf::FloatRect({colX, 184.f}, {236.f, 248.f});
        customToggleRects_[i]   = sf::FloatRect({colX, 184.f}, {236.f, 248.f}); // Click portrait to toggle ON/OFF
        customMinusRects_[i]    = sf::FloatRect({colX + 26.f, 480.f}, {48.f, 44.f});
        customPlusRects_[i]     = sf::FloatRect({colX + 162.f, 480.f}, {48.f, 44.f});
    }
    for (size_t i = 0; i < 5; ++i) {
        customPresetRects_[i] = sf::FloatRect({96.f + static_cast<float>(i) * 220.f, 84.f}, {208.f, 40.f});
    }

    syncDiscordPresence();
    discordRpc_.init();
    discordRpc_.tick(0.016f);
    logStage("Game::ready");
    screen_ = Screen::Splash;
    splashTimer_ = kSplashDuration;
}

void Game::loadSave() {
    highestUnlockedNight_ = 1;
    night5Completed_ = false;
    night6Completed_ = false;
    custom2020Completed_ = false;
    savedReserveBatteries_ = 0;
    reserveBatteries_ = 0;
    std::ifstream in(Platform::savePath("save_progress.dat"));
    if (!in.is_open()) return;

    int unlocked = 1;
    int n6Done = 0;
    int savedReserves = 0;
    int n5Done = 0;
    int c20Done = 0;
    if (!(in >> unlocked) || unlocked < 1 || unlocked > 6) {
        in.close();
        saveProgress();
        return;
    }
    highestUnlockedNight_ = std::clamp(unlocked, 1, 6);
    if (in >> n6Done) {
        night6Completed_ = (n6Done == 1);
    }
    if (in >> savedReserves) {
        savedReserveBatteries_ = std::clamp(savedReserves, 0, 99);
        reserveBatteries_ = savedReserveBatteries_;
    }
    if (in >> n5Done) {
        night5Completed_ = (n5Done == 1);
    } else if (highestUnlockedNight_ >= 6) {
        night5Completed_ = true;
    }
    if (in >> c20Done) {
        custom2020Completed_ = (c20Done == 1);
    }
}

void Game::saveProgress() const {
    std::ofstream out(Platform::savePath("save_progress.dat"));
    out << std::clamp(highestUnlockedNight_, 1, 6) << " "
        << (night6Completed_ ? 1 : 0) << " "
        << std::clamp(savedReserveBatteries_, 0, 99) << " "
        << (night5Completed_ ? 1 : 0) << " "
        << (custom2020Completed_ ? 1 : 0) << "\n";
}

void Game::loadGraphicsSettings() {
    if (Platform::isAndroid()) {
        applyGraphicsPreset(GraphicsQuality::Low);
        graphics_.fpsCapMode = 2; // 30 FPS smooth default on Android (user can switch to 60 FPS / Medium / High in Settings)
        graphics_.floorReflection = 0;
    } else if (Platform::isIOS()) {
        applyGraphicsPreset(GraphicsQuality::Medium);
        graphics_.fpsCapMode = 1; // 60 FPS default on iOS to prevent thermal throttling
        graphics_.floorReflection = 0;
    } else {
        applyGraphicsPreset(GraphicsQuality::High);
    }
    std::ifstream in(Platform::savePath("save_graphics.dat"));
    if (!in.is_open()) return;
    int q = 2, refl = 1, bounce = 1, spec = 1, vs = 1, sf = 0, dm = 0;
    float sens = 0.14f;
    if (in >> q) {
        graphics_.quality = static_cast<GraphicsQuality>(std::clamp(q, 0, 3));
    }
    if (in >> refl) {
        graphics_.floorReflection = std::clamp(refl, 0, 2);
    }
    if (in >> bounce) {
        graphics_.bounceLighting = (bounce == 1);
    }
    if (in >> spec) {
        graphics_.specularSheen = (spec == 1);
    }
    if (in >> vs) {
        graphics_.vsync = (vs == 1);
    }
    if (in >> sf) {
        graphics_.showFps = (sf == 1);
    }
    if (in >> dm) {
        displayMode_ = static_cast<DisplayMode>(std::clamp(dm, 0, 2));
    }
    if (in >> sens) {
        mouseSens_ = std::clamp(sens, 0.05f, 0.40f);
    }
    int flk = 1, camI = 1, reactI = 1;
    if (in >> flk) {
        graphics_.envLightFlicker = (flk == 1);
    }
    if (in >> camI) {
        graphics_.dynamicCamInterference = (camI == 1);
    }
    if (in >> reactI) {
        graphics_.reactiveAnimIdle = (reactI == 1);
    }
    float fov = 70.f;
    if (in >> fov) {
        graphics_.baseFov = std::clamp(fov, 60.f, 100.f);
    }
    int capMode = Platform::isMobile() ? 1 : 0;
    if (in >> capMode) {
        graphics_.fpsCapMode = std::clamp(capMode, 0, 2);
    }
    float tSens = 0.24f;
    if (in >> tSens) {
        touchSens_ = std::clamp(tSens, 0.08f, 0.55f);
    }
    float tScale = 1.0f;
    if (in >> tScale) {
        touchBtnScale_ = std::clamp(tScale, 0.75f, 1.25f);
    }
    float tAlpha = 0.88f;
    if (in >> tAlpha) {
        touchBtnAlpha_ = std::clamp(tAlpha, 0.45f, 1.0f);
    }
#if defined(FNN_ANDROID)
    if (graphics_.quality == GraphicsQuality::Low) {
        graphics_.floorReflection = 0;
        graphics_.bounceLighting = false;
    }
#endif
}

void Game::saveGraphicsSettings() const {
    std::ofstream out(Platform::savePath("save_graphics.dat"));
    out << static_cast<int>(graphics_.quality) << " "
        << std::clamp(graphics_.floorReflection, 0, 2) << " "
        << (graphics_.bounceLighting ? 1 : 0) << " "
        << (graphics_.specularSheen ? 1 : 0) << " "
        << (graphics_.vsync ? 1 : 0) << " "
        << (graphics_.showFps ? 1 : 0) << " "
        << static_cast<int>(displayMode_) << " "
        << mouseSens_ << " "
        << (graphics_.envLightFlicker ? 1 : 0) << " "
        << (graphics_.dynamicCamInterference ? 1 : 0) << " "
        << (graphics_.reactiveAnimIdle ? 1 : 0) << " "
        << graphics_.baseFov << " "
        << std::clamp(graphics_.fpsCapMode, 0, 2) << " "
        << touchSens_ << " "
        << touchBtnScale_ << " "
        << touchBtnAlpha_ << "\n";
}

std::string Game::getFpsCapLabel() const {
    if (graphics_.fpsCapMode == 1) return "60 FPS";
    if (graphics_.fpsCapMode == 2) return "30 FPS";
    return graphics_.vsync ? "AUTO (VSYNC)" : "UNLIMITED";
}

void Game::applySyncSettings() {
    if (graphics_.fpsCapMode == 2) {
        window_.setVerticalSyncEnabled(false);
        window_.setFramerateLimit(30u);
    } else if (graphics_.fpsCapMode == 1) {
        window_.setVerticalSyncEnabled(false);
        window_.setFramerateLimit(60u);
    } else {
        window_.setVerticalSyncEnabled(graphics_.vsync);
        window_.setFramerateLimit(graphics_.vsync ? 0u : 240u);
    }
}

void Game::applyGraphicsPreset(GraphicsQuality q) {
    graphics_.quality = q;
    switch (q) {
        case GraphicsQuality::Low:
            graphics_.floorReflection = 0;
            graphics_.bounceLighting = false;
            graphics_.specularSheen = false;
            break;
        case GraphicsQuality::Medium:
            graphics_.floorReflection = 1;
            graphics_.bounceLighting = false;
            graphics_.specularSheen = true;
            break;
        case GraphicsQuality::High:
            graphics_.floorReflection = 1;
            graphics_.bounceLighting = true;
            graphics_.specularSheen = true;
            break;
        case GraphicsQuality::Ultra:
            graphics_.floorReflection = 2;
            graphics_.bounceLighting = true;
            graphics_.specularSheen = true;
            break;
    }
    applyAnisotropySettings();
}

void Game::applyAnisotropySettings() {
    float aniso = (graphics_.quality == GraphicsQuality::Ultra) ? 8.f
                : (graphics_.quality == GraphicsQuality::High)  ? 4.f
                : (graphics_.quality == GraphicsQuality::Medium) ? 2.f : 1.f;
    if (window_.isOpen()) {
        (void)window_.setActive(true);
        world_.applyAnisotropy(aniso);
        animatronics_.applyAnisotropy(aniso);
        if (flashlightModelLoaded_) flashlightModel_.applyAnisotropy(aniso);
        if (hutaoLoaded_) hutaoModel_.applyAnisotropy(aniso);
        if (fredbearLoaded_) fredbearModel_.applyAnisotropy(aniso);
        if (ventPackLoaded_) {
            vent4mModel_.applyAnisotropy(aniso);
            vent2mModel_.applyAnisotropy(aniso);
            ventCornerModel_.applyAnisotropy(aniso);
            ventGrateModel_.applyAnisotropy(aniso);
            ventFanModel_.applyAnisotropy(aniso);
        }
        for (size_t i = 0; i < forestTreeModels_.size(); ++i) {
            if (forestTreesLoaded_[i]) forestTreeModels_[i].applyAnisotropy(aniso);
        }
    }
}

void Game::initProceduralVignette() {
    constexpr unsigned int kSize = 256u;
    sf::Image img({kSize, kSize}, sf::Color::Transparent);
    for (unsigned int y = 0; y < kSize; ++y) {
        float ny = (static_cast<float>(y) + 0.5f) / static_cast<float>(kSize) * 2.f - 1.f;
        for (unsigned int x = 0; x < kSize; ++x) {
            float nx = (static_cast<float>(x) + 0.5f) / static_cast<float>(kSize) * 2.f - 1.f;
            float r = std::sqrt(nx * nx + ny * ny);
            float t = std::clamp((r - 0.52f) / 0.88f, 0.f, 1.f);
            float smooth = t * t * (3.f - 2.f * t);
            auto a = static_cast<std::uint8_t>(std::clamp(smooth * 255.f, 0.f, 255.f));
            img.setPixel({x, y}, sf::Color(255, 255, 255, a));
        }
    }
    if (vignetteTex_.loadFromImage(img)) {
        vignetteTex_.setSmooth(true);
    }
}

void Game::triggerCameraShake(float durationSec, float ampDeg) {
    cameraShakeTimer_ = std::max(cameraShakeTimer_, durationSec);
    cameraShakeAmp_ = std::max(cameraShakeAmp_, ampDeg);
}

std::string Game::getGraphicsQualityLabel() const {
    switch (graphics_.quality) {
        case GraphicsQuality::Low: return "LOW";
        case GraphicsQuality::Medium: return "MEDIUM";
        case GraphicsQuality::High: return "HIGH (RT-STYLE)";
        case GraphicsQuality::Ultra: return "ULTRA (RT-STYLE)";
    }
    return "HIGH";
}

std::string Game::getReflectionLabel() const {
    if (graphics_.floorReflection == 0) return "OFF";
    if (graphics_.floorReflection == 1) return "SOFT";
    return "CRISP";
}

void Game::applyDisplayMode(DisplayMode mode) {
    displayMode_ = mode;
    sf::ContextSettings ctx;
    ctx.depthBits = 24;
    ctx.stencilBits = 8; // Hardware depth24+stencil8 on both Desktop & iOS (required for real-time Restrooms Mirror)
    ctx.antiAliasingLevel = Platform::isMobile() ? 0 : 4;

#if defined(FNN_MOBILE)
    {
        auto desktop = sf::VideoMode::getDesktopMode();
        auto bestMode = desktop;
        const auto modes = sf::VideoMode::getFullscreenModes();
        for (const auto& m : modes) {
            if (static_cast<std::uint64_t>(m.size.x) * m.size.y >
                static_cast<std::uint64_t>(bestMode.size.x) * bestMode.size.y) {
                bestMode = m;
            }
        }
        if (bestMode.size.x < bestMode.size.y) {
            std::swap(bestMode.size.x, bestMode.size.y);
        }
        window_.create(bestMode, "FIVE NIGHTS AT NIGHTMARES", sf::Style::None, sf::State::Fullscreen, ctx);
    }
#else
    if (mode == DisplayMode::Windowed) {
        window_.create(sf::VideoMode({1280u, 720u}), "FIVE NIGHTS AT NIGHTMARES", sf::Style::Default, sf::State::Windowed, ctx);
    } else if (mode == DisplayMode::WindowedFullscreen) {
        auto desktop = sf::VideoMode::getDesktopMode();
        window_.create(desktop, "FIVE NIGHTS AT NIGHTMARES", sf::Style::None, sf::State::Windowed, ctx);
        window_.setPosition({0, 0});
    } else {
        auto desktop = sf::VideoMode::getDesktopMode();
        window_.create(desktop, "FIVE NIGHTS AT NIGHTMARES", sf::Style::Default, sf::State::Fullscreen, ctx);
    }
#endif

    ObjModel::bumpContextEpoch();
    WorldMap::bumpContextEpoch();
    ShaderProgram::bumpContextEpoch();
    applyAnisotropySettings();
#if defined(_WIN32) && !defined(FNN_MOBILE)
    {
        HWND hwnd = static_cast<HWND>(window_.getNativeHandle());
        HINSTANCE hInst = GetModuleHandleW(nullptr);
        if (hwnd != nullptr && hInst != nullptr) {
            // Temporarily hide so Windows 11 Taskbar registers the window AFTER both Class & Window icons are bound
            ShowWindow(hwnd, SW_HIDE);
            // Load crisp high-DPI icons directly from embedded IDI_ICON1 (resource ID 1)
            HICON hBig = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR | LR_SHARED));
            if (hBig == nullptr) {
                hBig = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR | LR_SHARED));
            }
            HICON hSmall = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR | LR_SHARED));
            if (hBig != nullptr) {
                SetClassLongPtrW(hwnd, GCLP_HICON, reinterpret_cast<LONG_PTR>(hBig));
                SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hBig));
            }
            if (hSmall != nullptr) {
                SetClassLongPtrW(hwnd, GCLP_HICONSM, reinterpret_cast<LONG_PTR>(hSmall));
                SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hSmall));
            }
            SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
        }
    }
#elif !defined(FNN_MOBILE)
    {
        sf::Image appIcon;
        if (appIcon.loadFromFile(Platform::assetPath("assets/textures/app_icon.png"))) window_.setIcon(appIcon);
    }
#endif
    applySyncSettings();
    window_.setKeyRepeatEnabled(false);
    Platform::configureNativeWindow();
    setupViewport();
    updateSafeAreaTouchLayout();
    setMouseLocked(screen_ == Screen::Playing && !cameras_.isOpen() && mouseLocked_);
}

sf::Vector2u Game::getDrawableSize() const {
#if defined(FNN_IOS)
    // Query the REAL active OpenGL ES color renderbuffer dimensions directly from the GPU.
    // This guarantees exact 1:1 parity with CAEAGLLayer / EaglContext on 1x, 2x, and 3x Retina displays.
    GLint attachType = 0;
    GLint attachObj = 0;
    glGetFramebufferAttachmentParameterivOES(GL_FRAMEBUFFER_OES, GL_COLOR_ATTACHMENT0_OES,
                                             GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE_OES, &attachType);
    if (attachType == GL_RENDERBUFFER_OES) {
        glGetFramebufferAttachmentParameterivOES(GL_FRAMEBUFFER_OES, GL_COLOR_ATTACHMENT0_OES,
                                                 GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME_OES, &attachObj);
        if (attachObj > 0) {
            GLint prevRb = 0;
            glGetIntegerv(GL_RENDERBUFFER_BINDING_OES, &prevRb);
            if (prevRb != attachObj) {
                glBindRenderbufferOES(GL_RENDERBUFFER_OES, static_cast<GLuint>(attachObj));
            }
            GLint rbW = 0, rbH = 0;
            glGetRenderbufferParameterivOES(GL_RENDERBUFFER_OES, GL_RENDERBUFFER_WIDTH_OES, &rbW);
            glGetRenderbufferParameterivOES(GL_RENDERBUFFER_OES, GL_RENDERBUFFER_HEIGHT_OES, &rbH);
            if (prevRb != attachObj) {
                glBindRenderbufferOES(GL_RENDERBUFFER_OES, static_cast<GLuint>(prevRb));
            }
            if (rbW > 0 && rbH > 0) {
                return {static_cast<unsigned int>(rbW), static_cast<unsigned int>(rbH)};
            }
        }
    }
    unsigned int bw = 0, bh = 0;
    if (Platform::getBackingPixelSize(bw, bh) && bw > 0 && bh > 0) {
        return {bw, bh};
    }
#elif defined(FNN_ANDROID)
    auto ws = window_.getSize();
    if (ws.x > 0 && ws.y > 0) {
        return ws;
    }
    unsigned int bw = 0, bh = 0;
    if (Platform::getBackingPixelSize(bw, bh) && bw > 0 && bh > 0) {
        return {bw, bh};
    }
#endif
    return window_.getSize();
}

sf::Vector2f Game::mapInputToUi(sf::Vector2i pixelPos) const {
#if defined(FNN_IOS)
    const sf::Vector2u winSz = window_.getSize();
    const sf::Vector2u drawSz = getDrawableSize();
    sf::Vector2u refSz = (Platform::isBackingScaleSynced() || winSz == drawSz) ? drawSz : winSz;
    if (refSz != drawSz &&
        (pixelPos.x > static_cast<int>(winSz.x) + 4 || pixelPos.y > static_cast<int>(winSz.y) + 4)) {
        refSz = drawSz;
    }
    const float nx = static_cast<float>(pixelPos.x) / std::max(1.f, static_cast<float>(refSz.x));
    const float ny = static_cast<float>(pixelPos.y) / std::max(1.f, static_cast<float>(refSz.y));
    return {uiLeft_ + nx * (uiRight_ - uiLeft_), uiTop_ + ny * (uiBottom_ - uiTop_)};
#else
    return window_.mapPixelToCoords(pixelPos, uiView_);
#endif
}

void Game::setupViewport() {
    auto winSz = window_.getSize();
    auto drawSz = getDrawableSize();
    lastDrawableSize_ = drawSz;
    float winRatio = static_cast<float>(drawSz.x) / std::max(1u, drawSz.y);
    float targetRatio = 16.f / 9.f;

    // True edge-to-edge fullscreen across ALL aspect ratios (16:9, 16:10, 21:9 ultrawide, 32:9, 4:3, iPhone, iPad)!
    // Keeps the core 0..1280 x 0..720 UI centered without stretching while extending letterbox bars, CRT vignette,
    // scanlines, fades & camera overlays seamlessly to the physical screen edges with ZERO side bleed!
    if (winRatio >= targetRatio) {
        float viewW = 720.f * winRatio;
        uiLeft_ = (1280.f - viewW) * 0.5f;
        uiRight_ = uiLeft_ + viewW;
        uiTop_ = 0.f;
        uiBottom_ = 720.f;
    } else {
        float viewH = 1280.f / std::max(0.5f, winRatio);
        uiLeft_ = 0.f;
        uiRight_ = 1280.f;
        uiTop_ = (720.f - viewH) * 0.5f;
        uiBottom_ = uiTop_ + viewH;
    }
    uiView_ = sf::View(sf::FloatRect({uiLeft_, uiTop_}, {uiRight_ - uiLeft_, uiBottom_ - uiTop_}));

    if (Platform::isIOS() && (drawSz.x != winSz.x || drawSz.y != winSz.y)) {
        const float sx = static_cast<float>(drawSz.x) / std::max(1.f, static_cast<float>(winSz.x));
        const float sy = static_cast<float>(drawSz.y) / std::max(1.f, static_cast<float>(winSz.y));
        uiView_.setViewport(sf::FloatRect({0.f, 1.f - sy}, {sx, sy}));
    } else {
        uiView_.setViewport(sf::FloatRect({0.f, 0.f}, {1.f, 1.f}));
    }
    window_.setView(uiView_);
}

void Game::setMouseLocked(bool locked) {
    if (Platform::isTouchControlsEnabled()) {
        mouseLocked_ = false;
        window_.setMouseCursorGrabbed(false);
        window_.setMouseCursorVisible(true);
        return;
    }
    mouseLocked_ = locked;
    window_.setMouseCursorGrabbed(locked);
    window_.setMouseCursorVisible(!locked);
    if (locked) {
        auto c = sf::Vector2i(static_cast<int>(window_.getSize().x / 2), static_cast<int>(window_.getSize().y / 2));
        sf::Mouse::setPosition(c, window_);
    }
}

void Game::unbindSfmlGLState() {
    (void)window_.setActive(true);
#if defined(FNN_GLES)
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
#else
    using PFN_BindVAO = void(FNN_GL_API*)(GLuint);
    using PFN_BindBuf = void(FNN_GL_API*)(unsigned int, GLuint);
    using PFN_UseProg = void(FNN_GL_API*)(GLuint);
    using PFN_DisableVAA = void(FNN_GL_API*)(GLuint);

    auto fVAO  = sf::Context::getFunction("glBindVertexArray");
    auto fBuf  = sf::Context::getFunction("glBindBuffer");
    auto fProg = sf::Context::getFunction("glUseProgram");
    auto fDisVAA = sf::Context::getFunction("glDisableVertexAttribArray");

    if (isValidGLProc(fProg)) reinterpret_cast<PFN_UseProg>(fProg)(0);
    if (isValidGLProc(fVAO))  reinterpret_cast<PFN_BindVAO>(fVAO)(0);
    if (isValidGLProc(fBuf)) {
        auto pBindBuf = reinterpret_cast<PFN_BindBuf>(fBuf);
        pBindBuf(0x8892u, 0); // GL_ARRAY_BUFFER
        pBindBuf(0x8893u, 0); // GL_ELEMENT_ARRAY_BUFFER
    }
    if (isValidGLProc(fDisVAA)) {
        auto pDis = reinterpret_cast<PFN_DisableVAA>(fDisVAA);
        for (GLuint i = 0; i < 8; ++i) pDis(i);
    }
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_INDEX_ARRAY);
    glDisableClientState(GL_EDGE_FLAG_ARRAY);
#endif
}

void Game::updateSafeAreaTouchLayout() {
    SafeAreaInsets sa = Platform::getSafeAreaInsets();
    const float fullW = uiRight_ - uiLeft_;
    const float fullH = uiBottom_ - uiTop_;
    const float padL = std::max(28.f, sa.left * fullW + 18.f);
    const float padR = std::max(28.f, sa.right * fullW + 18.f);
    const float padT = std::max(18.f, sa.top * fullH + 12.f);
    const float padB = std::max(28.f, sa.bottom * fullH + 22.f);

    const float leftEdge  = uiLeft_ + padL;
    const float rightEdge = uiRight_ - padR;
    const float topEdge   = uiTop_ + padT;
    const float botEdge   = uiBottom_ - padB;

    const float s = std::clamp(touchBtnScale_, 0.75f, 1.25f);
    const float gap = 14.f * s;
    const float flashW = 102.f * s, flashH = 102.f * s;
    const float camW   = 102.f * s, camH   = 84.f * s;
    const float intW   = 104.f * s, intH   = 84.f * s;
    const float crW    = 104.f * s, crH    = 70.f * s;
    const float runW   = 104.f * s, runH   = 68.f * s;
    const float pW     = 78.f * s,  pH     = 52.f * s;

    touchStickOrigin_  = {leftEdge + 112.f, botEdge - 108.f};
    touchFlashRect_    = sf::FloatRect({rightEdge - flashW, botEdge - flashH}, {flashW, flashH});
    touchCamRect_      = sf::FloatRect({rightEdge - camW,   botEdge - flashH - gap - camH}, {camW, camH});
    touchCrouchRect_   = sf::FloatRect({rightEdge - flashW - gap - crW, botEdge - crH}, {crW, crH});
    touchInteractRect_ = sf::FloatRect({rightEdge - flashW - gap - intW, botEdge - crH - gap - intH}, {intW, intH});
    touchRunRect_      = sf::FloatRect({rightEdge - flashW - gap - runW, botEdge - crH - gap - intH - gap - runH}, {runW, runH});
    touchPauseRect_    = sf::FloatRect({leftEdge + 128.f, topEdge + 2.f}, {pW, pH});
    touchCamCloseRect_ = sf::FloatRect({500.f,             botEdge - 64.f},  {280.f, 58.f});
    endingFlashBtnRect_ = sf::FloatRect({rightEdge - 112.f, botEdge - 154.f}, {108.f, 78.f});
    endingSkipBtnRect_  = sf::FloatRect({rightEdge - 228.f, uiTop_ + 8.f},    {106.f, 38.f});
    endingMenuBtnRect_  = sf::FloatRect({660.f,             408.f},           {228.f, 56.f});

    // Mobile-first generously sized UI controls (>= 52px tall for comfortable phone touch targets)
    const bool touch = Platform::isTouchControlsEnabled();
    mobileBackBtnRect_ = sf::FloatRect({1032.f, 22.f}, {190.f, 54.f});
    mobileSettingsTabRects_[0] = sf::FloatRect({62.f, 98.f},  {568.f, 54.f});
    mobileSettingsTabRects_[1] = sf::FloatRect({650.f, 98.f}, {572.f, 54.f});
    for (size_t i = 0; i < 5; ++i) {
        mobileSliderRects_[i] = sf::FloatRect({94.f, 214.f + static_cast<float>(i) * 86.f}, {954.f, 26.f});
    }
    for (size_t i = 0; i < 8; ++i) {
        float colX = (i < 4) ? 62.f : 654.f;
        float rowY = 182.f + static_cast<float>(i % 4) * 104.f;
        mobileToggleRects_[i] = sf::FloatRect({colX, rowY}, {566.f, 84.f});
    }

    if (touch) {
        for (size_t i = 0; i < mainMenuRects_.size(); ++i) {
            mainMenuRects_[i] = sf::FloatRect({62.f, 286.f + static_cast<float>(i) * 46.f}, {560.f, 42.f});
        }
        chaptersBackRect_ = mobileBackBtnRect_;
        pauseResumeRect_   = sf::FloatRect({430.f, 304.f}, {420.f, 58.f});
        pauseSettingsRect_ = sf::FloatRect({430.f, 376.f}, {420.f, 58.f});
        pauseMenuRect_     = sf::FloatRect({430.f, 448.f}, {420.f, 58.f});
        introGoRect_       = sf::FloatRect({940.f, 594.f}, {282.f, 78.f});
        tutorialBackRect_  = mobileBackBtnRect_;
        tutorialPrevRect_  = sf::FloatRect({62.f, 616.f},  {196.f, 54.f});
        tutorialNextRect_  = sf::FloatRect({1026.f, 616.f}, {196.f, 54.f});
        endPrimaryBtnRect_   = sf::FloatRect({388.f, 488.f}, {236.f, 60.f});
        endSecondaryBtnRect_ = sf::FloatRect({656.f, 488.f}, {236.f, 60.f});
    } else {
        for (size_t i = 0; i < mainMenuRects_.size(); ++i) {
            mainMenuRects_[i] = sf::FloatRect({66.f, 296.f + static_cast<float>(i) * 42.f}, {510.f, 38.f});
        }
        chaptersBackRect_ = sf::FloatRect({1086.f, 38.f}, {136.f, 36.f});
        pauseResumeRect_   = sf::FloatRect({460.f, 318.f}, {360.f, 44.f});
        pauseSettingsRect_ = sf::FloatRect({460.f, 374.f}, {360.f, 44.f});
        pauseMenuRect_     = sf::FloatRect({460.f, 430.f}, {360.f, 44.f});
        introGoRect_       = sf::FloatRect({1045.f, 555.f}, {175.f, 110.f});
        tutorialBackRect_  = sf::FloatRect({1086.f, 38.f}, {136.f, 36.f});
        tutorialPrevRect_  = sf::FloatRect({62.f, 622.f},  {166.f, 42.f});
        tutorialNextRect_  = sf::FloatRect({1052.f, 622.f}, {166.f, 42.f});
        endPrimaryBtnRect_   = sf::FloatRect({420.f, 488.f}, {204.f, 48.f});
        endSecondaryBtnRect_ = sf::FloatRect({656.f, 488.f}, {204.f, 48.f});
    }
}

void Game::resetTouchState() {
    touchMoveFinger_ = -1;
    touchLookFinger_ = -1;
    touchWindFinger_ = -1;
    endingMoveFinger_ = -1;
    endingLookFinger_ = -1;
    endingTouchForward_ = false;
    touchRunToggled_ = false;
    touchStickVec_ = {0.f, 0.f};
}

void Game::performFlashlightToggle() {
    if (flashlightCooldown_ > 0.f) return;
    if (cameras_.isOpen()) {
        if (!powerOutage_ && battery_ > 0.5f) {
            bool wasCamLight = cameras_.isFlashlightOn();
            cameras_.toggleFlashlight();
            bool nowCamLight = cameras_.isFlashlightOn();
            if (wasCamLight != nowCamLight) {
                flashlightCooldown_ = 0.22f;
                audio_.playFlashlightToggle(nowCamLight, 80.f);
                Platform::triggerHaptic(HapticKind::Light);
            }
        }
    } else {
        if (!flashlightOn_ && flashlightBattery_ <= 0.5f) {
            flashlightCooldown_ = 0.22f;
            audio_.playFlashlightToggle(false, 65.f);
            Platform::triggerHaptic(HapticKind::Light);
        } else if (!(flashlightOn_ && flashlightMalfunctionTimer_ > 0.f)) {
            flashlightOn_ = !flashlightOn_;
            flashlightCooldown_ = 0.22f;
            audio_.playFlashlightToggle(flashlightOn_, 85.f);
            Platform::triggerHaptic(HapticKind::Light);
            if (flashlightOn_) {
                std::uniform_real_distribution<float> dist(0.f, 1.f);
                if (dist(rng_) < 0.12f) {
                    flashlightMalfunctionTimer_ = 0.65f;
                }
            }
        }
    }
}

void Game::performCameraToggle() {
    if (powerOutage_ || cameras_.isBlackedOut()) {
        audio_.play("cam_switch", AudioBus::SFX, 45.f, 0.7f);
        Platform::triggerHaptic(HapticKind::Heavy);
        return;
    }
    bool wasOpen = cameras_.isOpen();
    bool wasCamLight = cameras_.isFlashlightOn();
    cameras_.toggle();
    resetTouchState();
    if (wasOpen && wasCamLight && !cameras_.isFlashlightOn()) {
        audio_.playFlashlightToggle(false, 75.f);
    }
    audio_.play(wasOpen ? "cam_close" : "cam_open", AudioBus::SFX, 82.f, 1.0f);
    audio_.setCameraAmbienceActive(cameras_.isOpen());
    Platform::triggerHaptic(HapticKind::Light);
    setMouseLocked(!cameras_.isOpen());
}

void Game::performInteractAction() {
    bool acted = false;
    if (!cameras_.isOpen()) {
        for (auto& fb : world_.getFlashlightBatteries()) {
            if (!fb.collected &&
                std::hypot(playerPos_.x - fb.x, playerPos_.y - fb.z) < 2.5f) {
                fb.collected = true;
                int curBars = (flashlightBattery_ <= 0.1f) ? 0
                            : std::clamp(static_cast<int>(std::ceil(flashlightBattery_ / 25.f)), 1, 4);
                if (curBars >= 4) {
                    ++reserveBatteries_;
                } else {
                    flashlightBattery_ = 100.f;
                    flashlightPrevBars_ = 4;
                    flashlightDropBarIdx_ = -1;
                    flashlightDropAnimTimer_ = 0.f;
                    batteryAutoPending_ = false;
                    batteryRestoreBarIdx_ = std::clamp(curBars, 0, 3);
                    batteryRestoreAnimTimer_ = 0.65f;
                }
                audio_.play("cam_switch", AudioBus::SFX, 78.f, 1.45f);
                Platform::triggerHaptic(HapticKind::Medium);
                playerAnimState_ = PlayerAnimState::Pickup;
                playerActionTimer_ = 0.48f;
                acted = true;
                break;
            }
        }
    }
    if (!acted && powerOutage_) {
        for (auto& b : world_.getBatteries()) {
            if (!b.collected && heldBatteries_ < 3 &&
                std::hypot(playerPos_.x - b.x, playerPos_.y - b.z) < 2.6f) {
                b.collected = true;
                ++heldBatteries_;
                audio_.play("cam_switch", AudioBus::SFX, 75.f, 1.35f);
                Platform::triggerHaptic(HapticKind::Medium);
                playerAnimState_ = PlayerAnimState::Pickup;
                playerActionTimer_ = 0.48f;
                acted = true;
                break;
            }
        }
        if (!acted && heldBatteries_ >= 3 && installedBatteries_ < 3) {
            sf::Vector2f fb = world_.getFuseBoxPos();
            if (std::hypot(playerPos_.x - fb.x, playerPos_.y - fb.y) < 2.9f) {
                heldBatteries_ = 0;
                installedBatteries_ = 3;
                world_.clearBatteries();
                powerOutage_ = false;
                nightClockState_ = NightClockState::PowerRestored; // Resumes night clock from exact paused second
                battery_ = 100.f;
                audio_.setPowerOutageAudioMode(false);
                animatronics_.setPowerOutage(false, currentNight_);
                audio_.play("light_buzz", AudioBus::SFX, 95.f, 1.25f);
                Platform::triggerHaptic(HapticKind::Heavy);
                playerAnimState_ = PlayerAnimState::UseFuse;
                playerActionTimer_ = 0.62f;
                acted = true;
            }
        }
    }

    if (!acted && !powerOutage_ && !cameras_.isOpen()) {
        // Strict Office-interior + facing hitbox so wall buttons never trigger from corridors or wrong side
        const bool insideOffice = (playerPos_.x > 12.15f && playerPos_.x < 17.85f &&
                                   playerPos_.y > 25.05f && playerPos_.y < 31.45f);
        if (insideOffice) {
            const float yawRad = playerYaw_ * (kPi / 180.f);
            const float fwdX = std::sin(yawRad);
            const float fwdZ = -std::cos(yawRad);
            float bestScore = 1.95f;
            int bestIdx = -1;
            auto& doors = world_.getDoors();
            for (size_t i = 0; i < doors.size(); ++i) {
                sf::Vector3f ppos = world_.getDoorPanelPos(i);
                float dx = ppos.x - playerPos_.x;
                float dz = ppos.z - playerPos_.y;
                float dist = std::hypot(dx, dz);
                if (dist > 1.95f) continue;
                float dot = (dist > 0.05f) ? ((dx * fwdX + dz * fwdZ) / dist) : 1.f;
                // Require looking generally toward the button (or standing right beside it within 1.15m)
                if (dot < 0.35f && dist > 1.15f) continue;
                float score = dist - dot * 0.35f;
                if (score < bestScore) {
                    bestScore = score;
                    bestIdx = static_cast<int>(i);
                }
            }
            if (bestIdx >= 0) {
                size_t dIdx = static_cast<size_t>(bestIdx);
                auto& d = doors[dIdx];
                if (d.state == DoorState::Open && battery_ > 1.f) {
                    d.state = DoorState::Closing;
                    d.closed = true;
                    triggerCameraShake(0.16f, 0.55f);
                    audio_.startDoorCloseSound(dIdx, {d.x, 1.5f, d.z});
                    Platform::triggerHaptic(HapticKind::Medium);
                    playerAnimState_ = PlayerAnimState::Interact;
                    playerActionTimer_ = 0.42f;
                } else if (d.state == DoorState::Closed) {
                    d.state = DoorState::Opening;
                    triggerCameraShake(0.12f, 0.35f);
                    audio_.startDoorOpenSound(dIdx, {d.x, 1.5f, d.z});
                    Platform::triggerHaptic(HapticKind::Light);
                    playerAnimState_ = PlayerAnimState::Interact;
                    playerActionTimer_ = 0.42f;
                }
            }
        }
    }
}

std::string Game::getDisplayModeLabel() const {
    if (displayMode_ == DisplayMode::Windowed) return "WINDOWED (1280x720)";
    if (displayMode_ == DisplayMode::WindowedFullscreen) return "WINDOWED FULLSCREEN";
    return "FULLSCREEN";
}

void Game::returnToMainMenu() {
    reserveBatteries_ = savedReserveBatteries_; // Restore persisted campaign reserves on abort/menu return
    audio_.setPaused(false);
    audio_.stopLoopingEntitySounds();
    audio_.stopCameraAmbience();
    audio_.stopDoorSounds();
    audio_.stopJumpscare();
    audio_.stopWinChime();
    audio_.stopVoiceLine();
    gameOverVoiceActive_ = false;
    audio_.stopMusicBox();
    audio_.stopAmbient();
    audio_.setPowerOutageAudioMode(false);
    audio_.startMenuMusic();
    audio_.resetMenuHoverTracking();
    screen_ = Screen::MainMenu;
    setMouseLocked(false);
}

void Game::beginNightWithIntro(int night, bool custom) {
    if (screen_ == Screen::NightIntro) return;
    pendingNight_ = std::clamp(night, 1, 6);
    pendingCustom_ = custom;
    nightIntroTimer_ = kNightIntroDuration;

    audio_.setPaused(false);
    audio_.stopLoopingEntitySounds();
    audio_.stopCameraAmbience();
    audio_.stopDoorSounds();
    audio_.stopJumpscare();
    audio_.stopWinChime();
    audio_.stopVoiceLine();
    gameOverVoiceActive_ = false;
    audio_.stopMusicBox();
    audio_.stopAmbient();
    audio_.setPowerOutageAudioMode(false);
    audio_.stopMenuMusic();

    screen_ = Screen::NightIntro;
    setMouseLocked(false);
}

void Game::startNight(int night, bool custom) {
    logStage("Game::startNight::begin");
    isCustomNight_ = custom;
    currentNight_ = std::clamp(night, 1, 6);
    (void)window_.setActive(true);
    logStage("Game::startNight::buildWorld");
    world_.buildFNAF1Pizzeria();
    logStage("Game::startNight::resetEntities");
    world_.clearBatteries();
    world_.clearFlashlightBatteries();
    cameras_.reset();
    animatronics_.reset(currentNight_, isCustomNight_ ? &customDiff_ : nullptr);

    playerPos_ = world_.getPlayerSpawn();
    playerYaw_ = 0.f;
    playerPitch_ = 0.f;
    crouchProgress_ = 0.f;
    playerCrouchBlend_ = 0.f;
    eyeHeight_ = kPlayerStandingEyeH;
    prevAnimPlayerPos_ = playerPos_;
    prevAnimPlayerYaw_ = playerYaw_;
    clothPitch_ = clothPitchVel_ = clothRoll_ = clothRollVel_ = 0.f;
    hairPitch_ = hairPitchVel_ = hairRoll_ = hairRollVel_ = 0.f;
    clothWaveAmp_ = 0.f;
    playerFlashRaiseBlend_ = 1.f;
    headBob_ = 0.f;
    walkBlend_ = 0.f;
    sprintBlend_ = 0.f;
    staminaExhausted_ = false;
    cameraRoll_ = 0.f;
    currentFov_ = graphics_.baseFov;
    cameraShakeTimer_ = 0.f;
    cameraShakeAmp_ = 0.f;
    shockPendingBlackout_ = 0.f;
    settingsFromPause_ = false;
    lastWatchedCamIdx_ = -1;
    lastWatchedCamMask_ = 0;
    stamina_ = 100.f;
    battery_ = 100.f;
    musicBox_ = 100.f;
    flashlightOn_ = true;
    flashlightCooldown_ = 0.f;
    flashlightMalfunctionTimer_ = 0.f;
    flashlightIntensity_ = 1.f;
    flashlightSwayYaw_ = 0.f;
    flashlightSwayPitch_ = 0.f;
    smoothedBounceStr_ = 0.f;
    envFlickerLevel_.fill(0.f);
    // Separate live flashlight charge (always 100%) from persistent campaign reserves
    reserveBatteries_ = isCustomNight_ ? 0 : savedReserveBatteries_;
    flashlightBattery_ = 100.f;
    flashlightPrevBars_ = 4;
    flashlightDropBarIdx_ = -1;
    flashlightDropAnimTimer_ = 0.f;
    batteryAutoPending_ = false;
    batteryAutoDelayTimer_ = 0.f;
    batteryRestoreAnimTimer_ = 0.f;
    batteryRestoreBarIdx_ = -1;
    flashlightSpawnTimer_ = 180.f;
    gameOverVoiceActive_ = false;
    windingMusicBox_ = false;
    powerOutage_ = false;
    nightClockState_ = NightClockState::NormalGameplay;
    heldBatteries_ = 0;
    installedBatteries_ = 0;
    currentHour_ = 0;
    nightElapsed_ = 0.f;
    devSkipBuf_.clear();

    // Centralized per-night random Power Outage probability (max 1 random outage per night)
    static constexpr float kPowerOutageNightProb[6] = {0.06f, 0.12f, 0.18f, 0.25f, 0.34f, 0.42f};
    float prob = kPowerOutageNightProb[std::clamp(currentNight_, 1, 6) - 1];
    std::uniform_real_distribution<float> u01(0.f, 1.f);
    randomOutageTriggered_ = false;
    randomOutageScheduled_ = (u01(rng_) < prob);
    if (randomOutageScheduled_) {
        std::uniform_real_distribution<float> tDist(95.f, 245.f);
        randomOutageTriggerTime_ = tDist(rng_);
    } else {
        randomOutageTriggerTime_ = 9999.f;
    }

    screen_ = Screen::Playing;
    audio_.setPaused(false);
    audio_.stopLoopingEntitySounds();
    audio_.stopCameraAmbience();
    audio_.stopDoorSounds();
    audio_.stopMenuMusic();
    audio_.stopJumpscare();
    audio_.stopWinChime();
    audio_.stopVoiceLine();
    audio_.setPowerOutageAudioMode(false);
    logStage("Game::startNight::audio");
    audio_.startAmbient();
    auto mb = world_.getMusicBoxPos();
    audio_.startMusicBox({mb.x, 1.0f, mb.y}, currentNight_);
    logStage("Game::startNight::done");
    touchCrouchToggled_ = false;
    resetTouchState();
    updateSafeAreaTouchLayout();
    setMouseLocked(true);
}

void Game::triggerPowerOutage() {
    if (powerOutage_) return;
    powerOutage_ = true;
    nightClockState_ = NightClockState::PowerOutage; // Immediately pause 6-minute Night Clock (AI remains active!)
    heldBatteries_ = 0;
    installedBatteries_ = 0;
    world_.spawnOutageFuses(rng_);
    cameras_.close();
    resetTouchState();
    audio_.stopCameraAmbience();
    audio_.stopDoorSounds();
    for (auto& d : world_.getDoors()) {
        d.closed = false;
        d.state = DoorState::Open;
    }
    audio_.setPowerOutageAudioMode(true);
    animatronics_.setPowerOutage(true, currentNight_);
    Platform::triggerHaptic(HapticKind::Heavy);
    setMouseLocked(true);
}

void Game::triggerShock() {
    if (powerOutage_ || cameras_.isBlackedOut() || shockPendingBlackout_ > 0.f) return;
    if (animatronics_.tryShockBonnie(currentNight_)) {
        audio_.play("shock", AudioBus::SFX, 95.f, 1.0f);
        // Brief 0.22s electric-blue high-voltage arc flash on CAM 5 before dropping into exact 2.0s blackout
        cameras_.triggerShockFlash(0.22f);
        shockPendingBlackout_ = 0.22f;
        triggerCameraShake(0.26f, 1.4f);
        Platform::triggerHaptic(HapticKind::Heavy);
    } else {
        // Shocking at Stage 1, 2, or 3 fails and immediately triggers Withered Bonnie's jumpscare!
        killerIdx_ = 1;
        killerName_ = "WITHERED BONNIE";
        ++deathTipCount_;
        jumpscareTimer_ = kJumpscareDuration;
        screen_ = Screen::Jumpscare;
        cameras_.close();
        resetTouchState();
        audio_.stopCameraAmbience();
        audio_.stopDoorSounds();
        audio_.stopLoopingEntitySounds();
        audio_.stopMusicBox();
        audio_.stopAmbient();
        audio_.playJumpscare();
        Platform::triggerHaptic(HapticKind::Jumpscare);
        setMouseLocked(false);
    }
}

void Game::run() {
    sf::Clock clock;
    while (window_.isOpen()) {
        float rawDt = clock.restart().asSeconds();
        fpsAccum_ += rawDt;
        ++fpsFrames_;
        if (fpsAccum_ >= 0.25f) {
            fpsValue_ = static_cast<int>(std::round(static_cast<float>(fpsFrames_) / fpsAccum_));
            fpsAccum_ = 0.f;
            fpsFrames_ = 0;
        }
        float dt = std::min(0.05f, rawDt);
        processEvents();
        update(dt);
        syncDiscordPresence();
        discordRpc_.tick(dt);
        render();
    }
    discordRpc_.shutdown();
}

bool Game::isMenuItemLocked(int idx) const {
    if (idx == 3) return (!night5Completed_); // Custom Night unlocks upon completing Chapter 1 (Night 5)
    if (idx == 6) return (!night5Completed_); // Extras / Dossiers (includes Ch.1 Bonus Night 6) unlocks after Night 5
    return false;
}

void Game::drawFullScreenBg(sf::Color col) {
    sf::RectangleShape bg({uiRight_ - uiLeft_, uiBottom_ - uiTop_});
    bg.setPosition({uiLeft_, uiTop_});
    bg.setFillColor(col);
    window_.draw(bg);
}

sf::Text Game::makeCrispText(const sf::Font& font, const std::string& str, unsigned int logicalPx) const {
    float dpiScale = std::max(Platform::getDisplayScale(), static_cast<float>(getDrawableSize().y) / 720.f);
    if (dpiScale > 1.25f) {
        sf::Text t(font, str, logicalPx * 2u);
        t.setScale({0.5f, 0.5f});
        return t;
    }
    return sf::Text(font, str, logicalPx);
}

void Game::drawCrtOverlay(std::uint8_t scanAlpha, std::uint8_t vigAlpha) {
    const float fullW = uiRight_ - uiLeft_;
    const float fullH = uiBottom_ - uiTop_;
    const int lines = static_cast<int>(std::ceil(fullH / 4.f)) + 1;
    sf::VertexArray scanLines(sf::PrimitiveType::Lines, static_cast<size_t>(lines * 2));
    const sf::Color scanCol(0, 0, 0, scanAlpha);
    for (int i = 0; i < lines; ++i) {
        float y = uiTop_ + static_cast<float>(i * 4);
        scanLines[static_cast<size_t>(i * 2)].position = {uiLeft_, y};
        scanLines[static_cast<size_t>(i * 2)].color = scanCol;
        scanLines[static_cast<size_t>(i * 2 + 1)].position = {uiRight_, y};
        scanLines[static_cast<size_t>(i * 2 + 1)].color = scanCol;
    }
    window_.draw(scanLines);

    if (vignetteTex_.getSize().x > 0) {
        sf::Sprite vigSp(vignetteTex_);
        vigSp.setPosition({uiLeft_, uiTop_});
        vigSp.setScale({fullW / static_cast<float>(vignetteTex_.getSize().x),
                        fullH / static_cast<float>(vignetteTex_.getSize().y)});
        vigSp.setColor(sf::Color(0, 0, 0, vigAlpha));
        window_.draw(vigSp);
    }
}

void Game::updateSliderFromMouse(sf::Vector2f uiPos) {
    if (settingsRow_ < 0 || settingsRow_ >= 5) return;
    const auto& r = Platform::isTouchControlsEnabled()
                  ? mobileSliderRects_[static_cast<size_t>(settingsRow_)]
                  : sliderRects_[static_cast<size_t>(settingsRow_)];
    float t = std::clamp((uiPos.x - r.position.x) / std::max(1.f, r.size.x), 0.f, 1.f);
    if (settingsRow_ < 3) {
        auto& s = audio_.settings();
        float* ptrs[3] = {&s.master, &s.music, &s.sfxAmbience};
        *ptrs[settingsRow_] = std::round(t * 100.f);
        audio_.applyVolumes();
        audio_.saveSettings();
    } else if (settingsRow_ == 3) {
        graphics_.baseFov = std::round(60.f + t * 40.f); // 60..100 deg
        currentFov_ = graphics_.baseFov;
        saveGraphicsSettings();
    } else if (settingsRow_ == 4) {
        if (Platform::isTouchControlsEnabled()) {
            touchSens_ = std::round((0.08f + t * 0.47f) * 100.f) / 100.f; // 0.08..0.55
        } else {
            mouseSens_ = std::round((0.05f + t * 0.35f) * 100.f) / 100.f; // 0.05..0.40
        }
        saveGraphicsSettings();
    }
}

void Game::handleUiPrimaryPress(sf::Vector2f uiPos, bool fromTouch) {
    if (screen_ == Screen::Splash) {
        return;
    } else if (screen_ == Screen::MainMenu) {
        for (size_t i = 0; i < mainMenuRects_.size(); ++i) {
            if (mainMenuRects_[i].contains(uiPos)) {
                int idx = static_cast<int>(i);
                menuIdx_ = idx;
                auto goScreen = [&](Screen next) {
                    menuStaticFlash_ = 0.14f;
                    audio_.playMenuClick();
                    Platform::triggerHaptic(HapticKind::Light);
                    audio_.resetMenuHoverTracking();
                    screen_ = next;
                };
                if (isMenuItemLocked(idx)) {
                    lockedFlashIdx_ = idx;
                    lockedFlashTimer_ = 0.45f;
                    audio_.playMenuLocked();
                    Platform::triggerHaptic(HapticKind::Heavy);
                } else if (i == 0) {
                    goScreen(Screen::PreNightIntro);
                } else if (i == 1) {
                    menuStaticFlash_ = 0.14f;
                    audio_.playMenuClick();
                    Platform::triggerHaptic(HapticKind::Light);
                    beginNightWithIntro(std::min(5, highestUnlockedNight_), false);
                } else if (i == 2) {
                    chapterSelIdx_ = 0;
                    chapterLockFlashTimer_ = 0.f;
                    goScreen(Screen::Chapters);
                } else if (i == 3) {
                    goScreen(Screen::CustomNight);
                } else if (i == 4) {
                    tutorialPage_ = 0;
                    goScreen(Screen::Tutorial);
                } else if (i == 5) {
                    settingsFromPause_ = false;
                    settingsRow_ = 0;
                    goScreen(Screen::Settings);
                } else if (i == 6) {
                    goScreen(Screen::Extras);
                } else if (i == 7) {
                    window_.close();
                }
                break;
            }
        }
    } else if (screen_ == Screen::Chapters) {
        if (chaptersBackRect_.contains(uiPos)) {
            menuStaticFlash_ = 0.14f;
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Light);
            audio_.resetMenuHoverTracking();
            screen_ = Screen::MainMenu;
        } else {
            for (size_t c = 0; c < chapterCardRects_.size(); ++c) {
                if (chapterCardRects_[c].contains(uiPos)) {
                    chapterSelIdx_ = static_cast<int>(c);
                    if (c == 0) {
                        menuStaticFlash_ = 0.14f;
                        audio_.playMenuClick();
                        Platform::triggerHaptic(HapticKind::Light);
                        beginNightWithIntro(std::min(5, highestUnlockedNight_), false);
                    } else {
                        chapterLockFlashIdx_ = static_cast<int>(c);
                        chapterLockFlashTimer_ = 0.45f;
                        audio_.playMenuLocked();
                        Platform::triggerHaptic(HapticKind::Heavy);
                    }
                    break;
                }
            }
        }
    } else if (screen_ == Screen::Extras) {
        if (extrasBackRect_.contains(uiPos)) {
            menuStaticFlash_ = 0.14f;
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Light);
            audio_.resetMenuHoverTracking();
            screen_ = Screen::MainMenu;
        } else if (extrasNight6Rect_.contains(uiPos)) {
            menuStaticFlash_ = 0.14f;
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Light);
            beginNightWithIntro(6, false);
        } else if (extrasPoseRect_.contains(uiPos)) {
            extrasPoseMode_ = (extrasPoseMode_ + 1) % 3;
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Light);
        } else if (extrasLightRect_.contains(uiPos)) {
            extrasLightMode_ = (extrasLightMode_ + 1) % 3;
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Light);
        } else {
            bool hitTab = false;
            for (size_t i = 0; i < extrasTabRects_.size(); ++i) {
                if (extrasTabRects_[i].contains(uiPos)) {
                    extrasIdx_ = static_cast<int>(i);
                    audio_.playMenuClick();
                    Platform::triggerHaptic(HapticKind::Light);
                    hitTab = true;
                    break;
                }
            }
            if (!hitTab && uiPos.x >= 55.f && uiPos.x <= 565.f && uiPos.y >= 164.f && uiPos.y <= 582.f) {
                extrasDragging_ = true;
                extrasLastMouseX_ = uiPos.x;
            }
        }
    } else if (screen_ == Screen::Chapters) {
        for (size_t c = 0; c < chapterCardRects_.size(); ++c) {
            if (chapterCardRects_[c].contains(uiPos)) {
                int idx = static_cast<int>(c);
                if (chapterSelIdx_ != idx) {
                    chapterSelIdx_ = idx;
                    if (idx == 0) audio_.playMenuHover(500 + idx);
                    else audio_.playMenuLocked();
                }
                break;
            }
        }
    } else if (screen_ == Screen::Extras) {
        bool n6Hov = extrasNight6Rect_.contains(uiPos);
        if (n6Hov != extrasNight6Hover_) {
            extrasNight6Hover_ = n6Hov;
            if (n6Hov) audio_.playMenuHover(160);
        }
    } else if (screen_ == Screen::Paused) {
        if (pauseResumeRect_.contains(uiPos)) {
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Light);
            screen_ = Screen::Playing;
            audio_.setPaused(false);
            resetTouchState();
            setMouseLocked(!cameras_.isOpen());
        } else if (pauseSettingsRect_.contains(uiPos)) {
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Light);
            audio_.resetMenuHoverTracking();
            settingsFromPause_ = true;
            settingsRow_ = 0;
            screen_ = Screen::Settings;
        } else if (pauseMenuRect_.contains(uiPos)) {
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Medium);
            settingsFromPause_ = false;
            returnToMainMenu();
        }
    } else if (screen_ == Screen::PreNightIntro) {
        if (introGoRect_.contains(uiPos)) {
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Medium);
            beginNightWithIntro(1, false);
        } else if (tutorialBackRect_.contains(uiPos)) {
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Light);
            audio_.resetMenuHoverTracking();
            screen_ = Screen::MainMenu;
        }
    } else if (screen_ == Screen::Tutorial) {
        if (tutorialBackRect_.contains(uiPos)) {
            menuStaticFlash_ = 0.14f;
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Light);
            audio_.resetMenuHoverTracking();
            screen_ = Screen::MainMenu;
        } else if (tutorialPage_ > 0 && tutorialPrevRect_.contains(uiPos)) {
            --tutorialPage_;
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Light);
        } else if (tutorialPage_ < 2 && tutorialNextRect_.contains(uiPos)) {
            ++tutorialPage_;
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Light);
        } else {
            for (size_t t = 0; t < tutorialTabRects_.size(); ++t) {
                if (tutorialTabRects_[t].contains(uiPos)) {
                    if (tutorialPage_ != static_cast<int>(t)) {
                        tutorialPage_ = static_cast<int>(t);
                        audio_.playMenuClick();
                        Platform::triggerHaptic(HapticKind::Light);
                    }
                    break;
                }
            }
        }
    } else if (screen_ == Screen::CustomNight) {
        if (customBackRect_.contains(uiPos)) {
            menuStaticFlash_ = 0.14f;
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Light);
            audio_.resetMenuHoverTracking();
            screen_ = Screen::MainMenu;
            return;
        }
        static constexpr std::array<std::array<int, 4>, 5> kCustomPresets = {{
            {{12, 12,  0,  0}},
            {{ 0,  8, 16, 10}},
            {{10,  0, 14, 18}},
            {{16, 16, 12,  0}},
            {{20, 20, 20, 20}}
        }};
        int* vals[4] = {&customDiff_.freddy, &customDiff_.bonnie, &customDiff_.chica, &customDiff_.foxy};
        for (size_t p = 0; p < 5; ++p) {
            if (customPresetRects_[p].contains(uiPos)) {
                customPresetIdx_ = static_cast<int>(p);
                for (size_t k = 0; k < 4; ++k) {
                    *vals[k] = kCustomPresets[p][k];
                    if (*vals[k] > 0) customSavedVals_[k] = *vals[k];
                }
                audio_.playMenuClick();
                Platform::triggerHaptic(HapticKind::Light);
            }
        }
        for (size_t i = 0; i < 4; ++i) {
            if (customToggleRects_[i].contains(uiPos)) {
                customRow_ = static_cast<int>(i);
                customPresetIdx_ = -1;
                if (*vals[i] > 0) {
                    customSavedVals_[i] = *vals[i];
                    *vals[i] = 0;
                } else {
                    *vals[i] = std::clamp(customSavedVals_[i], 1, 20);
                }
                audio_.playMenuClick();
                Platform::triggerHaptic(HapticKind::Light);
            } else if (customMinusRects_[i].contains(uiPos)) {
                customRow_ = static_cast<int>(i);
                customPresetIdx_ = -1;
                *vals[i] = std::max(0, *vals[i] - 1);
                if (*vals[i] > 0) customSavedVals_[i] = *vals[i];
                audio_.playMenuClick();
                Platform::triggerHaptic(HapticKind::Light);
            } else if (customPlusRects_[i].contains(uiPos)) {
                customRow_ = static_cast<int>(i);
                customPresetIdx_ = -1;
                *vals[i] = std::min(20, *vals[i] + 1);
                if (*vals[i] > 0) customSavedVals_[i] = *vals[i];
                audio_.playMenuClick();
                Platform::triggerHaptic(HapticKind::Light);
            }
        }
        if (customRandomRect_.contains(uiPos)) {
            std::uniform_int_distribution<int> d(0, 20);
            int sum = 0;
            for (size_t i = 0; i < 4; ++i) {
                *vals[i] = d(rng_);
                sum += *vals[i];
                if (*vals[i] > 0) customSavedVals_[i] = *vals[i];
            }
            if (sum == 0) *vals[0] = 5;
            customPresetIdx_ = -1;
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Light);
        } else if (customResetRect_.contains(uiPos)) {
            for (size_t i = 0; i < 4; ++i) {
                *vals[i] = 0;
            }
            customPresetIdx_ = -1;
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Light);
        } else if (customStartRect_.contains(uiPos)) {
            int total = customDiff_.freddy + customDiff_.bonnie + customDiff_.chica + customDiff_.foxy;
            if (total > 0) {
                audio_.playMenuClick();
                Platform::triggerHaptic(HapticKind::Medium);
                beginNightWithIntro(6, true);
            } else {
                audio_.playMenuLocked();
                Platform::triggerHaptic(HapticKind::Heavy);
            }
        }
    } else if (screen_ == Screen::Settings) {
        const bool touchUi = Platform::isTouchControlsEnabled();
        const sf::FloatRect& backR = touchUi ? mobileBackBtnRect_ : settingsBackRect_;
        if (backR.contains(uiPos)) {
            audio_.saveSettings();
            saveGraphicsSettings();
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Light);
            audio_.resetMenuHoverTracking();
            if (settingsFromPause_) {
                settingsFromPause_ = false;
                screen_ = Screen::Paused;
            } else {
                menuStaticFlash_ = 0.14f;
                screen_ = Screen::MainMenu;
            }
            return;
        }
        if (touchUi) {
            for (size_t tab = 0; tab < 2; ++tab) {
                if (mobileSettingsTabRects_[tab].contains(uiPos)) {
                    if (mobileSettingsTab_ != static_cast<int>(tab)) {
                        mobileSettingsTab_ = static_cast<int>(tab);
                        audio_.playMenuClick();
                        Platform::triggerHaptic(HapticKind::Light);
                    }
                    return;
                }
            }
            if (mobileSettingsTab_ == 0) {
                for (size_t i = 0; i < mobileSliderRects_.size(); ++i) {
                    sf::FloatRect hit({mobileSliderRects_[i].position.x - 28.f, mobileSliderRects_[i].position.y - 30.f},
                                      {mobileSliderRects_[i].size.x + 180.f, mobileSliderRects_[i].size.y + 52.f});
                    if (hit.contains(uiPos)) {
                        settingsRow_ = static_cast<int>(i);
                        draggingSlider_ = true;
                        updateSliderFromMouse(uiPos);
                        Platform::triggerHaptic(HapticKind::Light);
                        return;
                    }
                }
            } else {
                for (size_t t = 0; t < mobileToggleRects_.size(); ++t) {
                    if (mobileToggleRects_[t].contains(uiPos)) {
                        switch (t) {
                            case 0:
                                applyGraphicsPreset(static_cast<GraphicsQuality>((static_cast<int>(graphics_.quality) + 1) % 4));
                                break;
                            case 1:
                                graphics_.floorReflection = (graphics_.floorReflection + 1) % 3;
                                break;
                            case 2:
                                graphics_.bounceLighting = !graphics_.bounceLighting;
                                break;
                            case 3:
                                graphics_.fpsCapMode = (graphics_.fpsCapMode + 1) % 3;
                                applySyncSettings();
                                break;
                            case 4:
                                graphics_.showFps = !graphics_.showFps;
                                break;
                            case 5:
                                graphics_.envLightFlicker = !graphics_.envLightFlicker;
                                break;
                            case 6:
                                graphics_.dynamicCamInterference = !graphics_.dynamicCamInterference;
                                break;
                            case 7:
                                graphics_.reactiveAnimIdle = !graphics_.reactiveAnimIdle;
                                break;
                        }
                        saveGraphicsSettings();
                        audio_.playMenuClick();
                        Platform::triggerHaptic(HapticKind::Light);
                        return;
                    }
                }
            }
            return;
        }
        bool hitSlider = false;
        const float padY = fromTouch ? 20.f : 12.f;
        for (size_t i = 0; i < sliderRects_.size(); ++i) {
            sf::FloatRect hit({sliderRects_[i].position.x - 18.f, sliderRects_[i].position.y - padY},
                              {sliderRects_[i].size.x + 36.f, sliderRects_[i].size.y + padY * 2.f});
            if (hit.contains(uiPos)) {
                settingsRow_ = static_cast<int>(i);
                draggingSlider_ = true;
                updateSliderFromMouse(uiPos);
                Platform::triggerHaptic(HapticKind::Light);
                hitSlider = true;
                break;
            }
        }
        if (!hitSlider) {
            for (size_t t = 0; t < settingsToggleRects_.size(); ++t) {
                if (settingsToggleRects_[t].contains(uiPos)) {
                    settingsRow_ = 5 + static_cast<int>(t);
                    switch (t) {
                        case 0:
                            if (!Platform::isMobile()) {
                                applyDisplayMode(static_cast<DisplayMode>((static_cast<int>(displayMode_) + 1) % 3));
                            }
                            break;
                        case 1:
                            applyGraphicsPreset(static_cast<GraphicsQuality>((static_cast<int>(graphics_.quality) + 1) % 4));
                            break;
                        case 2:
                            graphics_.floorReflection = (graphics_.floorReflection + 1) % 3;
                            break;
                        case 3:
                            graphics_.bounceLighting = !graphics_.bounceLighting;
                            break;
                        case 4:
                            graphics_.vsync = !graphics_.vsync;
                            applySyncSettings();
                            break;
                        case 5:
                            graphics_.fpsCapMode = (graphics_.fpsCapMode + 1) % 3;
                            applySyncSettings();
                            break;
                        case 6:
                            graphics_.showFps = !graphics_.showFps;
                            break;
                        case 7:
                            graphics_.envLightFlicker = !graphics_.envLightFlicker;
                            break;
                        case 8:
                            graphics_.dynamicCamInterference = !graphics_.dynamicCamInterference;
                            break;
                        case 9:
                            graphics_.reactiveAnimIdle = !graphics_.reactiveAnimIdle;
                            break;
                    }
                    saveGraphicsSettings();
                    audio_.playMenuClick();
                    Platform::triggerHaptic(HapticKind::Light);
                    break;
                }
            }
        }
    } else if (screen_ == Screen::GameOver) {
        if (!gameOverVoiceActive_) {
            if (endPrimaryBtnRect_.contains(uiPos)) {
                audio_.playMenuClick();
                Platform::triggerHaptic(HapticKind::Medium);
                beginNightWithIntro(currentNight_, isCustomNight_);
            } else if (endSecondaryBtnRect_.contains(uiPos)) {
                audio_.playMenuClick();
                Platform::triggerHaptic(HapticKind::Light);
                returnToMainMenu();
            }
        }
    } else if (screen_ == Screen::NightCompleted) {
        if (endPrimaryBtnRect_.contains(uiPos)) {
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Medium);
            beginNightWithIntro(currentNight_ + 1, false);
        } else if (endSecondaryBtnRect_.contains(uiPos)) {
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Light);
            returnToMainMenu();
        }
    } else if (screen_ == Screen::Chapter1Ending) {
        if (endingPhase_ == 4 && endingPhaseTimer_ > 0.6f) {
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Light);
            returnToMainMenu();
        } else if (endingPhase_ == 5 && endingFreddyCaptureT_ >= 4.25f) {
            // Retry Escape cleanly from Phase 1 Corridor Run!
            audio_.stopJumpscare();
            audio_.stopLoopingEntitySounds();
            audio_.playMenuClick();
            endingPhase_ = 1;
            endingPhaseTimer_ = 0.f;
            endingFreddyCaptureT_ = 0.f;
            endingProgress_ = 0.f;
            endingChaserDist_ = 6.6f;
            endingYaw_ = 0.f;
            endingPitch_ = 0.f;
            endingFadeAlpha_ = 0.f;
            setMouseLocked(!Platform::isTouchControlsEnabled());
        } else if (fromTouch && endingPhase_ >= 1 && endingPhase_ <= 3 && !(endingPhase_ == 3 && endingFredbearTriggered_)) {
            endingTouchForward_ = true;
        }
    } else if (screen_ == Screen::FinalVictory) {
        if (endPrimaryBtnRect_.contains(uiPos) || endSecondaryBtnRect_.contains(uiPos)) {
            audio_.playMenuClick();
            Platform::triggerHaptic(HapticKind::Light);
            returnToMainMenu();
        }
    } else if (screen_ == Screen::Playing && cameras_.isOpen()) {
        if (Platform::isTouchControlsEnabled() && touchCamCloseRect_.contains(uiPos)) {
            performCameraToggle();
            return;
        }
        bool shockReq = false;
        bool reverseReq = false;
        bool wasCamLight = cameras_.isFlashlightOn();
        CamId prevCam = cameras_.getCurrentCam();
        if (cameras_.handleClick(uiPos, shockReq, reverseReq)) {
            if (shockReq) {
                triggerShock();
            } else if (reverseReq) {
                if (animatronics_.triggerReverseMusicBox(audio_)) {
                    audio_.play("cam_switch", AudioBus::SFX, 65.f, 0.78f);
                    Platform::triggerHaptic(HapticKind::Medium);
                }
            } else {
                bool nowCamLight = cameras_.isFlashlightOn();
                if (wasCamLight != nowCamLight) {
                    audio_.playFlashlightToggle(nowCamLight, 80.f);
                    Platform::triggerHaptic(HapticKind::Light);
                }
                if (cameras_.getCurrentCam() != prevCam) {
                    audio_.playCamSwitch();
                    Platform::triggerHaptic(HapticKind::Light);
                }
            }
        }
    } else if (screen_ == Screen::Playing && !cameras_.isOpen() && !fromTouch && !mouseLocked_) {
        if (Platform::isTouchControlsEnabled()) {
            if (touchPauseRect_.contains(uiPos)) {
                screen_ = Screen::Paused;
                audio_.setPaused(true);
                resetTouchState();
            } else if (touchFlashRect_.contains(uiPos)) {
                performFlashlightToggle();
            } else if (touchCamRect_.contains(uiPos)) {
                performCameraToggle();
            } else if (touchInteractRect_.contains(uiPos)) {
                performInteractAction();
            } else if (touchCrouchRect_.contains(uiPos)) {
                touchCrouchToggled_ = !touchCrouchToggled_;
                Platform::triggerHaptic(HapticKind::Light);
            }
        } else if (uiPos.y < 650.f) {
            setMouseLocked(true);
        }
    }
}

void Game::handleUiPointerMove(sf::Vector2f uiPos, bool fromTouch) {
    if (screen_ == Screen::Splash) {
        return;
    } else if (screen_ == Screen::Extras && extrasDragging_) {
        float dx = uiPos.x - extrasLastMouseX_;
        extrasYawDeg_ += dx * 0.55f;
        extrasLastMouseX_ = uiPos.x;
        return;
    } else if (screen_ == Screen::Settings && draggingSlider_) {
        updateSliderFromMouse(uiPos);
        return;
    }
    if (fromTouch) return; // No hover highlights/SFX on touch screens

    if (screen_ == Screen::MainMenu) {
        for (size_t i = 0; i < mainMenuRects_.size(); ++i) {
            if (mainMenuRects_[i].contains(uiPos)) {
                int idx = static_cast<int>(i);
                if (menuIdx_ != idx) {
                    menuIdx_ = idx;
                    if (isMenuItemLocked(idx)) {
                        audio_.playMenuLocked();
                    } else {
                        audio_.playMenuHover(idx);
                    }
                }
                break;
            }
        }
    } else if (screen_ == Screen::Chapters) {
        for (size_t c = 0; c < chapterCardRects_.size(); ++c) {
            if (chapterCardRects_[c].contains(uiPos)) {
                int idx = static_cast<int>(c);
                if (chapterSelIdx_ != idx) {
                    chapterSelIdx_ = idx;
                    if (idx == 0) audio_.playMenuHover(500 + idx);
                    else audio_.playMenuLocked();
                }
                break;
            }
        }
    } else if (screen_ == Screen::Extras) {
        bool n6Hov = extrasNight6Rect_.contains(uiPos);
        if (n6Hov != extrasNight6Hover_) {
            extrasNight6Hover_ = n6Hov;
            if (n6Hov) audio_.playMenuHover(160);
        }
    } else if (screen_ == Screen::Paused) {
        int newHov = -1;
        if (pauseResumeRect_.contains(uiPos)) newHov = 0;
        else if (pauseSettingsRect_.contains(uiPos)) newHov = 1;
        else if (pauseMenuRect_.contains(uiPos)) newHov = 2;
        if (newHov != pauseHoverIdx_) {
            pauseHoverIdx_ = newHov;
            if (newHov >= 0) audio_.playMenuHover(400 + newHov);
        }
    } else if (screen_ == Screen::CustomNight) {
        int prevP = customHoverPreset_;
        int prevC = customHoverCard_;
        int prevA = customHoverAction_;
        customHoverPreset_ = -1;
        customHoverCard_ = -1;
        customHoverAction_ = -1;
        for (size_t p = 0; p < 5; ++p) {
            if (customPresetRects_[p].contains(uiPos)) { customHoverPreset_ = static_cast<int>(p); break; }
        }
        for (size_t i = 0; i < 4; ++i) {
            if (customPortraitRects_[i].contains(uiPos)) { customHoverCard_ = static_cast<int>(i); break; }
        }
        if (customRandomRect_.contains(uiPos)) customHoverAction_ = 0;
        else if (customResetRect_.contains(uiPos)) customHoverAction_ = 1;
        else if (customStartRect_.contains(uiPos)) customHoverAction_ = 2;
        if (customHoverPreset_ >= 0 && customHoverPreset_ != prevP) audio_.playMenuHover(210 + customHoverPreset_);
        else if (customHoverCard_ >= 0 && customHoverCard_ != prevC) audio_.playMenuHover(220 + customHoverCard_);
        else if (customHoverAction_ >= 0 && customHoverAction_ != prevA) audio_.playMenuHover(230 + customHoverAction_);
    } else if (screen_ == Screen::Settings) {
        int hoverRow = -1;
        for (size_t i = 0; i < sliderRects_.size(); ++i) {
            sf::FloatRect hit({sliderRects_[i].position.x - 16.f, sliderRects_[i].position.y - 26.f},
                              {sliderRects_[i].size.x + 86.f, sliderRects_[i].size.y + 38.f});
            if (hit.contains(uiPos)) { hoverRow = static_cast<int>(i); break; }
        }
        if (hoverRow < 0) {
            for (size_t t = 0; t < settingsToggleRects_.size(); ++t) {
                if (settingsToggleRects_[t].contains(uiPos)) { hoverRow = 5 + static_cast<int>(t); break; }
            }
        }
        if (hoverRow >= 0 && hoverRow != settingsRow_) {
            settingsRow_ = hoverRow;
            audio_.playMenuHover(300 + hoverRow);
        }
    } else if (screen_ == Screen::Tutorial) {
        for (size_t t = 0; t < tutorialTabRects_.size(); ++t) {
            if (tutorialTabRects_[t].contains(uiPos)) {
                audio_.playMenuHover(500 + static_cast<int>(t));
                break;
            }
        }
    }
}

void Game::handleUiPrimaryRelease() {
    draggingSlider_ = false;
    extrasDragging_ = false;
    endingTouchForward_ = false;
}

void Game::processEvents() {
    while (const std::optional event = window_.pollEvent()) {
        if (event->is<sf::Event::Closed>()) {
            audio_.saveSettings();
            window_.close();
            return;
        }
        if (event->is<sf::Event::Resized>()) {
            Platform::configureNativeWindow();
            setupViewport();
            updateSafeAreaTouchLayout();
        }
        if (event->is<sf::Event::FocusLost>()) {
            resetTouchState();
            saveGraphicsSettings();
            audio_.saveSettings();
            if (screen_ == Screen::Playing) {
                // iOS willResignActive / didEnterBackground: pause shift clock & suspend audio safely
                screen_ = Screen::Paused;
                audio_.setPaused(true);
                setMouseLocked(false);
                appSuspendedAudio_ = false;
            } else if (Platform::isMobile()) {
                // Pause menu/ending/ambience audio cleanly while mobile app is backgrounded or interrupted by call
                audio_.setPaused(true);
                appSuspendedAudio_ = true;
            }
        }
        if (event->is<sf::Event::FocusGained>()) {
            if (Platform::isMobile()) {
                Platform::initAudioSession();
                Platform::configureNativeWindow();

                setupViewport();
                updateSafeAreaTouchLayout();
                if (appSuspendedAudio_ && screen_ != Screen::Paused) {
                    audio_.setPaused(false);
                }
                appSuspendedAudio_ = false;
            }
            if (screen_ == Screen::Playing && mouseLocked_ && !cameras_.isOpen()) {
                auto c = sf::Vector2i(static_cast<int>(window_.getSize().x / 2), static_cast<int>(window_.getSize().y / 2));
                sf::Mouse::setPosition(c, window_);
            }
        }

        if (const auto* kp = event->getIf<sf::Event::KeyPressed>()) {
            if (kp->code == sf::Keyboard::Key::F10 && !Platform::isMobile()) {
                Platform::setDesktopTouchPreview(!Platform::isTouchControlsEnabled());
                updateSafeAreaTouchLayout();
                setMouseLocked(screen_ == Screen::Playing && !cameras_.isOpen() && !Platform::isTouchControlsEnabled());
                continue;
            }
            if (kp->code == sf::Keyboard::Key::F11 && !Platform::isMobile()) {
                int next = (static_cast<int>(displayMode_) + 1) % 3;
                applyDisplayMode(static_cast<DisplayMode>(next));
                saveGraphicsSettings();
                continue;
            }

            if (screen_ == Screen::Splash) {
                // Non-skippable 3-second TREETIFY STUDIOS intro
                continue;
            } else if (screen_ == Screen::MainMenu) {
                if (kp->code == sf::Keyboard::Key::Up || kp->code == sf::Keyboard::Key::W) {
                    menuIdx_ = (menuIdx_ + 7) % 8;
                    if (isMenuItemLocked(menuIdx_)) {
                        audio_.playMenuLocked();
                    } else {
                        audio_.playMenuHover(menuIdx_);
                    }
                } else if (kp->code == sf::Keyboard::Key::Down || kp->code == sf::Keyboard::Key::S) {
                    menuIdx_ = (menuIdx_ + 1) % 8;
                    if (isMenuItemLocked(menuIdx_)) {
                        audio_.playMenuLocked();
                    } else {
                        audio_.playMenuHover(menuIdx_);
                    }
                } else if (kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::Space) {
                    auto goScreen = [&](Screen next) {
                        menuStaticFlash_ = 0.14f;
                        audio_.playMenuClick();
                        audio_.resetMenuHoverTracking();
                        screen_ = next;
                    };
                    if (isMenuItemLocked(menuIdx_)) {
                        lockedFlashIdx_ = menuIdx_;
                        lockedFlashTimer_ = 0.45f;
                        audio_.playMenuLocked();
                    } else if (menuIdx_ == 0) {
                        goScreen(Screen::PreNightIntro);
                    } else if (menuIdx_ == 1) {
                        menuStaticFlash_ = 0.14f;
                        audio_.playMenuClick();
                        beginNightWithIntro(std::min(5, highestUnlockedNight_), false);
                    } else if (menuIdx_ == 2) {
                        chapterSelIdx_ = 0;
                        chapterLockFlashTimer_ = 0.f;
                        goScreen(Screen::Chapters);
                    } else if (menuIdx_ == 3) {
                        goScreen(Screen::CustomNight);
                    } else if (menuIdx_ == 4) {
                        tutorialPage_ = 0;
                        goScreen(Screen::Tutorial);
                    } else if (menuIdx_ == 5) {
                        settingsFromPause_ = false;
                        settingsRow_ = 0;
                        goScreen(Screen::Settings);
                    } else if (menuIdx_ == 6) {
                        goScreen(Screen::Extras);
                    } else if (menuIdx_ == 7) {
                        window_.close();
                    }
                }
            } else if (screen_ == Screen::Chapters) {
                if (kp->code == sf::Keyboard::Key::Escape) {
                    menuStaticFlash_ = 0.14f;
                    audio_.playMenuClick();
                    audio_.resetMenuHoverTracking();
                    screen_ = Screen::MainMenu;
                } else if (kp->code == sf::Keyboard::Key::Left || kp->code == sf::Keyboard::Key::A) {
                    chapterSelIdx_ = (chapterSelIdx_ + 2) % 3;
                    if (chapterSelIdx_ == 0) audio_.playMenuHover(500);
                    else audio_.playMenuLocked();
                } else if (kp->code == sf::Keyboard::Key::Right || kp->code == sf::Keyboard::Key::D) {
                    chapterSelIdx_ = (chapterSelIdx_ + 1) % 3;
                    if (chapterSelIdx_ == 0) audio_.playMenuHover(500);
                    else audio_.playMenuLocked();
                } else if (kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::Space) {
                    if (chapterSelIdx_ == 0) {
                        menuStaticFlash_ = 0.14f;
                        audio_.playMenuClick();
                        beginNightWithIntro(std::min(5, highestUnlockedNight_), false);
                    } else {
                        chapterLockFlashIdx_ = chapterSelIdx_;
                        chapterLockFlashTimer_ = 0.45f;
                        audio_.playMenuLocked();
                    }
                }
            } else if (screen_ == Screen::Extras) {
                if (kp->code == sf::Keyboard::Key::Escape) {
                    menuStaticFlash_ = 0.14f;
                    audio_.playMenuClick();
                    audio_.resetMenuHoverTracking();
                    screen_ = Screen::MainMenu;
                } else if (kp->code == sf::Keyboard::Key::Num6 || kp->code == sf::Keyboard::Key::Enter) {
                    menuStaticFlash_ = 0.14f;
                    audio_.playMenuClick();
                    beginNightWithIntro(6, false);
                } else if (kp->code == sf::Keyboard::Key::Left || kp->code == sf::Keyboard::Key::A) {
                    extrasYawDeg_ -= 22.f;
                } else if (kp->code == sf::Keyboard::Key::Right || kp->code == sf::Keyboard::Key::D) {
                    extrasYawDeg_ += 22.f;
                } else if (kp->code == sf::Keyboard::Key::Up || kp->code == sf::Keyboard::Key::W) {
                    extrasIdx_ = (extrasIdx_ + 4) % 5;
                    audio_.playMenuHover(100 + extrasIdx_);
                } else if (kp->code == sf::Keyboard::Key::Down || kp->code == sf::Keyboard::Key::S) {
                    extrasIdx_ = (extrasIdx_ + 1) % 5;
                    audio_.playMenuHover(100 + extrasIdx_);
                } else if (kp->code == sf::Keyboard::Key::P) {
                    extrasPoseMode_ = (extrasPoseMode_ + 1) % 3;
                    audio_.playMenuClick();
                } else if (kp->code == sf::Keyboard::Key::L) {
                    extrasLightMode_ = (extrasLightMode_ + 1) % 3;
                    audio_.playMenuClick();
                }
            } else if (screen_ == Screen::PreNightIntro) {
                if (kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::Space) {
                    audio_.playMenuClick();
                    beginNightWithIntro(1, false);
                } else if (kp->code == sf::Keyboard::Key::Escape) {
                    audio_.playMenuClick();
                    audio_.resetMenuHoverTracking();
                    screen_ = Screen::MainMenu;
                }
            } else if (screen_ == Screen::NightIntro) {
                if (kp->code == sf::Keyboard::Key::Escape) {
                    returnToMainMenu();
                }
            } else if (screen_ == Screen::CustomNight) {
                int* vals[4] = {&customDiff_.freddy, &customDiff_.bonnie, &customDiff_.chica, &customDiff_.foxy};
                if (kp->code == sf::Keyboard::Key::Escape) {
                    audio_.playMenuClick();
                    audio_.resetMenuHoverTracking();
                    screen_ = Screen::MainMenu;
                } else if (kp->code == sf::Keyboard::Key::Up || kp->code == sf::Keyboard::Key::W) {
                    customRow_ = (customRow_ + 3) % 4;
                    audio_.playMenuHover(200 + customRow_);
                } else if (kp->code == sf::Keyboard::Key::Down || kp->code == sf::Keyboard::Key::S) {
                    customRow_ = (customRow_ + 1) % 4;
                    audio_.playMenuHover(200 + customRow_);
                } else if (kp->code == sf::Keyboard::Key::Left || kp->code == sf::Keyboard::Key::A) {
                    *vals[customRow_] = std::max(0, *vals[customRow_] - 1);
                    customPresetIdx_ = -1;
                    if (*vals[customRow_] > 0) customSavedVals_[static_cast<size_t>(customRow_)] = *vals[customRow_];
                    audio_.playMenuClick();
                } else if (kp->code == sf::Keyboard::Key::Right || kp->code == sf::Keyboard::Key::D) {
                    *vals[customRow_] = std::min(20, *vals[customRow_] + 1);
                    customPresetIdx_ = -1;
                    if (*vals[customRow_] > 0) customSavedVals_[static_cast<size_t>(customRow_)] = *vals[customRow_];
                    audio_.playMenuClick();
                } else if (kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::Space) {
                    if (customDiff_.freddy + customDiff_.bonnie + customDiff_.chica + customDiff_.foxy > 0) {
                        audio_.playMenuClick();
                        beginNightWithIntro(6, true);
                    } else {
                        audio_.playMenuLocked();
                    }
                }
            } else if (screen_ == Screen::Settings) {
                auto& s = audio_.settings();
                float* audioPtrs[3] = {&s.master, &s.music, &s.sfxAmbience};
                if (kp->code == sf::Keyboard::Key::Escape) {
                    audio_.saveSettings();
                    saveGraphicsSettings();
                    audio_.playMenuClick();
                    audio_.resetMenuHoverTracking();
                    if (settingsFromPause_) {
                        settingsFromPause_ = false;
                        screen_ = Screen::Paused;
                    } else {
                        menuStaticFlash_ = 0.14f;
                        screen_ = Screen::MainMenu;
                    }
                } else if (kp->code == sf::Keyboard::Key::Up || kp->code == sf::Keyboard::Key::W) {
                    settingsRow_ = (settingsRow_ + 14) % 15;
                    audio_.playMenuHover(300 + settingsRow_);
                } else if (kp->code == sf::Keyboard::Key::Down || kp->code == sf::Keyboard::Key::S) {
                    settingsRow_ = (settingsRow_ + 1) % 15;
                    audio_.playMenuHover(300 + settingsRow_);
                } else if (kp->code == sf::Keyboard::Key::Left || kp->code == sf::Keyboard::Key::A) {
                    if (settingsRow_ < 3) {
                        *audioPtrs[settingsRow_] = std::max(0.f, *audioPtrs[settingsRow_] - 5.f);
                        audio_.applyVolumes();
                        audio_.saveSettings();
                    } else if (settingsRow_ == 3) {
                        graphics_.baseFov = std::max(60.f, graphics_.baseFov - 2.f);
                        currentFov_ = graphics_.baseFov;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 4) {
                        if (Platform::isTouchControlsEnabled()) {
                            touchSens_ = std::max(0.08f, std::round((touchSens_ - 0.02f) * 100.f) / 100.f);
                        } else {
                            mouseSens_ = std::max(0.05f, std::round((mouseSens_ - 0.02f) * 100.f) / 100.f);
                        }
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 5) {
                        if (!Platform::isMobile()) {
                            int next = (static_cast<int>(displayMode_) + 2) % 3;
                            applyDisplayMode(static_cast<DisplayMode>(next));
                            saveGraphicsSettings();
                        }
                    } else if (settingsRow_ == 6) {
                        int nextQ = (static_cast<int>(graphics_.quality) + 3) % 4;
                        applyGraphicsPreset(static_cast<GraphicsQuality>(nextQ));
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 7) {
                        graphics_.floorReflection = (graphics_.floorReflection + 2) % 3;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 8) {
                        graphics_.bounceLighting = !graphics_.bounceLighting;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 9) {
                        graphics_.vsync = !graphics_.vsync;
                        applySyncSettings();
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 10) {
                        graphics_.fpsCapMode = (graphics_.fpsCapMode + 2) % 3;
                        applySyncSettings();
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 11) {
                        graphics_.showFps = !graphics_.showFps;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 12) {
                        graphics_.envLightFlicker = !graphics_.envLightFlicker;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 13) {
                        graphics_.dynamicCamInterference = !graphics_.dynamicCamInterference;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 14) {
                        graphics_.reactiveAnimIdle = !graphics_.reactiveAnimIdle;
                        saveGraphicsSettings();
                    }
                    audio_.playMenuClick();
                } else if (kp->code == sf::Keyboard::Key::Right || kp->code == sf::Keyboard::Key::D || kp->code == sf::Keyboard::Key::Enter) {
                    if (settingsRow_ < 3 && kp->code != sf::Keyboard::Key::Enter) {
                        *audioPtrs[settingsRow_] = std::min(100.f, *audioPtrs[settingsRow_] + 5.f);
                        audio_.applyVolumes();
                        audio_.saveSettings();
                    } else if (settingsRow_ == 3 && kp->code != sf::Keyboard::Key::Enter) {
                        graphics_.baseFov = std::min(100.f, graphics_.baseFov + 2.f);
                        currentFov_ = graphics_.baseFov;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 4 && kp->code != sf::Keyboard::Key::Enter) {
                        if (Platform::isTouchControlsEnabled()) {
                            touchSens_ = std::min(0.55f, std::round((touchSens_ + 0.02f) * 100.f) / 100.f);
                        } else {
                            mouseSens_ = std::min(0.40f, std::round((mouseSens_ + 0.02f) * 100.f) / 100.f);
                        }
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 5) {
                        if (!Platform::isMobile()) {
                            int next = (static_cast<int>(displayMode_) + 1) % 3;
                            applyDisplayMode(static_cast<DisplayMode>(next));
                            saveGraphicsSettings();
                        }
                    } else if (settingsRow_ == 6) {
                        int nextQ = (static_cast<int>(graphics_.quality) + 1) % 4;
                        applyGraphicsPreset(static_cast<GraphicsQuality>(nextQ));
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 7) {
                        graphics_.floorReflection = (graphics_.floorReflection + 1) % 3;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 8) {
                        graphics_.bounceLighting = !graphics_.bounceLighting;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 9) {
                        graphics_.vsync = !graphics_.vsync;
                        applySyncSettings();
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 10) {
                        graphics_.fpsCapMode = (graphics_.fpsCapMode + 1) % 3;
                        applySyncSettings();
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 11) {
                        graphics_.showFps = !graphics_.showFps;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 12) {
                        graphics_.envLightFlicker = !graphics_.envLightFlicker;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 13) {
                        graphics_.dynamicCamInterference = !graphics_.dynamicCamInterference;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 14) {
                        graphics_.reactiveAnimIdle = !graphics_.reactiveAnimIdle;
                        saveGraphicsSettings();
                    }
                    audio_.playMenuClick();
                }
            } else if (screen_ == Screen::Tutorial) {
                if (kp->code == sf::Keyboard::Key::Escape) {
                    menuStaticFlash_ = 0.14f;
                    audio_.playMenuClick();
                    audio_.resetMenuHoverTracking();
                    screen_ = Screen::MainMenu;
                } else if (kp->code == sf::Keyboard::Key::Left || kp->code == sf::Keyboard::Key::A) {
                    if (tutorialPage_ > 0) { --tutorialPage_; audio_.playMenuClick(); }
                } else if (kp->code == sf::Keyboard::Key::Right || kp->code == sf::Keyboard::Key::D) {
                    if (tutorialPage_ < 2) { ++tutorialPage_; audio_.playMenuClick(); }
                }
            } else if (screen_ == Screen::Playing) {
                // Dev Skip Shortcut: hold [SHIFT] and type "tree" -> jump straight to 6:00 AM
                bool shiftHeld = sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LShift) ||
                                 sf::Keyboard::isKeyPressed(sf::Keyboard::Key::RShift);
                if (shiftHeld && kp->code >= sf::Keyboard::Key::A && kp->code <= sf::Keyboard::Key::Z) {
                    char ch = static_cast<char>('a' + (static_cast<int>(kp->code) - static_cast<int>(sf::Keyboard::Key::A)));
                    devSkipBuf_.push_back(ch);
                    if (devSkipBuf_.size() > 8) devSkipBuf_.erase(0, devSkipBuf_.size() - 8);
                    if (devSkipBuf_.size() >= 4 &&
                        devSkipBuf_.compare(devSkipBuf_.size() - 4, 4, "tree") == 0) {
                        devSkipBuf_.clear();
                        triggerDevSkipTo6AM();
                        continue;
                    }
                    // Prevent accidental Door/Interact while typing "tree" with Shift held
                    if (kp->code == sf::Keyboard::Key::E &&
                        (devSkipBuf_.size() >= 3 && devSkipBuf_.compare(devSkipBuf_.size() - 3, 3, "tre") == 0)) {
                        continue;
                    }
                } else if (!shiftHeld) {
                    devSkipBuf_.clear();
                }

                if (kp->code == sf::Keyboard::Key::Escape) {
                    screen_ = Screen::Paused;
                    audio_.setPaused(true);
                    setMouseLocked(false);
                } else if (kp->code == sf::Keyboard::Key::L || kp->code == sf::Keyboard::Key::Tab) {
                    if (!cameras_.isOpen()) {
                        setMouseLocked(!mouseLocked_);
                    }
                } else if (kp->code == sf::Keyboard::Key::F) {
                    performFlashlightToggle();
                } else if (kp->code == sf::Keyboard::Key::Space) {
                    performCameraToggle();
                } else if (kp->code == sf::Keyboard::Key::X) {
                    if (!powerOutage_ && cameras_.isOpen() && cameras_.getCurrentCam() == CamId::CAM_5) {
                        triggerShock();
                    }
                } else if (kp->code == sf::Keyboard::Key::V) {
                    if (!powerOutage_ && cameras_.isOpen() && cameras_.getCurrentCam() == CamId::CAM_6) {
                        if (animatronics_.triggerReverseMusicBox(audio_)) {
                            audio_.play("cam_switch", AudioBus::SFX, 65.f, 0.78f);
                        }
                    }
                } else if (kp->code == sf::Keyboard::Key::E) {
                    performInteractAction();
                } else if (cameras_.isOpen()) {
                    int idx = -1;
                    if (kp->code >= sf::Keyboard::Key::Num1 && kp->code <= sf::Keyboard::Key::Num9) {
                        idx = static_cast<int>(kp->code) - static_cast<int>(sf::Keyboard::Key::Num1);
                    } else if (kp->code == sf::Keyboard::Key::Num0) {
                        idx = 9;
                    }
                    if (idx >= 0 && idx < static_cast<int>(CamId::Count)) {
                        CamId prevCam = cameras_.getCurrentCam();
                        bool wasCamLight = cameras_.isFlashlightOn();
                        cameras_.selectCamera(static_cast<CamId>(idx));
                        if (wasCamLight && !cameras_.isFlashlightOn()) {
                            audio_.playFlashlightToggle(false, 75.f);
                        }
                        if (cameras_.getCurrentCam() != prevCam) {
                            audio_.playCamSwitch();
                        }
                    }
                }
            } else if (screen_ == Screen::Paused) {
                if (kp->code == sf::Keyboard::Key::Escape) {
                    screen_ = Screen::Playing;
                    audio_.setPaused(false);
                    setMouseLocked(!cameras_.isOpen());
                } else if (kp->code == sf::Keyboard::Key::S) {
                    settingsFromPause_ = true;
                    screen_ = Screen::Settings;
                } else if (kp->code == sf::Keyboard::Key::Q) {
                    settingsFromPause_ = false;
                    returnToMainMenu();
                }
            } else if (screen_ == Screen::GameOver) {
                if (!gameOverVoiceActive_) {
                    if (kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::R) {
                        beginNightWithIntro(currentNight_, isCustomNight_);
                    } else if (kp->code == sf::Keyboard::Key::Escape) {
                        returnToMainMenu();
                    }
                }
            } else if (screen_ == Screen::NightCompleted) {
                if (kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::Space) {
                    beginNightWithIntro(currentNight_ + 1, false);
                } else if (kp->code == sf::Keyboard::Key::Escape) {
                    returnToMainMenu();
                }
            } else if (screen_ == Screen::Chapter1Ending) {
                if (kp->code == sf::Keyboard::Key::Escape) {
                    if (endingPhase_ == 5 && endingFreddyCaptureT_ >= 4.25f) {
                        audio_.stopJumpscare();
                        audio_.playMenuClick();
                        returnToMainMenu();
                    } else if (endingPhase_ < 4 && !(endingPhase_ == 3 && endingFredbearTriggered_)) {
                        endingPhase_ = 4;
                        endingPhaseTimer_ = 0.f;
                        endingFadeAlpha_ = 1.f;
                        endingCompleteTriggered_ = true;
                        ventState_ = VentState::OutsideVent;
                        audio_.stopLoopingEntitySounds();
                        audio_.stopVentCrawlAudio();
                        audio_.stopForestAmbience();
                        audio_.stopFredbearLaugh();
                        audio_.updatePlayerFootsteps(false, false, false, false);
                        audio_.updateHeartbeat(0.f, false, false);
                        audio_.updateTenseBreathing(0.f, false, 0.016f, false);
                        setMouseLocked(false);
                    } else if (endingPhase_ == 4) {
                        audio_.playMenuClick();
                        returnToMainMenu();
                    }
                } else if (kp->code == sf::Keyboard::Key::F && (endingPhase_ == 2 || endingPhase_ == 3) && !endingFredbearTriggered_) {
                    endingFlashlightOn_ = !endingFlashlightOn_;
                    audio_.playFlashlightToggle(endingFlashlightOn_, 85.f);
                } else if ((kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::Space) &&
                           endingPhase_ == 5 && endingFreddyCaptureT_ >= 4.25f) {
                    audio_.stopJumpscare();
                    audio_.stopLoopingEntitySounds();
                    audio_.playMenuClick();
                    endingPhase_ = 1;
                    endingPhaseTimer_ = 0.f;
                    endingFreddyCaptureT_ = 0.f;
                    endingProgress_ = 0.f;
                    endingChaserDist_ = 6.6f;
                    endingYaw_ = 0.f;
                    endingPitch_ = 0.f;
                    endingFadeAlpha_ = 0.f;
                    setMouseLocked(!Platform::isTouchControlsEnabled());
                } else if ((kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::Space) &&
                           endingPhase_ == 4 && endingPhaseTimer_ > 0.6f) {
                    audio_.playMenuClick();
                    returnToMainMenu();
                }
            } else if (screen_ == Screen::FinalVictory) {
                if (kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::Escape) {
                    returnToMainMenu();
                }
            }
        }

        if (const auto* mb = event->getIf<sf::Event::MouseButtonPressed>()) {
            if (mb->button == sf::Mouse::Button::Left) {
                sf::Vector2f uiPos = mapInputToUi(mb->position);
                handleUiPrimaryPress(uiPos, false);
            }
        }

        if (const auto* mr = event->getIf<sf::Event::MouseButtonReleased>()) {
            if (mr->button == sf::Mouse::Button::Left) {
                handleUiPrimaryRelease();
            }
        }

        if (const auto* mm = event->getIf<sf::Event::MouseMoved>()) {
            sf::Vector2f uiPos = mapInputToUi(mm->position);
            handleUiPointerMove(uiPos, false);
        }

        // Full Multi-Touch Event Pipeline (iPhone & iPad simultaneous thumbstick + camera look + actions)
        if (const auto* tb = event->getIf<sf::Event::TouchBegan>()) {
            sf::Vector2f uiPos = mapInputToUi(tb->position);
            int fid = static_cast<int>(tb->finger);
            if (screen_ == Screen::Playing) {
                if (cameras_.isOpen()) {
                    if (!powerOutage_ && cameras_.getCurrentCam() == CamId::CAM_6 && cameras_.isWindButtonHit(uiPos)) {
                        touchWindFinger_ = fid;
                        Platform::triggerHaptic(HapticKind::Light);
                    } else {
                        handleUiPrimaryPress(uiPos, true);
                    }
                } else {
                    if (touchPauseRect_.contains(uiPos)) {
                        screen_ = Screen::Paused;
                        audio_.setPaused(true);
                        resetTouchState();
                        Platform::triggerHaptic(HapticKind::Light);
                    } else if (touchFlashRect_.contains(uiPos)) {
                        performFlashlightToggle();
                    } else if (touchCamRect_.contains(uiPos)) {
                        performCameraToggle();
                    } else if (touchInteractRect_.contains(uiPos)) {
                        performInteractAction();
                    } else if (touchCrouchRect_.contains(uiPos)) {
                        touchCrouchToggled_ = !touchCrouchToggled_;
                        if (touchCrouchToggled_) touchRunToggled_ = false;
                        Platform::triggerHaptic(HapticKind::Light);
                    } else if (touchRunRect_.contains(uiPos)) {
                        touchRunToggled_ = !touchRunToggled_;
                        if (touchRunToggled_) touchCrouchToggled_ = false;
                        Platform::triggerHaptic(HapticKind::Light);
                    } else if (uiPos.x < 560.f && touchMoveFinger_ < 0) {
                        touchMoveFinger_ = fid;
                        // Floating virtual thumbstick clamped smoothly inside left edge-to-edge safe region
                        SafeAreaInsets sa = Platform::getSafeAreaInsets();
                        const float fullW = std::max(1.f, uiRight_ - uiLeft_);
                        const float fullH = std::max(1.f, uiBottom_ - uiTop_);
                        float minX = uiLeft_ + std::max(108.f, sa.left * fullW + 92.f);
                        float maxY = uiBottom_ - std::max(100.f, sa.bottom * fullH + 96.f);
                        touchStickOrigin_ = {std::clamp(uiPos.x, minX, 420.f), std::clamp(uiPos.y, uiTop_ + 240.f, maxY)};
                        touchStickVec_ = {0.f, 0.f};
                    } else if (uiPos.x >= 560.f && touchLookFinger_ < 0) {
                        touchLookFinger_ = fid;
                        touchLookLast_ = uiPos; // Zero camera snap on touch down
                    }
                }
            } else if (screen_ == Screen::Chapter1Ending) {
                // Full Multi-Touch Controls for Chapter 1 Ending (Run/Crawl + 360 Swipe-Look + Flashlight + Skip)
                if (endingPhase_ < 4 && endingSkipBtnRect_.contains(uiPos)) {
                    audio_.stopVentCrawlAudio();
                    audio_.stopForestAmbience();
                    audio_.stopFredbearLaugh();
                    audio_.stopLoopingEntitySounds();
                    audio_.stopJumpscare();
                    audio_.playMenuClick();
                    Platform::triggerHaptic(HapticKind::Light);
                    resetTouchState();
                    endingPhase_ = 4;
                    endingPhaseTimer_ = 0.f;
                    endingFadeAlpha_ = 0.f;
                    endingCompleteTriggered_ = true;
                } else if ((endingPhase_ == 2 || (endingPhase_ == 3 && !endingFredbearTriggered_)) &&
                           endingFlashBtnRect_.contains(uiPos)) {
                    endingFlashlightOn_ = !endingFlashlightOn_;
                    audio_.playFlashlightToggle(endingFlashlightOn_, 78.f);
                    Platform::triggerHaptic(HapticKind::Light);
                } else if (endingPhase_ == 5 && endingFreddyCaptureT_ >= 4.25f) {
                    if (endingMenuBtnRect_.contains(uiPos)) {
                        audio_.stopJumpscare();
                        audio_.stopLoopingEntitySounds();
                        audio_.playMenuClick();
                        Platform::triggerHaptic(HapticKind::Light);
                        returnToMainMenu();
                    } else {
                        handleUiPrimaryPress(uiPos, true);
                    }
                } else if (endingPhase_ == 4) {
                    handleUiPrimaryPress(uiPos, true);
                } else if (endingPhase_ >= 1 && endingPhase_ <= 3 && !(endingPhase_ == 3 && endingFredbearTriggered_)) {
                    if (uiPos.x < 640.f && endingMoveFinger_ < 0) {
                        endingMoveFinger_ = fid;
                        endingTouchForward_ = true;
                    } else if (uiPos.x >= 640.f && endingLookFinger_ < 0) {
                        endingLookFinger_ = fid;
                        endingLookLast_ = uiPos;
                    }
                }
            } else {
                handleUiPrimaryPress(uiPos, true);
            }
        }

        if (const auto* tm = event->getIf<sf::Event::TouchMoved>()) {
            sf::Vector2f uiPos = mapInputToUi(tm->position);
            int fid = static_cast<int>(tm->finger);
            if (screen_ == Screen::Playing && !cameras_.isOpen()) {
                if (fid == touchMoveFinger_) {
                    constexpr float kStickMaxR = 76.f;
                    float dx = uiPos.x - touchStickOrigin_.x;
                    float dy = uiPos.y - touchStickOrigin_.y;
                    float dist = std::hypot(dx, dy);
                    if (dist > kStickMaxR) {
                        dx = (dx / dist) * kStickMaxR;
                        dy = (dy / dist) * kStickMaxR;
                    }
                    float normX = dx / kStickMaxR;
                    float normY = dy / kStickMaxR;
                    if (std::hypot(normX, normY) < 0.14f) {
                        touchStickVec_ = {0.f, 0.f};
                    } else {
                        touchStickVec_ = {normX, normY};
                    }
                } else if (fid == touchLookFinger_) {
                    float dx = uiPos.x - touchLookLast_.x;
                    float dy = uiPos.y - touchLookLast_.y;
                    touchLookLast_ = uiPos;
                    // Smooth touch-drag look with mild acceleration curve for quick 180-deg checks
                    float speedMag = std::hypot(dx, dy);
                    float accel = 1.0f + std::clamp(speedMag / 55.f, 0.f, 0.55f);
                    float dyaw = dx * touchSens_ * accel;
                    float dpitch = -dy * touchSens_ * 0.85f * accel;
                    playerYaw_ += dyaw;
                    playerPitch_ = std::clamp(playerPitch_ + dpitch, -78.f, 78.f);
                    flashlightSwayYaw_   = std::clamp(flashlightSwayYaw_   - dyaw   * 0.18f, -5.5f, 5.5f);
                    flashlightSwayPitch_ = std::clamp(flashlightSwayPitch_ - dpitch * 0.18f, -4.5f, 4.5f);
                }
            } else if (screen_ == Screen::Chapter1Ending) {
                if (fid == endingLookFinger_ && !(endingPhase_ == 3 && endingFredbearTriggered_)) {
                    float dx = uiPos.x - endingLookLast_.x;
                    float dy = uiPos.y - endingLookLast_.y;
                    endingLookLast_ = uiPos;
                    endingYaw_ += dx * touchSens_ * 1.15f;
                    if (endingPhase_ == 2) {
                        endingYaw_   = std::clamp(endingYaw_, -165.f, 165.f);
                        endingPitch_ = std::clamp(endingPitch_ - dy * touchSens_ * 0.65f, -24.f, 24.f);
                    } else {
                        endingPitch_ = std::clamp(endingPitch_ - dy * touchSens_ * 0.85f, -52.f, 52.f);
                    }
                }
            } else {
                handleUiPointerMove(uiPos, true);
            }
        }

        if (const auto* te = event->getIf<sf::Event::TouchEnded>()) {
            int fid = static_cast<int>(te->finger);
            bool consumedGameplayFinger = false;
            if (fid == touchMoveFinger_) {
                touchMoveFinger_ = -1;
                touchStickVec_ = {0.f, 0.f};
                updateSafeAreaTouchLayout();
                consumedGameplayFinger = true;
            }
            if (fid == touchLookFinger_) {
                touchLookFinger_ = -1;
                consumedGameplayFinger = true;
            }
            if (fid == touchWindFinger_) {
                touchWindFinger_ = -1;
                consumedGameplayFinger = true;
            }
            if (fid == endingMoveFinger_) {
                endingMoveFinger_ = -1;
                endingTouchForward_ = false;
                consumedGameplayFinger = true;
            }
            if (fid == endingLookFinger_) {
                endingLookFinger_ = -1;
                consumedGameplayFinger = true;
            }
            if (!consumedGameplayFinger) {
                handleUiPrimaryRelease();
            }
        }
    }
}

void Game::update(float dt) {
    if (screen_ == Screen::Paused) {
        return;
    }

    elapsed_ += dt;
    audio_.update(dt);
    flashlightCooldown_ = std::max(0.f, flashlightCooldown_ - dt);
    flashlightMalfunctionTimer_ = std::max(0.f, flashlightMalfunctionTimer_ - dt);

    if (menuStaticFlash_ > 0.f) {
        menuStaticFlash_ = std::max(0.f, menuStaticFlash_ - dt);
    }
    if (lockedFlashTimer_ > 0.f) {
        lockedFlashTimer_ = std::max(0.f, lockedFlashTimer_ - dt);
    }

    if (screen_ == Screen::Splash) {
        splashTimer_ -= dt;
        if (splashTimer_ <= 0.f) {
            splashTimer_ = 0.f;
            menuStaticFlash_ = 0.14f;
            screen_ = Screen::MainMenu;
            audio_.startMenuMusic();
        }
        return;
    }

    if (screen_ == Screen::MainMenu || screen_ == Screen::Chapters || screen_ == Screen::PreNightIntro ||
        (screen_ == Screen::Settings && !settingsFromPause_) || screen_ == Screen::Tutorial ||
        screen_ == Screen::CustomNight || screen_ == Screen::Extras) {
        audio_.ensureMenuMusicPlaying();
    }

    if (screen_ == Screen::Chapters) {
        if (chapterLockFlashTimer_ > 0.f) {
            chapterLockFlashTimer_ = std::max(0.f, chapterLockFlashTimer_ - dt);
        }
        return;
    }

    if (screen_ == Screen::Extras) {
        if (!extrasDragging_) {
            extrasYawDeg_ += dt * 16.f;
            if (extrasYawDeg_ > 360.f) extrasYawDeg_ -= 360.f;
        }
        return;
    }

    if (screen_ == Screen::MainMenu) {
        // Animate haunting corridor flicker, lurking animatronic swap, blinking pinprick eyes & button slide
        for (size_t i = 0; i < menuHoverAnim_.size(); ++i) {
            float target = (static_cast<int>(i) == menuIdx_) ? 1.f : 0.f;
            menuHoverAnim_[i] += (target - menuHoverAnim_[i]) * std::min(1.f, dt * 12.f);
        }
        // Realistic 3-channel unstable pizzeria electrical flicker (never all dark at once, never mechanical)
        auto updateBulb = [&](MenuLightChannel& b, float steadyMin, float steadyMax, float minLvl, bool allowSpark) {
            b.timer -= dt;
            if (b.phase == 0) { // Steady ON with tiny aging-ballast hum
                float target = 0.94f + 0.04f * std::sin(elapsed_ * 17.f + steadyMin * 3.f);
                b.level += (target - b.level) * std::min(1.f, dt * 8.f);
                if (b.timer <= 0.f) {
                    b.phase = 1; // Stutter / failing ballast
                    b.burstLeft = 2 + (std::rand() % 3);
                    b.timer = 0.055f + static_cast<float>(std::rand() % 65) * 0.001f;
                }
            } else if (b.phase == 1) { // Stutter dips
                if (b.timer <= 0.f) {
                    --b.burstLeft;
                    b.level = (b.burstLeft % 2 == 0)
                        ? (minLvl + 0.14f + static_cast<float>(std::rand() % 18) * 0.01f)
                        : (0.82f + static_cast<float>(std::rand() % 14) * 0.01f);
                    if (b.burstLeft <= 0) {
                        // 55% chance to drop briefly dark, 45% recover straight to steady
                        if ((std::rand() % 100) < 55) {
                            b.phase = 2;
                            b.level = minLvl;
                            b.timer = 0.18f + static_cast<float>(std::rand() % 38) * 0.01f;
                        } else {
                            b.phase = 0;
                            b.timer = steadyMin + static_cast<float>(std::rand() % static_cast<int>((steadyMax - steadyMin) * 100.f)) * 0.01f;
                        }
                    } else {
                        b.timer = 0.045f + static_cast<float>(std::rand() % 60) * 0.001f;
                    }
                }
            } else if (b.phase == 2) { // Brief blackout
                b.level += (minLvl - b.level) * std::min(1.f, dt * 18.f);
                if (b.timer <= 0.f) {
                    b.phase = 3; // Rapid snap-back flicker before stabilizing
                    b.burstLeft = 2 + (std::rand() % 2);
                    b.timer = 0.04f;
                    if (allowSpark && (std::rand() % 100) < 55) {
                        audio_.playMenuLightSpark(0.65f);
                    }
                }
            } else { // Snap-back
                if (b.timer <= 0.f) {
                    --b.burstLeft;
                    b.level = (b.burstLeft % 2 == 0) ? 1.0f : (minLvl + 0.24f);
                    if (b.burstLeft <= 0) {
                        b.phase = 0;
                        b.timer = steadyMin + static_cast<float>(std::rand() % static_cast<int>((steadyMax - steadyMin) * 100.f)) * 0.01f;
                    } else {
                        b.timer = 0.045f + static_cast<float>(std::rand() % 40) * 0.001f;
                    }
                }
            }
        };
        updateBulb(menuBulbs_[0], 2.8f, 7.6f, 0.08f, true);  // Overhead fluorescent tube
        updateBulb(menuBulbs_[1], 4.2f, 10.4f, 0.18f, false); // Crimson back-corridor rim
        updateBulb(menuBulbs_[2], 3.5f, 8.8f, 0.72f, false); // Ambient safety spill
        // Never allow both corridor bulbs to be completely dark simultaneously
        if (menuBulbs_[0].level < 0.22f && menuBulbs_[1].level < 0.28f) {
            menuBulbs_[1].level = 0.58f;
            menuBulbs_[1].phase = 0;
            menuBulbs_[1].timer = 2.4f;
        }
        menuLightFlicker_ = std::clamp(menuBulbs_[0].level * 0.65f + menuBulbs_[2].level * 0.35f, 0.26f, 1.0f);
        menuLurkerSwapTimer_ -= dt;
        if (menuLurkerSwapTimer_ <= 0.f) {
            menuLurkerIdx_ = (menuLurkerIdx_ + 1) % 4;
            menuLurkerSwapTimer_ = 9.f + static_cast<float>(std::rand() % 8);
            menuStaticFlash_ = 0.09f;
        }
        menuEyeTimer_ -= dt;
        if (!menuEyesVisible_) {
            menuEyeAlpha_ = std::max(0.f, menuEyeAlpha_ - dt * 1.4f);
            if (menuEyeTimer_ <= 0.f) {
                menuEyesVisible_ = true;
                menuEyeTimer_ = 2.2f + static_cast<float>(std::rand() % 22) * 0.1f;
            }
        } else {
            menuEyeAlpha_ = std::min(1.f, menuEyeAlpha_ + dt * 1.2f);
            if (menuEyeTimer_ <= 0.f) {
                menuEyesVisible_ = false;
                menuEyeTimer_ = 1.8f + static_cast<float>(std::rand() % 28) * 0.1f;
            }
        }
        if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::Delete)) {
            deleteHoldTimer_ += dt;
            if (deleteHoldTimer_ >= 1.2f) {
                highestUnlockedNight_ = 1;
                night5Completed_ = false;
                night6Completed_ = false;
                custom2020Completed_ = false;
                savedReserveBatteries_ = 0;
                reserveBatteries_ = 0;
                saveProgress();
                deleteHoldTimer_ = 0.f;
            }
        } else {
            deleteHoldTimer_ = 0.f;
        }
        return;
    }

    if (screen_ == Screen::CustomNight) {
        const int targetVals[4] = {customDiff_.freddy, customDiff_.bonnie, customDiff_.chica, customDiff_.foxy};
        float lerpA = std::min(1.f, dt * 6.5f);
        for (size_t i = 0; i < 4; ++i) {
            customSmoothLevels_[i] += (static_cast<float>(targetVals[i]) - customSmoothLevels_[i]) * lerpA;
        }
        return;
    }

    if (screen_ == Screen::NightIntro) {
        nightIntroTimer_ -= dt;
        if (nightIntroTimer_ <= 0.f) {
            startNight(pendingNight_, pendingCustom_);
        }
        return;
    }

    if (screen_ == Screen::Jumpscare) {
        audio_.updatePlayerFootsteps(false, false, false, false);
        jumpscareTimer_ -= dt;
        if (jumpscareTimer_ <= 0.f) {
            audio_.startJumpscareFadeOut(1.35f);
            screen_ = Screen::GameOver;
            setMouseLocked(false);
            std::uniform_real_distribution<float> voiceRoll(0.f, 1.f);
            if (voiceRoll(rng_) < 0.20f) {
                gameOverVoiceActive_ = audio_.playVoiceLine(killerIdx_);
            } else {
                gameOverVoiceActive_ = false;
            }
        }
        return;
    }

    if (screen_ == Screen::GameOver) {
        audio_.updatePlayerFootsteps(false, false, false, false);
        if (gameOverVoiceActive_ && !audio_.isVoiceLinePlaying()) {
            gameOverVoiceActive_ = false;
        }
        return;
    }

    if (screen_ == Screen::SixAMSequence) {
        victoryTimer_ += dt;
        // Night 5 Chapter 1 Plot Twist: 6:00 AM plays normally, then warps/distorts into System Malfunction!
        if (!isCustomNight_ && currentNight_ == 5) {
            if (victoryTimer_ >= 4.40f && victoryTimer_ - dt < 4.40f) {
                audio_.play("power_down", AudioBus::SFX, 95.f, 0.85f);
                audio_.play("light_buzz", AudioBus::SFX, 88.f, 0.72f);
            }
            if (victoryTimer_ >= 4.40f) {
                float p = std::clamp((victoryTimer_ - 4.40f) / 1.35f, 0.f, 1.f);
                audio_.distortWinChime(p, elapsed_);
            }
            if (victoryTimer_ >= 5.75f) {
                audio_.stopWinChime();
                startChapter1Ending();
                return;
            }
        } else if (victoryTimer_ >= kVictoryDuration) {
            audio_.stopWinChime();
            if (isCustomNight_ || currentNight_ >= 5) {
                screen_ = Screen::FinalVictory;
            } else {
                screen_ = Screen::NightCompleted;
            }
        }
        return;
    }

    if (screen_ == Screen::Chapter1Ending) {
        updateChapter1Ending(dt);
        return;
    }

    if (screen_ != Screen::Playing) {
        audio_.updatePlayerFootsteps(false, false, false, false);
        return;
    }

    for (auto& m : dust_) {
        m.x += m.vx * dt;
        m.y += m.vy * dt;
        m.z += m.vz * dt;
        if (m.y < 0.2f) m.y = 3.7f;
        if (m.y > 3.8f) m.y = 0.3f;
    }

    if (mouseLocked_ && !cameras_.isOpen() && window_.hasFocus()) {
        sf::Vector2i center(static_cast<int>(window_.getSize().x / 2), static_cast<int>(window_.getSize().y / 2));
        sf::Vector2i mpos = sf::Mouse::getPosition(window_);
        sf::Vector2i delta = mpos - center;
        if (delta.x != 0 || delta.y != 0) {
            float dyaw = static_cast<float>(delta.x) * mouseSens_;
            float dpitch = -static_cast<float>(delta.y) * mouseSens_;
            playerYaw_ += dyaw;
            playerPitch_ = std::clamp(playerPitch_ + dpitch, -78.f, 78.f);
            flashlightSwayYaw_   = std::clamp(flashlightSwayYaw_   - dyaw   * 0.22f, -5.5f, 5.5f);
            flashlightSwayPitch_ = std::clamp(flashlightSwayPitch_ - dpitch * 0.22f, -4.5f, 4.5f);
            sf::Mouse::setPosition(center, window_);
        }
    }

    // Unified 6-minute night clock (60s per AM: 12 AM -> 6 AM).
    // Strictly frozen during Pause AND during Power Outage (resumes from exact second on restoration; AI remains active!).
    if (!powerOutage_ && nightClockState_ != NightClockState::PowerOutage) {
        if (nightClockState_ == NightClockState::PowerRestored) {
            nightClockState_ = NightClockState::NormalGameplay;
        }
        nightElapsed_ += dt;
        currentHour_ = std::min(6, static_cast<int>(nightElapsed_ / kSecondsPerHour));
    }
    flashlightDropAnimTimer_ = std::max(0.f, flashlightDropAnimTimer_ - dt);
    batteryRestoreAnimTimer_ = std::max(0.f, batteryRestoreAnimTimer_ - dt);

    // Periodic 180s Flashlight Battery spawn (active gameplay only; never resets on camera toggle)
    flashlightSpawnTimer_ -= dt;
    if (flashlightSpawnTimer_ <= 0.f) {
        world_.spawnFlashlightBattery(rng_, playerPos_, playerYaw_);
        flashlightSpawnTimer_ = 180.f;
    }

    bool moving = false;
    bool playerCrouching = false;
    bool playerSprinting = false;
    windingMusicBox_ = false;

    if (shockPendingBlackout_ > 0.f) {
        shockPendingBlackout_ -= dt;
        if (shockPendingBlackout_ <= 0.f) {
            shockPendingBlackout_ = 0.f;
            cameras_.triggerBlackout(2.0f); // Exact 2.0-second real camera blackout after electric arc flash
            audio_.setCameraAmbienceActive(false);
            setMouseLocked(true);
        }
    }

    if (cameraShakeTimer_ > 0.f) {
        cameraShakeTimer_ = std::max(0.f, cameraShakeTimer_ - dt);
        if (cameraShakeTimer_ <= 0.f) cameraShakeAmp_ = 0.f;
    }

    if (!cameras_.isOpen()) {
        bool crouch = sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LControl) ||
                      sf::Keyboard::isKeyPressed(sf::Keyboard::Key::C) ||
                      (Platform::isTouchControlsEnabled() && touchCrouchToggled_);
        playerCrouching = crouch;
        float stickMag = std::hypot(touchStickVec_.x, touchStickVec_.y);
        bool touchAutoSprint = Platform::isTouchControlsEnabled() && (stickMag > 0.86f);
        bool touchBtnSprint  = Platform::isTouchControlsEnabled() && touchRunToggled_ && (stickMag > 0.14f);
        bool wantSprint = !crouch && (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LShift) || touchAutoSprint || touchBtnSprint);
        if (stamina_ <= 1.0f) {
            staminaExhausted_ = true;
        } else if (staminaExhausted_ && stamina_ >= 22.0f) {
            staminaExhausted_ = false;
        }
        bool sprint = wantSprint && !staminaExhausted_ && stamina_ > 1.0f;
        playerSprinting = sprint;
        // NOTE: eyeHeight_ is strictly synchronized with Hu Tao's full-body crouchProgress_ inside updatePlayerAnimation()!

        float rad = playerYaw_ * (kPi / 180.f);
        float fx = std::sin(rad), fz = -std::cos(rad);
        float rx = std::cos(rad), rz = std::sin(rad);

        float mx = 0.f, mz = 0.f;
        float strafeInput = 0.f;
        if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::W)) { mx += fx; mz += fz; }
        if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::S)) { mx -= fx; mz -= fz; }
        if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::D)) { mx += rx; mz += rz; strafeInput += 1.f; }
        if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::A)) { mx -= rx; mz -= rz; strafeInput -= 1.f; }

        if (stickMag > 0.14f) {
            float forwardIn = -touchStickVec_.y;
            float rightIn   =  touchStickVec_.x;
            mx += fx * forwardIn + rx * rightIn;
            mz += fz * forwardIn + rz * rightIn;
            strafeInput += rightIn;
        }

        float mlen = std::hypot(mx, mz);
        if (mlen > 0.01f) {
            moving = true;
            float scaleSpeed = (stickMag > 0.14f && mlen < 1.0f) ? std::clamp(stickMag, 0.35f, 1.0f) : 1.0f;
            mx /= mlen;
            mz /= mlen;
            float speed = (crouch ? 2.05f : (sprint ? 5.45f : 3.45f)) * scaleSpeed;
            playerPos_.x += mx * speed * dt;
            playerPos_.y += mz * speed * dt;
            world_.resolveCollision(playerPos_.x, playerPos_.y, kPlayerColliderRadius, true);
            headBob_ += dt * (crouch ? 6.2f : (sprint ? 12.2f : 8.4f));
        }

        float targetBlend = moving ? 1.0f : 0.0f;
        walkBlend_ += (targetBlend - walkBlend_) * std::min(1.f, dt * 9.0f);
        float targetSprintBlend = (sprint && moving) ? 1.0f : 0.0f;
        sprintBlend_ += (targetSprintBlend - sprintBlend_) * std::min(1.f, dt * 8.0f);
        float targetRoll = moving ? (strafeInput * (crouch ? 0.65f : 1.25f)) : 0.f;
        cameraRoll_ += (targetRoll - cameraRoll_) * std::min(1.f, dt * 8.5f);
        float targetFov = (sprint && moving) ? (graphics_.baseFov + 3.5f) : (crouch ? (graphics_.baseFov - 1.5f) : graphics_.baseFov);
        currentFov_ += (targetFov - currentFov_) * std::min(1.f, dt * 7.5f);

        if (sprint && moving) {
            stamina_ = std::max(0.f, stamina_ - 20.f * dt);
        } else {
            stamina_ = std::min(100.f, stamina_ + 15.f * dt);
        }
    } else {
        walkBlend_ = 0.f;
        sprintBlend_ += (0.f - sprintBlend_) * std::min(1.f, dt * 10.f);
        cameraRoll_ += (0.f - cameraRoll_) * std::min(1.f, dt * 10.f);
        currentFov_ += (graphics_.baseFov - currentFov_) * std::min(1.f, dt * 10.f);
        if (!powerOutage_ && cameras_.getCurrentCam() == CamId::CAM_6) {
            sf::Vector2f uiPos = mapInputToUi(sf::Mouse::getPosition(window_));
            bool mouseWind = sf::Mouse::isButtonPressed(sf::Mouse::Button::Left) && cameras_.isWindButtonHit(uiPos);
            bool keyWind = sf::Keyboard::isKeyPressed(sf::Keyboard::Key::R);
            bool touchWind = (touchWindFinger_ >= 0);
            if (mouseWind || keyWind || touchWind) {
                windingMusicBox_ = true;
                musicBox_ = std::min(100.f, musicBox_ + 36.f * dt);
            }
        }
    }

    audio_.updatePlayerFootsteps(!cameras_.isOpen(), moving && !cameras_.isOpen(), playerSprinting, playerCrouching);
    updatePlayerAnimation(dt, moving && !cameras_.isOpen(), playerSprinting, playerCrouching);
    audio_.setListener({playerPos_.x, eyeHeight_, playerPos_.y}, playerYaw_);

    interactPrompt_.clear();
    const std::string usePrefix = Platform::isTouchControlsEnabled() ? "TAP USE: " : "[E] ";
    if (!cameras_.isOpen()) {
        for (const auto& fb : world_.getFlashlightBatteries()) {
            if (!fb.collected && std::hypot(playerPos_.x - fb.x, playerPos_.y - fb.z) < 2.5f) {
                interactPrompt_ = usePrefix + "PICK UP FLASHLIGHT BATTERY (" + fb.roomName + ")";
                break;
            }
        }
    }
    if (interactPrompt_.empty() && powerOutage_) {
        for (const auto& b : world_.getBatteries()) {
            if (!b.collected && heldBatteries_ < 3 &&
                std::hypot(playerPos_.x - b.x, playerPos_.y - b.z) < 2.6f) {
                interactPrompt_ = usePrefix + "PICK UP FUSE (" + b.roomName + ")";
                break;
            }
        }
        if (interactPrompt_.empty() && installedBatteries_ < 3) {
            sf::Vector2f fb = world_.getFuseBoxPos();
            if (std::hypot(playerPos_.x - fb.x, playerPos_.y - fb.y) < 2.9f) {
                if (heldBatteries_ >= 3) {
                    interactPrompt_ = usePrefix + "INSTALL ALL 3 FUSES & RESTORE POWER";
                } else {
                    interactPrompt_ = "NEED ALL 3 FUSES TO RESTORE POWER (" + std::to_string(heldBatteries_) + "/3)";
                }
            }
        }
    } else if (!powerOutage_ && !cameras_.isOpen()) {
        const bool insideOffice = (playerPos_.x > 12.15f && playerPos_.x < 17.85f &&
                                   playerPos_.y > 25.05f && playerPos_.y < 31.45f);
        if (insideOffice) {
            const float yawRad = playerYaw_ * (kPi / 180.f);
            const float fwdX = std::sin(yawRad);
            const float fwdZ = -std::cos(yawRad);
            const auto& doors = world_.getDoors();
            float bestScore = 1.95f;
            int bestIdx = -1;
            for (size_t i = 0; i < doors.size(); ++i) {
                sf::Vector3f ppos = world_.getDoorPanelPos(i);
                float dx = ppos.x - playerPos_.x;
                float dz = ppos.z - playerPos_.y;
                float dist = std::hypot(dx, dz);
                if (dist > 1.95f) continue;
                float dot = (dist > 0.05f) ? ((dx * fwdX + dz * fwdZ) / dist) : 1.f;
                if (dot < 0.35f && dist > 1.15f) continue;
                float score = dist - dot * 0.35f;
                if (score < bestScore) {
                    bestScore = score;
                    bestIdx = static_cast<int>(i);
                }
            }
            if (bestIdx >= 0) {
                const auto& d = doors[static_cast<size_t>(bestIdx)];
                if (d.state == DoorState::Closing) {
                    interactPrompt_ = d.sideName + " CLOSING...";
                } else if (d.state == DoorState::Opening) {
                    interactPrompt_ = d.sideName + " OPENING...";
                } else {
                    interactPrompt_ = usePrefix + (d.state == DoorState::Closed ? "OPEN " : "CLOSE ") + d.sideName;
                }
            }
        }
    }

    if (!powerOutage_) {
        float drain = 0.05f;
        if (cameras_.isOpen()) {
            drain += 0.26f;
            if (cameras_.isFlashlightOn()) drain += 0.58f;
        }
        for (auto& d : world_.getDoors()) {
            if (d.closed) drain += 0.62f;
        }
        battery_ = std::max(0.f, battery_ - drain * dt);
        if (battery_ <= 0.f) {
            triggerPowerOutage();
        } else if (randomOutageScheduled_ && !randomOutageTriggered_ &&
                   nightElapsed_ >= randomOutageTriggerTime_) {
            randomOutageTriggered_ = true;
            triggerPowerOutage();
        }
    }

    world_.update(dt, static_cast<int>(animatronics_.getFoxyStage()), audio_.isDoorSoundPlaying(0), audio_.isDoorSoundPlaying(1));
    cameras_.update(dt);

    // Music Box audio is audible ONLY when security cameras are open AND CAM 6 is selected
    bool musicBoxAudible = !powerOutage_ && cameras_.isOpen() &&
                           (cameras_.getCurrentCam() == CamId::CAM_6) &&
                           (musicBox_ > 0.f);
    audio_.setMusicBoxActive(musicBoxAudible);

    // Drain Flashlight battery ONLY when Flashlight is ON during active gameplay (outside cameras)
    if (flashlightOn_ && !cameras_.isOpen()) {
        flashlightBattery_ = std::max(0.f, flashlightBattery_ - kFlashlightDrainPerSec * dt);
        int curBars = (flashlightBattery_ <= 0.1f) ? 0 : std::clamp(static_cast<int>(std::ceil(flashlightBattery_ / 25.f)), 1, 4);
        if (curBars < flashlightPrevBars_) {
            flashlightDropBarIdx_ = curBars;
            flashlightDropAnimTimer_ = 0.65f;
        }
        flashlightPrevBars_ = curBars;
        if (flashlightBattery_ <= 0.f) {
            flashlightBattery_ = 0.f;
            flashlightOn_ = false;
            audio_.playFlashlightToggle(false, 80.f);
        }
    }

    // Battery Reserve Inventory auto-use: when below full (<4 bars) and reserve > 0, wait 1.5s then flash white & restore 1 bar
    {
        int curBarsNow = (flashlightBattery_ <= 0.1f) ? 0
                       : std::clamp(static_cast<int>(std::ceil(flashlightBattery_ / 25.f)), 1, 4);
        if (reserveBatteries_ > 0 && curBarsNow < 4 && !batteryAutoPending_ && batteryRestoreAnimTimer_ <= 0.f) {
            batteryAutoPending_ = true;
            batteryAutoDelayTimer_ = kBatteryAutoUseDelay;
        }
        if (batteryAutoPending_) {
            batteryAutoDelayTimer_ -= dt;
            if (batteryAutoDelayTimer_ <= 0.f) {
                batteryAutoPending_ = false;
                if (reserveBatteries_ > 0 && flashlightBattery_ < 100.f) {
                    int oldBars = (flashlightBattery_ <= 0.1f) ? 0
                                : std::clamp(static_cast<int>(std::ceil(flashlightBattery_ / 25.f)), 1, 4);
                    --reserveBatteries_;
                    flashlightBattery_ = std::min(100.f, flashlightBattery_ + 25.0f);
                    int newBars = std::clamp(static_cast<int>(std::ceil(flashlightBattery_ / 25.f)), 1, 4);
                    flashlightPrevBars_ = newBars;
                    batteryRestoreBarIdx_ = std::clamp(oldBars, 0, 3);
                    batteryRestoreAnimTimer_ = 0.65f;
                    audio_.play("cam_switch", AudioBus::SFX, 70.f, 1.55f);
                }
            }
        }
    }

    bool effectiveFlashlight = false;
    if (flashlightOn_ && flashlightBattery_ > 0.f && !cameras_.isOpen()) {
        effectiveFlashlight = true;
        if (flashlightMalfunctionTimer_ > 0.f) {
            effectiveFlashlight = (std::sin(elapsed_ * 55.f) + std::cos(elapsed_ * 83.f)) > 0.05f;
        }
    }

    // Smooth flashlight beam intensity & hand sway spring-return
    {
        float swayDecay = std::min(1.f, dt * 11.5f);
        flashlightSwayYaw_   += (0.f - flashlightSwayYaw_)   * swayDecay;
        flashlightSwayPitch_ += (0.f - flashlightSwayPitch_) * swayDecay;

        float targetIntensity = (flashlightOn_ && flashlightBattery_ > 0.f && !cameras_.isOpen()) ? 1.0f : 0.0f;
        if (targetIntensity > 0.f) {
            if (flashlightMalfunctionTimer_ > 0.f) {
                float w = 0.5f + 0.5f * std::sin(elapsed_ * 42.f) * std::cos(elapsed_ * 27.f);
                targetIntensity = 0.22f + 0.78f * w;
            } else if (animatronics_.isFlashlightFlickering()) {
                float w = 0.5f + 0.5f * std::sin(elapsed_ * 34.f + std::cos(elapsed_ * 19.f));
                targetIntensity = 0.28f + 0.72f * w;
            } else if (animatronics_.isOfficeLightFlickering()) {
                float w = 0.5f + 0.5f * std::sin(elapsed_ * 38.f) * std::cos(elapsed_ * 23.f);
                targetIntensity = 0.35f + 0.65f * w;
            }
        }
        float rampRate = (targetIntensity > flashlightIntensity_) ? 16.0f : 12.5f;
        flashlightIntensity_ += (targetIntensity - flashlightIntensity_) * std::min(1.f, dt * rampRate);
        if (flashlightIntensity_ < 0.004f && targetIntensity == 0.f) flashlightIntensity_ = 0.f;
    }

    const sf::Vector3f activeCamPos = cameras_.isOpen() ? cameras_.getCurrentNode().pos
                                                        : sf::Vector3f{playerPos_.x, eyeHeight_, playerPos_.y};
    AIUpdateEvents ev = animatronics_.update(
        dt,
        currentNight_,
        currentHour_,
        world_,
        playerPos_,
        playerYaw_,
        playerPitch_,
        eyeHeight_,
        effectiveFlashlight,
        playerCrouching,
        musicBox_,
        cameras_.isOpen(),
        static_cast<int>(cameras_.getCurrentCam()),
        activeCamPos,
        graphics_.reactiveAnimIdle,
        audio_,
        rng_
    );

    // Environmental Light Flicker (distance & danger driven per room, capped smoothly, zero conflict with Flashlight)
    {
        static const std::array<sf::Vector2f, 4> kLightZones = {{
            {15.0f, 27.6f}, // 0: Security Office
            {16.0f,  9.8f}, // 1: Dining Area
            {10.3f, 23.5f}, // 2: West Hallway
            {19.7f, 23.5f}  // 3: East Hallway
        }};
        static const std::array<float, 4> kZoneRanges = {{8.2f, 8.6f, 7.4f, 7.4f}};
        for (size_t z = 0; z < 4; ++z) {
            float targetLvl = 0.f;
            if (graphics_.envLightFlicker && !powerOutage_) {
                auto prox = animatronics_.evaluateProximityThreat(kLightZones[z], kZoneRanges[z], false);
                targetLvl = prox.intensity;
            }
            float rate = (targetLvl > envFlickerLevel_[z]) ? 3.2f : 1.8f;
            envFlickerLevel_[z] += (targetLvl - envFlickerLevel_[z]) * std::min(1.f, dt * rate);
            if (envFlickerLevel_[z] < 0.005f && targetLvl <= 0.005f) envFlickerLevel_[z] = 0.f;
        }
    }

    const auto& dir = animatronics_.getDirector();
    const bool freddyUrgent = (animatronics_.getFreddyState() == FreddyState::RightDoorWarning ||
                               animatronics_.getFreddyState() == FreddyState::RightDoorFailed);
    float hbIntensity = dir.getHeartbeatIntensity();
    float brIntensity = dir.getBreathingIntensity();
    if (freddyUrgent) {
        hbIntensity = std::max(hbIntensity, 0.78f);
        brIntensity = std::max(brIntensity, 0.80f);
    }
    audio_.updateHeartbeat(hbIntensity, true, freddyUrgent);
    audio_.updateTenseBreathing(brIntensity, !cameras_.isOpen() || freddyUrgent, dt, freddyUrgent);
    if (ev.doorSlamShake) {
        triggerCameraShake(0.28f, 1.35f);
    }
    // Brief CCTV signal glitch on room enter/exit + Dynamic Camera Interference based on animatronic proximity
    if (cameras_.isOpen()) {
        int curCam = static_cast<int>(cameras_.getCurrentCam());
        int curMask = animatronics_.getCamOccupancyMask(curCam);
        if (curCam == lastWatchedCamIdx_ && curMask != lastWatchedCamMask_) {
            cameras_.triggerInterference(0.32f);
        }
        lastWatchedCamIdx_ = curCam;
        lastWatchedCamMask_ = curMask;

        if (graphics_.dynamicCamInterference) {
            const auto& node = cameras_.getCurrentNode();
            auto prox = animatronics_.evaluateProximityThreat({node.pos.x, node.pos.z}, 8.6f, false);
            // Keep intensity balanced so silhouettes & room details always remain clear
            float scaled = prox.intensity * 0.85f;
            cameras_.setDynamicInterference(scaled, prox.closestAnimIdx);
        } else {
            cameras_.setDynamicInterference(0.f, -1);
        }
    } else {
        lastWatchedCamIdx_ = -1;
        lastWatchedCamMask_ = 0;
        cameras_.setDynamicInterference(0.f, -1);
    }

    if (ev.foxyRepelledCost25 && !powerOutage_) {
        battery_ = std::max(0.f, battery_ * 0.75f);
        if (battery_ <= 0.f) {
            triggerPowerOutage();
        }
    }

    if (ev.killerModelIndex < 0 && !(powerOutage_ && playerCrouching)) {
        std::string touchName;
        int touchIdx = -1;
        if (animatronics_.resolvePlayerCollision(playerPos_, kPlayerColliderRadius, world_, currentHour_, touchName, touchIdx)) {
            ev.killerName = touchName;
            ev.killerModelIndex = touchIdx;
        }
    }

    if (ev.killerModelIndex >= 0) {
        killerIdx_ = ev.killerModelIndex;
        killerName_ = ev.killerName;
        ++deathTipCount_;
        jumpscareTimer_ = kJumpscareDuration;
        screen_ = Screen::Jumpscare;
        cameras_.close();
        resetTouchState();
        audio_.stopCameraAmbience();
        audio_.stopDoorSounds();
        audio_.stopLoopingEntitySounds();
        audio_.stopMusicBox();
        audio_.stopAmbient();
        audio_.playJumpscare();
        Platform::triggerHaptic(HapticKind::Jumpscare);
        setMouseLocked(false);
        return;
    }

    if (currentHour_ >= 6) {
        audio_.stopCameraAmbience();
        audio_.stopDoorSounds();
        audio_.stopLoopingEntitySounds();
        audio_.stopMusicBox();
        audio_.stopAmbient();
        audio_.setPowerOutageAudioMode(false);
        audio_.playWinChime();
        if (!isCustomNight_) {
            if (currentNight_ == 5) {
                night5Completed_ = true;
            }
            if (currentNight_ < 6) {
                highestUnlockedNight_ = std::max(highestUnlockedNight_, currentNight_ + 1);
            } else if (currentNight_ == 6) {
                night6Completed_ = true;
            }
            savedReserveBatteries_ = std::clamp(reserveBatteries_, 0, 99);
            saveProgress();
        } else {
            if (customDiff_.freddy == 20 && customDiff_.bonnie == 20 &&
                customDiff_.chica == 20 && customDiff_.foxy == 20) {
                custom2020Completed_ = true;
                saveProgress();
            }
        }
        victoryTimer_ = 0.f;
        screen_ = Screen::SixAMSequence;
        setMouseLocked(false);
    }
}

void Game::updatePlayerAnimation(float dt, bool moving, bool sprinting, bool crouching) {
    playerMovingNow_ = moving;
    playerSprintingNow_ = sprinting && moving;
    playerCrouchingNow_ = crouching;

    const float safeDt = std::clamp(dt, 0.001f, 0.05f);
    float targetSpd = moving ? (crouching ? 2.05f : (sprinting ? 5.45f : 3.45f)) : 0.f;
    playerMoveSpeed_ += (targetSpd - playerMoveSpeed_) * std::min(1.f, safeDt * 10.f);
    if (playerMoveSpeed_ > 0.12f) {
        float cadence = crouching ? 6.4f : (sprinting ? 11.4f : 8.2f);
        playerAnimCycle_ += safeDt * cadence;
    }

    // Part 2.2 & 2.3: Unified Crouch State Machine driving BOTH full-body rig AND camera eyeHeight_ together!
    // Guarantees zero desync, zero camera-inside-torso black screen across Stand <-> Crouch transitions!
    constexpr float kCrouchRate = 4.6f; // ~0.22s smooth athletic crouch enter / exit
    if (crouching) {
        crouchProgress_ = std::min(1.f, crouchProgress_ + safeDt * kCrouchRate);
    } else {
        crouchProgress_ = std::max(0.f, crouchProgress_ - safeDt * kCrouchRate);
    }
    playerCrouchBlend_ = crouchProgress_ * crouchProgress_ * (3.f - 2.f * crouchProgress_);
    eyeHeight_ = kPlayerStandingEyeH - (kPlayerStandingEyeH - kPlayerCrouchEyeH) * playerCrouchBlend_;

    // Smooth Hand-IK flashlight raise/lower blend (1.0 = ON aiming along view, 0.0 = OFF relaxed side carry)
    bool flashActive = (screen_ == Screen::Chapter1Ending)
                     ? (endingFlashlightOn_ && (endingPhase_ == 2 || endingPhase_ == 3))
                     : flashlightOn_;
    float targetRaise = flashActive ? 1.0f : 0.0f;
    playerFlashRaiseBlend_ += (targetRaise - playerFlashRaiseBlend_) * std::min(1.f, safeDt * 7.5f);
    playerFlashAimBlend_ = playerFlashRaiseBlend_;

    // Part 2.2: Critically-damped 2nd-order spring-damper physics for Hu Tao's skirt/cloth & twin-tails!
    // Driven by true world velocity (forward/strafe inertia), turning angular velocity, walk stride & crouch.
    sf::Vector2f deltaPos = playerPos_ - prevAnimPlayerPos_;
    prevAnimPlayerPos_ = playerPos_;
    float rad = playerYaw_ * (kPi / 180.f);
    float fwdX = std::sin(rad), fwdZ = -std::cos(rad);
    float rgtX = std::cos(rad), rgtZ =  std::sin(rad);
    float localFwdVel = (deltaPos.x * fwdX + deltaPos.y * fwdZ) / safeDt;
    float localLatVel = (deltaPos.x * rgtX + deltaPos.y * rgtZ) / safeDt;

    float dYaw = playerYaw_ - prevAnimPlayerYaw_;
    while (dYaw > 180.f) dYaw -= 360.f;
    while (dYaw < -180.f) dYaw += 360.f;
    prevAnimPlayerYaw_ = playerYaw_;
    float yawRateDeg = std::clamp(dYaw / safeDt, -260.f, 260.f);

    const bool inVentNow = (screen_ == Screen::Chapter1Ending && endingPhase_ == 2);
    float stridePulse = (playerMoveSpeed_ > 0.15f) ? std::sin(playerAnimCycle_) * std::min(1.f, playerMoveSpeed_ / 3.5f) : 0.f;

    // Target rest deflection from movement & turning inertia (zero at rest -> settles cleanly without vibrating!)
    float targetClothPitch = inVentNow ? 2.f
                           : std::clamp(localFwdVel * 2.25f + stridePulse * 2.8f - playerCrouchBlend_ * 5.0f, -14.f, 18.f);
    float targetClothRoll  = inVentNow ? 0.f
                           : std::clamp(-localLatVel * 2.4f - yawRateDeg * 0.055f + stridePulse * 2.2f, -15.f, 15.f);
    float targetHairPitch  = inVentNow ? 4.f
                           : std::clamp(localFwdVel * 3.1f + std::abs(stridePulse) * 3.6f, -16.f, 24.f);
    float targetHairRoll   = inVentNow ? 0.f
                           : std::clamp(-localLatVel * 3.0f - yawRateDeg * 0.085f, -20.f, 20.f);

    auto stepSpring = [&](float& val, float& vel, float target, float stiffness, float damping, float clampLim) {
        float acc = (target - val) * stiffness - vel * damping;
        vel += acc * safeDt;
        val += vel * safeDt;
        val = std::clamp(val, -clampLim, clampLim);
        if (std::abs(target) < 0.05f && std::abs(val) < 0.04f && std::abs(vel) < 0.08f) {
            val = 0.f;
            vel = 0.f;
        }
    };
    stepSpring(clothPitch_, clothPitchVel_, targetClothPitch, 52.f, 11.5f, 20.f);
    stepSpring(clothRoll_,  clothRollVel_,  targetClothRoll,  48.f, 11.0f, 16.f);
    stepSpring(hairPitch_,  hairPitchVel_,  targetHairPitch,  36.f,  8.5f, 24.f);
    stepSpring(hairRoll_,   hairRollVel_,   targetHairRoll,   34.f,  8.2f, 20.f);

    float targetWave = inVentNow ? 0.f : std::clamp((playerMoveSpeed_ * 0.0046f) + std::abs(yawRateDeg) * 0.00008f, 0.f, 0.028f);
    clothWaveAmp_ += (targetWave - clothWaveAmp_) * std::min(1.f, safeDt * 6.5f);
    if (clothWaveAmp_ < 0.0015f && playerMoveSpeed_ < 0.05f) clothWaveAmp_ = 0.f;

    if (playerActionTimer_ > 0.f) {
        playerActionTimer_ = std::max(0.f, playerActionTimer_ - safeDt);
    }

    // Priority state resolution: active interaction/action -> crouch state machine -> locomotion -> idle/hold flashlight
    if (playerActionTimer_ <= 0.f) {
        if (crouching) {
            if (crouchProgress_ < 0.96f) {
                playerAnimState_ = PlayerAnimState::CrouchEnter;
            } else {
                playerAnimState_ = moving ? PlayerAnimState::CrouchWalk : PlayerAnimState::CrouchIdle;
            }
        } else if (crouchProgress_ > 0.04f) {
            playerAnimState_ = PlayerAnimState::CrouchExit;
        } else if (moving) {
            playerAnimState_ = sprinting ? PlayerAnimState::Run : PlayerAnimState::Walk;
        } else {
            playerAnimState_ = flashlightOn_ ? PlayerAnimState::HoldFlashlight : PlayerAnimState::Idle;
        }
    }
}

AnimPose Game::buildPlayerAnimPose(bool hideHeadForFP) const {
    AnimPose p;
    p.hideHead = hideHeadForFP;
    p.idlePhase = elapsed_;
    p.idleScale = 0.80f;
    p.walkCycle = playerAnimCycle_;
    p.walkBlend = std::clamp(playerMoveSpeed_ / 3.2f, 0.f, 1.f);
    p.chaseBlend = playerSprintingNow_ ? std::clamp((playerMoveSpeed_ - 3.6f) / 1.8f, 0.f, 0.55f) : 0.f;
    p.eyeGlow = 0.f;

    // Live damped spring cloth & twin-tail secondary motion (Part 2.2)
    p.clothSwingPitchDeg = clothPitch_;
    p.clothSwingRollDeg  = clothRoll_;
    p.clothFlareScale    = 1.0f + 0.05f * p.walkBlend + 0.09f * playerCrouchBlend_;
    p.clothWaveAmp       = clothWaveAmp_;
    p.clothTimeSec       = elapsed_;
    p.hairSwingPitchDeg  = hairPitch_;
    p.hairSwingRollDeg   = hairRoll_;

    // Gentle head look tracking player pitch (clamped anatomically)
    p.headPitchDeg = std::clamp(-playerPitch_ * 0.45f, -24.f, 24.f);
    p.headYawDeg = std::sin(elapsed_ * 0.7f) * 2.2f * (1.f - p.walkBlend);

    // Part 2.1: Full-body synchronized crouch posture:
    // Hips drop anatomically by 0.525m (feet pinned solidly on y=0.0 inside ObjModel::render),
    // thighs bend forward -66 deg, knees bend back +122 deg, torso leans forward +16 deg!
    if (playerCrouchBlend_ > 0.005f) {
        p.crouchDropY   = 0.525f * playerCrouchBlend_;
        p.torsoPitchDeg += 16.f * playerCrouchBlend_;
        p.legLPitchDeg  -= 66.f * playerCrouchBlend_;
        p.legRPitchDeg  -= 66.f * playerCrouchBlend_;
        p.legLKneeDeg   += 122.f * playerCrouchBlend_;
        p.legRKneeDeg   += 122.f * playerCrouchBlend_;
    }

    // Part 3: Analytic 2-Bone Right-Arm Hand-IK Flashlight Grip!
    // - When flashlight ON (raise -> 1.0): smoothly lifts right arm & forearm outward-forward, aiming flashlight along playerPitch_
    // - When flashlight OFF (raise -> 0.0): smoothly lowers right arm to natural side carry (still gripping flashlight!)
    // - Always maintains generous outward shoulder clearance (+8..+12 deg) so arm NEVER clips dress/skirt/chest!
    const float raise = std::clamp(playerFlashRaiseBlend_, 0.f, 1.f);
    const float clampedPitch = std::clamp(playerPitch_, -48.f, 40.f);
    const float swayP = flashlightSwayPitch_ * 0.45f;
    const float swayY = flashlightSwayYaw_ * 0.45f;
    // Shoulder pitch: natural extended forward flashlight aim on CCTV & Mirror matching extended FP grip!
    float shoulderPitchOn  = -72.f - clampedPitch * 0.65f + swayP + (playerSprintingNow_ ? 8.f : 0.f);
    float shoulderPitchOff = -12.f + (playerSprintingNow_ ? -10.f : 0.f);
    p.armRPitchDeg = shoulderPitchOff + (shoulderPitchOn - shoulderPitchOff) * raise;
    // Elbow flexion: natural relaxed bend when aiming extended flashlight forward
    float elbowOn  = std::clamp(24.f - clampedPitch * 0.25f + (playerSprintingNow_ ? 12.f : 0.f), 12.f, 54.f);
    float elbowOff = 14.f + (playerSprintingNow_ ? 18.f : 0.f);
    p.armRElbowDeg = elbowOff + (elbowOn - elbowOff) * raise;
    p.armRSplayDeg = -3.5f + 1.5f * raise;
    p.armRTwistDeg = std::clamp(swayY * 0.7f - 6.f * raise, -20.f, 20.f);

    // Left arm: natural relaxed hang beside skirt (eliminates stiff A-pose), gentle wrist/forearm flow & crouch balance!
    p.armLPitchDeg = -16.f * playerCrouchBlend_;
    p.armLElbowDeg = 16.f + 22.f * playerCrouchBlend_;
    p.armLSplayDeg = -3.0f - 2.0f * playerCrouchBlend_;
    p.armLTwistDeg = std::sin(elapsed_ * 1.15f) * 3.5f * (1.f - p.walkBlend) + 6.f * playerCrouchBlend_;
    if (playerActionTimer_ > 0.f) {
        float actW = std::sin(std::clamp(playerActionTimer_ / 0.48f, 0.f, 1.f) * kPi);
        if (playerAnimState_ == PlayerAnimState::Pickup) {
            p.torsoPitchDeg += 14.f * actW;
            p.armLPitchDeg = -58.f * actW;
            p.armLElbowDeg = 22.f + 18.f * actW;
        } else if (playerAnimState_ == PlayerAnimState::UseFuse) {
            p.armLPitchDeg = -74.f * actW;
            p.armLElbowDeg = 36.f * actW;
        } else if (playerAnimState_ == PlayerAnimState::Interact) {
            p.armLPitchDeg = -64.f * actW;
            p.armLElbowDeg = 28.f * actW;
        }
    }
    return p;
}

void Game::renderHuTaoAt(sf::Vector3f worldPos, float modelYawDeg, bool hideHeadForFP, bool withHeldFlashlight, const AnimPose* overridePose) const {
    if (!hutaoLoaded_) return;
    AnimPose pose = (overridePose != nullptr) ? *overridePose : buildPlayerAnimPose(hideHeadForFP);
    if (hideHeadForFP) {
        pose.hideHead = true;
        // In First-Person world-body pass, hide right arm so the camera-space gripping arm+flashlight never duplicates!
        pose.hideRightArm = true;
    }

    AnimatronicPalette dummyPal{sf::Color::White, sf::Color::White, sf::Color::White, sf::Color(0, 0, 0)};

    // On CCTV & Restrooms Mirror (hideHeadForFP == false), render complete full-body Hu Tao with her real right hand gripping flashlight!
    const float raise = std::clamp(playerFlashRaiseBlend_, 0.f, 1.f);
    const float clampedPitch = std::clamp(playerPitch_, -48.f, 40.f);
    const float wristPitch = (14.f - clampedPitch * 0.15f) * raise - 10.f * (1.f - raise);
    const float wristYaw   = (6.f + flashlightSwayYaw_ * 0.35f) * raise;
    const ObjModel* heldFl = (withHeldFlashlight && !hideHeadForFP && flashlightModelLoaded_) ? &flashlightModel_ : nullptr;

    glPushMatrix();
    glTranslatef(worldPos.x, worldPos.y, worldPos.z);
    glRotatef(modelYawDeg, 0.f, 1.f, 0.f);
    hutaoModel_.render(dummyPal, nullptr, pose, 1.0f, 1.0f, heldFl, 0.94f, wristPitch, wristYaw);
    glPopMatrix();
}

void Game::renderRestroomMirrorPass(sf::Vector3f camPos,
                                    bool useFlashlight,
                                    bool useShader,
                                    bool cameraLightMode,
                                    const std::function<void()>& applyLights,
                                    const std::function<void(float, bool, const float*)>& bindShader) {
    // Part 6: True Real-Time Planar Mirror in Restrooms (North wall above vanity counter, z = 9.235, facing +Z).
    // Works in BOTH First-Person AND CAM 7 (Restrooms) with zero recursion!
    if (camPos.z <= WorldMap::kMirrorPlaneZ + 0.08f) return;
    if (camPos.x < 24.5f || camPos.x > 36.8f || camPos.z > 17.6f) return;

    const float x0 = WorldMap::kMirrorMinX;
    const float x1 = WorldMap::kMirrorMaxX;
    const float y0 = WorldMap::kMirrorMinY;
    const float y1 = WorldMap::kMirrorMaxY;
    const float mz = WorldMap::kMirrorPlaneZ;

    auto drawMirrorQuad = [&]() {
        glc::drawSolidQuad(0.f, 0.f, 1.f,
                           x0, y0, mz,
                           x1, y0, mz,
                           x1, y1, mz,
                           x0, y1, mz);
    };

    const bool canRealTimeReflect = (window_.getSettings().stencilBits > 0) &&
                                    (graphics_.quality >= GraphicsQuality::Medium);

    if (!canRealTimeReflect) {
        // Clean physical silver reflective glass fallback on Low quality / no-stencil contexts
        ShaderProgram::unbind();
        glDisable(GL_LIGHTING);
        glDisable(GL_TEXTURE_2D);
        glColor4f(0.42f, 0.48f, 0.54f, 1.f);
        drawMirrorQuad();
        glColor4f(1.f, 1.f, 1.f, 1.f);
        glEnable(GL_LIGHTING);
        glEnable(GL_TEXTURE_2D);
        return;
    }

    // 1. Mark visible mirror glass pixels in stencil buffer (ref = 2), honoring existing depth occlusion!
    ShaderProgram::unbind();
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_LIGHTING);
    glClear(GL_STENCIL_BUFFER_BIT);
    glEnable(GL_STENCIL_TEST);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    glStencilFunc(GL_ALWAYS, 2, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    drawMirrorQuad();

    // 2. Reset depth to far plane (1.0) strictly inside mirror stencil pixels so reflected geometry renders cleanly
    glStencilFunc(GL_EQUAL, 2, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_ALWAYS);
#if !defined(FNN_GLES)
    glDepthRange(1.0, 1.0);
#else
    glDepthRangef(1.0f, 1.0f);
#endif
    drawMirrorQuad();
#if !defined(FNN_GLES)
    glDepthRange(0.0, 1.0);
#else
    glDepthRangef(0.0f, 1.0f);
#endif
    glDepthFunc(GL_LESS);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    // 3. Render real-time mirrored Restrooms + FULL LIVE HU TAO + Animatronics reflected across z = mz!
    glEnable(GL_LIGHTING);
    glEnable(GL_TEXTURE_2D);
    glPushMatrix();
    glTranslatef(0.f, 0.f, 2.f * mz);
    glScalef(1.f, 1.f, -1.f);
    glFrontFace(GL_CW);

    // Exact GPU-agnostic eye-space clip plane clipping EVERYTHING at or behind the mirror wall (z <= mz + 0.035 = 9.27)
    // Eliminates the Red North Wall (z=9.20) & Arcade Room (z<8.9) from EVER occluding the reflection in GLSL or FF!
    const float zClipWorld = mz + 0.035f;
    float mirrorMV[16] = {};
    glGetFloatv(GL_MODELVIEW_MATRIX, mirrorMV);
    // Point on clip plane in object space: (0, 0, zClipWorld, 1); inward normal: (0, 0, +1)
    float p0x = mirrorMV[8] * zClipWorld + mirrorMV[12];
    float p0y = mirrorMV[9] * zClipWorld + mirrorMV[13];
    float p0z = mirrorMV[10] * zClipWorld + mirrorMV[14];
    float nx = mirrorMV[8], ny = mirrorMV[9], nz = mirrorMV[10];
    float clipPlaneEye[4] = {nx, ny, nz, -(p0x * nx + p0y * ny + p0z * nz)};

    // Hardware clip plane on BOTH Desktop GL (glClipPlane) and iOS GLES1 (glClipPlanef)
    glc::clipPlane0(0.f, 0.f, 1.f, -zClipWorld);
    glEnable(GL_CLIP_PLANE0);

    // Clear vanity illumination so Hu Tao & restroom details are sharply visible in the mirror glass!
    {
        GLfloat mAmb[]  = {powerOutage_ ? 0.05f : 0.14f, powerOutage_ ? 0.05f : 0.15f, powerOutage_ ? 0.06f : 0.17f, 1.f};
        glLightModelfv(GL_LIGHT_MODEL_AMBIENT, mAmb);
        GLfloat mPos[]  = {29.6f, 2.65f, 11.4f, 1.f};
        GLfloat mDiff[] = {powerOutage_ ? 0.14f : 0.62f, powerOutage_ ? 0.14f : 0.64f, powerOutage_ ? 0.17f : 0.68f, 1.f};
        glLightfv(GL_LIGHT0, GL_POSITION, mPos);
        glLightfv(GL_LIGHT0, GL_DIFFUSE, mDiff);
    }
    applyLights();
    if (useShader) bindShader(1.0f, false, clipPlaneEye);

    // Render Restrooms interior + FULL live animated Hu Tao (head, hair, cloth physics, crouch, held flashlight!) + Animatronics!
    world_.render3D(elapsed_, musicBox_, useFlashlight, powerOutage_, installedBatteries_, true, graphics_.specularSheen);
    renderHuTaoAt({playerPos_.x, 0.f, playerPos_.y}, 180.f - playerYaw_, false, true);
    animatronics_.renderAll3D();

    ShaderProgram::unbind();
    glDisable(GL_CLIP_PLANE0);
    glFrontFace(GL_CCW);
    glPopMatrix();

    // 4. Blend subtle realistic silvered mirror glass sheen + faint diagonal highlight & stamp true mirror depth
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthFunc(GL_ALWAYS);
    glColor4f(0.66f, 0.75f, 0.80f, cameraLightMode ? 0.20f : 0.14f);
    drawMirrorQuad();
    // Subtle crisp glass specular sheen streak so the mirror surface reads unmistakably as real glass!
    glColor4f(0.88f, 0.94f, 1.0f, 0.08f);
    glc::drawSolidQuad(0.f, 0.f, 1.f,
                       x0 + 0.35f, y0 + 0.02f, mz + 0.002f,
                       x0 + 1.15f, y0 + 0.02f, mz + 0.002f,
                       x0 + 1.85f, y1 - 0.02f, mz + 0.002f,
                       x0 + 1.05f, y1 - 0.02f, mz + 0.002f);
    glColor4f(1.f, 1.f, 1.f, 1.f);
    glDepthFunc(GL_LESS);
    glDisable(GL_BLEND);
    glDisable(GL_STENCIL_TEST);
    glEnable(GL_LIGHTING);
    glEnable(GL_TEXTURE_2D);

    // Restore normal global ambient & GL_LIGHT0 for any subsequent passes
    GLfloat restoreAmb[] = {powerOutage_ ? 0.005f : 0.012f, powerOutage_ ? 0.005f : 0.012f, powerOutage_ ? 0.008f : 0.018f, 1.f};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, restoreAmb);
    GLfloat restorePos[] = {15.0f, 3.8f, 18.0f, 1.f};
    GLfloat restoreDiff[] = {powerOutage_ ? 0.010f : 0.024f, powerOutage_ ? 0.010f : 0.024f, powerOutage_ ? 0.015f : 0.032f, 1.f};
    glLightfv(GL_LIGHT0, GL_POSITION, restorePos);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, restoreDiff);
}

void Game::render3DWorld(sf::Vector3f camPos, float camYaw, float camPitch, float fovDeg, float lightIntensity, bool cameraLightMode) {
    static bool s_logged3D = false;
    if (!s_logged3D) { logStage("Game::render3DWorld(first)"); s_logged3D = true; }
    window_.pushGLStates();
    unbindSfmlGLState();

    auto sz = getDrawableSize();
    glViewport(0, 0, static_cast<GLsizei>(sz.x), static_cast<GLsizei>(sz.y));
    if (powerOutage_) {
        glClearColor(0.001f, 0.001f, 0.002f, 1.f);
    } else {
        glClearColor(0.004f, 0.004f, 0.007f, 1.f);
    }
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    setPerspective(fovDeg, static_cast<float>(sz.x) / std::max(1u, sz.y), 0.055f, 55.f);

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glEnable(GL_COLOR_MATERIAL);
#if !defined(FNN_GLES)
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
#endif

    if (graphics_.specularSheen) {
        GLfloat specMat[] = {0.36f, 0.36f, 0.40f, 1.f};
        glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, specMat);
        glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 36.f);
    } else {
        GLfloat noSpec[] = {0.f, 0.f, 0.f, 1.f};
        glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, noSpec);
        glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 0.f);
    }

    if (powerOutage_) {
        GLfloat globalAmb[] = {0.005f, 0.005f, 0.008f, 1.f};
        glLightModelfv(GL_LIGHT_MODEL_AMBIENT, globalAmb);
        GLfloat dimDiff[] = {0.010f, 0.010f, 0.015f, 1.f};
        GLfloat dimSpec[] = {0.f, 0.f, 0.f, 1.f};
        glLightfv(GL_LIGHT0, GL_DIFFUSE, dimDiff);
        glLightfv(GL_LIGHT0, GL_SPECULAR, dimSpec);
    } else {
        GLfloat globalAmb[] = {0.012f, 0.012f, 0.018f, 1.f};
        glLightModelfv(GL_LIGHT_MODEL_AMBIENT, globalAmb);
        GLfloat dimDiff[] = {0.024f, 0.024f, 0.032f, 1.f};
        GLfloat dimSpec[] = {0.f, 0.f, 0.f, 1.f};
        glLightfv(GL_LIGHT0, GL_DIFFUSE, dimDiff);
        glLightfv(GL_LIGHT0, GL_SPECULAR, dimSpec);
    }

    glEnable(GL_FOG);
    GLfloat fogColor[] = {0.004f, 0.004f, 0.008f, 1.f};
    glFogfv(GL_FOG_COLOR, fogColor);
    glFogf(GL_FOG_MODE, static_cast<GLfloat>(GL_EXP2));
    const float li = std::clamp(lightIntensity, 0.f, 1.f);
    const bool useFlashlight = (li > 0.01f);
    float fogDens = powerOutage_ ? (0.185f - 0.025f * li)
                  : (cameraLightMode ? (0.115f - 0.063f * li) : (0.145f - 0.040f * li));
    glFogf(GL_FOG_DENSITY, fogDens);

    float swayYawDeg   = cameraLightMode ? 0.f : (flashlightSwayYaw_ * 0.16f);
    float swayPitchDeg = cameraLightMode ? 0.f : (flashlightSwayPitch_ * 0.16f);
    float swayYawRad   = swayYawDeg * (kPi / 180.f);
    float swayPitchRad = swayPitchDeg * (kPi / 180.f);
    float breathX = cameraLightMode ? 0.f : (std::cos(elapsed_ * 1.4f) * 0.004f);
    float breathY = cameraLightMode ? 0.f : (std::sin(elapsed_ * 2.1f) * 0.004f);
    const float flEyeX = cameraLightMode ? 0.f : (0.06f + breathX);
    const float flEyeY = cameraLightMode ? 0.f : (-0.05f + breathY);

    if (useFlashlight) {
        glEnable(GL_LIGHT1);
        GLfloat flPos[] = {flEyeX, flEyeY, 0.f, 1.f};
        GLfloat flDir[] = {std::sin(swayYawRad), std::sin(swayPitchRad), -std::cos(swayYawRad) * std::cos(swayPitchRad)};
        GLfloat flDiff[] = {(cameraLightMode ? 1.18f : 1.32f) * li,
                            (cameraLightMode ? 1.20f : 1.22f) * li,
                            (cameraLightMode ? 1.24f : 1.06f) * li, 1.f};
        GLfloat flSpec[] = {0.72f * li, 0.70f * li, 0.64f * li, 1.f};
        glLightfv(GL_LIGHT1, GL_POSITION, flPos);
        glLightfv(GL_LIGHT1, GL_SPOT_DIRECTION, flDir);
        glLightfv(GL_LIGHT1, GL_DIFFUSE, flDiff);
        glLightfv(GL_LIGHT1, GL_SPECULAR, flSpec);
        glLightf(GL_LIGHT1, GL_SPOT_CUTOFF, cameraLightMode ? 36.0f : 34.0f);
        glLightf(GL_LIGHT1, GL_SPOT_EXPONENT, cameraLightMode ? 11.0f : 14.0f);
        glLightf(GL_LIGHT1, GL_CONSTANT_ATTENUATION, 1.00f);
        glLightf(GL_LIGHT1, GL_LINEAR_ATTENUATION, cameraLightMode ? 0.045f : 0.062f);
        glLightf(GL_LIGHT1, GL_QUADRATIC_ATTENUATION, cameraLightMode ? 0.012f : 0.018f);
    } else {
        glDisable(GL_LIGHT1);
    }

    // Smooth Ray-Style Indirect Bounce Light (GL_LIGHT2) — strictly OFF when flashlight is OFF
    bool bounceActive = false;
    sf::Vector3f bounceHit{0.f, 0.f, 0.f};
    if (useFlashlight && graphics_.bounceLighting) {
        float yr = (camYaw + swayYawDeg) * (kPi / 180.f);
        float pr = (camPitch + swayPitchDeg) * (kPi / 180.f);
        sf::Vector3f rayDir{std::sin(yr) * std::cos(pr), std::sin(pr), -std::cos(yr) * std::cos(pr)};
        if (world_.raycastHit(camPos, rayDir, 15.0f, bounceHit)) {
            if (!cameraLightMode) {
                if (smoothedBounceStr_ < 0.01f) smoothedBounceHit_ = bounceHit;
                smoothedBounceHit_.x += (bounceHit.x - smoothedBounceHit_.x) * 0.24f;
                smoothedBounceHit_.y += (bounceHit.y - smoothedBounceHit_.y) * 0.24f;
                smoothedBounceHit_.z += (bounceHit.z - smoothedBounceHit_.z) * 0.24f;
                bounceHit = smoothedBounceHit_;
            }
            bounceActive = true;
        }
    }
    if (!useFlashlight) {
        smoothedBounceStr_ = 0.f;
        bounceActive = false;
    } else if (!cameraLightMode) {
        float targetBStr = (bounceActive && graphics_.bounceLighting) ? li : 0.f;
        smoothedBounceStr_ += (targetBStr - smoothedBounceStr_) * 0.22f;
        if (graphics_.bounceLighting && smoothedBounceStr_ > 0.01f) {
            bounceActive = true;
            bounceHit = smoothedBounceHit_;
        }
    }

    // Activate Per-Pixel GLSL Shader on Medium/High/Ultra (automatic fallback to Fixed-Function on Low or unsupported GPU)
    bool useShader = false;
    if (graphics_.quality != GraphicsQuality::Low) {
        useShader = worldShader_.ensureBuilt(kWorldVertShaderSrc, kWorldFragShaderSrc);
    }

    // Select up to 3 closest active practical room lights (GL_LIGHT3..5) with smooth Environmental Light Flicker
    struct RoomLight {
        float x, y, z;
        float r, g, b;
        float linAtt, quadAtt;
        bool active;
    };
    std::vector<RoomLight> activeRoomLights;
    if (graphics_.quality >= GraphicsQuality::Medium) {
        auto computeZoneFlicker = [&](size_t zoneIdx, float phaseOffset, float depth) -> float {
            float lvl = graphics_.envLightFlicker ? envFlickerLevel_[zoneIdx] : 0.f;
            if (lvl <= 0.01f) return 1.0f;
            // Smooth natural incandescent voltage sag + occasional soft dip (never rapid harsh strobing)
            float slowWave = 0.5f + 0.5f * std::sin(elapsed_ * 4.3f + phaseOffset);
            float midWave  = 0.5f + 0.5f * std::sin(elapsed_ * 11.7f + phaseOffset * 1.9f) * std::cos(elapsed_ * 7.1f + phaseOffset);
            float dipPulse = (midWave > 0.78f) ? ((midWave - 0.78f) / 0.22f) : 0.f;
            float drop = lvl * depth * (0.28f * slowWave + 0.72f * dipPulse);
            return std::clamp(1.0f - drop, 0.34f, 1.0f);
        };

        float cupcakeFlick = animatronics_.isOfficeLightFlickering()
                           ? (0.28f + 0.72f * (0.5f + 0.5f * std::sin(elapsed_ * 41.f) * std::cos(elapsed_ * 27.f)))
                           : 1.0f;
        float officeFlick   = std::min(cupcakeFlick, computeZoneFlicker(0, 0.3f, 0.52f));
        float diningFlick   = computeZoneFlicker(1, 2.1f, 0.58f);
        float westHallFlick = computeZoneFlicker(2, 4.4f, 0.64f);
        float eastHallFlick = computeZoneFlicker(3, 6.2f, 0.64f);
        float redPulse = 0.55f + 0.45f * std::sin(elapsed_ * (powerOutage_ ? 6.5f : 2.6f));

        const std::array<RoomLight, 9> kPool = {{
            // Security Office subtle local CRT/desk lamp (tightly attenuated so turning flashlight OFF stays genuinely dark)
            {15.0f, 1.85f, 26.1f, 0.16f * officeFlick, 0.14f * officeFlick, 0.11f * officeFlick, 0.34f, 0.14f, !powerOutage_},
            // Power Room pulsing emergency red wall light (always on; brighter during Power Outage)
            {15.0f, 2.25f, 36.2f, (powerOutage_ ? 0.52f : 0.20f) * redPulse, 0.035f * redPulse, 0.035f * redPulse, 0.20f, 0.060f, true},
            // Dining Area overhead dim fluorescent fixture (subtle environmental flicker when animatronic approaches)
            {16.0f, 3.80f,  9.8f, 0.19f * diningFlick, 0.16f * diningFlick, 0.12f * diningFlick, 0.24f, 0.075f, !powerOutage_},
            // West Hallway practical fixture
            {10.3f, 3.40f, 23.5f, 0.15f * westHallFlick, 0.13f * westHallFlick, 0.10f * westHallFlick, 0.30f, 0.12f, !powerOutage_},
            // East Hallway practical fixture
            {19.7f, 3.40f, 23.5f, 0.15f * eastHallFlick, 0.13f * eastHallFlick, 0.10f * eastHallFlick, 0.30f, 0.12f, !powerOutage_},
            // Show Stage dim eerie amber stage glow
            {16.0f, 3.60f,  2.4f, 0.20f, 0.15f, 0.08f, 0.20f, 0.055f, !powerOutage_},
            // Pirate Cove faint purple spotlight
            { 4.2f, 3.40f, 12.9f, 0.15f, 0.08f, 0.22f, 0.24f, 0.068f, !powerOutage_},
            // Arcade Room cool neon cyan glow
            {31.5f, 2.60f,  3.8f, 0.09f, 0.19f, 0.24f, 0.22f, 0.060f, !powerOutage_},
            // Restrooms vanity fluorescent above the real-time mirror so Hu Tao's reflection stays clearly visible!
            {29.6f, 2.70f, 10.6f, 0.24f, 0.26f, 0.28f, 0.22f, 0.070f, !powerOutage_}
        }};
        std::vector<std::pair<float, RoomLight>> ranked;
        for (const auto& rl : kPool) {
            if (!rl.active) continue;
            float d2 = (rl.x - camPos.x) * (rl.x - camPos.x) + (rl.z - camPos.z) * (rl.z - camPos.z);
            if (d2 < 240.f) ranked.push_back({d2, rl});
        }
        std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        size_t maxLights = (graphics_.quality >= GraphicsQuality::High) ? 3u : 2u;
        for (size_t i = 0; i < ranked.size() && i < maxLights; ++i) {
            activeRoomLights.push_back(ranked[i].second);
        }
    }

    auto applyRoomLights = [&]() {
        const GLenum ids[3] = {GL_LIGHT3, GL_LIGHT4, GL_LIGHT5};
        for (size_t i = 0; i < 3; ++i) {
            if (i < activeRoomLights.size()) {
                const auto& rl = activeRoomLights[i];
                glEnable(ids[i]);
                GLfloat pos[]  = {rl.x, rl.y, rl.z, 1.f};
                GLfloat diff[] = {rl.r, rl.g, rl.b, 1.f};
                GLfloat spec[] = {rl.r * 0.35f, rl.g * 0.35f, rl.b * 0.35f, 1.f};
                glLightfv(ids[i], GL_POSITION, pos);
                glLightfv(ids[i], GL_DIFFUSE, diff);
                glLightfv(ids[i], GL_SPECULAR, spec);
                glLightf(ids[i], GL_SPOT_CUTOFF, 180.f);
                glLightf(ids[i], GL_CONSTANT_ATTENUATION, 1.0f);
                glLightf(ids[i], GL_LINEAR_ATTENUATION, rl.linAtt);
                glLightf(ids[i], GL_QUADRATIC_ATTENUATION, rl.quadAtt);
            } else {
                glDisable(ids[i]);
            }
        }
    };

    // Subtle camera roll (strafe lean + door-slam micro-shake) in FPS mode
    float shakePitch = 0.f, shakeYaw = 0.f, shakeRoll = 0.f;
    if (!cameraLightMode && cameraShakeTimer_ > 0.f) {
        float decay = std::clamp(cameraShakeTimer_ / 0.25f, 0.f, 1.f);
        float a = cameraShakeAmp_ * decay;
        shakePitch = std::sin(elapsed_ * 68.f) * a;
        shakeYaw   = std::cos(elapsed_ * 54.f) * a * 0.8f;
        shakeRoll  = std::sin(elapsed_ * 46.f) * a * 0.9f;
    }

    // Build camera view matrix first so we can compute exact flashlight world-space pose & shadow matrix
    float camViewMat[16] = {};
    float invCamViewMat[16] = {};
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    if (!cameraLightMode) {
        glRotatef(cameraRoll_ + shakeRoll, 0.f, 0.f, 1.f);
    }
    glRotatef(-(camPitch + shakePitch), 1.f, 0.f, 0.f);
    glRotatef(camYaw + shakeYaw, 0.f, 1.f, 0.f);
    glTranslatef(-camPos.x, -camPos.y, -camPos.z);
    glGetFloatv(GL_MODELVIEW_MATRIX, camViewMat);
    glPopMatrix();
    invertRigidMat4ColMajor(camViewMat, invCamViewMat);

    // Real Hardware Flashlight Shadow Map Pass (eliminates ALL light bleed through walls/doors/curtains + casts real PCF shadows!)
    bool shadowActive = false;
    float eyeToLightClip[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    int shadowRes = (graphics_.quality == GraphicsQuality::Ultra) ? 1024
                  : (graphics_.quality == GraphicsQuality::High)  ? 1024
                  : (graphics_.quality == GraphicsQuality::Medium) ? 512 : 0;
    if (useShader && useFlashlight && shadowRes > 0 && flashlightShadow_.ensureCreated(shadowRes)) {
        // Compute flashlight light origin in world space from camera-space offset
        float lwX = invCamViewMat[0] * flEyeX + invCamViewMat[4] * flEyeY + invCamViewMat[12];
        float lwY = invCamViewMat[1] * flEyeX + invCamViewMat[5] * flEyeY + invCamViewMat[13];
        float lwZ = invCamViewMat[2] * flEyeX + invCamViewMat[6] * flEyeY + invCamViewMat[14];
        float lightYaw = camYaw + shakeYaw + swayYawDeg;
        float lightPitch = camPitch + shakePitch + swayPitchDeg;

        if (flashlightShadow_.beginDepthPass()) {
            ShaderProgram::unbind();
            glDisable(GL_LIGHTING);
            glDisable(GL_TEXTURE_2D);
            glDisable(GL_FOG);

            float lightProj[16] = {};
            float lightView[16] = {};
            float lightVP[16] = {};
            glMatrixMode(GL_PROJECTION);
            glPushMatrix();
            glLoadIdentity();
            setPerspective(cameraLightMode ? 80.f : 74.f, 1.0f, 0.14f, 22.0f);
            glGetFloatv(GL_PROJECTION_MATRIX, lightProj);

            glMatrixMode(GL_MODELVIEW);
            glPushMatrix();
            glLoadIdentity();
            glRotatef(-lightPitch, 1.f, 0.f, 0.f);
            glRotatef(lightYaw, 0.f, 1.f, 0.f);
            glTranslatef(-lwX, -lwY, -lwZ);
            glGetFloatv(GL_MODELVIEW_MATRIX, lightView);

            world_.renderShadowGeometry();
            animatronics_.renderAll3D();

            glPopMatrix();
            glMatrixMode(GL_PROJECTION);
            glPopMatrix();
            glMatrixMode(GL_MODELVIEW);

            flashlightShadow_.endDepthPass(static_cast<int>(sz.x), static_cast<int>(sz.y));
            glEnable(GL_TEXTURE_2D);
            glEnable(GL_LIGHTING);
            glEnable(GL_FOG);

            mulMat4ColMajor(lightProj, lightView, lightVP);
            mulMat4ColMajor(lightVP, invCamViewMat, eyeToLightClip);
            shadowActive = true;
        }
    }

    auto bindWorldShaderPass = [&](float alphaOverride, bool allowShadow, const float* clipPlaneEye = nullptr) {
        if (!useShader) return;
        worldShader_.bind();
        worldShader_.setInt("uTex", 0);
        worldShader_.setInt("uShadowMap", 1);
        worldShader_.setFloat("uUseFlashlight", useFlashlight ? 1.f : 0.f);
        worldShader_.setFloat("uUseShadow", (shadowActive && allowShadow) ? 1.f : 0.f);
        worldShader_.setFloat("uShadowTexel", shadowActive ? (1.f / static_cast<float>(flashlightShadow_.getResolution())) : 0.001f);
        worldShader_.setMat4("uEyeToLightClip", eyeToLightClip);
        worldShader_.setFloat("uUseBounce", (bounceActive && useFlashlight) ? 1.f : 0.f);
        worldShader_.setInt("uRoomLightCount", static_cast<int>(activeRoomLights.size()));
        worldShader_.setFloat("uSpecEnabled", graphics_.specularSheen ? 1.f : 0.f);
        worldShader_.setFloat("uCameraLightMode", cameraLightMode ? 1.f : 0.f);
        worldShader_.setFloat("uAlphaOverride", alphaOverride);
        worldShader_.setFloat("uFogEnabled", 1.f);
        float bumpStr = (graphics_.quality == GraphicsQuality::Ultra) ? 1.35f
                      : (graphics_.quality == GraphicsQuality::High)  ? 1.10f
                      : (graphics_.quality == GraphicsQuality::Medium) ? 0.72f : 0.0f;
        worldShader_.setFloat("uBumpStrength", bumpStr);
        if (clipPlaneEye != nullptr) {
            worldShader_.setVec4("uClipPlaneEye", clipPlaneEye[0], clipPlaneEye[1], clipPlaneEye[2], clipPlaneEye[3]);
        } else {
            worldShader_.setVec4("uClipPlaneEye", 0.f, 0.f, 0.f, 1.f);
        }
        if (shadowActive && allowShadow) {
            flashlightShadow_.bindDepthTexture(1);
        }
    };

    static bool s_loggedSteps = false;
    if (!s_loggedSteps) logStage("render3DWorld::flashlight");
    // Part 3: Disconnected camera-space floating flashlight removed!
    // When Hu Tao is loaded, the real 3D flashlight is physically gripped by Hu Tao's actual right hand (renderHuTaoAt).
    if (!cameraLightMode && flashlightModelLoaded_ && !hutaoLoaded_) {
        glPushMatrix();
        glTranslatef(0.22f, -0.18f, -0.36f);
        glRotatef(172.f, 0.f, 1.f, 0.f);
        flashlightModel_.renderProp(1.0f);
        glPopMatrix();
    }

    glLoadMatrixf(camViewMat);

    // Position GL_LIGHT0 in true world space (prevents camera-space wall glare when Flashlight is OFF)
    {
        GLfloat dimPos[] = {15.0f, 3.8f, 18.0f, 1.f};
        glLightfv(GL_LIGHT0, GL_POSITION, dimPos);
    }
    applyRoomLights();

    auto applyWorldBounceLight = [&]() {
        if (bounceActive && useFlashlight) {
            glEnable(GL_LIGHT2);
            float baseStr = (graphics_.quality == GraphicsQuality::Ultra) ? 0.34f : 0.26f;
            float str = baseStr * (cameraLightMode ? li : smoothedBounceStr_);
            GLfloat bPos[] = {bounceHit.x, bounceHit.y, bounceHit.z, 1.f};
            GLfloat bDiff[] = {str, str * 0.93f, str * 0.82f, 1.f};
            GLfloat bSpec[] = {str * 0.30f, str * 0.28f, str * 0.24f, 1.f};
            glLightfv(GL_LIGHT2, GL_POSITION, bPos);
            glLightfv(GL_LIGHT2, GL_DIFFUSE, bDiff);
            glLightfv(GL_LIGHT2, GL_SPECULAR, bSpec);
            glLightf(GL_LIGHT2, GL_CONSTANT_ATTENUATION, 1.00f);
            glLightf(GL_LIGHT2, GL_LINEAR_ATTENUATION, 0.22f);
            glLightf(GL_LIGHT2, GL_QUADRATIC_ATTENUATION, 0.065f);
        } else {
            glDisable(GL_LIGHT2);
        }
    };

    if (!s_loggedSteps) logStage("render3DWorld::world");
#if defined(FNN_ANDROID)
    const bool canReflect = false;
#else
    const bool canReflect = (graphics_.floorReflection > 0) && (window_.getSettings().stencilBits > 0);
#endif
    if (canReflect) {
        // 1. Mark floor pixels in stencil buffer (fixed-function, no shader needed)
        ShaderProgram::unbind();
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glDepthMask(GL_FALSE);
        glEnable(GL_STENCIL_TEST);
        glStencilFunc(GL_ALWAYS, 1, 0xFF);
        glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
        world_.renderFloorOnly(1.0f, false);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthMask(GL_TRUE);

        // 2. Render mirrored reflection across y=0 inside floor stencil
        glStencilFunc(GL_EQUAL, 1, 0xFF);
        glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
        glPushMatrix();
        glScalef(1.f, -1.f, 1.f);
        glFrontFace(GL_CW);
        {
            GLfloat dimPos[] = {15.0f, 3.8f, 18.0f, 1.f};
            glLightfv(GL_LIGHT0, GL_POSITION, dimPos);
        }
        applyRoomLights();
        applyWorldBounceLight();
        bindWorldShaderPass(1.0f, false);
        world_.render3D(elapsed_, musicBox_, useFlashlight, powerOutage_, installedBatteries_, false, graphics_.specularSheen);
        animatronics_.renderAll3D();
        if (cameraLightMode && screen_ == Screen::Playing) {
            renderHuTaoAt({playerPos_.x, 0.f, playerPos_.y}, 180.f - playerYaw_, false, true);
        }
        ShaderProgram::unbind();
        glFrontFace(GL_CCW);
        glPopMatrix();
        glDisable(GL_STENCIL_TEST);

        // Restore upright GL_LIGHT0 & room lights for floor & main world pass
        {
            GLfloat dimPos[] = {15.0f, 3.8f, 18.0f, 1.f};
            glLightfv(GL_LIGHT0, GL_POSITION, dimPos);
        }
        applyRoomLights();

        // 3. Blend waxed floor tiles over reflection (preserving baked Floor AO & receiving real PCF shadows!)
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        float floorAlpha = (graphics_.floorReflection >= 2) ? 0.66f : 0.80f;
        applyWorldBounceLight();
        bindWorldShaderPass(floorAlpha, true);
        world_.renderFloorOnly(floorAlpha, useShader);
        ShaderProgram::unbind();
        glDisable(GL_BLEND);

        // 4. Render normal upright scene above floor + dynamic contact shadows + real PCF shadow map
        bindWorldShaderPass(1.0f, true);
#if defined(FNN_ANDROID)
        const float androidPropDistRefl = (graphics_.quality == GraphicsQuality::Low) ? 15.0f : 22.0f;
        const float androidAnimDistRefl = (graphics_.quality == GraphicsQuality::Low) ? 20.0f : 28.0f;
        world_.render3D(elapsed_, musicBox_, useFlashlight, powerOutage_, installedBatteries_, false, graphics_.specularSheen, &camPos, camYaw, androidPropDistRefl);
#else
        world_.render3D(elapsed_, musicBox_, useFlashlight, powerOutage_, installedBatteries_, false, graphics_.specularSheen);
#endif
        ShaderProgram::unbind();
        if (graphics_.quality >= GraphicsQuality::Medium) {
            animatronics_.renderContactShadows(camPos, useFlashlight, graphics_.quality >= GraphicsQuality::High);
        }
        if (!s_loggedSteps) logStage("render3DWorld::animatronics");
        bindWorldShaderPass(1.0f, true);
#if defined(FNN_ANDROID)
        animatronics_.renderAll3D(&camPos, camYaw, androidAnimDistRefl);
#else
        animatronics_.renderAll3D();
#endif
        if (screen_ == Screen::Playing) {
            if (cameraLightMode) {
                // Part 7 & Part 12: FULL live animated Hu Tao + real hand-held 3D flashlight visible on Security Cameras!
                renderHuTaoAt({playerPos_.x, 0.f, playerPos_.y}, 180.f - playerYaw_, false, true);
            } else {
                // Part 1.1 & Part 2.4: First-Person Hu Tao body (head, neck_collar & right arm hidden; camera-space curled grip arm renders below!)
                // Smoothly shifts back as player looks down & crouches so looking down frames dress, skirt, legs & boots naturally with ZERO neck-stump distortion!
                float rad = playerYaw_ * (kPi / 180.f);
                float lookDownT = std::clamp((-playerPitch_ - 10.f) / 60.f, 0.f, 1.f);
                float fpBack = 0.22f + 0.14f * lookDownT + 0.20f * playerCrouchBlend_;
                renderHuTaoAt({playerPos_.x - std::sin(rad) * fpBack, 0.f, playerPos_.y + std::cos(rad) * fpBack},
                              180.f - playerYaw_, true, false);
            }
        }
        ShaderProgram::unbind();
    } else {
        applyWorldBounceLight();
        bindWorldShaderPass(1.0f, true);
#if defined(FNN_ANDROID)
        const float androidPropDist = (graphics_.quality == GraphicsQuality::Low) ? 15.0f : 22.0f;
        const float androidAnimDist = (graphics_.quality == GraphicsQuality::Low) ? 20.0f : 28.0f;
        world_.render3D(elapsed_, musicBox_, useFlashlight, powerOutage_, installedBatteries_, true, graphics_.specularSheen, &camPos, camYaw, androidPropDist);
#else
        world_.render3D(elapsed_, musicBox_, useFlashlight, powerOutage_, installedBatteries_, true, graphics_.specularSheen);
#endif
        ShaderProgram::unbind();
        if (graphics_.quality >= GraphicsQuality::Medium) {
            animatronics_.renderContactShadows(camPos, useFlashlight, graphics_.quality >= GraphicsQuality::High);
        }
        if (!s_loggedSteps) logStage("render3DWorld::animatronics");
        bindWorldShaderPass(1.0f, true);
#if defined(FNN_ANDROID)
        animatronics_.renderAll3D(&camPos, camYaw, androidAnimDist);
#else
        animatronics_.renderAll3D();
#endif
        if (screen_ == Screen::Playing) {
            if (cameraLightMode) {
                renderHuTaoAt({playerPos_.x, 0.f, playerPos_.y}, 180.f - playerYaw_, false, true);
            } else {
#if defined(FNN_ANDROID)
                // On Android, skip rendering the 86k-triangle FP lower body unless the player is actually looking down
                if (playerPitch_ < -16.f) {
                    float rad = playerYaw_ * (kPi / 180.f);
                    float lookDownT = std::clamp((-playerPitch_ - 10.f) / 60.f, 0.f, 1.f);
                    float fpBack = 0.22f + 0.14f * lookDownT + 0.20f * playerCrouchBlend_;
                    renderHuTaoAt({playerPos_.x - std::sin(rad) * fpBack, 0.f, playerPos_.y + std::cos(rad) * fpBack},
                                  180.f - playerYaw_, true, false);
                }
#else
                float rad = playerYaw_ * (kPi / 180.f);
                float lookDownT = std::clamp((-playerPitch_ - 10.f) / 60.f, 0.f, 1.f);
                float fpBack = 0.22f + 0.14f * lookDownT + 0.20f * playerCrouchBlend_;
                renderHuTaoAt({playerPos_.x - std::sin(rad) * fpBack, 0.f, playerPos_.y + std::cos(rad) * fpBack},
                              180.f - playerYaw_, true, false);
#endif
            }
        }
        ShaderProgram::unbind();
    }

    // Part 6: Real-Time Planar Mirror in Restrooms (works in BOTH First-Person AND CAM 7, zero recursion!)
    if (screen_ == Screen::Playing) {
        renderRestroomMirrorPass(camPos, useFlashlight, useShader, cameraLightMode,
                                 [&]() { applyRoomLights(); applyWorldBounceLight(); },
                                 bindWorldShaderPass);
    }
    if (shadowActive) ShadowMap::unbindDepthTexture(1);
    glDisable(GL_LIGHT2);
    glDisable(GL_LIGHT3);
    glDisable(GL_LIGHT4);
    glDisable(GL_LIGHT5);
    {
        float flYawR = (camYaw + shakeYaw + swayYawDeg) * (3.14159265f / 180.f);
        float flPitchR = (camPitch + shakePitch + swayPitchDeg) * (3.14159265f / 180.f);
        sf::Vector3f flDir{std::sin(flYawR) * std::cos(flPitchR),
                           std::sin(flPitchR),
                           -std::cos(flYawR) * std::cos(flPitchR)};
        world_.renderAtmosphericOverlays(elapsed_, camPos, flDir, useFlashlight, powerOutage_);
    }

    // Part 3: Classic Front-Facing First-Person Flashlight WITH Hu Tao's REAL Textured Gripping Hand & Forearm!
    // Rendered in camera space with compressed near depth range so hand & flashlight NEVER clip through walls or doors!
    if (!cameraLightMode && screen_ == Screen::Playing && hutaoLoaded_) {
        ShaderProgram::unbind();
        const GLboolean fogWas = glIsEnabled(GL_FOG);
        if (fogWas) glDisable(GL_FOG);
        glc::depthRange(0.0f, 0.22f);

        glMatrixMode(GL_MODELVIEW);
        glPushMatrix();
        glLoadIdentity();

        // Dedicated soft camera-space fill light so Hu Tao's sleeve/bracelet/hand & flashlight read crisply in dark rooms
        // (strictly affects this viewmodel pass only; never lights up the room when flashlight is OFF!)
        const float vmFill = useFlashlight ? (0.48f + 0.22f * li) : 0.26f;
        GLfloat vmPos[]  = {0.25f, 0.45f, 0.35f, 1.f};
        GLfloat vmDiff[] = {vmFill, vmFill * 0.96f, vmFill * 0.92f, 1.f};
        GLfloat vmAmb[]  = {vmFill * 0.46f, vmFill * 0.44f, vmFill * 0.48f, 1.f};
        GLfloat vmSpec[] = {0.18f, 0.18f, 0.20f, 1.f};
        glEnable(GL_LIGHT0);
        glLightfv(GL_LIGHT0, GL_POSITION, vmPos);
        glLightfv(GL_LIGHT0, GL_DIFFUSE,  vmDiff);
        glLightfv(GL_LIGHT0, GL_AMBIENT,  vmAmb);
        glLightfv(GL_LIGHT0, GL_SPECULAR, vmSpec);
        glDisable(GL_LIGHT1);

        const float threatInt = animatronics_.evaluateProximityThreat(playerPos_, 10.f, false).intensity;
        const float tremorAmp = (threatInt > 0.50f) ? (0.0024f * threatInt) : 0.f;
        const float trX = std::sin(elapsed_ * 27.f) * tremorAmp;
        const float trY = std::cos(elapsed_ * 31.f) * tremorAmp;

        hutaoModel_.renderFirstPersonRightArm(
            flashlightModelLoaded_ ? &flashlightModel_ : nullptr,
            1.0f,
            headBob_,
            walkBlend_,
            flashlightSwayYaw_,
            flashlightSwayPitch_,
            playerFlashRaiseBlend_,
            playerCrouchBlend_,
            trX,
            trY,
            playerPitch_,
            sprintBlend_,
            elapsed_);

        glPopMatrix();
        glc::depthRange(0.0f, 1.0f);
        if (fogWas) glEnable(GL_FOG);
    }
    if (!s_loggedSteps) { logStage("render3DWorld::done"); s_loggedSteps = true; }

    // Floating dust motes rendered via Vertex Array with distance culling & flashlight-beam illumination
    // (Removed artificial hard-edged volumetric cone polygon so flashlight beam stays 100% clean & natural!)
    {
        glDisable(GL_TEXTURE_2D);
        glDisable(GL_LIGHTING);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glPointSize(2.1f);

        float yr = (camYaw + swayYawDeg) * (kPi / 180.f);
        float pr = (camPitch + swayPitchDeg) * (kPi / 180.f);
        float fx = std::sin(yr) * std::cos(pr);
        float fy = std::sin(pr);
        float fz = -std::cos(yr) * std::cos(pr);

        struct DustVert { float x, y, z, r, g, b, a; };
        std::vector<DustVert> dVerts;
        dVerts.reserve(dust_.size());
        for (const auto& m : dust_) {
            float dx = m.x - camPos.x, dy = m.y - camPos.y, dz = m.z - camPos.z;
            float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 > 16.5f * 16.5f || d2 < 0.35f) continue;
            float d = std::sqrt(d2);
            float inBeam = 0.f;
            if (useFlashlight && d < 11.5f) {
                float dot = (dx * fx + dy * fy + dz * fz) / d;
                inBeam = std::clamp((dot - 0.85f) / 0.13f, 0.f, 1.f) * li * (1.f - d / 12.0f);
            }
            float alpha = (0.10f + inBeam * 0.44f) * (1.f - d / 17.0f);
            dVerts.push_back({m.x, m.y, m.z, 0.68f + inBeam * 0.30f, 0.66f + inBeam * 0.26f, 0.64f + inBeam * 0.16f, alpha});
        }
        if (!dVerts.empty()) {
#if defined(FNN_GLES)
            glBindBuffer(GL_ARRAY_BUFFER, 0);
#endif
            glEnableClientState(GL_VERTEX_ARRAY);
            glEnableClientState(GL_COLOR_ARRAY);
            glVertexPointer(3, GL_FLOAT, sizeof(DustVert), &dVerts[0].x);
            glColorPointer(4, GL_FLOAT, sizeof(DustVert), &dVerts[0].r);
            glDrawArrays(GL_POINTS, 0, static_cast<GLsizei>(dVerts.size()));
            glDisableClientState(GL_COLOR_ARRAY);
            glDisableClientState(GL_VERTEX_ARRAY);
        }

        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    ShaderProgram::unbind();
    glDisable(GL_FOG);
    glDisable(GL_LIGHTING);
    glDisable(GL_LIGHT0);
    glDisable(GL_LIGHT1);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_COLOR_MATERIAL);
    glBindTexture(GL_TEXTURE_2D, 0);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    unbindSfmlGLState();
    window_.popGLStates();
    window_.resetGLStates();
    window_.setView(uiView_);
}

void Game::render() {
#if defined(FNN_MOBILE)
    {
        auto curDraw = getDrawableSize();
        if (curDraw != lastDrawableSize_) {
            setupViewport();
            updateSafeAreaTouchLayout();
        }
    }
#endif
    window_.clear(sf::Color(5, 5, 8));

    if (screen_ == Screen::Splash) {
        renderSplash();
    } else if (screen_ == Screen::MainMenu) {
        renderMainMenu();
    } else if (screen_ == Screen::Chapters) {
        renderChapters();
    } else if (screen_ == Screen::PreNightIntro) {
        renderPreNightIntro();
    } else if (screen_ == Screen::NightIntro) {
        renderNightIntro();
    } else if (screen_ == Screen::Settings) {
        renderSettings();
    } else if (screen_ == Screen::Tutorial) {
        renderTutorial();
    } else if (screen_ == Screen::CustomNight) {
        renderCustomNight();
    } else if (screen_ == Screen::Extras) {
        renderExtras();
    } else if (screen_ == Screen::Playing || screen_ == Screen::Paused) {
        if (cameras_.isOpen()) {
            const auto& node = cameras_.getCurrentNode();
            render3DWorld(node.pos, cameras_.getAnimatedYaw(), node.pitchDeg, 68.f, cameras_.isFlashlightOn() ? 1.0f : 0.0f, true);
            if (fontLoaded_) {
                const auto& doors = world_.getDoors();
                bool lClosed = (!doors.empty() && doors[0].closed && !powerOutage_);
                bool rClosed = (doors.size() > 1 && doors[1].closed && !powerOutage_);
                cameras_.renderOverlay(window_, font_, musicBox_, windingMusicBox_, audio_.isReverseMusicBoxActive(),
                                       animatronics_.isChicaInKitchen(), animatronics_.isChicaReturning(),
                                       animatronics_.getChicaCurrentCamIndex(), animatronics_.getBonnieStage(),
                                       lClosed, rClosed);
            }
        } else {
            float bobY = std::sin(headBob_) * 0.032f * walkBlend_;
            float bobX = std::cos(headBob_ * 0.5f) * 0.018f * walkBlend_;
            float rad = playerYaw_ * (kPi / 180.f);
            float sx = std::cos(rad) * bobX;
            float sz = std::sin(rad) * bobX;
            render3DWorld({playerPos_.x + sx, eyeHeight_ + bobY, playerPos_.y + sz}, playerYaw_, playerPitch_, currentFov_, flashlightIntensity_, false);
            // Smooth procedural radial horror vignette pulsing softly with heartbeat & Freddy warning
            if (vignetteTex_.getSize().x > 0) {
                const auto& dir = animatronics_.getDirector();
                float hb = dir.getHeartbeatIntensity();
                float vig = std::max(0.28f, dir.getVignetteIntensity() + (powerOutage_ ? 0.22f : 0.f));
                float pulse = 0.5f + 0.5f * std::sin(elapsed_ * (4.2f + hb * 7.5f));
                float alphaF = std::clamp(vig + hb * 0.18f * pulse, 0.24f, 0.85f);
                window_.setView(uiView_);
                sf::Sprite vigSp(vignetteTex_);
                vigSp.setPosition({uiLeft_, uiTop_});
                vigSp.setScale({(uiRight_ - uiLeft_) / static_cast<float>(vignetteTex_.getSize().x),
                                (uiBottom_ - uiTop_) / static_cast<float>(vignetteTex_.getSize().y)});
                std::uint8_t vr = static_cast<std::uint8_t>(6 + 18 * hb);
                std::uint8_t vg = 3;
                std::uint8_t vb = 5;
                vigSp.setColor(sf::Color(vr, vg, vb, static_cast<std::uint8_t>(alphaF * 255.f)));
                window_.draw(vigSp);
            }
        }
        renderHUD();

        if (cameras_.isBlackedOut() && fontLoaded_) {
            sf::RectangleShape blk({uiRight_ - uiLeft_, uiBottom_ - uiTop_});
            blk.setPosition({uiLeft_, uiTop_});
            blk.setFillColor(sf::Color(0, 0, 0, 248));
            window_.draw(blk);
            std::ostringstream bs;
            bs << "CAMERA SYSTEM BLACKOUT  -  REBOOTING " << std::fixed << std::setprecision(1) << cameras_.getBlackoutTimer() << "s";
            sf::Text bTxt(monoFont_, bs.str(), 22);
            bTxt.setFillColor(sf::Color(225, 65, 65));
            sf::FloatRect bb = bTxt.getLocalBounds();
            bTxt.setPosition({(1280.f - bb.size.x) * 0.5f, 340.f});
            window_.draw(bTxt);
        }

        if (screen_ == Screen::Paused && fontLoaded_) {
            const bool isTouch = Platform::isTouchControlsEnabled();
            sf::RectangleShape dim({uiRight_ - uiLeft_, uiBottom_ - uiTop_});
            dim.setPosition({uiLeft_, uiTop_});
            dim.setFillColor(sf::Color(4, 5, 8, 205));
            window_.draw(dim);

            sf::RectangleShape card({isTouch ? 520.f : 468.f, isTouch ? 396.f : 356.f});
            card.setPosition({isTouch ? 380.f : 406.f, isTouch ? 158.f : 182.f});
            card.setFillColor(sf::Color(10, 12, 17, 245));
            card.setOutlineThickness(1.5f);
            card.setOutlineColor(sf::Color(145, 32, 40));
            window_.draw(card);

            sf::RectangleShape topAccent({card.getSize().x, 3.f});
            topAccent.setPosition(card.getPosition());
            topAccent.setFillColor(sf::Color(225, 32, 46));
            window_.draw(topAccent);

            sf::Text pTag = makeCrispText(monoFont_, "SYS_INTERRUPT // SHIFT SUSPENDED", isTouch ? 13 : 11);
            pTag.setFillColor(sf::Color(225, 92, 98));
            sf::FloatRect ptg = pTag.getGlobalBounds();
            pTag.setPosition({640.f - ptg.size.x * 0.5f, card.getPosition().y + 20.f});
            window_.draw(pTag);

            sf::Text pTitle = makeCrispText(font_, "SYSTEM PAUSED", isTouch ? 40 : 36);
            pTitle.setFillColor(sf::Color(240, 244, 250));
            sf::FloatRect ptb = pTitle.getGlobalBounds();
            pTitle.setPosition({640.f - ptb.size.x * 0.5f, card.getPosition().y + 44.f});
            window_.draw(pTitle);

            sf::Text pSub = makeCrispText(monoFont_, "NIGHT CLOCK, AI DIRECTOR & AUDIO FROZEN", isTouch ? 13 : 12);
            pSub.setFillColor(sf::Color(135, 146, 164));
            sf::FloatRect psb = pSub.getGlobalBounds();
            pSub.setPosition({640.f - psb.size.x * 0.5f, card.getPosition().y + 98.f});
            window_.draw(pSub);

            sf::RectangleShape div({card.getSize().x - 84.f, 1.f});
            div.setPosition({card.getPosition().x + 42.f, card.getPosition().y + 124.f});
            div.setFillColor(sf::Color(44, 52, 66));
            window_.draw(div);

            auto drawPauseBtn = [&](const sf::FloatRect& r, const std::string& lbl, bool danger, bool hovered) {
                sf::RectangleShape b(r.size);
                b.setPosition(r.position);
                if (danger) {
                    b.setFillColor(hovered ? sf::Color(82, 18, 24, 240) : sf::Color(48, 15, 20, 235));
                    b.setOutlineColor(hovered ? sf::Color(245, 58, 66) : sf::Color(188, 48, 54));
                } else {
                    b.setFillColor(hovered ? sf::Color(26, 32, 44, 245) : sf::Color(18, 22, 32, 240));
                    b.setOutlineColor(hovered ? sf::Color(235, 170, 52) : sf::Color(82, 94, 114));
                }
                b.setOutlineThickness(hovered ? 2.f : 1.5f);
                window_.draw(b);

                if (hovered) {
                    sf::RectangleShape bar({3.5f, r.size.y - 6.f});
                    bar.setPosition({r.position.x + 2.f, r.position.y + 3.f});
                    bar.setFillColor(danger ? sf::Color(245, 48, 56) : sf::Color(245, 175, 48));
                    window_.draw(bar);
                }

                sf::Text t = makeCrispText(monoFont_, lbl, isTouch ? 20 : 15);
                t.setFillColor(danger ? (hovered ? sf::Color(255, 185, 185) : sf::Color(248, 142, 146))
                                      : (hovered ? sf::Color(255, 246, 224) : sf::Color(226, 234, 244)));
                sf::FloatRect tb = t.getGlobalBounds();
                t.setPosition({r.position.x + (r.size.x - tb.size.x) * 0.5f,
                               r.position.y + (r.size.y - tb.size.y) * 0.5f - 2.f});
                window_.draw(t);
            };
            drawPauseBtn(pauseResumeRect_,   isTouch ? "RESUME SHIFT"     : "[ESC]  RESUME SHIFT",       false, pauseHoverIdx_ == 0);
            drawPauseBtn(pauseSettingsRect_, isTouch ? "SETTINGS"         : "[S]    TERMINAL SETTINGS",  false, pauseHoverIdx_ == 1);
            drawPauseBtn(pauseMenuRect_,     isTouch ? "RETURN TO MENU"   : "[Q]    ABORT TO MAIN MENU", true,  pauseHoverIdx_ == 2);

            drawCrtOverlay(32, 135);
        }
    } else if (screen_ == Screen::Jumpscare) {
        window_.pushGLStates();
        unbindSfmlGLState();

        auto sz = getDrawableSize();
        glViewport(0, 0, static_cast<GLsizei>(sz.x), static_cast<GLsizei>(sz.y));
        glClearColor(0.02f, 0.0f, 0.0f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        float progress = 1.f - std::clamp(jumpscareTimer_ / kJumpscareDuration, 0.f, 1.f);
        float impactPunch = 1.f - std::clamp(progress / 0.14f, 0.f, 1.f);
        float jumpFov = 64.f + impactPunch * 15.f;
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        setPerspective(jumpFov, static_cast<float>(sz.x) / std::max(1u, sz.y), 0.08f, 20.f);
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        glEnable(GL_DEPTH_TEST);
        glEnable(GL_TEXTURE_2D);
        glEnable(GL_LIGHTING);
        glEnable(GL_LIGHT0);
        glEnable(GL_COLOR_MATERIAL);
    #if !defined(FNN_GLES)
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
#endif
        GLfloat scAmb[] = {0.18f, 0.10f, 0.10f, 1.f};
        glLightModelfv(GL_LIGHT_MODEL_AMBIENT, scAmb);
        GLfloat scLight[] = {1.0f, 0.55f, 0.48f, 1.f};
        GLfloat scSpec[] = {0.35f, 0.25f, 0.25f, 1.f};
        GLfloat pos[] = {0.f, 0.35f, 1.2f, 1.f};
        glLightfv(GL_LIGHT0, GL_DIFFUSE, scLight);
        glLightfv(GL_LIGHT0, GL_SPECULAR, scSpec);
        glLightfv(GL_LIGHT0, GL_POSITION, pos);
        glLightf(GL_LIGHT0, GL_SPOT_CUTOFF, 180.f);
        GLfloat matSpec[] = {0.25f, 0.22f, 0.22f, 1.f};
        glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, matSpec);
        glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 24.f);

        float sx = static_cast<float>((std::rand() % 100) - 50) * 0.02f;
        float sy = static_cast<float>((std::rand() % 100) - 50) * 0.02f;
        animatronics_.renderKillerJumpscare(killerIdx_, progress, sx, sy);

        glDisable(GL_COLOR_MATERIAL);
        glDisable(GL_LIGHTING);
        glDisable(GL_LIGHT0);
        glDisable(GL_DEPTH_TEST);
        glBindTexture(GL_TEXTURE_2D, 0);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        unbindSfmlGLState();
        window_.popGLStates();
        window_.resetGLStates();
        window_.setView(uiView_);
        if (progress < 0.11f) {
            float flashA = (1.f - progress / 0.11f) * 140.f;
            sf::RectangleShape flash({uiRight_ - uiLeft_, uiBottom_ - uiTop_});
            flash.setPosition({uiLeft_, uiTop_});
            flash.setFillColor(sf::Color(255, 45, 35, static_cast<std::uint8_t>(flashA)));
            window_.draw(flash);
        }
    } else if (screen_ == Screen::SixAMSequence) {
        renderSixAMSequence();
    } else if (screen_ == Screen::Chapter1Ending) {
        renderChapter1Ending();
    } else if (screen_ == Screen::GameOver) {
        int mins = static_cast<int>(nightElapsed_) / 60;
        int secs = static_cast<int>(nightElapsed_) % 60;
        std::ostringstream sumSs;
        std::string hrLbl = (currentHour_ == 0) ? "12 AM" : (std::to_string(currentHour_) + " AM");
        sumSs << "SURVIVED: " << mins << "m " << std::setw(2) << std::setfill('0') << secs
              << "s (" << hrLbl << ")   |   POWER: " << static_cast<int>(battery_) << "%";
        std::vector<std::string> goItems = {sumSs.str(), getDeathTip()};
        renderEndScreen("GAME OVER",
                        "KILLED BY " + killerName_ + (isCustomNight_ ? " (CUSTOM NIGHT)" : (" ON NIGHT " + std::to_string(currentNight_))),
                        goItems);
    } else if (screen_ == Screen::NightCompleted) {
        std::vector<std::string> ncItems;
        renderEndScreen("6:00 AM", "NIGHT " + std::to_string(currentNight_) + " SURVIVED", ncItems);
    } else if (screen_ == Screen::FinalVictory) {
        std::string title = isCustomNight_ ? "6:00 AM - CUSTOM NIGHT CLEARED!" :
                            (currentNight_ == 6 ? "6:00 AM - NIGHT 6 CLEARED!" : "6:00 AM - ALL 5 NIGHTS CLEARED!");
        std::string sub = (currentNight_ == 5 && !isCustomNight_) ? "NIGHT 6 UNLOCKED!" :
                          (currentNight_ == 6 && !isCustomNight_ ? "CUSTOM NIGHT UNLOCKED!" : "YOU SURVIVED FIVE NIGHTS AT NIGHTMARES");
        std::vector<std::string> fvItems = {"PUBLISHED BY TREETIFY STUDIOS"};
        renderEndScreen(title, sub, fvItems);
    }

    if (menuStaticFlash_ > 0.f && staticTex_.getSize().x > 0) {
        window_.setView(uiView_);
        float f = std::clamp(menuStaticFlash_ / 0.14f, 0.f, 1.f);
        sf::Sprite st(staticTex_);
        st.setScale({(uiRight_ - uiLeft_ + 96.f) / std::max(1.f, static_cast<float>(staticTex_.getSize().x)),
                     (uiBottom_ - uiTop_ + 96.f) / std::max(1.f, static_cast<float>(staticTex_.getSize().y))});
        st.setPosition({uiLeft_ + static_cast<float>((std::rand() % 64) - 48), uiTop_ + static_cast<float>((std::rand() % 64) - 48)});
        st.setColor(sf::Color(225, 232, 240, static_cast<std::uint8_t>(f * 165.f)));
        window_.draw(st);
    }

    if (graphics_.showFps && monoLoaded_ && screen_ != Screen::Splash) {
        window_.setView(uiView_);
        sf::Text fpsTxt(monoFont_, "FPS: " + std::to_string(fpsValue_), 14);
        fpsTxt.setFillColor(fpsValue_ >= 55 ? sf::Color(165, 235, 165, 220) : sf::Color(245, 200, 110, 220));
        sf::FloatRect fb = fpsTxt.getLocalBounds();
        float fy = (screen_ == Screen::Playing || screen_ == Screen::Paused) ? 94.f : ((screen_ == Screen::MainMenu) ? 58.f : (uiTop_ + 16.f));
        float fx = (screen_ == Screen::Chapter1Ending) ? (uiRight_ - 36.f - fb.size.x - fb.position.x) : (1244.f - fb.size.x - fb.position.x);
        fpsTxt.setPosition({fx, fy});
        window_.draw(fpsTxt);
    }

    window_.display();
}

void Game::renderSplash() {
    window_.setView(uiView_);
    drawFullScreenBg(sf::Color(4, 3, 5));
    if (!fontLoaded_) return;

    float t = std::clamp(kSplashDuration - splashTimer_, 0.f, kSplashDuration);
    float fadeIn  = std::clamp(t / 0.55f, 0.f, 1.f);
    float fadeOut = std::clamp((kSplashDuration - t) / 0.65f, 0.f, 1.f);
    float env = fadeIn * fadeOut;

    // Two subtle FNAF-style CRT micro-glitch bursts at ~0.95s and ~1.95s
    bool glitchBurst = (t > 0.90f && t < 1.06f) || (t > 1.92f && t < 2.08f);
    float glitchJitterX = glitchBurst ? (std::sin(t * 210.f) * 5.5f) : 0.f;
    float glitchJitterY = glitchBurst ? (std::cos(t * 175.f) * 1.8f) : 0.f;
    float crtFlicker = glitchBurst ? (0.76f + 0.24f * std::sin(t * 140.f)) : (0.96f + 0.04f * std::sin(t * 19.f));
    float masterA = std::clamp(env * crtFlicker, 0.f, 1.f);

    // Subtle crimson ambient CRT glow behind studio title
    if (vignetteTex_.getSize().x > 0) {
        sf::CircleShape glow(290.f);
        glow.setOrigin({290.f, 290.f});
        glow.setPosition({640.f, 340.f});
        glow.setScale({1.65f, 0.42f});
        glow.setFillColor(sf::Color(115, 14, 18, static_cast<std::uint8_t>(masterA * 38.f)));
        window_.draw(glow);
    }

    // Subtle CRT static grain
    if (staticTex_.getSize().x > 0 && staticTex_.getSize().y > 0) {
        sf::Sprite grain(staticTex_);
        grain.setScale({2.2f, 2.2f});
        grain.setPosition({static_cast<float>((std::rand() % 44) - 22), static_cast<float>((std::rand() % 44) - 22)});
        std::uint8_t ga = static_cast<std::uint8_t>(masterA * (glitchBurst ? 46.f : 18.f));
        grain.setColor(sf::Color(255, 255, 255, ga));
        window_.draw(grain);
    }

    // Chromatic ghost layers during brief CRT glitch bursts
    sf::Text mainTitle(font_, "TREETIFY STUDIOS", 56);
    sf::FloatRect tb = mainTitle.getLocalBounds();
    float tx = (1280.f - tb.size.x) * 0.5f - tb.position.x;
    float ty = 294.f - tb.position.y;

    if (glitchBurst) {
        sf::Text redGhost = mainTitle;
        redGhost.setFillColor(sf::Color(235, 32, 42, static_cast<std::uint8_t>(masterA * 145.f)));
        redGhost.setPosition({tx + glitchJitterX * 1.15f + 4.f, ty + glitchJitterY});
        window_.draw(redGhost);

        sf::Text cyanGhost = mainTitle;
        cyanGhost.setFillColor(sf::Color(95, 205, 225, static_cast<std::uint8_t>(masterA * 105.f)));
        cyanGhost.setPosition({tx - glitchJitterX * 0.9f - 3.f, ty - glitchJitterY});
        window_.draw(cyanGhost);
    }

    mainTitle.setFillColor(sf::Color(242, 236, 238, static_cast<std::uint8_t>(masterA * 255.f)));
    mainTitle.setPosition({tx + glitchJitterX * 0.45f, ty});
    window_.draw(mainTitle);

    // Thin crimson accent bar under studio logo
    float barW = 280.f * std::clamp(t / 0.70f, 0.f, 1.f);
    sf::RectangleShape accentBar({barW, 2.f});
    accentBar.setPosition({640.f - barW * 0.5f, 376.f});
    accentBar.setFillColor(sf::Color(195, 34, 40, static_cast<std::uint8_t>(masterA * 220.f)));
    window_.draw(accentBar);

    // Spaced subtitle "P R E S E N T S"
    sf::Text sub(monoFont_, "P R E S E N T S", 17);
    sub.setFillColor(sf::Color(188, 178, 182, static_cast<std::uint8_t>(masterA * 225.f)));
    sf::FloatRect sb = sub.getLocalBounds();
    sub.setPosition({(1280.f - sb.size.x) * 0.5f - sb.position.x, 396.f});
    window_.draw(sub);

    // Brief horizontal VHS tear bars on glitch bursts
    if (glitchBurst) {
        for (int b = 0; b < 3; ++b) {
            float gy = static_cast<float>(250 + (std::rand() % 210));
            float gh = static_cast<float>(2 + (std::rand() % 6));
            sf::RectangleShape bar({uiRight_ - uiLeft_, gh});
            bar.setPosition({uiLeft_, gy});
            bar.setFillColor(sf::Color(225, 210, 215, static_cast<std::uint8_t>(masterA * 52.f)));
            window_.draw(bar);
        }
    }

    // Fine CRT scanlines + radial edge vignette spanning 100% edge-to-edge
    drawCrtOverlay(44, 175);
}

void Game::renderNightIntro() {
    window_.setView(uiView_);
    drawFullScreenBg(sf::Color(0, 0, 0));
    if (!fontLoaded_) return;

    float t = kNightIntroDuration - nightIntroTimer_;
    float alpha = 1.f;
    if (t < 0.50f) alpha = t / 0.50f;
    else if (t > 2.30f) alpha = std::max(0.f, (kNightIntroDuration - t) / 0.70f);
    std::uint8_t a = static_cast<std::uint8_t>(std::clamp(alpha, 0.f, 1.f) * 255.f);

    sf::Text timeTxt(monoFont_, "12:00 AM", 42);
    timeTxt.setFillColor(sf::Color(245, 245, 245, a));
    sf::FloatRect tb = timeTxt.getLocalBounds();
    timeTxt.setPosition({(1280.f - tb.size.x) * 0.5f, 275.f});
    window_.draw(timeTxt);

    std::string nightLabel = pendingCustom_ ? "CUSTOM NIGHT" : ("NIGHT " + std::to_string(pendingNight_));
    sf::Text nightTxt(monoFont_, nightLabel, 46);
    nightTxt.setFillColor(sf::Color(245, 245, 245, a));
    sf::FloatRect nb = nightTxt.getLocalBounds();
    nightTxt.setPosition({(1280.f - nb.size.x) * 0.5f, 345.f});
    window_.draw(nightTxt);
}

void Game::renderSixAMSequence() {
    window_.setView(uiView_);
    drawFullScreenBg(sf::Color(0, 0, 0));
    if (!fontLoaded_) return;

    float alpha = 1.f;
    if (victoryTimer_ < 0.4f) alpha = victoryTimer_ / 0.4f;
    else if (victoryTimer_ > 9.2f) alpha = std::max(0.f, 1.f - (victoryTimer_ - 9.2f) / 1.8f);
    std::uint8_t a = static_cast<std::uint8_t>(std::clamp(alpha, 0.f, 1.f) * 255.f);

    float scrollT = std::clamp((victoryTimer_ - 2.2f) / 2.2f, 0.f, 1.f);
    float smoothT = scrollT * scrollT * (3.f - 2.f * scrollT);
    float digitOffset = smoothT * 96.f;

    const float baseY = 310.f;
    const float digitX = 535.f;
    const float amX = 615.f;

    sf::Text t5(monoFont_, "5", 76);
    t5.setFillColor(sf::Color(255, 255, 255, a));
    t5.setPosition({digitX, baseY - digitOffset});

    sf::Text t6(monoFont_, "6", 76);
    t6.setFillColor(sf::Color(255, 255, 255, a));
    t6.setPosition({digitX, baseY + 96.f - digitOffset});

    if (victoryTimer_ < 4.4f) window_.draw(t5);
    if (victoryTimer_ >= 2.2f) window_.draw(t6);

    sf::RectangleShape maskTop({140.f, 120.f});
    maskTop.setPosition({digitX - 20.f, baseY - 115.f});
    maskTop.setFillColor(sf::Color(0, 0, 0));
    window_.draw(maskTop);

    sf::RectangleShape maskBot({140.f, 120.f});
    maskBot.setPosition({digitX - 20.f, baseY + 92.f});
    maskBot.setFillColor(sf::Color(0, 0, 0));
    window_.draw(maskBot);

    sf::Text tAm(monoFont_, "AM", 76);
    tAm.setFillColor(sf::Color(255, 255, 255, a));
    tAm.setPosition({amX, baseY});
    window_.draw(tAm);

    // Night 5 glitch distortion right before Chapter 1 Ending Breach!
    if (!isCustomNight_ && currentNight_ == 5 && victoryTimer_ >= 4.55f) {
        float gt = (victoryTimer_ - 4.55f);
        float jx = std::sin(gt * 92.f) * 14.f;
        float jy = std::cos(gt * 77.f) * 8.f;

        sf::RectangleShape flash({uiRight_ - uiLeft_, uiBottom_ - uiTop_});
        flash.setPosition({uiLeft_, uiTop_});
        flash.setFillColor(sf::Color(150, 10, 16, static_cast<std::uint8_t>(std::min(180.f, gt * 190.f))));
        window_.draw(flash);

        sf::Text err = makeCrispText(monoFont_, "ERR // SYSTEM MALFUNCTION - CONTAINMENT BREACH", 24);
        err.setFillColor(sf::Color(255, 72, 78));
        sf::FloatRect eb = err.getGlobalBounds();
        err.setPosition({640.f - eb.size.x * 0.5f + jx, 425.f + jy});
        window_.draw(err);
    }
}

void Game::triggerDevSkipTo6AM() {
    if (screen_ != Screen::Playing) return;
    cameras_.close();
    resetTouchState();
    powerOutage_ = false;
    nightClockState_ = NightClockState::NormalGameplay;
    nightElapsed_ = kSecondsPerHour * 6.0f;
    currentHour_ = 6;

    audio_.stopCameraAmbience();
    audio_.stopDoorSounds();
    audio_.stopLoopingEntitySounds();
    audio_.stopMusicBox();
    audio_.stopAmbient();
    audio_.setPowerOutageAudioMode(false);
    audio_.playWinChime();

    if (!isCustomNight_) {
        if (currentNight_ < 5) {
            highestUnlockedNight_ = std::max(highestUnlockedNight_, currentNight_ + 1);
        } else if (currentNight_ == 5) {
            night5Completed_ = true;
            highestUnlockedNight_ = std::max(highestUnlockedNight_, 6);
        } else if (currentNight_ == 6) {
            night6Completed_ = true;
        }
        savedReserveBatteries_ = std::clamp(reserveBatteries_, 0, 99);
        saveProgress();
    } else {
        if (customDiff_.freddy == 20 && customDiff_.bonnie == 20 &&
            customDiff_.chica == 20 && customDiff_.foxy == 20) {
            custom2020Completed_ = true;
            saveProgress();
        }
    }
    victoryTimer_ = 0.f;
    screen_ = Screen::SixAMSequence;
    setMouseLocked(false);
}

void Game::startChapter1Ending() {
#if defined(FNN_ANDROID)
    // Lazy-load Chapter 1 Ending models on Android to save ~100MB+ RAM during Nights 1-5
    if (!fredbearLoaded_) {
        fredbearLoaded_ = fredbearModel_.loadFromFile(Platform::assetPath("assets/models/props/fredbear.obj"));
    }
    if (!ventPackLoaded_) {
        bool v1 = vent4mModel_.loadFromFile(Platform::assetPath("assets/models/props/vent_4m.obj"));
        bool v2 = vent2mModel_.loadFromFile(Platform::assetPath("assets/models/props/vent_2m.obj"));
        bool v3 = ventCornerModel_.loadFromFile(Platform::assetPath("assets/models/props/vent_corner.obj"));
        bool v4 = ventGrateModel_.loadFromFile(Platform::assetPath("assets/models/props/vent_grate.obj"));
        bool v5 = ventFanModel_.loadFromFile(Platform::assetPath("assets/models/props/vent_fan.obj"));
        ventPackLoaded_ = v1 && v2 && v3 && v4 && v5;
    }
    if (!forestTreesLoaded_[0]) forestTreesLoaded_[0] = forestTreeModels_[0].loadFromFile(Platform::assetPath("assets/models/props/tree_large_a.obj"));
    if (!forestTreesLoaded_[1]) forestTreesLoaded_[1] = forestTreeModels_[1].loadFromFile(Platform::assetPath("assets/models/props/tree_large_b.obj"));
    if (!forestTreesLoaded_[2]) forestTreesLoaded_[2] = forestTreeModels_[2].loadFromFile(Platform::assetPath("assets/models/props/tree_med_a.obj"));
    if (!forestTreesLoaded_[3]) forestTreesLoaded_[3] = forestTreeModels_[3].loadFromFile(Platform::assetPath("assets/models/props/tree_bush.obj"));
#endif
    screen_ = Screen::Chapter1Ending;
    endingPhase_ = 0;
    endingTimer_ = 0.f;
    endingPhaseTimer_ = 0.f;
    endingProgress_ = 0.f;
    endingChaserDist_ = 7.5f;
    endingYaw_ = 0.f;
    endingPitch_ = 0.f;
    endingBob_ = 0.f;
    endingFlashIntensity_ = 1.f;
    endingFadeAlpha_ = 0.f;
    endingVentBangDone_ = false;
    endingWoodsTwigDone_ = false;
    endingStalkerFlashDone_ = false;
    endingTouchForward_ = false;
    endingFlashlightOn_ = true;
    endingBreachCut_ = 0;
    endingDragZ_ = 0.f;
    endingFreddyCaptureT_ = 0.f;
    endingFredbearGlimpseShown_ = false;
    endingFredbearGlimpseGone_ = false;
    endingFredbearGlimpseTimer_ = 0.f;
    endingFredbearGlimpseZ_ = -14.5f;
    endingTeleportFlashTimer_ = 0.f;
    endingFredbearTriggered_ = false;
    endingFredbearLaughPlayed_ = false;
    endingCompleteTriggered_ = false;
    endingFredbearTimer_ = 0.f;
    endingCamRollDeg_ = 0.f;
    endingCamLowerY_ = 0.f;
    endingVignetteExtra_ = 0.f;
    ventState_ = VentState::OutsideVent;

    cameras_.close();
    resetTouchState();
    for (auto& d : world_.getDoors()) {
        d.closed = false;
        d.state = DoorState::Open;
        d.anim = 0.f;
    }

    audio_.stopCameraAmbience();
    audio_.stopDoorSounds();
    audio_.stopLoopingEntitySounds();
    audio_.stopMusicBox();
    audio_.stopAmbient();
    audio_.stopVentCrawlAudio();
    audio_.stopForestAmbience();
    audio_.stopFredbearLaugh();
    audio_.playCamSwitch();
    audio_.playFreddyLaugh3D({16.0f, 2.4f, 4.0f}, 0.88f);
    triggerCameraShake(0.35f, 1.2f);
    setMouseLocked(!Platform::isTouchControlsEnabled());
}

void Game::evaluateVentSpline(float progress01, sf::Vector3f& outPos, float& outPathYawDeg) const {
    // Real modular Poppy Playtime Vent layout:
    // Leg 1 (straight -Z): z = +1.20 -> -12.00 (length 13.20m, x = 0.0, yaw = 0 deg)
    // 90-deg Right Corner (vent_corner at (0, 0, -12.61), rotY = -90 deg -> open +Z & +X):
    //   Quarter-circle center = (+0.61, -12.00), radius = 0.61m (arc length = 0.958m, yaw = 0 -> +90 deg)
    // Leg 2 (straight +X): x = +0.61 -> +10.20 (length 9.59m, z = -12.61, yaw = +90 deg)
    constexpr float kL1 = 13.20f;
    constexpr float kR  = 0.61f;
    constexpr float kArc = kR * (kPi * 0.5f);
    constexpr float kL2 = 9.59f;
    constexpr float kTotal = kL1 + kArc + kL2;

    float s = std::clamp(progress01, 0.f, 1.f) * kTotal;
    // Smooth crawl eye height (drops gently on entry, lifts slightly on exit; comfortably inside 1.40m vent!)
    float eyeY = 0.60f;
    if (progress01 < 0.06f) {
        float u = progress01 / 0.06f;
        eyeY = 0.92f - 0.32f * (u * u * (3.f - 2.f * u));
    } else if (progress01 > 0.94f) {
        float u = (progress01 - 0.94f) / 0.06f;
        eyeY = 0.60f + 0.30f * (u * u * (3.f - 2.f * u));
    }

    if (s <= kL1) {
        outPos = {0.f, eyeY, 1.20f - s};
        outPathYawDeg = 0.f;
    } else if (s <= kL1 + kArc) {
        float u = (s - kL1) / kArc; // 0..1 along 90-degree right turn
        float ang = u * (kPi * 0.5f);
        outPos = {kR * (1.f - std::cos(ang)), eyeY, -12.00f - kR * std::sin(ang)};
        outPathYawDeg = u * 90.f;
    } else {
        float d2 = s - (kL1 + kArc);
        outPos = {kR + d2, eyeY, -12.61f};
        outPathYawDeg = 90.f;
    }
}

void Game::updateChapter1Ending(float dt) {
    endingTimer_ += dt;
    endingPhaseTimer_ += dt;
    if (cameraShakeTimer_ > 0.f) {
        cameraShakeTimer_ = std::max(0.f, cameraShakeTimer_ - dt);
    }

    // Lock ALL gameplay/camera inputs during PLAYER_CAPTURED (Phase 5), Final Fredbear Cinematic, and Complete Card (Phase 4)
    const bool inputsLocked = (endingPhase_ >= 4) || (endingPhase_ == 3 && endingFredbearTriggered_);
    if (!inputsLocked && (endingPhase_ > 0 || endingBreachCut_ == 4) && mouseLocked_ && window_.hasFocus()) {
        sf::Vector2i center(static_cast<int>(window_.getSize().x / 2), static_cast<int>(window_.getSize().y / 2));
        sf::Vector2i mpos = sf::Mouse::getPosition(window_);
        sf::Vector2i delta = mpos - center;
        if (delta.x != 0 || delta.y != 0) {
            endingYaw_ += static_cast<float>(delta.x) * mouseSens_;
            if (endingPhase_ == 2) {
                // In Vent: allow looking forward, slight side glances, or glancing back — smoothly clamped so camera never clips vent walls
                endingYaw_ = std::clamp(endingYaw_, -165.f, 165.f);
            } else {
                while (endingYaw_ > 180.f) endingYaw_ -= 360.f;
                while (endingYaw_ < -180.f) endingYaw_ += 360.f;
            }
            float pitchLim = (endingPhase_ == 2) ? 34.f : 68.f;
            endingPitch_ = std::clamp(endingPitch_ - static_cast<float>(delta.y) * mouseSens_, -pitchLim, pitchLim);
            sf::Mouse::setPosition(center, window_);
        }
    }

    bool moveFwd = !inputsLocked &&
                   (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::W) ||
                    sf::Keyboard::isKeyPressed(sf::Keyboard::Key::Up) ||
                    endingTouchForward_);

    if (endingPhase_ == 0) {
        // Phase 0: 5-Cut CCTV Breach Sequence (~12.6s total) showing each animatronic leave its room -> converge on Office!
        ventState_ = VentState::OutsideVent;
        audio_.updateVentCrawlAudio(false, false);
        audio_.setForestAmbienceActive(false);

        int newCut = (endingPhaseTimer_ < 2.4f) ? 0
                   : (endingPhaseTimer_ < 4.8f) ? 1
                   : (endingPhaseTimer_ < 7.2f) ? 2
                   : (endingPhaseTimer_ < 9.6f) ? 3 : 4;
        if (newCut != endingBreachCut_) {
            endingBreachCut_ = newCut;
            if (newCut <= 3) {
                audio_.playCamSwitch();
                triggerCameraShake(0.22f, 0.9f);
                if (newCut == 3) {
                    audio_.play("door_slam", AudioBus::SFX, 86.f, 0.95f);
                    audio_.play("foxy_running", AudioBus::Animatronic, 92.f, 1.05f);
                }
            } else {
                audio_.play("door_slam", AudioBus::SFX, 96.f, 0.72f);
                audio_.playFreddyLaugh3D({15.0f, 2.2f, 25.0f}, 0.84f);
                triggerCameraShake(0.55f, 1.8f);
                endingYaw_ = 0.f;
                endingPitch_ = 0.f;
            }
        }
        if (endingBreachCut_ < 3) {
            world_.update(dt, 1, false, false);
        } else {
            world_.update(dt * 3.4f, 4, false, false);
        }
        audio_.setListener({15.0f, 1.62f, 28.3f}, endingYaw_);
        audio_.updateHeartbeat(0.55f + static_cast<float>(endingBreachCut_) * 0.10f, true, endingBreachCut_ >= 4);
        audio_.updateTenseBreathing(0.50f + static_cast<float>(endingBreachCut_) * 0.10f, true, dt, endingBreachCut_ >= 4);
        audio_.updatePlayerFootsteps(false, false, false, false);
        endingFlashIntensity_ = 0.f;
        if (endingPhaseTimer_ >= 12.6f) {
            endingPhase_ = 1;
            endingPhaseTimer_ = 0.f;
            endingProgress_ = 0.f;
            endingChaserDist_ = 6.2f;
            endingYaw_ = 0.f;
            endingPitch_ = 0.f;
            endingFlashlightOn_ = true;
            audio_.play("door_slam", AudioBus::SFX, 90.f, 0.88f);
            triggerCameraShake(0.30f, 1.2f);
        }
    } else if (endingPhase_ == 1) {
        // Phase 1: Interactive Sprint down Emergency Corridor (NO flashlight! Stop running -> Synchronized Freddy Capture!)
        ventState_ = VentState::OutsideVent;
        audio_.updateVentCrawlAudio(false, false);
        audio_.setForestAmbienceActive(false);
        audio_.setListener({0.f, 1.62f, -endingProgress_ * 22.f}, endingYaw_);
        audio_.updateHeartbeat(0.95f, true, true);
        audio_.updateTenseBreathing(0.95f, true, dt, true);
        audio_.updatePlayerFootsteps(true, moveFwd, true, false);
        updatePlayerAnimation(dt, moveFwd, true, false);

        if (moveFwd) {
            endingProgress_ += dt * 0.138f;
            endingBob_ += dt * 15.2f;
            endingChaserDist_ = std::min(6.4f, endingChaserDist_ + dt * 0.18f);
        } else {
            endingChaserDist_ -= dt * 2.55f;
            if (endingChaserDist_ <= 3.6f) {
                triggerCameraShake(0.12f, 0.85f);
            }
            if (endingChaserDist_ <= 1.95f) {
                // PART 1: Enter PLAYER_CAPTURED — synchronized Freddy approach, arm-grab, and struggle pull!
                endingPhase_ = 5;
                endingPhaseTimer_ = 0.f;
                endingFreddyCaptureT_ = 0.f;
                endingDragZ_ = -endingProgress_ * 22.f;
                endingFadeAlpha_ = 0.f;
                playerAnimState_ = PlayerAnimState::Captured;
                audio_.updatePlayerFootsteps(false, false, false, false);
                audio_.playFreddyLaugh3D({0.f, 2.2f, endingDragZ_ + 1.8f}, 0.86f);
                audio_.play("door_slam", AudioBus::SFX, 96.f, 0.72f);
                triggerCameraShake(0.55f, 1.6f);
                return;
            }
        }
        endingFlashIntensity_ = 0.f;

        if (endingProgress_ >= 1.0f) {
            endingPhase_ = 2;
            endingPhaseTimer_ = 0.f;
            endingProgress_ = 0.f;
            endingYaw_ = 0.f;
            endingPitch_ = 0.f;
            endingVentBangDone_ = false;
            endingFlashlightOn_ = true;
            ventState_ = VentState::EnteringVent;
            playerAnimState_ = PlayerAnimState::EnterVent;
            audio_.updatePlayerFootsteps(false, false, false, false);
            audio_.play("door_slam", AudioBus::SFX, 94.f, 1.12f);
            triggerCameraShake(0.32f, 1.5f);
        }
    } else if (endingPhase_ == 2) {
        // PART 6 + PART 4: Modular Poppy Playtime Vent System (Straight + 90-deg Corner + Fan + Grates) + Confirmed vent_crawl.wav!
        if (moveFwd) {
            endingProgress_ = std::min(1.0f, endingProgress_ + dt * 0.082f);
            endingBob_ += dt * 6.8f;
        }

        if (endingProgress_ < 0.06f) {
            ventState_ = VentState::EnteringVent;
            playerAnimState_ = PlayerAnimState::EnterVent;
        } else if (endingProgress_ > 0.93f) {
            ventState_ = VentState::ExitingVent;
            playerAnimState_ = PlayerAnimState::ExitVent;
        } else if (moveFwd) {
            ventState_ = VentState::Crawling;
            playerAnimState_ = PlayerAnimState::VentCrawl;
        } else {
            ventState_ = VentState::StoppedInVent;
            playerAnimState_ = PlayerAnimState::CrouchIdle;
        }

        sf::Vector3f vPos;
        float pathYaw = 0.f;
        evaluateVentSpline(endingProgress_, vPos, pathYaw);
        audio_.setListener(vPos, pathYaw + endingYaw_);
        audio_.updateHeartbeat(0.82f, true, true);
        audio_.updateTenseBreathing(0.86f, true, dt, true);
        audio_.updatePlayerFootsteps(false, false, false, false); // Disable upright footsteps inside Vent!
        // Confirmed vent_crawl.wav plays ONLY while moving/crawling inside the Vent!
        const bool isActivelyCrawling = moveFwd && (ventState_ == VentState::Crawling ||
                                                    ventState_ == VentState::EnteringVent ||
                                                    ventState_ == VentState::ExitingVent);
        audio_.updateVentCrawlAudio(true, isActivelyCrawling);
        audio_.setForestAmbienceActive(false);

        if (!endingVentBangDone_ && endingProgress_ >= 0.42f) {
            endingVentBangDone_ = true;
            audio_.play3D("door_slam", AudioBus::Animatronic, {vPos.x, 0.55f, vPos.z + 4.5f}, 100.f, 0.72f);
            audio_.playFreddyLaugh3D({vPos.x, 0.65f, vPos.z + 5.0f}, 0.88f);
            triggerCameraShake(0.45f, 1.9f);
        }
        float flicker = 0.5f + 0.5f * std::sin(endingTimer_ * 30.f) * std::cos(endingTimer_ * 19.f);
        float rawFlash = (endingVentBangDone_ && endingProgress_ < 0.58f)
                       ? (0.34f + 0.66f * flicker)
                       : (0.88f + 0.12f * std::sin(endingTimer_ * 14.f));
        endingFlashIntensity_ = endingFlashlightOn_ ? rawFlash : 0.f;

        if (endingProgress_ >= 1.0f) {
            // Clean Vent exit: stop vent_crawl.wav immediately, transition to Dark Woods + forest_night.wav!
            ventState_ = VentState::OutsideVent;
            audio_.stopVentCrawlAudio();
            endingPhase_ = 3;
            endingPhaseTimer_ = 0.f;
            endingProgress_ = 0.f;
            endingYaw_ = 0.f;
            endingPitch_ = 0.f;
            endingWoodsTwigDone_ = false;
            endingStalkerFlashDone_ = false;
            endingFredbearGlimpseShown_ = false;
            endingFredbearGlimpseGone_ = false;
            endingFredbearGlimpseTimer_ = 0.f;
            endingFredbearGlimpseZ_ = -14.5f;
            endingTeleportFlashTimer_ = 0.f;
            endingFredbearTriggered_ = false;
            endingFredbearLaughPlayed_ = false;
            endingCompleteTriggered_ = false;
            endingFredbearTimer_ = 0.f;
            endingCamRollDeg_ = 0.f;
            endingCamLowerY_ = 0.f;
            endingVignetteExtra_ = 0.f;
            endingFlashlightOn_ = true;
            audio_.stopFreddyLaugh();
            audio_.play("door_slam", AudioBus::SFX, 95.f, 0.92f);
            audio_.setForestAmbienceActive(true);
            triggerCameraShake(0.36f, 1.5f);
        }
    } else if (endingPhase_ == 3) {
        // PART 5 + PART 7 + PART 8: Realistic Trees Dark Woods + Confirmed forest_night.wav + Nightmare Fredbear Final Cinematic!
        ventState_ = VentState::OutsideVent;
        audio_.updateVentCrawlAudio(false, false);

        float woodZ = -endingProgress_ * 26.f;
        audio_.setListener({0.f, std::max(0.55f, 1.62f - endingCamLowerY_), woodZ}, endingYaw_);

        if (!endingFredbearTriggered_) {
            audio_.setForestAmbienceActive(true);
            audio_.updateHeartbeat(0.45f + endingProgress_ * 0.48f, true, endingProgress_ > 0.68f);
            audio_.updateTenseBreathing(0.62f, true, dt, false);
            audio_.updatePlayerFootsteps(true, moveFwd, false, false);
            updatePlayerAnimation(dt, moveFwd, false, false);

            if (moveFwd && endingProgress_ < 0.80f) {
                endingProgress_ += dt * 0.082f;
                endingBob_ += dt * 7.4f;
            }
            if (endingTeleportFlashTimer_ > 0.f) {
                endingTeleportFlashTimer_ = std::max(0.f, endingTeleportFlashTimer_ - dt);
            }

            // Early Woods Teleport Scare:
            // 1) At progress >= 0.20, Fredbear briefly manifests between the trees ahead-right with glowing red eyes
            // 2) Stares dead still for ~1.15s, then a sharp 0.26s flashlight glitch/blackout hits -> he TELEPORTS AWAY completely!
            // 3) Quiet dread walk deeper into the woods until progress >= 0.80, when he TELEPORTS BACK right in front of you!
            if (!endingFredbearGlimpseShown_ && endingProgress_ >= 0.20f) {
                endingFredbearGlimpseShown_ = true;
                endingFredbearGlimpseTimer_ = 0.f;
                endingFredbearGlimpseZ_ = woodZ - 11.2f;
                endingTeleportFlashTimer_ = 0.16f;
                endingWoodsTwigDone_ = true;
                audio_.play3D("heavy_walking", AudioBus::Animatronic, {3.8f, 1.4f, endingFredbearGlimpseZ_}, 94.f, 0.72f);
                triggerCameraShake(0.18f, 0.75f);
            }
            if (endingFredbearGlimpseShown_ && !endingFredbearGlimpseGone_) {
                endingFredbearGlimpseTimer_ += dt;
                if (endingFredbearGlimpseTimer_ >= 1.15f) {
                    // Instant teleport vanish during split-second flashlight blackout!
                    endingFredbearGlimpseGone_ = true;
                    endingTeleportFlashTimer_ = 0.28f;
                    audio_.play("cam_static", AudioBus::SFX, 72.f, 0.82f);
                    audio_.playFlashlightToggle(false, 74.f);
                    triggerCameraShake(0.22f, 1.0f);
                }
            }

            // Flashlight intensity with crisp blackout/flicker during Fredbear teleport-out & teleport-back!
            if (!endingFlashlightOn_) {
                endingFlashIntensity_ = 0.f;
            } else if (endingTeleportFlashTimer_ > 0.06f) {
                endingFlashIntensity_ = (std::sin(endingTimer_ * 88.f) > 0.55f) ? 0.24f : 0.0f;
            } else {
                endingFlashIntensity_ = 0.94f + 0.06f * std::sin(endingTimer_ * 12.f);
            }

            if (endingProgress_ >= 0.80f) {
                // Sharp teleport-back flicker -> Lock inputs and launch continuous Nightmare Fredbear Final Cinematic!
                endingFredbearTriggered_ = true;
                endingStalkerFlashDone_ = true;
                endingFredbearTimer_ = 0.f;
                endingTeleportFlashTimer_ = 0.24f;
                endingFredbearLaughPlayed_ = false;
                endingFlashlightOn_ = true;
                playerAnimState_ = PlayerAnimState::CinematicReaction;
                audio_.updatePlayerFootsteps(false, false, false, false);
                audio_.play("cam_static", AudioBus::SFX, 82.f, 0.72f);
                triggerCameraShake(0.32f, 1.35f);
            }
        } else {
            // CONTINUOUS NIGHTMARE FREDBEAR FINAL CINEMATIC (0.0s .. 7.1s):
            // 0.0..1.6s: Emerges ahead, RED EYES ignite inside sockets, 3D spatial fredbear_laugh.wav plays!
            // 1.6..3.4s: Heavy ominous advance straight toward player
            // 3.4..4.35s: Anticipation wind-up + right-arm claw swipe toward face (clean arc, zero camera clipping!)
            // 4.35..5.85s: Hu Tao staggers / loses balance -> smooth camera tilt & drop -> progressive vignette darkening
            // 5.85..7.05s: Smooth fade to pure black -> single Chapter 1 Complete trigger!
            endingFredbearTimer_ += dt;
            const float ft = endingFredbearTimer_;
            audio_.updatePlayerFootsteps(false, false, false, false);
            audio_.updateHeartbeat(0.92f, ft < 6.0f, true);
            audio_.updateTenseBreathing(0.95f, ft < 5.6f, dt, true);
            audio_.setForestAmbienceActive(ft < 5.4f);

            // Compute live Fredbear world Z so 3D spatial laugh follows his massive towering body accurately
            float advT = std::clamp((ft - 1.55f) / 1.85f, 0.f, 1.f);
            float advSmooth = advT * advT * (3.f - 2.f * advT);
            float fbZ = woodZ - (6.8f - advSmooth * 4.22f); // 6.8m -> 2.58m safe clearance for 4.00m tall Fredbear!

            // Smoothly guide camera upward to lock onto towering Nightmare Fredbear's glowing red eyes
            if (ft < 4.05f) {
                endingYaw_ += (0.f - endingYaw_) * std::min(1.f, dt * 4.5f);
                float targetPitch = (ft < 1.55f) ? 8.5f : (8.5f + advSmooth * 15.0f);
                endingPitch_ += (targetPitch - endingPitch_) * std::min(1.f, dt * 4.0f);
            }

            // Trigger confirmed 3D spatial MONO fredbear_laugh.wav ONCE as Fredbear's red eyes ignite!
            if (!endingFredbearLaughPlayed_ && ft >= 0.35f) {
                endingFredbearLaughPlayed_ = true;
                audio_.playFredbearLaugh3D({0.f, 3.30f, fbZ}, 0.94f);
            }
            audio_.updateFredbearLaughPos({0.f, 3.30f, fbZ});

            // Impact hit cue at exact moment Fredbear's claw swipe passes across face (ft == 4.18s)
            if (ft >= 4.18f && ft - dt < 4.18f) {
                audio_.play("door_slam", AudioBus::Animatronic, 98.f, 0.62f);
                audio_.playFlashlightToggle(false, 92.f);
                triggerCameraShake(0.65f, 3.0f);
                Platform::triggerHaptic(HapticKind::Heavy);
            }

            if (endingTeleportFlashTimer_ > 0.f) {
                endingTeleportFlashTimer_ = std::max(0.f, endingTeleportFlashTimer_ - dt);
            }
            if (ft < 0.24f) {
                // Sharp teleport-back blackout/glitch blink as Nightmare Fredbear materializes ahead!
                endingFlashIntensity_ = (std::sin(ft * 90.f) > 0.55f) ? 0.28f : 0.0f;
            } else if (ft < 4.18f) {
                // Ominous flashlight flicker keeping Nightmare Fredbear & glowing red eyes clearly visible!
                float flick = (ft > 2.8f && std::sin(ft * 34.f) > 0.62f) ? 0.55f : 1.0f;
                endingFlashIntensity_ = flick;
            } else {
                // Post-swipe reaction: flashlight drops out, Hu Tao staggers, camera tilts & lowers smoothly, vision darkens!
                endingFlashIntensity_ = std::max(0.f, 1.f - (ft - 4.18f) * 3.2f);
                float stagT = std::clamp((ft - 4.18f) / 1.55f, 0.f, 1.f);
                float stagEase = 1.f - (1.f - stagT) * (1.f - stagT);
                endingCamRollDeg_ = 26.f * stagEase + std::sin(ft * 6.5f) * 3.5f * (1.f - stagT);
                endingCamLowerY_  = 1.24f * stagEase; // 2.00m -> 0.76m smooth collapse!
                endingYaw_   += dt * 16.f * (1.f - stagT * 0.6f);
                endingPitch_ += (-24.f - endingPitch_) * std::min(1.f, dt * 2.6f);
                endingVignetteExtra_ = std::clamp((ft - 4.18f) / 1.45f, 0.f, 1.f);
            }

            if (ft >= 5.75f) {
                endingFadeAlpha_ = std::clamp((ft - 5.75f) / 1.15f, 0.f, 1.f);
            }
            if (ft >= 7.05f && !endingCompleteTriggered_) {
                // Single guaranteed Chapter 1 Complete trigger!
                endingCompleteTriggered_ = true;
                endingPhase_ = 4;
                endingPhaseTimer_ = 0.f;
                endingFadeAlpha_ = 1.f;
                audio_.stopLoopingEntitySounds();
                audio_.stopForestAmbience();
                audio_.stopFredbearLaugh();
                audio_.stopVentCrawlAudio();
                audio_.stopAmbient();
                audio_.updatePlayerFootsteps(false, false, false, false);
                audio_.updateHeartbeat(0.f, false, false);
                audio_.updateTenseBreathing(0.f, false, 0.016f, false);
                setMouseLocked(false);
            }
        }
    } else if (endingPhase_ == 4) {
        audio_.updatePlayerFootsteps(false, false, false, false);
        audio_.updateVentCrawlAudio(false, false);
        audio_.setForestAmbienceActive(false);
    } else if (endingPhase_ == 5) {
        // PART 1: PLAYER_CAPTURED — Synchronized Freddy Approach -> Reach & Shoulder Grab -> Struggle Pull!
        endingFreddyCaptureT_ += dt;
        const float ct = endingFreddyCaptureT_;
        audio_.updatePlayerFootsteps(false, false, false, false);
        audio_.updateVentCrawlAudio(false, false);
        audio_.setForestAmbienceActive(false);
        audio_.updateHeartbeat(1.0f, ct < 4.1f, true);
        audio_.updateTenseBreathing(1.0f, ct < 4.0f, dt, true);

        if (ct >= 1.28f && ct - dt < 1.28f) {
            // Exact grab contact SFX when Freddy's hands lock onto Hu Tao's shoulders
            audio_.playJumpscare();
            triggerCameraShake(0.75f, 2.4f);
            Platform::triggerHaptic(HapticKind::Heavy);
        }

        if (ct >= 1.35f && ct < 3.85f) {
            // Synchronized heavy step-pull dragging Hu Tao backward (+Z) together with Freddy!
            float pullSpd = 1.35f + 1.10f * std::abs(std::sin((ct - 1.35f) * 4.2f));
            endingDragZ_ += dt * pullSpd;
        }
        if (ct >= 3.25f && ct < 4.25f) {
            endingFadeAlpha_ = std::clamp((ct - 3.25f) / 0.95f, 0.f, 1.f);
        } else if (ct >= 4.25f) {
            endingFadeAlpha_ = 1.f;
            setMouseLocked(false);
        }
    }
}

void Game::renderChapter1Ending() {
    auto sz = getDrawableSize();
    float aspect = static_cast<float>(sz.x) / std::max(1u, sz.y);

    float shakeYaw = 0.f, shakePitch = 0.f;
    if (cameraShakeTimer_ > 0.f) {
        shakeYaw   = std::sin(elapsed_ * 48.f) * cameraShakeAmp_ * cameraShakeTimer_;
        shakePitch = std::cos(elapsed_ * 56.f) * cameraShakeAmp_ * cameraShakeTimer_;
    }

    if (endingPhase_ == 0) {
        // Phase 0: 5-Cut CCTV Breach Montage showing each animatronic leave its room -> converge on Office!
        float redPulse = 0.45f + 0.55f * std::sin(endingTimer_ * 10.f);
        window_.pushGLStates();
        unbindSfmlGLState();
        glViewport(0, 0, static_cast<GLsizei>(sz.x), static_cast<GLsizei>(sz.y));
        glClearColor(0.03f * redPulse, 0.005f, 0.008f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        setPerspective(endingBreachCut_ == 4 ? 74.f : 68.f, aspect, 0.1f, 48.f);
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        glEnable(GL_DEPTH_TEST);
        glEnable(GL_TEXTURE_2D);
        glEnable(GL_LIGHTING);
        glEnable(GL_LIGHT0);
        glEnable(GL_COLOR_MATERIAL);
#if !defined(FNN_GLES)
        glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
#endif
        float cutT = std::clamp((endingPhaseTimer_ - static_cast<float>(endingBreachCut_) * 2.4f) / 2.4f, 0.f, 1.f);
        sf::Vector3f cPos{15.0f, 1.62f, 28.3f};
        float cYaw = 0.f, cPitch = 0.f;
        sf::Vector3f lightPos{15.0f, 3.4f, 27.5f};

        if (endingBreachCut_ == 0) {
            // CAM 1A: Show Stage — wide high-angle view (>=3.4m clear, <=18 deg deviation across Freddy's full Stage -> Dining aisle path!)
            cPos = {14.2f, 3.70f, 13.0f}; cYaw = -6.f; cPitch = -14.f;
            lightPos = {15.2f, 3.6f, 4.8f};
        } else if (endingBreachCut_ == 1) {
            // CAM 5: Backstage — wide view (>=3.6m clear, frames Bonnie exiting Backstage doorway -> West Dining dead-center!)
            cPos = {11.0f, 3.60f, 10.8f}; cYaw = -62.f; cPitch = -14.f;
            lightPos = {5.8f, 3.4f, 6.6f};
        } else if (endingBreachCut_ == 2) {
            // CAM 6: Kitchen — high East Dining view (>=3.6m clear, frames Chica rushing out of Kitchen doorway dead-center!)
            cPos = {21.4f, 3.65f, 11.0f}; cYaw = 146.f; cPitch = -14.f;
            lightPos = {25.2f, 3.4f, 18.2f};
        } else if (endingBreachCut_ == 3) {
            // CAM 1C: Pirate Cove — high Dining view (>=4.1m clear, frames Foxy's entire Pirate Cove -> West Hall sprint dead-center!)
            cPos = {13.6f, 3.75f, 14.2f}; cYaw = -100.f; cPitch = -14.f;
            lightPos = {6.2f, 3.4f, 12.9f};
        } else {
            // Security Office: Doors breached, Freddy & Bonnie converging at both doorways!
            cPos = {15.0f, 1.62f, 28.3f};
            cYaw = std::sin(cutT * 3.14159f) * 26.f + endingYaw_;
            cPitch = endingPitch_;
            lightPos = {15.0f, 3.2f, 28.0f};
        }

        GLfloat amb[]  = {0.16f + 0.08f * redPulse, 0.05f, 0.055f, 1.f};
        GLfloat diff[] = {0.88f, 0.34f + 0.16f * (1.f - redPulse), 0.32f, 1.f};
        GLfloat lpos[] = {lightPos.x, lightPos.y, lightPos.z, 1.f};
        glLightModelfv(GL_LIGHT_MODEL_AMBIENT, amb);
        glLightfv(GL_LIGHT0, GL_POSITION, lpos);
        glLightfv(GL_LIGHT0, GL_DIFFUSE, diff);
        glLightf(GL_LIGHT0, GL_SPOT_CUTOFF, 180.f);

        glRotatef(-(cPitch + shakePitch), 1.f, 0.f, 0.f);
        glRotatef(cYaw + shakeYaw, 0.f, 1.f, 0.f);
        glTranslatef(-cPos.x, -cPos.y, -cPos.z);

        world_.render3D(elapsed_, 0.f, true, false, 0, true, false);
        if (endingBreachCut_ == 0) {
            // Freddy steps off Show Stage (16.0, 2.0 -> 4.50), cuts cleanly into wide aisle x=12.90 BEFORE table (16.0, 7.0), then marches south!
            float fy = (cutT < 0.20f) ? 0.48f : (cutT > 0.34f ? 0.f : 0.48f * (1.f - (cutT - 0.20f) / 0.14f));
            float fx = 16.0f, fz = 2.0f, fYaw = 0.f;
            if (cutT < 0.34f) {
                float t1 = cutT / 0.34f;
                fz = 2.0f + t1 * 2.50f; // -> (16.0, 4.50) safely north of table (16.0, 7.0)!
            } else if (cutT < 0.64f) {
                float t2 = (cutT - 0.34f) / 0.30f;
                float s2 = t2 * t2 * (3.f - 2.f * t2);
                fx = 16.0f - s2 * 3.10f; // -> x = 12.90 wide center-west Dining aisle!
                fz = 4.50f + t2 * 0.45f; // stays north of chairs (z <= 4.95)
                fYaw = -72.f * std::sin(t2 * 3.14159f);
            } else {
                float t3 = (cutT - 0.64f) / 0.36f;
                fx = 12.90f;
                fz = 4.95f + t3 * 4.85f; // straight down open aisle x=12.90 -> z=9.80!
                fYaw = 0.f;
            }
            animatronics_.renderGlitchAnimatronic(0, {fx, fy, fz}, fYaw, endingTimer_, cutT * 16.f, 0.75f);
        } else if (endingBreachCut_ == 1) {
            // Bonnie charges straight through Backstage doorway center (z=6.60) then turns cleanly south into West Dining aisle (clearing table 9.8, 7.0)!
            float bx = 2.8f, bz = 6.60f, bYaw = 90.f;
            if (cutT < 0.62f) {
                float t1 = cutT / 0.62f;
                bx = 2.8f + t1 * 4.65f; // 2.8 -> 7.45 dead center through doorway z=5.3..7.9!
            } else {
                float t2 = (cutT - 0.62f) / 0.38f;
                bx = 7.45f;
                bz = 6.60f + t2 * 3.20f;
                bYaw = 90.f - t2 * 85.f;
            }
            animatronics_.renderGlitchAnimatronic(1, {bx, 0.f, bz}, bYaw, endingTimer_, cutT * 17.f, 0.75f);
        } else if (endingBreachCut_ == 2) {
            // Chica rushes from Kitchen open floor (26.0, 20.6) -> dead center through Kitchen doorway (x=24.50, z=16.65) -> East Dining (24.2, 13.4)!
            float cx = 26.0f, cz = 20.6f, cYaw = -160.f;
            if (cutT < 0.45f) {
                float t1 = cutT / 0.45f;
                cx = 26.0f - t1 * 1.50f; // -> 24.50 exact Kitchen doorway center!
                cz = 20.6f - t1 * 3.00f; // -> 17.60
                cYaw = -154.f - t1 * 24.f;
            } else {
                float t2 = (cutT - 0.45f) / 0.55f;
                cx = 24.50f - t2 * 0.35f; // Straight through x=23.2..25.8 doorway opening!
                cz = 17.60f - t2 * 4.20f; // -> 13.40 open East Dining!
                cYaw = -176.f;
            }
            animatronics_.renderGlitchAnimatronic(2, {cx, 0.f, cz}, cYaw, endingTimer_, cutT * 16.5f, 0.75f);
        } else if (endingBreachCut_ == 3) {
            // Foxy waits while Pirate Cove curtains whip open (0..0.22), steps down off 0.35m stage, sprints DEAD STRAIGHT EAST
            // through exact Pirate Cove doorway center (z=12.90 inside opening z=11.6..14.2 -> ZERO wall clipping!),
            // then banks smoothly SE toward West Hall mouth (clearing table 9.8, 12.4 & wooden crate 6.05, 14.9)!
            float runT = std::clamp((cutT - 0.22f) / 0.78f, 0.f, 1.f);
            float fx = 3.10f, fz = 12.90f, fy = 0.35f, fYaw = 90.f;
            if (runT < 0.48f) {
                float t1 = runT / 0.48f;
                fx = 3.10f + t1 * 4.35f; // 3.10 -> 7.45 dead center along z=12.90!
                fz = 12.90f;
                fy = (fx < 3.85f) ? 0.35f : (fx > 4.55f ? 0.f : 0.35f * (1.f - (fx - 3.85f) / 0.70f));
                fYaw = 90.f;
            } else {
                float t2 = (runT - 0.48f) / 0.52f;
                float s2 = t2 * t2 * (3.f - 2.f * t2);
                fx = 7.45f + t2 * 2.85f;  // 7.45 -> 10.30 (West Hall center x=10.30!)
                fz = 12.90f + s2 * 3.85f; // 12.90 -> 16.75 (cleanly south of table 9.8, 12.4!)
                fy = 0.f;
                fYaw = 90.f - s2 * 56.f;
            }
            animatronics_.renderGlitchAnimatronic(3, {fx, fy, fz}, fYaw, endingTimer_, runT * 22.f, 0.85f);
        } else {
            float fOff = 9.6f + cutT * 2.2f;
            float bOff = 20.4f - cutT * 2.2f;
            animatronics_.renderGlitchAnimatronic(0, {fOff, 0.f, 28.3f}, 90.f, endingTimer_, cutT * 12.f, 0.85f);
            animatronics_.renderGlitchAnimatronic(1, {bOff, 0.f, 28.3f}, -90.f, endingTimer_, cutT * 12.f, 0.85f);
        }

        glDisable(GL_COLOR_MATERIAL);
        glDisable(GL_LIGHT0);
        glDisable(GL_LIGHTING);
        glDisable(GL_DEPTH_TEST);
        glBindTexture(GL_TEXTURE_2D, 0);
        unbindSfmlGLState();
        window_.popGLStates();
        window_.resetGLStates();
    } else if ((endingPhase_ >= 1 && endingPhase_ <= 3) || (endingPhase_ == 5 && endingFreddyCaptureT_ < 4.25f)) {
        window_.pushGLStates();
        unbindSfmlGLState();
        glViewport(0, 0, static_cast<GLsizei>(sz.x), static_cast<GLsizei>(sz.y));

        const bool inWoods = (endingPhase_ == 3);
        const bool inVent  = (endingPhase_ == 2);
        const bool inCaughtDrag = (endingPhase_ == 5);
        if (inWoods) {
            glClearColor(0.018f, 0.030f, 0.052f, 1.f);
        } else {
            glClearColor(0.008f, 0.006f, 0.010f, 1.f);
        }
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        float fov = inVent ? 74.f : (inCaughtDrag ? 66.f : 72.f);
        setPerspective(fov, aspect, 0.08f, 68.f);
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();

        glEnable(GL_DEPTH_TEST);
        glEnable(GL_LIGHTING);
        glEnable(GL_LIGHT0);
        glEnable(GL_COLOR_MATERIAL);
#if !defined(FNN_GLES)
        glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
#endif
        glEnable(GL_FOG);
        glFogf(GL_FOG_MODE, static_cast<GLfloat>(GL_EXP2));
        if (inWoods) {
            GLfloat fCol[] = {0.014f, 0.024f, 0.042f, 1.f};
            glFogfv(GL_FOG_COLOR, fCol);
            glFogf(GL_FOG_DENSITY, 0.049f);
        } else if (inVent) {
            GLfloat fCol[] = {0.008f, 0.010f, 0.016f, 1.f};
            glFogfv(GL_FOG_COLOR, fCol);
            glFogf(GL_FOG_DENSITY, 0.062f);
        } else {
            GLfloat fCol[] = {0.024f, 0.008f, 0.010f, 1.f};
            glFogfv(GL_FOG_COLOR, fCol);
            glFogf(GL_FOG_DENSITY, 0.062f);
        }

        // Camera-space Flashlight spotlight (ONLY in Vent Phase 2 & Woods Phase 3 — removed in Corridor Chase Phase 1!)
        if ((inVent || inWoods) && endingFlashIntensity_ > 0.01f) {
            glEnable(GL_LIGHT1);
            float li = endingFlashIntensity_;
            float boost = inVent ? 2.45f : 2.15f;
            GLfloat fPos[]  = {0.f, 0.f, inVent ? 0.24f : 0.f, 1.f};
            GLfloat fDir[]  = {0.f, 0.f, -1.f};
            GLfloat fDiff[] = {li * boost, li * boost * 0.94f, li * boost * 0.84f, 1.f};
            glLightfv(GL_LIGHT1, GL_POSITION, fPos);
            glLightfv(GL_LIGHT1, GL_SPOT_DIRECTION, fDir);
            glLightfv(GL_LIGHT1, GL_DIFFUSE, fDiff);
            glLightf(GL_LIGHT1, GL_SPOT_CUTOFF, inVent ? 46.f : 38.f);
            glLightf(GL_LIGHT1, GL_SPOT_EXPONENT, inVent ? 6.f : 9.f);
            glLightf(GL_LIGHT1, GL_CONSTANT_ATTENUATION, 0.72f);
            glLightf(GL_LIGHT1, GL_LINEAR_ATTENUATION, inVent ? 0.040f : 0.028f);
            glLightf(GL_LIGHT1, GL_QUADRATIC_ATTENUATION, inVent ? 0.005f : 0.0025f);
        } else {
            glDisable(GL_LIGHT1);
        }

        // Render Hu Tao's real gripping right hand + 3D Flashlight in Vent (Phase 2) & Woods (Phase 3 before swipe drop)
        if (flashlightModelLoaded_ && (inVent || (inWoods && endingFlashIntensity_ > 0.05f))) {
            glEnable(GL_TEXTURE_2D);
            glc::depthRange(0.0f, 0.22f);
            if (hutaoLoaded_) {
                hutaoModel_.renderFirstPersonRightArm(
                    &flashlightModel_, 1.0f, endingBob_, 0.65f, 0.f, 0.f,
                    endingFlashlightOn_ ? 1.f : 0.f, inVent ? 0.85f : 0.f,
                    0.f, 0.f, endingPitch_, 0.f, endingTimer_);
            } else {
                glPushMatrix();
                float fBobX = std::cos(endingBob_ * 0.5f) * 0.008f;
                float fBobY = std::sin(endingBob_) * 0.010f;
                glTranslatef(0.22f + fBobX, -0.18f + fBobY, -0.36f);
                glRotatef(172.f, 0.f, 1.f, 0.f);
                glRotatef(-6.f, 1.f, 0.f, 0.f);
                flashlightModel_.renderProp(1.0f);
                glPopMatrix();
            }
            glc::depthRange(0.0f, 1.0f);
        }

        sf::Vector3f camPos{0.f, 2.00f, 0.f};
        float useYaw = endingYaw_ + shakeYaw;
        float usePitch = endingPitch_ + shakePitch;
        float rollDeg = std::cos(endingBob_ * 0.5f) * 2.0f;

        if (endingPhase_ == 1) {
            float bobY = std::sin(endingBob_) * 0.065f;
            camPos = {0.f, 2.00f + bobY, -endingProgress_ * 22.f};
        } else if (inVent) {
            float pathYaw = 0.f;
            evaluateVentSpline(endingProgress_, camPos, pathYaw);
            float crawlBobY = (ventState_ == VentState::Crawling || ventState_ == VentState::EnteringVent || ventState_ == VentState::ExitingVent)
                            ? (std::sin(endingBob_) * 0.036f) : 0.f;
            camPos.y += crawlBobY;
            rollDeg = (ventState_ == VentState::Crawling) ? (std::sin(endingBob_ * 0.5f) * 4.8f) : 0.f;
            useYaw = pathYaw + endingYaw_ + shakeYaw;
        } else if (inWoods) {
            float bobY = endingFredbearTriggered_ ? 0.f : (std::sin(endingBob_) * 0.058f);
            camPos = {0.f, std::max(0.68f, 2.00f - endingCamLowerY_) + bobY, -endingProgress_ * 26.f};
            rollDeg = endingFredbearTriggered_ ? endingCamRollDeg_ : (std::cos(endingBob_ * 0.5f) * 2.0f);
        } else if (inCaughtDrag) {
            // PART 1: Smooth third-person cinematic camera framing BOTH Hu Tao and Freddy (zero model clipping!)
            const float ct = endingFreddyCaptureT_;
            const float camSwing = std::clamp(ct / 0.55f, 0.f, 1.f);
            const float ease = camSwing * camSwing * (3.f - 2.f * camSwing);
            float huZ = endingDragZ_;
            camPos = {-1.38f * ease, 1.82f - 0.14f * ease, huZ - 2.95f * ease - 0.65f * (1.f - ease)};
            // Compute exact yaw/pitch aiming smoothly at the midpoint between 2.28m Hu Tao and towering 3.62m Freddy!
            sf::Vector3f lookAt{0.f, 1.60f, huZ + 0.52f};
            float ldx = lookAt.x - camPos.x;
            float ldy = lookAt.y - camPos.y;
            float ldz = lookAt.z - camPos.z;
            useYaw   = std::atan2(ldx, -ldz) * (180.f / kPi) + shakeYaw * 0.65f;
            usePitch = std::atan2(ldy, std::max(0.1f, std::hypot(ldx, ldz))) * (180.f / kPi) + shakePitch * 0.65f;
            rollDeg  = std::sin(ct * 4.2f) * 3.5f * ease;
        }

        glRotatef(rollDeg, 0.f, 0.f, 1.f);
        glRotatef(-usePitch, 1.f, 0.f, 0.f);
        glRotatef(useYaw, 0.f, 1.f, 0.f);
        glTranslatef(-camPos.x, -camPos.y, -camPos.z);

        if (endingPhase_ == 1 || inCaughtDrag) {
            // PHASE 1 (or PHASE 5 Synchronized Freddy Capture): Emergency Corridor + Red Strobe Lights!
            float redStrobe = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(endingTimer_ * 14.f));
            GLfloat amb[] = {0.22f + 0.10f * redStrobe, 0.10f, 0.11f, 1.f};
            GLfloat l0p[] = {0.f, 3.1f, camPos.z + 2.2f, 1.f};
            GLfloat l0d[] = {0.96f, 0.38f + 0.24f * (1.f - redStrobe), 0.36f, 1.f};
            glLightModelfv(GL_LIGHT_MODEL_AMBIENT, amb);
            glLightfv(GL_LIGHT0, GL_POSITION, l0p);
            glLightfv(GL_LIGHT0, GL_DIFFUSE, l0d);
            glLightf(GL_LIGHT0, GL_SPOT_CUTOFF, 180.f);

            glDisable(GL_TEXTURE_2D);
            const float hw = 2.2f, ch = 3.6f;
            for (int seg = -6; seg < 18; ++seg) {
                float z0 = 12.f - static_cast<float>(seg) * 2.0f;
                float z1 = z0 - 2.0f;
                for (int tx = -2; tx < 2; ++tx) {
                    bool lightTile = ((tx + seg) % 2 == 0);
                    glc::color3f(lightTile ? 0.30f : 0.09f, lightTile ? 0.29f : 0.09f, lightTile ? 0.31f : 0.11f);
                    float x0 = static_cast<float>(tx) * 1.1f;
                    glc::drawSolidQuad(0.f, 1.f, 0.f, x0, 0.f, z0, x0 + 1.1f, 0.f, z0, x0 + 1.1f, 0.f, z1, x0, 0.f, z1);
                }
                glc::color3f(0.12f, 0.12f, 0.14f);
                glc::drawSolidQuad(0.f, -1.f, 0.f, -hw, ch, z1, hw, ch, z1, hw, ch, z0, -hw, ch, z0);
                glc::color3f(0.28f, 0.09f, 0.10f);
                glc::drawSolidQuad(1.f, 0.f, 0.f, -hw, 0.f, z0, -hw, 0.f, z1, -hw, 1.4f, z1, -hw, 1.4f, z0);
                glc::drawSolidQuad(-1.f, 0.f, 0.f, hw, 0.f, z1, hw, 0.f, z0, hw, 1.4f, z0, hw, 1.4f, z1);
                glc::color3f(0.25f, 0.24f, 0.22f);
                glc::drawSolidQuad(1.f, 0.f, 0.f, -hw, 1.4f, z0, -hw, 1.4f, z1, -hw, ch, z1, -hw, ch, z0);
                glc::drawSolidQuad(-1.f, 0.f, 0.f, hw, 1.4f, z1, hw, 1.4f, z0, hw, ch, z0, hw, ch, z1);

                if (((seg % 3) + 3) % 3 == 1) {
                    glDisable(GL_LIGHTING);
                    glc::color3f(0.95f * redStrobe, 0.12f, 0.14f);
                    glc::drawSolidQuad(0.f, -1.f, 0.f, -0.35f, ch - 0.04f, z0 - 0.7f, 0.35f, ch - 0.04f, z0 - 0.7f,
                                       0.35f, ch - 0.04f, z0 - 1.3f, -0.35f, ch - 0.04f, z0 - 1.3f);
                    glEnable(GL_LIGHTING);
                }
            }
            // End wall at z = -23.4 with glowing open VENT hatch
            glc::color3f(0.20f, 0.19f, 0.21f);
            glc::drawSolidQuad(0.f, 0.f, 1.f, -hw, 0.f, -23.4f, hw, 0.f, -23.4f, hw, ch, -23.4f, -hw, ch, -23.4f);
            glDisable(GL_LIGHTING);
            glc::color3f(0.02f, 0.03f, 0.04f);
            glc::drawSolidQuad(0.f, 0.f, 1.f, -0.68f, 0.04f, -23.35f, 0.68f, 0.04f, -23.35f, 0.68f, 1.12f, -23.35f, -0.68f, 1.12f, -23.35f);
            glc::color3f(0.95f, 0.62f, 0.18f);
            glc::drawSolidQuad(0.f, 0.f, 1.f, -0.76f, 1.24f, -23.34f, 0.76f, 1.24f, -23.34f, 0.76f, 1.42f, -23.34f, -0.76f, 1.42f, -23.34f);
            glEnable(GL_LIGHTING);

            glEnable(GL_TEXTURE_2D);
            if (inCaughtDrag) {
                // PART 1: Synchronized Freddy Capture Animation (Approach -> Arm Reach & Shoulder Grab -> Pull & Struggle!)
                const float ct = endingFreddyCaptureT_;
                const float huZ = endingDragZ_;
                // 0.0..0.68: Freddy strides from +2.45m to +1.27m; 0.62..1.30: reaches out & locks at +1.12m (clean shoulder grab for 3.62m Freddy & 2.28m Hu Tao!)
                float appT   = std::clamp(ct / 0.68f, 0.f, 1.f);
                float reachT = std::clamp((ct - 0.62f) / 0.68f, 0.f, 1.f);
                float pullT  = std::clamp((ct - 1.35f) / 2.40f, 0.f, 1.f);
                float pullRamp = std::clamp((ct - 1.35f) / 0.25f, 0.f, 1.f);
                pullRamp = pullRamp * pullRamp * (3.f - 2.f * pullRamp);
                float appSmooth = appT * appT * (3.f - 2.f * appT);
                float reachSmooth = reachT * reachT * (3.f - 2.f * reachT);
                float freddySep = 2.45f - appSmooth * 1.18f - reachSmooth * 0.15f; // Locks cleanly at 1.12m (ZERO torso clipping!)
                float freddyZ = huZ + freddySep;

                // Freddy synchronized capture pose (facing -Z toward Hu Tao: yaw = 180 deg)
                AnimPose fPose;
                fPose.idlePhase = endingTimer_;
                fPose.idleScale = 0.7f;
                fPose.eyeGlow = 1.0f;
                fPose.jawOpenDeg = 18.f + 12.f * reachSmooth + std::abs(std::sin(ct * 6.f)) * 8.f;
                fPose.torsoPitchDeg = 8.f + 10.f * reachSmooth - 14.f * pullRamp;
                fPose.headPitchDeg = 12.f * reachSmooth; // Looking straight down at Hu Tao
                // Both arms extend forward & slightly inward to grip Hu Tao's shoulders cleanly!
                fPose.armLPitchDeg = -18.f - 62.f * reachSmooth + std::sin(ct * 8.4f) * 6.f * pullRamp;
                fPose.armRPitchDeg = -18.f - 62.f * reachSmooth - std::sin(ct * 8.4f) * 6.f * pullRamp;
                fPose.armLElbowDeg = 20.f + 16.f * reachSmooth;
                fPose.armRElbowDeg = 20.f + 16.f * reachSmooth;
                fPose.armLSplayDeg = -12.f * reachSmooth;
                fPose.armRSplayDeg = -12.f * reachSmooth;
                fPose.shoulderLiftDeg = 6.f * reachSmooth;
                if (ct < 0.68f) {
                    fPose.walkBlend = 1.f;
                    fPose.walkCycle = ct * 9.5f;
                } else if (pullT > 0.f) {
                    fPose.walkBlend = 0.85f * pullRamp;
                    fPose.walkCycle = -(ct - 1.35f) * 5.8f; // Heavy backward stepping gait synced with pull!
                }
                animatronics_.renderCustomPose(0, {0.f, 0.f, freddyZ}, 180.f, fPose);

                // Hu Tao synchronized reactive struggling animation (facing +Z toward Freddy: yaw = 0 deg, feet grounded at y=0!)
                AnimPose huPose;
                huPose.hideHead = false;
                huPose.idlePhase = endingTimer_;
                huPose.idleScale = 0.6f;
                huPose.eyeGlow = 0.f;
                float spinT = std::clamp(ct / 0.42f, 0.f, 1.f);
                float huYaw = 180.f * (1.f - spinT * spinT * (3.f - 2.f * spinT)); // Turns smoothly to face Freddy!
                float struggle = std::sin(ct * 11.5f);
                huPose.torsoPitchDeg = -10.f * reachSmooth - 14.f * pullRamp;
                huPose.torsoRollDeg  = struggle * 7.5f * reachSmooth;
                huPose.headPitchDeg  = -16.f * reachSmooth; // Looking up in terror at Freddy
                huPose.headYawDeg    = struggle * 12.f * reachSmooth;
                // Hands push defensively against Freddy's grip & struggle during drag
                huPose.armLPitchDeg  = -68.f * reachSmooth + struggle * 16.f * pullRamp;
                huPose.armRPitchDeg  = -68.f * reachSmooth - struggle * 16.f * pullRamp;
                huPose.armLElbowDeg  = 46.f * reachSmooth;
                huPose.armRElbowDeg  = 46.f * reachSmooth;
                // Bracing / stumbling legs synced with backward drag (NEVER static sliding!)
                huPose.walkBlend     = (pullT > 0.f) ? 0.92f : (0.35f * reachSmooth);
                huPose.walkCycle     = (pullT > 0.f) ? ((ct - 1.35f) * 8.4f) : (ct * 3.5f);
                huPose.legLPitchDeg  = -16.f * reachSmooth;
                huPose.legRPitchDeg  =  12.f * reachSmooth;
                huPose.legLKneeDeg   =  24.f * reachSmooth;
                huPose.legRKneeDeg   =  22.f * reachSmooth;
                renderHuTaoAt({0.f, 0.f, huZ}, huYaw, false, false, &huPose);

                // Foxy, Bonnie, and Chica loom menacingly behind Freddy in the corridor
                animatronics_.renderGlitchAnimatronic(3, {-1.15f, 0.f, freddyZ + 1.85f}, 170.f, endingTimer_, endingTimer_ * 6.5f, 0.65f);
                animatronics_.renderGlitchAnimatronic(1, { 1.15f, 0.f, freddyZ + 2.25f},-170.f, endingTimer_, endingTimer_ * 6.0f, 0.60f);
                animatronics_.renderGlitchAnimatronic(2, { 0.0f,  0.f, freddyZ + 3.40f}, 180.f, endingTimer_, endingTimer_ * 5.8f, 0.55f);
            } else {
                float chaseZ = camPos.z + endingChaserDist_;
                animatronics_.renderGlitchAnimatronic(3, {-0.85f, 0.f, chaseZ},        180.f, endingTimer_, endingTimer_ * 9.5f, 0.65f);
                animatronics_.renderGlitchAnimatronic(0, { 0.85f, 0.f, chaseZ + 2.8f}, 180.f, endingTimer_, endingTimer_ * 8.2f, 0.60f);
                animatronics_.renderGlitchAnimatronic(1, {-0.82f, 0.f, chaseZ + 5.6f}, 180.f, endingTimer_, endingTimer_ * 8.0f, 0.60f);
                animatronics_.renderGlitchAnimatronic(2, { 0.82f, 0.f, chaseZ + 8.2f}, 180.f, endingTimer_, endingTimer_ * 7.6f, 0.55f);
            }
        } else if (inVent) {
            // PART 6: REAL MODULAR POPPY PLAYTIME WALKABLE VENT SYSTEM (lights stripped, straight + 90-deg corner + fan + grates!)
            GLfloat amb[] = {0.030f, 0.036f, 0.046f, 1.f};
            GLfloat l0p[] = {10.8f, 0.72f, -12.61f, 1.f}; // Moonlight pouring through exit grate at (+10.67, -12.61)
            GLfloat l0d[] = {0.36f, 0.50f, 0.74f, 1.f};
            glLightModelfv(GL_LIGHT_MODEL_AMBIENT, amb);
            glLightfv(GL_LIGHT0, GL_POSITION, l0p);
            glLightfv(GL_LIGHT0, GL_DIFFUSE, l0d);
            glLightf(GL_LIGHT0, GL_SPOT_CUTOFF, 180.f);

            glEnable(GL_TEXTURE_2D);
            auto placeVentPiece = [&](const ObjModel& mdl, float px, float py, float pz, float rotYDeg) {
                glPushMatrix();
                glTranslatef(px, py, pz);
                if (std::abs(rotYDeg) > 0.01f) glRotatef(rotYDeg, 0.f, 1.f, 0.f);
                mdl.renderProp(1.0f);
                glPopMatrix();
            };

            if (ventPackLoaded_) {
                // Leg 1 (straight -Z: z = +2.0 .. -12.0)
                placeVentPiece(ventGrateModel_,  0.00f, 0.f,  2.02f,  0.f);
                placeVentPiece(vent4mModel_,     0.00f, 0.f,  0.00f,  0.f);
                placeVentPiece(vent4mModel_,     0.00f, 0.f, -4.00f,  0.f);
                placeVentPiece(vent4mModel_,     0.00f, 0.f, -8.00f,  0.f);
                placeVentPiece(vent2mModel_,     0.00f, 0.f, -11.00f, 0.f);
                // 90-degree Right Corner Turn (open on +Z and +X when rotated -90 deg around Y!)
                placeVentPiece(ventCornerModel_, 0.00f, 0.f, -12.61f, -90.f);
                // Leg 2 (straight +X: x = +0.61 .. +10.67, rotated +90 deg around Y!)
                placeVentPiece(vent4mModel_,     2.62f, 0.f, -12.61f,  90.f);
                placeVentPiece(vent4mModel_,     6.64f, 0.f, -12.61f,  90.f);
                placeVentPiece(vent2mModel_,     9.65f, 0.f, -12.61f,  90.f);
                // Industrial exhaust vent fan mounted cleanly in side recess / duct ceiling ahead
                placeVentPiece(ventFanModel_,    0.00f, 0.f, -13.15f,   0.f);
                // Exit grate at (+10.67, -12.61) leading out into the moonlit forest
                placeVentPiece(ventGrateModel_, 10.67f, 0.f, -12.61f,  90.f);
            }

            // Moonlit night sky glow visible directly through the exit vent grate (+X end)
            glDisable(GL_TEXTURE_2D);
            glDisable(GL_LIGHTING);
            glc::color3f(0.24f, 0.36f, 0.56f);
            glc::drawSolidQuad(-1.f, 0.f, 0.f, 10.78f, 0.f, -13.30f, 10.78f, 0.f, -11.92f, 10.78f, 1.42f, -11.92f, 10.78f, 1.42f, -13.30f);

            // Part 5: Real 3D Nightmare Freddy crouched behind the entry vent grate peering in with recessed crimson socket eyes!
            // (Replaced old floating flat red squares — zero Z-fighting, true depth occlusion behind vent_grate louvers!)
            glEnable(GL_LIGHTING);
            glEnable(GL_TEXTURE_2D);
            if (endingVentBangDone_ && endingProgress_ < 0.62f) {
                AnimPose peekPose;
                peekPose.idlePhase = endingTimer_;
                peekPose.idleScale = 0.85f;
                peekPose.eyeGlow = 0.96f;
                peekPose.torsoPitchDeg = 20.f;
                peekPose.headPitchDeg = -8.f;
                peekPose.headYawDeg = std::sin(endingTimer_ * 2.4f) * 6.f;
                peekPose.jawOpenDeg = 16.f + std::abs(std::sin(endingTimer_ * 4.0f)) * 8.f;
                peekPose.armLPitchDeg = -52.f;
                peekPose.armRPitchDeg = -52.f;
                peekPose.armLElbowDeg = 32.f;
                peekPose.armRElbowDeg = 32.f;
                // Positioned behind entry vent_grate (z=2.02), lowered so Freddy's glowing red eyes align cleanly at y=0.72!
                animatronics_.renderCustomPose(0, {0.f, -2.02f, 2.74f}, 180.f, peekPose);
            }
        } else if (endingPhase_ == 3) {
            // PART 5 + PART 7 + PART 8: FULL 360-DEG DARK WOODS + PIZZERIA REAR EXIT WALL + NIGHTMARE FREDBEAR TELEPORT SCARE!
            GLfloat amb[] = {0.090f, 0.120f, 0.168f, 1.f};
            GLfloat l0p[] = {-12.f, 22.f, -28.f, 0.f}; // Cold directional moonlight
            GLfloat l0d[] = {0.30f, 0.38f, 0.54f, 1.f};
            glLightModelfv(GL_LIGHT_MODEL_AMBIENT, amb);
            glLightfv(GL_LIGHT0, GL_POSITION, l0p);
            glLightfv(GL_LIGHT0, GL_DIFFUSE, l0d);
            glLightf(GL_LIGHT0, GL_SPOT_CUTOFF, 180.f);

            glDisable(GL_TEXTURE_2D);
            // Outer extended dark forest floor skirt (X[-72,+72], Z[-92,+42]) so ZERO map cutoff edge is ever visible in 360 deg!
            glc::color3f(0.065f, 0.105f, 0.072f);
            glc::drawSolidQuad(0.f, 1.f, 0.f, -72.f, -0.02f, 42.f, 72.f, -0.02f, 42.f, 72.f, -0.02f, -92.f, -72.f, -0.02f, -92.f);

            // Tessellated 2m x 2m forest floor & continuous dirt trail (z = +10 .. -62) for crisp Flashlight Spotlight illumination!
            for (int gz = 16; gz > -64; gz -= 2) {
                for (int gx = -30; gx < 30; gx += 2) {
                    bool isTrail = (std::abs(gx + 1) <= 2) && (gz <= 8);
                    if (isTrail) glc::color3f(0.21f, 0.18f, 0.13f);
                    else         glc::color3f(0.095f, 0.155f, 0.105f);
                    float x0 = static_cast<float>(gx), z0 = static_cast<float>(gz);
                    glc::drawSolidQuad(0.f, 1.f, 0.f, x0, 0.f, z0, x0 + 2.f, 0.f, z0, x0 + 2.f, 0.f, z0 - 2.f, x0, 0.f, z0 - 2.f);
                }
            }

            // PIZZERIA REAR EXTERIOR BUILDING & VENT EXIT BEHIND PLAYER (z = +7.6 -> no empty void when looking back!)
            {
                // Dark weathered exterior back wall (x = -13.5..+13.5, y = 0..4.9, z = +7.6) facing -Z into the woods
                glc::color3f(0.15f, 0.10f, 0.10f);
                glc::drawSolidQuad(0.f, 0.f, -1.f,  13.5f, 0.f, 7.6f, -13.5f, 0.f, 7.6f, -13.5f, 4.9f, 7.6f,  13.5f, 4.9f, 7.6f);
                // Side return walls so building has real 3D thickness when viewed at an angle
                glc::color3f(0.11f, 0.08f, 0.08f);
                glc::drawSolidQuad(-1.f, 0.f, 0.f, -13.5f, 0.f, 7.6f, -13.5f, 0.f, 19.6f, -13.5f, 4.9f, 19.6f, -13.5f, 4.9f, 7.6f);
                glc::drawSolidQuad( 1.f, 0.f, 0.f,  13.5f, 0.f, 19.6f,  13.5f, 0.f, 7.6f,  13.5f, 4.9f, 7.6f,  13.5f, 4.9f, 19.6f);
                // Concrete foundation base & roofline parapet cornice
                glc::color3f(0.18f, 0.18f, 0.20f);
                glc::drawSolidQuad(0.f, 0.f, -1.f,  13.6f, 0.f, 7.52f, -13.6f, 0.f, 7.52f, -13.6f, 0.45f, 7.52f,  13.6f, 0.45f, 7.52f);
                glc::drawSolidQuad(0.f, 0.f, -1.f,  13.7f, 4.75f, 7.45f, -13.7f, 4.75f, 7.45f, -13.7f, 5.15f, 7.45f,  13.7f, 5.15f, 7.45f);
                // Dark open vent shaft hole at (x=-0.7..+0.7, y=0.25..1.55, z=7.55) that Hu Tao just crawled out of!
                glc::color3f(0.02f, 0.02f, 0.03f);
                glc::drawSolidQuad(0.f, 0.f, -1.f, 0.72f, 0.25f, 7.54f, -0.72f, 0.25f, 7.54f, -0.72f, 1.55f, 7.54f, 0.72f, 1.55f, 7.54f);
                // Metallic vent duct rim + dim pulsing red emergency exit beacon above the vent
                glc::color3f(0.28f, 0.30f, 0.34f);
                glc::drawSolidQuad(0.f, 0.f, -1.f, 0.82f, 1.55f, 7.50f, -0.82f, 1.55f, 7.50f, -0.82f, 1.66f, 7.50f, 0.82f, 1.66f, 7.50f);
                glDisable(GL_LIGHTING);
                float redGlow = 0.55f + 0.45f * std::sin(endingTimer_ * 4.5f);
                glc::color3f(0.88f * redGlow, 0.12f * redGlow, 0.10f * redGlow);
                glc::drawSolidQuad(0.f, 0.f, -1.f, 0.30f, 2.05f, 7.48f, -0.30f, 2.05f, 7.48f, -0.30f, 2.26f, 7.48f, 0.30f, 2.26f, 7.48f);
                glEnable(GL_LIGHTING);

                // Detached/kicked-open vent grate resting on the grass right beside the exit shaft!
                if (ventPackLoaded_) {
                    glEnable(GL_TEXTURE_2D);
                    glPushMatrix();
                    glTranslatef(1.45f, 0.14f, 6.25f);
                    glRotatef(-22.f, 0.f, 1.f, 0.f);
                    glRotatef(78.f, 1.f, 0.f, 0.f);
                    ventGrateModel_.renderProp(0.95f);
                    glPopMatrix();
                }
            }

            // FULL 360-DEG REALISTIC 3D FOREST (near-trail, outer forest walls, behind/flanking Pizzeria & deep horizon!)
            glEnable(GL_TEXTURE_2D);
            auto placeTree = [&](int kind, float tx, float tz, float sc, float rotY) {
                int k = std::clamp(kind, 0, 3);
                if (!forestTreesLoaded_[static_cast<size_t>(k)]) return;
                glPushMatrix();
                glTranslatef(tx, 0.f, tz);
                glRotatef(rotY, 0.f, 1.f, 0.f);
                forestTreeModels_[static_cast<size_t>(k)].renderProp(sc);
                glPopMatrix();
            };

            // 1. Primary left/right forest corridor (44 varied trees & bushes from z=+5 down to z=-57)
            for (int i = 0; i < 44; ++i) {
                int kind = (i % 6 == 0) ? 3 : (i % 3);
                float side = (i % 2 == 0) ? -1.f : 1.f;
                float minLane = (kind == 3) ? 2.9f : 4.3f;
                float lane = minLane + static_cast<float>((i * 7) % 10) * 1.15f;
                float tz = 5.2f - static_cast<float>(i) * 1.42f;
                float tx = side * lane + std::sin(static_cast<float>(i) * 1.7f) * 0.85f;
                // Keep Fredbear's final clearing (z around -21..-30, |x| < 5.0) & early glimpse sightline open!
                if (tz < -20.f && tz > -31.f && std::abs(tx) < 5.2f) {
                    tx += side * 2.8f;
                }
                float sc = 0.84f + static_cast<float>((i * 13) % 9) * 0.048f;
                float rotY = static_cast<float>((i * 53) % 360);
                placeTree(kind, tx, tz, sc, rotY);
            }

            // 2. Dense outer forest wall on BOTH sides (eliminates all empty side gaps!)
            for (int i = 0; i < 24; ++i) {
                float side = (i % 2 == 0) ? -1.f : 1.f;
                float tz = 10.0f - static_cast<float>(i) * 2.85f;
                float tx = side * (14.5f + static_cast<float>((i * 5) % 9) * 1.35f);
                placeTree(i % 3, tx, tz, 0.96f + (i % 4) * 0.08f, static_cast<float>((i * 71) % 360));
            }

            // 3. Trees flanking & framing the Pizzeria rear exterior wall + behind the building (360-deg enclosure!)
            static const struct { int kind; float x; float z; float sc; float rot; } kBackTrees[] = {
                {0, -16.2f,  6.5f, 1.02f,  24.f}, {1,  16.4f,  6.2f, 1.06f, 148.f},
                {2, -19.5f, 12.0f, 0.98f,  86.f}, {0,  19.2f, 11.8f, 1.04f, 212.f},
                {3, -11.5f,  5.8f, 0.95f,  40.f}, {3,  11.8f,  5.9f, 0.92f, 190.f},
                {3,  -5.6f,  6.1f, 0.88f, 115.f}, {3,   5.8f,  6.0f, 0.90f, 260.f},
                {1, -15.5f, 17.5f, 1.12f, 305.f}, {0,  15.8f, 17.2f, 1.10f,  64.f},
                {0,  -8.5f, 22.0f, 1.16f, 130.f}, {1,   0.4f, 22.8f, 1.18f,  15.f},
                {0,   9.2f, 21.8f, 1.14f, 245.f}, {2, -23.0f,  4.2f, 1.05f, 172.f},
                {2,  23.4f,  4.8f, 1.02f,  52.f},
                // Deep forward horizon treeline enclosing the distant cabin clearing (z = -38 .. -58)
                {0, -14.5f, -40.5f, 1.10f,  44.f}, {1,  14.8f, -41.0f, 1.12f, 195.f},
                {1,  -9.2f, -45.5f, 1.08f, 122.f}, {0,   9.6f, -45.2f, 1.06f, 288.f},
                {0, -16.8f, -50.5f, 1.15f,  18.f}, {1,  16.5f, -51.0f, 1.18f, 234.f},
                {1,  -7.5f, -53.5f, 1.16f,  77.f}, {0,   7.8f, -53.2f, 1.14f, 162.f},
                {0,   0.0f, -56.5f, 1.20f, 310.f}, {3,  -5.4f, -38.0f, 0.96f,  85.f},
                {3,   5.6f, -38.5f, 0.94f, 210.f}
            };
            for (const auto& bt : kBackTrees) {
                placeTree(bt.kind, bt.x, bt.z, bt.sc, bt.rot);
            }

            // Distant Chapter 2 Cabin Silhouette & Faint Warm Window Glow at z = -49
            glDisable(GL_TEXTURE_2D);
            glDisable(GL_LIGHTING);
            glc::color3f(0.05f, 0.04f, 0.04f);
            glc::drawSolidQuad(0.f, 0.f, 1.f, -3.8f, 0.f, -49.f, 3.8f, 0.f, -49.f, 3.8f, 3.4f, -49.f, -3.8f, 3.4f, -49.f);
            glc::color3f(0.95f, 0.64f, 0.22f);
            glc::drawSolidQuad(0.f, 0.f, 1.f, -1.2f, 1.4f, -48.9f, -0.2f, 1.4f, -48.9f, -0.2f, 2.3f, -48.9f, -1.2f, 2.3f, -48.9f);
            glc::drawSolidQuad(0.f, 0.f, 1.f,  0.8f, 1.4f, -48.9f,  1.8f, 1.4f, -48.9f,  1.8f, 2.3f, -48.9f,  0.8f, 2.3f, -48.9f);
            glc::color3f(0.76f, 0.84f, 0.98f);
            glc::drawSolidQuad(0.f, 0.f, 1.f, -10.5f, 16.5f, -55.f, -8.5f, 16.5f, -55.f, -8.5f, 18.5f, -55.f, -10.5f, 18.5f, -55.f);
            glEnable(GL_LIGHTING);

            // PART 7 & PART 8: REAL NIGHTMARE FREDBEAR (fredbear.obj) — EARLY BRIEF GLIMPSE + INSTANT TELEPORT VANISH -> FINAL TELEPORT AMBUSH!
            if (fredbearLoaded_) {
                glEnable(GL_TEXTURE_2D);
                AnimatronicPalette fbPal{
                    sf::Color(156, 128, 52),
                    sf::Color(186, 152, 68),
                    sf::Color(68, 36, 92),
                    sf::Color(255, 22, 22) // Deep glowing crimson RED EYES inside Fredbear's real eye sockets!
                };
                if (!endingFredbearTriggered_ && endingFredbearGlimpseShown_ && !endingFredbearGlimpseGone_) {
                    // Brief terrifying appearance among the trees (1.15s) -> then vanishes instantly in a teleport blackout!
                    AnimPose watchPose;
                    watchPose.idlePhase = endingTimer_;
                    watchPose.idleScale = 0.55f;
                    watchPose.eyeGlow = 1.0f;
                    watchPose.headYawDeg = -26.f;
                    watchPose.headRollDeg = 9.f;
                    watchPose.jawOpenDeg = 14.f;
                    watchPose.armLPitchDeg = -14.f;
                    watchPose.armRPitchDeg = -14.f;
                    watchPose.armLElbowDeg = 22.f;
                    watchPose.armRElbowDeg = 22.f;
                    glPushMatrix();
                    glTranslatef(3.85f, 0.f, endingFredbearGlimpseZ_);
                    glRotatef(-28.f, 0.f, 1.f, 0.f);
                    fredbearModel_.render(fbPal, nullptr, watchPose, 1.84f, 1.74f);
                    glPopMatrix();
                } else if (endingFredbearTriggered_) {
                    // CONTINUOUS FINAL CINEMATIC:
                    // 0.0..1.55: Emerges + Red Eyes ignite + 3D spatial fredbear_laugh.wav
                    // 1.55..3.40: Heavy ominous advance straight toward camera (6.6m -> 2.35m safe clearance for massive scale!)
                    // 3.40..3.85: Anticipation wind-up (torso twists right, massive clawed right arm cocks back high!)
                    // 3.85..4.35: Powerful right-arm claw swipe sweeping across front of face (never clips camera!)
                    // 4.35..7.05: Follow-through looming as Hu Tao collapses & screen fades to black
                    const float ft = endingFredbearTimer_;
                    float advT = std::clamp((ft - 1.55f) / 1.85f, 0.f, 1.f);
                    float advSmooth = advT * advT * (3.f - 2.f * advT);
                    float fbZ = camPos.z - (6.8f - advSmooth * 4.22f); // Stops cleanly at 2.58m clearance for 4.00m Fredbear!

                    AnimPose fbPose;
                    fbPose.idlePhase = endingTimer_;
                    fbPose.idleScale = 0.85f;
                    fbPose.eyeGlow = std::clamp(0.28f + ft * 0.72f, 0.28f, 1.0f);
                    fbPose.jawOpenDeg = 8.f + 16.f * std::clamp(ft / 1.2f, 0.f, 1.f) + std::abs(std::sin(ft * 8.f)) * 8.f;
                    fbPose.headPitchDeg = 4.f + advSmooth * 6.f;
                    fbPose.headRollDeg  = std::sin(ft * 2.2f) * 6.f;

                    if (ft >= 1.55f && ft < 3.40f) {
                        // Heavy ominous lumbering walk toward Hu Tao
                        fbPose.walkBlend = 1.0f;
                        fbPose.walkCycle = (ft - 1.55f) * 4.8f;
                        fbPose.torsoPitchDeg = 8.f;
                        fbPose.armLElbowDeg = 28.f;
                        fbPose.armRElbowDeg = 28.f;
                    } else if (ft >= 3.40f && ft < 3.85f) {
                        // Anticipation wind-up!
                        float wT = (ft - 3.40f) / 0.45f;
                        float wE = wT * wT * (3.f - 2.f * wT);
                        fbPose.torsoYawDeg   = -24.f * wE;
                        fbPose.torsoPitchDeg =  6.f - 10.f * wE;
                        fbPose.armRPitchDeg  = -38.f * wE;
                        fbPose.armRSplayDeg  =  44.f * wE;
                        fbPose.armRElbowDeg  =  46.f * wE;
                        fbPose.armLPitchDeg  = -22.f * wE;
                        fbPose.armLElbowDeg  =  34.f * wE;
                        fbPose.jawOpenDeg    =  34.f;
                    } else if (ft >= 3.85f) {
                        // Fast sweeping claw swipe across the face!
                        float swT = std::clamp((ft - 3.85f) / 0.44f, 0.f, 1.f);
                        float swE = 1.f - (1.f - swT) * (1.f - swT) * (1.f - swT);
                        fbPose.torsoYawDeg   = -24.f + 54.f * swE;
                        fbPose.torsoPitchDeg = -4.f + 22.f * swE;
                        fbPose.armRPitchDeg  = -38.f - 62.f * swE;  // Sweeps high right across eye level!
                        fbPose.armRSplayDeg  =  44.f - 90.f * swE;  // Wide horizontal slash arc!
                        fbPose.armRElbowDeg  =  46.f - 26.f * swE;
                        fbPose.armLPitchDeg  = -28.f - 24.f * swE;
                        fbPose.armLElbowDeg  =  38.f;
                        fbPose.jawOpenDeg    =  38.f;
                    } else {
                        // Emergence stance: looming still in the mist as red eyes ignite & laugh echoes
                        fbPose.torsoPitchDeg = 5.f;
                        fbPose.armLPitchDeg  = -12.f;
                        fbPose.armRPitchDeg  = -12.f;
                        fbPose.armLElbowDeg  = 22.f;
                        fbPose.armRElbowDeg  = 22.f;
                    }

                    glPushMatrix();
                    glTranslatef(0.f, 0.f, fbZ);
                    // fredbear.obj faces +Z (massive towering scale 4.00m tall, wide shoulders, BOTH clawed hands 100% visible!)
                    fredbearModel_.render(fbPal, nullptr, fbPose, 1.84f, 1.74f);
                    glPopMatrix();
                }
            }
        }

        glDisable(GL_FOG);
        glDisable(GL_COLOR_MATERIAL);
        glDisable(GL_LIGHT1);
        glDisable(GL_LIGHT0);
        glDisable(GL_LIGHTING);
        glDisable(GL_DEPTH_TEST);
        glBindTexture(GL_TEXTURE_2D, 0);
        unbindSfmlGLState();
        window_.popGLStates();
        window_.resetGLStates();
    }

    // 2D Cinematic Overlays & Prompts
    window_.setView(uiView_);
    if (!fontLoaded_) return;

    if (endingPhase_ < 4) {
        // Cinematic top/bottom letterbox bars
        sf::RectangleShape barTop({uiRight_ - uiLeft_, 54.f});
        barTop.setPosition({uiLeft_, uiTop_});
        barTop.setFillColor(sf::Color(0, 0, 0, 235));
        window_.draw(barTop);

        sf::RectangleShape barBot({uiRight_ - uiLeft_, 64.f});
        barBot.setPosition({uiLeft_, uiBottom_ - 64.f});
        barBot.setFillColor(sf::Color(0, 0, 0, 235));
        window_.draw(barBot);

        // Phase-specific narrative & interactive controls prompt
        const char* prompt = "";
        sf::Color pCol(235, 240, 248);
        if (endingPhase_ == 0) {
            if (endingBreachCut_ == 0) prompt = "CAM 1A // SHOW STAGE - FREDDY IS LEAVING THE STAGE...";
            else if (endingBreachCut_ == 1) prompt = "CAM 5 // BACKSTAGE - BONNIE HAS LEFT BACKSTAGE...";
            else if (endingBreachCut_ == 2) prompt = "CAM 6 // KITCHEN - CHICA IS HEADING TO THE OFFICE...";
            else if (endingBreachCut_ == 3) prompt = "CAM 1C // PIRATE COVE - FOXY IS SPRINTING DOWN WEST HALL!";
            else prompt = "CONTAINMENT BREACH - ESCAPE TO THE VENT!";
            pCol = (endingBreachCut_ >= 3) ? sf::Color(255, 76, 82) : sf::Color(245, 192, 72);

            // Live CCTV camera label top-left during Cuts 0..3 (edge-anchored for ultrawide & 16:10 fullscreen!)
            if (endingBreachCut_ < 4) {
                static const char* kCutCams[4] = {"REC // CAM 1A - SHOW STAGE", "REC // CAM 5 - BACKSTAGE", "REC // CAM 6 - KITCHEN", "REC // CAM 1C - PIRATE COVE"};
                sf::Text camLbl = makeCrispText(monoFont_, kCutCams[endingBreachCut_], 14);
                camLbl.setFillColor(sf::Color(242, 68, 74));
                camLbl.setPosition({uiLeft_ + 36.f, uiTop_ + 16.f});
                window_.draw(camLbl);
            }
        } else if (endingPhase_ == 1) {
            prompt = Platform::isTouchControlsEnabled()
                   ? "HOLD LEFT SIDE TO RUN!  |  DRAG RIGHT TO LOOK BACK  |  DO NOT STOP!"
                   : "HOLD [W] TO RUN TO THE VENT!  |  MOUSE TO LOOK BACK  |  DO NOT STOP!";
            pCol = sf::Color(255, 196, 72);
        } else if (endingPhase_ == 2) {
            prompt = Platform::isTouchControlsEnabled()
                   ? "HOLD LEFT TO CRAWL  |  TAP LIGHT  |  DRAG RIGHT TO LOOK BACK"
                   : "HOLD [W] TO CRAWL THROUGH THE VENT  |  [F] FLASHLIGHT  |  MOUSE TO LOOK BACK";
            pCol = sf::Color(210, 224, 242);
        } else if (endingPhase_ == 3) {
            prompt = endingStalkerFlashDone_
                   ? "...SOMETHING IS OUT HERE."
                   : (Platform::isTouchControlsEnabled()
                          ? "HOLD LEFT TO WALK  |  TAP LIGHT  |  DRAG RIGHT TO LOOK AROUND"
                          : "HOLD [W] TO WALK INTO THE WOODS  |  [F] FLASHLIGHT  |  LOOK AROUND");
            pCol = endingStalkerFlashDone_ ? sf::Color(245, 78, 84) : sf::Color(178, 206, 235);
        }

        sf::Text pTxt = makeCrispText(monoFont_, prompt, 15);
        pTxt.setFillColor(pCol);
        sf::FloatRect pb = pTxt.getGlobalBounds();
        pTxt.setPosition({640.f - pb.size.x * 0.5f, uiBottom_ - 42.f});
        window_.draw(pTxt);

        if (Platform::isTouchControlsEnabled()) {
            sf::RectangleShape skBtn(endingSkipBtnRect_.size);
            skBtn.setPosition(endingSkipBtnRect_.position);
            skBtn.setFillColor(sf::Color(18, 22, 30, 190));
            skBtn.setOutlineThickness(1.4f);
            skBtn.setOutlineColor(sf::Color(125, 138, 158, 200));
            window_.draw(skBtn);
            sf::Text skipTxt = makeCrispText(monoFont_, "SKIP", 14);
            skipTxt.setFillColor(sf::Color(220, 228, 242));
            sf::FloatRect sb = skipTxt.getLocalBounds();
            skipTxt.setPosition({endingSkipBtnRect_.position.x + (endingSkipBtnRect_.size.x - sb.size.x) * 0.5f - sb.position.x,
                                 endingSkipBtnRect_.position.y + (endingSkipBtnRect_.size.y - sb.size.y) * 0.5f - sb.position.y});
            window_.draw(skipTxt);

            if (endingPhase_ == 2 || (endingPhase_ == 3 && !endingFredbearTriggered_)) {
                sf::RectangleShape flBtn(endingFlashBtnRect_.size);
                flBtn.setPosition(endingFlashBtnRect_.position);
                flBtn.setFillColor(endingFlashlightOn_ ? sf::Color(72, 52, 16, 205) : sf::Color(14, 18, 26, 185));
                flBtn.setOutlineThickness(1.8f);
                flBtn.setOutlineColor(endingFlashlightOn_ ? sf::Color(250, 192, 64, 240) : sf::Color(92, 104, 124, 195));
                window_.draw(flBtn);
                sf::Text flTxt = makeCrispText(monoFont_, endingFlashlightOn_ ? "LIGHT: ON" : "LIGHT: OFF", 13);
                flTxt.setFillColor(endingFlashlightOn_ ? sf::Color(255, 235, 168) : sf::Color(200, 210, 224));
                sf::FloatRect fb = flTxt.getLocalBounds();
                flTxt.setPosition({endingFlashBtnRect_.position.x + (endingFlashBtnRect_.size.x - fb.size.x) * 0.5f - fb.position.x,
                                   endingFlashBtnRect_.position.y + (endingFlashBtnRect_.size.y - fb.size.y) * 0.5f - fb.position.y});
                window_.draw(flTxt);
            }
        } else {
            sf::Text skipTxt = makeCrispText(monoFont_, "[ESC] SKIP", 12);
            skipTxt.setFillColor(sf::Color(142, 150, 166));
            skipTxt.setPosition({uiRight_ - 220.f, uiTop_ + 18.f}); // Safely clear of top-right FPS Counter across ALL aspect ratios!
            window_.draw(skipTxt);
        }

        if (endingVignetteExtra_ > 0.01f) {
            // Progressive vision darkening / dizzy vignette on Nightmare Fredbear swipe impact
            sf::RectangleShape dizzy({uiRight_ - uiLeft_, uiBottom_ - uiTop_});
            dizzy.setPosition({uiLeft_, uiTop_});
            dizzy.setFillColor(sf::Color(18, 2, 4, static_cast<std::uint8_t>(std::clamp(endingVignetteExtra_ * 0.65f, 0.f, 0.72f) * 255.f)));
            window_.draw(dizzy);
        }
        if (endingFadeAlpha_ > 0.01f) {
            sf::RectangleShape fade({uiRight_ - uiLeft_, uiBottom_ - uiTop_});
            fade.setPosition({uiLeft_, uiTop_});
            fade.setFillColor(sf::Color(0, 0, 0, static_cast<std::uint8_t>(std::clamp(endingFadeAlpha_, 0.f, 1.f) * 255.f)));
            window_.draw(fade);
        }
        drawCrtOverlay(34, static_cast<std::uint8_t>(std::min(255.f, 150.f + endingVignetteExtra_ * 100.f)));
    } else if (endingPhase_ == 5) {
        // PHASE 5: PLAYER_CAPTURED — Synchronized Freddy Grab & Drag Back Into the Pizzeria!
        if (endingFadeAlpha_ > 0.01f) {
            sf::RectangleShape fade({uiRight_ - uiLeft_, uiBottom_ - uiTop_});
            fade.setPosition({uiLeft_, uiTop_});
            fade.setFillColor(sf::Color(10, 2, 4, static_cast<std::uint8_t>(std::clamp(endingFadeAlpha_, 0.f, 1.f) * 255.f)));
            window_.draw(fade);
        }
        if (endingFreddyCaptureT_ < 4.25f) {
            sf::Text dragTxt = makeCrispText(monoFont_, "FREDDY CAUGHT YOU...", 22);
            dragTxt.setFillColor(sf::Color(255, 52, 58));
            sf::FloatRect db = dragTxt.getGlobalBounds();
            dragTxt.setPosition({640.f - db.size.x * 0.5f + std::sin(elapsed_ * 45.f) * 5.f, 618.f});
            window_.draw(dragTxt);
        } else {
            drawFullScreenBg(sf::Color(8, 2, 4));
            sf::Text title = makeCrispText(font_, "DRAGGED BACK INTO THE PIZZERIA", 40);
            title.setFillColor(sf::Color(238, 36, 46));
            sf::FloatRect tb = title.getGlobalBounds();
            title.setPosition({640.f - tb.size.x * 0.5f, 240.f});
            window_.draw(title);

            sf::Text sub = makeCrispText(monoFont_, "YOU STOPPED RUNNING - THEY NEVER LET YOU LEAVE", 16);
            sub.setFillColor(sf::Color(200, 178, 184));
            sf::FloatRect sb = sub.getGlobalBounds();
            sub.setPosition({640.f - sb.size.x * 0.5f, 308.f});
            window_.draw(sub);

            if (Platform::isTouchControlsEnabled()) {
                sf::RectangleShape retryBtn({228.f, 56.f});
                retryBtn.setPosition({392.f, 408.f});
                retryBtn.setFillColor(sf::Color(58, 20, 24, 220));
                retryBtn.setOutlineThickness(1.8f);
                retryBtn.setOutlineColor(sf::Color(245, 196, 72));
                window_.draw(retryBtn);
                sf::Text rTxt = makeCrispText(monoFont_, "RETRY ESCAPE", 16);
                rTxt.setFillColor(sf::Color(255, 224, 128));
                sf::FloatRect rb = rTxt.getLocalBounds();
                rTxt.setPosition({392.f + (228.f - rb.size.x) * 0.5f - rb.position.x,
                                  408.f + (56.f - rb.size.y) * 0.5f - rb.position.y});
                window_.draw(rTxt);

                sf::RectangleShape menuBtn(endingMenuBtnRect_.size);
                menuBtn.setPosition(endingMenuBtnRect_.position);
                menuBtn.setFillColor(sf::Color(18, 22, 30, 220));
                menuBtn.setOutlineThickness(1.8f);
                menuBtn.setOutlineColor(sf::Color(160, 170, 188));
                window_.draw(menuBtn);
                sf::Text mTxt = makeCrispText(monoFont_, "MAIN MENU", 16);
                mTxt.setFillColor(sf::Color(225, 232, 244));
                sf::FloatRect mb = mTxt.getLocalBounds();
                mTxt.setPosition({endingMenuBtnRect_.position.x + (endingMenuBtnRect_.size.x - mb.size.x) * 0.5f - mb.position.x,
                                  endingMenuBtnRect_.position.y + (endingMenuBtnRect_.size.y - mb.size.y) * 0.5f - mb.position.y});
                window_.draw(mTxt);
            } else {
                sf::Text opt1 = makeCrispText(monoFont_, "[ENTER / CLICK] RETRY ESCAPE   |   [ESC] MAIN MENU", 16);
                opt1.setFillColor(sf::Color(245, 196, 72));
                sf::FloatRect ob = opt1.getGlobalBounds();
                opt1.setPosition({640.f - ob.size.x * 0.5f, 420.f});
                window_.draw(opt1);
            }
        }
        drawCrtOverlay(42, 175);
    } else {
        // PHASE 4: CHAPTER 1 COMPLETE TITLE CARD
        drawFullScreenBg(sf::Color(4, 5, 8));
        float a = std::clamp(endingPhaseTimer_ / 1.4f, 0.f, 1.f);
        std::uint8_t al = static_cast<std::uint8_t>(a * 255.f);

        sf::Text sub1 = makeCrispText(monoFont_, "FIVE NIGHTS AT NIGHTMARES // TREETIFY STUDIOS", 13);
        sub1.setFillColor(sf::Color(168, 178, 196, al));
        sf::FloatRect s1b = sub1.getGlobalBounds();
        sub1.setPosition({640.f - s1b.size.x * 0.5f, 176.f});
        window_.draw(sub1);

        sf::Text mainT = makeCrispText(font_, "CHAPTER 1 COMPLETE", 54);
        mainT.setFillColor(sf::Color(242, 245, 252, al));
        sf::FloatRect mtb = mainT.getGlobalBounds();
        mainT.setPosition({640.f - mtb.size.x * 0.5f, 214.f});
        window_.draw(mainT);

        sf::Text chName = makeCrispText(monoFont_, "THE PIZZERIA  -  ESCAPED", 20);
        chName.setFillColor(sf::Color(238, 42, 52, al));
        sf::FloatRect cnb = chName.getGlobalBounds();
        chName.setPosition({640.f - cnb.size.x * 0.5f, 294.f});
        window_.draw(chName);

        float a2 = std::clamp((endingPhaseTimer_ - 0.9f) / 1.2f, 0.f, 1.f);
        std::uint8_t al2 = static_cast<std::uint8_t>(a2 * 255.f);

        sf::Text nextT = makeCrispText(monoFont_, "TO BE CONTINUED IN CHAPTER 2 // THE CABIN", 17);
        nextT.setFillColor(sf::Color(245, 186, 66, al2));
        sf::FloatRect ntb = nextT.getGlobalBounds();
        nextT.setPosition({640.f - ntb.size.x * 0.5f, 368.f});
        window_.draw(nextT);

        sf::RectangleShape uBox({720.f, 44.f});
        uBox.setPosition({280.f, 434.f});
        uBox.setFillColor(sf::Color(24, 18, 12, static_cast<std::uint8_t>(a2 * 220.f)));
        uBox.setOutlineThickness(1.2f);
        uBox.setOutlineColor(sf::Color(225, 168, 48, al2));
        window_.draw(uBox);

        sf::Text uTxt = makeCrispText(monoFont_, "UNLOCKED:  CUSTOM NIGHT  |  EXTRAS  |  CH.1 BONUS NIGHT 6", 13);
        uTxt.setFillColor(sf::Color(255, 224, 128, al2));
        sf::FloatRect ub = uTxt.getGlobalBounds();
        uTxt.setPosition({640.f - ub.size.x * 0.5f, 448.f});
        window_.draw(uTxt);

        if (endingPhaseTimer_ > 1.2f) {
            sf::Text retT = makeCrispText(monoFont_,
                Platform::isTouchControlsEnabled() ? "TAP SCREEN TO RETURN TO MAIN MENU"
                                                   : "[ENTER / CLICK] RETURN TO MAIN MENU",
                15);
            retT.setFillColor(sf::Color(200, 210, 226, static_cast<std::uint8_t>((0.6f + 0.4f * std::sin(elapsed_ * 4.f)) * 255.f)));
            sf::FloatRect rb = retT.getGlobalBounds();
            retT.setPosition({640.f - rb.size.x * 0.5f, 558.f});
            window_.draw(retT);
        }
        drawCrtOverlay(36, 165);
    }
}

void Game::renderMainMenu() {
    // 1. Live 3D OpenGL Haunting Lurker in Right-Hand Security Corridor Shadow
    window_.pushGLStates();
    unbindSfmlGLState();
    {
        auto sz = getDrawableSize();
        glViewport(0, 0, static_cast<GLsizei>(sz.x), static_cast<GLsizei>(sz.y));
        glClearColor(0.018f, 0.019f, 0.026f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        setPerspective(48.f, static_cast<float>(sz.x) / std::max(1u, sz.y), 0.1f, 20.f);
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();

        glEnable(GL_DEPTH_TEST);
        glEnable(GL_TEXTURE_2D);
        glEnable(GL_LIGHTING);
        glEnable(GL_LIGHT0);
        glEnable(GL_LIGHT1);
        glEnable(GL_COLOR_MATERIAL);
    #if !defined(FNN_GLES)
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
#endif

        // Extremely dark eerie corridor lighting driven by 3 independent failing pizzeria bulbs
        const float tubeFlk = menuBulbs_[0].level;
        const float rimFlk  = menuBulbs_[1].level;
        const float ambFlk  = menuBulbs_[2].level;
        GLfloat amb[] = {0.026f * ambFlk + 0.010f * tubeFlk, 0.028f * ambFlk + 0.012f * tubeFlk, 0.042f * ambFlk + 0.016f * tubeFlk, 1.f};
        glLightModelfv(GL_LIGHT_MODEL_AMBIENT, amb);

        GLfloat topPos[]  = {1.15f, 2.2f, -1.2f, 1.f};
        GLfloat topDiff[] = {0.36f * tubeFlk, 0.41f * tubeFlk, 0.50f * tubeFlk, 1.f};
        GLfloat topSpec[] = {0.24f * tubeFlk, 0.26f * tubeFlk, 0.32f * tubeFlk, 1.f};
        glLightfv(GL_LIGHT0, GL_POSITION, topPos);
        glLightfv(GL_LIGHT0, GL_DIFFUSE, topDiff);
        glLightfv(GL_LIGHT0, GL_SPECULAR, topSpec);
        glLightf(GL_LIGHT0, GL_SPOT_CUTOFF, 180.f);

        GLfloat redPos[]  = {2.1f, -0.2f, -2.0f, 1.f};
        GLfloat redDiff[] = {0.44f * rimFlk, 0.03f * rimFlk, 0.05f * rimFlk, 1.f};
        glLightfv(GL_LIGHT1, GL_POSITION, redPos);
        glLightfv(GL_LIGHT1, GL_DIFFUSE, redDiff);
        glLightf(GL_LIGHT1, GL_SPOT_CUTOFF, 180.f);

        float eyeBlink = (std::fmod(elapsed_, 4.7f) > 4.55f) ? 0.08f : 1.0f;
        float eyeGlow = std::clamp((0.28f + 0.72f * menuEyeAlpha_) * eyeBlink, 0.05f, 1.0f);
        animatronics_.renderMenuLurker(menuLurkerIdx_, elapsed_, eyeGlow);

        glDisable(GL_COLOR_MATERIAL);
        glDisable(GL_LIGHT1);
        glDisable(GL_LIGHT0);
        glDisable(GL_LIGHTING);
        glDisable(GL_DEPTH_TEST);
        glBindTexture(GL_TEXTURE_2D, 0);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
    }
    unbindSfmlGLState();
    window_.popGLStates();
    window_.resetGLStates();
    window_.setView(uiView_);

    const float flk = menuLightFlicker_;

    // 2. Subtle Architectural Security Corridor Perspective Lines + Dim Overhead Fluorescent Tube
    {
        const float vx = 930.f, vy = 330.f;
        const float dw = 310.f, dh = 420.f;
        const float dx = vx - dw * 0.5f, dy = vy - dh * 0.44f;

        sf::Color wireCol(58, 72, 92, static_cast<std::uint8_t>(55.f * flk));
        sf::RectangleShape frame({dw, dh});
        frame.setPosition({dx, dy});
        frame.setFillColor(sf::Color::Transparent);
        frame.setOutlineThickness(1.5f);
        frame.setOutlineColor(wireCol);
        window_.draw(frame);

        sf::VertexArray rays(sf::PrimitiveType::Lines, 8);
        rays[0] = {{uiLeft_, uiTop_}, wireCol};       rays[1] = {{dx, dy}, wireCol};
        rays[2] = {{uiRight_, uiTop_}, wireCol};      rays[3] = {{dx + dw, dy}, wireCol};
        rays[4] = {{uiLeft_, uiBottom_}, wireCol};    rays[5] = {{dx, dy + dh}, wireCol};
        rays[6] = {{uiRight_, uiBottom_}, wireCol};   rays[7] = {{dx + dw, dy + dh}, wireCol};
        window_.draw(rays);

        // Flickering dim fluorescent ceiling bar in corridor + soft ballast bloom halo
        const float tubeFlk2 = menuBulbs_[0].level;
        if (tubeFlk2 > 0.15f) {
            sf::RectangleShape halo({156.f, 22.f});
            halo.setPosition({vx - 78.f, dy - 35.f});
            halo.setFillColor(sf::Color(185, 210, 238, static_cast<std::uint8_t>(26.f * tubeFlk2)));
            window_.draw(halo);
        }
        sf::RectangleShape tube({110.f, 4.f});
        tube.setPosition({vx - 55.f, dy - 26.f});
        tube.setFillColor(sf::Color(220, 232, 245, static_cast<std::uint8_t>(15.f + 135.f * tubeFlk2)));
        window_.draw(tube);
    }

    // 3. Left-Weighted Atmospheric Darkening Gradient (guarantees razor-sharp left-menu legibility)
    {
        sf::VertexArray grad(sf::PrimitiveType::TriangleStrip, 4);
        grad[0] = {{uiLeft_, uiTop_},     sf::Color(5, 5, 8, 235)};
        grad[1] = {{uiLeft_, uiBottom_},  sf::Color(5, 5, 8, 235)};
        grad[2] = {{760.f, uiTop_},       sf::Color(5, 5, 8, 45)};
        grad[3] = {{760.f, uiBottom_},    sf::Color(5, 5, 8, 45)};
        window_.draw(grad);
    }

    // 4. Drifting Eerie Dust Motes across Menu Corridor (full edge-to-edge screen coverage)
    const float menuSpanW = std::max(1.f, uiRight_ - uiLeft_);
    const float menuSpanH = std::max(1.f, uiBottom_ - uiTop_);
    for (size_t i = 0; i < 42 && i < dust_.size(); ++i) {
        float px = uiLeft_ + std::fmod(dust_[i].x * 36.f + elapsed_ * (7.f + static_cast<float>(i % 5) * 2.f), menuSpanW);
        float py = uiTop_ + std::fmod(menuSpanH - std::fmod(dust_[i].z * 21.f + elapsed_ * (9.f + static_cast<float>(i % 4) * 3.f), menuSpanH), menuSpanH);
        sf::CircleShape mote(1.2f + static_cast<float>(i % 3) * 0.45f);
        mote.setPosition({px, py});
        mote.setFillColor(sf::Color(200, 212, 228, static_cast<std::uint8_t>((28.f + static_cast<float>(i % 4) * 14.f) * flk)));
        window_.draw(mote);
    }

    if (!fontLoaded_) return;

    // 5. TOP CRT SURVEILLANCE HUD BAR (CAM_00 // OFFICE_FEED + Clock + 3 Stars + Audio Toggle)
    {
        sf::RectangleShape camPill({236.f, 30.f});
        camPill.setPosition({36.f, 20.f});
        camPill.setFillColor(sf::Color(6, 7, 10, 195));
        camPill.setOutlineThickness(1.f);
        camPill.setOutlineColor(sf::Color(48, 56, 70));
        window_.draw(camPill);

        bool recOn = (static_cast<int>(elapsed_ * 1.6f) % 2) == 0;
        sf::CircleShape recDot(4.5f);
        recDot.setPosition({48.f, 30.5f});
        recDot.setFillColor(recOn ? sf::Color(225, 22, 34) : sf::Color(70, 12, 16));
        window_.draw(recDot);

        sf::Text camLbl(monoFont_, "CAM_00 // OFFICE_FEED", 13);
        camLbl.setFillColor(sf::Color(205, 214, 226));
        camLbl.setPosition({65.f, 27.f});
        window_.draw(camLbl);

        int secs = static_cast<int>(elapsed_);
        int mm = (secs / 60) % 60;
        int ss = secs % 60;
        std::ostringstream clkSs;
        clkSs << "12:" << std::setw(2) << std::setfill('0') << mm << ":" << std::setw(2) << std::setfill('0') << ss << " AM";
        sf::Text clkTxt(monoFont_, clkSs.str(), 13);
        clkTxt.setFillColor(sf::Color(115, 126, 144));
        clkTxt.setPosition({288.f, 27.f});
        window_.draw(clkTxt);

        // 3-Star Award Display (Night 5, Night 6, Custom Night 20/20/20/20)
        auto drawStar = [&](sf::Vector2f center, float outerR, bool earned) {
            constexpr float kPiL = 3.14159265f;
            float innerR = outerR * 0.42f;
            sf::ConvexShape star(10);
            for (int k = 0; k < 10; ++k) {
                float r = (k % 2 == 0) ? outerR : innerR;
                float ang = -kPiL * 0.5f + static_cast<float>(k) * (kPiL / 5.f);
                star.setPoint(static_cast<size_t>(k), {center.x + std::cos(ang) * r, center.y + std::sin(ang) * r});
            }
            star.setFillColor(earned ? sf::Color(245, 200, 95) : sf::Color(20, 16, 20, 130));
            star.setOutlineThickness(1.2f);
            star.setOutlineColor(earned ? sf::Color(255, 240, 185) : sf::Color(125, 42, 48, 160));
            window_.draw(star);
        };
        drawStar({426.f, 35.f}, 10.5f, night5Completed_);
        drawStar({454.f, 35.f}, 10.5f, night6Completed_);
        drawStar({482.f, 35.f}, 10.5f, custom2020Completed_);

        // Top-right Display Mode status pill (desktop only — hidden on iOS/Touch)
        if (!Platform::isTouchControlsEnabled()) {
            sf::Text dispTag = makeCrispText(monoFont_, "[F11] " + getDisplayModeLabel(), 12);
            dispTag.setFillColor(sf::Color(164, 176, 194));
            sf::FloatRect dtb = dispTag.getGlobalBounds();
            sf::RectangleShape dispPill({dtb.size.x + 24.f, 28.f});
            dispPill.setPosition({1244.f - (dtb.size.x + 24.f), 20.f});
            dispPill.setFillColor(sf::Color(8, 10, 14, 195));
            dispPill.setOutlineThickness(1.f);
            dispPill.setOutlineColor(sf::Color(50, 58, 74));
            window_.draw(dispPill);
            dispTag.setPosition({dispPill.getPosition().x + 12.f, 26.f});
            window_.draw(dispTag);
        }
    }

    // 6. STUDIO BADGE & CHROMATIC GLITCH HORROR TITLE (Left-Aligned)
    {
        sf::RectangleShape badge({254.f, 24.f});
        badge.setPosition({68.f, 94.f});
        badge.setFillColor(sf::Color(68, 10, 16, 140));
        badge.setOutlineThickness(1.f);
        badge.setOutlineColor(sf::Color(145, 28, 36, 200));
        window_.draw(badge);

        sf::Text badgeTxt(monoFont_, "TREETIFY STUDIOS // v1.0", 12);
        badgeTxt.setFillColor(sf::Color(248, 118, 126));
        badgeTxt.setPosition({80.f, 99.f});
        window_.draw(badgeTxt);

        // Authentic periodic FNAF title flicker + chromatic aberration
        float cyc = std::fmod(elapsed_, 7.0f);
        float tAlpha = 1.0f;
        float tShift = 0.f;
        if (cyc > 1.38f && cyc < 1.46f) { tAlpha = 0.65f; tShift = -2.f; }
        else if (cyc > 1.50f && cyc < 1.56f) { tAlpha = 0.42f; tShift = 2.5f; }
        else if (cyc > 3.82f && cyc < 3.90f) { tAlpha = 0.80f; tShift = -1.5f; }
        std::uint8_t ta = static_cast<std::uint8_t>(tAlpha * 255.f);

        auto drawChromaticTitle = [&](const std::string& str, unsigned int size, float x, float y, sf::Color mainCol) {
            sf::Text rG(font_, str, size);
            rG.setFillColor(sf::Color(217, 4, 41, static_cast<std::uint8_t>(tAlpha * 165.f)));
            rG.setPosition({x - 2.5f + tShift, y});
            window_.draw(rG);

            sf::Text cG(font_, str, size);
            cG.setFillColor(sf::Color(56, 189, 248, static_cast<std::uint8_t>(tAlpha * 125.f)));
            cG.setPosition({x + 2.5f - tShift * 0.5f, y});
            window_.draw(cG);

            sf::Text mT(font_, str, size);
            mT.setFillColor(sf::Color(mainCol.r, mainCol.g, mainCol.b, ta));
            mT.setPosition({x + tShift * 0.4f, y});
            window_.draw(mT);
        };

        drawChromaticTitle("FIVE NIGHTS AT", 52, 66.f, 128.f, sf::Color(232, 238, 246));
        drawChromaticTitle("NIGHTMARES", 64, 66.f, 184.f, sf::Color(228, 22, 42));

        // Chapter 1 subtitle bar cleanly nested below the main title
        sf::RectangleShape chapAccent({3.f, 18.f});
        chapAccent.setPosition({68.f, 257.f});
        chapAccent.setFillColor(sf::Color(235, 62, 68));
        window_.draw(chapAccent);

        sf::Text chapTag = makeCrispText(monoFont_, "CHAPTER 1 // THE PIZZERIA", 13);
        chapTag.setFillColor(sf::Color(238, 178, 72));
        chapTag.setPosition({79.f, 258.f});
        window_.draw(chapTag);
    }

    // 7. SLEEK VERTICAL LEFT NAVIGATION (8 Items, Slide-Right Hover, Chromatic Glow & Inline Shift Badge)
    {
        const std::array<std::string, 8> labels = {
            "NEW GAME",
            "CONTINUE",
            "CHAPTERS",
            "CUSTOM NIGHT",
            "TUTORIAL",
            "SETTINGS",
            "EXTRAS",
            "QUIT"
        };

        auto drawPadlockIcon = [&](float lx, float ly, sf::Color col) {
            // Shackle arch
            sf::CircleShape shackle(4.2f);
            shackle.setPosition({lx + 2.3f, ly});
            shackle.setFillColor(sf::Color::Transparent);
            shackle.setOutlineThickness(1.8f);
            shackle.setOutlineColor(col);
            window_.draw(shackle);
            // Solid lock body
            sf::RectangleShape body({13.f, 9.5f});
            body.setPosition({lx, ly + 5.f});
            body.setFillColor(col);
            window_.draw(body);
            // Keyhole slit
            sf::CircleShape hole(1.5f);
            hole.setPosition({lx + 5.f, ly + 7.5f});
            hole.setFillColor(sf::Color(10, 10, 14));
            window_.draw(hole);
        };

        const bool isTouch = Platform::isTouchControlsEnabled();
        const unsigned int navPx = isTouch ? 26u : 23u;
        for (size_t i = 0; i < labels.size(); ++i) {
            int idx = static_cast<int>(i);
            bool sel = (idx == menuIdx_);
            bool locked = isMenuItemLocked(idx);
            bool denyFlash = (locked && lockedFlashTimer_ > 0.f && lockedFlashIdx_ == idx);
            float h = menuHoverAnim_[i];
            float xBase = mainMenuRects_[i].position.x + (locked ? h * 4.f : h * 10.f);
            float yBase = mainMenuRects_[i].position.y + 4.f;
            float rowH  = mainMenuRects_[i].size.y;

            // Subtle dark crimson highlight strip behind selected item
            if (h > 0.04f || denyFlash) {
                float stripAlpha = denyFlash ? 68.f : (h * (locked ? 22.f : 44.f));
                sf::RectangleShape strip({450.f * std::max(h, denyFlash ? 1.f : 0.f), rowH - 2.f});
                strip.setPosition({62.f, mainMenuRects_[i].position.y});
                strip.setFillColor(sf::Color(165, 14, 24, static_cast<std::uint8_t>(stripAlpha)));
                window_.draw(strip);

                sf::RectangleShape barL({3.5f, rowH - 6.f});
                barL.setPosition({62.f, mainMenuRects_[i].position.y + 2.f});
                barL.setFillColor(denyFlash ? sf::Color(255, 58, 68)
                                            : (locked ? sf::Color(125, 65, 70, static_cast<std::uint8_t>(h * 195.f))
                                                      : sf::Color(235, 32, 46, static_cast<std::uint8_t>(h * 255.f))));
                window_.draw(barL);
            }

            // Crimson arrow indicator (or padlock for locked items)
            if (locked) {
                drawPadlockIcon(xBase - 2.f, yBase + 7.f,
                                denyFlash ? sf::Color(245, 72, 82)
                                          : (sel ? sf::Color(175, 92, 98) : sf::Color(112, 74, 80)));
            } else if (h > 0.08f) {
                sf::Text ind = makeCrispText(monoFont_, ">", isTouch ? 22 : 20);
                ind.setFillColor(sf::Color(238, 38, 50, static_cast<std::uint8_t>(h * 255.f)));
                ind.setPosition({xBase - 2.f, yBase + 2.f});
                window_.draw(ind);
            }

            // Chromatic hover shadow on active unlocked items
            if (sel && !locked) {
                sf::Text rSh = makeCrispText(monoFont_, labels[i], navPx);
                rSh.setFillColor(sf::Color(217, 4, 41, 165));
                rSh.setPosition({xBase + 16.f, yBase + 1.f});
                window_.draw(rSh);

                sf::Text gSh = makeCrispText(monoFont_, labels[i], navPx);
                gSh.setFillColor(sf::Color(74, 222, 128, 95));
                gSh.setPosition({xBase + 20.f, yBase + 1.f});
                window_.draw(gSh);
            }

            sf::Text item = makeCrispText(monoFont_, labels[i], navPx);
            if (locked) {
                item.setFillColor(denyFlash ? sf::Color(220, 92, 98)
                                            : (sel ? sf::Color(142, 92, 98) : sf::Color(86, 66, 74)));
            } else if (i == 7) {
                item.setFillColor(sel ? sf::Color(248, 102, 108) : sf::Color(122, 132, 148));
            } else {
                item.setFillColor(sel ? sf::Color(252, 252, 255) : sf::Color(186, 196, 210));
            }
            item.setPosition({xBase + 18.f, yBase + 1.f});
            window_.draw(item);

            // Inline badges (CONTINUE night shift tag / LOCKED badge + subtle unlock tooltip)
            sf::FloatRect ib = item.getGlobalBounds();
            float tagX = xBase + 32.f + ib.size.x;
            if (i == 1) {
                sf::Text cSub = makeCrispText(monoFont_, "NIGHT " + std::to_string(std::min(5, highestUnlockedNight_)) + " // CHAPTER 1", isTouch ? 14 : 12);
                cSub.setFillColor(sf::Color(245, 168, 42, sel ? 255 : 210));
                cSub.setPosition({tagX, yBase + 8.f});
                window_.draw(cSub);
            } else if (i == 2) {
                sf::Text chSub = makeCrispText(monoFont_, "3 CHAPTERS", isTouch ? 13 : 11);
                chSub.setFillColor(sf::Color(152, 166, 186, sel ? 235 : 165));
                chSub.setPosition({tagX, yBase + 9.f});
                window_.draw(chSub);
            } else if (locked) {
                sf::RectangleShape lPill({isTouch ? 82.f : 70.f, isTouch ? 24.f : 20.f});
                lPill.setPosition({tagX, yBase + 6.f});
                lPill.setFillColor(denyFlash ? sf::Color(92, 16, 22, 220) : sf::Color(26, 16, 20, 190));
                lPill.setOutlineThickness(1.f);
                lPill.setOutlineColor(denyFlash ? sf::Color(235, 58, 66) : sf::Color(125, 52, 58));
                window_.draw(lPill);

                sf::Text lTag = makeCrispText(monoFont_, "LOCKED", isTouch ? 13 : 11);
                lTag.setFillColor(denyFlash ? sf::Color(255, 155, 160) : sf::Color(178, 86, 92));
                lTag.setPosition({tagX + 12.f, yBase + 9.f});
                window_.draw(lTag);

                if (sel || denyFlash) {
                    const char* tip = "COMPLETE CHAPTER 1 (NIGHT 5) TO UNLOCK";
                    sf::Text tipTxt = makeCrispText(monoFont_, tip, isTouch ? 13 : 11);
                    tipTxt.setFillColor(denyFlash ? sf::Color(245, 118, 122) : sf::Color(148, 122, 128));
                    tipTxt.setPosition({tagX + (isTouch ? 92.f : 80.f), yBase + 9.f});
                    window_.draw(tipTxt);
                }
            }
        }
    }

    // 8. BOTTOM SYSTEM STATUS BAR
    {
        sf::RectangleShape sep({1208.f, 1.f});
        sep.setPosition({36.f, 672.f});
        sep.setFillColor(sf::Color(44, 52, 66, 175));
        window_.draw(sep);

        sf::CircleShape okDot(4.f);
        okDot.setPosition({38.f, 687.f});
        okDot.setFillColor(sf::Color(52, 211, 153));
        window_.draw(okDot);

        sf::Text s1(monoFont_, "CAM_SYS: ONLINE   |", 12);
        s1.setFillColor(sf::Color(160, 174, 192));
        s1.setPosition({52.f, 684.f});
        window_.draw(s1);

        sf::Text s2(monoFont_, "FLASHLIGHT: CALIBRATED", 12);
        s2.setFillColor(sf::Color(240, 175, 55));
        s2.setPosition({206.f, 684.f});
        window_.draw(s2);

        if (!Platform::isTouchControlsEnabled()) {
            sf::Text delHint = makeCrispText(monoFont_, deleteHoldTimer_ > 0.f ? "ERASING SAVE DATA..." : "Hold [DEL] to reset save", 12);
            delHint.setFillColor(deleteHoldTimer_ > 0.f ? sf::Color(255, 65, 65) : sf::Color(125, 65, 70));
            sf::FloatRect db = delHint.getGlobalBounds();
            delHint.setPosition({640.f - db.size.x * 0.5f, 684.f});
            window_.draw(delHint);
        }

        sf::Text pub(monoFont_, "(c) 2026 TREETIFY STUDIOS", 12);
        pub.setFillColor(sf::Color(115, 126, 142));
        sf::FloatRect pb = pub.getLocalBounds();
        pub.setPosition({1244.f - pb.size.x, 684.f});
        window_.draw(pub);
#if defined(FNN_ANDROID)
        if (!lastCrashBanner_.empty()) {
            sf::Text crashTxt = makeCrispText(monoFont_, "LAST CRASH: " + lastCrashBanner_, 11);
            crashTxt.setFillColor(sf::Color(245, 165, 72));
            sf::FloatRect cb = crashTxt.getGlobalBounds();
            crashTxt.setPosition({640.f - cb.size.x * 0.5f, 684.f});
            window_.draw(crashTxt);
        }
#endif
    }

    // 9. CRT Scanlines, Occasional VHS Tape Tear & Deep Radial Vignette (edge-to-edge)
    {
        if (std::fmod(elapsed_, 5.8f) > 5.66f) {
            float gy = static_cast<float>((std::rand() % 640) + 40);
            sf::RectangleShape tear({uiRight_ - uiLeft_, 4.f + static_cast<float>(std::rand() % 10)});
            tear.setPosition({uiLeft_, gy});
            tear.setFillColor(sf::Color(235, 240, 248, 28));
            window_.draw(tear);
        }
    }
    drawCrtOverlay(44, 185);
}

void Game::renderChapters() {
    window_.setView(uiView_);
    drawFullScreenBg(sf::Color(5, 6, 9));
    if (!fontLoaded_) return;

    const bool isTouch = Platform::isTouchControlsEnabled();

    // Subtle atmospheric top crimson wash
    sf::RectangleShape topGlow({uiRight_ - uiLeft_, 180.f});
    topGlow.setPosition({uiLeft_, uiTop_});
    topGlow.setFillColor(sf::Color(42, 6, 10, 46));
    window_.draw(topGlow);

    // Header
    sf::Text kSub = makeCrispText(monoFont_, "STORY ARCHIVE // FIVE NIGHTS AT NIGHTMARES", 12);
    kSub.setFillColor(sf::Color(218, 86, 92));
    kSub.setPosition({62.f, 34.f});
    window_.draw(kSub);

    sf::Text title = makeCrispText(font_, "SELECT CHAPTER", 38);
    title.setFillColor(sf::Color(240, 244, 250));
    title.setPosition({62.f, 54.f});
    window_.draw(title);

    // Back button
    {
        sf::RectangleShape backBtn(chaptersBackRect_.size);
        backBtn.setPosition(chaptersBackRect_.position);
        backBtn.setFillColor(sf::Color(18, 22, 32));
        backBtn.setOutlineThickness(1.5f);
        backBtn.setOutlineColor(sf::Color(92, 104, 126));
        window_.draw(backBtn);

        sf::Text backLbl = makeCrispText(monoFont_, isTouch ? "BACK" : "[ESC] BACK", isTouch ? 16 : 13);
        backLbl.setFillColor(sf::Color(225, 232, 242));
        sf::FloatRect bb = backLbl.getGlobalBounds();
        backLbl.setPosition({chaptersBackRect_.position.x + (chaptersBackRect_.size.x - bb.size.x) * 0.5f,
                             chaptersBackRect_.position.y + (chaptersBackRect_.size.y - bb.size.y) * 0.5f - 2.f});
        window_.draw(backLbl);
    }

    struct ChapterCardInfo {
        const char* tag;
        const char* name;
        const char* status;
        const char* location;
        const char* desc;
        const char* footer;
        bool playable;
    };
    std::string ch1Status = night5Completed_ ? "COMPLETED" : "AVAILABLE";
    std::string ch1Footer = "NIGHT " + std::to_string(std::min(5, highestUnlockedNight_)) + " / 5  |  CLICK TO PLAY";
    const std::array<ChapterCardInfo, 3> cards = {{
        {"CHAPTER 01", "THE PIZZERIA", ch1Status.c_str(), "SECTOR A // ABANDONED DINER",
         "Survive five nights inside the shuttered\npizzeria. Monitor CCTV, conserve power,\nand survive when the animatronics glitch\nand force your escape through the vents.",
         ch1Footer.c_str(), true},
        {"CHAPTER 02", "THE CABIN", "COMING SOON", "SECTOR B // DEEP WOODS",
         "After escaping through the vents into\nthe fog-choked forest, flee a silent\nstalker and barricade yourself inside an\nabandoned wooden cabin... not alone.",
         "LOCKED // IN DEVELOPMENT", false},
        {"CHAPTER 03", "THE ORIGIN", "CLASSIFIED", "SECTOR C // UNDERGROUND",
         "Descend beneath the cabin floorboards\nto uncover the forgotten workshop where\nthe prototypes were built and end the\nnightmare for good.",
         "LOCKED // CLASSIFIED", false}
    }};

    auto drawPadlock = [&](float lx, float ly, sf::Color col) {
        sf::CircleShape sh(6.5f);
        sh.setPosition({lx + 3.5f, ly});
        sh.setFillColor(sf::Color::Transparent);
        sh.setOutlineThickness(2.2f);
        sh.setOutlineColor(col);
        window_.draw(sh);
        sf::RectangleShape bd({20.f, 14.f});
        bd.setPosition({lx, ly + 8.f});
        bd.setFillColor(col);
        window_.draw(bd);
        sf::CircleShape kh(2.2f);
        kh.setPosition({lx + 7.8f, ly + 12.f});
        kh.setFillColor(sf::Color(10, 10, 14));
        window_.draw(kh);
    };

    for (size_t i = 0; i < cards.size(); ++i) {
        const auto& c = cards[i];
        const auto& r = chapterCardRects_[i];
        bool sel = (static_cast<int>(i) == chapterSelIdx_);
        bool denyFlash = (!c.playable && chapterLockFlashTimer_ > 0.f && chapterLockFlashIdx_ == static_cast<int>(i));

        // Card container
        sf::RectangleShape card(r.size);
        card.setPosition(r.position);
        if (c.playable) {
            card.setFillColor(sel ? sf::Color(20, 14, 18, 242) : sf::Color(13, 15, 22, 232));
            card.setOutlineThickness(sel ? 2.2f : 1.2f);
            card.setOutlineColor(sel ? sf::Color(232, 38, 48) : sf::Color(72, 82, 102));
        } else {
            card.setFillColor(denyFlash ? sf::Color(36, 12, 16, 238) : sf::Color(10, 11, 16, 225));
            card.setOutlineThickness(denyFlash ? 2.0f : 1.2f);
            card.setOutlineColor(denyFlash ? sf::Color(238, 56, 66)
                                           : (sel ? sf::Color(118, 54, 60) : sf::Color(44, 50, 62)));
        }
        window_.draw(card);

        // Top accent bar
        sf::RectangleShape topBar({r.size.x, 4.f});
        topBar.setPosition(r.position);
        topBar.setFillColor(c.playable ? (sel ? sf::Color(238, 38, 48) : sf::Color(168, 34, 42))
                                       : (denyFlash ? sf::Color(235, 58, 66) : sf::Color(62, 42, 48)));
        window_.draw(topBar);

        // Visual atmospheric preview banner inside top half of card
        sf::RectangleShape banner({r.size.x - 28.f, 134.f});
        banner.setPosition({r.position.x + 14.f, r.position.y + 18.f});
        if (i == 0) banner.setFillColor(sf::Color(24, 10, 14));
        else if (i == 1) banner.setFillColor(sf::Color(12, 18, 16));
        else banner.setFillColor(sf::Color(14, 12, 18));
        banner.setOutlineThickness(1.f);
        banner.setOutlineColor(c.playable ? sf::Color(92, 32, 38) : sf::Color(40, 44, 54));
        window_.draw(banner);

        // Stylized atmospheric silhouettes inside banner
        if (i == 0) {
            // Pizzeria checkered strip + stage spotlight cone
            for (int k = 0; k < 14; ++k) {
                sf::RectangleShape sq({24.f, 12.f});
                sq.setPosition({banner.getPosition().x + static_cast<float>(k) * 24.2f, banner.getPosition().y + 114.f});
                sq.setFillColor((k % 2 == 0) ? sf::Color(205, 210, 220, 45) : sf::Color(18, 20, 26, 95));
                window_.draw(sq);
            }
            sf::Text bigNum = makeCrispText(font_, "01", 62);
            bigNum.setFillColor(sf::Color(225, 34, 46, sel ? 185 : 120));
            bigNum.setPosition({banner.getPosition().x + 18.f, banner.getPosition().y + 24.f});
            window_.draw(bigNum);
            sf::Text rec = makeCrispText(monoFont_, "REC // CAM 1A - STAGE", 11);
            rec.setFillColor(sf::Color(235, 86, 92, 210));
            rec.setPosition({banner.getPosition().x + 16.f, banner.getPosition().y + 10.f});
            window_.draw(rec);
        } else {
            sf::Text bigNum = makeCrispText(font_, i == 1 ? "02" : "03", 62);
            bigNum.setFillColor(sf::Color(95, 72, 78, denyFlash ? 165 : 85));
            bigNum.setPosition({banner.getPosition().x + 18.f, banner.getPosition().y + 24.f});
            window_.draw(bigNum);
            drawPadlock(banner.getPosition().x + banner.getSize().x - 44.f,
                        banner.getPosition().y + 52.f,
                        denyFlash ? sf::Color(245, 72, 82) : sf::Color(125, 82, 88));
            sf::Text sig = makeCrispText(monoFont_, i == 1 ? "SIGNAL LOST // WOODS" : "ARCHIVE SEALED", 11);
            sig.setFillColor(sf::Color(128, 108, 114));
            sig.setPosition({banner.getPosition().x + 16.f, banner.getPosition().y + 10.f});
            window_.draw(sig);
        }

        // Status pill
        sf::RectangleShape sPill({124.f, 24.f});
        sPill.setPosition({r.position.x + 20.f, r.position.y + 168.f});
        sPill.setFillColor(c.playable ? (night5Completed_ ? sf::Color(48, 38, 12, 210) : sf::Color(16, 46, 30, 210))
                                      : sf::Color(36, 16, 20, 200));
        sPill.setOutlineThickness(1.f);
        sPill.setOutlineColor(c.playable ? (night5Completed_ ? sf::Color(245, 192, 58) : sf::Color(58, 212, 138))
                                         : sf::Color(138, 52, 58));
        window_.draw(sPill);

        sf::Text sTxt = makeCrispText(monoFont_, c.status, 11);
        sTxt.setFillColor(c.playable ? (night5Completed_ ? sf::Color(255, 224, 120) : sf::Color(132, 248, 185))
                                     : sf::Color(215, 116, 122));
        sTxt.setPosition({sPill.getPosition().x + 12.f, sPill.getPosition().y + 5.f});
        window_.draw(sTxt);

        // Chapter Tag + Title + Location
        sf::Text cTag = makeCrispText(monoFont_, c.tag, 12);
        cTag.setFillColor(c.playable ? sf::Color(238, 178, 72) : sf::Color(120, 126, 140));
        cTag.setPosition({r.position.x + 20.f, r.position.y + 204.f});
        window_.draw(cTag);

        sf::Text cName = makeCrispText(font_, c.name, 28);
        cName.setFillColor(c.playable ? sf::Color(245, 248, 255) : sf::Color(136, 140, 152));
        cName.setPosition({r.position.x + 20.f, r.position.y + 222.f});
        window_.draw(cName);

        sf::Text cLoc = makeCrispText(monoFont_, c.location, 11);
        cLoc.setFillColor(c.playable ? sf::Color(152, 164, 184) : sf::Color(92, 96, 110));
        cLoc.setPosition({r.position.x + 20.f, r.position.y + 260.f});
        window_.draw(cLoc);

        // Description
        sf::Text cDesc = makeCrispText(monoFont_, c.desc, 13);
        cDesc.setLineSpacing(1.42f);
        cDesc.setFillColor(c.playable ? sf::Color(200, 208, 222) : sf::Color(112, 118, 132));
        cDesc.setPosition({r.position.x + 20.f, r.position.y + 292.f});
        window_.draw(cDesc);

        // Bottom CTA bar inside card
        sf::RectangleShape cta({r.size.x - 36.f, 44.f});
        cta.setPosition({r.position.x + 18.f, r.position.y + r.size.y - 60.f});
        if (c.playable) {
            cta.setFillColor(sel ? sf::Color(178, 24, 34) : sf::Color(96, 18, 24));
            cta.setOutlineThickness(1.5f);
            cta.setOutlineColor(sel ? sf::Color(255, 118, 124) : sf::Color(185, 42, 50));
        } else {
            cta.setFillColor(denyFlash ? sf::Color(72, 18, 22) : sf::Color(22, 18, 22));
            cta.setOutlineThickness(1.f);
            cta.setOutlineColor(denyFlash ? sf::Color(235, 62, 70) : sf::Color(76, 48, 54));
        }
        window_.draw(cta);

        sf::Text ctaTxt = makeCrispText(monoFont_, c.footer, 13);
        ctaTxt.setFillColor(c.playable ? sf::Color(252, 248, 248)
                                       : (denyFlash ? sf::Color(255, 142, 148) : sf::Color(138, 96, 102)));
        sf::FloatRect cb = ctaTxt.getGlobalBounds();
        ctaTxt.setPosition({cta.getPosition().x + (cta.getSize().x - cb.size.x) * 0.5f,
                            cta.getPosition().y + (cta.getSize().y - cb.size.y) * 0.5f - 2.f});
        window_.draw(ctaTxt);
    }

    // Bottom hint bar
    sf::Text hint = makeCrispText(monoFont_,
        isTouch ? "TAP CHAPTER 1 TO CONTINUE YOUR SHIFT"
                : "[LEFT / RIGHT] SELECT CHAPTER  |  [ENTER / CLICK] PLAY  |  [ESC] BACK", 12);
    hint.setFillColor(sf::Color(124, 134, 152));
    sf::FloatRect hb = hint.getGlobalBounds();
    hint.setPosition({640.f - hb.size.x * 0.5f, 654.f});
    window_.draw(hint);

    drawCrtOverlay(38, 155);
}

void Game::renderExtras() {
    window_.setView(uiView_);
    drawFullScreenBg(sf::Color(6, 7, 10));
    if (!fontLoaded_) return;

    // Header bar
    sf::Text kSub(monoFont_, "CLASSIFIED // SURVEILLANCE ARCHIVE", 12);
    kSub.setFillColor(sf::Color(135, 145, 162));
    kSub.setPosition({62.f, 34.f});
    window_.draw(kSub);

    sf::Text title(font_, "EXTRAS  //  3D ANIMATRONIC DOSSIERS", 32);
    title.setFillColor(sf::Color(236, 240, 246));
    title.setPosition({62.f, 52.f});
    window_.draw(title);

    sf::RectangleShape backBtn(extrasBackRect_.size);
    backBtn.setPosition(extrasBackRect_.position);
    backBtn.setFillColor(sf::Color(18, 22, 30));
    backBtn.setOutlineThickness(1.5f);
    backBtn.setOutlineColor(sf::Color(86, 98, 116));
    window_.draw(backBtn);
    sf::Text backLbl(monoFont_, "[ESC] BACK", 14);
    backLbl.setFillColor(sf::Color(218, 226, 236));
    sf::FloatRect bb = backLbl.getLocalBounds();
    backLbl.setPosition({extrasBackRect_.position.x + (extrasBackRect_.size.x - bb.size.x) * 0.5f - bb.position.x,
                         extrasBackRect_.position.y + 9.f});
    window_.draw(backLbl);

    // 5 Character Tabs
    const std::array<std::string, 5> tabNames = {
        "01 // FREDDY", "02 // BONNIE", "03 // CHICA", "04 // FOXY", "05 // CUPCAKE"
    };
    for (size_t i = 0; i < tabNames.size(); ++i) {
        bool sel = (static_cast<int>(i) == extrasIdx_);
        sf::RectangleShape tb(extrasTabRects_[i].size);
        tb.setPosition(extrasTabRects_[i].position);
        tb.setFillColor(sel ? sf::Color(88, 16, 24, 215) : sf::Color(16, 18, 24, 220));
        tb.setOutlineThickness(1.5f);
        tb.setOutlineColor(sel ? sf::Color(225, 38, 50) : sf::Color(58, 66, 80));
        window_.draw(tb);

        sf::Text tl(monoFont_, tabNames[i], 14);
        tl.setFillColor(sel ? sf::Color(255, 220, 224) : sf::Color(158, 168, 184));
        sf::FloatRect tlb = tl.getLocalBounds();
        tl.setPosition({extrasTabRects_[i].position.x + (extrasTabRects_[i].size.x - tlb.size.x) * 0.5f - tlb.position.x,
                        extrasTabRects_[i].position.y + 9.f});
        window_.draw(tl);
    }

    // Left panel frame for Live 3D Model Viewer
    sf::FloatRect viewRect({62.f, 166.f}, {500.f, 416.f});
    sf::RectangleShape vpBg(viewRect.size);
    vpBg.setPosition(viewRect.position);
    vpBg.setFillColor(sf::Color(9, 10, 14));
    vpBg.setOutlineThickness(2.f);
    vpBg.setOutlineColor(sf::Color(98, 34, 42));
    window_.draw(vpBg);

    // Render Live Interactive 360-deg 3D Model inside viewRect
    window_.pushGLStates();
    unbindSfmlGLState();
    {
        auto sz = getDrawableSize();
        const float u0 = (viewRect.position.x - uiLeft_) / std::max(1.f, uiRight_ - uiLeft_);
        const float u1 = (viewRect.position.x + viewRect.size.x - uiLeft_) / std::max(1.f, uiRight_ - uiLeft_);
        const float v0 = (viewRect.position.y - uiTop_) / std::max(1.f, uiBottom_ - uiTop_);
        const float v1 = (viewRect.position.y + viewRect.size.y - uiTop_) / std::max(1.f, uiBottom_ - uiTop_);
        const int gx = static_cast<int>(u0 * static_cast<float>(sz.x)) + 2;
        const int gw = std::max(1, static_cast<int>((u1 - u0) * static_cast<float>(sz.x)) - 4);
        const int gh = std::max(1, static_cast<int>((v1 - v0) * static_cast<float>(sz.y)) - 4);
        const int gyTop = static_cast<int>(v0 * static_cast<float>(sz.y)) + 2;
        const int gy = std::max(0, static_cast<int>(sz.y) - (gyTop + gh));

        glEnable(GL_SCISSOR_TEST);
        glScissor(gx, gy, gw, gh);
        glViewport(gx, gy, gw, gh);
        glClearColor(0.03f, 0.032f, 0.045f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        setPerspective(44.f, static_cast<float>(gw) / static_cast<float>(gh), 0.1f, 20.f);
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();

        glEnable(GL_DEPTH_TEST);
        glEnable(GL_TEXTURE_2D);
        glEnable(GL_LIGHTING);
        glEnable(GL_LIGHT0);
        glEnable(GL_LIGHT1);
        glEnable(GL_COLOR_MATERIAL);
    #if !defined(FNN_GLES)
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
#endif

        if (extrasLightMode_ == 1) {
            // STUDIO INSPECTION LIGHT
            GLfloat amb[]  = {0.26f, 0.26f, 0.29f, 1.f};
            GLfloat diff[] = {0.92f, 0.90f, 0.88f, 1.f};
            GLfloat rim[]  = {0.35f, 0.42f, 0.55f, 1.f};
            GLfloat p0[]   = {1.4f, 1.6f, 2.2f, 1.f};
            GLfloat p1[]   = {-1.8f, 1.2f, -1.6f, 1.f};
            glLightModelfv(GL_LIGHT_MODEL_AMBIENT, amb);
            glLightfv(GL_LIGHT0, GL_POSITION, p0); glLightfv(GL_LIGHT0, GL_DIFFUSE, diff);
            glLightfv(GL_LIGHT1, GL_POSITION, p1); glLightfv(GL_LIGHT1, GL_DIFFUSE, rim);
        } else if (extrasLightMode_ == 2) {
            // DARK EYES HORROR SILHOUETTE
            GLfloat amb[]  = {0.03f, 0.03f, 0.04f, 1.f};
            GLfloat diff[] = {0.14f, 0.16f, 0.22f, 1.f};
            GLfloat rim[]  = {0.28f, 0.04f, 0.05f, 1.f};
            GLfloat p0[]   = {0.f, 2.4f, 1.0f, 1.f};
            GLfloat p1[]   = {-1.4f, 0.8f, -1.5f, 1.f};
            glLightModelfv(GL_LIGHT_MODEL_AMBIENT, amb);
            glLightfv(GL_LIGHT0, GL_POSITION, p0); glLightfv(GL_LIGHT0, GL_DIFFUSE, diff);
            glLightfv(GL_LIGHT1, GL_POSITION, p1); glLightfv(GL_LIGHT1, GL_DIFFUSE, rim);
        } else {
            // CRIMSON HORROR KEY LIGHT
            GLfloat amb[]  = {0.10f, 0.08f, 0.11f, 1.f};
            GLfloat diff[] = {0.72f, 0.64f, 0.62f, 1.f};
            GLfloat rim[]  = {0.68f, 0.10f, 0.14f, 1.f};
            GLfloat p0[]   = {1.2f, 1.8f, 2.0f, 1.f};
            GLfloat p1[]   = {-1.8f, 0.9f, -1.2f, 1.f};
            glLightModelfv(GL_LIGHT_MODEL_AMBIENT, amb);
            glLightfv(GL_LIGHT0, GL_POSITION, p0); glLightfv(GL_LIGHT0, GL_DIFFUSE, diff);
            glLightfv(GL_LIGHT1, GL_POSITION, p1); glLightfv(GL_LIGHT1, GL_DIFFUSE, rim);
        }
        glLightf(GL_LIGHT0, GL_SPOT_CUTOFF, 180.f);
        glLightf(GL_LIGHT1, GL_SPOT_CUTOFF, 180.f);

        animatronics_.renderExtrasShowcase(extrasIdx_, extrasYawDeg_, extrasPoseMode_, elapsed_);

        glDisable(GL_COLOR_MATERIAL);
        glDisable(GL_LIGHT1);
        glDisable(GL_LIGHT0);
        glDisable(GL_LIGHTING);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_SCISSOR_TEST);
        glBindTexture(GL_TEXTURE_2D, 0);
        glViewport(0, 0, static_cast<GLsizei>(sz.x), static_cast<GLsizei>(sz.y));
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
    }
    unbindSfmlGLState();
    window_.popGLStates();
    window_.resetGLStates();
    window_.setView(uiView_);

    // Controls below 3D viewport
    const char* poseLabels[3]  = {"ACTIVE IDLE", "HOSTILE", "SHUTDOWN"};
    const char* lightLabels[3] = {"CRIMSON", "STUDIO", "DARK EYES"};
    auto drawCtrl = [&](const sf::FloatRect& r, const std::string& lbl) {
        sf::RectangleShape b(r.size);
        b.setPosition(r.position);
        b.setFillColor(sf::Color(16, 20, 28));
        b.setOutlineThickness(1.5f);
        b.setOutlineColor(sf::Color(92, 104, 122));
        window_.draw(b);
        sf::Text t(monoFont_, lbl, 13);
        t.setFillColor(sf::Color(232, 238, 245));
        t.setPosition({r.position.x + 12.f, r.position.y + 10.f});
        window_.draw(t);
    };
    drawCtrl(extrasPoseRect_,  std::string("[P] POSE: ") + poseLabels[extrasPoseMode_]);
    drawCtrl(extrasLightRect_, std::string("[L] LIGHT: ") + lightLabels[extrasLightMode_]);

    sf::Text dragHint(monoFont_, "DRAG MODEL OR [A / D] TO ROTATE 360 DEG", 12);
    dragHint.setFillColor(sf::Color(125, 136, 154));
    dragHint.setPosition({64.f, 646.f});
    window_.draw(dragHint);

    // Right Panel: Classified Surveillance Dossier
    sf::RectangleShape docBg({636.f, 480.f});
    docBg.setPosition({586.f, 166.f});
    docBg.setFillColor(sf::Color(12, 14, 20, 235));
    docBg.setOutlineThickness(1.5f);
    docBg.setOutlineColor(sf::Color(54, 64, 78));
    window_.draw(docBg);

    struct DossierEntry {
        const char* code;
        const char* threat;
        const char* summary;
        const char* b1;
        const char* b2;
        const char* b3;
    };
    static const std::array<DossierEntry, 5> kDocs = {{
        {"UNIT-01 // NIGHTMARE FREDDY", "CLASS-S // STAGE STALK & SUPPORT",
         "Starts on Show Stage (CAM 1A); stage timer scales with AI level.\nOnce off-stage, he prowls permanently & returns to Dining Room between attacks.",
         "> Right Door Attack: Listen for Freddles audio and shut Right Door.",
         "> Animatronic Support: His 3D laugh pushes Bonnie/Foxy straight to Stage 4 or frees Chica.",
         "> Free Roam: If you cross paths outside Office, turn OFF your flashlight within 3.0s!"},
        {"UNIT-02 // WITHERED BONNIE", "CLASS-A // BACKSTAGE ESCALATION",
         "Lurks inside Backstage (CAM 5), progressing through 4 increasingly\nhostile postures toward the surveillance lens.",
         "> Stage 1-3: Dormant -> Awareness -> Threatening advance.",
         "> Stage 4 Warning: Flashlight flickers & CAM 5 flashes warning (!).",
         "> Press [X] Shock ONLY at Stage 4. Early shock triggers instant attack."},
        {"UNIT-03 // NIGHTMARE CHICA", "CLASS-A // SHUTDOWN & MUSIC BOX",
         "Remains powered down in the Kitchen corner until activated. Awakens\nin 5 smooth phases and roams freely when Music Box drains.",
         "> Wind Music Box on CAM 6 [R] or trigger [V] Reverse Recall.",
         "> If illuminated while roaming, turn flashlight OFF within 2.0s.",
         "> Never rely on Right Door against Chica (deploys Nightmare Cupcake)."},
        {"UNIT-04 // NIGHTMARE FOXY", "CLASS-S // PIRATE COVE INTERCEPT",
         "Stalks behind solid Pirate Cove curtains (CAM 1C) across 4 expressive\nstages before sprinting full-speed down West Hall.",
         "> Stage 1-4: Hidden -> Observing -> Pulling Curtains -> Coiled Lunge.",
         "> Close Left Door [E] before arrival to force a retreat.",
         "> If inside Office, shine flashlight 3.0s to repel (costs 25% power)."},
        {"UNIT-05 // NIGHTMARE CUPCAKE", "CLASS-B // SECONDARY OFFICE HAZARD",
         "Deployed automatically if the Right Blast Door is shut to block\nNightmare Chica during pursuit or active roaming.",
         "> Triggers Office light flicker warning upon deployment.",
         "> Closes in via the Left Doorway; seal Left Door to intercept.",
         "> Automatically cancelled if a facility-wide Power Outage occurs."}
    }};
    const auto& doc = kDocs[static_cast<size_t>(std::clamp(extrasIdx_, 0, 4))];

    sf::Text dSub(monoFont_, "SURVEILLANCE FILE", 12);
    dSub.setFillColor(sf::Color(122, 134, 152));
    dSub.setPosition({616.f, 190.f});
    window_.draw(dSub);

    sf::Text dTitle(font_, doc.code, 26);
    dTitle.setFillColor(sf::Color(240, 244, 250));
    dTitle.setPosition({616.f, 212.f});
    window_.draw(dTitle);

    sf::RectangleShape tBadge({340.f, 28.f});
    tBadge.setPosition({616.f, 254.f});
    tBadge.setFillColor(sf::Color(72, 14, 22, 185));
    tBadge.setOutlineThickness(1.f);
    tBadge.setOutlineColor(sf::Color(185, 36, 46));
    window_.draw(tBadge);

    sf::Text tLbl(monoFont_, doc.threat, 13);
    tLbl.setFillColor(sf::Color(255, 135, 142));
    tLbl.setPosition({628.f, 260.f});
    window_.draw(tLbl);

    auto wrapToWidth = [&](const std::string& raw, unsigned int px, float maxW) -> std::string {
        std::string out;
        std::istringstream paraStream(raw);
        std::string para;
        bool firstPara = true;
        while (std::getline(paraStream, para)) {
            if (!firstPara) out += '\n';
            firstPara = false;
            std::istringstream wordStream(para);
            std::string word, line;
            while (wordStream >> word) {
                std::string cand = line.empty() ? word : (line + " " + word);
                sf::Text probe(monoFont_, cand, px);
                if (!line.empty() && probe.getLocalBounds().size.x > maxW) {
                    out += line + "\n";
                    line = word;
                } else {
                    line = cand;
                }
            }
            out += line;
        }
        return out;
    };

    const float kDocMaxW = 574.f;
    sf::Text dSum(monoFont_, wrapToWidth(doc.summary, 14u, kDocMaxW), 14u);
    dSum.setLineSpacing(1.38f);
    dSum.setFillColor(sf::Color(205, 214, 226));
    dSum.setPosition({616.f, 296.f});
    window_.draw(dSum);

    float divY = std::max(368.f, dSum.getGlobalBounds().position.y + dSum.getGlobalBounds().size.y + 14.f);
    sf::RectangleShape div({576.f, 1.f});
    div.setPosition({616.f, divY});
    div.setFillColor(sf::Color(52, 62, 76));
    window_.draw(div);

    sf::Text intelH(monoFont_, "BEHAVIORAL INTEL", 14u);
    intelH.setFillColor(sf::Color(245, 175, 48));
    intelH.setPosition({616.f, divY + 14.f});
    window_.draw(intelH);

    const char* bullets[3] = {doc.b1, doc.b2, doc.b3};
    float bY = divY + 42.f;
    for (int k = 0; k < 3; ++k) {
        sf::Text bTxt(monoFont_, wrapToWidth(bullets[k], 13u, kDocMaxW), 13u);
        bTxt.setLineSpacing(1.30f);
        bTxt.setFillColor(sf::Color(178, 188, 204));
        bTxt.setPosition({616.f, bY});
        window_.draw(bTxt);
        bY += bTxt.getGlobalBounds().size.y + 13.f;
    }

    // Chapter 1 Bonus Shift: Night 6 launch card inside Extras / Dossiers
    {
        sf::RectangleShape n6Btn(extrasNight6Rect_.size);
        n6Btn.setPosition(extrasNight6Rect_.position);
        n6Btn.setFillColor(extrasNight6Hover_ ? sf::Color(115, 18, 26, 242) : sf::Color(58, 12, 18, 225));
        n6Btn.setOutlineThickness(extrasNight6Hover_ ? 2.f : 1.3f);
        n6Btn.setOutlineColor(extrasNight6Hover_ ? sf::Color(255, 104, 112) : sf::Color(196, 46, 54));
        window_.draw(n6Btn);

        sf::Text n6Top = makeCrispText(monoFont_, "CHAPTER 1 BONUS SHIFT // [6] OR CLICK TO LAUNCH", 11);
        n6Top.setFillColor(sf::Color(245, 178, 62));
        n6Top.setPosition({extrasNight6Rect_.position.x + 18.f, extrasNight6Rect_.position.y + 8.f});
        window_.draw(n6Top);

        sf::Text n6Main = makeCrispText(font_, "PLAY NIGHT 6 - FINAL CHALLENGE", 19);
        n6Main.setFillColor(sf::Color(250, 248, 252));
        n6Main.setPosition({extrasNight6Rect_.position.x + 18.f, extrasNight6Rect_.position.y + 24.f});
        window_.draw(n6Main);

        sf::RectangleShape n6Tag({114.f, 24.f});
        n6Tag.setPosition({extrasNight6Rect_.position.x + extrasNight6Rect_.size.x - 130.f,
                           extrasNight6Rect_.position.y + 15.f});
        n6Tag.setFillColor(night6Completed_ ? sf::Color(52, 42, 12, 225) : sf::Color(92, 14, 20, 225));
        n6Tag.setOutlineThickness(1.f);
        n6Tag.setOutlineColor(night6Completed_ ? sf::Color(248, 198, 62) : sf::Color(235, 62, 68));
        window_.draw(n6Tag);

        sf::Text n6Badge = makeCrispText(monoFont_, night6Completed_ ? "CLEARED" : "EXTREME", 11);
        n6Badge.setFillColor(night6Completed_ ? sf::Color(255, 228, 128) : sf::Color(255, 142, 148));
        sf::FloatRect nb = n6Badge.getGlobalBounds();
        n6Badge.setPosition({n6Tag.getPosition().x + (n6Tag.getSize().x - nb.size.x) * 0.5f,
                             n6Tag.getPosition().y + 5.f});
        window_.draw(n6Badge);
    }

    // Subtle CRT scanlines across full edge-to-edge Extras screen
    drawCrtOverlay(34, 0);
}

void Game::renderPreNightIntro() {
    window_.setView(uiView_);
    drawFullScreenBg(sf::Color(6, 7, 10));
    if (!fontLoaded_) return;

    if (Platform::isTouchControlsEnabled()) {
        // Mobile-First Visual Touch Controls Briefing (ZERO PC keyboard/mouse prompts)
        sf::Text kSub = makeCrispText(monoFont_, "SHIFT BRIEFING // TOUCH CONTROLS GUIDE", 14);
        kSub.setFillColor(sf::Color(225, 92, 98));
        kSub.setPosition({62.f, 22.f});
        window_.draw(kSub);

        sf::Text title = makeCrispText(font_, "HOW TO CONTROL", 36);
        title.setFillColor(sf::Color(240, 244, 250));
        title.setPosition({62.f, 42.f});
        window_.draw(title);

        // Large touch-friendly BACK button (no [ESC])
        {
            sf::RectangleShape b(tutorialBackRect_.size);
            b.setPosition(tutorialBackRect_.position);
            b.setFillColor(sf::Color(18, 22, 32));
            b.setOutlineThickness(1.8f);
            b.setOutlineColor(sf::Color(102, 114, 136));
            window_.draw(b);
            sf::Text bt = makeCrispText(monoFont_, "BACK", 19);
            bt.setFillColor(sf::Color(232, 238, 248));
            sf::FloatRect bb = bt.getGlobalBounds();
            bt.setPosition({tutorialBackRect_.position.x + (tutorialBackRect_.size.x - bb.size.x) * 0.5f,
                            tutorialBackRect_.position.y + (tutorialBackRect_.size.y - bb.size.y) * 0.5f - 2.f});
            window_.draw(bt);
        }

        sf::RectangleShape topRule({1160.f, 1.f});
        topRule.setPosition({62.f, 94.f});
        topRule.setFillColor(sf::Color(44, 54, 70));
        window_.draw(topRule);

        // Left Card: Visual Phone Screen Touch Diagram
        sf::RectangleShape diagCard({566.f, 464.f});
        diagCard.setPosition({62.f, 112.f});
        diagCard.setFillColor(sf::Color(11, 13, 19, 242));
        diagCard.setOutlineThickness(1.5f);
        diagCard.setOutlineColor(sf::Color(52, 62, 80));
        window_.draw(diagCard);

        sf::RectangleShape diagTop({566.f, 3.f});
        diagTop.setPosition({62.f, 112.f});
        diagTop.setFillColor(sf::Color(245, 168, 42));
        window_.draw(diagTop);

        sf::Text dHdr = makeCrispText(monoFont_, "SCREEN LAYOUT DIAGRAM", 16);
        dHdr.setFillColor(sf::Color(245, 168, 42));
        dHdr.setPosition({88.f, 132.f});
        window_.draw(dHdr);

        // Mock Landscape iPhone Frame inside card
        sf::RectangleShape phone({496.f, 272.f});
        phone.setPosition({97.f, 174.f});
        phone.setFillColor(sf::Color(16, 20, 28));
        phone.setOutlineThickness(2.5f);
        phone.setOutlineColor(sf::Color(92, 106, 128));
        window_.draw(phone);

        // Center divider between Left Movement Zone & Right Look Zone
        sf::RectangleShape midLine({1.5f, 248.f});
        midLine.setPosition({345.f, 186.f});
        midLine.setFillColor(sf::Color(70, 82, 102, 140));
        window_.draw(midLine);

        // Left Thumbstick illustration
        sf::CircleShape stickRing(54.f);
        stickRing.setOrigin({54.f, 54.f});
        stickRing.setPosition({206.f, 356.f});
        stickRing.setFillColor(sf::Color(24, 28, 38, 190));
        stickRing.setOutlineThickness(2.2f);
        stickRing.setOutlineColor(sf::Color(245, 168, 42));
        window_.draw(stickRing);

        sf::CircleShape stickKnob(22.f);
        stickKnob.setOrigin({22.f, 22.f});
        stickKnob.setPosition({206.f, 356.f});
        stickKnob.setFillColor(sf::Color(225, 42, 54, 220));
        stickKnob.setOutlineThickness(2.f);
        stickKnob.setOutlineColor(sf::Color(245, 245, 250));
        window_.draw(stickKnob);

        sf::Text lZone = makeCrispText(monoFont_, "MOVE + SPRINT", 15);
        lZone.setFillColor(sf::Color(250, 204, 92));
        lZone.setPosition({140.f, 210.f});
        window_.draw(lZone);

        sf::Text lSub = makeCrispText(monoFont_, "PUSH OUTER RING\nTO SPRINT", 13);
        lSub.setFillColor(sf::Color(175, 186, 204));
        lSub.setPosition({140.f, 236.f});
        window_.draw(lSub);

        // Right Look Zone + Action Buttons illustration
        sf::Text rZone = makeCrispText(monoFont_, "DRAG TO LOOK 360", 15);
        rZone.setFillColor(sf::Color(115, 205, 255));
        rZone.setPosition({378.f, 210.f});
        window_.draw(rZone);

        auto drawMiniBtn = [&](float bx, float by, float bw, float bh, const char* txt, sf::Color col) {
            sf::RectangleShape mb({bw, bh});
            mb.setPosition({bx, by});
            mb.setFillColor(sf::Color(col.r / 4, col.g / 4, col.b / 4, 230));
            mb.setOutlineThickness(1.6f);
            mb.setOutlineColor(col);
            window_.draw(mb);
            sf::Text mt = makeCrispText(monoFont_, txt, 12);
            mt.setFillColor(sf::Color(242, 246, 252));
            sf::FloatRect tb = mt.getGlobalBounds();
            mt.setPosition({bx + (bw - tb.size.x) * 0.5f, by + (bh - tb.size.y) * 0.5f - 1.f});
            window_.draw(mt);
        };
        drawMiniBtn(510.f, 294.f, 64.f, 54.f, "CAM",    sf::Color(92, 178, 245));
        drawMiniBtn(510.f, 360.f, 64.f, 64.f, "LIGHT",  sf::Color(250, 192, 64));
        drawMiniBtn(436.f, 314.f, 64.f, 52.f, "DOOR",   sf::Color(52, 211, 153));
        drawMiniBtn(436.f, 376.f, 64.f, 48.f, "CROUCH", sf::Color(238, 88, 92));

        sf::Text multiHint = makeCrispText(monoFont_, "SUPPORTS SIMULTANEOUS MULTI-TOUCH\nWALK, LOOK & TOGGLE FLASHLIGHT AT ONCE", 14);
        multiHint.setLineSpacing(1.4f);
        multiHint.setFillColor(sf::Color(178, 190, 208));
        multiHint.setPosition({97.f, 476.f});
        window_.draw(multiHint);

        // Right Card: 4 Large Readable Touch Control Descriptions
        sf::RectangleShape infoCard({572.f, 464.f});
        infoCard.setPosition({650.f, 112.f});
        infoCard.setFillColor(sf::Color(11, 13, 19, 242));
        infoCard.setOutlineThickness(1.5f);
        infoCard.setOutlineColor(sf::Color(52, 62, 80));
        window_.draw(infoCard);

        sf::RectangleShape infoTop({572.f, 3.f});
        infoTop.setPosition({650.f, 112.f});
        infoTop.setFillColor(sf::Color(52, 211, 153));
        window_.draw(infoTop);

        struct TouchRule { const char* badge; const char* body; sf::Color accent; };
        const std::array<TouchRule, 4> rules = {{
            {"LEFT THUMBSTICK",  "Drag anywhere on the left side to move.\nPush to the outer ring to sprint.", sf::Color(245, 168, 42)},
            {"RIGHT SCREEN",     "Drag anywhere on the right half to look.\nAdjust speed anytime in Settings.", sf::Color(92, 178, 245)},
            {"ACTION BUTTONS",   "Tap LIGHT for Flashlight, DOOR/USE for\ndoors & pickups, CROUCH to hide.", sf::Color(52, 211, 153)},
            {"CCTV MONITOR",     "Tap CAM to open tablet. Tap cameras on\nmap, tap SHOCK, or hold WIND BOX.", sf::Color(235, 78, 88)}
        }};
        for (size_t i = 0; i < rules.size(); ++i) {
            float ry = 136.f + static_cast<float>(i) * 106.f;
            sf::RectangleShape box({524.f, 92.f});
            box.setPosition({674.f, ry});
            box.setFillColor(sf::Color(16, 20, 28, 225));
            box.setOutlineThickness(1.2f);
            box.setOutlineColor(sf::Color(48, 58, 76));
            window_.draw(box);

            sf::RectangleShape accentBar({4.f, 92.f});
            accentBar.setPosition({674.f, ry});
            accentBar.setFillColor(rules[i].accent);
            window_.draw(accentBar);

            sf::Text bt = makeCrispText(monoFont_, rules[i].badge, 17);
            bt.setFillColor(rules[i].accent);
            bt.setPosition({694.f, ry + 12.f});
            window_.draw(bt);

            sf::Text bd = makeCrispText(monoFont_, rules[i].body, 15);
            bd.setLineSpacing(1.32f);
            bd.setFillColor(sf::Color(218, 226, 238));
            bd.setPosition({694.f, ry + 38.f});
            window_.draw(bd);
        }

        // Large Mobile BEGIN Button (NO [ENTER] hint!)
        sf::RectangleShape goBtn(introGoRect_.size);
        goBtn.setPosition(introGoRect_.position);
        goBtn.setFillColor(sf::Color(22, 86, 56));
        goBtn.setOutlineThickness(2.2f);
        goBtn.setOutlineColor(sf::Color(52, 211, 153));
        window_.draw(goBtn);

        sf::Text goTxt = makeCrispText(font_, "BEGIN SHIFT", 28);
        goTxt.setFillColor(sf::Color(246, 255, 250));
        sf::FloatRect gb = goTxt.getGlobalBounds();
        goTxt.setPosition({introGoRect_.position.x + (introGoRect_.size.x - gb.size.x) * 0.5f,
                           introGoRect_.position.y + (introGoRect_.size.y - gb.size.y) * 0.5f - 3.f});
        window_.draw(goTxt);

        sf::Text readyTip = makeCrispText(monoFont_, "SURVIVE FROM 12:00 AM TO 6:00 AM  |  HEADPHONES RECOMMENDED", 15);
        readyTip.setFillColor(sf::Color(154, 166, 184));
        readyTip.setPosition({62.f, 622.f});
        window_.draw(readyTip);

        drawCrtOverlay(28, 130);
        return;
    }

    sf::Text hdrTag(monoFont_, "SHIFT_BRIEFING // FIELD OPERATOR CONTROLS", 12);
    hdrTag.setFillColor(sf::Color(225, 92, 98));
    hdrTag.setPosition({92.f, 24.f});
    window_.draw(hdrTag);

    sf::RectangleShape topRule({1096.f, 1.f});
    topRule.setPosition({92.f, 46.f});
    topRule.setFillColor(sf::Color(44, 52, 66));
    window_.draw(topRule);

    sf::RectangleShape ctrlPanel({1096.f, 304.f});
    ctrlPanel.setPosition({92.f, 58.f});
    ctrlPanel.setFillColor(sf::Color(11, 13, 18, 238));
    ctrlPanel.setOutlineThickness(1.2f);
    ctrlPanel.setOutlineColor(sf::Color(46, 54, 70));
    window_.draw(ctrlPanel);

    const std::array<std::pair<std::string, std::string>, 6> leftCol = {{
        {"W A S D",  "Move through facility"},
        {"SHIFT",    "Sprint (drains stamina)"},
        {"C / CTRL", "Crouch & stay hidden"},
        {"E",        "Doors / Pick up Battery & Fuse"},
        {"F",        "Flashlight ON / OFF"},
        {"MOUSE",    "Look around (360 deg)"}
    }};
    const std::array<std::pair<std::string, std::string>, 6> rightCol = {{
        {"SPACE",    "Open / Close CCTV Monitor"},
        {"X",        "Shock Bonnie (CAM 5 Stage 4)"},
        {"R / V",    "Wind / Reverse Music Box (CAM 6)"},
        {"1-9, 0",   "Switch Cameras (CAM 1A-11)"},
        {"L / TAB",  "Lock / Unlock Mouse Aim"},
        {"ESC",      "Pause Shift / Return to Menu"}
    }};

    auto drawCtrlRow = [&](float x, float y, const std::string& keyStr, const std::string& desc) {
        sf::RectangleShape cap({96.f, 30.f});
        cap.setPosition({x, y});
        cap.setFillColor(sf::Color(22, 26, 36));
        cap.setOutlineThickness(1.2f);
        cap.setOutlineColor(sf::Color(168, 118, 38));
        window_.draw(cap);

        sf::Text kt(monoFont_, keyStr, 12);
        kt.setFillColor(sf::Color(248, 195, 78));
        sf::FloatRect kb = kt.getLocalBounds();
        kt.setPosition({x + (96.f - kb.size.x) * 0.5f - kb.position.x, y + 7.f});
        window_.draw(kt);

        sf::Text dt(monoFont_, desc, 16);
        dt.setFillColor(sf::Color(218, 226, 238));
        dt.setPosition({x + 114.f, y + 5.f});
        window_.draw(dt);
    };

    for (size_t i = 0; i < leftCol.size(); ++i) {
        drawCtrlRow(122.f, 82.f + static_cast<float>(i) * 44.f, leftCol[i].first, leftCol[i].second);
    }
    for (size_t i = 0; i < rightCol.size(); ++i) {
        drawCtrlRow(656.f, 82.f + static_cast<float>(i) * 44.f, rightCol[i].first, rightCol[i].second);
    }

    const float kx = 345.f;
    const float ky = 414.f;
    sf::RectangleShape kbFrame({556.f, 232.f});
    kbFrame.setPosition({kx - 16.f, ky - 16.f});
    kbFrame.setFillColor(sf::Color(12, 14, 20));
    kbFrame.setOutlineThickness(1.5f);
    kbFrame.setOutlineColor(sf::Color(58, 68, 86));
    window_.draw(kbFrame);

    auto drawKey = [&](float x, float y, float w, float h, const std::string& label, bool active) {
        sf::RectangleShape key({w, h});
        key.setPosition({x, y});
        key.setFillColor(active ? sf::Color(196, 138, 36) : sf::Color(22, 26, 34));
        key.setOutlineThickness(1.2f);
        key.setOutlineColor(active ? sf::Color(250, 212, 112) : sf::Color(62, 70, 86));
        window_.draw(key);

        sf::Text kt(monoFont_, label, label.size() > 2 ? 10u : 13u);
        kt.setFillColor(active ? sf::Color(14, 12, 8) : sf::Color(168, 178, 194));
        sf::FloatRect kb = kt.getLocalBounds();
        kt.setPosition({x + (w - kb.size.x) * 0.5f - kb.position.x, y + (h - kb.size.y) * 0.5f - kb.position.y});
        window_.draw(kt);
    };

    drawKey(kx, ky, 46.f, 34.f, "ESC", true);
    for (int i = 1; i <= 9; ++i) {
        drawKey(kx + 54.f + static_cast<float>(i - 1) * 40.f, ky, 34.f, 34.f, std::to_string(i), true);
    }
    drawKey(kx + 414.f, ky, 34.f, 34.f, "0", true);
    drawKey(kx + 454.f, ky, 68.f, 34.f, "BKSP", false);

    drawKey(kx, ky + 42.f, 52.f, 36.f, "TAB", true);
    const std::array<std::pair<std::string, bool>, 10> r1 = {{
        {"Q", false}, {"W", true}, {"E", true}, {"R", true}, {"T", false},
        {"Y", false}, {"U", false}, {"I", false}, {"O", false}, {"P", false}
    }};
    for (size_t i = 0; i < r1.size(); ++i) {
        drawKey(kx + 58.f + static_cast<float>(i) * 42.f, ky + 42.f, 36.f, 36.f, r1[i].first, r1[i].second);
    }

    drawKey(kx, ky + 84.f, 64.f, 36.f, "CAPS", false);
    const std::array<std::pair<std::string, bool>, 9> r2 = {{
        {"A", true}, {"S", true}, {"D", true}, {"F", true}, {"G", false},
        {"H", false}, {"J", false}, {"K", false}, {"L", true}
    }};
    for (size_t i = 0; i < r2.size(); ++i) {
        drawKey(kx + 70.f + static_cast<float>(i) * 42.f, ky + 84.f, 36.f, 36.f, r2[i].first, r2[i].second);
    }

    drawKey(kx, ky + 126.f, 82.f, 36.f, "SHIFT", true);
    const std::array<std::pair<std::string, bool>, 7> r3 = {{
        {"Z", false}, {"X", true}, {"C", true}, {"V", true}, {"B", false}, {"N", false}, {"M", false}
    }};
    for (size_t i = 0; i < r3.size(); ++i) {
        drawKey(kx + 88.f + static_cast<float>(i) * 42.f, ky + 126.f, 36.f, 36.f, r3[i].first, r3[i].second);
    }

    drawKey(kx, ky + 168.f, 58.f, 34.f, "CTRL", true);
    drawKey(kx + 64.f, ky + 168.f, 48.f, 34.f, "ALT", false);
    drawKey(kx + 118.f, ky + 168.f, 250.f, 34.f, "SPACE", true);

    sf::RectangleShape goBtn(introGoRect_.size);
    goBtn.setPosition(introGoRect_.position);
    goBtn.setFillColor(sf::Color(22, 78, 52));
    goBtn.setOutlineThickness(2.f);
    goBtn.setOutlineColor(sf::Color(52, 211, 153));
    window_.draw(goBtn);

    sf::Text goTxt(font_, "BEGIN", 34);
    goTxt.setFillColor(sf::Color(242, 252, 246));
    sf::FloatRect gb = goTxt.getLocalBounds();
    goTxt.setPosition({introGoRect_.position.x + (introGoRect_.size.x - gb.size.x) * 0.5f - gb.position.x,
                       introGoRect_.position.y + 24.f});
    window_.draw(goTxt);

    sf::Text goSub(monoFont_, "[ENTER]", 12);
    goSub.setFillColor(sf::Color(156, 238, 198));
    sf::FloatRect gsb = goSub.getLocalBounds();
    goSub.setPosition({introGoRect_.position.x + (introGoRect_.size.x - gsb.size.x) * 0.5f - gsb.position.x,
                       introGoRect_.position.y + 72.f});
    window_.draw(goSub);

    drawCrtOverlay(34, 145);
}

void Game::renderSettings() {
    window_.setView(uiView_);
    drawFullScreenBg(sf::Color(6, 7, 10));
    if (!fontLoaded_) return;

    if (Platform::isTouchControlsEnabled()) {
        // Mobile-First High-DPI Tabbed Settings Screen (Large Touch Targets, Zero PC Key Prompts)
        sf::Text kSub = makeCrispText(monoFont_, "SYS_CONFIG // MOBILE TERMINAL SETTINGS", 13);
        kSub.setFillColor(sf::Color(225, 92, 98));
        kSub.setPosition({62.f, 20.f});
        window_.draw(kSub);

        sf::Text title = makeCrispText(font_, "SETTINGS", 38);
        title.setFillColor(sf::Color(242, 246, 252));
        title.setPosition({62.f, 40.f});
        window_.draw(title);

        // Large BACK button (no [ESC])
        {
            sf::RectangleShape backBtn(mobileBackBtnRect_.size);
            backBtn.setPosition(mobileBackBtnRect_.position);
            backBtn.setFillColor(sf::Color(18, 22, 32));
            backBtn.setOutlineThickness(1.8f);
            backBtn.setOutlineColor(sf::Color(106, 118, 140));
            window_.draw(backBtn);
            sf::Text backLbl = makeCrispText(monoFont_, "BACK", 20);
            backLbl.setFillColor(sf::Color(235, 240, 248));
            sf::FloatRect bb = backLbl.getGlobalBounds();
            backLbl.setPosition({mobileBackBtnRect_.position.x + (mobileBackBtnRect_.size.x - bb.size.x) * 0.5f,
                                 mobileBackBtnRect_.position.y + (mobileBackBtnRect_.size.y - bb.size.y) * 0.5f - 2.f});
            window_.draw(backLbl);
        }

        // 2 Large Top Section Tabs
        const std::array<std::string, 2> tabLbls = {
            "01 // AUDIO & CONTROLS",
            "02 // GRAPHICS & IMMERSION"
        };
        for (size_t t = 0; t < 2; ++t) {
            bool act = (mobileSettingsTab_ == static_cast<int>(t));
            const auto& r = mobileSettingsTabRects_[t];
            sf::RectangleShape tb(r.size);
            tb.setPosition(r.position);
            tb.setFillColor(act ? sf::Color(82, 16, 24, 238) : sf::Color(15, 18, 26, 230));
            tb.setOutlineThickness(act ? 2.f : 1.4f);
            tb.setOutlineColor(act ? sf::Color(232, 44, 56) : sf::Color(58, 68, 86));
            window_.draw(tb);

            sf::Text tl = makeCrispText(monoFont_, tabLbls[t], 19);
            tl.setFillColor(act ? sf::Color(255, 232, 236) : sf::Color(168, 178, 196));
            sf::FloatRect tlb = tl.getGlobalBounds();
            tl.setPosition({r.position.x + (r.size.x - tlb.size.x) * 0.5f,
                            r.position.y + (r.size.y - tlb.size.y) * 0.5f - 2.f});
            window_.draw(tl);
        }

        if (mobileSettingsTab_ == 0) {
            // TAB 0: 5 Giant Easy-to-Grab Sliders (Master, Music, SFX/Ambience, FOV, Touch Look Sensitivity)
            sf::RectangleShape panel({1160.f, 476.f});
            panel.setPosition({62.f, 168.f});
            panel.setFillColor(sf::Color(11, 13, 19, 240));
            panel.setOutlineThickness(1.5f);
            panel.setOutlineColor(sf::Color(50, 60, 78));
            window_.draw(panel);

            const auto& s = audio_.settings();
            auto drawMobileSlider = [&](size_t idx, const std::string& label, float normVal,
                                        const std::string& valStr, sf::Color fillCol) {
                const auto& r = mobileSliderRects_[idx];
                bool sel = (draggingSlider_ && settingsRow_ == static_cast<int>(idx));

                sf::Text lbl = makeCrispText(monoFont_, label, 20);
                lbl.setFillColor(sel ? sf::Color(255, 224, 132) : sf::Color(220, 228, 240));
                lbl.setPosition({r.position.x, r.position.y - 30.f});
                window_.draw(lbl);

                sf::Text val = makeCrispText(monoFont_, valStr, 23);
                val.setFillColor(sel ? sf::Color(255, 206, 86) : sf::Color(246, 250, 255));
                sf::FloatRect vb = val.getGlobalBounds();
                val.setPosition({1190.f - vb.size.x, r.position.y - 2.f});
                window_.draw(val);

                // Thick 20px slider track
                sf::RectangleShape track({r.size.x, 20.f});
                track.setPosition({r.position.x, r.position.y + 3.f});
                track.setFillColor(sf::Color(22, 26, 36));
                track.setOutlineThickness(1.6f);
                track.setOutlineColor(sel ? sf::Color(245, 175, 48) : sf::Color(68, 78, 98));
                window_.draw(track);

                float fillW = r.size.x * std::clamp(normVal, 0.f, 1.f);
                if (fillW > 2.f) {
                    sf::RectangleShape fill({fillW, 20.f});
                    fill.setPosition({r.position.x, r.position.y + 3.f});
                    fill.setFillColor(fillCol);
                    window_.draw(fill);
                }

                // Giant 19px-radius circular thumb knob
                float kx = r.position.x + fillW;
                float ky = r.position.y + 13.f;
                sf::CircleShape halo(24.f);
                halo.setOrigin({24.f, 24.f});
                halo.setPosition({kx, ky});
                halo.setFillColor(sf::Color(fillCol.r, fillCol.g, fillCol.b, sel ? 95 : 42));
                window_.draw(halo);

                sf::CircleShape knob(16.f);
                knob.setOrigin({16.f, 16.f});
                knob.setPosition({kx, ky});
                knob.setFillColor(sel ? sf::Color(255, 235, 165) : sf::Color(238, 242, 250));
                knob.setOutlineThickness(2.5f);
                knob.setOutlineColor(sf::Color(20, 24, 34));
                window_.draw(knob);
            };

            drawMobileSlider(0, "MASTER VOLUME",  s.master / 100.f,
                             std::to_string(static_cast<int>(std::round(s.master))) + "%", sf::Color(222, 40, 54));
            drawMobileSlider(1, "MUSIC VOLUME",   s.music / 100.f,
                             std::to_string(static_cast<int>(std::round(s.music))) + "%", sf::Color(222, 40, 54));
            drawMobileSlider(2, "SFX & AMBIENCE", s.sfxAmbience / 100.f,
                             std::to_string(static_cast<int>(std::round(s.sfxAmbience))) + "%", sf::Color(222, 40, 54));
            drawMobileSlider(3, "FIELD OF VIEW (60 - 100 DEG)", std::clamp((graphics_.baseFov - 60.f) / 40.f, 0.f, 1.f),
                             std::to_string(static_cast<int>(std::round(graphics_.baseFov))) + " deg", sf::Color(238, 158, 40));
            std::ostringstream tsSs;
            tsSs << std::fixed << std::setprecision(2) << touchSens_;
            drawMobileSlider(4, "TOUCH LOOK SENSITIVITY", std::clamp((touchSens_ - 0.08f) / 0.47f, 0.f, 1.f),
                             tsSs.str(), sf::Color(238, 158, 40));
        } else {
            // TAB 1: 8 Giant 566x84 Touch Cards in 2x4 Grid
            auto drawMobileCard = [&](size_t idx, const std::string& label, const std::string& valStr,
                                      bool isBool, bool boolOn) {
                const auto& r = mobileToggleRects_[idx];
                sf::RectangleShape card(r.size);
                card.setPosition(r.position);
                card.setFillColor(sf::Color(14, 17, 25, 240));
                card.setOutlineThickness(1.6f);
                card.setOutlineColor(isBool && boolOn ? sf::Color(52, 211, 153, 180) : sf::Color(58, 68, 86));
                window_.draw(card);

                sf::Text lbl = makeCrispText(monoFont_, label, 19);
                lbl.setFillColor(sf::Color(224, 232, 244));
                sf::FloatRect lb = lbl.getGlobalBounds();
                lbl.setPosition({r.position.x + 22.f, r.position.y + (r.size.y - lb.size.y) * 0.5f - 2.f});
                window_.draw(lbl);

                float pillW = isBool ? 116.f : 190.f;
                float pillH = 48.f;
                float pillX = r.position.x + r.size.x - pillW - 18.f;
                float pillY = r.position.y + (r.size.y - pillH) * 0.5f;

                sf::RectangleShape pill({pillW, pillH});
                pill.setPosition({pillX, pillY});
                if (isBool) {
                    pill.setFillColor(boolOn ? sf::Color(18, 72, 52, 235) : sf::Color(30, 34, 44, 235));
                    pill.setOutlineColor(boolOn ? sf::Color(52, 211, 153) : sf::Color(92, 102, 120));
                } else {
                    pill.setFillColor(sf::Color(26, 32, 44, 235));
                    pill.setOutlineColor(sf::Color(245, 175, 48));
                }
                pill.setOutlineThickness(1.6f);
                window_.draw(pill);

                sf::Text vt = makeCrispText(monoFont_, valStr, 18);
                vt.setFillColor(isBool ? (boolOn ? sf::Color(112, 245, 195) : sf::Color(168, 176, 192))
                                       : sf::Color(255, 218, 120));
                sf::FloatRect vtb = vt.getGlobalBounds();
                vt.setPosition({pillX + (pillW - vtb.size.x) * 0.5f, pillY + (pillH - vtb.size.y) * 0.5f - 2.f});
                window_.draw(vt);
            };

            drawMobileCard(0, "GRAPHICS QUALITY",  getGraphicsQualityLabel(), false, false);
            drawMobileCard(1, "FLOOR REFLECTION",  getReflectionLabel(), false, false);
            drawMobileCard(2, "RAY BOUNCE LIGHT",  graphics_.bounceLighting ? "ON" : "OFF", true, graphics_.bounceLighting);
            drawMobileCard(3, "FPS CAP",           getFpsCapLabel(), false, false);
            drawMobileCard(4, "FPS COUNTER",       graphics_.showFps ? "ON" : "OFF", true, graphics_.showFps);
            drawMobileCard(5, "ENV LIGHT FLICKER", graphics_.envLightFlicker ? "ON" : "OFF", true, graphics_.envLightFlicker);
            drawMobileCard(6, "CAM INTERFERENCE",  graphics_.dynamicCamInterference ? "ON" : "OFF", true, graphics_.dynamicCamInterference);
            drawMobileCard(7, "REACTIVE IDLE",     graphics_.reactiveAnimIdle ? "ON" : "OFF", true, graphics_.reactiveAnimIdle);
        }

        // Clean mobile-only footer (NO PC keyboard prompts!)
        sf::Text hint = makeCrispText(monoFont_, "TAP TO TOGGLE   |   DRAG SLIDERS   |   AUTO-SAVED", 15);
        hint.setFillColor(sf::Color(152, 164, 182));
        sf::FloatRect hb = hint.getGlobalBounds();
        hint.setPosition({640.f - hb.size.x * 0.5f, 668.f});
        window_.draw(hint);

        drawCrtOverlay(28, 130);
        return;
    }

    // Header bar matching cohesive CRT terminal style
    sf::Text kSub(monoFont_, "SYS_CONFIG // SECURITY TERMINAL PREFERENCES", 12);
    kSub.setFillColor(sf::Color(225, 92, 98));
    kSub.setPosition({62.f, 30.f});
    window_.draw(kSub);

    sf::Text title(font_, "SETTINGS", 34);
    title.setFillColor(sf::Color(238, 242, 248));
    title.setPosition({62.f, 48.f});
    window_.draw(title);

    // Clickable [ESC] BACK pill top-right
    {
        sf::RectangleShape backBtn(settingsBackRect_.size);
        backBtn.setPosition(settingsBackRect_.position);
        backBtn.setFillColor(sf::Color(16, 20, 28));
        backBtn.setOutlineThickness(1.4f);
        backBtn.setOutlineColor(sf::Color(86, 98, 118));
        window_.draw(backBtn);
        sf::Text backLbl(monoFont_, "[ESC] BACK", 13);
        backLbl.setFillColor(sf::Color(220, 228, 240));
        sf::FloatRect bb = backLbl.getLocalBounds();
        backLbl.setPosition({settingsBackRect_.position.x + (settingsBackRect_.size.x - bb.size.x) * 0.5f - bb.position.x,
                             settingsBackRect_.position.y + 9.f});
        window_.draw(backLbl);
    }

    sf::RectangleShape headerRule({1160.f, 1.f});
    headerRule.setPosition({62.f, 96.f});
    headerRule.setFillColor(sf::Color(42, 50, 64));
    window_.draw(headerRule);

    // Left Panel: 01 // AUDIO MIXER (3 sliders) + 02 // CAMERA & CONTROLS (2 sliders)
    sf::RectangleShape leftPanel({556.f, 526.f});
    leftPanel.setPosition({62.f, 114.f});
    leftPanel.setFillColor(sf::Color(11, 13, 18, 238));
    leftPanel.setOutlineThickness(1.4f);
    leftPanel.setOutlineColor(sf::Color(46, 56, 72));
    window_.draw(leftPanel);

    sf::RectangleShape leftTopBar({556.f, 2.5f});
    leftTopBar.setPosition({62.f, 114.f});
    leftTopBar.setFillColor(sf::Color(217, 4, 41));
    window_.draw(leftTopBar);

    sf::Text secAudio(monoFont_, "01 // AUDIO MIXER", 13);
    secAudio.setFillColor(sf::Color(245, 168, 42));
    secAudio.setPosition({92.f, 136.f});
    window_.draw(secAudio);

    sf::RectangleShape audioDiv({496.f, 1.f});
    audioDiv.setPosition({92.f, 158.f});
    audioDiv.setFillColor(sf::Color(36, 44, 58));
    window_.draw(audioDiv);

    const auto& s = audio_.settings();
    auto drawSlider = [&](int rowIdx, const std::string& label, float normVal,
                          const std::string& valueStr, const std::string& minLbl, const std::string& maxLbl,
                          sf::Color fillCol) {
        const auto& r = sliderRects_[static_cast<size_t>(rowIdx)];
        bool sel = (settingsRow_ == rowIdx);

        // Subtle highlight box when focused
        if (sel) {
            sf::RectangleShape hl({518.f, 58.f});
            hl.setPosition({78.f, r.position.y - 26.f});
            hl.setFillColor(sf::Color(155, 18, 28, 26));
            hl.setOutlineThickness(1.f);
            hl.setOutlineColor(sf::Color(165, 36, 46, 135));
            window_.draw(hl);

            sf::RectangleShape bar({3.f, 58.f});
            bar.setPosition({78.f, r.position.y - 26.f});
            bar.setFillColor(sf::Color(235, 38, 52));
            window_.draw(bar);
        }

        sf::Text lbl(monoFont_, label, 14);
        lbl.setFillColor(sel ? sf::Color(255, 242, 220) : sf::Color(196, 206, 220));
        lbl.setPosition({r.position.x, r.position.y - 20.f});
        window_.draw(lbl);

        // Numeric readout pill aligned right
        sf::Text valTxt(monoFont_, valueStr, 15);
        valTxt.setFillColor(sel ? sf::Color(255, 206, 86) : sf::Color(232, 238, 246));
        sf::FloatRect vb = valTxt.getLocalBounds();
        valTxt.setPosition({r.position.x + r.size.x + 68.f - vb.size.x - vb.position.x, r.position.y - 21.f});
        window_.draw(valTxt);

        // Track
        const float trackY = r.position.y + 6.f;
        const float trackH = 10.f;
        sf::RectangleShape track({r.size.x, trackH});
        track.setPosition({r.position.x, trackY});
        track.setFillColor(sf::Color(20, 24, 34));
        track.setOutlineThickness(1.2f);
        track.setOutlineColor(sel ? sf::Color(190, 140, 62) : sf::Color(58, 68, 86));
        window_.draw(track);

        float clampedN = std::clamp(normVal, 0.f, 1.f);
        float fillW = r.size.x * clampedN;
        if (fillW > 1.f) {
            sf::RectangleShape fill({fillW, trackH});
            fill.setPosition({r.position.x, trackY});
            fill.setFillColor(fillCol);
            window_.draw(fill);
        }

        // Thumb knob
        float knobX = r.position.x + fillW;
        float knobY = trackY + trackH * 0.5f;
        if (sel) {
            sf::CircleShape halo(12.f);
            halo.setOrigin({12.f, 12.f});
            halo.setPosition({knobX, knobY});
            halo.setFillColor(sf::Color(245, 175, 48, 52));
            window_.draw(halo);
        }
        sf::CircleShape knob(7.5f);
        knob.setOrigin({7.5f, 7.5f});
        knob.setPosition({knobX, knobY});
        knob.setFillColor(sel ? sf::Color(255, 224, 148) : sf::Color(225, 232, 242));
        knob.setOutlineThickness(1.5f);
        knob.setOutlineColor(sf::Color(24, 28, 38));
        window_.draw(knob);

        // Min / Max ticks
        sf::Text mn(monoFont_, minLbl, 10);
        mn.setFillColor(sf::Color(102, 112, 130));
        mn.setPosition({r.position.x, trackY + 13.f});
        window_.draw(mn);

        sf::Text mx(monoFont_, maxLbl, 10);
        mx.setFillColor(sf::Color(102, 112, 130));
        sf::FloatRect mxb = mx.getLocalBounds();
        mx.setPosition({r.position.x + r.size.x - mxb.size.x - mxb.position.x, trackY + 13.f});
        window_.draw(mx);
    };

    drawSlider(0, "MASTER VOLUME",  s.master / 100.f,
               std::to_string(static_cast<int>(std::round(s.master))) + "%", "0%", "100%",
               sf::Color(218, 38, 52));
    drawSlider(1, "MUSIC VOLUME",   s.music / 100.f,
               std::to_string(static_cast<int>(std::round(s.music))) + "%", "0%", "100%",
               sf::Color(218, 38, 52));
    drawSlider(2, "SFX & AMBIENCE", s.sfxAmbience / 100.f,
               std::to_string(static_cast<int>(std::round(s.sfxAmbience))) + "%", "0%", "100%",
               sf::Color(218, 38, 52));

    // Section 02: Camera & Controls (FOV & Mouse Sensitivity Sliders)
    sf::Text secCam(monoFont_, "02 // CAMERA & CONTROLS", 13);
    secCam.setFillColor(sf::Color(245, 168, 42));
    secCam.setPosition({92.f, 404.f});
    window_.draw(secCam);

    sf::RectangleShape camDiv({496.f, 1.f});
    camDiv.setPosition({92.f, 426.f});
    camDiv.setFillColor(sf::Color(36, 44, 58));
    window_.draw(camDiv);

    float fovNorm = std::clamp((graphics_.baseFov - 60.f) / 40.f, 0.f, 1.f);
    drawSlider(3, "FIELD OF VIEW (FOV)", fovNorm,
               std::to_string(static_cast<int>(std::round(graphics_.baseFov))) + " deg", "60", "100",
               sf::Color(232, 152, 38));

    if (Platform::isTouchControlsEnabled()) {
        float tNorm = std::clamp((touchSens_ - 0.08f) / 0.47f, 0.f, 1.f);
        std::ostringstream sensSs;
        sensSs << std::fixed << std::setprecision(2) << touchSens_;
        drawSlider(4, "TOUCH LOOK SENSITIVITY", tNorm, sensSs.str(), "0.08", "0.55",
                   sf::Color(232, 152, 38));
    } else {
        float sensNorm = std::clamp((mouseSens_ - 0.05f) / 0.35f, 0.f, 1.f);
        std::ostringstream sensSs;
        sensSs << std::fixed << std::setprecision(2) << mouseSens_;
        drawSlider(4, "MOUSE SENSITIVITY", sensNorm, sensSs.str(), "0.05", "0.40",
                   sf::Color(232, 152, 38));
    }

    // Right Panel: 03 // DISPLAY & GRAPHICS + 04 // ATMOSPHERIC IMMERSION
    sf::RectangleShape rightPanel({578.f, 526.f});
    rightPanel.setPosition({644.f, 114.f});
    rightPanel.setFillColor(sf::Color(11, 13, 18, 238));
    rightPanel.setOutlineThickness(1.4f);
    rightPanel.setOutlineColor(sf::Color(46, 56, 72));
    window_.draw(rightPanel);

    sf::RectangleShape rightTopBar({578.f, 2.5f});
    rightTopBar.setPosition({644.f, 114.f});
    rightTopBar.setFillColor(sf::Color(245, 168, 42));
    window_.draw(rightTopBar);

    sf::Text secGfx(monoFont_, "03 // DISPLAY & GRAPHICS", 13);
    secGfx.setFillColor(sf::Color(245, 168, 42));
    secGfx.setPosition({672.f, 136.f});
    window_.draw(secGfx);

    sf::RectangleShape gfxDiv({522.f, 1.f});
    gfxDiv.setPosition({672.f, 158.f});
    gfxDiv.setFillColor(sf::Color(36, 44, 58));
    window_.draw(gfxDiv);

    auto drawSettingRow = [&](size_t toggleIdx, const std::string& label, const std::string& valStr,
                              bool isBoolToggle, bool boolOn) {
        const auto& r = settingsToggleRects_[toggleIdx];
        int rowId = 5 + static_cast<int>(toggleIdx);
        bool sel = (settingsRow_ == rowId);

        sf::RectangleShape rowBg(r.size);
        rowBg.setPosition(r.position);
        rowBg.setFillColor(sel ? sf::Color(28, 32, 44, 235) : sf::Color(15, 18, 25, 200));
        rowBg.setOutlineThickness(1.f);
        rowBg.setOutlineColor(sel ? sf::Color(215, 58, 66) : sf::Color(36, 44, 58));
        window_.draw(rowBg);

        if (sel) {
            sf::RectangleShape bar({3.f, r.size.y});
            bar.setPosition(r.position);
            bar.setFillColor(sf::Color(235, 38, 52));
            window_.draw(bar);
        }

        sf::Text lbl(monoFont_, label, 14);
        lbl.setFillColor(sel ? sf::Color(252, 248, 240) : sf::Color(192, 202, 218));
        lbl.setPosition({r.position.x + 14.f, r.position.y + 9.f});
        window_.draw(lbl);

        // Right-aligned value pill
        float pillW = isBoolToggle ? 82.f : 194.f;
        float pillH = 24.f;
        float pillX = r.position.x + r.size.x - pillW - 10.f;
        float pillY = r.position.y + (r.size.y - pillH) * 0.5f;

        sf::RectangleShape pill({pillW, pillH});
        pill.setPosition({pillX, pillY});
        if (isBoolToggle) {
            pill.setFillColor(boolOn ? sf::Color(16, 62, 46, 220) : sf::Color(28, 30, 38, 220));
            pill.setOutlineColor(boolOn ? sf::Color(52, 211, 153) : sf::Color(78, 86, 102));
        } else {
            pill.setFillColor(sf::Color(24, 28, 38, 230));
            pill.setOutlineColor(sel ? sf::Color(245, 175, 48) : sf::Color(86, 98, 118));
        }
        pill.setOutlineThickness(1.1f);
        window_.draw(pill);

        sf::Text vt(monoFont_, valStr, 12);
        if (isBoolToggle) {
            vt.setFillColor(boolOn ? sf::Color(92, 236, 180) : sf::Color(142, 150, 166));
        } else {
            vt.setFillColor(sel ? sf::Color(255, 212, 110) : sf::Color(220, 228, 240));
        }
        sf::FloatRect vtb = vt.getLocalBounds();
        vt.setPosition({pillX + (pillW - vtb.size.x) * 0.5f - vtb.position.x,
                        pillY + (pillH - vtb.size.y) * 0.5f - vtb.position.y - 1.f});
        window_.draw(vt);
    };

    std::string dispShort = Platform::isMobile() ? "LANDSCAPE"
                          : ((displayMode_ == DisplayMode::Windowed) ? "WINDOWED"
                          : (displayMode_ == DisplayMode::WindowedFullscreen) ? "BORDERLESS" : "FULLSCREEN");
    drawSettingRow(0, Platform::isMobile() ? "ORIENTATION" : "DISPLAY MODE [F11]", dispShort, false, false);
    drawSettingRow(1, "GRAPHICS QUALITY",   getGraphicsQualityLabel(), false, false);
    drawSettingRow(2, "FLOOR REFLECTION",   getReflectionLabel(), false, false);
    drawSettingRow(3, "RAY BOUNCE LIGHT",   graphics_.bounceLighting ? "ON" : "OFF", true, graphics_.bounceLighting);
    drawSettingRow(4, "V-SYNC",             graphics_.vsync ? "ON" : "OFF", true, graphics_.vsync);
    drawSettingRow(5, "FPS CAP",            getFpsCapLabel(), false, false);
    drawSettingRow(6, "FPS COUNTER",        graphics_.showFps ? "ON" : "OFF", true, graphics_.showFps);

    // Section 04: Atmospheric Horror Immersion
    sf::Text secImm(monoFont_, "04 // ATMOSPHERIC IMMERSION", 13);
    secImm.setFillColor(sf::Color(225, 92, 98));
    secImm.setPosition({672.f, 460.f});
    window_.draw(secImm);

    sf::RectangleShape immDiv({522.f, 1.f});
    immDiv.setPosition({672.f, 482.f});
    immDiv.setFillColor(sf::Color(36, 44, 58));
    window_.draw(immDiv);

    drawSettingRow(7, "ENV LIGHT FLICKER",  graphics_.envLightFlicker ? "ON" : "OFF", true, graphics_.envLightFlicker);
    drawSettingRow(8, "CAM INTERFERENCE",   graphics_.dynamicCamInterference ? "ON" : "OFF", true, graphics_.dynamicCamInterference);
    drawSettingRow(9, "REACTIVE ANIM IDLE", graphics_.reactiveAnimIdle ? "ON" : "OFF", true, graphics_.reactiveAnimIdle);

    // Bottom status bar
    sf::RectangleShape botRule({1160.f, 1.f});
    botRule.setPosition({62.f, 666.f});
    botRule.setFillColor(sf::Color(42, 50, 64));
    window_.draw(botRule);

    std::string backStr = settingsFromPause_ ? "[ESC] SAVE & RETURN TO PAUSE" : "[ESC] SAVE & RETURN TO MENU";
    sf::Text hint(monoFont_, "[DRAG / LEFT-RIGHT] ADJUST   |   [CLICK / ENTER] TOGGLE   |   " + backStr, 12);
    hint.setFillColor(sf::Color(148, 158, 174));
    hint.setPosition({62.f, 680.f});
    window_.draw(hint);

    sf::Text autoSave(monoFont_, "CONFIG: AUTO-SYNCED", 12);
    autoSave.setFillColor(sf::Color(52, 211, 153));
    sf::FloatRect asb = autoSave.getLocalBounds();
    autoSave.setPosition({1222.f - asb.size.x, 680.f});
    window_.draw(autoSave);

    drawCrtOverlay(34, 150);
}

void Game::renderTutorial() {
    window_.setView(uiView_);
    drawFullScreenBg(sf::Color(6, 7, 10));
    if (!fontLoaded_) return;

    const bool isTouch = Platform::isTouchControlsEnabled();

    // Header Bar
    sf::Text kSub = makeCrispText(monoFont_, "SECURITY OPERATIONS MANUAL // SHIFT SURVIVAL BRIEFING", isTouch ? 13 : 12);
    kSub.setFillColor(sf::Color(225, 92, 98));
    kSub.setPosition({62.f, 26.f});
    window_.draw(kSub);

    sf::Text title = makeCrispText(font_, "HOW TO PLAY", isTouch ? 36 : 34);
    title.setFillColor(sf::Color(238, 242, 248));
    title.setPosition({62.f, 44.f});
    window_.draw(title);

    // Clickable BACK button (strips [ESC] on iOS/Touch)
    {
        sf::RectangleShape backBtn(tutorialBackRect_.size);
        backBtn.setPosition(tutorialBackRect_.position);
        backBtn.setFillColor(sf::Color(16, 20, 28));
        backBtn.setOutlineThickness(isTouch ? 1.8f : 1.4f);
        backBtn.setOutlineColor(sf::Color(96, 108, 128));
        window_.draw(backBtn);
        sf::Text backLbl = makeCrispText(monoFont_, isTouch ? "BACK" : "[ESC] BACK", isTouch ? 19 : 13);
        backLbl.setFillColor(sf::Color(226, 234, 244));
        sf::FloatRect bb = backLbl.getGlobalBounds();
        backLbl.setPosition({tutorialBackRect_.position.x + (tutorialBackRect_.size.x - bb.size.x) * 0.5f,
                             tutorialBackRect_.position.y + (tutorialBackRect_.size.y - bb.size.y) * 0.5f - 2.f});
        window_.draw(backLbl);
    }

    // 3 Clickable Chapter Tabs
    const std::array<std::string, 3> tabLabels = {
        "01 // CONTROLS & POWER",
        "02 // FREDDY & BONNIE",
        "03 // CHICA & FOXY"
    };
    for (size_t t = 0; t < 3; ++t) {
        bool active = (tutorialPage_ == static_cast<int>(t));
        const auto& r = tutorialTabRects_[t];
        sf::RectangleShape tab(r.size);
        tab.setPosition(r.position);
        tab.setFillColor(active ? sf::Color(76, 14, 22, 230) : sf::Color(14, 17, 24, 230));
        tab.setOutlineThickness(active ? 1.6f : 1.1f);
        tab.setOutlineColor(active ? sf::Color(228, 38, 52) : sf::Color(50, 58, 74));
        window_.draw(tab);

        sf::Text tl(monoFont_, tabLabels[t], 14);
        tl.setFillColor(active ? sf::Color(255, 224, 228) : sf::Color(156, 166, 184));
        sf::FloatRect tlb = tl.getLocalBounds();
        tl.setPosition({r.position.x + (r.size.x - tlb.size.x) * 0.5f - tlb.position.x,
                        r.position.y + 10.f});
        window_.draw(tl);
    }

    if (tutorialPage_ == 0) {
        // PAGE 1: Left Card = Keybind Badge Grid | Right Top = Power & Flashlight | Right Bottom = Blackout Protocol
        sf::RectangleShape leftCard({556.f, 434.f});
        leftCard.setPosition({62.f, 166.f});
        leftCard.setFillColor(sf::Color(11, 13, 18, 238));
        leftCard.setOutlineThickness(1.4f);
        leftCard.setOutlineColor(sf::Color(48, 58, 74));
        window_.draw(leftCard);

        sf::RectangleShape leftBar({556.f, 2.5f});
        leftBar.setPosition({62.f, 166.f});
        leftBar.setFillColor(sf::Color(245, 168, 42));
        window_.draw(leftBar);

        sf::Text cHdr(monoFont_, "FIELD OPERATOR KEYBINDS", 14);
        cHdr.setFillColor(sf::Color(245, 168, 42));
        cHdr.setPosition({86.f, 186.f});
        window_.draw(cHdr);

        const std::array<std::pair<std::string, std::string>, 9> bindsDesktop = {{
            {"W A S D",   "Move through pizzeria rooms"},
            {"SHIFT",     "Sprint (uses stamina gauge)"},
            {"C / CTRL",  "Crouch & stay low in shadows"},
            {"F",         "Toggle Flashlight (4-bar battery)"},
            {"E",         "Blast Doors / Batteries / Fuses"},
            {"SPACE",     "Open / Close CCTV Security Monitor"},
            {"1-9, 0",    "Switch CCTV Feeds (CAM 1A - 11)"},
            {"X",         "High-Voltage Shock (CAM 5 Bonnie)"},
            {"R  /  V",   "Wind / Reverse Music Box (CAM 6)"}
        }};
        const std::array<std::pair<std::string, std::string>, 9> bindsTouch = {{
            {"L-STICK",   "Floating left thumbstick (360 move)"},
            {"PUSH MAX",  "Push thumbstick outer ring to sprint"},
            {"RIGHT PAD", "Drag right half of screen to look"},
            {"LIGHT",     "Toggle Flashlight ON / OFF"},
            {"INTERACT",  "Close Doors / Pick up Battery & Fuse"},
            {"CROUCH",    "Toggle crouch to hide during blackout"},
            {"CAM",       "Open / Close CCTV Security Tablet"},
            {"MAP TAP",   "Tap cameras on mini-map to switch"},
            {"HOLD WIND", "Hold WIND / tap SHOCK or REVERSE"}
        }};
        const auto& binds = Platform::isTouchControlsEnabled() ? bindsTouch : bindsDesktop;
        for (size_t i = 0; i < binds.size(); ++i) {
            float ry = 222.f + static_cast<float>(i) * 40.f;
            sf::RectangleShape kCap({96.f, 28.f});
            kCap.setPosition({86.f, ry});
            kCap.setFillColor(sf::Color(22, 26, 36));
            kCap.setOutlineThickness(1.1f);
            kCap.setOutlineColor(sf::Color(175, 124, 42));
            window_.draw(kCap);

            sf::Text kt(monoFont_, binds[i].first, 12);
            kt.setFillColor(sf::Color(250, 198, 82));
            sf::FloatRect kb = kt.getLocalBounds();
            kt.setPosition({86.f + (96.f - kb.size.x) * 0.5f - kb.position.x, ry + 6.f});
            window_.draw(kt);

            sf::Text dt(monoFont_, binds[i].second, 14);
            dt.setFillColor(sf::Color(210, 218, 232));
            dt.setPosition({198.f, ry + 5.f});
            window_.draw(dt);
        }

        // Right Top Card: Power & Flashlight
        sf::RectangleShape rtCard({578.f, 198.f});
        rtCard.setPosition({644.f, 166.f});
        rtCard.setFillColor(sf::Color(11, 13, 18, 238));
        rtCard.setOutlineThickness(1.4f);
        rtCard.setOutlineColor(sf::Color(48, 58, 74));
        window_.draw(rtCard);

        sf::RectangleShape rtBar({578.f, 2.5f});
        rtBar.setPosition({644.f, 166.f});
        rtBar.setFillColor(sf::Color(52, 211, 153));
        window_.draw(rtBar);

        sf::Text pHdr(monoFont_, "POWER & FLASHLIGHT MANAGEMENT", 14);
        pHdr.setFillColor(sf::Color(52, 211, 153));
        pHdr.setPosition({668.f, 186.f});
        window_.draw(pHdr);

        sf::Text pBody(monoFont_,
            "> Shift runs 12 AM to 6 AM (60s per hour / 6-minute night).\n"
            "> Blast Doors [E] & CCTV Monitor [SPACE] drain Office Power.\n"
            "> Flashlight runs on an independent 4-bar battery (100%).\n"
            "> Spare batteries spawn every 3 minutes - grab with [E].", 14);
        pBody.setLineSpacing(1.55f);
        pBody.setFillColor(sf::Color(204, 214, 228));
        pBody.setPosition({668.f, 218.f});
        window_.draw(pBody);

        // Right Bottom Card: Blackout Recovery Protocol
        sf::RectangleShape rbCard({578.f, 218.f});
        rbCard.setPosition({644.f, 382.f});
        rbCard.setFillColor(sf::Color(18, 11, 14, 240));
        rbCard.setOutlineThickness(1.4f);
        rbCard.setOutlineColor(sf::Color(168, 38, 46));
        window_.draw(rbCard);

        sf::RectangleShape rbBar({578.f, 2.5f});
        rbBar.setPosition({644.f, 382.f});
        rbBar.setFillColor(sf::Color(228, 34, 48));
        window_.draw(rbBar);

        sf::Text bHdr(monoFont_, "EMERGENCY // BLACKOUT RECOVERY PROTOCOL", 14);
        bHdr.setFillColor(sf::Color(248, 108, 116));
        bHdr.setPosition({668.f, 402.f});
        window_.draw(bHdr);

        sf::Text bBody(monoFont_,
            "At 0% Power (or random outage), Doors open, CCTV fails,\n"
            "and ALL FOUR animatronics enter stealth Hunt Mode:\n"
            "  01. Crouch [C] to stay quiet. Cut light within 2.0s if seen.\n"
            "  02. Locate and pick up 3 glowing Fuses across the map [E].\n"
            "  03. Install all 3 Fuses at the Power Room Fuse Box [E].", 14);
        bBody.setLineSpacing(1.48f);
        bBody.setFillColor(sf::Color(220, 210, 216));
        bBody.setPosition({668.f, 434.f});
        window_.draw(bBody);
    } else {
        // PAGE 2 & PAGE 3: Two Side-by-Side Structured Threat Dossier Cards
        struct ThreatCardData {
            const char* unitTag;
            const char* name;
            const char* badge;
            sf::Color accent;
            const char* behavior;
            const char* counter;
            const char* warning;
        };
        ThreatCardData leftD, rightD;
        if (tutorialPage_ == 1) {
            leftD = {
                "UNIT-01 // CAM 1A SHOW STAGE", "NIGHTMARE FREDDY", "CLASS-S // HUNT & SUPPORT",
                sf::Color(235, 132, 42),
                "Begins on Show Stage (CAM 1A). Once he steps down,\n"
                "he stays off-stage permanently: charging Right Door,\n"
                "roaming, or laughing to push Bonnie/Foxy to Stage 4.",
                "Watch CAM 1A to stall his stage timer. Shut the\n"
                "Right Door when you hear Freddles. Outside Office,\n"
                "turn OFF your flashlight within 3.0s if he spots you.",
                "Listen carefully for Freddy's directional laugh -\n"
                "Bonnie/Foxy jump to Stage 4 & Chica leaves Kitchen!"
            };
            rightD = {
                "UNIT-02 // CAM 5 BACKSTAGE", "WITHERED BONNIE", "CLASS-A // 4-STAGE ESCALATION",
                sf::Color(148, 108, 245),
                "Lurks inside Backstage Storage (CAM 5) and\n"
                "escalates across Stages 1 -> 2 -> 3 -> 4.\n"
                "Watch his posture and camera stage indicator.",
                "When he hits Stage 4 (flashlight flickers +\n"
                "CAM 5 flashes warning), switch to CAM 5 and\n"
                "press [X] or click SHOCK to reset him.",
                "NEVER shock Bonnie on Stages 1, 2, or 3 -\n"
                "premature shock triggers an instant jumpscare!"
            };
        } else {
            leftD = {
                "UNIT-03 // CAM 6 KITCHEN", "NIGHTMARE CHICA", "CLASS-A // MUSIC BOX & ROAM",
                sf::Color(242, 198, 48),
                "Starts shut down in the Kitchen corner. Awakens\n"
                "when active or if the Music Box drains, then\n"
                "roams freely through the pizzeria halls.",
                "Wind Music Box on CAM 6 [R] or trigger [V]\n"
                "REVERSE MUSIC BOX to recall her to Kitchen.\n"
                "If your beam hits her, cut flashlight in 2.0s!",
                "Do NOT close the Right Door to block Chica -\n"
                "she deploys Nightmare Cupcake toward Left Door!"
            };
            rightD = {
                "UNIT-04 // CAM 1C PIRATE COVE", "NIGHTMARE FOXY", "CLASS-S // COVE SPRINT",
                sf::Color(232, 52, 62),
                "Monitors from inside Pirate Cove (CAM 1C),\n"
                "advancing through Stages 1-4 (peeking, gripping\n"
                "curtain, stepping off stage) before sprinting.",
                "Close the Left Blast Door [E] at the door panel\n"
                "before he reaches the Office to force retreat.\n"
                "Check CAM 1C regularly to track his stage.",
                "If Foxy slips inside the Office, shine your\n"
                "flashlight on him for 3.0s (drains 25% power)."
            };
        }

        auto drawThreatCard = [&](float x, const ThreatCardData& d) {
            const float w = 568.f;
            sf::RectangleShape card({w, 434.f});
            card.setPosition({x, 166.f});
            card.setFillColor(sf::Color(11, 13, 18, 240));
            card.setOutlineThickness(1.4f);
            card.setOutlineColor(sf::Color(50, 58, 76));
            window_.draw(card);

            sf::RectangleShape topB({w, 3.f});
            topB.setPosition({x, 166.f});
            topB.setFillColor(d.accent);
            window_.draw(topB);

            sf::Text uTag(monoFont_, d.unitTag, 11);
            uTag.setFillColor(sf::Color(138, 148, 166));
            uTag.setPosition({x + 24.f, 184.f});
            window_.draw(uTag);

            sf::Text nm(font_, d.name, 26);
            nm.setFillColor(sf::Color(242, 246, 252));
            nm.setPosition({x + 24.f, 202.f});
            window_.draw(nm);

            sf::RectangleShape bPill({280.f, 24.f});
            bPill.setPosition({x + 24.f, 240.f});
            bPill.setFillColor(sf::Color(d.accent.r / 5, d.accent.g / 5, d.accent.b / 5, 220));
            bPill.setOutlineThickness(1.f);
            bPill.setOutlineColor(d.accent);
            window_.draw(bPill);

            sf::Text bTxt(monoFont_, d.badge, 12);
            bTxt.setFillColor(d.accent);
            bTxt.setPosition({x + 34.f, 244.f});
            window_.draw(bTxt);

            // Behavior section
            sf::Text h1(monoFont_, "01 // BEHAVIOR", 12);
            h1.setFillColor(sf::Color(168, 178, 196));
            h1.setPosition({x + 24.f, 280.f});
            window_.draw(h1);

            sf::Text t1(monoFont_, d.behavior, 13);
            t1.setLineSpacing(1.42f);
            t1.setFillColor(sf::Color(214, 222, 234));
            t1.setPosition({x + 24.f, 300.f});
            window_.draw(t1);

            // Countermeasure section
            sf::Text h2(monoFont_, "02 // COUNTERMEASURE", 12);
            h2.setFillColor(sf::Color(52, 211, 153));
            h2.setPosition({x + 24.f, 378.f});
            window_.draw(h2);

            sf::Text t2(monoFont_, d.counter, 13);
            t2.setLineSpacing(1.42f);
            t2.setFillColor(sf::Color(214, 226, 222));
            t2.setPosition({x + 24.f, 398.f});
            window_.draw(t2);

            // Warning Callout Box
            sf::RectangleShape warnBox({w - 48.f, 94.f});
            warnBox.setPosition({x + 24.f, 484.f});
            warnBox.setFillColor(sf::Color(52, 12, 18, 210));
            warnBox.setOutlineThickness(1.2f);
            warnBox.setOutlineColor(sf::Color(195, 38, 48));
            window_.draw(warnBox);

            sf::Text h3(monoFont_, "!! CRITICAL WARNING", 12);
            h3.setFillColor(sf::Color(255, 112, 118));
            h3.setPosition({x + 38.f, 494.f});
            window_.draw(h3);

            sf::Text t3(monoFont_, d.warning, 13);
            t3.setLineSpacing(1.4f);
            t3.setFillColor(sf::Color(248, 206, 210));
            t3.setPosition({x + 38.f, 516.f});
            window_.draw(t3);
        };

        drawThreatCard(62.f, leftD);
        drawThreatCard(654.f, rightD);
    }

    // Bottom Navigation Bar
    auto drawTutorialBtn = [&](const sf::FloatRect& r, const std::string& label, bool enabled) {
        sf::RectangleShape btn(r.size);
        btn.setPosition(r.position);
        btn.setFillColor(enabled ? sf::Color(20, 24, 34, 235) : sf::Color(12, 14, 18, 180));
        btn.setOutlineThickness(1.4f);
        btn.setOutlineColor(enabled ? sf::Color(218, 42, 54) : sf::Color(44, 50, 62));
        window_.draw(btn);

        sf::Text lbl(monoFont_, label, 15);
        lbl.setFillColor(enabled ? sf::Color(242, 246, 252) : sf::Color(84, 92, 106));
        sf::FloatRect lb = lbl.getLocalBounds();
        lbl.setPosition({r.position.x + (r.size.x - lb.size.x) * 0.5f - lb.position.x,
                         r.position.y + (r.size.y - lb.size.y) * 0.5f - lb.position.y});
        window_.draw(lbl);
    };
    drawTutorialBtn(tutorialPrevRect_, "<  PREV", tutorialPage_ > 0);
    drawTutorialBtn(tutorialNextRect_, "NEXT  >", tutorialPage_ < 2);

    // Page indicator pills + shortcut hint centered between Prev and Next
    for (int p = 0; p < 3; ++p) {
        bool cur = (p == tutorialPage_);
        sf::RectangleShape dot({cur ? 28.f : 12.f, 6.f});
        dot.setPosition({604.f + static_cast<float>(p) * 32.f - (cur ? 8.f : 0.f), 626.f});
        dot.setFillColor(cur ? sf::Color(232, 38, 50) : sf::Color(58, 66, 82));
        window_.draw(dot);
    }
    sf::Text nav = makeCrispText(monoFont_,
        isTouch ? "TAP TABS OR PREV / NEXT TO SWITCH CHAPTERS"
                : "[LEFT / RIGHT] OR CLICK TABS TO SWITCH CHAPTERS   |   [ESC] MAIN MENU",
        isTouch ? 14 : 12);
    nav.setFillColor(sf::Color(148, 158, 176));
    sf::FloatRect nb = nav.getGlobalBounds();
    nav.setPosition({640.f - nb.size.x * 0.5f, 646.f});
    window_.draw(nav);

    drawCrtOverlay(30, 140);
}

void Game::renderCustomNight() {
    window_.setView(uiView_);
    drawFullScreenBg(sf::Color(6, 7, 10));
    if (!fontLoaded_) return;

    const bool isTouch = Platform::isTouchControlsEnabled();

    // Cohesive CRT Terminal Header
    sf::Text kSub = makeCrispText(monoFont_, "AI_OVERRIDE // CUSTOM SHIFT TERMINAL", isTouch ? 12 : 11);
    kSub.setFillColor(sf::Color(225, 92, 98));
    kSub.setPosition({96.f, 18.f});
    window_.draw(kSub);

    sf::Text title = makeCrispText(font_, "CUSTOM NIGHT", 34);
    title.setFillColor(sf::Color(242, 245, 250));
    sf::FloatRect tbTitle = title.getGlobalBounds();
    title.setPosition({640.f - tbTitle.size.x * 0.5f, 22.f});
    window_.draw(title);

    // Clickable BACK button top-right
    {
        sf::RectangleShape backBtn(customBackRect_.size);
        backBtn.setPosition(customBackRect_.position);
        backBtn.setFillColor(sf::Color(16, 20, 28));
        backBtn.setOutlineThickness(1.4f);
        backBtn.setOutlineColor(sf::Color(86, 98, 118));
        window_.draw(backBtn);
        sf::Text backLbl = makeCrispText(monoFont_, isTouch ? "BACK" : "[ESC] BACK", isTouch ? 16 : 13);
        backLbl.setFillColor(sf::Color(224, 232, 242));
        sf::FloatRect bb = backLbl.getGlobalBounds();
        backLbl.setPosition({customBackRect_.position.x + (customBackRect_.size.x - bb.size.x) * 0.5f,
                             customBackRect_.position.y + (customBackRect_.size.y - bb.size.y) * 0.5f - 2.f});
        window_.draw(backLbl);
    }

    // Compact Presets bar below title
    const std::array<std::string, 5> presetNames = {
        "NIGHTMARE DUO", "LADIES' NIGHT", "HALLWAY RUSH", "SILENT STALKERS", "ALL-OUT 20/20"
    };
    const std::array<std::string, 5> presetSub = {
        "12/12/0/0", "0/8/16/10", "10/0/14/18", "16/16/12/0", "20/20/20/20"
    };
    for (size_t p = 0; p < 5; ++p) {
        bool activeP = (customPresetIdx_ == static_cast<int>(p));
        bool hoverP = (customHoverPreset_ == static_cast<int>(p));
        sf::RectangleShape pb(customPresetRects_[p].size);
        pb.setPosition(customPresetRects_[p].position);
        pb.setFillColor(activeP ? sf::Color(92, 18, 22) : (hoverP ? sf::Color(32, 24, 30) : sf::Color(16, 14, 18)));
        pb.setOutlineThickness(activeP || hoverP ? 2.f : 1.f);
        pb.setOutlineColor(activeP ? sf::Color(235, 100, 95) : (hoverP ? sf::Color(185, 150, 155) : sf::Color(85, 65, 70)));
        window_.draw(pb);

        sf::Text pt(monoFont_, presetNames[p], 12);
        pt.setFillColor(activeP ? sf::Color(255, 240, 210) : sf::Color(210, 208, 215));
        sf::FloatRect ptb = pt.getLocalBounds();
        pt.setPosition({customPresetRects_[p].position.x + (customPresetRects_[p].size.x - ptb.size.x) * 0.5f - ptb.position.x,
                        customPresetRects_[p].position.y + 4.f});
        window_.draw(pt);

        sf::Text ps(monoFont_, presetSub[p], 11);
        ps.setFillColor(sf::Color(150, 145, 155));
        sf::FloatRect psb = ps.getLocalBounds();
        ps.setPosition({customPresetRects_[p].position.x + (customPresetRects_[p].size.x - psb.size.x) * 0.5f - psb.position.x,
                        customPresetRects_[p].position.y + 21.f});
        window_.draw(ps);
    }

    const std::array<std::string, 4> names = {"Freddy", "Bonnie", "Chica", "Foxy"};
    const std::array<int, 4> vals = {customDiff_.freddy, customDiff_.bonnie, customDiff_.chica, customDiff_.foxy};

    // Draw character names & portrait backdrops before 3D OpenGL pass
    for (size_t i = 0; i < 4; ++i) {
        const auto& r = customPortraitRects_[i];
        sf::Text nm(monoFont_, names[i], 28);
        nm.setStyle(sf::Text::Bold);
        nm.setFillColor(vals[i] == 0 ? sf::Color(135, 130, 140) : sf::Color(242, 242, 248));
        sf::FloatRect nb = nm.getLocalBounds();
        nm.setPosition({r.position.x + (r.size.x - nb.size.x) * 0.5f - nb.position.x, 144.f});
        window_.draw(nm);

        sf::RectangleShape cardBg(r.size);
        cardBg.setPosition(r.position);
        cardBg.setFillColor(sf::Color(12, 10, 14));
        window_.draw(cardBg);
    }

    // Render live 3D animatronic models inside the 4 portrait viewports reacting to AI Level (0..20)
    window_.pushGLStates();
    unbindSfmlGLState();
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_SCISSOR_TEST);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_LIGHTING);
    glEnable(GL_COLOR_MATERIAL);
#if !defined(FNN_GLES)
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
#endif
    glEnable(GL_LIGHT0);
    glEnable(GL_LIGHT1);
    glDisable(GL_LIGHT2);
    glDisable(GL_FOG);
    glShadeModel(GL_SMOOTH);
    glLightf(GL_LIGHT0, GL_SPOT_CUTOFF, 180.f);
    glLightf(GL_LIGHT1, GL_SPOT_CUTOFF, 180.f);
    {
        const GLfloat portraitSpec[4] = {0.22f, 0.22f, 0.24f, 1.f};
        const GLfloat noEmit[4] = {0.f, 0.f, 0.f, 1.f};
        glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, portraitSpec);
        glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 24.f);
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, noEmit);
    }

    const sf::Vector2u winSz = getDrawableSize();
    const int winW = static_cast<int>(winSz.x);
    const int winH = static_cast<int>(winSz.y);
    for (size_t i = 0; i < 4; ++i) {
        const auto& r = customPortraitRects_[i];
        int x0 = 0, x1 = 1, yTop = 0, yBot = 1;
#if defined(FNN_MOBILE)
        {
            const float u0 = (r.position.x - uiLeft_) / std::max(1.f, uiRight_ - uiLeft_);
            const float u1 = (r.position.x + r.size.x - uiLeft_) / std::max(1.f, uiRight_ - uiLeft_);
            const float v0 = (r.position.y - uiTop_) / std::max(1.f, uiBottom_ - uiTop_);
            const float v1 = (r.position.y + r.size.y - uiTop_) / std::max(1.f, uiBottom_ - uiTop_);
            x0 = std::clamp(static_cast<int>(u0 * static_cast<float>(winW)), 0, winW);
            x1 = std::clamp(static_cast<int>(u1 * static_cast<float>(winW)), 0, winW);
            yTop = std::clamp(static_cast<int>(v0 * static_cast<float>(winH)), 0, winH);
            yBot = std::clamp(static_cast<int>(v1 * static_cast<float>(winH)), 0, winH);
        }
#else
        {
            sf::Vector2i pMin = window_.mapCoordsToPixel(r.position, uiView_);
            sf::Vector2i pMax = window_.mapCoordsToPixel({r.position.x + r.size.x, r.position.y + r.size.y}, uiView_);
            x0 = std::clamp(pMin.x, 0, winW);
            x1 = std::clamp(pMax.x, 0, winW);
            yTop = std::clamp(pMin.y, 0, winH);
            yBot = std::clamp(pMax.y, 0, winH);
        }
#endif
        int vx = x0;
        int vw = std::max(1, x1 - x0);
        int vh = std::max(1, yBot - yTop);
        int vy = std::max(0, winH - yBot);

        glViewport(vx, vy, vw, vh);
        glScissor(vx, vy, vw, vh);

        float threat = std::clamp(customSmoothLevels_[i] / 20.f, 0.f, 1.f);
        glClearColor(0.035f + threat * 0.055f, 0.025f, 0.035f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        setPerspective(38.0f, static_cast<float>(vw) / static_cast<float>(vh), 0.1f, 20.0f);

        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();

        GLfloat globAmb[] = {0.16f + threat * 0.06f, 0.14f, 0.16f, 1.f};
        glLightModelfv(GL_LIGHT_MODEL_AMBIENT, globAmb);

        GLfloat keyPos[]  = {0.8f, 1.2f, 2.2f, 0.f};
        GLfloat keyDiff[] = {0.72f + threat * 0.14f, 0.68f, 0.66f, 1.f};
        GLfloat keySpec[] = {0.25f, 0.24f, 0.24f, 1.f};
        glLightfv(GL_LIGHT0, GL_POSITION, keyPos);
        glLightfv(GL_LIGHT0, GL_DIFFUSE, keyDiff);
        glLightfv(GL_LIGHT0, GL_SPECULAR, keySpec);

        GLfloat rimPos[]  = {-1.4f, 0.6f, -0.8f, 0.f};
        GLfloat rimDiff[] = {0.22f + threat * 0.72f, 0.06f, 0.07f, 1.f};
        GLfloat rimSpec[] = {0.1f, 0.02f, 0.02f, 1.f};
        glLightfv(GL_LIGHT1, GL_POSITION, rimPos);
        glLightfv(GL_LIGHT1, GL_DIFFUSE, rimDiff);
        glLightfv(GL_LIGHT1, GL_SPECULAR, rimSpec);

        animatronics_.renderCustomNightPortrait(static_cast<int>(i), customSmoothLevels_[i], elapsed_);
    }

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_COLOR_MATERIAL);
    glDisable(GL_LIGHT1);
    glDisable(GL_LIGHT0);
    glDisable(GL_LIGHTING);
    glDisable(GL_DEPTH_TEST);
    glBindTexture(GL_TEXTURE_2D, 0);
    glViewport(0, 0, static_cast<GLsizei>(winSz.x), static_cast<GLsizei>(winSz.y));
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    unbindSfmlGLState();
    window_.popGLStates();
    window_.resetGLStates();

    // Draw crisp portrait borders & A.I. Level < N > controls below each portrait
    window_.setView(uiView_);
    for (size_t i = 0; i < 4; ++i) {
        const auto& r = customPortraitRects_[i];
        bool sel = (customRow_ == static_cast<int>(i));
        bool hov = (customHoverCard_ == static_cast<int>(i));
        int v = vals[i];
        float threat = static_cast<float>(v) / 20.f;

        sf::RectangleShape border(r.size);
        border.setPosition(r.position);
        border.setFillColor(sf::Color::Transparent);
        border.setOutlineThickness((sel || hov) ? 2.5f : 1.5f);
        border.setOutlineColor(sel ? sf::Color(255, 195, 110)
                                   : (hov ? sf::Color(230, 220, 200)
                                          : sf::Color(static_cast<std::uint8_t>(95 + threat * 145),
                                                      static_cast<std::uint8_t>(85 - threat * 45),
                                                      static_cast<std::uint8_t>(95 - threat * 50))));
        window_.draw(border);

        sf::Text aiLbl(monoFont_, "A.I. Level", 21);
        aiLbl.setFillColor(sf::Color(228, 228, 232));
        sf::FloatRect alb = aiLbl.getLocalBounds();
        aiLbl.setPosition({r.position.x + (r.size.x - alb.size.x) * 0.5f - alb.position.x, 444.f});
        window_.draw(aiLbl);

        sf::RectangleShape mBtn(customMinusRects_[i].size);
        mBtn.setPosition(customMinusRects_[i].position);
        mBtn.setFillColor(sf::Color(30, 30, 34));
        mBtn.setOutlineThickness(1.5f);
        mBtn.setOutlineColor(sf::Color(145, 145, 155));
        window_.draw(mBtn);
        sf::Text mTxt(monoFont_, "<", 26);
        mTxt.setStyle(sf::Text::Bold);
        mTxt.setFillColor(sf::Color(245, 245, 248));
        sf::FloatRect mb = mTxt.getLocalBounds();
        mTxt.setPosition({customMinusRects_[i].position.x + (customMinusRects_[i].size.x - mb.size.x) * 0.5f - mb.position.x,
                          customMinusRects_[i].position.y + (customMinusRects_[i].size.y - mb.size.y) * 0.5f - mb.position.y - 2.f});
        window_.draw(mTxt);

        sf::Text vTxt(monoFont_, std::to_string(v), 34);
        vTxt.setStyle(sf::Text::Bold);
        vTxt.setFillColor(v == 0 ? sf::Color(150, 150, 160) : (v >= 16 ? sf::Color(255, 85, 80) : sf::Color(248, 248, 250)));
        sf::FloatRect vb = vTxt.getLocalBounds();
        vTxt.setPosition({r.position.x + (r.size.x - vb.size.x) * 0.5f - vb.position.x, 480.f});
        window_.draw(vTxt);

        sf::RectangleShape pBtn(customPlusRects_[i].size);
        pBtn.setPosition(customPlusRects_[i].position);
        pBtn.setFillColor(sf::Color(30, 30, 34));
        pBtn.setOutlineThickness(1.5f);
        pBtn.setOutlineColor(sf::Color(145, 145, 155));
        window_.draw(pBtn);
        sf::Text pTxt(monoFont_, ">", 26);
        pTxt.setStyle(sf::Text::Bold);
        pTxt.setFillColor(sf::Color(245, 245, 248));
        sf::FloatRect pb = pTxt.getLocalBounds();
        pTxt.setPosition({customPlusRects_[i].position.x + (customPlusRects_[i].size.x - pb.size.x) * 0.5f - pb.position.x,
                          customPlusRects_[i].position.y + (customPlusRects_[i].size.y - pb.size.y) * 0.5f - pb.position.y - 2.f});
        window_.draw(pTxt);

        const char* tier = (v == 0) ? "INACTIVE"
                         : (v <= 5) ? "VERY EASY"
                         : (v <= 10) ? "MODERATE"
                         : (v <= 15) ? "HARD"
                         : (v <= 19) ? "HOSTILE" : "MAX THREAT";
        sf::Text tLbl(monoFont_, tier, 13);
        tLbl.setFillColor(v == 0 ? sf::Color(105, 105, 115) : (v >= 16 ? sf::Color(235, 90, 85) : sf::Color(175, 170, 180)));
        sf::FloatRect tlb = tLbl.getLocalBounds();
        tLbl.setPosition({r.position.x + (r.size.x - tlb.size.x) * 0.5f - tlb.position.x, 536.f});
        window_.draw(tLbl);
    }

    // Bottom-left difficulty legend (matching classic FNAF reference)
    sf::Text legend(monoFont_, "(0)off  (1-5)easy  (6-10)med  (11-15)hard  (16-20)extreme", 15);
    legend.setFillColor(sf::Color(215, 215, 222));
    legend.setPosition({96.f, 628.f});
    window_.draw(legend);

    // Bottom-right RANDOM, RESET, and classic READY button
    int totalDiff = vals[0] + vals[1] + vals[2] + vals[3];
    bool canStart = (totalDiff > 0);

    auto drawActionBtn = [&](const sf::FloatRect& r, const std::string& label, sf::Color fill, sf::Color outline, unsigned int sz) {
        sf::RectangleShape b(r.size);
        b.setPosition(r.position);
        b.setFillColor(fill);
        b.setOutlineThickness(2.f);
        b.setOutlineColor(outline);
        window_.draw(b);
        sf::Text t(monoFont_, label, sz);
        t.setStyle(sf::Text::Bold);
        t.setFillColor(sf::Color(246, 246, 250));
        sf::FloatRect tb = t.getLocalBounds();
        t.setPosition({r.position.x + (r.size.x - tb.size.x) * 0.5f - tb.position.x,
                       r.position.y + (r.size.y - tb.size.y) * 0.5f - tb.position.y - 2.f});
        window_.draw(t);
    };

    drawActionBtn(customRandomRect_, "RANDOM",
                  customHoverAction_ == 0 ? sf::Color(48, 42, 66) : sf::Color(32, 28, 44),
                  customHoverAction_ == 0 ? sf::Color(185, 175, 225) : sf::Color(135, 125, 175), 16);
    drawActionBtn(customResetRect_,  "RESET",
                  customHoverAction_ == 1 ? sf::Color(54, 36, 40) : sf::Color(36, 26, 28),
                  customHoverAction_ == 1 ? sf::Color(195, 150, 155) : sf::Color(145, 110, 115), 16);
    drawActionBtn(customStartRect_,
                  canStart ? "READY" : "SET AI > 0",
                  canStart ? (customHoverAction_ == 2 ? sf::Color(125, 125, 134) : sf::Color(95, 95, 102)) : sf::Color(34, 30, 34),
                  canStart ? sf::Color(245, 245, 250) : sf::Color(90, 80, 85),
                  canStart ? 28u : 17u);

    sf::Text hint = makeCrispText(monoFont_,
        isTouch ? "TAP PORTRAIT TO TOGGLE  |  TAP < / > TO ADJUST AI  |  TAP READY TO START"
                : "[CLICK PORTRAIT] ON/OFF  |  [LEFT/RIGHT or </>] ADJUST  |  [ENTER] READY  |  [ESC] BACK",
        isTouch ? 14 : 13);
    hint.setFillColor(sf::Color(145, 154, 170));
    hint.setPosition({96.f, 680.f});
    window_.draw(hint);

    drawCrtOverlay(28, 135);
}

void Game::renderHUD() {
    window_.setView(uiView_);
    if (!fontLoaded_) return;

    if (!cameras_.isOpen()) {
        sf::RectangleShape clockBg({176.f, 70.f});
        clockBg.setPosition({1082.f, 18.f});
        clockBg.setFillColor(sf::Color(8, 10, 14, 185));
        clockBg.setOutlineThickness(1.f);
        clockBg.setOutlineColor(sf::Color(90, 100, 115, 160));
        window_.draw(clockBg);

        std::string hrStr = (currentHour_ == 0) ? "12 AM" : (std::to_string(currentHour_) + " AM");
        sf::Text timeTxt(font_, hrStr, 30);
        timeTxt.setFillColor(sf::Color(242, 246, 248));
        sf::FloatRect tb = timeTxt.getLocalBounds();
        timeTxt.setPosition({1244.f - tb.size.x - tb.position.x, 22.f});
        window_.draw(timeTxt);

        std::string nightLabel = powerOutage_
            ? "CLOCK PAUSED"
            : (isCustomNight_ ? "CUSTOM NIGHT" : ("NIGHT " + std::to_string(currentNight_)));
        sf::Text nightTxt(monoFont_, nightLabel, 17);
        nightTxt.setFillColor(powerOutage_ ? sf::Color(245, 92, 92) : sf::Color(205, 212, 222));
        sf::FloatRect nb = nightTxt.getLocalBounds();
        nightTxt.setPosition({1244.f - nb.size.x - nb.position.x, 60.f});
        window_.draw(nightTxt);
    }

    std::ostringstream ss;
    if (powerOutage_) {
        ss << "POWER OUTAGE!  |  FUSES HELD: " << heldBatteries_ << "/3"
           << "  |  STAMINA: " << static_cast<int>(stamina_) << "%";
    } else {
        ss << "POWER: " << static_cast<int>(battery_)
           << "%  |  STAMINA: " << static_cast<int>(stamina_) << "%";

    }

    sf::RectangleShape hudBg({920.f, 30.f});
    hudBg.setPosition({24.f, 674.f});
    hudBg.setFillColor(sf::Color(8, 10, 14, 185));
    window_.draw(hudBg);

    sf::Text hudTxt(monoFont_, ss.str(), 13);
    hudTxt.setFillColor(powerOutage_ ? sf::Color(255, 85, 85) : sf::Color(215, 225, 220));
    hudTxt.setPosition({32.f, 681.f});
    window_.draw(hudTxt);

    if (!cameras_.isOpen()) {
        const bool canInteract = !interactPrompt_.empty();
        if (canInteract) {
            sf::CircleShape ring(7.5f);
            ring.setOrigin({7.5f, 7.5f});
            ring.setPosition({640.f, 360.f});
            ring.setFillColor(sf::Color::Transparent);
            ring.setOutlineThickness(1.5f);
            ring.setOutlineColor(sf::Color(255, 215, 130, 195));
            window_.draw(ring);
        }
        sf::CircleShape dot(canInteract ? 3.4f : 2.8f);
        dot.setOrigin({canInteract ? 3.4f : 2.8f, canInteract ? 3.4f : 2.8f});
        dot.setFillColor(canInteract ? sf::Color(255, 230, 160, 230) : sf::Color(255, 255, 255, 160));
        dot.setPosition({640.f, 360.f});
        window_.draw(dot);

        if (!interactPrompt_.empty()) {
            sf::Text pr(monoFont_, interactPrompt_, 16);
            pr.setFillColor(sf::Color(235, 240, 245));
            sf::FloatRect pb = pr.getLocalBounds();
            sf::RectangleShape pill({pb.size.x + 28.f, 32.f});
            pill.setPosition({(1280.f - pill.getSize().x) * 0.5f, 412.f});
            pill.setFillColor(sf::Color(10, 12, 16, 200));
            pill.setOutlineThickness(1.f);
            pill.setOutlineColor(sf::Color(150, 160, 175));
            window_.draw(pill);
            pr.setPosition({(1280.f - pb.size.x) * 0.5f, 418.f});
            window_.draw(pr);
        }

        // 4-Bar Flashlight Battery Indicator (top-left corner with safe margin)
        {
            const float bx = 24.f;
            const float by = mouseLocked_ ? 22.f : 54.f;
            const float bw = 92.f;
            const float bh = 36.f;

            sf::RectangleShape body({bw, bh});
            body.setPosition({bx, by});
            body.setFillColor(sf::Color(8, 10, 14, 185));
            body.setOutlineThickness(2.5f);
            body.setOutlineColor(sf::Color(240, 242, 246));
            window_.draw(body);

            sf::RectangleShape cap({8.f, 16.f});
            cap.setPosition({bx + bw + 2.5f, by + (bh - 16.f) * 0.5f});
            cap.setFillColor(sf::Color::Transparent);
            cap.setOutlineThickness(2.5f);
            cap.setOutlineColor(sf::Color(240, 242, 246));
            window_.draw(cap);

            int curBars = (flashlightBattery_ <= 0.1f) ? 0
                        : std::clamp(static_cast<int>(std::ceil(flashlightBattery_ / 25.f)), 1, 4);

            const float pad = 5.f;
            const float gap = 3.5f;
            const float segW = (bw - pad * 2.f - gap * 3.f) / 4.f;
            const float segH = bh - pad * 2.f;

            for (int i = 0; i < 4; ++i) {
                bool drawBar = false;
                sf::Color col(242, 244, 248);

                if (i == batteryRestoreBarIdx_ && batteryRestoreAnimTimer_ > 0.f) {
                    drawBar = true;
                    bool flashWhite = (static_cast<int>(batteryRestoreAnimTimer_ * 18.f) % 2) == 0;
                    col = flashWhite ? sf::Color(255, 255, 255) : sf::Color(195, 235, 255);
                } else if (i < curBars) {
                    drawBar = true;
                    if (curBars == 1 && i == 0) {
                        bool pulseOn = (std::sin(elapsed_ * 14.f) > -0.35f);
                        col = pulseOn ? sf::Color(225, 38, 38) : sf::Color(150, 25, 25);
                    }
                } else if (i == flashlightDropBarIdx_ && flashlightDropAnimTimer_ > 0.f) {
                    bool flickerOn = (static_cast<int>(flashlightDropAnimTimer_ * 22.f) % 2) == 0;
                    if (flickerOn) {
                        drawBar = true;
                        col = (i == 0) ? sf::Color(240, 42, 42) : sf::Color(255, 255, 255);
                    }
                }

                if (drawBar) {
                    sf::RectangleShape seg({segW, segH});
                    seg.setPosition({bx + pad + static_cast<float>(i) * (segW + gap), by + pad});
                    seg.setFillColor(col);
                    window_.draw(seg);
                }
            }

            if (monoLoaded_) {
                std::string invStr = "RESERVE: " + std::to_string(reserveBatteries_) +
                                     (batteryAutoPending_ ? " (CHARGING...)" : "");
                sf::Text invTxt(monoFont_, invStr, 13);
                invTxt.setFillColor(reserveBatteries_ > 0 ? sf::Color(220, 240, 255) : sf::Color(155, 160, 170));
                invTxt.setPosition({bx, by + bh + 6.f});
                window_.draw(invTxt);
            }
        }

        if (!mouseLocked_ && !Platform::isTouchControlsEnabled()) {
            sf::Text ml(monoFont_, "CURSOR UNLOCKED - PRESS [L] OR [TAB] TO LOCK AIM", 14);
            ml.setFillColor(sf::Color(255, 185, 95));
            ml.setPosition({24.f, 22.f});
            window_.draw(ml);
        }
    }

    if (Platform::isTouchControlsEnabled() && screen_ == Screen::Playing) {
        renderTouchControlsHUD();
    }
}

void Game::renderTouchControlsHUD() {
    window_.setView(uiView_);
    if (!fontLoaded_) return;

    const float alphaMul = std::clamp(touchBtnAlpha_, 0.45f, 1.0f);
    auto scaleAlpha = [&](sf::Color c) -> sf::Color {
        c.a = static_cast<std::uint8_t>(std::clamp(static_cast<float>(c.a) * alphaMul, 0.f, 255.f));
        return c;
    };
    auto drawTouchBtn = [&](const sf::FloatRect& r, const std::string& lbl, const std::string& sub,
                            sf::Color fill, sf::Color outline, sf::Color txtCol) {
        fill = scaleAlpha(fill);
        outline = scaleAlpha(outline);
        txtCol = scaleAlpha(txtCol);
        sf::RectangleShape b(r.size);
        b.setPosition(r.position);
        b.setFillColor(fill);
        b.setOutlineThickness(1.8f);
        b.setOutlineColor(outline);
        window_.draw(b);

        sf::Text t(monoFont_, lbl, 14);
        t.setFillColor(txtCol);
        sf::FloatRect tb = t.getLocalBounds();
        float yOff = sub.empty() ? ((r.size.y - tb.size.y) * 0.5f - tb.position.y)
                                 : (r.size.y * 0.34f - tb.size.y * 0.5f - tb.position.y);
        t.setPosition({r.position.x + (r.size.x - tb.size.x) * 0.5f - tb.position.x, r.position.y + yOff});
        window_.draw(t);

        if (!sub.empty()) {
            sf::Text st(monoFont_, sub, 10);
            st.setFillColor(sf::Color(txtCol.r, txtCol.g, txtCol.b, 195));
            sf::FloatRect sb = st.getLocalBounds();
            st.setPosition({r.position.x + (r.size.x - sb.size.x) * 0.5f - sb.position.x,
                            r.position.y + r.size.y * 0.68f - sb.size.y * 0.5f - sb.position.y});
            window_.draw(st);
        }
    };

    if (cameras_.isOpen()) {
        drawTouchBtn(touchCamCloseRect_, "CLOSE MONITOR", "TAP TO LOWER",
                     sf::Color(48, 14, 20, 215), sf::Color(228, 48, 58, 230), sf::Color(255, 224, 226));
        return;
    }

    // 1. Left Side: Atmospheric Semi-Transparent Floating Virtual Thumbstick
    {
        const float outerR = 76.f;
        const float innerR = 30.f;
        const bool active = (touchMoveFinger_ >= 0);
        const bool sprintRing = active && (std::hypot(touchStickVec_.x, touchStickVec_.y) > 0.86f);

        sf::CircleShape base(outerR);
        base.setOrigin({outerR, outerR});
        base.setPosition(touchStickOrigin_);
        base.setFillColor(sf::Color(10, 12, 18, active ? 132 : 76));
        base.setOutlineThickness(2.f);
        base.setOutlineColor(sprintRing ? sf::Color(245, 168, 42, 220)
                                        : (active ? sf::Color(218, 42, 54, 195) : sf::Color(112, 124, 144, 118)));
        window_.draw(base);

        sf::RectangleShape hTick({outerR * 1.15f, 1.f});
        hTick.setOrigin({outerR * 0.575f, 0.5f});
        hTick.setPosition(touchStickOrigin_);
        hTick.setFillColor(sf::Color(145, 158, 178, active ? 62 : 34));
        window_.draw(hTick);

        sf::RectangleShape vTick({1.f, outerR * 1.15f});
        vTick.setOrigin({0.5f, outerR * 0.575f});
        vTick.setPosition(touchStickOrigin_);
        vTick.setFillColor(sf::Color(145, 158, 178, active ? 62 : 34));
        window_.draw(vTick);

        sf::Vector2f knobPos = {touchStickOrigin_.x + touchStickVec_.x * outerR,
                                touchStickOrigin_.y + touchStickVec_.y * outerR};
        sf::CircleShape knob(innerR);
        knob.setOrigin({innerR, innerR});
        knob.setPosition(knobPos);
        knob.setFillColor(sprintRing ? sf::Color(245, 168, 42, 190)
                                     : (active ? sf::Color(218, 38, 50, 175) : sf::Color(46, 54, 70, 130)));
        knob.setOutlineThickness(2.f);
        knob.setOutlineColor(sf::Color(235, 240, 248, active ? 225 : 130));
        window_.draw(knob);
    }

    // 2. Right Thumb Cluster: Flashlight, Interact/Door, Crouch, Camera Monitor
    {
        std::string flSub = flashlightOn_ ? ("ON " + std::to_string(static_cast<int>(flashlightBattery_)) + "%") : "OFF";
        drawTouchBtn(touchFlashRect_, "LIGHT", flSub,
                     flashlightOn_ ? sf::Color(72, 52, 16, 195) : sf::Color(14, 18, 26, 175),
                     flashlightOn_ ? sf::Color(250, 192, 64, 235) : sf::Color(92, 104, 124, 185),
                     flashlightOn_ ? sf::Color(255, 235, 168) : sf::Color(200, 210, 224));

        bool hasCtx = !interactPrompt_.empty();
        drawTouchBtn(touchInteractRect_, hasCtx ? "USE" : "DOOR", hasCtx ? "READY" : "INTERACT",
                     hasCtx ? sf::Color(18, 72, 50, 215) : sf::Color(14, 18, 26, 155),
                     hasCtx ? sf::Color(52, 211, 153, 240) : sf::Color(78, 88, 108, 165),
                     hasCtx ? sf::Color(190, 255, 225) : sf::Color(178, 188, 206));

        drawTouchBtn(touchCrouchRect_, "CROUCH", touchCrouchToggled_ ? "LOW" : "STAND",
                     touchCrouchToggled_ ? sf::Color(68, 26, 28, 205) : sf::Color(14, 18, 26, 165),
                     touchCrouchToggled_ ? sf::Color(238, 88, 92, 235) : sf::Color(78, 88, 108, 175),
                     touchCrouchToggled_ ? sf::Color(255, 190, 195) : sf::Color(196, 206, 220));

        drawTouchBtn(touchRunRect_, "RUN", touchRunToggled_ ? "SPRINT" : "WALK",
                     touchRunToggled_ ? sf::Color(74, 48, 14, 205) : sf::Color(14, 18, 26, 165),
                     touchRunToggled_ ? sf::Color(245, 168, 42, 235) : sf::Color(78, 88, 108, 175),
                     touchRunToggled_ ? sf::Color(255, 228, 165) : sf::Color(196, 206, 220));

        bool camAvail = (!powerOutage_ && !cameras_.isBlackedOut());
        drawTouchBtn(touchCamRect_, "CAM", camAvail ? "TABLET" : "OFFLINE",
                     camAvail ? sf::Color(20, 32, 48, 195) : sf::Color(32, 14, 16, 170),
                     camAvail ? sf::Color(92, 178, 245, 225) : sf::Color(145, 48, 54, 185),
                     camAvail ? sf::Color(215, 238, 255) : sf::Color(215, 108, 112));
    }

    // 3. Top Safe-Area Pause Button
    drawTouchBtn(touchPauseRect_, "II", "",
                 sf::Color(12, 15, 22, 185), sf::Color(115, 126, 148, 195), sf::Color(232, 238, 246));
}

std::string Game::getDeathTip() const {
    static const std::array<std::array<const char*, 3>, 4> kTips = {{
        {{
            "TIP: Watch Show Stage (CAM 1A) periodically to stall Freddy's descent.",
            "TIP: Listen for Freddles in East Hall and shut the Right Door [E] before Freddy breaches.",
            "TIP: If you run into Freddy outside the Office, turn OFF your flashlight within 3.0s!"
        }},
        {{
            "TIP: Monitor Bonnie's Stage Indicator on the security camera feed (Stage 1 to 4).",
            "TIP: Shock Bonnie on CAM 5 [X] only when he reaches Stage 4 and your light flickers.",
            "TIP: Shocking Bonnie too early on Stages 1-3 triggers an instant jumpscare."
        }},
        {{
            "TIP: Turn OFF your flashlight within 2.0s if you shine it on Chica while she roams.",
            "TIP: Use REVERSE MUSIC BOX [V] on CAM 6 to recall Chica back to the Kitchen.",
            "TIP: Do not rely on the Right Door against Chica - her Cupcake can slip inside."
        }},
        {{
            "TIP: Watch Pirate Cove (CAM 1C) - when curtains open fully, Foxy is about to sprint.",
            "TIP: Shut the Left Door [E] at the door panel before Nightmare Foxy reaches the Office.",
            "TIP: If Foxy enters the Office, shine your flashlight on him for 3.0s (costs 25% power)."
        }}
    }};
    if (killerIdx_ == 4) {
        return "TIP: Close the Left Door [E] if Nightmare Cupcake slips out of the Dining Area!";
    }
    int who = std::clamp(killerIdx_, 0, 3);
    int idx = std::max(0, deathTipCount_ - 1) % 3;
    return kTips[static_cast<size_t>(who)][static_cast<size_t>(idx)];
}

void Game::syncDiscordPresence() {
    std::string details = "FIVE NIGHTS AT NIGHTMARES";
    std::string state = "In Main Menu";
    switch (screen_) {
        case Screen::Splash:
        case Screen::MainMenu:
        case Screen::Tutorial:
        case Screen::Settings:
            state = "In Main Menu";
            break;
        case Screen::Chapters:
            state = "Selecting Chapter";
            break;
        case Screen::CustomNight:
            state = "Configuring Custom Night";
            break;
        case Screen::Extras:
            state = "Inspecting 3D Dossiers";
            break;
        case Screen::Paused:
            state = isCustomNight_ ? "Paused (Custom Night)" : ("Paused (Night " + std::to_string(currentNight_) + ")");
            break;
        case Screen::PreNightIntro:
        case Screen::NightIntro:
        case Screen::Playing:
        case Screen::Jumpscare:
            state = isCustomNight_ ? "Playing Custom Night" : ("Playing Night " + std::to_string(currentNight_));
            break;
        case Screen::GameOver:
            state = "Game Over";
            break;
        case Screen::SixAMSequence:
        case Screen::NightCompleted:
        case Screen::FinalVictory:
            state = isCustomNight_ ? "Victory - Custom Night" : ("Victory - Night " + std::to_string(currentNight_));
            break;
        case Screen::Chapter1Ending:
            state = "Chapter 1 Finale - Escaping";
            break;
    }
    discordRpc_.updatePresence(details, state);
}

void Game::renderEndScreen(const std::string& title, const std::string& sub, const std::vector<std::string>& items) {
    window_.setView(uiView_);
    drawFullScreenBg(sf::Color(6, 7, 10));
    if (!fontLoaded_) return;

    sf::Text t(font_, title, 48);
    t.setFillColor(sf::Color(245, 245, 250));
    sf::FloatRect tb = t.getLocalBounds();
    t.setPosition({(1280.f - tb.size.x) * 0.5f - tb.position.x, 196.f});
    window_.draw(t);

    sf::Text s(monoFont_, sub, 20);
    s.setFillColor(sf::Color(245, 182, 72));
    sf::FloatRect sb = s.getLocalBounds();
    s.setPosition({(1280.f - sb.size.x) * 0.5f - sb.position.x, 272.f});
    window_.draw(s);

    for (size_t i = 0; i < items.size(); ++i) {
        sf::Text it(monoFont_, items[i], 17);
        it.setFillColor(sf::Color(196, 204, 218));
        sf::FloatRect ib = it.getLocalBounds();
        it.setPosition({(1280.f - ib.size.x) * 0.5f - ib.position.x, 344.f + static_cast<float>(i) * 34.f});
        window_.draw(it);
    }

    bool showActions = (screen_ == Screen::NightCompleted || screen_ == Screen::FinalVictory ||
                        (screen_ == Screen::GameOver && !gameOverVoiceActive_));
    if (showActions) {
        auto drawEndBtn = [&](const sf::FloatRect& r, const std::string& lbl, sf::Color fill, sf::Color out) {
            sf::RectangleShape b(r.size);
            b.setPosition(r.position);
            b.setFillColor(fill);
            b.setOutlineThickness(1.6f);
            b.setOutlineColor(out);
            window_.draw(b);
            sf::Text bt(monoFont_, lbl, 16);
            bt.setFillColor(sf::Color(244, 248, 252));
            sf::FloatRect bb = bt.getLocalBounds();
            bt.setPosition({r.position.x + (r.size.x - bb.size.x) * 0.5f - bb.position.x,
                            r.position.y + (r.size.y - bb.size.y) * 0.5f - bb.position.y});
            window_.draw(bt);
        };
        const bool isTouch = Platform::isTouchControlsEnabled();
        if (screen_ == Screen::GameOver) {
            drawEndBtn(endPrimaryBtnRect_,   isTouch ? "RETRY SHIFT" : "RETRY SHIFT  [R]", sf::Color(78, 18, 24, 235), sf::Color(232, 48, 56));
            drawEndBtn(endSecondaryBtnRect_, isTouch ? "MAIN MENU"   : "MAIN MENU  [ESC]", sf::Color(18, 22, 32, 235), sf::Color(98, 110, 130));
        } else if (screen_ == Screen::NightCompleted) {
            drawEndBtn(endPrimaryBtnRect_,   isTouch ? "NEXT NIGHT"  : "NEXT NIGHT  [ENTER]", sf::Color(18, 72, 48, 235), sf::Color(52, 211, 153));
            drawEndBtn(endSecondaryBtnRect_, isTouch ? "MAIN MENU"   : "MAIN MENU  [ESC]",    sf::Color(18, 22, 32, 235), sf::Color(98, 110, 130));
        } else {
            drawEndBtn(endPrimaryBtnRect_,   isTouch ? "MAIN MENU"   : "MAIN MENU  [ENTER]",  sf::Color(22, 68, 48, 235), sf::Color(52, 211, 153));
        }
    }

    drawCrtOverlay(32, 145);
}

} // namespace fnn
