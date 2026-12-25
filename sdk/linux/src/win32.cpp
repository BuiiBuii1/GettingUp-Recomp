// the services behind linux/include/windows.h and winsock2.h
#include <winsock2.h>
#include <windows.h>

#include <chrono>
#include <ctime>
#include <filesystem>
#include <string>
#include <thread>

#include "host.h"

uint64_t GetTickCount64() {
    using namespace std::chrono;
    return uint64_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}
void Sleep(uint32_t ms) {
    if (ms) std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    else std::this_thread::yield();
}
void GetLocalTime(SYSTEMTIME* t) {
    timespec now{};
    clock_gettime(CLOCK_REALTIME, &now);
    tm l{};
    localtime_r(&now.tv_sec, &l);
    *t = {WORD(l.tm_year + 1900), WORD(l.tm_mon + 1), WORD(l.tm_wday), WORD(l.tm_mday), WORD(l.tm_hour), WORD(l.tm_min), WORD(l.tm_sec),
          WORD(now.tv_nsec / 1000000)};
}
uint32_t GetModuleFileNameW(void*, wchar_t* out, uint32_t size) {
    std::error_code ec;
    std::wstring path = std::filesystem::read_symlink("/proc/self/exe", ec).wstring();
    if (path.size() >= size) path.resize(size - 1);
    std::wmemcpy(out, path.c_str(), path.size() + 1);
    return uint32_t(path.size());
}
BOOL MoveFileExW(const char* from, const char* to, uint32_t) { return std::rename(from, to) == 0; }
FILE* _wfopen(const char* path, const wchar_t* mode) { return std::fopen(path, host::Utf8(mode).c_str()); }
int _wcsicmp(const char* a, const wchar_t* b) { return strcasecmp(a, host::Utf8(b).c_str()); }

int WsaError(int e) {
    switch (e) {
        case 0: return 0;
        case EINTR: return WSAEINTR;
        case EACCES:
        case EPERM: return WSAEACCES;
        case EFAULT: return WSAEFAULT;
        case EINVAL: return WSAEINVAL;
        case EMFILE: return WSAEMFILE;
        case EAGAIN:
        case EINPROGRESS: return WSAEWOULDBLOCK;  // a connect under way says so there
        case EALREADY: return WSAEALREADY;
        case EBADF:
        case ENOTSOCK: return WSAENOTSOCK;
        case EDESTADDRREQ: return WSAEDESTADDRREQ;
        case EMSGSIZE: return WSAEMSGSIZE;
        case ENOPROTOOPT: return WSAENOPROTOOPT;
        case EPROTONOSUPPORT: return WSAEPROTONOSUPPORT;
        case EOPNOTSUPP: return WSAEOPNOTSUPP;
        case EAFNOSUPPORT: return WSAEAFNOSUPPORT;
        case EADDRINUSE: return WSAEADDRINUSE;
        case EADDRNOTAVAIL: return WSAEADDRNOTAVAIL;
        case ENETDOWN: return WSAENETDOWN;
        case ENETUNREACH: return WSAENETUNREACH;
        case ECONNABORTED: return WSAECONNABORTED;
        case EPIPE:
        case ECONNREFUSED: return e == EPIPE ? WSAECONNABORTED : WSAECONNREFUSED;
        case ECONNRESET: return WSAECONNRESET;
        case ENOBUFS: return WSAENOBUFS;
        case EISCONN: return WSAEISCONN;
        case ENOTCONN: return WSAENOTCONN;
        case ETIMEDOUT: return WSAETIMEDOUT;
        case EHOSTUNREACH: return WSAEHOSTUNREACH;
        default: return WSAEINVAL;
    }
}

void HostOption(int& level, int& name) {
    if (level != 0xFFFF) return;
    level = SOL_SOCKET;
    switch (name) {
        case 0x0004: name = SO_REUSEADDR; break;
        case 0x0008: name = SO_KEEPALIVE; break;
        case 0x0020: name = SO_BROADCAST; break;
        case 0x0080: name = SO_LINGER; break;
        case 0x1001: name = SO_SNDBUF; break;
        case 0x1002: name = SO_RCVBUF; break;
        case 0x1007: name = SO_ERROR; break;
        case 0x1008: name = SO_TYPE; break;
        default: name = -1; break;  // refused; the timeouts are another type here
    }
}
