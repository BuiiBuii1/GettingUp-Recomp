#include "common/discord.h"
#include "common/exit_menu.h"
#include "common/keyboard.h"
#include "common/options.h"

#include <algorithm>
#include <cstdio>
#include <string>

#include <imgui.h>

#include "app/app.h"
#include "core/input.h"
#include "kernel/disc.h"

namespace app {
Mode CachedOutput();  // settings.cpp
}

namespace options {

float FrameAspect() {
    constexpr float kConsole = 4.0f / 3.0f;
    constexpr float kWidest = 32.0f / 9.0f;
    app::Mode m = app::CachedOutput();
    if (!m.height) return kConsole;
    return std::clamp(float(m.width) / float(m.height), kConsole, kWidest);
}

}  // namespace options

namespace {

bool FrameColour(float m[9]) {
    if (options::brightness == 100) return false;
    float gain = float(std::clamp(options::brightness, 50u, 200u)) / 100.0f;
    std::fill(m, m + 9, 0.0f);
    m[0] = m[4] = m[8] = gain;
    return true;
}

void Ui(double fps) {
    exit_menu::Draw();
    if (!options::fps_counter) return;
    char text[32];
    std::snprintf(text, sizeof text, "%.0f FPS", fps);
    ImVec2 at(12, 10);
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    draw->AddText(ImVec2(at.x + 1, at.y + 1), IM_COL32(0, 0, 0, 200), text);
    draw->AddText(at, IM_COL32(255, 170, 40, 255), text);
}

const wchar_t* KeyPrompts() {
    static const std::wstring dir = keyboard::Prompts().wstring();
    return dir.c_str();
}

// the prompt pictures for player 1's controller, in prompts\ beside the exe
const wchar_t* PromptTextures() {
    switch (options::button_prompts) {
        case options::kPromptsXbox: return L"prompts/xbox";
        case options::kPromptsPs4: return L"prompts/ps4";
        case options::kPromptsPs5: return L"prompts/ps5";
        case options::kPromptsOriginal: return L"";
        case options::kPromptsKeyboard: return KeyPrompts();
    }
    if (keyboard::Active() && !keyboard::Prompts().empty()) return KeyPrompts();
    switch (input::KindOnPort(0)) {
        case input::PadKind::PlayStation4: return L"prompts/ps4";
        case input::PadKind::PlayStation5: return L"prompts/ps5";
        default: return L"prompts/xbox";
    }
}

void MountSongs() {
    if (options::custom_songs) kernel::MountOverlay(app::DataDir() / "custom");
}

void Pad(int port, input::Pad& pad) {
    exit_menu::Pad(port, pad);
    keyboard::Pad(port, pad);
}

void WindowMade(void* hwnd) {
    exit_menu::LoadFonts(hwnd);
    keyboard::Window(hwnd);
}

bool Message(void* hwnd, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result) {
    return exit_menu::Message(hwnd, msg, wp, lp, result) || keyboard::Message(hwnd, msg, wp, lp, result);
}

void Rumble(int, uint16_t& left, uint16_t& right) {
    if (!options::vibration || keyboard::Active()) left = right = 0;
}

}  // namespace

// what the runtime asks of the game; strings must be set, hooks may stay null
const app::GameInfo app::kGame = {
    .title = L"Marc Ecko's Getting Up",   // window and splash
    .short_title = L"Getting Up",         // message boxes
    .name = L"GettingUp",                 // window classes, crash dumps, handover event
    .log = "gettingup",                   // log file prefix
    .settings = "settings.toml",          // settings file beside the exe
    .splash = L"splash",                  // optional splash.png or splash.bmp beside the exe
    .missing = L"Put the game in the assets folder: its disc image (.iso), or default.xbe with its folders beside it.",
    .images = {{"default.xbe", "GettingUp"}},  // each recompiled xbe and its exe, for title launches
    .options = {{"widescreen", &options::widescreen, nullptr},
                {"hud_fix", &options::hud_fix, nullptr},
                {"movie_fix", &options::movie_fix, nullptr},
                {"skip_intros", &options::skip_intros, nullptr},
                {"fps_counter", &options::fps_counter, nullptr},
                {"vibration", &options::vibration, nullptr},
                {"custom_songs", &options::custom_songs, nullptr},
                {"discord", &options::discord, nullptr},
                {"button_prompts", nullptr, &options::button_prompts},
                {"keyboard_mouse", &options::keyboard_mouse, nullptr},
                {"mouse_sensitivity", nullptr, &options::mouse_sensitivity},
                {"fov", nullptr, &options::fov},
                {"camera_distance", nullptr, &options::camera_distance},
                {"brightness", nullptr, &options::brightness}},
    .load = keyboard::Load,               // reads more from the settings file's toml::table
    .save = keyboard::Save,               // writes more into it
    .init = MountSongs,                   // after the settings load, before the window and boot
    .loaded = discord::Start,             // image in memory, before its entry point runs
    .window = WindowMade,                 // the game window is up
    .message = Message,                   // window messages first; true takes one
    .ui = Ui,                             // ImGui drawing each frame
    .pad = Pad,                           // changes a polled pad
    .rumble = Rumble,                     // changes a rumble before it is set
    .frame_aspect = options::FrameAspect,
    .frame_colour = FrameColour,
    .extra_textures = PromptTextures,
    .hold = exit_menu::Up,
    .opened = exit_menu::Opened,
};
