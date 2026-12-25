// The host on Linux: the window and its events through SDL, crash logs, and the parent that stays until the game ends.
// The Windows one is runtime/app/main.cpp.
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <imgui.h>
#include <ucontext.h>
#include <sys/prctl.h>
#include <sys/wait.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <clocale>
#include <csignal>
#include <cstring>
#include <filesystem>
#include <thread>
#include <windows.h>

#include "app/app.h"
#include "gpu/backend.h"
#include "core/input.h"
#include "core/log.h"
#include "gpu/capture.h"
#include "host.h"
#include "image_symbols.h"
#include "kernel/kernel.h"

namespace host {
std::vector<std::string> g_args;  // without the program

namespace {
SDL_Window* g_window = nullptr;
std::atomic<int> g_width{0}, g_height{0};
std::atomic<bool> g_focused{false}, g_minimized{false}, g_quit{false};
}  // namespace

SDL_Window* Window() { return g_window; }

void OnMain(std::function<void()> fn) {
    SDL_RunOnMainThread([](void* p) { (*static_cast<std::function<void()>*>(p))(); }, &fn, true);
}

void CaptureMouse(bool on) {
    static std::atomic<bool> now{false};
    if (now.exchange(on) == on) return;
    SDL_RunOnMainThread([](void* p) { SDL_SetWindowRelativeMouseMode(g_window, p != nullptr); }, on ? g_window : nullptr, false);
}

bool VulkanExtensions(const char* const*& names, uint32_t& count) {
    names = SDL_Vulkan_GetInstanceExtensions(&count);
    return names != nullptr;
}

bool VulkanSurface(void* instance, void* surface) {
    bool ok = false;
    OnMain([&] { ok = SDL_Vulkan_CreateSurface(g_window, VkInstance(instance), nullptr, static_cast<VkSurfaceKHR*>(surface)); });
    if (!ok) LOGE("window: no Vulkan surface: %s", SDL_GetError());
    return ok;
}

}  // namespace host

using host::g_window;

int MessageBoxW(HWND, const wchar_t* text, const wchar_t* title, uint32_t flags) {
    std::string t = host::Utf8(text), h = host::Utf8(title);
    LOGE("%s: %s", h.c_str(), t.c_str());
    int button = IDNO;
    auto show = [&] {
        const SDL_MessageBoxButtonData kYesNo[] = {{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, IDNO, "No"}, {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, IDYES, "Yes"}};
        const SDL_MessageBoxButtonData kOk[] = {{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, IDOK, "OK"}};
        bool ask = flags & MB_YESNO;
        SDL_MessageBoxData box{};
        box.flags = (flags & 0x30) == MB_ICONERROR ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_WARNING;
        box.title = h.c_str();
        box.message = t.c_str();
        box.numbuttons = ask ? 2 : 1;
        box.buttons = ask ? kYesNo : kOk;
        SDL_ShowMessageBox(&box, &button);
    };
    if (!SDL_WasInit(SDL_INIT_VIDEO) || SDL_IsMainThread()) show();
    else host::OnMain(show);
    return button;
}

BOOL GetClientRect(HWND, RECT* r) {
    *r = {0, 0, host::g_width, host::g_height};
    return TRUE;
}
BOOL IsIconic(HWND) { return host::g_minimized; }
HWND GetForegroundWindow() { return host::g_focused ? app::Window() : nullptr; }
BOOL PostMessageW(HWND, uint32_t msg, WPARAM, LPARAM) {
    if (msg == WM_CLOSE) host::g_quit = true;
    return TRUE;
}

namespace app {

std::filesystem::path ExeDir() {
    static const std::filesystem::path dir = std::filesystem::read_symlink("/proc/self/exe").parent_path();
    return dir;
}

std::wstring Argument(const wchar_t* name) {
    std::string value, key = "--" + host::Utf8(name);
    for (size_t i = 0; i < host::g_args.size(); i++) {
        const std::string& arg = host::g_args[i];
        if (arg == key && i + 1 < host::g_args.size()) value = host::g_args[i + 1];
        else if (arg.compare(0, key.size() + 1, key + "=") == 0) value = arg.substr(key.size() + 1);
    }
    return host::Wide(value);
}

std::filesystem::path DataDir() {
    static const std::filesystem::path dir = [] {
        std::filesystem::path d = host::Utf8(Argument(L"data"));
        if (d.empty())
            if (const char* given = std::getenv("RECOMPLAUNCHER_DATA")) d = given;
        if (d.empty()) return ExeDir();
        std::error_code ec;
        d = std::filesystem::absolute(d, ec);
        std::filesystem::create_directories(d, ec);
        return d;
    }();
    return dir;
}

std::filesystem::path CacheDir(const wchar_t* name) {
    return DataDir() == ExeDir() ? ExeDir() / name : DataDir() / "cache" / name;
}

int Instance() {
    static const int n = std::clamp(std::atoi(host::Utf8(Argument(L"instance")).c_str()), 0, 8);
    return n;
}

void* Window() { return g_window; }

std::recursive_mutex& UiLock() {
    static std::recursive_mutex m;
    return m;
}

namespace {

void Measure() {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(g_window, &w, &h);
    host::g_width = w;
    host::g_height = h;
    host::UiSize(w, h);
}

const SDL_DisplayMode* Monitor() {
    SDL_DisplayID id = g_window ? SDL_GetDisplayForWindow(g_window) : 0;
    if (!id) id = SDL_GetPrimaryDisplay();
    return SDL_GetDesktopDisplayMode(id);
}

// what SDL says about the monitor, kept for the other threads
std::atomic<uint32_t> g_desktop_w{0}, g_desktop_h{0}, g_refresh{0};
void ReadMonitor() {
    const SDL_DisplayMode* m = Monitor();
    if (!m) return;
    g_desktop_w = uint32_t(std::lround(float(m->w) * m->pixel_density));
    g_desktop_h = uint32_t(std::lround(float(m->h) * m->pixel_density));
    g_refresh = uint32_t(std::lround(m->refresh_rate));
}

// window thread only
void ApplyNow() {
    const Settings& s = Get();
    if (s.display_mode == DisplayMode::Windowed) {
        SDL_SetWindowFullscreen(g_window, false);
        SDL_SetWindowBordered(g_window, true);
        SDL_SetWindowResizable(g_window, true);
        Mode out = Output();
        float density = std::max(SDL_GetWindowPixelDensity(g_window), 1.0f);
        SDL_SetWindowSize(g_window, int(float(out.width) / density), int(float(out.height) / density));
        SDL_SetWindowPosition(g_window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    } else {
        SDL_DisplayMode mode{};
        bool own = s.display_mode == DisplayMode::Fullscreen && s.width && s.height && (s.width != g_desktop_w || s.height != g_desktop_h) &&
                   SDL_GetClosestFullscreenDisplayMode(SDL_GetDisplayForWindow(g_window), int(s.width), int(s.height), 0, true, &mode);
        SDL_SetWindowFullscreenMode(g_window, own ? &mode : nullptr);  // without one: the desktop's, borderless
        SDL_SetWindowFullscreen(g_window, true);
    }
    SDL_SyncWindow(g_window);
    Measure();
}

void DumpThreads() {
    if (gpu::g_capture.exchange(true)) kernel::WriteState(gpu::CaptureFolder("hang_"));
    for (auto& t : kernel::Threads()) {
        if (!t->ctx) continue;
        LOGR("thread %X", t->id);
        kernel::LogGuestStack(*t->ctx, 32);
    }
}

void Send(uint32_t msg, uintptr_t wp, intptr_t lp) {
    intptr_t result = 0;
    if (kGame.message && kGame.message(g_window, msg, wp, lp, &result)) return;
    if (msg == WM_KEYDOWN && wp == VK_F3 && !(HIWORD(lp) & KF_REPEAT)) DumpThreads();
    if (msg == WM_SYSKEYDOWN && wp == VK_F4) host::g_quit = true;
}

void OnEvent(const SDL_Event& e) {
    {
        std::lock_guard lock(UiLock());
        host::UiEvent(e);
    }
    switch (e.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED: host::g_quit = true; break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_RESIZED: Measure(); break;
        case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        case SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED:
        case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED: ReadMonitor(); break;
        case SDL_EVENT_WINDOW_MINIMIZED: host::g_minimized = true; break;
        case SDL_EVENT_WINDOW_RESTORED:
        case SDL_EVENT_WINDOW_MAXIMIZED: host::g_minimized = false; break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED: host::g_focused = true; break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            host::g_focused = false;
            Send(WM_KILLFOCUS, 0, 0);
            break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
            int vk = host::VirtualKey(e.key);
            if (!vk) break;
            bool alt = (e.key.mod & SDL_KMOD_ALT) || vk == VK_MENU, down = e.type == SDL_EVENT_KEY_DOWN;
            Send(down ? (alt ? WM_SYSKEYDOWN : WM_KEYDOWN) : (alt ? WM_SYSKEYUP : WM_KEYUP), uintptr_t(vk), intptr_t(e.key.repeat ? KF_REPEAT : 0) << 16);
            break;
        }
        case SDL_EVENT_MOUSE_MOTION: Send(WM_INPUT, uintptr_t(intptr_t(std::lround(e.motion.xrel))), intptr_t(std::lround(e.motion.yrel))); break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            bool down = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
            switch (e.button.button) {
                case SDL_BUTTON_LEFT: Send(down ? WM_LBUTTONDOWN : WM_LBUTTONUP, 0, 0); break;
                case SDL_BUTTON_RIGHT: Send(down ? WM_RBUTTONDOWN : WM_RBUTTONUP, 0, 0); break;
                case SDL_BUTTON_MIDDLE: Send(down ? WM_MBUTTONDOWN : WM_MBUTTONUP, 0, 0); break;
                default: Send(down ? WM_XBUTTONDOWN : WM_XBUTTONUP, uintptr_t(e.button.button == SDL_BUTTON_X1 ? 1 : 2) << 16, 0); break;
            }
            break;
        }
        case SDL_EVENT_MOUSE_WHEEL:
            if (e.wheel.y != 0) Send(WM_MOUSEWHEEL, uintptr_t(uint16_t(int16_t(e.wheel.y > 0 ? 120 : -120))) << 16, 0);
            break;
        default: break;
    }
}

// a crash's guest registers and return addresses go to the log
void OnCrash(int sig, siginfo_t* info, void*) {
    static std::atomic<bool> once{false};
    if (!once.exchange(true)) {
        uint64_t va = uint64_t(info->si_addr), g = uint64_t(kernel::g_base);
        LOGE("%s at address %llX, guest %08llX", strsignal(sig), (unsigned long long)va, (unsigned long long)(va - g));
        if (kernel::Thread* t = kernel::Current(); t && t->ctx) {
            LOGE("on guest thread %X", t->id);
            kernel::LogGuestStack(*t->ctx, 256);
        }
        logx::Flush();
    }
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}

void CatchCrashes() {
    struct sigaction a{};
    a.sa_sigaction = OnCrash;
    a.sa_flags = SA_SIGINFO | SA_NODEFER;
    for (int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) sigaction(sig, &a, nullptr);
    std::signal(SIGPIPE, SIG_IGN);
}

// The game starts itself again for each level. What started it (Steam, a terminal, a desktop's launcher) takes the end of
// the first process for the end of the game, so that one only waits for them all.
void StayUntilTheEnd() {
    constexpr char kStarted[] = "XBE_STARTED";
    if (std::getenv(kStarted)) return;
    prctl(PR_SET_CHILD_SUBREAPER, 1);
    setenv(kStarted, "1", 1);
    static pid_t child = fork();
    if (child <= 0) {
        if (!child) setpgid(0, 0);
        return;
    }
    auto pass = [](int sig) { kill(-child, sig); };
    std::signal(SIGINT, pass);
    std::signal(SIGTERM, pass);
    std::signal(SIGHUP, pass);
    int code = 0;
    for (int status = 0;;) {
        pid_t p = waitpid(-1, &status, 0);
        if (p < 0 && errno == EINTR) continue;
        if (p < 0) break;
        code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    }
    std::_Exit(code);
}

}  // namespace

void ApplyDisplay() {
    SDL_RunOnMainThread([](void*) { ApplyNow(); }, nullptr, false);
}
void OpenGameWindow(bool apply) {
    host::OnMain([&] {
        CloseSplash();
        SDL_ShowWindow(g_window);
        if (apply) ApplyNow();
        SDL_RaiseWindow(g_window);
        Measure();
    });
}

Mode Desktop() { return {g_desktop_w, g_desktop_h}; }

void Pace() {
    using clock = std::chrono::steady_clock;
    static clock::time_point next = clock::now();
    uint32_t cap = Get().fps_cap;
    if (cap == kFpsCapRefresh) cap = g_refresh;
    auto now = clock::now();
    if (!cap) {
        next = now;
        return;
    }
    auto period = std::chrono::nanoseconds(1000000000ull / cap);
    next += period;
    if (next < now - period) next = now;
    if (clock::now() + std::chrono::milliseconds(1) < next) std::this_thread::sleep_until(next - std::chrono::microseconds(500));
    while (clock::now() < next) std::this_thread::yield();
}

}  // namespace app

int main(int argc, char** argv) {
    std::setlocale(LC_CTYPE, "C.UTF-8");
    host::g_args.assign(argv + 1, argv + argc);
    auto has = [](const char* name) { return std::find(host::g_args.begin(), host::g_args.end(), name) != host::g_args.end(); };
    bool relaunched = has("--relaunched"), prepare = has("--prepare");
    if (!prepare) app::StayUntilTheEnd();
    app::CatchCrashes();
    std::string log = app::kGame.log;
    if (app::Instance() > 1) log += "-" + std::to_string(app::Instance());
    logx::Init((app::DataDir() / "logs").string(), log, relaunched);
    if (prepare) return app::PrepareOnly();

    SDL_SetAppMetadata(host::Utf8(app::kGame.title).c_str(), nullptr, "gettingup");
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "wayland,x11");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        LOGE("window: SDL found no display: %s", SDL_GetError());
        std::fprintf(stderr, "No display was found: %s\n", SDL_GetError());
        return 1;
    }
    app::ReadMonitor();
    app::Load();
    if (app::kGame.init) app::kGame.init();
    if (relaunched && !logx::kVerbose) LOGR("Relaunched: %s", IMAGE_XBE);
    else app::LogSystem();

    app::GameFiles game;
    if (!app::FindGame(game)) return 1;
    if (!app::PrepareGameCode(game)) return 1;

    bool splash = app::OpenSplash(), handover = app::StartHandover();
    std::string title = host::Utf8(app::kGame.title);
    if (app::Instance()) title += " [" + std::to_string(app::Instance()) + "]";
    SDL_WindowFlags flags = SDL_WINDOW_VULKAN | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE;
    g_window = SDL_CreateWindow(title.c_str(), 1280, 720, flags);
    if (!g_window) {
        MessageBoxW(nullptr, (L"The game needs a graphics driver with Vulkan 1.3. " + host::Wide(SDL_GetError())).c_str(), app::kGame.short_title, MB_ICONERROR);
        return 1;
    }
    app::Measure();
    // behind a splash or handed over, the window stays hidden until the game's first frame. A Wayland window has no size
    // of the screen's before it is shown, and the swap chain follows it from there.
    if (!splash && !handover) {
        SDL_ShowWindow(g_window);
        app::ApplyNow();
        SDL_RaiseWindow(g_window);
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;

    input::Init();
    if (app::kGame.window) app::kGame.window(g_window);
    std::string hdd = app::Instance() > 1 ? "hdd" + std::to_string(app::Instance()) : "hdd";
    if (!kernel::Boot(std::move(game.xbe), IMAGE_XBE, game.dir.string(), (app::DataDir() / hdd).string())) {
        MessageBoxW(nullptr, L"The game failed to start, see the log in the logs folder.", app::kGame.short_title, MB_ICONERROR);
        return 1;
    }

    // the controllers' own events stay in the queue for core/input.cpp
    for (uint64_t tick = 0; !host::g_quit; tick++) {
        SDL_PumpEvents();
        SDL_Event e[32];
        int n;
        while ((n = SDL_PeepEvents(e, 32, SDL_GETEVENT, SDL_EVENT_FIRST, Uint32(SDL_EVENT_JOYSTICK_AXIS_MOTION - 1))) > 0)
            for (int i = 0; i < n; i++) app::OnEvent(e[i]);
        SDL_FlushEvents(SDL_EVENT_FINGER_DOWN, SDL_EVENT_LAST);
        if (tick % 25 == 0) app::Send(WM_TIMER, 0x4B4D, 0);  // each 50 ms
        SDL_Delay(2);
    }
    logx::Flush();
    kernel::Shutdown(0);
}
