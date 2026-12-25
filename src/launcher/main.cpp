// Settings launcher: edits settings.toml beside the game and starts it. Keys it does not know stay in the file.
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <bcrypt.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <wincodec.h>
#include <wrl/client.h>
#else
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <windows.h>

#include <mutex>

#include "host.h"
#include "kernel/crypto.h"
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <SDL3/SDL.h>
#include <imgui.h>
#ifdef _WIN32
#include <backends/imgui_impl_dx11.h>
#include <backends/imgui_impl_win32.h>
#endif
#include <toml++/toml.hpp>

#include "kernel/disc.h"
#include "common/keys.h"
#include "songs.h"

#ifdef _WIN32
IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);
#endif

namespace {

namespace fs = std::filesystem;

#ifdef _WIN32
constexpr bool kWindows = true;
constexpr wchar_t kGameExe[] = L"GettingUp.exe";
constexpr wchar_t kTitle[] = L"Getting Up - Launcher";
#else
constexpr bool kWindows = false;
constexpr char kGameExe[] = "GettingUp";
constexpr char kTitle[] = "Getting Up - Launcher";
#endif
constexpr int kWidth = 1080, kHeight = 700;

constexpr ImU32 kOrange = IM_COL32(240, 130, 24, 255);
constexpr ImU32 kInk = IM_COL32(17, 17, 19, 255);

struct Choice {
    const char* label;
    int value;
};

// the Windows version on Linux: Vulkan runs there as it is, Direct3D through a translation layer
bool OnWine() {
#ifndef _WIN32
    return true;
#else
    static const bool wine = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
    return wine;
#endif
}

// what each action's keys are, as settings.toml has them
using KeyTexts = std::array<std::string, keys::kActions>;
KeyTexts DefaultKeys() {
    KeyTexts texts;
    for (int i = 0; i < keys::kActions; i++) texts[i] = keys::kInfo[i].defaults;
    return texts;
}

// the defaults are the game's own, but for a full screen at the desktop's size
struct Settings {
    int display_mode = 1;  // kModes
    int width = 0, height = 0;
    int renderer = OnWine() ? 2 : 1;  // kRenderers
    int render_percent = 100;
    int anisotropic_filtering = 16;
    int fps_cap = 60;
    bool vsync = true;
    bool hdr_output = true;
    bool custom_textures = true;
    int brightness = 100;
    bool widescreen = true;
    bool hud_fix = true;
    bool movie_fix = true;
    int button_prompts = 0;  // kPromptNames
    int fov = 65;
    int camera_distance = 100;
    bool skip_intros = false;
    bool fps_counter = false;
    bool vibration = true;
    bool keyboard_mouse = true;
    int mouse_sensitivity = 100;  // percent
    KeyTexts keys = DefaultKeys();
    bool custom_songs = true;
    bool discord = true;
    int audio_output = 0;
    bool operator==(const Settings&) const = default;
};

const char* const kPromptNames[] = {"Automatic", "Xbox", "PlayStation 4", "PlayStation 5", "Original Xbox", "Keyboard and mouse"};
const char* const kModes[] = {"fullscreen", "borderless", "windowed"};
const char* const kRenderers[] = {"d3d11", "d3d12", "vulkan"};

Settings g_settings;
Settings g_saved;  // as the file has them
std::string g_status;
bool g_status_bad = false;
bool g_quit = false;
#ifdef _WIN32
HWND g_hwnd = nullptr;
#else
SDL_Window* g_window = nullptr;
SDL_Renderer* g_renderer = nullptr;
#endif
ImFont* g_body = nullptr;
ImFont* g_small = nullptr;
ImFont* g_title = nullptr;
float g_scale = 1;
std::vector<std::pair<int, int>> g_modes;
int g_refresh = 0;  // Hz
std::pair<int, int> g_desktop;

fs::path Dir() {
#ifdef _WIN32
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    return fs::path(p).parent_path();
#else
    std::error_code ec;
    static const fs::path dir = fs::read_symlink("/proc/self/exe", ec).parent_path();
    return dir;
#endif
}
// everything written: beside this program, or where the launcher that started it says, as the game does
fs::path Data() {
#ifdef _WIN32
    const wchar_t* given = _wgetenv(L"RECOMPLAUNCHER_DATA");
#else
    const char* given = std::getenv("RECOMPLAUNCHER_DATA");
#endif
    return given && *given ? fs::path(given) : Dir();
}
fs::path SettingsFile() { return Data() / "settings.toml"; }

toml::table ReadFile() {
    std::ifstream f(SettingsFile());
    if (!f) return {};
    return toml::parse(f);  // throws on a broken file
}

template <size_t N>
int IndexOf(const char* const (&names)[N], const std::string& name, int fallback) {
    for (size_t i = 0; i < N; i++)
        if (name == names[i]) return int(i);
    return fallback;
}

void Load() {
    Settings s;
    try {
        toml::table t = ReadFile();
        s.display_mode = IndexOf(kModes, t["display_mode"].value_or(std::string()), s.display_mode);
        s.renderer = IndexOf(kRenderers, t["renderer"].value_or(std::string()), s.renderer);
        auto number = [&](const char* key, int& v, int lo, int hi) { v = std::clamp(t[key].value_or(v), lo, hi); };
        auto flag = [&](const char* key, bool& v) { v = t[key].value_or(v); };
        number("width", s.width, 0, 16384);
        number("height", s.height, 0, 16384);
        number("render_percent", s.render_percent, 50, 400);
        number("anisotropic_filtering", s.anisotropic_filtering, 0, 16);
        number("fps_cap", s.fps_cap, 0, 1000);
        number("brightness", s.brightness, 50, 200);
        number("fov", s.fov, 50, 110);
        number("camera_distance", s.camera_distance, 50, 250);
        number("audio_output", s.audio_output, 0, 3);
        number("button_prompts", s.button_prompts, 0, 5);
        number("mouse_sensitivity", s.mouse_sensitivity, 10, 500);
        flag("hud_fix", s.hud_fix);
        flag("vsync", s.vsync);
        flag("hdr_output", s.hdr_output);
        flag("custom_textures", s.custom_textures);
        flag("widescreen", s.widescreen);
        flag("movie_fix", s.movie_fix);
        flag("skip_intros", s.skip_intros);
        flag("fps_counter", s.fps_counter);
        flag("vibration", s.vibration);
        flag("keyboard_mouse", s.keyboard_mouse);
        keys::Load(t);
        for (int i = 0; i < keys::kActions; i++) s.keys[i] = keys::Text(keys::Action(i));
        flag("custom_songs", s.custom_songs);
        flag("discord", s.discord);
        if (!kWindows) s.renderer = 2;
    } catch (const toml::parse_error&) {
        g_status = "settings.toml could not be read. Saving will replace it (the old one is kept as settings.toml.bad).";
        g_status_bad = true;
    }
    g_settings = g_saved = s;
}

bool Save() {
    const Settings& s = g_settings;
    toml::table t;
    std::error_code ec;
    try {
        t = ReadFile();
    } catch (const toml::parse_error&) {
        fs::copy_file(SettingsFile(), Data() / "settings.toml.bad", fs::copy_options::overwrite_existing, ec);
    }
    t.insert_or_assign("display_mode", kModes[s.display_mode]);
    t.insert_or_assign("renderer", kRenderers[s.renderer]);
    t.insert_or_assign("width", s.width);
    t.insert_or_assign("height", s.height);
    t.insert_or_assign("render_percent", s.render_percent);
    t.insert_or_assign("anisotropic_filtering", s.anisotropic_filtering);
    t.insert_or_assign("fps_cap", s.fps_cap);
    t.insert_or_assign("vsync", s.vsync);
    t.insert_or_assign("hdr_output", s.hdr_output);
    t.insert_or_assign("custom_textures", s.custom_textures);
    t.insert_or_assign("brightness", s.brightness);
    t.insert_or_assign("widescreen", s.widescreen);
    t.insert_or_assign("movie_fix", s.movie_fix);
    t.insert_or_assign("hud_fix", s.hud_fix);
    t.insert_or_assign("button_prompts", s.button_prompts);
    t.insert_or_assign("fov", s.fov);
    t.insert_or_assign("camera_distance", s.camera_distance);
    t.insert_or_assign("skip_intros", s.skip_intros);
    t.insert_or_assign("fps_counter", s.fps_counter);
    t.insert_or_assign("vibration", s.vibration);
    t.insert_or_assign("keyboard_mouse", s.keyboard_mouse);
    t.insert_or_assign("mouse_sensitivity", s.mouse_sensitivity);
    for (int i = 0; i < keys::kActions; i++) t.insert_or_assign(keys::kInfo[i].key, s.keys[i]);
    t.insert_or_assign("custom_songs", s.custom_songs);
    t.insert_or_assign("discord", s.discord);
    t.insert_or_assign("audio_output", s.audio_output);
    // written beside the real file and renamed over it, so a failure keeps the old settings
    fs::path tmp = SettingsFile();
    tmp += ".tmp";
    {
        std::ofstream f(tmp);
        f << t << "\n";
        if (!f.flush()) {
            g_status = "The settings could not be saved: this folder is not writable.";
            g_status_bad = true;
            return false;
        }
    }
    if (!MoveFileExW(tmp.c_str(), SettingsFile().c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        g_status = "The settings could not be saved.";
        g_status_bad = true;
        return false;
    }
    g_saved = s;
    g_status = "Settings saved.";
    g_status_bad = false;
    return true;
}

#ifdef _WIN32
bool GameRunning() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e{sizeof(e)};
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &e); ok && !found; ok = Process32NextW(snap, &e))
        found = !_wcsicmp(e.szExeFile, kGameExe);
    CloseHandle(snap);
    return found;
}

// Wine's own C++ library takes the place of the one beside the game, and its locks do not fit the game's: it hangs before
// the first frame. This makes Wine use the game's.
void UseOwnRuntime() {
    if (!OnWine()) return;
    for (const wchar_t* dll : {L"msvcp140", L"vcruntime140", L"vcruntime140_1"}) {
        const wchar_t order[] = L"native,builtin";
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Wine\\AppDefaults\\GettingUp.exe\\DllOverrides", dll, REG_SZ, order, sizeof order);
    }
}
#else
bool GameRunning() {
    std::error_code ec, skip;
    fs::path game = Dir() / kGameExe;
    for (auto& p : fs::directory_iterator("/proc", ec))
        if (std::isdigit(uint8_t(p.path().filename().string()[0])) && fs::read_symlink(p.path() / "exe", skip) == game) return true;
    return false;
}
#endif

bool CanPlay();

void Play() {
    if (!CanPlay()) return;
    if (GameRunning()) {
        g_status = Save() ? "The game is already running. Your changes apply the next time it starts." : g_status;
        return;
    }
    if (!Save()) return;
#ifdef _WIN32
    UseOwnRuntime();
    fs::path exe = Dir() / kGameExe;
    std::wstring line = L"\"" + exe.wstring() + L"\"";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, Dir().c_str(), &si, &pi)) {
        g_status = "GettingUp.exe could not be started. It must be in the same folder as this launcher.";
        g_status_bad = true;
        return;
    }
    AllowSetForegroundWindow(pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
#else
    std::string exe = (Dir() / kGameExe).string();
    pid_t game = access(exe.c_str(), X_OK) == 0 ? fork() : -1;
    if (game == 0) {
        setsid();  // it lives on without this one
        syscall(SYS_close_range, 3u, ~0u, 0u);
        if (chdir(Dir().c_str()) == 0) execl(exe.c_str(), exe.c_str(), nullptr);
        _exit(127);
    }
    if (game < 0) {
        g_status = "GettingUp could not be started. It must be in the same folder as this launcher.";
        g_status_bad = true;
        return;
    }
#endif
    g_quit = true;
}

#ifdef _WIN32
void ListModes() {
    std::set<std::pair<int, int>> modes;
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    for (DWORD i = 0; EnumDisplaySettingsW(nullptr, i, &dm); i++)
        if (dm.dmPelsHeight >= 480 && dm.dmPelsWidth >= dm.dmPelsHeight) modes.insert({int(dm.dmPelsWidth), int(dm.dmPelsHeight)});
    g_modes.assign(modes.rbegin(), modes.rend());
    if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm)) {
        g_refresh = int(dm.dmDisplayFrequency);
        g_desktop = {int(dm.dmPelsWidth), int(dm.dmPelsHeight)};
    }
}
#else
void ListModes() {
    std::set<std::pair<int, int>> modes;
    SDL_DisplayID display = SDL_GetDisplayForWindow(g_window);
    auto size = [](const SDL_DisplayMode& m) {
        return std::pair<int, int>(int(std::lround(float(m.w) * m.pixel_density)), int(std::lround(float(m.h) * m.pixel_density)));
    };
    int n = 0;
    if (SDL_DisplayMode** list = SDL_GetFullscreenDisplayModes(display, &n)) {
        for (int i = 0; i < n; i++)
            if (auto s = size(*list[i]); s.second >= 480 && s.first >= s.second) modes.insert(s);
        SDL_free(list);
    }
    g_modes.assign(modes.rbegin(), modes.rend());
    if (const SDL_DisplayMode* m = SDL_GetDesktopDisplayMode(display)) {
        g_refresh = int(std::lround(m->refresh_rate));
        g_desktop = size(*m);
    }
}
#endif

// one row: the name and what it does on the left, the control on the right
void Row(const char* name, const char* help) {
    ImGui::TableNextRow(0, 50 * g_scale);
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(name);
    ImGui::PushFont(g_small);
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(160, 158, 154, 255));
    ImGui::TextWrapped("%s", help);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-1);
    ImGui::PushID(name);
}
void RowEnd() { ImGui::PopID(); }

void Toggle(const char* name, const char* help, bool& v) {
    Row(name, help);
    float h = 24 * g_scale, w = 46 * g_scale;
    ImVec2 at = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("##toggle", ImVec2(w, h))) v = !v;
    ImDrawList* d = ImGui::GetWindowDrawList();
    bool lit = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    ImU32 track = v ? kOrange : IM_COL32(70, 70, 74, 255);
    d->AddRectFilled(at, ImVec2(at.x + w, at.y + h), track, h / 2);
    if (lit) d->AddRect(at, ImVec2(at.x + w, at.y + h), IM_COL32(255, 255, 255, 170), h / 2, 0, 1.5f * g_scale);
    d->AddCircleFilled(ImVec2(v ? at.x + w - h / 2 : at.x + h / 2, at.y + h / 2), h / 2 - 3 * g_scale, IM_COL32_WHITE);
    ImGui::SameLine(0, 10 * g_scale);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(v ? "On" : "Off");
    RowEnd();
}

void Pick(const char* name, const char* help, int& v, const std::vector<Choice>& choices) {
    Row(name, help);
    char own[32];
    std::snprintf(own, sizeof own, "%d", v);
    const char* shown = own;
    for (const Choice& c : choices)
        if (c.value == v) shown = c.label;
    if (ImGui::BeginCombo("##pick", shown, ImGuiComboFlags_HeightLarge)) {
        for (const Choice& c : choices) {
            if (ImGui::Selectable(c.label, c.value == v)) v = c.value;
            if (c.value == v) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    RowEnd();
}

void Slide(const char* name, const char* help, int& v, int lo, int hi, const char* format) {
    Row(name, help);
    ImGui::SliderInt("##slide", &v, lo, hi, format, ImGuiSliderFlags_AlwaysClamp);
    RowEnd();
}

// Pictures

#ifdef _WIN32
ID3D11Device* g_device = nullptr;

struct Picture {
    ID3D11ShaderResourceView* view = nullptr;
};
#else
struct Picture {
    SDL_Texture* view = nullptr;
};
#endif
constexpr const char* kPromptGlyphs[] = {"south", "east", "west", "north", "lb", "rb", "lt", "rt"};
Picture g_prompts[3][std::size(kPromptGlyphs)];  // xbox, ps4, ps5

#ifdef _WIN32
Picture LoadPicture(IWICImagingFactory* wic, const fs::path& path) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapSource> rgba;
    UINT w = 0, h = 0;
    if (FAILED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppRGBA, frame.Get(), &rgba)) ||
        FAILED(rgba->GetSize(&w, &h)) || !w || !h || w > 4096 || h > 4096)
        return {};
    std::vector<uint8_t> px(size_t(w) * h * 4);
    if (FAILED(rgba->CopyPixels(nullptr, w * 4, UINT(px.size()), px.data()))) return {};
    D3D11_TEXTURE2D_DESC td{};
    td.Width = w;
    td.Height = h;
    td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init{px.data(), w * 4, 0};
    ComPtr<ID3D11Texture2D> tex;
    Picture p;
    if (SUCCEEDED(g_device->CreateTexture2D(&td, &init, &tex))) g_device->CreateShaderResourceView(tex.Get(), nullptr, &p.view);
    return p;
}
#else
Picture LoadPicture(const fs::path& path) {
    Picture p;
    if (SDL_Surface* s = SDL_LoadPNG(path.c_str())) {
        p.view = SDL_CreateTextureFromSurface(g_renderer, s);
        SDL_DestroySurface(s);
    }
    return p;
}
#endif

void LoadPrompts() {
#ifdef _WIN32
    Microsoft::WRL::ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) return;
    auto load = [&](const fs::path& path) { return LoadPicture(wic.Get(), path); };
#else
    auto load = LoadPicture;
#endif
    static const char* const kSets[] = {"xbox", "ps4", "ps5"};
    for (int set = 0; set < 3; set++) {
        std::error_code ec;
        for (auto& file : fs::directory_iterator(Dir() / "prompts" / kSets[set], ec)) {
            std::string name = file.path().filename().string();
            if (name.find("xboxtipbutton") == std::string::npos) continue;  // one size for all of them
            for (size_t i = 0; i < std::size(kPromptGlyphs); i++) {
                Picture& p = g_prompts[set][i];
                if (!p.view && name.rfind(std::string(kPromptGlyphs[i]) + "_", 0) == 0) p = load(file.path());
            }
        }
    }
}

// Controllers: SDL reads PlayStation pads as well, which the ImGui backend's XInput does not

SDL_Gamepad* g_pad = nullptr;

void StartPads() {
    // the game's own choices, so that both see the same controllers under the same names
    SDL_SetHint(SDL_HINT_JOYSTICK_THREAD, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");  // UpdatePads looks at the focus
    SDL_SetHint(SDL_HINT_JOYSTICK_WGI, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_RAWINPUT, "0");
    SDL_SetHint(SDL_HINT_XINPUT_ENABLED, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_DIRECTINPUT, "0");
    SDL_Init(SDL_INIT_GAMEPAD);
}

// 0 Xbox, 1 PlayStation 4, 2 PlayStation 5, as the game picks its prompts
int PadSet() {
    switch (g_pad ? SDL_GetGamepadType(g_pad) : SDL_GAMEPAD_TYPE_UNKNOWN) {
        case SDL_GAMEPAD_TYPE_PS3:
        case SDL_GAMEPAD_TYPE_PS4: return 1;
        case SDL_GAMEPAD_TYPE_PS5: return 2;
        default: return 0;
    }
}

int g_page = 0;
constexpr const char* kPages[] = {"Home", "Display", "Graphics", "Controls", "Game", "iPod", "Tools"};
constexpr int kIpodPage = 5;
bool g_play_asked = false;

void PadEvent(const SDL_Event& e) {
    if (e.type == SDL_EVENT_GAMEPAD_ADDED && !g_pad) g_pad = SDL_OpenGamepad(e.gdevice.which);
    if (e.type == SDL_EVENT_GAMEPAD_REMOVED && g_pad && SDL_GetGamepadID(g_pad) == e.gdevice.which) {
        SDL_CloseGamepad(g_pad);
        g_pad = nullptr;
        int n = 0;
        if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) {
            if (n) g_pad = SDL_OpenGamepad(ids[0]);
            SDL_free(ids);
        }
    }
}

void UpdatePads(bool focused) {
#ifdef _WIN32
    SDL_Event e;
    while (SDL_PollEvent(&e)) PadEvent(e);
#endif  // Linux: they come with the window's
    ImGuiIO& io = ImGui::GetIO();
    if (g_pad) io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    else io.BackendFlags &= ~ImGuiBackendFlags_HasGamepad;
    auto button = [&](SDL_GamepadButton b) { return focused && g_pad && SDL_GetGamepadButton(g_pad, b); };
    auto axis = [&](SDL_GamepadAxis a) { return focused && g_pad ? float(SDL_GetGamepadAxis(g_pad, a)) / 32767.0f : 0.0f; };
    constexpr float kTilt = 0.55f;
    float x = axis(SDL_GAMEPAD_AXIS_LEFTX), y = axis(SDL_GAMEPAD_AXIS_LEFTY);
    io.AddKeyEvent(ImGuiKey_GamepadFaceDown, button(SDL_GAMEPAD_BUTTON_SOUTH));
    io.AddKeyEvent(ImGuiKey_GamepadFaceRight, button(SDL_GAMEPAD_BUTTON_EAST));
    io.AddKeyEvent(ImGuiKey_GamepadDpadLeft, button(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || x < -kTilt);
    io.AddKeyEvent(ImGuiKey_GamepadDpadRight, button(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || x > kTilt);
    io.AddKeyEvent(ImGuiKey_GamepadDpadUp, button(SDL_GAMEPAD_BUTTON_DPAD_UP) || y < -kTilt);
    io.AddKeyEvent(ImGuiKey_GamepadDpadDown, button(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || y > kTilt);
    // shoulders turn the pages, start plays
    static bool held_left = false, held_right = false, held_start = false;
    bool left = button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER), right = button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    bool start = button(SDL_GAMEPAD_BUTTON_START);
    constexpr int kCount = int(std::size(kPages));
    if (left && !held_left) g_page = (g_page + kCount - 1) % kCount;
    if (right && !held_right) g_page = (g_page + 1) % kCount;
    if (start && !held_start) g_play_asked = true;
    held_left = left;
    held_right = right;
    held_start = start;
}

// Tools

void Open(const fs::path& path) {
    std::error_code ec;
    fs::create_directories(path, ec);
#ifdef _WIN32
    ShellExecuteW(g_hwnd, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
    if (SDL_OpenURL(path.c_str())) return;
    g_status = "The folder is " + path.string();
    g_status_bad = false;
#endif
}

void BackUpSaves() {
    std::error_code ec;
    fs::path saves = Data() / "hdd" / "E";
    g_status_bad = true;
    if (!fs::exists(saves, ec)) {
        g_status = "There are no saves to back up yet.";
        return;
    }
    SYSTEMTIME now;
    GetLocalTime(&now);
    char name[64];
    std::snprintf(name, sizeof name, "saves %04u-%02u-%02u %02u.%02u.%02u", now.wYear, now.wMonth, now.wDay, now.wHour,
                  now.wMinute, now.wSecond);
    fs::path to = Data() / "save backups" / name;
    fs::create_directories(to, ec);
    if (!ec) fs::copy(saves, to / "E", fs::copy_options::recursive, ec);
    if (ec) {
        g_status = "The saves could not be copied: " + ec.message();
        return;
    }
    g_status = std::string("Saves copied to save backups") + (kWindows ? "\\" : "/") + name;
    g_status_bad = false;
}

// Setup: the player's own game, a disc image or its extracted files, put into the assets folder

constexpr char kXbe[] = "default.xbe";
constexpr char kXbeSha1[] = "ed92a6577cdb880dbe29309c01f4b7e972f4f053";  // the release this port was made from

enum class Found { None, Other, Ready };  // Other: another release, the game itself asks before running it
Found g_found = Found::None;
bool g_look_again = false;

struct Install {
    std::thread thread;
    std::atomic<bool> running = false, cancel = false, done = false;
    std::atomic<uint64_t> copied = 0, total = 0;
    std::string error;  // for the thread's owner once done is set; empty when the game is in place
} g_install;
enum class Source { None, Iso, Folder, Song } g_pick = Source::None;  // a dialog to open between frames

bool IsIso(const fs::path& path) { return !_wcsicmp(path.extension().c_str(), L".iso"); }

// where the game looks: in the data folder, else the first assets folder beside it or above it
fs::path Assets() {
    std::error_code ec;
    if (Data() != Dir()) return Data() / "assets";
    fs::path dir = Dir();
    for (int i = 0; i < 6; i++) {
        if (fs::is_directory(dir / "assets", ec)) return dir / "assets";
        if (!dir.has_parent_path() || dir.parent_path() == dir) break;
        dir = dir.parent_path();
    }
    return Dir() / "assets";
}

Found Release(std::vector<uint8_t>& xbe) {
    uint8_t digest[20];
#ifdef _WIN32
    if (BCryptHash(BCRYPT_SHA1_ALG_HANDLE, nullptr, 0, xbe.data(), ULONG(xbe.size()), digest, sizeof digest)) return Found::Other;
#else
    alignas(8) uint8_t sha[128];
    crypto::ShaInit(sha);
    crypto::ShaUpdate(sha, xbe.data(), xbe.size());
    crypto::ShaFinal(sha, digest);
#endif
    std::string hex;
    for (uint8_t b : digest) {
        hex += "0123456789abcdef"[b >> 4];
        hex += "0123456789abcdef"[b & 15];
    }
    return hex == kXbeSha1 ? Found::Ready : Found::Other;
}

// error says why it is no game when None comes back
Found LookAtFolder(const fs::path& dir, std::string& error) {
    std::ifstream f(dir / kXbe, std::ios::binary);
    std::vector<uint8_t> xbe;
    if (f) xbe.assign(std::istreambuf_iterator<char>(f), {});
    if (xbe.empty()) {
        error = "That folder has no default.xbe. Choose the one with default.xbe and the game's folders in it.";
        return Found::None;
    }
    return Release(xbe);
}
Found LookAtIso(const fs::path& iso, std::string& error) {
    kernel::Disc disc;
    std::vector<uint8_t> xbe;
    std::string why;
    if (!disc.Open(iso, why) || !disc.Load(kXbe, xbe)) {
        error = "That file is not a disc image of an original Xbox game.";
        return Found::None;
    }
    return Release(xbe);
}

void LookForGame() {
    std::string error;
    fs::path assets = Assets();
    g_found = LookAtFolder(assets, error);
    std::error_code ec;
    for (auto& e : fs::directory_iterator(assets, ec)) {
        if (g_found == Found::Ready) break;
        if (IsIso(e.path()) && e.is_regular_file(ec)) g_found = std::max(g_found, LookAtIso(e.path(), error));
    }
    if (g_found != Found::None && !songs::Converting()) songs::Load(Data(), assets);
}

bool CanPlay() {
    if (g_install.running) return false;
    if (songs::Converting()) {
        g_status = "Your song is still being converted. Play when it is done.";
        g_status_bad = false;
        return false;
    }
    LookForGame();
    if (g_found != Found::None) return true;
    g_status = "Choose your copy of the game first.";
    g_status_bad = true;
    return false;
}

#ifdef _WIN32
struct CopyState {
    uint64_t before;  // bytes of the files already copied
};
DWORD CALLBACK CopyProgress(LARGE_INTEGER, LARGE_INTEGER done, LARGE_INTEGER, LARGE_INTEGER, DWORD, DWORD, HANDLE, HANDLE, void* p) {
    g_install.copied = static_cast<CopyState*>(p)->before + uint64_t(done.QuadPart);
    return g_install.cancel ? PROGRESS_CANCEL : PROGRESS_CONTINUE;
}
// under another name until it is whole
bool CopyWhole(const fs::path& from, const fs::path& to, uint64_t before) {
    fs::path part = to;
    part += ".part";
    CopyState state{before};
    std::error_code ec;
    if (CopyFileExW(from.c_str(), part.c_str(), CopyProgress, &state, nullptr, 0) &&
        MoveFileExW(part.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING))
        return true;
    DWORD error = GetLastError();
    fs::remove(part, ec);
    SetLastError(error);
    return false;
}
bool LinkWhole(const fs::path& from, const fs::path& to) { return CreateHardLinkW(to.c_str(), from.c_str(), nullptr); }
std::string CopyError() { return "Windows error " + std::to_string(GetLastError()); }
#else
// under another name until it is whole
bool CopyWhole(const fs::path& from, const fs::path& to, uint64_t before) {
    fs::path part = to;
    part += ".part";
    int in = open(from.c_str(), O_RDONLY | O_CLOEXEC), out = in < 0 ? -1 : open(part.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    bool ok = out >= 0;
    if (ok && ioctl(out, FICLONE, in) != 0) {  // a file system that shares the blocks is done at once
        static thread_local std::vector<char> block(4 << 20);
        for (ssize_t n; ok && (n = read(in, block.data(), block.size())) != 0;) {
            ok = n > 0 && !g_install.cancel;
            for (ssize_t at = 0; ok && at < n;) {
                ssize_t w = write(out, block.data() + at, size_t(n - at));
                ok = w > 0;
                at += std::max<ssize_t>(w, 0);
            }
            if (ok) g_install.copied = before += uint64_t(n);
        }
    }
    int error = errno;
    if (in >= 0) close(in);
    if (out >= 0 && close(out) != 0 && ok) {
        ok = false;
        error = errno;
    }
    if (ok && std::rename(part.c_str(), to.c_str()) == 0) return true;
    if (ok) error = errno;
    unlink(part.c_str());
    errno = error;
    return false;
}
bool LinkWhole(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    fs::create_hard_link(from, to, ec);
    return !ec;
}
std::string CopyError() { return std::strerror(errno); }
#endif

std::string RoomFor(uint64_t bytes, const fs::path& dir) {
    std::error_code ec;
    fs::space_info space = fs::space(dir, ec);
    if (ec || space.available > bytes + (512ull << 20)) return {};
    char t[160];
    std::snprintf(t, sizeof t, "There is not enough room on this drive: the game needs %.1f GB and %.1f GB is free.", double(bytes) / 1e9,
                  double(space.available) / 1e9);
    return t;
}

std::string CopyFailed() {
    if (g_install.cancel) return "Setup was cancelled.";
    return "The game could not be copied (" + CopyError() + ").";
}

std::string InstallIso(const fs::path& iso, const fs::path& assets) {
    fs::path to = assets / "game.iso";
    std::error_code ec;
    if (fs::exists(to, ec)) return "There is already a game.iso in the assets folder. Move it away first.";
    g_install.total = fs::file_size(iso, ec);
    // on the same drive a second name for the same file: at once, and no room taken
    if (LinkWhole(iso, to)) return {};
    if (std::string room = RoomFor(g_install.total, assets); !room.empty()) return room;
    return CopyWhole(iso, to, 0) ? std::string() : CopyFailed();
}

std::string InstallFolder(const fs::path& from, const fs::path& assets) {
    std::error_code ec;
    std::vector<fs::path> files;  // default.xbe last: without it a copy cut short is not taken for the game
    uint64_t total = 0;
    fs::recursive_directory_iterator it(from, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        total += it->file_size(ec);
        fs::path name = it->path().lexically_relative(from);
        if (_wcsicmp(name.c_str(), L"default.xbe")) files.push_back(name);
    }
    if (ec) return "The folder could not be read: " + ec.message();
    files.push_back(kXbe);
    g_install.total = total;
    if (std::string room = RoomFor(total, assets); !room.empty()) return room;
    std::vector<fs::path> made;
    uint64_t before = 0;
    for (const fs::path& name : files) {
        fs::path to = assets / name;
        fs::create_directories(to.parent_path(), ec);
        bool was = fs::exists(to, ec);
        if (g_install.cancel || !CopyWhole(from / name, to, before)) {
            std::string error = CopyFailed();
            for (const fs::path& f : made) fs::remove(f, ec);
            return error;
        }
        if (!was) made.push_back(to);
        before += fs::file_size(from / name, ec);
        g_install.copied = before;
    }
    return {};
}

std::string InstallFrom(fs::path from) {
    std::error_code ec;
    fs::path assets = Assets();
    bool folder = fs::is_directory(from, ec);
    if (!folder && !_wcsicmp(from.filename().c_str(), L"default.xbe")) {
        from = from.parent_path();
        folder = true;
    }
    std::string error;
    Found found = folder ? LookAtFolder(from, error) : LookAtIso(from, error);
    if (found == Found::None) return error;
    if (found == Found::Other)
        return "This is a different game, or another release of this one. The port needs the release it was made from.";
    fs::create_directories(assets, ec);
    if (ec) return "The assets folder could not be made: " + ec.message();
    fs::path real_from = fs::weakly_canonical(folder ? from : from.parent_path(), ec), real_to = fs::weakly_canonical(assets, ec);
    if (real_from == real_to) return {};
    for (fs::path up = real_to; folder && up.has_parent_path() && up != up.parent_path(); up = up.parent_path())
        if (up == real_from) return "The game's files and this launcher are in the same folder. Give the launcher a folder of its own.";
    return folder ? InstallFolder(from, assets) : InstallIso(from, assets);
}

void StartInstall(const fs::path& from) {
    if (g_install.running) return;
    if (g_install.thread.joinable()) g_install.thread.join();
    g_page = 0;
    g_status.clear();
    g_status_bad = false;
    g_install.cancel = g_install.done = false;
    g_install.copied = g_install.total = 0;
    g_install.running = true;
    g_install.thread = std::thread([from] {
        g_install.error = InstallFrom(from);
        g_install.done = true;
    });
}

// each frame
void UpdateInstall() {
    if (g_install.done) {
        g_install.thread.join();
        g_install.done = g_install.running = false;
        LookForGame();
        g_status = g_install.error;
        g_status_bad = !g_status.empty();
        if (!g_status_bad) Play();  // it builds the game's code first, once
    }
    if (g_look_again && !g_install.running) LookForGame();
    g_look_again = false;
}

int g_slot = 1;  // the song chosen on the iPod page

// the game holds the files it plays open
bool SongsFree() {
    if (!GameRunning()) return true;
    g_status = "Close the game first, then change its songs.";
    g_status_bad = true;
    return false;
}
void Told(const std::string& error, const std::string& good) {
    g_status = error.empty() ? good : error;
    g_status_bad = !error.empty();
}
void ReplaceSong(const fs::path& from) {
    if (songs::Converting() || !SongsFree()) return;
    g_status.clear();
    g_status_bad = false;
    songs::Replace(g_slot, from);
}

#ifdef _WIN32
void OpenPick() {
    using Microsoft::WRL::ComPtr;
    Source pick = g_pick;
    g_pick = Source::None;
    if (pick == Source::None) return;
    ComPtr<IFileOpenDialog> dialog;
    ComPtr<IShellItem> item;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return;
    if (pick == Source::Folder) {
        DWORD options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        dialog->SetTitle(L"Choose the folder with default.xbe in it");
    } else if (pick == Source::Song) {
        const COMDLG_FILTERSPEC types[] = {{L"Music", L"*.mp3;*.flac;*.wav;*.m4a;*.aac;*.wma"}, {L"All files", L"*.*"}};
        dialog->SetFileTypes(UINT(std::size(types)), types);
        dialog->SetTitle(L"Choose a song for the iPod");
    } else {
        const COMDLG_FILTERSPEC types[] = {{L"Xbox disc image", L"*.iso"}, {L"All files", L"*.*"}};
        dialog->SetFileTypes(UINT(std::size(types)), types);
        dialog->SetTitle(L"Choose your Getting Up disc image");
    }
    wchar_t* path = nullptr;
    if (FAILED(dialog->Show(g_hwnd)) || FAILED(dialog->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) return;
    if (pick == Source::Song) ReplaceSong(path);
    else StartInstall(path);
    CoTaskMemFree(path);
}

void MakeShortcut() {
    using Microsoft::WRL::ComPtr;
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> file;
    wchar_t exe[MAX_PATH];
    wchar_t* desktop = nullptr;
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    bool ok = SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &desktop)) &&
              SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) &&
              SUCCEEDED(link->SetPath(exe)) && SUCCEEDED(link->SetWorkingDirectory(Dir().c_str())) && SUCCEEDED(link.As(&file)) &&
              SUCCEEDED(file->Save((fs::path(desktop) / L"Getting Up.lnk").c_str(), TRUE));
    CoTaskMemFree(desktop);
    g_status = ok ? "\"Getting Up\" is on your desktop." : "The shortcut could not be made.";
    g_status_bad = !ok;
}
#else
// what the desktop's own dialog answered; it calls back when it likes, on a thread of its own
struct Picked {
    std::mutex lock;
    Source source = Source::None;
    std::string path;
    bool failed = false;
} g_picked;

void SDLCALL PickDone(void* source, const char* const* files, int) {
    std::lock_guard lock(g_picked.lock);
    g_picked.failed = !files;
    if (!files || !*files) return;
    g_picked.source = Source(reinterpret_cast<intptr_t>(source));
    g_picked.path = *files;
}

void OpenPick() {
    static const SDL_DialogFileFilter kIso[] = {{"Xbox disc image", "iso;ISO"}, {"All files", "*"}};
    static const SDL_DialogFileFilter kMusic[] = {{"Music for the game", "wma"}, {"All files", "*"}};
    Source pick = g_pick, got = Source::None;
    std::string path;
    {
        std::lock_guard lock(g_picked.lock);
        std::swap(got, g_picked.source);
        path = g_picked.path;
        if (g_picked.failed) {
            g_status = "This desktop has no window to choose files with. Drop the file or folder onto this window instead.";
            g_status_bad = true;
        }
        g_picked.failed = false;
    }
    if (got == Source::Song) ReplaceSong(path);
    else if (got != Source::None) StartInstall(path);
    g_pick = Source::None;
    void* source = reinterpret_cast<void*>(intptr_t(pick));
    if (pick == Source::Folder) SDL_ShowOpenFolderDialog(PickDone, source, g_window, nullptr, false);
    if (pick == Source::Song) SDL_ShowOpenFileDialog(PickDone, source, g_window, kMusic, 2, nullptr, false);
    if (pick == Source::Iso) SDL_ShowOpenFileDialog(PickDone, source, g_window, kIso, 2, nullptr, false);
}

// in the application menu and on the desktop, for the AppImage where this runs from one
void MakeShortcut() {
    const char *image = std::getenv("APPIMAGE"), *data = std::getenv("XDG_DATA_HOME"), *home = std::getenv("HOME");
    std::string exe = image && *image ? std::string(image) : (Dir() / "GettingUpLauncher").string(), quoted;
    for (char c : exe) {
        if (c == '"' || c == '`' || c == '$' || c == '\\') quoted += "\\\\";  // twice over: the value's and the command's
        quoted += c == '%' ? "%%" : std::string(1, c);
    }
    fs::path menu = data && *data ? fs::path(data) : fs::path(home ? home : "") / ".local/share";
    const char* desktop = SDL_GetUserFolder(SDL_FOLDER_DESKTOP);
    int made = 0;
    for (const fs::path& dir : {menu / "applications", fs::path(desktop ? desktop : "")}) {
        if (dir.empty()) continue;
        std::error_code ec;
        fs::create_directories(dir, ec);
        fs::path file = dir / "gettingup.desktop";
        std::ofstream f(file);
        f << "[Desktop Entry]\nType=Application\nName=Getting Up\nComment=Marc Ecko's Getting Up\nExec=\"" << quoted << "\"\nIcon="
          << (Dir() / "gettingup.png").string() << "\nCategories=Game;\nTerminal=false\nStartupWMClass=gettingup\n";
        if (!f.flush()) continue;
        fs::permissions(file, fs::perms::owner_exec, fs::perm_options::add, ec);
        made++;
    }
    g_status = made ? "\"Getting Up\" is in your application menu and on your desktop." : "The shortcut could not be made.";
    g_status_bad = !made;
}
#endif

// Pages

void Resolution();

bool BeginTable() {
    if (!ImGui::BeginTable("table", 2, ImGuiTableFlags_PadOuterX)) return false;
    ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, 0.6f);
    ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.4f);
    return true;
}
template <class F>
void Rows(F rows) {
    if (!BeginTable()) return;
    rows();
    ImGui::EndTable();
}

void Muted(const char* text) {
    ImGui::PushFont(g_small);
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(160, 158, 154, 255));
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

void Section(const char* text) {
    ImGui::Dummy(ImVec2(0, 6 * g_scale));
    ImGui::PushStyleColor(ImGuiCol_Text, kOrange);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
}

int FrameLimit(const Settings& s) { return s.fps_cap == 1 ? g_refresh : s.fps_cap; }

std::string DrawnSize(const Settings& s) {
    int h = (s.height ? s.height : g_desktop.second) * s.render_percent / 100;
    char t[48];
    std::snprintf(t, sizeof t, "%d x %d", h * 4 / 3, h);
    return t;
}

struct Preset {
    const char* name;
    const char* what;
    int percent, filtering, fps;
};
constexpr Preset kPresets[] = {
    {"Light", "60 fps at your screen's resolution. For laptops and older graphics cards.", 100, 4, 60},
    {"Recommended", "Your monitor's frame rate with smooth edges. For most gaming PCs.", 200, 16, 1},
    {"Maximum", "The smoothest edges there are. For powerful graphics cards.", 300, 16, 1},
};

void ShowPrompts(int set, float size) {
    for (size_t i = 0; i < std::size(kPromptGlyphs); i++) {
        if (i) ImGui::SameLine(0, 4 * g_scale);
        const Picture& p = g_prompts[set][i];
        if (p.view) ImGui::Image(ImTextureID(p.view), ImVec2(size, size));
        else ImGui::Dummy(ImVec2(size, size));
    }
}

int ShownSet() {
    if (g_settings.button_prompts == 0) return PadSet();
    return g_settings.button_prompts <= 3 ? g_settings.button_prompts - 1 : -1;
}

void Setup() {
    Section("Set up the game");
    if (g_install.running) {
        uint64_t total = g_install.total, copied = g_install.copied;
        ImGui::TextUnformatted(total ? "Copying the game..." : "Checking the game...");
        ImGui::Dummy(ImVec2(0, 4 * g_scale));
        char t[64];
        std::snprintf(t, sizeof t, "%.1f of %.1f GB", double(copied) / 1e9, double(total) / 1e9);
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, kOrange);
        ImGui::ProgressBar(total ? float(double(copied) / double(total)) : 0.0f, ImVec2(-1, 26 * g_scale), total ? t : "");
        ImGui::PopStyleColor();
        ImGui::Dummy(ImVec2(0, 6 * g_scale));
        ImGui::BeginDisabled(g_install.cancel);
        if (ImGui::Button("Cancel", ImVec2(140 * g_scale, 38 * g_scale))) g_install.cancel = true;
        ImGui::EndDisabled();
        return;
    }
    ImGui::TextWrapped("The game itself is not included. Choose your own copy of the original Xbox version and it is put in place for you.");
    ImGui::Dummy(ImVec2(0, 8 * g_scale));
    float gap = 12 * g_scale, wide = (ImGui::GetContentRegionAvail().x - gap) / 2;
    ImGui::PushStyleColor(ImGuiCol_Button, kOrange);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(255, 156, 60, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(214, 110, 12, 255));
    ImGui::PushStyleColor(ImGuiCol_Text, kInk);
    if (ImGui::Button("Choose a disc image (.iso)", ImVec2(wide, 64 * g_scale))) g_pick = Source::Iso;
    ImGui::PopStyleColor(4);
    ImGui::SameLine(0, gap);
    if (ImGui::Button("Choose a folder of extracted files", ImVec2(wide, 64 * g_scale))) g_pick = Source::Folder;
    ImGui::Dummy(ImVec2(0, 4 * g_scale));
    Muted("You can also drop the disc image or the folder onto this window.");
    Section("What happens next");
    ImGui::TextWrapped("1.  Your copy is checked, to be sure that it is the right game.");
    ImGui::TextWrapped("2.  It goes into the assets folder. A disc image on the same drive takes no extra room.");
    ImGui::TextWrapped("3.  The game is prepared for your PC. This happens once and can take a few minutes.");
}

void Home() {
    if (g_install.running || g_found == Found::None) {
        Setup();
        return;
    }
    Settings& s = g_settings;
    Section("Quick setup");
    float gap = 12 * g_scale, wide = (ImGui::GetContentRegionAvail().x - gap * 2) / 3, high = 104 * g_scale;
    for (const Preset& p : kPresets) {
        if (&p != kPresets) ImGui::SameLine(0, gap);
        bool on = s.render_percent == p.percent && s.anisotropic_filtering == p.filtering && s.fps_cap == p.fps;
        ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::PushID(p.name);
        if (ImGui::InvisibleButton("##preset", ImVec2(wide, high))) {
            s.render_percent = p.percent;
            s.anisotropic_filtering = p.filtering;
            s.fps_cap = p.fps;
        }
        bool lit = ImGui::IsItemHovered() || ImGui::IsItemFocused();
        ImGui::PopID();
        ImDrawList* d = ImGui::GetWindowDrawList();
        ImVec2 end(at.x + wide, at.y + high);
        d->AddRectFilled(at, end, on ? IM_COL32(70, 42, 14, 255) : lit ? IM_COL32(50, 50, 55, 255) : IM_COL32(36, 36, 40, 255), 7 * g_scale);
        d->AddRect(at, end, on ? kOrange : lit ? IM_COL32(150, 150, 156, 255) : IM_COL32(58, 58, 64, 255), 7 * g_scale, 0, (on ? 2 : 1) * g_scale);
        d->AddText(g_body, g_body->FontSize, ImVec2(at.x + 14 * g_scale, at.y + 12 * g_scale), IM_COL32(245, 243, 238, 255), p.name);
        d->AddText(g_small, g_small->FontSize, ImVec2(at.x + 14 * g_scale, at.y + 40 * g_scale), IM_COL32(176, 174, 170, 255), p.what,
                   nullptr, wide - 28 * g_scale);
    }
    Section("Your setup");
    Rows([&] {
        auto line = [](const char* name, const std::string& value) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(name);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(value.c_str());
        };
        static const char* const kModeNames[] = {"Fullscreen", "Borderless", "Windowed"};
        static const char* const kApiNames[] = {"Direct3D 11", "Direct3D 12", "Vulkan"};
        int w = s.width ? s.width : g_desktop.first, h = s.height ? s.height : g_desktop.second;
        line("Screen", std::string(kModeNames[s.display_mode]) + ", " + std::to_string(w) + " x " + std::to_string(h));
        line("Picture drawn at", DrawnSize(s));
        std::string fps = std::to_string(FrameLimit(s)) + " fps";
        if (s.vsync && g_refresh > 1 && FrameLimit(s) > g_refresh) fps += " (held to " + std::to_string(g_refresh) + " by VSync)";
        line("Frame rate limit", fps);
        line("Graphics API", kApiNames[s.renderer]);
        const char* name = g_pad ? SDL_GetGamepadName(g_pad) : nullptr;
        line("Controller", g_pad ? (name ? name : "Connected") : "None found");
    });
    if (s.render_percent >= 300 && s.renderer != 1 && !OnWine()) {
        ImGui::Dummy(ImVec2(0, 4 * g_scale));
        Muted("300% has been tested most with Direct3D 12. If the game freezes or closes by itself, try that first.");
    }
}

void Display() {
    Settings& s = g_settings;
    static char monitor[40];
    std::snprintf(monitor, sizeof monitor, g_refresh > 1 ? "Match monitor (%d Hz)" : "Match monitor", g_refresh);
    Rows([&] {
        Pick("Window mode", "Borderless fills the screen and switches to other windows quickly.", s.display_mode,
             {{"Fullscreen", 0}, {"Borderless", 1}, {"Windowed", 2}});
        Resolution();
        Toggle("True widescreen", "Shows more of the world at the sides instead of stretching the original 4:3 picture.",
               s.widescreen);
        Toggle("Unstretched HUD and text", "Keeps health bars, menus and messages in their real shape.", s.hud_fix);
        Pick("Frame rate limit", "The original runs at 60. Higher is smoother; go back to 60 if anything acts oddly.", s.fps_cap,
             {{monitor, 1}, {"30", 30}, {"60 (original)", 60}, {"90", 90}, {"120", 120}, {"144", 144}, {"165", 165}, {"240", 240}});
        Toggle("VSync", "Stops tearing. Also holds the frame rate to your monitor's.", s.vsync);
        if (kWindows) Toggle("HDR output", "Used only while HDR is on in Windows.", s.hdr_output);
        Slide("Brightness", "Raise it if the alleys and tunnels are too dark.", s.brightness, 50, 200, "%d%%");
    });
}

void Graphics() {
    Settings& s = g_settings;
    Rows([&] {
        std::string help = "Above 100% draws a larger picture and shrinks it, which smooths jagged edges. Now: " + DrawnSize(s) + ".";
        Pick("Render resolution", help.c_str(), s.render_percent,
             {{"50% (fastest)", 50}, {"75%", 75}, {"100%", 100}, {"150%", 150}, {"200% (smooth)", 200}, {"300% (smoothest)", 300}});
        Pick("Texture filtering", "Keeps walls and floors sharp when seen at an angle.", s.anisotropic_filtering,
             {{"Original", 0}, {"2x", 2}, {"4x", 4}, {"8x", 8}, {"16x (sharpest)", 16}});
        if (kWindows) Pick("Graphics API",
             OnWine() ? "Vulkan is the best choice on Linux." : "Direct3D 12 is the most tested. Try another one if the picture has problems.", s.renderer,
             {{"Direct3D 12", 1}, {"Direct3D 11", 0}, {"Vulkan", 2}});
        Toggle("Replacement textures", "Uses your own images from textures/replacement, when there are any.", s.custom_textures);
        Toggle("Movie shape fix", "Shows movies in their real proportions and crops their black bars.", s.movie_fix);
    });
}

int g_binding = -1;  // the action that waits for its new key

// the new key replaces what the action had, and leaves the one that had it
void BindKey(int key) {
    if (key < 0 || g_binding < 0) return;
    std::string name = keys::Name(key);
    for (std::string& text : g_settings.keys) {
        std::string rest;
        for (size_t at = 0; at < text.size();) {
            size_t end = std::min(text.find('|', at), text.size());
            if (std::string one = text.substr(at, end - at); one != name) rest += (rest.empty() ? "" : "|") + one;
            at = end + 1;
        }
        text = rest;
    }
    g_settings.keys[size_t(g_binding)] = name;
    g_binding = -1;
    g_status.clear();
    g_status_bad = false;
}

// while an action waits, keys and mouse buttons are for it and not for the page
bool TakeKey(UINT msg, WPARAM wp, LPARAM lp) {
    if (g_binding < 0) return false;
    switch (msg) {
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (HIWORD(lp) & KF_REPEAT) return true;
            if (wp == VK_ESCAPE) g_binding = -1;
            else BindKey(keys::FromWindows(int(wp)));
            return true;
        case WM_LBUTTONDOWN: BindKey(keys::kMouseLeft); return true;
        case WM_RBUTTONDOWN: BindKey(keys::kMouseRight); return true;
        case WM_MBUTTONDOWN: BindKey(keys::kMouseMiddle); return true;
        case WM_XBUTTONDOWN: BindKey(GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? keys::kMouse4 : keys::kMouse5); return true;
        case WM_MOUSEWHEEL: BindKey(GET_WHEEL_DELTA_WPARAM(wp) > 0 ? keys::kWheelUp : keys::kWheelDown); return true;
        case WM_KILLFOCUS: g_binding = -1; return false;
    }
    return false;
}

// "1|Up" as the player reads it
std::string Shown(const std::string& text) {
    std::string shown;
    for (size_t at = 0; at < text.size();) {
        size_t end = std::min(text.find('|', at), text.size());
        std::string one = text.substr(at, end - at);
        shown += (shown.empty() ? "" : "  or  ") + (one == "Return" ? "Enter" : one);
        at = end + 1;
    }
    return shown.empty() ? "Not set" : shown;
}

void Keyboard() {
    Settings& s = g_settings;
    Section("Keyboard and mouse");
    Rows([&] {
        Toggle("Keyboard and mouse", "Play without a controller, or switch between them at any time.", s.keyboard_mouse);
        ImGui::BeginDisabled(!s.keyboard_mouse);
        Slide("Mouse speed", "How far the camera turns when you move the mouse.", s.mouse_sensitivity, 10, 500, "%d%%");
        ImGui::EndDisabled();
    });
    if (!s.keyboard_mouse) {
        g_binding = -1;
        return;
    }
    Muted("Click a key to change it, then press the new key or mouse button. Esc cancels.");
    ImGui::Dummy(ImVec2(0, 4 * g_scale));
    if (BeginTable()) {
        for (int i = 0; i < keys::kActions; i++) {
            ImGui::TableNextRow(0, 38 * g_scale);
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(keys::kInfo[i].label);
            ImGui::TableNextColumn();
            bool waits = g_binding == i, none = s.keys[size_t(i)].empty();
            if (waits || none) ImGui::PushStyleColor(ImGuiCol_Text, kOrange);
            std::string label = (waits ? "Press a key..." : Shown(s.keys[size_t(i)])) + "##" + keys::kInfo[i].key;
            if (ImGui::Button(label.c_str(), ImVec2(-1, 32 * g_scale))) g_binding = i;
            if (waits || none) ImGui::PopStyleColor();
        }
        ImGui::EndTable();
    }
    ImGui::Dummy(ImVec2(0, 4 * g_scale));
    if (ImGui::Button("Default keys", ImVec2(170 * g_scale, 34 * g_scale))) s.keys = DefaultKeys();
    Muted("In menus, Enter and the left mouse button also select, and Backspace and the right one go back.");
}

void Controls() {
    Settings& s = g_settings;
    Section("Controller");
    const char* name = g_pad ? SDL_GetGamepadName(g_pad) : nullptr;
    ImGui::TextUnformatted(g_pad ? (name ? name : "Connected") : "No controller found");
    Muted(g_pad ? "Plug in or switch controllers at any time, the game follows." : "Plug one in, pair it in your Bluetooth settings, or play with the keyboard and mouse.");
    ImGui::Dummy(ImVec2(0, 6 * g_scale));
    Rows([&] {
        Pick("Button prompts", "Automatic follows what you play with. Choose a set yourself if Steam or DS4Windows makes a PlayStation pad look like an Xbox one.",
             s.button_prompts,
             {{kPromptNames[0], 0}, {kPromptNames[1], 1}, {kPromptNames[2], 2}, {kPromptNames[3], 3}, {kPromptNames[4], 4}, {kPromptNames[5], 5}});
        Toggle("Vibration", "Controller rumble.", s.vibration);
    });
    int set = ShownSet();
    ImGui::Dummy(ImVec2(0, 6 * g_scale));
    if (set >= 0) {
        ShowPrompts(set, 50 * g_scale);
        Muted("The old Black and White buttons are now the right and left shoulder buttons.");
    } else if (s.button_prompts == 5) {
        Muted("Shows your keys, as they are set below.");
    } else {
        Muted("Shows the 2001 Xbox buttons, with its Black and White buttons for the right and left shoulders.");
    }
    Section("Leaving the game");
    ImGui::TextWrapped("Hold %s for a moment, or press Esc on the keyboard. The game stops while you choose.",
                       set == 1 ? "Share" : set == 2 ? "Create" : set == 0 ? "View" : "Back");
    Keyboard();
}

void Game() {
    Settings& s = g_settings;
    Rows([&] {
        Slide("Field of view", "How wide the camera sees. The original is 65.", s.fov, 50, 110, "%d");
        Slide("Camera distance", "How far the camera stays behind Trane. The original is 100.", s.camera_distance, 50, 250, "%d");
        Toggle("Skip startup logos", "Goes straight past the legal notices and company logos.", s.skip_intros);
        Toggle("FPS counter", "Shows the frame rate in the top left corner.", s.fps_counter);
        Toggle("Discord status", "Shows your friends your level, health, skills and rep, while Discord is running.", s.discord);
        Pick("Speakers", "Automatic follows your sound device.", s.audio_output,
             {{"Automatic", 0}, {"Stereo / headphones", 1}, {"Surround 5.1", 2}, {"Mono", 3}});
    });
    ImGui::Dummy(ImVec2(0, 4 * g_scale));
    Muted("Volume, subtitles and camera inversion are in the game's own options menu.");
}

void SongList() {
    for (const songs::Song& s : songs::All()) {
        ImVec2 at = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, 44 * g_scale);
        ImGui::PushID(s.number);
        if (ImGui::InvisibleButton("##song", size)) g_slot = s.number;
        bool lit = ImGui::IsItemHovered() || ImGui::IsItemFocused();
        ImGui::PopID();
        ImDrawList* d = ImGui::GetWindowDrawList();
        ImVec2 end(at.x + size.x, at.y + size.y);
        bool on = s.number == g_slot;
        if (on) d->AddRectFilled(at, end, IM_COL32(70, 42, 14, 255), 5 * g_scale);
        else if (lit) d->AddRectFilled(at, end, IM_COL32(50, 50, 55, 255), 5 * g_scale);
        if (s.own) d->AddCircleFilled(ImVec2(at.x + 14 * g_scale, at.y + size.y / 2), 4 * g_scale, kOrange);
        float x = at.x + 28 * g_scale;
        d->PushClipRect(at, ImVec2(end.x - 8 * g_scale, end.y), true);
        d->AddText(ImVec2(x, at.y + 3 * g_scale), s.own ? IM_COL32(255, 190, 120, 255) : IM_COL32(238, 236, 231, 255), s.own_title.c_str());
        d->AddText(g_small, g_small->FontSize, ImVec2(x, at.y + 23 * g_scale), IM_COL32(160, 158, 154, 255),
                   s.own_artist.empty() ? "No artist" : s.own_artist.c_str());
        d->PopClipRect();
    }
}

void SongPanel(const songs::Song& s) {
    static char title[songs::kMaxText + 1], artist[songs::kMaxText + 1];
    static std::string shown;  // what the boxes were filled from
    ImVec2 wide(-1, 40 * g_scale);
    Section(s.own ? "Your song" : "Original song");
    if (songs::Converting()) {
        ImGui::TextUnformatted("Converting your song...");
        ImGui::Dummy(ImVec2(0, 4 * g_scale));
        char percent[16];
        std::snprintf(percent, sizeof percent, "%d%%", songs::Percent());
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, kOrange);
        ImGui::ProgressBar(float(songs::Percent()) / 100.0f, ImVec2(-1, 26 * g_scale), percent);
        ImGui::PopStyleColor();
        ImGui::Dummy(ImVec2(0, 6 * g_scale));
        if (ImGui::Button("Cancel", wide)) songs::Cancel();
        return;
    }
    if (s.own) {
        std::string now = std::to_string(s.number) + "\n" + s.own_title + "\n" + s.own_artist;
        if (shown != now) {
            std::snprintf(title, sizeof title, "%s", s.own_title.c_str());
            std::snprintf(artist, sizeof artist, "%s", s.own_artist.c_str());
            shown = now;
        }
        ImGui::PushID(s.number);
        bool done = false;
        Muted("Title");
        ImGui::SetNextItemWidth(-1);
        ImGui::InputText("##title", title, sizeof title);
        done |= ImGui::IsItemDeactivatedAfterEdit();
        Muted("Artist");
        ImGui::SetNextItemWidth(-1);
        ImGui::InputText("##artist", artist, sizeof artist);
        done |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::PopID();
        if (done) {
            if (SongsFree()) Told(songs::Rename(s.number, title, artist), "Song name saved.");
            shown.clear();  // the boxes show what was kept
        }
        Muted(("In place of: " + s.title + (s.artist.empty() ? "" : ", " + s.artist)).c_str());
        if (!s.from.empty()) Muted(("Made from: " + s.from).c_str());
    } else {
        ImGui::TextWrapped("%s", s.title.c_str());
        Muted(s.artist.c_str());
    }
    Muted(s.number <= songs::kUnlocked ? "On the iPod from the start." : "Locked until you find it in the game. The first five songs are always there.");
    ImGui::Dummy(ImVec2(0, 8 * g_scale));
    ImGui::PushStyleColor(ImGuiCol_Button, kOrange);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(255, 156, 60, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(214, 110, 12, 255));
    ImGui::PushStyleColor(ImGuiCol_Text, kInk);
    if (ImGui::Button(s.own ? "Choose another file" : "Replace with my song", wide) && SongsFree()) g_pick = Source::Song;
    ImGui::PopStyleColor(4);
    if (s.own) {
        ImGui::Dummy(ImVec2(0, 2 * g_scale));
        if (ImGui::Button("Restore original", wide) && SongsFree()) Told(songs::Restore(s.number), "\"" + s.title + "\" is back.");
    } else {
#ifdef _WIN32
        Muted("MP3, FLAC, WAV, M4A or WMA. You can also drop the file onto this window.");
#else
        Muted("Only songs that the launcher converted on a Windows PC work here (.wma).");
#endif
    }
}

void Ipod() {
    if (g_found == Found::None) {
        ImGui::TextWrapped("Set up the game on the Home page first.");
        return;
    }
    Settings& set = g_settings;
    int own = 0;
    for (const songs::Song& s : songs::All()) own += s.own;
    Rows([&] {
        Toggle("Use my songs", "Off plays the original music and keeps your songs for later.", set.custom_songs);
        std::string count = own ? std::to_string(own) + (own == 1 ? " song is" : " songs are") + " yours. The game's own files are never changed."
                                : "All songs are the originals. The game's own files are never changed.";
        Row("Back to default", count.c_str());
        ImGui::BeginDisabled(!own || songs::Converting());
        if (ImGui::Button("Restore all originals", ImVec2(-1, 34 * g_scale)) && SongsFree()) ImGui::OpenPopup("restore");
        ImGui::EndDisabled();
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        if (ImGui::BeginPopup("restore")) {
            ImGui::Dummy(ImVec2(0, 4 * g_scale));
            ImGui::Text("Restore all the original songs?");
            Muted("This removes your converted songs and their names.\nThe files you made them from are kept.");
            ImGui::Dummy(ImVec2(0, 8 * g_scale));
            if (ImGui::Button("Restore all", ImVec2(150 * g_scale, 36 * g_scale))) {
                Told(songs::RestoreAll(), "All the original songs are back.");
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine(0, 10 * g_scale);
            if (ImGui::Button("Keep my songs", ImVec2(150 * g_scale, 36 * g_scale))) ImGui::CloseCurrentPopup();
            ImGui::SetItemDefaultFocus();
            ImGui::EndPopup();
        }
        RowEnd();
    });
    ImGui::Dummy(ImVec2(0, 6 * g_scale));
    float gap = 20 * g_scale, wide = ImGui::GetContentRegionAvail().x;
    if (ImGui::BeginChild("songs", ImVec2(wide * 0.56f, 0), ImGuiChildFlags_NavFlattened)) SongList();
    ImGui::EndChild();
    ImGui::SameLine(0, gap);
    if (ImGui::BeginChild("song", ImVec2(0, 0), ImGuiChildFlags_NavFlattened))
        for (const songs::Song& s : songs::All())
            if (s.number == g_slot) {
                SongPanel(s);
                break;
            }
    ImGui::EndChild();
}

void Tools() {
    auto tool = [](const char* name, const char* help, const char* action) {
        Row(name, help);
        bool hit = ImGui::Button(action, ImVec2(-1, 34 * g_scale));
        RowEnd();
        return hit;
    };
    Rows([&] {
        if (tool("Back up saves", "Copies your saved games into a new folder with today's date.", "Back up now")) BackUpSaves();
        if (tool("Save backups", "Every backup made here. To go back to one, copy its E folder into the hdd folder.", "Open folder"))
            Open(Data() / "save backups");
        if (tool("Saved games", "Where the game keeps its saves.", "Open folder")) Open(Data() / "hdd");
        if (tool("Replacement textures", "Put your own images here. The game picks up changes while it runs.", "Open folder"))
            Open(Data() / "textures" / "replacement");
        if (tool("Desktop shortcut", "Opens this launcher from your desktop.", "Create shortcut")) MakeShortcut();
        if (tool("Logs", "Useful when something goes wrong.", "Open folder")) Open(Data() / "logs");
        if (tool("Default settings", "Puts every setting back. Saves are not touched.", "Reset settings")) {
            g_settings = Settings{};
            g_status = "Defaults restored. Save or play to keep them.";
            g_status_bad = false;
        }
    });
}
void Resolution() {
    Settings& s = g_settings;
    Row("Resolution", "Desktop matches your monitor. In a window, this is the window's size.");
    auto label = [](int w, int h) {
        char t[48];
        if (!w || !h) return std::string("Desktop");
        std::snprintf(t, sizeof t, "%d x %d", w, h);
        return std::string(t);
    };
    if (ImGui::BeginCombo("##mode", label(s.width, s.height).c_str(), ImGuiComboFlags_HeightLarge)) {
        if (ImGui::Selectable("Desktop", !s.width || !s.height)) s.width = s.height = 0;
        for (auto [w, h] : g_modes) {
            bool on = s.width == w && s.height == h;
            if (ImGui::Selectable(label(w, h).c_str(), on)) s.width = w, s.height = h;
            if (on) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    RowEnd();
}

void Header(ImVec2 at, float width) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    float h = 92 * g_scale;
    d->AddRectFilled(at, ImVec2(at.x + width, at.y + h), IM_COL32(26, 26, 29, 255));
    d->AddRectFilled(ImVec2(at.x, at.y + h - 3 * g_scale), ImVec2(at.x + width, at.y + h), kOrange);
    // drips off the line
    static const float kDrips[][3] = {{0.62f, 22, 5}, {0.635f, 38, 4}, {0.81f, 16, 4}, {0.88f, 30, 6}, {0.895f, 14, 4}};
    for (auto& [x, len, w] : kDrips) {
        float px = at.x + width * x, r = w * g_scale / 2;
        d->AddRectFilled(ImVec2(px - r, at.y + h - g_scale), ImVec2(px + r, at.y + h + len * g_scale), kOrange);
        d->AddCircleFilled(ImVec2(px, at.y + h + len * g_scale), r * 1.35f, kOrange);
    }
    ImVec2 text(at.x + 28 * g_scale, at.y + 18 * g_scale);
    d->AddText(g_title, g_title->FontSize, text, IM_COL32(245, 243, 238, 255), "GETTING UP");
    float after = g_title->CalcTextSizeA(g_title->FontSize, FLT_MAX, 0, "GETTING UP").x;
    d->AddText(g_small, g_small->FontSize, ImVec2(text.x + after + 14 * g_scale, text.y + g_title->FontSize - g_small->FontSize * 1.35f),
               kOrange, "PC RECOMPILATION");
}

void Frame() {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("launcher", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                          ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar();
    float top = 112 * g_scale, side = 176 * g_scale, foot = 78 * g_scale, edge = 24 * g_scale;

    // pages down the left
    ImGui::SetCursorPos(ImVec2(0, top));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 4 * g_scale));
    ImGui::BeginChild("pages", ImVec2(side, vp->Size.y - top - foot), ImGuiChildFlags_NavFlattened);
    for (int i = 0; i < int(std::size(kPages)); i++) {
        ImVec2 at = ImGui::GetCursorScreenPos(), size(side, 42 * g_scale);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##page", size)) g_page = i, g_binding = -1;
        bool lit = ImGui::IsItemHovered() || ImGui::IsItemFocused();
        ImGui::PopID();
        ImDrawList* d = ImGui::GetWindowDrawList();
        ImVec2 end(at.x + size.x, at.y + size.y);
        if (i == g_page) d->AddRectFilled(at, end, IM_COL32(58, 37, 16, 255));
        else if (lit) d->AddRectFilled(at, end, IM_COL32(38, 38, 42, 255));
        if (i == g_page) d->AddRectFilled(at, ImVec2(at.x + 4 * g_scale, end.y), kOrange);
        d->AddText(ImVec2(at.x + edge, at.y + (size.y - g_body->FontSize) / 2), i == g_page ? IM_COL32(255, 200, 140, 255) : IM_COL32(222, 220, 215, 255), kPages[i]);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    ImGui::SetCursorPos(ImVec2(side + edge, top));
    ImGui::PushID(g_page);
    if (ImGui::BeginChild("page", ImVec2(vp->Size.x - side - edge * 2, vp->Size.y - top - foot), ImGuiChildFlags_NavFlattened)) {
        static void (*const kDraw[])() = {Home, Display, Graphics, Controls, Game, Ipod, Tools};
        kDraw[g_page]();
    }
    ImGui::EndChild();
    ImGui::PopID();
    Header(vp->Pos, vp->Size.x);

    ImDrawList* d = ImGui::GetWindowDrawList();
    float line = vp->Pos.y + vp->Size.y - foot;
    d->AddRectFilled(ImVec2(vp->Pos.x, line), ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), IM_COL32(24, 24, 27, 255));
    bool changed = !(g_settings == g_saved);
    ImVec2 button(150 * g_scale, 46 * g_scale);
    float right = vp->Size.x - edge - button.x * 2.3f - 12 * g_scale;
    ImGui::SetCursorPos(ImVec2(edge, vp->Size.y - foot + 16 * g_scale));
    ImGui::PushTextWrapPos(right - 20 * g_scale);
    std::string status = g_status;
    if (changed && !g_status_bad && g_status != "Defaults restored. Save or play to keep them.") status = "You have unsaved changes. Play saves them too.";
    if (status.empty() && g_install.running) status = "Setting up the game.";
    if (status.empty() && g_found == Found::None) status = "Choose your copy of the game to begin.";
    if (status.empty()) status = g_pad ? "Shoulder buttons change pages. Start plays." : "Ready to play.";
    ImGui::PushStyleColor(ImGuiCol_Text, g_status_bad ? IM_COL32(255, 120, 100, 255) : changed ? IM_COL32(255, 190, 120, 255) : IM_COL32(176, 174, 170, 255));
    ImGui::PushFont(g_small);
    ImGui::TextWrapped("%s", status.c_str());
    ImGui::PopFont();
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
    ImGui::SetCursorPos(ImVec2(right, vp->Size.y - foot + 16 * g_scale));
    ImGui::BeginDisabled(!changed);
    if (ImGui::Button("Save", ImVec2(button.x * 0.9f, button.y))) Save();
    ImGui::EndDisabled();
    ImGui::SameLine(0, 12 * g_scale);
    ImGui::PushStyleColor(ImGuiCol_Button, kOrange);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(255, 156, 60, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(214, 110, 12, 255));
    ImGui::PushStyleColor(ImGuiCol_Text, kInk);
    ImGui::BeginDisabled(g_install.running || g_found == Found::None);
    if (ImGui::Button("PLAY", ImVec2(button.x * 1.4f, button.y)) || g_play_asked) Play();
    ImGui::EndDisabled();
    g_play_asked = false;
    if (ImGui::IsWindowAppearing()) ImGui::SetItemDefaultFocus();
    ImGui::PopStyleColor(4);
    ImGui::End();
}
void Style() {
    ImGuiStyle st;
    ImGui::StyleColorsDark(&st);
    st.WindowRounding = 0;
    st.WindowBorderSize = 0;
    st.FrameRounding = 5;
    st.PopupRounding = 5;
    st.GrabRounding = 4;
    st.TabRounding = 4;
    st.ScrollbarRounding = 4;
    st.FramePadding = ImVec2(10, 6);
    st.CellPadding = ImVec2(4, 5);
    st.ItemSpacing = ImVec2(8, 3);
    st.GrabMinSize = 16;
    auto set = [&](ImGuiCol c, ImU32 v) { st.Colors[c] = ImGui::ColorConvertU32ToFloat4(v); };
    set(ImGuiCol_WindowBg, kInk);
    set(ImGuiCol_ChildBg, 0);
    set(ImGuiCol_PopupBg, IM_COL32(32, 32, 35, 250));
    set(ImGuiCol_Text, IM_COL32(238, 236, 231, 255));
    set(ImGuiCol_FrameBg, IM_COL32(43, 43, 47, 255));
    set(ImGuiCol_FrameBgHovered, IM_COL32(56, 56, 61, 255));
    set(ImGuiCol_FrameBgActive, IM_COL32(64, 64, 70, 255));
    set(ImGuiCol_Button, IM_COL32(48, 48, 53, 255));
    set(ImGuiCol_ButtonHovered, IM_COL32(66, 66, 72, 255));
    set(ImGuiCol_ButtonActive, IM_COL32(80, 80, 87, 255));
    set(ImGuiCol_Header, IM_COL32(240, 130, 24, 90));
    set(ImGuiCol_HeaderHovered, IM_COL32(240, 130, 24, 130));
    set(ImGuiCol_HeaderActive, IM_COL32(240, 130, 24, 170));
    set(ImGuiCol_SliderGrab, kOrange);
    set(ImGuiCol_SliderGrabActive, IM_COL32(255, 156, 60, 255));
    set(ImGuiCol_Tab, IM_COL32(30, 30, 33, 255));
    set(ImGuiCol_TabHovered, IM_COL32(240, 130, 24, 130));
    set(ImGuiCol_TabActive, IM_COL32(150, 80, 14, 255));
    set(ImGuiCol_TabUnfocused, IM_COL32(30, 30, 33, 255));
    set(ImGuiCol_TabUnfocusedActive, IM_COL32(150, 80, 14, 255));
    set(ImGuiCol_NavHighlight, IM_COL32(255, 200, 140, 255));
    st.ScaleAllSizes(g_scale);
    ImGui::GetStyle() = st;
}

#ifdef _WIN32
// Windows' own fonts, or on Linux the like of them that Proton and the common distributions have
constexpr const wchar_t* kTextFonts[] = {L"segoeui.ttf", L"arial.ttf", L"tahoma.ttf", L"Z:\\usr\\share\\fonts\\noto\\NotoSans-Regular.ttf",
                                         L"Z:\\usr\\share\\fonts\\truetype\\noto\\NotoSans-Regular.ttf",
                                         L"Z:\\usr\\share\\fonts\\truetype\\dejavu\\DejaVuSans.ttf", L"Z:\\usr\\share\\fonts\\TTF\\DejaVuSans.ttf",
                                         L"Z:\\usr\\share\\fonts\\dejavu-sans-fonts\\DejaVuSans.ttf",
                                         L"Z:\\usr\\share\\fonts\\liberation\\LiberationSans-Regular.ttf"};
constexpr const wchar_t* kTitleFonts[] = {L"seguibl.ttf", L"arialbd.ttf", L"tahomabd.ttf", L"Z:\\usr\\share\\fonts\\noto\\NotoSans-Bold.ttf",
                                          L"Z:\\usr\\share\\fonts\\truetype\\noto\\NotoSans-Bold.ttf",
                                          L"Z:\\usr\\share\\fonts\\truetype\\dejavu\\DejaVuSans-Bold.ttf", L"Z:\\usr\\share\\fonts\\TTF\\DejaVuSans-Bold.ttf",
                                          L"Z:\\usr\\share\\fonts\\dejavu-sans-fonts\\DejaVuSans-Bold.ttf",
                                          L"Z:\\usr\\share\\fonts\\liberation\\LiberationSans-Bold.ttf"};

template <size_t N>
ImFont* Font(const wchar_t* const (&files)[N], float size) {
    wchar_t windows[MAX_PATH];
    GetWindowsDirectoryW(windows, MAX_PATH);
    std::error_code ec;
    ImGuiIO& io = ImGui::GetIO();
    for (const wchar_t* file : files) {
        fs::path path = fs::path(windows) / L"Fonts" / file;  // a whole path stays as it is
        if (fs::is_regular_file(path, ec))
            if (ImFont* f = io.Fonts->AddFontFromFileTTF(path.string().c_str(), size * g_scale)) return f;
    }
    ImFontConfig c;
    c.SizePixels = size * g_scale;
    return io.Fonts->AddFontDefault(&c);
}
ID3D11DeviceContext* g_context = nullptr;
IDXGISwapChain* g_swap = nullptr;
ID3D11RenderTargetView* g_view = nullptr;

void MakeView() {
    ID3D11Texture2D* back = nullptr;
    if (FAILED(g_swap->GetBuffer(0, IID_PPV_ARGS(&back)))) return;
    g_device->CreateRenderTargetView(back, nullptr, &g_view);
    back->Release();
}
void DropView() {
    if (g_view) g_view->Release();
    g_view = nullptr;
}

bool MakeDevice() {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = g_hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    for (D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
        if (SUCCEEDED(D3D11CreateDeviceAndSwapChain(nullptr, type, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &sd, &g_swap,
                                                    &g_device, nullptr, &g_context))) {
            MakeView();
            return g_view != nullptr;
        }
    }
    return false;
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (TakeKey(msg, wp, lp)) return 0;
    if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return 1;
    switch (msg) {
        case WM_SIZE:
            if (g_swap && wp != SIZE_MINIMIZED) {
                DropView();
                g_swap->ResizeBuffers(0, LOWORD(lp), HIWORD(lp), DXGI_FORMAT_UNKNOWN, 0);
                MakeView();
            }
            return 0;
        case WM_ACTIVATE:
            if (LOWORD(wp) != WA_INACTIVE) g_look_again = true;  // the files may have been put there by hand
            break;
        case WM_DROPFILES: {
            wchar_t path[1024];
            if (DragQueryFileW(HDROP(wp), 0, path, UINT(std::size(path)))) {
                if (g_found == Found::None) StartInstall(path);
                else if (g_page == kIpodPage) ReplaceSong(path);
            }
            DragFinish(HDROP(wp));
            return 0;
        }
        case WM_SYSCOMMAND:
            if ((wp & 0xFFF0) == SC_KEYMENU) return 0;  // Alt is a key like any other
            break;
        case WM_CLOSE:
            g_quit = true;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    // a second one brings up the first
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    HANDLE once = CreateMutexW(nullptr, TRUE, L"GettingUpLauncher");
    if (once && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND other = FindWindowW(L"GettingUpLauncher", nullptr)) SetForegroundWindow(other);
        return 0;
    }
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = L"GettingUpLauncher";
    RegisterClassExW(&wc);
    g_scale = float(GetDpiForSystem()) / 96.0f;
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r{0, 0, LONG(kWidth * g_scale), LONG(kHeight * g_scale)};
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, GetDpiForSystem());
    int w = r.right - r.left, h = r.bottom - r.top;
    g_hwnd = CreateWindowExW(0, wc.lpszClassName, kTitle, style, (GetSystemMetrics(SM_CXSCREEN) - w) / 2,
                             (GetSystemMetrics(SM_CYSCREEN) - h) / 2, w, h, nullptr, nullptr, inst, nullptr);
    BOOL dark = TRUE;
    DwmSetWindowAttribute(g_hwnd, 20, &dark, sizeof dark);  // DWMWA_USE_IMMERSIVE_DARK_MODE
    if (!MakeDevice()) {
        MessageBoxW(g_hwnd, L"The launcher needs Direct3D 11. You can still start GettingUp.exe directly.", kTitle, MB_ICONERROR);
        return 1;
    }
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    Style();
    g_body = Font(kTextFonts, 18);
    g_small = Font(kTextFonts, 14.5f);
    g_title = Font(kTitleFonts, 46);
    io.FontDefault = g_body;
    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX11_Init(g_device, g_context);
    ListModes();
    LoadPrompts();
    StartPads();
    Load();
    LookForGame();
    DragAcceptFiles(g_hwnd, TRUE);
    // a disc image or folder dropped onto the launcher's file
    int argc = 0;
    if (wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        if (argc > 1 && g_found == Found::None) StartInstall(argv[1]);
        LocalFree(argv);
    }
    ShowWindow(g_hwnd, SW_SHOW);
    SetForegroundWindow(g_hwnd);

    while (!g_quit) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (IsIconic(g_hwnd)) {
            Sleep(30);
            continue;
        }
        OpenPick();
        UpdateInstall();
        if (std::string error; songs::Update(error)) {
            if (songs::Cancelled()) Told("", "Cancelled. Nothing was changed.");
            else Told(error, "Your song is on the iPod.");
        }
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        UpdatePads(GetForegroundWindow() == g_hwnd);
        ImGui::NewFrame();
        Frame();
        ImGui::Render();
        const float clear[4] = {0.067f, 0.067f, 0.075f, 1};
        g_context->OMSetRenderTargets(1, &g_view, nullptr);
        g_context->ClearRenderTargetView(g_view, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        if (g_swap->Present(1, 0) == DXGI_STATUS_OCCLUDED) Sleep(30);
    }
    g_install.cancel = true;
    if (g_install.thread.joinable()) g_install.thread.join();
    songs::Stop();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    SDL_Quit();
    return 0;
}
#else
ImFont* Font(const char* name, float size) {
    ImGuiIO& io = ImGui::GetIO();
    std::error_code ec;
    fs::path path = Dir() / "fonts" / name;
    if (fs::is_regular_file(path, ec))
        if (ImFont* f = io.Fonts->AddFontFromFileTTF(path.c_str(), size * g_scale)) return f;
    ImFontConfig c;
    c.SizePixels = size * g_scale;
    return io.Fonts->AddFontDefault(&c);
}

// the event as TakeKey knows it
bool TakeEvent(const SDL_Event& e) {
    switch (e.type) {
        case SDL_EVENT_KEY_DOWN: return TakeKey(WM_KEYDOWN, WPARAM(host::VirtualKey(e.key)), e.key.repeat ? LPARAM(KF_REPEAT) << 16 : 0);
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            switch (e.button.button) {
                case SDL_BUTTON_LEFT: return TakeKey(WM_LBUTTONDOWN, 0, 0);
                case SDL_BUTTON_RIGHT: return TakeKey(WM_RBUTTONDOWN, 0, 0);
                case SDL_BUTTON_MIDDLE: return TakeKey(WM_MBUTTONDOWN, 0, 0);
                case SDL_BUTTON_X1: return TakeKey(WM_XBUTTONDOWN, WPARAM(XBUTTON1) << 16, 0);
                default: return TakeKey(WM_XBUTTONDOWN, WPARAM(XBUTTON2) << 16, 0);
            }
        case SDL_EVENT_MOUSE_WHEEL: return e.wheel.y != 0 && TakeKey(WM_MOUSEWHEEL, WPARAM(uint16_t(e.wheel.y > 0 ? 120 : -120)) << 16, 0);
        case SDL_EVENT_WINDOW_FOCUS_LOST: return TakeKey(WM_KILLFOCUS, 0, 0);
        default: return false;
    }
}

void Dropped(const char* path) {
    if (!path) return;
    if (g_found == Found::None) StartInstall(path);
    else if (g_page == kIpodPage) ReplaceSong(path);
}

bool MakeWindow() {
    SDL_SetHint(SDL_HINT_APP_ID, "gettingup");
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
    if (!SDL_Init(SDL_INIT_VIDEO)) return false;
    float scale = std::max(SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay()), 1.0f);
    // all of it on a small screen, such as a Steam Deck's with a large scale
    if (SDL_Rect room; SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &room) && room.w > 0 && room.h > 0)
        scale = std::min({scale, float(room.w) / kWidth, float(room.h - 80) / kHeight});  // 80: a title bar and a panel
    if (!SDL_CreateWindowAndRenderer(kTitle, int(kWidth * scale), int(kHeight * scale), SDL_WINDOW_HIGH_PIXEL_DENSITY, &g_window, &g_renderer))
        return false;
    SDL_SetRenderVSync(g_renderer, 1);
    if (SDL_Surface* icon = SDL_LoadPNG((Dir() / "gettingup.png").c_str())) {
        SDL_SetWindowIcon(g_window, icon);
        SDL_DestroySurface(icon);
    }
    g_scale = scale * std::max(SDL_GetWindowPixelDensity(g_window), 1.0f);
    return true;
}

}  // namespace

namespace host {
SDL_Window* Window() { return g_window; }
void OnMain(std::function<void()> fn) { fn(); }  // for what windows.h's stand-in asks; there is one thread with windows
}  // namespace host

int main(int argc, char** argv) {
    // one at a time
    int once = open(("/tmp/gettingup-launcher-" + std::to_string(getuid())).c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (once >= 0 && flock(once, LOCK_EX | LOCK_NB) != 0) return 0;
    if (!MakeWindow()) {
        std::fprintf(stderr, "The launcher has no window: %s\n", SDL_GetError());
        return 1;
    }
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    Style();
    g_body = Font("DejaVuSans.ttf", 16.5f);
    g_small = Font("DejaVuSans.ttf", 13);
    g_title = Font("DejaVuSans-Bold.ttf", 42);
    io.FontDefault = g_body;
    if (!host::UiRendererInit(g_renderer)) return 1;
    ListModes();
    LoadPrompts();
    StartPads();
    Load();
    LookForGame();
    if (argc > 1 && g_found == Found::None) StartInstall(argv[1]);
    SDL_StartTextInput(g_window);

    while (!g_quit) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (TakeEvent(e)) continue;
            host::UiEvent(e);
            PadEvent(e);
            if (e.type == SDL_EVENT_WINDOW_FOCUS_GAINED) g_look_again = true;  // the files may have been put there by hand
            if (e.type == SDL_EVENT_DROP_FILE) Dropped(e.drop.data);
            if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) g_quit = true;
        }
        SDL_WindowFlags flags = SDL_GetWindowFlags(g_window);
        if (flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)) SDL_Delay(30);
        OpenPick();
        UpdateInstall();
        if (std::string error; songs::Update(error)) {
            if (songs::Cancelled()) Told("", "Cancelled. Nothing was changed.");
            else Told(error, "Your song is on the iPod.");
        }
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(g_window, &w, &h);
        host::UiSize(w, h);
        host::UiNewFrame();
        UpdatePads((flags & SDL_WINDOW_INPUT_FOCUS) != 0);
        ImGui::NewFrame();
        Frame();
        ImGui::Render();
        SDL_SetRenderDrawColor(g_renderer, 17, 17, 19, 255);
        SDL_RenderClear(g_renderer);
        host::UiRendererDraw(g_renderer);
        SDL_RenderPresent(g_renderer);
        SDL_Delay(4);  // no spin where vsync is missing
    }
    g_install.cancel = true;
    if (g_install.thread.joinable()) g_install.thread.join();
    songs::Stop();
    host::UiRendererShutdown();
    ImGui::DestroyContext();
    SDL_Quit();
    return 0;
}
#endif
