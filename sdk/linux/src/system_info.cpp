// the log's opening lines: what the game runs on and with which settings; and the parts of app.h Linux has no use for
#include <sys/utsname.h>
#include <gnu/libc-version.h>

#include <cstdlib>
#include <ctime>
#include <fstream>
#include <string>
#include <thread>

#include "app/app.h"
#include "core/log.h"
#include "image_symbols.h"

namespace app {

namespace {
// the text behind key in a file of "key separator value" lines
std::string Find(const char* file, const std::string& key, char separator) {
    std::ifstream f(file);
    for (std::string line; std::getline(f, line);) {
        size_t at = line.find(separator);
        if (at == std::string::npos || line.compare(0, key.size(), key)) continue;
        std::string v = line.substr(at + 1);
        v.erase(0, v.find_first_not_of(" \t\""));
        v.erase(v.find_last_not_of(" \t\"") + 1);
        return v;
    }
    return "unknown";
}
const char* Env(const char* name) {
    const char* v = std::getenv(name);
    return v ? v : "none";
}
}  // namespace

void LogSystem() {
    std::time_t now = std::time(nullptr);
    char date[32] = {};
    std::strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", std::localtime(&now));
    LOGR("%ls (%s), %s, native Linux build", kGame.title, IMAGE_XBE, date);
    LOGR("Path: %s", ExeDir().c_str());
    utsname u{};
    uname(&u);
    LOGR("OS: %s, kernel %s, glibc %s", Find("/etc/os-release", "PRETTY_NAME", '=').c_str(), u.release, gnu_get_libc_version());
    LOGR("Session: %s, %s", Env("XDG_SESSION_TYPE"), Env("XDG_CURRENT_DESKTOP"));
    LOGR("CPU: %s (%u threads)", Find("/proc/cpuinfo", "model name", ':').c_str(), std::thread::hardware_concurrency());
    LOGR("RAM: %.1f GB", std::atof(Find("/proc/meminfo", "MemTotal", ':').c_str()) / 1048576.0);
    Mode desk = Desktop();
    LOGR("Desktop: %ux%u", desk.width, desk.height);
    LogSettings();
}

// no boot splash: the game window opens at once
bool OpenSplash() { return false; }
void SplashFirstFrame() {}
void CloseSplash() {}

}  // namespace app
