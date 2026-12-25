#pragma once
// Winsock's names over BSD sockets, for xdk/xnet.cpp. Errors come back under Winsock's numbers, which the title expects.
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <windows.h>

using SOCKET = int;
constexpr SOCKET INVALID_SOCKET = -1;
#define SOCKET_ERROR (-1)
using u_long = unsigned long;
struct WSADATA {
    int unused;
};
#define MAKEWORD(a, b) uint16_t((a) | ((b) << 8))
inline int WSAStartup(uint16_t, WSADATA*) { return 0; }
inline int closesocket(SOCKET s) { return ::close(s); }

enum : int {
    WSAEINTR = 10004, WSAEACCES = 10013, WSAEFAULT = 10014, WSAEINVAL = 10022, WSAEMFILE = 10024, WSAEWOULDBLOCK = 10035,
    WSAEINPROGRESS = 10036, WSAEALREADY = 10037, WSAENOTSOCK = 10038, WSAEDESTADDRREQ = 10039, WSAEMSGSIZE = 10040,
    WSAEPROTOTYPE = 10041, WSAENOPROTOOPT = 10042, WSAEPROTONOSUPPORT = 10043, WSAESOCKTNOSUPPORT = 10044,
    WSAEOPNOTSUPP = 10045, WSAEAFNOSUPPORT = 10047, WSAEADDRINUSE = 10048, WSAEADDRNOTAVAIL = 10049, WSAENETDOWN = 10050,
    WSAENETUNREACH = 10051, WSAECONNABORTED = 10053, WSAECONNRESET = 10054, WSAENOBUFS = 10055, WSAEISCONN = 10056,
    WSAENOTCONN = 10057, WSAESHUTDOWN = 10058, WSAETIMEDOUT = 10060, WSAECONNREFUSED = 10061, WSAEHOSTUNREACH = 10065,
    WSANOTINITIALISED = 10093, WSAHOST_NOT_FOUND = 11001,
};
int WsaError(int e);  // an errno under its Winsock number
inline int WSAGetLastError() { return WsaError(errno); }

// the title's own numbers for these, which are Winsock's
#undef FIONBIO
#undef FIONREAD
#define FIONBIO 0x8004667Eu
#define FIONREAD 0x4004667Fu
inline int ioctlsocket(SOCKET s, long command, u_long* v) {
    int n = int(*v), done;
    if (uint32_t(command) == FIONBIO) done = ::ioctl(s, 0x5421, &n);
    else if (uint32_t(command) == FIONREAD) done = ::ioctl(s, 0x541B, &n);
    else return errno = EINVAL, -1;
    *v = u_long(n);
    return done;
}
void HostOption(int& level, int& name);  // Winsock's level and option to this system's
inline int WsSetOption(SOCKET s, int level, int name, const void* v, socklen_t len) {
    HostOption(level, name);
    return ::setsockopt(s, level, name, v, len);
}
inline int WsGetOption(SOCKET s, int level, int name, void* v, socklen_t* len) {
    HostOption(level, name);
    return ::getsockopt(s, level, name, v, len);
}

#define WSA_IO_PENDING 997
#define WSA_IO_INCOMPLETE 996
#define WSA_OPERATION_ABORTED 995
