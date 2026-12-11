cmake_minimum_required(VERSION 3.20)
project(FiveNightsAtNightmares VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/..")

set(SFML_STATIC_LIBRARIES TRUE)
find_package(SFML 3 COMPONENTS Graphics Audio Window System Main REQUIRED)

set(SOURCES
    "${ROOT_DIR}/src/main.cpp"
    "${ROOT_DIR}/src/Platform.cpp"
    "${ROOT_DIR}/src/GLESCompat.cpp"
    "${ROOT_DIR}/src/Game.cpp"
    "${ROOT_DIR}/src/ObjModel.cpp"
    "${ROOT_DIR}/src/WorldMap.cpp"
    "${ROOT_DIR}/src/Animatronics.cpp"
    "${ROOT_DIR}/src/CameraSystem.cpp"
    "${ROOT_DIR}/src/AudioManager.cpp"
    "${ROOT_DIR}/src/DiscordRPC.cpp"
)

add_executable(FiveNightsAtNightmares MACOSX_BUNDLE ${SOURCES})

target_include_directories(FiveNightsAtNightmares PRIVATE "${ROOT_DIR}/include")

target_compile_definitions(FiveNightsAtNightmares PRIVATE
    FNN_USE_GLES
    FNN_IOS=1
    FNN_MOBILE=1
    GLES_SILENCE_DEPRECATION
    _FORTIFY_SOURCE=2
)

target_compile_options(FiveNightsAtNightmares PRIVATE
    -O3
    -ffast-math
    -fstack-protector-strong
    -fvisibility=hidden
    -Wno-deprecated-declarations
)

target_link_libraries(FiveNightsAtNightmares PRIVATE
    SFML::Main
    SFML::Graphics
    SFML::Audio
    SFML::Window
    SFML::System
    "-framework OpenGLES"
    "-framework UIKit"
    "-framework Foundation"
    "-framework CoreFoundation"
    "-framework CoreGraphics"
    "-framework QuartzCore"
    "-framework CoreMotion"
    "-framework AVFoundation"
    "-framework AudioToolbox"
    "-framework CoreAudio"
)

set_target_properties(FiveNightsAtNightmares PROPERTIES
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "com.trifi12.fnaf3d"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
    XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET "14.0"
    XCODE_ATTRIBUTE_ONLY_ACTIVE_ARCH "NO"
    XCODE_ATTRIBUTE_DEAD_CODE_STRIPPING "YES"
    XCODE_ATTRIBUTE_GCC_SYMBOLS_PRIVATE_EXTERN "YES"
    XCODE_ATTRIBUTE_DEPLOYMENT_POSTPROCESSING "YES"
    XCODE_ATTRIBUTE_STRIP_INSTALLED_PRODUCT "YES"
    XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO"
    XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED "NO"
    XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY ""
)
