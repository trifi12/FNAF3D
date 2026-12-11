cmake_minimum_required(VERSION 3.22)
project(fnaf3d LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(GAME_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../.." ABSOLUTE)
set(SFML_ROOT "${CMAKE_ANDROID_NDK}/sources/third_party/sfml/lib/${CMAKE_ANDROID_ARCH_ABI}/cmake/SFML")

add_library(fnaf3d SHARED
    "${GAME_ROOT}/src/main.cpp"
    "${GAME_ROOT}/src/Platform.cpp"
    "${GAME_ROOT}/src/GLESCompat.cpp"
    "${GAME_ROOT}/src/Game.cpp"
    "${GAME_ROOT}/src/ObjModel.cpp"
    "${GAME_ROOT}/src/WorldMap.cpp"
    "${GAME_ROOT}/src/Animatronics.cpp"
    "${GAME_ROOT}/src/CameraSystem.cpp"
    "${GAME_ROOT}/src/AudioManager.cpp"
    "${GAME_ROOT}/src/DiscordRPC.cpp"
)

target_include_directories(fnaf3d PRIVATE "${GAME_ROOT}/include")
target_compile_options(fnaf3d PRIVATE -O3 -ffast-math -DFNN_USE_GLES)

find_package(SFML 3 REQUIRED COMPONENTS Graphics Audio Window System Main)
target_link_libraries(fnaf3d PRIVATE
    SFML::Graphics
    SFML::Audio
    SFML::Window
    SFML::System
    GLESv1_CM
    android
    log
)

target_link_libraries(fnaf3d PUBLIC
    -Wl,--whole-archive
    SFML::Main
    -Wl,--no-whole-archive
)

target_link_options(fnaf3d PRIVATE "-Wl,-z,max-page-size=16384")
