cmake_minimum_required(VERSION 3.22)
project(FiveNightsAtNightmares VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(FNN_IS_IOS FALSE)
if(IOS OR CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(FNN_IS_IOS TRUE)
    enable_language(OBJCXX)
endif()

set(FNN_IS_ANDROID FALSE)
if(ANDROID OR CMAKE_SYSTEM_NAME STREQUAL "Android")
    set(FNN_IS_ANDROID TRUE)
endif()

set(SOURCES
    src/main.cpp
    src/Game.cpp
    src/ObjModel.cpp
    src/WorldMap.cpp
    src/AIDirector.cpp
    src/Animatronics.cpp
    src/CameraSystem.cpp
    src/AudioManager.cpp
    src/DiscordRPC.cpp
    src/ShaderProgram.cpp
)

if(FNN_IS_IOS)
    list(APPEND SOURCES src/PlatformIOS.mm)

    find_package(SFML 3 COMPONENTS Main Graphics Audio Window System QUIET)
    if(NOT SFML_FOUND)
        include(FetchContent)
        set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
        set(SFML_BUILD_NETWORK OFF CACHE BOOL "" FORCE)
        set(SFML_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(SFML_BUILD_TEST_SUITE OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(
            SFML
            GIT_REPOSITORY https://github.com/SFML/SFML.git
            GIT_TAG 3.0.1
            GIT_SHALLOW ON
        )
        FetchContent_MakeAvailable(SFML)
    endif()

    set(IOS_ASSET_CATALOG "${CMAKE_SOURCE_DIR}/ios/Assets.xcassets")
    set(IOS_LAUNCH_STORYBOARD "${CMAKE_SOURCE_DIR}/ios/LaunchScreen.storyboard")
    add_executable(FiveNightsAtNightmares MACOSX_BUNDLE
        ${SOURCES}
        ${IOS_ASSET_CATALOG}
        ${IOS_LAUNCH_STORYBOARD}
    )

    set_source_files_properties(${IOS_ASSET_CATALOG} ${IOS_LAUNCH_STORYBOARD} PROPERTIES
        MACOSX_PACKAGE_LOCATION Resources
    )

    target_include_directories(FiveNightsAtNightmares PRIVATE include)
    target_compile_definitions(FiveNightsAtNightmares PRIVATE GLES_SILENCE_DEPRECATION=1 FNN_IOS=1)
    target_compile_options(FiveNightsAtNightmares PRIVATE
        $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>
        -Wall -Wextra
    )

    target_link_libraries(FiveNightsAtNightmares PRIVATE
        SFML::Main
        SFML::Graphics
        SFML::Audio
        SFML::Window
        SFML::System
        "-framework UIKit"
        "-framework Foundation"
        "-framework CoreGraphics"
        "-framework QuartzCore"
        "-framework OpenGLES"
        "-framework AVFoundation"
        "-framework AudioToolbox"
        "-framework CoreMotion"
    )

    set_target_properties(FiveNightsAtNightmares PROPERTIES
        OUTPUT_NAME "FNAN"
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "FNAN"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.treetifystudios.fnan"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "1.0"
        MACOSX_BUNDLE_BUNDLE_VERSION "1"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/ios/Info.plist.in"
        XCODE_ATTRIBUTE_PRODUCT_NAME "FNAN"
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "com.treetifystudios.fnan"
        XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
        XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET "15.0"
        XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME "AppIcon"
        XCODE_ATTRIBUTE_ENABLE_BITCODE "NO"
        XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC "YES"
    )

    add_custom_command(TARGET FiveNightsAtNightmares POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/assets"
        "$<TARGET_BUNDLE_CONTENT_DIR:FiveNightsAtNightmares>/assets"
    )
elseif(FNN_IS_ANDROID)
    list(APPEND SOURCES src/PlatformAndroid.cpp)

    find_package(SFML 3 COMPONENTS Main Graphics Audio Window System QUIET)
    if(NOT SFML_FOUND)
        include(FetchContent)
        set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
        set(SFML_BUILD_NETWORK OFF CACHE BOOL "" FORCE)
        set(SFML_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(SFML_BUILD_TEST_SUITE OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(
            SFML
            GIT_REPOSITORY https://github.com/SFML/SFML.git
            GIT_TAG 3.0.1
            GIT_SHALLOW ON
        )
        FetchContent_MakeAvailable(SFML)
    endif()

    add_library(fnan SHARED ${SOURCES})

    target_include_directories(fnan PRIVATE include)
    target_compile_definitions(fnan PRIVATE FNN_ANDROID=1)
    target_compile_options(fnan PRIVATE -Wall -Wextra -O2)
    target_link_options(fnan PRIVATE -Wl,-u,ANativeActivity_onCreate)

    target_link_libraries(fnan PRIVATE
        SFML::Main
        SFML::Graphics
        SFML::Audio
        SFML::Window
        SFML::System
        android
        log
        EGL
        GLESv1_CM
        OpenSLES
    )
else()
    list(APPEND SOURCES src/PlatformDesktop.cpp)

    find_package(SFML 3 COMPONENTS Graphics Audio Window System REQUIRED)
    find_package(OpenGL REQUIRED)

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
        target_compile_options(FiveNightsAtNightmares PRIVATE -Wall -Wextra)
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
endif()
