#pragma once
// The few Windows names the shared runtime uses, for the native Linux build: types, message and key numbers, and small
// services over POSIX and SDL (src/win32.cpp). What differs more has a file of its own in src.
#include <strings.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwchar>

using BOOL = int;
using BYTE = uint8_t;
using WORD = uint16_t;
using DWORD = uint32_t;
using UINT = unsigned int;
using UINT32 = uint32_t;
using LONG = int32_t;
using ULONGLONG = uint64_t;
using HRESULT = int32_t;
using HANDLE = void*;
using HWND = void*;
using WPARAM = uintptr_t;
using LPARAM = intptr_t;
struct RECT {
    LONG left, top, right, bottom;
};
struct SYSTEMTIME {
    WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds;
};

#define TRUE 1
#define FALSE 0
#define MAX_PATH 4096
#define S_OK 0
#define E_FAIL int32_t(0x80004005)
#define SUCCEEDED(hr) (int32_t(hr) >= 0)
#define FAILED(hr) (int32_t(hr) < 0)
#define LOWORD(v) uint16_t(uintptr_t(v) & 0xFFFF)
#define HIWORD(v) uint16_t((uintptr_t(v) >> 16) & 0xFFFF)

// window messages, which main.cpp makes from SDL's events for GameInfo::message
enum : uint32_t {
    WM_KILLFOCUS = 0x0008,
    WM_CLOSE = 0x0010,
    WM_INPUT = 0x00FF,  // here wp and lp are how far the mouse went
    WM_KEYDOWN = 0x0100,
    WM_KEYUP = 0x0101,
    WM_SYSKEYDOWN = 0x0104,
    WM_SYSKEYUP = 0x0105,
    WM_TIMER = 0x0113,
    WM_LBUTTONDOWN = 0x0201,
    WM_LBUTTONUP = 0x0202,
    WM_RBUTTONDOWN = 0x0204,
    WM_RBUTTONUP = 0x0205,
    WM_MBUTTONDOWN = 0x0207,
    WM_MBUTTONUP = 0x0208,
    WM_MOUSEWHEEL = 0x020A,
    WM_XBUTTONDOWN = 0x020B,
    WM_XBUTTONUP = 0x020C,
};
#define KF_REPEAT 0x4000
#define XBUTTON1 1
#define XBUTTON2 2
#define GET_XBUTTON_WPARAM(wp) HIWORD(wp)
#define GET_WHEEL_DELTA_WPARAM(wp) int16_t(HIWORD(wp))

enum : int {
    VK_BACK = 0x08, VK_TAB = 0x09, VK_RETURN = 0x0D, VK_SHIFT = 0x10, VK_CONTROL = 0x11, VK_MENU = 0x12, VK_ESCAPE = 0x1B,
    VK_SPACE = 0x20, VK_LEFT = 0x25, VK_UP = 0x26, VK_RIGHT = 0x27, VK_DOWN = 0x28,
    VK_F1 = 0x70, VK_F2, VK_F3, VK_F4, VK_F5, VK_F6, VK_F7, VK_F8, VK_F9, VK_F10, VK_F11, VK_F12,
};

#define MB_OK 0x0
#define MB_YESNO 0x4
#define MB_ICONERROR 0x10
#define MB_ICONQUESTION 0x20
#define MB_ICONWARNING 0x30
#define MB_DEFBUTTON2 0x100
#define MB_TOPMOST 0x40000
#define IDOK 1
#define IDYES 6
#define IDNO 7
int MessageBoxW(HWND owner, const wchar_t* text, const wchar_t* title, uint32_t flags);

uint64_t GetTickCount64();
void Sleep(uint32_t ms);
void GetLocalTime(SYSTEMTIME* t);
inline uint32_t GetCurrentProcessId() { return uint32_t(getpid()); }
uint32_t GetModuleFileNameW(void*, wchar_t* out, uint32_t size);

BOOL GetClientRect(HWND, RECT* r);  // in pixels
BOOL IsIconic(HWND);
HWND GetForegroundWindow();  // the game's window or null
BOOL PostMessageW(HWND, uint32_t msg, WPARAM, LPARAM);  // WM_CLOSE alone

#define MOVEFILE_REPLACE_EXISTING 1
#define MOVEFILE_WRITE_THROUGH 8
BOOL MoveFileExW(const char* from, const char* to, uint32_t flags);
inline BOOL DeleteFileW(const char* path) { return unlink(path) == 0; }
FILE* _wfopen(const char* path, const wchar_t* mode);
inline int _fseeki64(FILE* f, int64_t at, int from) { return fseeko(f, at, from); }
inline int64_t _ftelli64(FILE* f) { return ftello(f); }

inline int _stricmp(const char* a, const char* b) { return strcasecmp(a, b); }
int _wcsicmp(const char* a, const wchar_t* b);  // a path's own characters
inline int _putenv_s(const char* name, const char* value) { return *value ? setenv(name, value, 1) : unsetenv(name); }
#define __debugbreak() ((void)0)  // an abort follows, whose handler writes the log
