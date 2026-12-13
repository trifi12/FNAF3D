#include "Game.h"
#include "Platform.h"

#include <SFML/Main.hpp>

#include <exception>
#include <fstream>

int main() {
    fnn::Platform::initialize();

    {
        std::ofstream clr(fnn::Platform::savePath("crash_log.txt"), std::ios::trunc);
        clr << "[BOOT] Starting FIVE NIGHTS AT NIGHTMARES (iOS v1.0)\n";
    }

    try {
        fnn::Game game;
        game.run();
    } catch (const std::exception& ex) {
        std::ofstream err(fnn::Platform::savePath("crash_log.txt"), std::ios::app);
        err << "Unhandled exception: " << ex.what() << "\n";
        return 1;
    } catch (...) {
        std::ofstream err(fnn::Platform::savePath("crash_log.txt"), std::ios::app);
        err << "Unknown fatal error.\n";
        return 1;
    }
    return 0;
}
