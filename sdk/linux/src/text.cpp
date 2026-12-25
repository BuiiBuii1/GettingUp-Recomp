#include <pthread.h>

#include <string>

#include "host.h"

namespace host {

std::string Utf8(const std::wstring& w) {
    std::string s;
    for (wchar_t wc : w) {
        uint32_t c = uint32_t(wc);
        if (c < 0x80) s += char(c);
        else if (c < 0x800) s += {char(0xC0 | c >> 6), char(0x80 | (c & 63))};
        else if (c < 0x10000) s += {char(0xE0 | c >> 12), char(0x80 | ((c >> 6) & 63)), char(0x80 | (c & 63))};
        else s += {char(0xF0 | c >> 18), char(0x80 | ((c >> 12) & 63)), char(0x80 | ((c >> 6) & 63)), char(0x80 | (c & 63))};
    }
    return s;
}

std::wstring Wide(const std::string& s) {
    std::wstring w;
    for (size_t i = 0; i < s.size();) {
        uint8_t b = uint8_t(s[i++]);
        int more = b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : b >= 0xC0 ? 1 : 0;
        uint32_t c = more == 3 ? b & 7 : more == 2 ? b & 15 : more == 1 ? b & 31 : b;
        for (; more && i < s.size() && (uint8_t(s[i]) & 0xC0) == 0x80; more--) c = c << 6 | (uint8_t(s[i++]) & 63);
        w += wchar_t(c);
    }
    return w;
}

void NameThread(const char* name) {
    char n[16] = {};
    for (int i = 0; i < 15 && name[i]; i++) n[i] = name[i];
    pthread_setname_np(pthread_self(), n);
}

}  // namespace host
