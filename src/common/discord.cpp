#include "common/discord.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#ifndef _WIN32
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

#include "app/app.h"
#include "common/options.h"
#include "core/log.h"
#include "kernel/kernel.h"

namespace discord {

namespace {

// the application on https://discord.com/developers whose name Discord shows; not a secret
constexpr char kApplication[] = "1584983880488722578";
// the application's icon; its address changes with the picture, and without one Discord draws a question mark
constexpr char kPicture[] = "https://cdn.discordapp.com/app-icons/1584983880488722578/ff0d29d649dcd37398643fabd7eca8ae.png?size=512";

struct Level {
    const char* map;
    const char* name;
};
// the names on the game's own loading screens, and the arenas of Beat Down
constexpr Level kLevels[] = {
    {"m00_civ_intro_1", "The Intro"},
    {"m01_hoo_tranes_hood_1", "Grandma Celia's"},
    {"m01_hoo_tranes_hood_1a", "Trane's Hood"},
    {"m01_hoo_tranes_hood_2", "The Pool Yard"},
    {"m01_hoo_tranes_hood_3", "Storefront Row"},
    {"m01_hoo_tranes_hood_4", "Abandoned Art School"},
    {"m02_hoo_subway_1a", "The Subway Tunnels"},
    {"m02_hoo_subway_1b", "The Lay-up"},
    {"m02_hoo_subway_2", "Subway Ride"},
    {"m02_hoo_subway_3", "DIP's Hideout"},
    {"m03_hoo_whos_got_beef_1", "Gabe's Hood"},
    {"m03_hoo_whos_got_beef_2", "Meat Packing Plant"},
    {"m03_hoo_whos_got_beef_3", "VaNR Chill Space"},
    {"m03_hoo_whos_got_beef_4", "Gabe's Hideout"},
    {"m04_hoo_subway_layup_0", "The Ghost Yard"},
    {"m04_hoo_subway_layup_1a", "Yard Entrance"},
    {"m04_hoo_subway_layup_1b", "Interior Ghost Yard"},
    {"m04_hoo_subway_layup_2", "Lights Out"},
    {"m05_hoo_battle_1", "New Radius Tunnel"},
    {"m05_hoo_battle_3", "Amusement Pier"},
    {"m06_ind_bulletproof_0", "Kids Think They're Bulletproof"},
    {"m06_ind_bulletproof_1", "New Radius Freeway"},
    {"m06_ind_bulletproof_2", "Tramnet Safecars Tower"},
    {"m06_ind_bulletproof_3", "Going for a Tram Ride"},
    {"m07_hoo_blind_justice_0", "Trane's Apartment"},
    {"m07_hoo_blind_justice_1", "Exterior CCK HQ"},
    {"m07_hoo_blind_justice_2", "Interior CCK HQ"},
    {"m07_hoo_blind_justice_3", "Hunt's Helipad"},
    {"m08_hoo_remember_alamo_0", "Smoke Out the Rats"},
    {"m08_hoo_remember_alamo_1", "SFC Hideout"},
    {"m08_hoo_remember_alamo_2", "School Rooftop"},
    {"m08_hoo_remember_alamo_3", "Smoke Out the Rats"},
    {"m09_civ_cat_and_mouse_1a", "Port Authority"},
    {"m09_civ_cat_and_mouse_1b", "Lumen Square Station"},
    {"m09_civ_cat_and_mouse_2", "Subway Platform"},
    {"m10_civ_bridge_1", "New Radius Bridge"},
    {"m10_civ_bridge_2", "Bridge Docking Station"},
    {"m11_civ_blimp_1", "NNR News Blimp"},
    {"m11_civ_blimp_2", "The Blimp Roof"},
    {"m12_subway_hideout", "Beat Down: Subway Hideout"},
    {"m12_vanr_streets", "Beat Down: Graffiti Streets"},
    {"m12_vanr_crib", "Beat Down: VaNR Crib"},
    {"m12_newradius_pier", "Beat Down: Parachute Drop"},
    {"m12_freeway_overpass", "Beat Down: Heaven Spot Highway"},
    {"m12_burning_school_rooftop", "Beat Down: Rooftop Ablaze"},
    {"m12_civ_cat_and_mouse_arena", "Beat Down: Chill Space"},
    {"m12_blimptop_fight", "Beat Down: Blimp's Eye View"},
};

const char* g_level = nullptr;  // null in the front end
bool g_story = false;           // rep is earned there
long long g_started = 0;        // Unix time, the same through the game's relaunches

// "... map:M01_HOO_Tranes_Hood_1 title:0 ...": a level runs in a process of its own, started with this
void ReadLevel() {
    std::ifstream f(app::DataDir() / "hdd" / "launch.bin", std::ios::binary);
    std::string page(std::istreambuf_iterator<char>(f), {});
    size_t at = page.find(" map:");
    if (at == std::string::npos) return;
    std::string map = page.substr(at + 5, 64);
    map.resize(std::strcspn(map.c_str(), " "));
    for (const Level& l : kLevels) {
        if (_stricmp(map.c_str(), l.map)) continue;
        g_level = l.name;
        g_story = std::strncmp(l.map, "m12", 3) != 0;
    }
}

bool Valid(uint32_t va, uint32_t size) { return va >= 0x10000 && va < 0x08000000 - size && !(va & 3); }

// "HP 80% \u00B7 Skills 45%", empty without a player: the character behind 0x7CFAE8 has each bar's value and size
std::string Bars() {
    constexpr uint32_t kPlayer = 0x7CFAE8, kCharacter = 0x0C, kHealth = 0x134, kSkills = 0xA80, kEnd = 0xA88;
    uint32_t holder = kernel::R32(kPlayer);
    uint32_t player = Valid(holder, 0x10) ? kernel::R32(holder + kCharacter) : 0;
    if (!Valid(player, kEnd)) return {};
    // in steps of 5, or a bar that fills slowly would be news to Discord each time
    auto percent = [&](uint32_t at) {
        float now, most;
        std::memcpy(&now, kernel::HostPtr(player + at), 4);
        std::memcpy(&most, kernel::HostPtr(player + at + 4), 4);
        if (!(most > 0 && most < 1e6f && now > -1e6f && now < 1e6f)) return -1;
        return std::clamp(int(std::ceil(now / most * 20)), 0, 20) * 5;
    };
    int health = percent(kHealth), skills = percent(kSkills);
    if (health < 0 || skills < 0) return {};
    return "HP " + std::to_string(health) + "% \\u00B7 Skills " + std::to_string(skills) + "%";
}

// the total the game shows (0x293670): 45 levels' scores in the session, whose address is behind the one at 0x8F4C8C
uint32_t Rep() {
    constexpr uint32_t kSession = 0x8F4C8C, kScores = 0x938, kStride = 0x20, kCount = 45;
    uint32_t p = kernel::R32(kSession);
    uint32_t session = Valid(p, 4) ? kernel::R32(p) : 0;
    if (!Valid(session, kScores + kStride * kCount)) return 0;
    uint32_t rep = 0;
    for (uint32_t i = 0; i < kCount; i++) rep += kernel::R16(session + kScores + i * kStride);
    return rep;
}

#ifdef _WIN32
class Pipe {
public:
    ~Pipe() { Close(); }
    bool Open() {
        for (int i = 0; i < 10; i++) {
            std::wstring name = L"\\\\.\\pipe\\discord-ipc-" + std::to_wstring(i);
            pipe_ = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            if (pipe_ != INVALID_HANDLE_VALUE) return true;
        }
        return false;
    }
    void Close() {
        if (pipe_ != INVALID_HANDLE_VALUE) CloseHandle(pipe_);
        pipe_ = INVALID_HANDLE_VALUE;
    }
    bool Send(uint32_t op, const std::string& text) {
        uint32_t head[2] = {op, uint32_t(text.size())};
        std::string all(reinterpret_cast<const char*>(head), sizeof head);
        all += text;
        DWORD done = 0;
        return WriteFile(pipe_, all.data(), DWORD(all.size()), &done, nullptr) && done == all.size();
    }
    // what Discord said, op -1 for nothing yet; false when it hung up.
    bool Receive(int& op, std::string& text) {
        op = -1;
        DWORD ready = 0;
        uint32_t head[2];
        if (!PeekNamedPipe(pipe_, nullptr, 0, nullptr, &ready, nullptr)) return false;
        if (!ready) return true;
        constexpr uint32_t kLongest = 1 << 16;
        if (!Read(head, sizeof head) || head[1] > kLongest) return false;
        text.resize(head[1]);
        op = int(head[0]);
        return Read(text.data(), head[1]);
    }

private:
    bool Read(void* out, uint32_t size) {
        for (DWORD at = 0, n = 0; at < size; at += n)
            if (!ReadFile(pipe_, static_cast<char*>(out) + at, size - at, &n, nullptr) || !n) return false;
        return true;
    }
    HANDLE pipe_ = INVALID_HANDLE_VALUE;
};
#else
class Pipe {
public:
    ~Pipe() { Close(); }
    bool Open() {
        const char* run = nullptr;
        for (const char* name : {"XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP"})
            if (!run) run = std::getenv(name);
        // Discord's own place, then those of its Flatpak and Snap packages
        for (const char* in : {"/", "/app/com.discordapp.Discord/", "/snap.discord/"}) {
            for (int i = 0; i < 10; i++) {
                sockaddr_un at{};
                at.sun_family = AF_UNIX;
                std::string path = std::string(run ? run : "/tmp") + in + "discord-ipc-" + std::to_string(i);
                if (path.size() >= sizeof at.sun_path) return false;
                std::memcpy(at.sun_path, path.c_str(), path.size());
                pipe_ = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
                if (pipe_ >= 0 && connect(pipe_, reinterpret_cast<sockaddr*>(&at), sizeof at) == 0) return true;
                Close();
            }
        }
        return false;
    }
    void Close() {
        if (pipe_ >= 0) close(pipe_);
        pipe_ = -1;
    }
    bool Send(uint32_t op, const std::string& text) {
        uint32_t head[2] = {op, uint32_t(text.size())};
        std::string all(reinterpret_cast<const char*>(head), sizeof head);
        all += text;
        return send(pipe_, all.data(), all.size(), MSG_NOSIGNAL) == ssize_t(all.size());
    }
    // what Discord said, op -1 for nothing yet; false when it hung up.
    bool Receive(int& op, std::string& text) {
        op = -1;
        pollfd ready{pipe_, POLLIN, 0};
        if (poll(&ready, 1, 0) <= 0) return true;
        uint32_t head[2];
        constexpr uint32_t kLongest = 1 << 16;
        if (!Read(head, sizeof head) || head[1] > kLongest) return false;
        text.resize(head[1]);
        op = int(head[0]);
        return Read(text.data(), head[1]);
    }

private:
    bool Read(void* out, uint32_t size) {
        return !size || recv(pipe_, out, size, MSG_WAITALL) == ssize_t(size);
    }
    int pipe_ = -1;
};
#endif

enum Op { kHandshake, kFrame, kHangUp, kPing, kPong };

std::string Activity() {
    std::string where = g_level ? g_level : "In the menus";
    // the session is gone for a moment while a level loads
    static uint32_t kept = 0, missing = 0;
    uint32_t rep = Rep();
    missing = rep ? 0 : missing + 1;
    if (rep || missing > 15) kept = rep;
    rep = kept;
    // the names above have nothing that JSON escapes
    std::string text = "{\"details\":\"" + where + "\",";
    std::string stats = g_level ? Bars() : "";
    if (rep || g_story) stats += (stats.empty() ? "Rep " : " \\u00B7 Rep ") + std::to_string(rep);
    if (!stats.empty()) text += "\"state\":\"" + stats + "\",";
    text += std::string("\"assets\":{\"large_image\":\"") + kPicture + "\",\"large_text\":\"Marc Ecko's Getting Up\"},";
    return text + "\"timestamps\":{\"start\":" + std::to_string(g_started) + "}}";
}

// until Discord hangs up
void Talk(Pipe& pipe) {
    constexpr int kEvery = 5;  // seconds; Discord takes five changes in twenty
    std::string shown, text;
    bool ready = false;
    if (!pipe.Send(kHandshake, std::string("{\"v\":1,\"client_id\":\"") + kApplication + "\"}")) return;
    for (int second = 0, last = -kEvery;; second++) {
        for (int op = 0; op != -1;) {
            if (!pipe.Receive(op, text) || op == kHangUp) {
                LOGI("discord: hung up: %s", op == kHangUp ? text.c_str() : "");
                return;
            }
            if (op == kPing && !pipe.Send(kPong, text)) return;
            if (op == kFrame && text.find("\"READY\"") != std::string::npos) ready = true;
            if (op == kFrame && text.find("\"evt\":\"ERROR\"") != std::string::npos) LOGW("discord: %s", text.c_str());
        }
        if (std::string now = Activity(); ready && now != shown && second - last >= kEvery) {
            std::string frame = "{\"cmd\":\"SET_ACTIVITY\",\"nonce\":\"" + std::to_string(second) + "\",\"args\":{\"pid\":" +
                                std::to_string(GetCurrentProcessId()) + ",\"activity\":" + now + "}}";
            if (!pipe.Send(kFrame, frame)) return;
            LOGI("discord: %s", now.c_str());
            shown = now;
            last = second;
        }
        Sleep(1000);
    }
}

}  // namespace

void Start() {
    if (!options::discord || !kApplication[0]) return;
    constexpr char kStarted[] = "GETTINGUP_STARTED";
    if (const char* started = std::getenv(kStarted)) g_started = std::atoll(started);
    if (g_started <= 0) {
        g_started = std::time(nullptr);
        _putenv_s(kStarted, std::to_string(g_started).c_str());
    }
    ReadLevel();
    std::thread([] {
        for (;;) {
            if (Pipe pipe; pipe.Open()) Talk(pipe);
            Sleep(15000);  // Discord may start later
        }
    }).detach();
}

}  // namespace discord
