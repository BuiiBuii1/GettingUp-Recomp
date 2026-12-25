// The recompiled game code is built on the player's PC, so a release carries none of it: the Linux side of
// app/game_code.cpp. xbe_recomp translates each xbe of GameInfo::images to C++, clang compiles that and lld links it into
// <exe>.so, all from the compiler folder. The first start does this behind a progress window. Finished objects are kept,
// so a closed window or a crash loses only the files in progress and the next start carries on.
#include <SDL3/SDL.h>
#include <fcntl.h>
#include <imgui.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <fstream>
#include <functional>
#include <sstream>
#include <string_view>
#include <thread>

#include <toml++/toml.hpp>

#include "app/app.h"
#include "core/input.h"
#include "core/log.h"
#include "host.h"
#include "image_symbols.h"
#include "kernel/disc.h"
#include "xbe/xbe.h"

extern const char kImageSha1[];  // the xbe recompiled into this executable, written by CMake

namespace dispatch {
bool Load(const std::filesystem::path& library);  // cpu/dispatch.cpp
}

namespace app {

namespace {

namespace fs = std::filesystem;

struct Image {
    std::string exe;
    std::string xbe;
    fs::path config;
};

// as sdk/linux/linux.cmake compiles it
const char* const kClangFlags[] = {"-target", "x86_64-unknown-linux-gnu", "-std=c++20", "-O2", "-march=x86-64-v2", "-fPIC", "-fno-strict-aliasing",
                                   "-DNDEBUG", "-DX86_GAME_CODE", "-nostdinc", "-nostdinc++", "-w"};
constexpr uint64_t kJobMemory = 512ull << 20;  // a compiler's peak on the biggest file is about half of this
constexpr uint64_t kDiskNeeded = 1ull << 30;   // sources, objects and libraries, with room to spare
const char* const kTools[] = {"clang", "ld.lld", "xbe_recomp"};

enum class Stage { Translating, Compiling, Linking, Ready };

// written by the build thread, read by the window
struct Progress {
    std::atomic<Stage> stage{Stage::Translating};
    std::atomic<uint64_t> bytes_done{0}, bytes_total{0};
    std::atomic<uint32_t> files_done{0}, files_total{0};
    std::atomic<uint32_t> first_wave{1};    // files compiled before the time left is worth showing
    std::atomic<int64_t> compile_start{0};  // steady clock ms
    std::atomic<bool> cancel{false};
};

Progress g_progress;
std::string g_failure;  // the step that failed, written by the build thread before it ends

int64_t NowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

fs::path CompilerDir() { return ExeDir() / "compiler"; }

uint32_t EntryOf(const std::vector<uint8_t>& xbe) {
    xbe::Image image;
    std::string error;
    return image.Parse(xbe, error) ? image.entry : 0;
}

// the config in compiler/config whose [xbe] path is this xbe, of several the one with its entry point
fs::path ConfigFor(const std::string& xbe, const std::vector<uint8_t>& data = {}) {
    uint32_t entry = data.empty() ? 0 : EntryOf(data);
    fs::path first;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(CompilerDir() / "config", ec)) {
        try {
            toml::table t = toml::parse_file(e.path().string());
            if (fs::path(t["xbe"]["path"].value_or(std::string())).filename() != xbe) continue;
            if (entry && t["xbe"]["entry"].value_or(int64_t(0)) == entry) return e.path();
            if (first.empty()) first = e.path();
        } catch (const toml::parse_error&) {
        }
    }
    return first;
}

std::vector<Image> Images() {
    std::vector<Image> images;
    for (auto& [xbe, exe] : kGame.images) images.push_back({exe, xbe, ConfigFor(xbe)});
    return images;
}

fs::path WorkDir(const Image& image) { return (DataDir() == ExeDir() ? CompilerDir() / "work" : CacheDir(L"build")) / image.exe; }
fs::path CodeLibrary(const Image& image) { return DataDir() / (image.exe + ".so"); }
// beside the library, so deleting the compiler folder keeps it
fs::path StampFile(const Image& image) { return DataDir() / (image.exe + "_built.txt"); }
fs::path CompileLog() { return DataDir() / "logs" / "compile.log"; }

bool RecordFailure(const std::string& what) {
    g_failure = what;
    LOGE("Game code: %s", what.c_str());
    return false;
}

// an image to build, with what its finished library is stamped with
struct Target {
    const Image* image = nullptr;
    std::vector<uint8_t> xbe;
    std::string stamp;
};

// a library serves the executable it was linked for and the xbe it was translated from
bool StampFor(const Image& image, const std::vector<uint8_t>& xbe, std::string& stamp) {
    struct stat s {};
    if (stat((ExeDir() / image.exe).c_str(), &s) != 0) return false;
    stamp = std::to_string(s.st_size) + " " + std::to_string(s.st_mtim.tv_sec) + " " + Sha1(xbe);
    return true;
}

// the build tree's library has no stamp: it is current when newer than the executable and of the same release
bool Current(const Target& target) {
    std::error_code ec;
    fs::file_time_type built = fs::last_write_time(CodeLibrary(*target.image), ec);
    if (ec) return false;
    std::ifstream f(StampFile(*target.image));
    bool built_release = target.image->xbe != IMAGE_XBE || Sha1(target.xbe) == kImageSha1;
    if (!f) return built_release && built > fs::last_write_time(ExeDir() / target.image->exe, ec);
    std::string line;
    return std::getline(f, line) && line == target.stamp;
}

bool ReadXbe(const GameFiles& game, const char* name, std::vector<uint8_t>& out) {
    if (std::string_view(name) == IMAGE_XBE) {
        out = game.xbe;
        return true;
    }
    std::ifstream f(game.dir / name, std::ios::binary);
    if (f) {
        out.assign(std::istreambuf_iterator<char>(f), {});
        return true;
    }
    const kernel::Disc* disc = kernel::MountedDisc();
    return disc && disc->Load(name, out);
}

std::vector<Target> StaleTargets(const GameFiles& game, std::vector<Image>& images) {
    std::vector<Target> stale;
    for (Image& image : images) {
        Target target{&image, {}, {}};
        if (!ReadXbe(game, image.xbe.c_str(), target.xbe)) {
            LOGR("Game code: no %s in the game files, %s is not built", image.xbe.c_str(), image.exe.c_str());
            continue;
        }
        image.config = ConfigFor(image.xbe, target.xbe);
        if (!StampFor(image, target.xbe, target.stamp) || Current(target)) continue;
        stale.push_back(std::move(target));
    }
    return stale;
}

struct Job {
    fs::path source, object;
    uint64_t bytes = 0;
};

uint32_t PartitionCount(const Image& image) {
    try {
        return uint32_t(toml::parse_file(image.config.string())["xbe"]["partitions"].value_or(int64_t(0)));
    } catch (const toml::parse_error&) {
        return 0;
    }
}

std::vector<std::string> Sources(const Image& image) {
    std::vector<std::string> names{"x86_func_mapping"};
    for (uint32_t i = 0; i < PartitionCount(image); i++) names.push_back("x86_recomp." + std::to_string(i));
    return names;
}

// the image's sources whose object is missing or older than what it is built from
void AddJobs(const Image& image, std::vector<Job>& jobs) {
    fs::path work = WorkDir(image);
    std::error_code ec;
    fs::file_time_type shared = fs::last_write_time(work / "x86_recomp_shared.h", ec);
    shared = std::max(shared, fs::last_write_time(CompilerDir() / "clang", ec));
    for (auto& e : fs::recursive_directory_iterator(CompilerDir() / "include", ec)) shared = std::max(shared, e.last_write_time(ec));
    for (const std::string& name : Sources(image)) {
        Job job{work / (name + ".cpp"), work / (name + ".o")};
        job.bytes = fs::file_size(job.source, ec);
        fs::file_time_type built = fs::last_write_time(job.object, ec);
        if (!ec && built > shared && built > fs::last_write_time(job.source, ec)) continue;
        jobs.push_back(std::move(job));
    }
}

// compilers that run at once: one a logical processor, as many as the free memory holds
size_t Slots() {
    uint64_t kilobytes = 0;
    std::ifstream f("/proc/meminfo");
    for (std::string line; std::getline(f, line);)
        if (line.rfind("MemAvailable:", 0) == 0) kilobytes = std::strtoull(line.c_str() + 13, nullptr, 10);
    size_t by_memory = kilobytes ? size_t((kilobytes << 10) / kJobMemory) : 2;
    return std::clamp<size_t>(std::min<size_t>(by_memory, std::thread::hardware_concurrency()), 1, 256);
}

using Command = std::vector<std::string>;

// starts and waits on the build's processes; Cancel, or this process ending, ends them all
class Processes {
public:
    Processes() { log_ = open(CompileLog().c_str(), O_CREAT | O_TRUNC | O_APPEND | O_WRONLY | O_CLOEXEC, 0644); }
    ~Processes() {
        Cancel();
        if (log_ >= 0) close(log_);
    }

    // 0 when it did not start; its output goes to logs/compile.log
    pid_t Start(const Command& command, const fs::path& dir) {
        std::vector<char*> argv;
        for (const std::string& a : command) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        pid_t parent = getpid(), child = fork();
        if (child == 0) {
            prctl(PR_SET_PDEATHSIG, SIGKILL);
            if (getppid() != parent || chdir(dir.c_str()) != 0) _exit(127);
            dup2(log_, 1);
            dup2(log_, 2);
            nice(5);
            execv(argv[0], argv.data());
            _exit(127);
        }
        if (child < 0) {
            LOGE("game code: could not start %s (%d)", command[0].c_str(), errno);
            return 0;
        }
        running_.push_back(child);
        return child;
    }

    // whether that process has ended, and how
    bool Ended(pid_t process, int& code) {
        int status = 0;
        pid_t p = waitpid(process, &status, WNOHANG);
        if (p == 0) return false;
        std::erase(running_, process);
        code = p == process && WIFEXITED(status) ? WEXITSTATUS(status) : 1;
        return true;
    }

    // false when cancelled, which ends every process of the build
    bool Wait(pid_t process, int& code) {
        while (!Ended(process, code)) {
            if (g_progress.cancel) return Cancel();
            Sleep(20);
        }
        return true;
    }

    bool Cancel() {
        for (pid_t p : running_) kill(p, SIGKILL);
        for (pid_t p : running_) waitpid(p, nullptr, 0);
        running_.clear();
        return false;
    }

private:
    int log_ = -1;
    std::vector<pid_t> running_;
};

bool Translate(const Target& target, Processes& run) {
    fs::path work = WorkDir(*target.image), xbe = work / target.image->xbe;
    std::ofstream(xbe, std::ios::binary).write(reinterpret_cast<const char*>(target.xbe.data()), std::streamsize(target.xbe.size()));
    pid_t p = run.Start({CompilerDir() / "xbe_recomp", target.image->config, xbe, work, "--xdk", CompilerDir() / "xdk"}, work);
    if (!p) return RecordFailure("xbe_recomp could not be started.");
    int code = 0;
    if (!run.Wait(p, code)) return false;
    return code ? RecordFailure("Translating " + target.image->xbe + " failed.") : true;
}

Command CompileCommand(const Job& job) {
    fs::path include = CompilerDir() / "include";
    Command c{CompilerDir() / "clang"};
    c.insert(c.end(), std::begin(kClangFlags), std::end(kClangFlags));
    c.insert(c.end(), {"-isystem", include / "freestanding", "-I" + include.string(), "-c", job.source.filename(), "-o", job.object.filename().string() + ".tmp"});
    return c;
}

// an object is written beside its final name and moved there once whole
bool FinishJob(const Job& job, int code) {
    std::string name = job.source.filename().string();
    if (code) return RecordFailure("Compiling " + name + " failed.");
    std::error_code ec;
    fs::rename(job.object.string() + ".tmp", job.object, ec);
    if (ec) return RecordFailure("Saving the compiled " + name + " failed.");
    g_progress.bytes_done += job.bytes;
    g_progress.files_done++;
    return true;
}

// the biggest files first, as many at once as Slots allows
bool Compile(std::vector<Job>& jobs, Processes& run) {
    std::sort(jobs.begin(), jobs.end(), [](const Job& a, const Job& b) { return a.bytes > b.bytes; });
    size_t slots = Slots();
    LOGR("Game code: compiling %zu files, %zu at a time", jobs.size(), slots);
    for (const Job& job : jobs) g_progress.bytes_total += job.bytes;
    g_progress.files_total = uint32_t(jobs.size());
    g_progress.first_wave = uint32_t(std::min(slots, jobs.size()));
    g_progress.compile_start = NowMs();
    g_progress.stage = Stage::Compiling;

    std::vector<std::pair<pid_t, const Job*>> running;
    size_t next = 0;
    while (next < jobs.size() || !running.empty()) {
        for (; running.size() < slots && next < jobs.size(); next++) {
            pid_t p = run.Start(CompileCommand(jobs[next]), jobs[next].source.parent_path());
            if (!p) {
                RecordFailure("clang could not be started.");
                return run.Cancel();
            }
            running.push_back({p, &jobs[next]});
        }
        if (g_progress.cancel) return run.Cancel();
        bool any = false;
        for (size_t i = 0; i < running.size();) {
            int code = 0;
            if (!run.Ended(running[i].first, code)) {
                i++;
                continue;
            }
            any = true;
            if (!FinishJob(*running[i].second, code)) return run.Cancel();
            running.erase(running.begin() + ptrdiff_t(i));
        }
        if (!any) Sleep(20);
    }
    return true;
}

// The functions the executable overrides, listed in overrides.txt, are looked up in it first; every other call stays
// inside the library. What the library needs from the C and C++ runtimes comes from those the executable has loaded.
bool Link(const Target& target, Processes& run) {
    const Image& image = *target.image;
    fs::path library = CodeLibrary(image), tmp = library.string() + ".tmp";
    Command c{CompilerDir() / "ld.lld", "-shared", "--eh-frame-hdr", "--hash-style=gnu", "-z", "noexecstack",
              "--dynamic-list=" + (CompilerDir() / (image.exe + "_overrides.txt")).string(), "-soname", library.filename(), "-o", tmp};
    for (const std::string& name : Sources(image)) c.push_back(name + ".o");
    pid_t p = run.Start(c, WorkDir(image));
    if (!p) return RecordFailure("ld.lld could not be started.");
    int code = 0;
    if (!run.Wait(p, code)) return false;
    if (code) return RecordFailure("Linking " + library.filename().string() + " failed.");
    std::error_code ec;
    fs::rename(tmp, library, ec);  // a running game keeps the old one
    if (ec) return RecordFailure("Saving " + library.filename().string() + " failed.");
    std::ofstream(StampFile(image)) << target.stamp << "\n";
    return true;
}

bool Build(std::vector<Target>& targets) {
    Processes run;
    std::vector<Job> jobs;
    for (const Target& target : targets) {
        if (!Translate(target, run)) return false;
        AddJobs(*target.image, jobs);
    }
    if (!Compile(jobs, run)) return false;
    g_progress.stage = Stage::Linking;
    for (const Target& target : targets)
        if (!Link(target, run)) return false;
    return true;
}

// what stops a build before it starts, for the player to fix; empty when nothing does
std::string Blocker(const std::vector<Target>& targets) {
    const char* missing = "The compiler folder is missing files. Extract the whole release again, then start the game.";
    for (const char* tool : kTools)
        if (access((CompilerDir() / tool).c_str(), X_OK) != 0) return missing;
    std::error_code ec;
    for (const Target& target : targets) {
        if (target.image->config.empty()) return missing;
        fs::create_directories(WorkDir(*target.image), ec);
        if (ec) return "The game's folder cannot be written to. Move it somewhere you can write to, such as your home folder.";
    }
    fs::space_info space = fs::space(DataDir(), ec);
    if (!ec && space.available < kDiskNeeded) return "Preparing the game needs 1 GB of free space on the drive it is on.";
    return {};
}

std::string StageText() {
    switch (g_progress.stage.load()) {
        case Stage::Translating: return "Translating the game's code";
        case Stage::Compiling:
            return "Compiling the game's code, file " + std::to_string(std::min(g_progress.files_done + 1, g_progress.files_total.load())) +
                   " of " + std::to_string(g_progress.files_total);
        case Stage::Linking: return "Linking the game's code";
        default: return "Start the game now?";
    }
}

// from the rate the files compiled so far went at, once every compiler has finished one
std::string TimeLeftText() {
    if (g_progress.stage != Stage::Compiling) return {};
    uint64_t done = g_progress.bytes_done;
    if (g_progress.files_done < g_progress.first_wave || !done) return "Working out the time left";
    double left = double(NowMs() - g_progress.compile_start) * double(g_progress.bytes_total - done) / double(done);
    int minutes = int(left / 60000.0 + 0.5);
    if (minutes < 1) return "Less than a minute left";
    return "About " + std::to_string(minutes) + (minutes == 1 ? " minute left" : " minutes left");
}

float Fraction() {
    switch (g_progress.stage.load()) {
        case Stage::Translating: return 0.0f;
        case Stage::Compiling: return g_progress.bytes_total ? float(g_progress.bytes_done) / float(g_progress.bytes_total) : 0.0f;
        default: return 1.0f;
    }
}

uint64_t CompilerBytes() {
    uint64_t bytes = 0;
    std::error_code ec;
    for (auto& e : fs::recursive_directory_iterator(CompilerDir(), ec))
        if (e.is_regular_file(ec)) bytes += e.file_size(ec);
    return bytes;
}

// the game runs from the library alone; a later release brings the compiler again
void DeleteCompiler() {
    std::error_code ec;
    fs::remove_all(CompilerDir(), ec);
    if (ec) LOGE("Game code: deleting the compiler folder failed: %s", ec.message().c_str());
    else LOGR("Game code: compiler folder deleted");
}

// the last lines of logs/compile.log, where a compiler's error is
std::string CompileLogTail() {
    std::ifstream f(CompileLog(), std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    std::string all = s.str();
    constexpr size_t kTail = 1500;
    if (all.size() <= kTail) return all;
    all.erase(0, all.size() - kTail);
    return all.erase(0, all.find('\n') + 1);  // from a whole line
}

void ShowError(const std::string& text) { MessageBoxW(nullptr, host::Wide(text).c_str(), kGame.title, MB_ICONERROR); }

// The progress window. Once ready, Start or Enter or a controller's A starts the game, Exit, Escape, B or the close
// button leaves, and Space or X ticks the delete box.
class BuildWindow {
public:
    bool Open() {
        std::string title = host::Utf8(kGame.title);
        float scale = std::max(SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay()), 1.0f);
        if (!SDL_CreateWindowAndRenderer(title.c_str(), int(560 * scale), int(170 * scale), SDL_WINDOW_HIGH_PIXEL_DENSITY, &window_, &renderer_)) return false;
        SDL_SetRenderVSync(renderer_, 1);
        unit_ = std::max(SDL_GetWindowDisplayScale(window_), 1.0f);
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        if (!io.Fonts->AddFontFromFileTTF((ExeDir() / "fonts" / "DejaVuSans.ttf").c_str(), 16 * unit_)) io.Fonts->AddFontDefault();
        ImGui::StyleColorsDark();
        ImGuiStyle& st = ImGui::GetStyle();
        st.WindowBorderSize = 0;
        st.WindowRounding = 0;
        st.FrameRounding = 3;
        st.WindowPadding = ImVec2(18, 14);
        st.Colors[ImGuiCol_WindowBg] = ImVec4(0.04f, 0.043f, 0.04f, 1);
        st.Colors[ImGuiCol_FrameBg] = st.Colors[ImGuiCol_Button] = ImVec4(0.11f, 0.13f, 0.10f, 1);
        st.Colors[ImGuiCol_ButtonHovered] = st.Colors[ImGuiCol_FrameBgHovered] = ImVec4(0.20f, 0.23f, 0.18f, 1);
        st.Colors[ImGuiCol_PlotHistogram] = st.Colors[ImGuiCol_CheckMark] = ImVec4(0.57f, 0.62f, 0.51f, 1);
        st.ScaleAllSizes(unit_);
        return host::UiRendererInit(renderer_);
    }
    ~BuildWindow() {
        host::UiRendererShutdown();
        if (ImGui::GetCurrentContext()) ImGui::DestroyContext();
        if (renderer_) SDL_DestroyRenderer(renderer_);
        if (window_) SDL_DestroyWindow(window_);
    }

    // until the build ends badly or the player picks; true for Start
    bool Run(const std::atomic<bool>& done, const bool& ok) {
        uint64_t bytes = 0;
        for (;;) {
            bool ready = g_progress.stage == Stage::Ready, start = false, leave = false, tick = false;
            if (done && !ok) return false;
            if (ready && !bytes) {
                bytes = CompilerBytes();
                SDL_FlashWindow(window_, SDL_FLASH_BRIEFLY);
            }
            SDL_PumpEvents();
            SDL_Event e;
            while (SDL_PeepEvents(&e, 1, SDL_GETEVENT, SDL_EVENT_FIRST, Uint32(SDL_EVENT_JOYSTICK_AXIS_MOTION - 1)) == 1) {
                host::UiEvent(e);
                if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                    if (ready) leave = true;
                    else if (!g_progress.cancel && MessageBoxW(nullptr, L"Stop preparing the game? What is done so far is kept, and the next start carries on.",
                                                               kGame.title, MB_YESNO | MB_ICONQUESTION) == IDYES)
                        g_progress.cancel = true;
                }
                if (ready && e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                    int vk = host::VirtualKey(e.key);
                    start |= vk == VK_RETURN;
                    leave |= vk == VK_ESCAPE;
                    tick |= vk == VK_SPACE;
                }
            }
            uint16_t now = input::HeldOnAnyController(), pressed = uint16_t(now & ~held_);
            held_ = now;
            if (ready) {
                start |= (pressed & 0x1000) != 0;
                leave |= (pressed & 0x2000) != 0;
                tick |= (pressed & 0x4000) != 0;
            }
            if (tick) delete_ = !delete_;
            Draw(ready, bytes, start, leave);
            if (start || leave) {
                if (delete_) DeleteCompiler();
                return start;
            }
            SDL_Delay(15);
        }
    }

private:
    void Draw(bool ready, uint64_t bytes, bool& start, bool& leave) {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window_, &w, &h);
        host::UiSize(w, h);
        host::UiNewFrame();
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImVec2(float(w), float(h)));
        ImGui::Begin("build", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
        const ImVec4 dim(0.57f, 0.60f, 0.54f, 1);
        ImGui::TextUnformatted(ready ? "The game is ready." : "Preparing the game for this PC. This only happens once.");
        ImGui::TextColored(dim, "%s", StageText().c_str());
        ImGui::Dummy(ImVec2(0, 3 * unit_));
        ImGui::ProgressBar(Fraction(), ImVec2(-1, 12 * unit_), "");
        ImGui::Dummy(ImVec2(0, 3 * unit_));
        if (ready) {
            std::string label = "Delete the compiler files, " + std::to_string(bytes >> 20) + " MB (X)";
            ImGui::Checkbox(label.c_str(), &delete_);
            ImVec2 size(95 * unit_, 28 * unit_);
            ImGui::SameLine(float(w) - 2 * size.x - 28 * unit_);
            start |= ImGui::Button("Start (A)", size);
            ImGui::SameLine(0, 8 * unit_);
            leave |= ImGui::Button("Exit (B)", size);
        } else {
            ImGui::TextColored(dim, "%d%%", int(Fraction() * 100.0f));
            std::string left = TimeLeftText();
            ImGui::SameLine(float(w) - ImGui::CalcTextSize(left.c_str()).x - 18 * unit_);
            ImGui::TextColored(dim, "%s", left.c_str());
        }
        ImGui::End();
        ImGui::Render();
        SDL_SetRenderDrawColor(renderer_, 10, 11, 10, 255);
        SDL_RenderClear(renderer_);
        host::UiRendererDraw(renderer_);
        SDL_RenderPresent(renderer_);
    }

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    float unit_ = 1;
    uint16_t held_ = 0;
    bool delete_ = false;
};

// the build on its own thread, the window on this one; false when it failed, the player stopped it, or chose Exit
bool BuildWithWindow(std::vector<Target>& targets) {
    if (std::string blocker = Blocker(targets); !blocker.empty()) {
        ShowError(blocker);
        return false;
    }
    SDL_DisableScreenSaver();  // no sleep while it works
    input::Init();
    std::atomic<bool> done = false;
    bool ok = false, start = false;
    {
        BuildWindow window;
        bool open = window.Open();
        if (!open) LOGE("Game code: no window for the progress: %s", SDL_GetError());
        std::thread worker([&] {
            ok = Build(targets);
            if (ok) g_progress.stage = Stage::Ready;
            done = true;
        });
        start = open ? window.Run(done, ok) : true;
        worker.join();
    }
    SDL_EnableScreenSaver();
    if (!ok && !g_progress.cancel) {
        std::string text = "Preparing the game failed. " + g_failure;
        if (std::string tail = CompileLogTail(); !tail.empty()) text += "\n\nThe last lines of the log:\n\n" + tail;
        ShowError(text + "\n\nThe full details are in logs/compile.log.");
    }
    return ok && start;
}

// a line for the program that started the setup step
void Say(const std::string& text) {
    std::printf("%s\n", text.c_str());
    std::fflush(stdout);
}

// false when it failed, with the reason the last thing said
bool BuildWithLines(std::vector<Target>& targets) {
    if (std::string blocker = Blocker(targets); !blocker.empty()) {
        Say(blocker);
        return false;
    }
    std::atomic<bool> done = false;
    bool ok = false;
    std::thread worker([&] {
        ok = Build(targets);
        done = true;
    });
    std::string last;
    while (!done) {
        // the last step is not the whole bar: 1 says it is over
        char line[200];
        std::snprintf(line, sizeof line, "progress %.2f %s", double(Fraction()) * 0.98, StageText().c_str());
        if (line != last && g_progress.stage != Stage::Ready) Say(last = line);
        Sleep(250);
    }
    worker.join();
    if (ok) return true;
    if (std::string tail = CompileLogTail(); !tail.empty()) Say(tail);
    Say("Preparing the game failed. " + g_failure);
    return false;
}

// one build at a time: a second copy of the game started meanwhile waits for it, then finds the library current
class BuildLock {
public:
    BuildLock() : file_(open((DataDir() / "logs" / "build.lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644)) {
        if (file_ >= 0) flock(file_, LOCK_EX);
    }
    ~BuildLock() {
        if (file_ >= 0) close(file_);
    }

private:
    int file_;
};

}  // namespace

int PrepareOnly() {
    GameFiles game;
    if (std::wstring refused; !FindGame(game, &refused)) {
        Say("wrong-input game " + host::Utf8(refused));
        return 2;
    }
    BuildLock lock;
    std::vector<Image> images = Images();
    std::vector<Target> stale = StaleTargets(game, images);
    if (stale.empty()) {
        Say("progress 1 Already built");
        return 0;
    }
    std::error_code ec;  // a build cut short must not look finished
    for (const Target& target : stale) fs::remove(StampFile(*target.image), ec);
    if (!BuildWithLines(stale)) return 1;
    if (DataDir() != ExeDir()) fs::remove_all(CacheDir(L"build"), ec);
    Say("progress 1 Ready to play");
    return 0;
}

bool PrepareGameCode(const GameFiles& game) {
    std::vector<Image> images = Images();
    {
        BuildLock lock;
        std::vector<Target> stale = StaleTargets(game, images);
        for (const Target& target : stale) LOGR("Game code: building %s.so", target.image->exe.c_str());
        if (!stale.empty() && !BuildWithWindow(stale)) return false;
    }
    for (const Image& image : images)
        if (image.xbe == IMAGE_XBE && dispatch::Load(CodeLibrary(image))) return true;
    ShowError("The game's code could not be loaded, see the log in the logs folder.");
    return false;
}

}  // namespace app
