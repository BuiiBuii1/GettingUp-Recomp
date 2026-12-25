// A title may start itself again between the front end and a level. The old process keeps its window up until the new one
// has shown its first frames and says so through a pipe; the Windows side is app/handover.cpp and kernel::Relaunch.
#include <SDL3/SDL.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <string>
#include <vector>

#include "app/app.h"
#include "core/input.h"
#include "core/log.h"
#include "host.h"
#include "kernel/kernel.h"

extern char** environ;

namespace host {
extern std::vector<std::string> g_args;
}
namespace xnet {
void CloseSockets();
}

namespace app {

namespace {
constexpr char kPipe[] = "XBE_HANDOVER";
int g_ready = -1;
std::atomic<bool> g_handing{false};
}  // namespace

bool StartHandover() {
    const char* fd = std::getenv(kPipe);
    if (!fd) return false;
    g_ready = std::atoi(fd);
    unsetenv(kPipe);
    g_handing = fcntl(g_ready, F_SETFD, FD_CLOEXEC) == 0;
    if (g_handing) LOGI("handover: the previous instance waits for the first frames");
    return g_handing;
}

bool HandingOver() { return g_handing; }

void FinishHandover() {
    if (!g_handing.exchange(false)) return;
    OpenGameWindow(true);
    char shown = 1;
    if (write(g_ready, &shown, 1) != 1) LOGW("handover: the previous instance is gone");
    close(g_ready);
}

}  // namespace app

namespace kernel {

extern std::atomic<bool> g_relaunching;

void Relaunch(const char* exe) {
    logx::Flush();
    std::string path = (app::ExeDir() / exe).string();
    std::vector<std::string> args{path};
    for (size_t i = 0; i < host::g_args.size(); i++) {
        const std::string& a = host::g_args[i];
        if (a.rfind("--window=", 0) != 0 && a != "--relaunched") args.push_back(a);
    }
    args.push_back("--relaunched");
    // where the window is, so the next one opens on the same monitor
    int x = 0, y = 0;
    host::OnMain([&] { SDL_GetWindowPosition(host::Window(), &x, &y); });
    args.push_back("--window=" + std::to_string(x) + "," + std::to_string(y));
    // this process lives on through the handover: the new one binds the same ports
    xnet::CloseSockets();
    input::KeepPortsForRelaunch();

    int ends[2] = {-1, -1};
    if (pipe(ends) != 0) LOGE("relaunch: no pipe (%d)", errno);
    setenv("XBE_HANDOVER", std::to_string(ends[1]).c_str(), 1);
    std::vector<char*> argv;
    for (std::string& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    g_relaunching = true;
    pid_t child = fork();
    if (child == 0) {
        // the new process gets the pipe's end and none of what this one has open
        syscall(SYS_close_range, 3u, ~0u, 4u);  // CLOSE_RANGE_CLOEXEC
        fcntl(ends[1], F_SETFD, 0);
        execve(path.c_str(), argv.data(), environ);
        _exit(127);
    }
    close(ends[1]);
    if (child < 0) LOGE("relaunch: cannot start %s (%d)", path.c_str(), errno);
    // the byte, or the end of a process that never got there
    pollfd p{ends[0], POLLIN, 0};
    while (child > 0 && poll(&p, 1, 15000) < 0 && errno == EINTR) {}
    std::_Exit(0);
}

}  // namespace kernel
