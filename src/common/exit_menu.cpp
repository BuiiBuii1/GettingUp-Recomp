#include "common/exit_menu.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <mutex>

#include <imgui.h>

#include "app/app.h"
#include "common/keyboard.h"
#include "common/options.h"

namespace exit_menu {

namespace {

constexpr uint64_t kHoldMs = 700;    // Back, before the menu opens
constexpr uint64_t kHintMs = 6000;   // after Start, in a level
constexpr uint16_t kUp = 1, kDown = 2, kLeft = 4, kRight = 8, kStart = 16, kBack = 32;  // Pad::buttons
constexpr uint16_t kA = 0x100, kB = 0x200;                                               // with them in Held

constexpr ImU32 kOrange = IM_COL32(240, 130, 24, 255);
constexpr ImU32 kInk = IM_COL32(17, 17, 19, 255);
constexpr ImU32 kPaper = IM_COL32(245, 243, 238, 255);
constexpr ImU32 kGrey = IM_COL32(176, 174, 170, 255);

enum Choice { kStay, kExit };

std::atomic<bool> g_up = false, g_front_end = true;
std::atomic<uint64_t> g_start = 0, g_movie = 0;  // GetTickCount64 of the last ones

std::mutex g_lock;  // what follows: the game's, the window's and the renderer's thread
int g_choice = kStay;
bool g_leaving = false;
struct PadState {
    uint16_t held = 0;
    uint64_t back = 0;   // when Back went down
    bool drain = false;  // the menu's last press is not the game's
} g_pads[4];

ImFont* g_font = nullptr;

void Open() {
    g_choice = kStay;
    g_up = true;
}
void Close() {
    for (PadState& p : g_pads) {
        p.drain = true;
        p.back = 0;
    }
    g_up = false;
}
void Choose(int choice) {
    if (choice == kStay) {
        Close();
    } else if (!g_leaving) {
        g_leaving = true;
        PostMessageW(static_cast<HWND>(app::Window()), WM_CLOSE, 0, 0);
    }
}

uint16_t Held(const input::Pad& pad) {
    constexpr int kTilt = 18000;
    constexpr uint8_t kPressed = 60;
    uint16_t h = pad.buttons & 0x3F;
    if (pad.ly > kTilt) h |= kUp;
    if (pad.ly < -kTilt) h |= kDown;
    if (pad.lx < -kTilt) h |= kLeft;
    if (pad.lx > kTilt) h |= kRight;
    if (pad.analog[0] > kPressed) h |= kA;
    if (pad.analog[1] > kPressed) h |= kB;
    return h;
}

struct Names {
    const char *back, *select, *cancel;
};
bool OnPad() { return input::KindOnPort(0) != input::PadKind::None && !keyboard::Active(); }

Names ButtonNames() {
    static constexpr Names kXbox{"VIEW", "A", "B"}, kPs4{"SHARE", "Cross", "Circle"}, kPs5{"CREATE", "Cross", "Circle"},
        kOriginal{"BACK", "A", "B"};
    switch (options::button_prompts) {
        case options::kPromptsXbox: return kXbox;
        case options::kPromptsPs4: return kPs4;
        case options::kPromptsPs5: return kPs5;
        case options::kPromptsOriginal: return kOriginal;
    }
    switch (input::KindOnPort(0)) {
        case input::PadKind::PlayStation4: return kPs4;
        case input::PadKind::PlayStation5: return kPs5;
        default: return kXbox;
    }
}

ImVec2 Size(const char* text, float size) { return g_font->CalcTextSizeA(size, FLT_MAX, 0, text); }

// "Hold [VIEW] or Esc to exit", filling up while Back is held
void DrawHint(ImDrawList* d, ImVec2 screen, float scale, float filled) {
    bool pad = OnPad();
    const char* key = pad ? ButtonNames().back : "ESC";
    const char* before = pad ? "Hold" : "Press";
    const char* after = "to exit";
    float size = 17 * scale, gap = 7 * scale, inset = 7 * scale;
    float key_w = Size(key, size * 0.85f).x + inset * 2, before_w = Size(before, size).x, after_w = Size(after, size).x;
    float w = before_w + key_w + after_w + gap * 2 + inset * 2.4f, h = 32 * scale;
    ImVec2 at(screen.x - w - 24 * scale, 20 * scale), end(at.x + w, at.y + h);
    d->AddRectFilled(at, end, IM_COL32(12, 12, 14, 190), h / 2);
    if (filled > 0) {
        d->PushClipRect(at, ImVec2(at.x + w * filled, end.y), true);
        d->AddRectFilled(at, end, IM_COL32(240, 130, 24, 170), h / 2);
        d->PopClipRect();
    }
    float x = at.x + inset * 1.2f, y = at.y + (h - size) / 2;
    d->AddText(g_font, size, ImVec2(x, y), kPaper, before);
    x += before_w + gap;
    d->AddRectFilled(ImVec2(x, at.y + 6 * scale), ImVec2(x + key_w, end.y - 6 * scale), kPaper, 5 * scale);
    d->AddText(g_font, size * 0.85f, ImVec2(x + inset, at.y + (h - size * 0.85f) / 2), kInk, key);
    x += key_w + gap;
    d->AddText(g_font, size, ImVec2(x, y), kPaper, after);
}

void DrawMenu(ImDrawList* d, ImVec2 screen, float scale) {
    d->AddRectFilled(ImVec2(0, 0), screen, IM_COL32(0, 0, 0, 170));
    float w = 460 * scale, h = 262 * scale, edge = 28 * scale;
    ImVec2 at((screen.x - w) / 2, (screen.y - h) / 2), end(at.x + w, at.y + h);
    d->AddRectFilled(at, end, IM_COL32(26, 26, 29, 250), 10 * scale);
    d->AddRectFilled(at, ImVec2(end.x, at.y + 4 * scale), kOrange, 10 * scale, ImDrawFlags_RoundCornersTop);
    d->AddText(g_font, 27 * scale, ImVec2(at.x + edge, at.y + 24 * scale), kPaper, g_leaving ? "Closing the game..." : "Exit the game?");
    d->AddText(g_font, 17 * scale, ImVec2(at.x + edge, at.y + 60 * scale), kGrey, "Anything since your last save will be lost.");
    const ImGuiIO& io = ImGui::GetIO();
    static const char* const kNames[] = {"Keep playing", "Exit game"};
    for (int i = 0; i < 2; i++) {
        ImVec2 a(at.x + edge, at.y + (98 + i * 54) * scale), b(end.x - edge, a.y + 44 * scale);
        bool over = ImGui::IsMousePosValid() && io.MousePos.x >= a.x && io.MousePos.x < b.x && io.MousePos.y >= a.y && io.MousePos.y < b.y;
        if (over && (io.MouseDelta.x || io.MouseDelta.y)) g_choice = i;
        bool on = g_choice == i;
        d->AddRectFilled(a, b, on ? kOrange : IM_COL32(48, 48, 53, 255), 6 * scale);
        ImVec2 text = Size(kNames[i], 20 * scale);
        d->AddText(g_font, 20 * scale, ImVec2((a.x + b.x - text.x) / 2, (a.y + b.y - text.y) / 2), on ? kInk : kPaper, kNames[i]);
        if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) Choose(i);
    }
    bool pad = OnPad();
    std::string keys = pad ? std::string(ButtonNames().select) + "  Select      " + ButtonNames().cancel + "  Back" : "Enter  Select      Esc  Back";
    d->AddText(g_font, 15 * scale, ImVec2(at.x + edge, at.y + 220 * scale), kGrey, keys.c_str());
}

}  // namespace

bool Up() { return g_up; }
bool FrontEnd() { return g_front_end; }
void MovieFrame() { g_movie = GetTickCount64(); }

void Opened(const std::string& name) {
    std::string low = name;
    for (char& c : low) c = char(std::tolower(uint8_t(c)));
    // strings/m01_dialogue.str and its like come with a level, which runs in a process of its own
    size_t at = low.find("strings\\m");
    if (at != std::string::npos && low.find("_dialogue", at) != std::string::npos) g_front_end = false;
}

void LoadFonts(void*) {
#ifdef _WIN32
    static const wchar_t* const kFonts[] = {L"seguisb.ttf", L"segoeui.ttf", L"arialbd.ttf", L"arial.ttf", L"tahoma.ttf",
                                            L"Z:\\usr\\share\\fonts\\noto\\NotoSans-Bold.ttf",
                                            L"Z:\\usr\\share\\fonts\\truetype\\noto\\NotoSans-Bold.ttf",
                                            L"Z:\\usr\\share\\fonts\\truetype\\dejavu\\DejaVuSans-Bold.ttf",
                                            L"Z:\\usr\\share\\fonts\\TTF\\DejaVuSans-Bold.ttf",
                                            L"Z:\\usr\\share\\fonts\\dejavu-sans-fonts\\DejaVuSans-Bold.ttf"};
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    ImFont* plain = atlas->AddFontDefault();  // the frame rate counter's
    wchar_t windows[MAX_PATH];
    GetWindowsDirectoryW(windows, MAX_PATH);
    std::error_code ec;
    for (const wchar_t* file : kFonts) {
        std::filesystem::path path = std::filesystem::path(windows) / L"Fonts" / file;  // a whole path stays as it is
        if (!std::filesystem::is_regular_file(path, ec)) continue;
        g_font = atlas->AddFontFromFileTTF(path.string().c_str(), 40);
        if (g_font) break;
    }
#else
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    ImFont* plain = atlas->AddFontDefault();  // the frame rate counter's
    std::filesystem::path path = app::ExeDir() / "fonts" / "DejaVuSans-Bold.ttf";
    std::error_code ec;
    if (std::filesystem::is_regular_file(path, ec)) g_font = atlas->AddFontFromFileTTF(path.c_str(), 36);
#endif
    if (!g_font) g_font = plain;
}

bool Message(void*, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result) {
    if (msg != WM_KEYDOWN || (HIWORD(lp) & KF_REPEAT)) return false;
    std::lock_guard lock(g_lock);
    bool up = g_up;
    switch (wp) {
        case VK_ESCAPE:
            if (up) Close();
            else Open();
            break;
        case VK_UP:
        case VK_LEFT:
        case VK_DOWN:
        case VK_RIGHT:
        case VK_TAB:
            if (!up) return false;
            g_choice ^= 1;
            break;
        case VK_RETURN:
        case VK_SPACE:
            if (!up) return false;
            Choose(g_choice);
            break;
        default: return false;
    }
    *result = 0;
    return true;
}

void Pad(int port, input::Pad& pad) {
    if (port < 0 || port > 3) return;
    std::lock_guard lock(g_lock);
    PadState& s = g_pads[port];
    uint16_t held = Held(pad), pressed = held & ~s.held;
    s.held = held;
    uint64_t now = GetTickCount64();
    if (g_up) {
        if (pressed & (kUp | kDown | kLeft | kRight)) g_choice ^= 1;
        if (pressed & (kA | kStart)) Choose(g_choice);
        else if (pressed & (kB | kBack)) Close();
    } else {
        if (pressed & kStart) g_start = now;
        if (!(held & kBack)) s.back = 0;
        else if (pressed & kBack) s.back = now;
        else if (s.back && now - s.back >= kHoldMs) Open();
    }
    if (s.drain && !g_up && !(held & (kStart | kBack | kA | kB))) s.drain = false;
    if (g_up || s.drain) {
        bool connected = pad.connected;
        pad = {};
        pad.connected = connected;
    }
}

void Draw() {
    if (!g_font) return;
    // the game reads no pads while it stands still
    if (g_up)
        for (int port = 0; port < 4; port++) input::Poll(port);
    static bool was_up = false;
    if (g_up != was_up) {
        was_up = g_up;
        if (was_up)
            for (int port = 0; port < 4; port++) input::Rumble(port, 0, 0);
        ImGui::GetIO().MouseDrawCursor = false;
    }
    std::lock_guard lock(g_lock);
    ImVec2 screen = ImGui::GetIO().DisplaySize;
    float scale = std::max(screen.y / 720.0f, 0.6f);
    ImDrawList* d = ImGui::GetForegroundDrawList();
    if (g_up) {
        DrawMenu(d, screen, scale);
        return;
    }
    uint64_t now = GetTickCount64(), back = 0;
    for (const PadState& p : g_pads) back = std::max(back, p.back);
    float filled = back && now - back > 120 ? std::min(float(now - back) / float(kHoldMs), 1.0f) : 0.0f;
    bool movie = g_movie && now - g_movie < 500;
    bool shown = !movie && (g_front_end || (g_start && now - g_start < kHintMs));
    if (filled > 0 || shown) DrawHint(d, screen, scale, filled);
}

}  // namespace exit_menu
