#include "Game.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <exception>
#include <filesystem>
#include <fstream>

int main() {
#ifdef _WIN32
    char exePath[MAX_PATH] = {};
    if (GetModuleFileNameA(nullptr, exePath, MAX_PATH) > 0) {
        std::filesystem::path p(exePath);
        std::error_code ec;
        std::filesystem::current_path(p.parent_path(), ec);
    }
#endif

    try {
        fnn::Game game;
        game.run();
    } catch (const std::exception& ex) {
        std::ofstream err("crash_log.txt", std::ios::app);
        err << "Unhandled exception: " << ex.what() << "\n";
#ifdef _WIN32
        MessageBoxA(nullptr, ex.what(), "FIVE NIGHTS AT NIGHTMARES - Error", MB_ICONERROR | MB_OK);
#endif
        return 1;
    } catch (...) {
        std::ofstream err("crash_log.txt", std::ios::app);
        err << "Unknown fatal error.\n";
        return 1;
    }
    return 0;
}
