#include "Game.h"
#include "Platform.h"

#ifdef FNN_IOS
#include <SFML/Main.hpp>
#endif

#ifdef _WIN32
#include <windows.h>
#endif

#include <exception>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace {
#ifdef _WIN32
LONG WINAPI fnnUnhandledExceptionFilter(EXCEPTION_POINTERS* info) {
    std::ofstream err(fnn::getWritablePath("crash_log.txt"), std::ios::app);
    DWORD code = (info && info->ExceptionRecord) ? info->ExceptionRecord->ExceptionCode : 0;
    void* addr = (info && info->ExceptionRecord) ? info->ExceptionRecord->ExceptionAddress : nullptr;
    err << "SEH Fatal Exception: code=0x" << std::hex << code << " addr=" << addr << std::dec << "\n";
    err.flush();

    std::ostringstream msg;
    msg << "A fatal error occurred (0x" << std::hex << code << ").\nDetails saved to crash_log.txt";
    MessageBoxA(nullptr, msg.str().c_str(), "FIVE NIGHTS AT NIGHTMARES - Crash", MB_ICONERROR | MB_OK);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif
} // namespace

int main() {
    fnn::initPlatformPaths();
#ifdef _WIN32
    char exePath[MAX_PATH] = {};
    if (GetModuleFileNameA(nullptr, exePath, MAX_PATH) > 0) {
        std::filesystem::path p(exePath);
        std::error_code ec;
        std::filesystem::current_path(p.parent_path(), ec);
    }
    SetUnhandledExceptionFilter(fnnUnhandledExceptionFilter);
#endif

    {
        std::ofstream clr(fnn::getWritablePath("crash_log.txt"), std::ios::trunc);
        clr << "[BOOT] Starting FIVE NIGHTS AT NIGHTMARES\n";
    }

    try {
        fnn::Game game;
        game.run();
    } catch (const std::exception& ex) {
        std::ofstream err(fnn::getWritablePath("crash_log.txt"), std::ios::app);
        err << "Unhandled exception: " << ex.what() << "\n";
#ifdef _WIN32
        MessageBoxA(nullptr, ex.what(), "FIVE NIGHTS AT NIGHTMARES - Error", MB_ICONERROR | MB_OK);
#endif
        return 1;
    } catch (...) {
        std::ofstream err(fnn::getWritablePath("crash_log.txt"), std::ios::app);
        err << "Unknown fatal error.\n";
        return 1;
    }
    return 0;
}
