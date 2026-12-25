#include "common/keyboard.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <mutex>
#include <string>

#include <imgui.h>
#ifndef _WIN32
#include "host.h"
#endif
#include <toml++/toml.hpp>

#include "app/app.h"
#include "common/exit_menu.h"
#include "common/key_prompts.h"
#include "common/keys.h"
#include "common/options.h"
#include "kernel/kernel.h"

namespace keyboard {

namespace {

constexpr uint64_t kShortestMs = 50;   // a tap between two of the game's samples still counts
constexpr uint64_t kEchoMs = 100;      // a key and the controller this close together are one press
constexpr uint64_t kCameraMs = 200;    // without a call to Look for this long, another camera is on
constexpr float kRadians = 0.0018f;    // a mouse count at 100%
constexpr uintptr_t kTimer = 0x4B4D;

std::mutex g_lock;  // the keys: the window's thread and the game's
struct Key {
    bool down = false;
    uint64_t since = 0;
    bool spent = false;  // pressed before a menu came or went: what it means there takes another press
    // Pressed while the controller is in use. Steam can send a mouse button or a key along with the controller's own (the
    // right trigger clicks in a Steam Deck's desktop layout), so it counts only once the controller has stayed still.
    bool doubted = false;
} g_keys[keys::kCount];
bool g_wait = false;  // what is held was pressed in the exit menu

constexpr const char* kUsedVariable = "GU_KEYBOARD";  // for the process a level's load starts

std::atomic<bool> g_active = false;  // used last
std::atomic<bool> g_no_pad = true;   // and none has been there
std::atomic<int> g_dx = 0, g_dy = 0;
std::atomic<uint64_t> g_camera = 0;
bool g_captured = false;  // window thread

bool Focused() { return GetForegroundWindow() == static_cast<HWND>(app::Window()); }

void Use(bool keyboard) {
    if (g_active.exchange(keyboard) != keyboard) _putenv_s(kUsedVariable, keyboard ? "1" : "");
}

// the game's pause shell (IRhapsodyPauseShell; 0x2B08B0 opens it, 0x2B0910 closes it), its questions included
bool InMenu() {
    constexpr uint32_t kPauseShell = 0x8F6F10, kOpen = 0x260;
    if (exit_menu::FrontEnd()) return true;
    uint32_t shell = kernel::G<uint32_t>(kPauseShell);
    return shell && kernel::G<uint8_t>(shell + kOpen) != 0;
}

void Press(int key, bool down) {
    if (key < 0) return;
    std::lock_guard lock(g_lock);
    Key& k = g_keys[key];
    if (down && !k.down) k.since = GetTickCount64(), k.spent = false, k.doubted = !Active();
    k.down = down;
    if (down && !k.doubted && !k.spent && !exit_menu::Up()) Use(true);
}

bool Held(int key) {
    const Key& k = g_keys[key];
    if (k.spent || k.doubted) return false;
    return k.down || (k.since && GetTickCount64() - k.since < kShortestMs);
}

bool Held(keys::Action action) {
    for (int key : keys::Bound(action))
        if (Held(key)) return true;
    return false;
}

void Release() {
    std::lock_guard lock(g_lock);
    for (Key& k : g_keys) k = {};
}

// the pointer is the game's while the mouse is in use, and the player's in the exit menu or another window
void Capture(HWND hwnd) {
    bool want = options::keyboard_mouse && Active() && Focused() && !exit_menu::Up() && !IsIconic(hwnd);
#ifdef _WIN32
    if (want) {
        RECT r;
        GetClientRect(hwnd, &r);
        MapWindowPoints(hwnd, nullptr, reinterpret_cast<POINT*>(&r), 2);
        ClipCursor(&r);
        SetCursor(nullptr);
    } else if (g_captured) {
        ClipCursor(nullptr);
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    }
#else
    if (want != g_captured) host::CaptureMouse(want);
#endif
    g_captured = want;
}

#ifdef _WIN32
void MouseMoved(WPARAM, LPARAM lp) {
    RAWINPUT raw;
    UINT size = sizeof raw;
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) == UINT(-1)) return;
    if (raw.header.dwType != RIM_TYPEMOUSE || (raw.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) return;
    g_dx += raw.data.mouse.lLastX;
    g_dy += raw.data.mouse.lLastY;
}
#else
void MouseMoved(WPARAM wp, LPARAM lp) {
    if (!g_captured) return;
    g_dx += int(intptr_t(wp));
    g_dy += int(lp);
}
#endif

int16_t Stick(float v) { return int16_t(std::clamp(v, -1.0f, 1.0f) * 32767.0f); }

}  // namespace

void Load(const void* table) { keys::Load(*static_cast<const toml::table*>(table)); }
void Save(void* table) { keys::Save(*static_cast<toml::table*>(table)); }

bool Active() { return options::keyboard_mouse && (g_active || g_no_pad); }

void Window(void* hwnd) {
    if (!options::keyboard_mouse) return;
    const char* used = std::getenv(kUsedVariable);
    g_active = used && *used;
    g_no_pad = input::KindOnPort(0) == input::PadKind::None;
    Prompts();  // drawn now rather than in the first frame that wants them
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
#ifdef _WIN32
    RAWINPUTDEVICE mouse{1, 2, 0, static_cast<HWND>(hwnd)};  // generic desktop, mouse
    RegisterRawInputDevices(&mouse, 1, sizeof mouse);
    SetTimer(static_cast<HWND>(hwnd), kTimer, 50, nullptr);
#else
    (void)hwnd;  // the host sends the mouse's movement and the timer by itself
#endif
}

bool Message(void* window, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result) {
    if (!options::keyboard_mouse) return false;
    HWND hwnd = static_cast<HWND>(window);
    switch (msg) {
        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYDOWN:  // Alt is a key like any other, but with F4
        case WM_SYSKEYUP:
            if (msg == WM_SYSKEYDOWN && wp == VK_F4) return false;
            Press(keys::FromWindows(int(wp)), msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN);
            if (msg == WM_KEYDOWN || msg == WM_KEYUP) return false;
            *result = 0;  // no menu for Alt
            return true;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP: Press(keys::kMouseLeft, msg == WM_LBUTTONDOWN); return false;
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP: Press(keys::kMouseRight, msg == WM_RBUTTONDOWN); return false;
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP: Press(keys::kMouseMiddle, msg == WM_MBUTTONDOWN); return false;
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
            Press(GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? keys::kMouse4 : keys::kMouse5, msg == WM_XBUTTONDOWN);
            return false;
        case WM_MOUSEWHEEL: {
            int key = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? keys::kWheelUp : keys::kWheelDown;
            Press(key, true);
            Press(key, false);
            return false;
        }
        case WM_INPUT: MouseMoved(wp, lp); return false;
        case WM_KILLFOCUS: Release(); return false;
        case WM_TIMER:
            if (wp != kTimer) return false;
            Capture(hwnd);
            *result = 0;
            return true;
#ifdef _WIN32
        case WM_SETCURSOR:
            if (LOWORD(lp) != HTCLIENT || !g_captured) return false;
            SetCursor(nullptr);
            *result = TRUE;
            return true;
#endif
    }
    return false;
}

void Pad(int port, input::Pad& pad) {
    if (port != 0 || !options::keyboard_mouse) return;
    // the one used last has the prompts and the camera
    bool tilted = std::max({std::abs(int(pad.lx)), std::abs(int(pad.ly)), std::abs(int(pad.rx)), std::abs(int(pad.ry))}) > 16000;
    auto pressed = [&](int least) { return std::any_of(std::begin(pad.analog), std::end(pad.analog), [&](uint8_t a) { return a > least; }); };
    static uint64_t moved = 0;  // when the controller last did anything
    uint64_t now = GetTickCount64();
    if (pad.buttons || tilted || pressed(10)) moved = now;
    if (pad.buttons || tilted || pressed(60)) Use(false);
    // a controller that goes away still stops the game; the next key takes over
    if (input::KindOnPort(0) != input::PadKind::None) g_no_pad = false;
    bool menu = InMenu();
    static bool lost = false;  // the game asks for the controller and Start
    if (!pad.connected && !Active()) lost = true;
    else if (!menu) lost = false;
    pad.connected |= Active();

    std::lock_guard lock(g_lock);
    for (Key& k : g_keys) {
        if (!k.doubted) continue;
        if (moved + kEchoMs >= k.since) k.doubted = false, k.spent = true;
        else if (now - k.since >= kEchoMs) {
            k.doubted = false, k.since = now;  // a short press still counts
            if (!exit_menu::Up()) Use(true);
        }
    }
    bool any = std::any_of(std::begin(g_keys), std::end(g_keys), [](const Key& k) { return k.down; });
    if (exit_menu::Up()) g_wait = true;
    else if (!any) g_wait = false;
    using namespace keys;
    static bool was_menu = menu;
    if (menu != was_menu) {  // these do one thing in a menu and another out of it
        was_menu = menu;
        for (int key : {kEnter, kBackspace, kMouseLeft, kMouseRight, kMouseMiddle, kMouse4, kMouse5, kX, kY}) g_keys[key].spent = true;
    }
    if (g_wait) return;

    auto analog = [&](int button, bool on) { if (on) pad.analog[button] = 255; };  // A B X Y black white triggers
    auto digital = [&](int button, bool on) { if (on) pad.buttons |= uint16_t(1 << button); };
    // in menus the mouse and Enter do what they do in any other; a mouse button keeps its place in the game out of there
    auto play = [&](Action action) {
        for (int key : Bound(action))
            if (Held(key) && !(menu && IsMouse(key))) return true;
        return false;
    };
    analog(0, play(kJump) || (menu && (Held(kEnter) || Held(kMouseLeft))));
    analog(1, play(kUse) || (menu && (Held(kBackspace) || Held(kMouseRight))));
    analog(2, play(kPunch) || (menu && Held(kX)));
    analog(3, play(kKick) || (menu && Held(kY)));
    analog(4, play(kIntuition));
    analog(5, play(kInventory));
    analog(6, play(kBlock));
    analog(7, play(kGraffiti));
    digital(0, Held(kOne));
    digital(1, Held(kThree));
    digital(2, Held(kTwo));
    digital(3, Held(kFour));
    // Enter pauses, but in the pause menu it selects and must not leave as well; the title screen wants Start
    for (int key : Bound(kPause)) digital(4, Held(key) && !(menu && (key == kEnter || IsMouse(key))));
    digital(4, menu && Held(kEnter) && (exit_menu::FrontEnd() || lost));
    digital(5, !menu && play(kBack));
    digital(6, play(kLeftStick));
    digital(7, play(kCamera));

    float x = float(Held(kRight)) - float(Held(kLeft)), y = float(Held(kForward)) - float(Held(kBackward));
    if (x && y) x *= 0.7072f, y *= 0.7072f;
    if (x || y) pad.lx = Stick(x), pad.ly = Stick(y);
    if (GetTickCount64() - g_camera > kCameraMs) {  // aiming and the like: a stick, from how fast the mouse goes
        constexpr float kFast = 25;                 // counts a sample for all the way
        float dx = float(g_dx.exchange(0)), dy = float(g_dy.exchange(0));
        if (Active() && !menu && (dx || dy)) pad.rx = Stick(dx / kFast), pad.ry = Stick(-dy / kFast);
    }
}

bool Look(float& yaw, float& pitch) {
    uint64_t now = GetTickCount64(), last = g_camera.exchange(now);
    int dx = g_dx.exchange(0), dy = g_dy.exchange(0);
    if (!Active() || exit_menu::Up()) return false;
    if (now - last > kCameraMs) dx = dy = 0;  // moved in a menu
    float scale = kRadians * float(options::mouse_sensitivity) / 100.0f;
    yaw = float(dx) * scale;
    pitch = float(-dy) * scale;  // the game looks up with more
    return true;
}

const std::filesystem::path& Prompts() {
    static const std::filesystem::path dir = key_prompts::Make();
    return dir;
}

}  // namespace keyboard
