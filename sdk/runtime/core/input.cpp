// controllers through SDL: Xbox, PlayStation and Switch pads read into the console controller's report
#include "core/input.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <SDL3/SDL.h>

#include "app/app.h"
#include "core/log.h"

namespace input {

namespace {

// A controller gets a port with its first button press, the lowest free one: what sits unused (a guitar adapter, the
// virtual pad of a streaming program) does not push the player to port 2. Until then the unused ones only count as
// plugged in, on the ports nobody has had yet. A port whose controller goes away waits for it, or for the next one that
// is plugged in or pressed, and stays connected with nothing held for kGraceMs: remapping programs swap their virtual
// pad while a game starts.
constexpr uint64_t kGraceMs = 6000;

struct Device {
    SDL_Gamepad* pad = nullptr;
    PadKind kind = PadKind::None;
    std::string key;  // the same after a replug and in the next process
};

struct Port {
    Device device;           // key and kind stay when the pad goes
    uint64_t lost = 0;       // SDL_GetTicks when it went, 0 for never
    bool Waiting() const { return !device.pad && lost; }
};

std::mutex g_lock;
bool g_sdl = false;
Port g_ports[4];
std::vector<Device> g_unused;
std::vector<std::string> g_known_unused;  // unused in the process before this one
std::atomic<PadKind> g_kinds[4] = {};

PadKind KindOf(SDL_Gamepad* pad) {
    switch (SDL_GetGamepadType(pad)) {
        case SDL_GAMEPAD_TYPE_XBOX360:
        case SDL_GAMEPAD_TYPE_XBOXONE: return PadKind::Xbox;
        case SDL_GAMEPAD_TYPE_PS3:
        case SDL_GAMEPAD_TYPE_PS4: return PadKind::PlayStation4;
        case SDL_GAMEPAD_TYPE_PS5: return PadKind::PlayStation5;
        default: return PadKind::Other;
    }
}

std::string KeyOf(SDL_Gamepad* pad) {
    if (const char* path = SDL_GetGamepadPath(pad)) return path;
    char guid[33];
    SDL_GUIDToString(SDL_GetGamepadGUIDForID(SDL_GetGamepadID(pad)), guid, sizeof guid);
    return guid;
}

void UpdateKinds() {
    size_t next = 0;
    for (int i = 0; i < 4; i++) {
        const Port& p = g_ports[i];
        if (p.device.pad || p.lost) g_kinds[i] = p.device.kind;
        else g_kinds[i] = next < g_unused.size() ? g_unused[next++].kind : PadKind::None;
    }
}

void Give(Port& port, Device device) {
    LOGI("input: controller %d is %s", int(&port - g_ports) + 1, SDL_GetGamepadName(device.pad));
    port.device = std::move(device);
    port.lost = 0;
}

Port* FirstWaiting() {
    Port* p = std::find_if(std::begin(g_ports), std::end(g_ports), [](const Port& q) { return q.Waiting(); });
    return p == std::end(g_ports) ? nullptr : p;
}

void AddPad(SDL_JoystickID id) {
    for (const Port& p : g_ports)
        if (p.device.pad && SDL_GetGamepadID(p.device.pad) == id) return;
    for (const Device& d : g_unused)
        if (SDL_GetGamepadID(d.pad) == id) return;
    Device device;
    device.pad = SDL_OpenGamepad(id);
    if (!device.pad) {
        LOGI("input: a controller failed to open: %s", SDL_GetError());
        return;
    }
    device.kind = KindOf(device.pad);
    device.key = KeyOf(device.pad);
    LOGI("input: plugged in: %s", SDL_GetGamepadName(device.pad));
    Port* port = std::find_if(std::begin(g_ports), std::end(g_ports),
                              [&](const Port& p) { return p.Waiting() && p.device.key == device.key; });
    if (port == std::end(g_ports)) {
        auto known = std::find(g_known_unused.begin(), g_known_unused.end(), device.key);
        port = known == g_known_unused.end() ? FirstWaiting() : nullptr;
        if (known != g_known_unused.end()) g_known_unused.erase(known);
    }
    if (port) Give(*port, std::move(device));
    else g_unused.push_back(std::move(device));
    UpdateKinds();
}

void RemovePad(SDL_JoystickID id) {
    for (Port& p : g_ports) {
        if (!p.device.pad || SDL_GetGamepadID(p.device.pad) != id) continue;
        SDL_CloseGamepad(p.device.pad);
        p.device.pad = nullptr;
        p.lost = std::max<uint64_t>(SDL_GetTicks(), 1);
        LOGI("input: controller %d unplugged", int(&p - g_ports) + 1);
    }
    std::erase_if(g_unused, [&](const Device& d) {
        if (SDL_GetGamepadID(d.pad) != id) return false;
        SDL_CloseGamepad(d.pad);
        // the only controller there was, before its first press: port 1 waits for it all the same
        if (Port& first = g_ports[0]; g_unused.size() == 1 && !first.device.pad && !first.lost) {
            first.device = {nullptr, d.kind, d.key};
            first.lost = std::max<uint64_t>(SDL_GetTicks(), 1);
        }
        return true;
    });
    UpdateKinds();
}

bool AnyButton(SDL_Gamepad* pad) {
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++)
        if (SDL_GetGamepadButton(pad, SDL_GamepadButton(b))) return true;
    return false;
}

void GivePressed() {
    for (size_t i = 0; i < g_unused.size();) {
        Port* port = AnyButton(g_unused[i].pad) ? FirstWaiting() : nullptr;
        if (!port && AnyButton(g_unused[i].pad)) {
            port = std::find_if(std::begin(g_ports), std::end(g_ports), [](const Port& p) { return !p.device.pad; });
            if (port == std::end(g_ports)) port = nullptr;
        }
        if (!port) {
            i++;
            continue;
        }
        Give(*port, std::move(g_unused[i]));
        g_unused.erase(g_unused.begin() + ptrdiff_t(i));
        UpdateKinds();
    }
}

bool Connected(int port) {
    const Port& p = g_ports[port];
    if (p.device.pad) return true;
    if (p.lost) return SDL_GetTicks() - p.lost < kGraceMs;
    size_t before = 0;  // ports ahead of this one that unused controllers count on
    for (int i = 0; i < port; i++) before += !g_ports[i].device.pad && !g_ports[i].lost;
    return before < g_unused.size();
}

// who has which port, for the process a relaunch starts: a line per port, then the unused ones
constexpr const char* kPortsVariable = "XBE_CONTROLLERS";

void Restore() {
    const char* text = std::getenv(kPortsVariable);
    if (!text) return;
    std::string all = text;
    for (size_t at = 0, line = 0; at < all.size(); line++) {
        size_t end = std::min(all.find('\n', at), all.size());
        std::string key = all.substr(at, end - at);
        at = end + 1;
        if (line >= 4) {
            g_known_unused.push_back(std::move(key));
        } else if (size_t space = key.find(' '); space != std::string::npos) {
            g_ports[line].device.kind = PadKind(std::atoi(key.c_str()));
            g_ports[line].device.key = key.substr(space + 1);
            g_ports[line].lost = std::max<uint64_t>(SDL_GetTicks(), 1);
        }
    }
    UpdateKinds();
}

// once a millisecond at most, however many ports and threads read
void UpdatePads() {
    static uint64_t last = 0;
    uint64_t now = SDL_GetTicks();
    if (!g_sdl || now == last) return;
    last = now;
    SDL_Event e;
#ifdef _WIN32
    SDL_PumpEvents();
    while (SDL_PeepEvents(&e, 1, SDL_GETEVENT, SDL_EVENT_FIRST, SDL_EVENT_LAST) == 1) {
#else
    SDL_UpdateGamepads();  // the window's events are the main thread's
    while (SDL_PeepEvents(&e, 1, SDL_GETEVENT, SDL_EVENT_GAMEPAD_ADDED, SDL_EVENT_GAMEPAD_REMOVED) == 1) {
#endif
        if (e.type == SDL_EVENT_GAMEPAD_ADDED) AddPad(e.gdevice.which);
        else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) RemovePad(e.gdevice.which);
    }
#ifndef _WIN32
    // the rest, sticks above all, would fill the queue in time and leave no room for the window's
    SDL_FlushEvents(SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_GAMEPAD_ADDED - 1);
    SDL_FlushEvents(SDL_EVENT_GAMEPAD_REMOVED + 1, SDL_EVENT_FINGER_DOWN - 1);
#endif
    GivePressed();
}

// a port's controller as it is now
Pad Read(int port) {
    Pad p;
    p.connected = Connected(port);
    if (SDL_Gamepad* pad = p.connected ? g_ports[port].device.pad : nullptr) {
        constexpr SDL_GamepadButton kButtons[] = {
            SDL_GAMEPAD_BUTTON_DPAD_UP,   SDL_GAMEPAD_BUTTON_DPAD_DOWN,  SDL_GAMEPAD_BUTTON_DPAD_LEFT,
            SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_START,     SDL_GAMEPAD_BUTTON_BACK,
            SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK};
        for (int i = 0; i < 8; i++) p.buttons |= uint16_t(SDL_GetGamepadButton(pad, kButtons[i]) << i);
        // A B X Y black white
        constexpr SDL_GamepadButton kAnalog[] = {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST,
                                                 SDL_GAMEPAD_BUTTON_WEST,  SDL_GAMEPAD_BUTTON_NORTH,
                                                 SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER};
        for (int i = 0; i < 6; i++) p.analog[i] = SDL_GetGamepadButton(pad, kAnalog[i]) ? 0xFF : 0;
        auto axis = [&](SDL_GamepadAxis a) { return int(SDL_GetGamepadAxis(pad, a)); };
        // 0 to 32767 into 0 to 255
        p.analog[6] = uint8_t(std::max(axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER), 0) >> 7);
        p.analog[7] = uint8_t(std::max(axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER), 0) >> 7);
        // SDL's sticks have y down
        // not plain negation: -32768 has no positive
        p.lx = int16_t(axis(SDL_GAMEPAD_AXIS_LEFTX));
        p.ly = int16_t(-1 - axis(SDL_GAMEPAD_AXIS_LEFTY));
        p.rx = int16_t(axis(SDL_GAMEPAD_AXIS_RIGHTX));
        p.ry = int16_t(-1 - axis(SDL_GAMEPAD_AXIS_RIGHTY));
    }
    return p;
}

// the face buttons held on any controller, as XInput's
uint16_t FaceButtons() {
    constexpr std::pair<SDL_GamepadButton, uint16_t> kFaceButtons[] = {
        {SDL_GAMEPAD_BUTTON_SOUTH, 0x1000}, {SDL_GAMEPAD_BUTTON_EAST, 0x2000},
        {SDL_GAMEPAD_BUTTON_WEST, 0x4000},  {SDL_GAMEPAD_BUTTON_NORTH, 0x8000}};
    uint16_t held = 0;
    auto add = [&](SDL_Gamepad* pad) {
        for (auto [button, mask] : kFaceButtons)
            if (pad && SDL_GetGamepadButton(pad, button)) held |= mask;
    };
    for (const Port& p : g_ports) add(p.device.pad);
    for (const Device& d : g_unused) add(d.pad);
    return held;
}

#ifndef _WIN32
// A read can take tens of milliseconds (SDL writes to a Steam Deck's controls every 200 reads, and waits), which a title
// that samples from a timer sees as everything let go. A thread of its own reads, and the title takes what it read last.
constexpr uint32_t kReadMs = 4;
std::mutex g_latest_lock;  // held for a copy only
Pad g_latest[4];
std::atomic<uint16_t> g_face = 0;
std::atomic<uint32_t> g_motors[4] = {};  // left and right, for the thread to set

void ReadAll() {
    static uint32_t set[4] = {};
    std::lock_guard lock(g_lock);
    UpdatePads();
    Pad now[4];
    for (int i = 0; i < 4; i++) now[i] = Read(i);
    g_face = FaceButtons();
    {
        std::lock_guard latest(g_latest_lock);
        std::copy(std::begin(now), std::end(now), g_latest);
    }
    for (int i = 0; i < 4; i++) {
        uint32_t motors = g_motors[i];
        if (motors == set[i] || !g_ports[i].device.pad) continue;
        set[i] = motors;
        SDL_RumbleGamepad(g_ports[i].device.pad, uint16_t(motors >> 16), uint16_t(motors), 0);
    }
}
#endif

}  // namespace

void Init() {
    if (g_sdl) return;  // started already for the game code window
    // WGI reads the triggers apart and HIDAPI takes PlayStation and Switch pads. Reads come from the guest's threads,
    // so SDL's own thread takes the device notices.
    SDL_SetHint(SDL_HINT_JOYSTICK_THREAD, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_WGI, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_RAWINPUT, "0");
    SDL_SetHint(SDL_HINT_XINPUT_ENABLED, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_DIRECTINPUT, "0");
#ifndef _WIN32
    SDL_SetHint(SDL_HINT_AUTO_UPDATE_JOYSTICKS, "0");  // not with the window's events, which would wait as well
#endif
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        LOGE("input: SDL failed to start, no controllers: %s", SDL_GetError());
        return;
    }
    int v = SDL_GetVersion();
    LOGI("input: SDL %d.%d.%d", SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v), SDL_VERSIONNUM_MICRO(v));
    {
        std::lock_guard lock(g_lock);
        g_sdl = true;
        Restore();
        int count = 0;
        if (SDL_JoystickID* ids = SDL_GetGamepads(&count)) {
            for (int i = 0; i < count; i++) AddPad(ids[i]);
            SDL_free(ids);
        }
    }
#ifndef _WIN32
    ReadAll();
    std::thread([] {
        for (;; SDL_Delay(kReadMs)) ReadAll();
    }).detach();
#endif
}

Pad Poll(int port) {
    Pad p;
    if (port >= 0 && port < 4) {
#ifdef _WIN32
        std::lock_guard lock(g_lock);
        UpdatePads();
        p = Read(port);
#else
        std::lock_guard lock(g_latest_lock);
        p = g_latest[port];
#endif
    }
    if (app::kGame.pad) app::kGame.pad(port, p);
    return p;
}

uint16_t HeldOnAnyController() {
#ifdef _WIN32
    std::lock_guard lock(g_lock);
    UpdatePads();
    return FaceButtons();
#else
    return g_face;
#endif
}

void KeepPortsForRelaunch() {
    std::lock_guard lock(g_lock);
    std::string text;
    for (const Port& p : g_ports) {
        if (p.device.pad || p.lost) text += std::to_string(uint32_t(p.device.kind)) + " " + p.device.key;
        text += "\n";
    }
    for (const Device& d : g_unused) text += d.key + "\n";
#ifdef _WIN32
    _putenv_s(kPortsVariable, text.c_str());
#else
    setenv(kPortsVariable, text.c_str(), 1);
#endif
}

PadKind KindOnPort(int port) { return port >= 0 && port < 4 ? g_kinds[port].load() : PadKind::None; }

// the motors run until set again
void Rumble(int port, uint16_t left, uint16_t right) {
    if (app::kGame.rumble) app::kGame.rumble(port, left, right);
    if (port < 0 || port >= 4) return;
#ifdef _WIN32
    std::lock_guard lock(g_lock);
    if (g_ports[port].device.pad) SDL_RumbleGamepad(g_ports[port].device.pad, left, right, 0);
#else
    g_motors[port] = uint32_t(left) << 16 | right;
#endif
}

}  // namespace input
