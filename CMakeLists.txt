cmake_minimum_required(VERSION 3.16)
project(FiveNightsAtNightmares VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(SFML 3 COMPONENTS Graphics Audio Window System REQUIRED)
find_package(OpenGL REQUIRED)

set(SOURCES
    src/main.cpp
    src/Platform.cpp
    src/GLESCompat.cpp
    src/Game.cpp
    src/ObjModel.cpp
    src/WorldMap.cpp
    src/Animatronics.cpp
    src/CameraSystem.cpp
    src/AudioManager.cpp
    src/DiscordRPC.cpp
)

if(WIN32)
    enable_language(RC)
    list(APPEND SOURCES resources/app.rc)
endif()

add_executable(FiveNightsAtNightmares ${SOURCES})

target_include_directories(FiveNightsAtNightmares PRIVATE include)
target_link_libraries(FiveNightsAtNightmares PRIVATE
    SFML::Graphics
    SFML::Audio
    SFML::Window
    SFML::System
    OpenGL::GL
)

if(MINGW)
    target_link_options(FiveNightsAtNightmares PRIVATE -mwindows)
elseif(MSVC)
    target_compile_options(FiveNightsAtNightmares PRIVATE /W4)
else()
    target_compile_options(FiveNightsAtNightmares PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_custom_command(TARGET FiveNightsAtNightmares POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${CMAKE_SOURCE_DIR}/assets $<TARGET_FILE_DIR:FiveNightsAtNightmares>/assets
)
