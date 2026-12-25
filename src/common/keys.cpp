#include "common/keys.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <array>

namespace keys {

// one to four are the keys the game's own PC texts name for the directional pad
const ActionInfo kInfo[kActions] = {
    {"key_forward", "Move forward", "W"},
    {"key_backward", "Move back", "S"},
    {"key_left", "Move left", "A"},
    {"key_right", "Move right", "D"},
    {"key_jump", "Jump", "Space"},
    {"key_use", "Use, pick up, evade", "E"},
    {"key_punch", "Punch, paint", "Mouse Left"},
    {"key_kick", "Kick, throw", "Mouse Right"},
    {"key_block", "Block, sneak, lock on", "Shift"},
    {"key_graffiti", "Graffiti mode", "Ctrl"},
    {"key_inventory", "Inventory", "Tab"},
    {"key_intuition", "Intuition", "Q"},
    {"key_up", "Larger, up", "1|Up|Wheel Up"},
    {"key_previous", "Previous piece, left", "2|Left"},
    {"key_down", "Smaller, down", "3|Down|Wheel Down"},
    {"key_next", "Next piece, right", "4|Right"},
    {"key_camera", "Reset camera", "C"},
    {"key_left_stick", "Left stick press", "V"},
    {"key_pause", "Pause", "Return|P"},
    {"key_back", "Back button", "Backspace"},
};

namespace {

struct Known {
    const char* name;
    int virtual_key;
};
// names as RecompLauncher writes them; Named's first
constexpr Known kKnown[] = {
    {"Mouse Left", 0}, {"Mouse Right", 0}, {"Mouse Middle", 0}, {"Mouse 4", 0}, {"Mouse 5", 0}, {"Wheel Up", 0}, {"Wheel Down", 0},
    {"Return", VK_RETURN}, {"Backspace", VK_BACK}, {"X", 'X'}, {"Y", 'Y'},
    {"A", 'A'}, {"B", 'B'}, {"C", 'C'}, {"D", 'D'}, {"E", 'E'}, {"F", 'F'}, {"G", 'G'}, {"H", 'H'}, {"I", 'I'}, {"J", 'J'},
    {"K", 'K'}, {"L", 'L'}, {"M", 'M'}, {"N", 'N'}, {"O", 'O'}, {"P", 'P'}, {"Q", 'Q'}, {"R", 'R'}, {"S", 'S'}, {"T", 'T'},
    {"U", 'U'}, {"V", 'V'}, {"W", 'W'}, {"Z", 'Z'},
    {"0", '0'}, {"1", '1'}, {"2", '2'}, {"3", '3'}, {"4", '4'}, {"5", '5'}, {"6", '6'}, {"7", '7'}, {"8", '8'}, {"9", '9'},
    {"F1", VK_F1}, {"F2", VK_F2}, {"F4", VK_F4}, {"F5", VK_F5}, {"F6", VK_F6}, {"F7", VK_F7}, {"F8", VK_F8}, {"F9", VK_F9},
    {"F10", VK_F10}, {"F11", VK_F11}, {"F12", VK_F12},
    {"Space", VK_SPACE}, {"Tab", VK_TAB}, {"Shift", VK_SHIFT}, {"Ctrl", VK_CONTROL}, {"Alt", VK_MENU},
    {"Up", VK_UP}, {"Down", VK_DOWN}, {"Left", VK_LEFT}, {"Right", VK_RIGHT},
};
static_assert(std::size(kKnown) <= size_t(kCount));

std::vector<int> Parse(const std::string& text) {
    std::vector<int> keys;
    for (size_t at = 0; at <= text.size() && keys.size() < kMostKeys;) {
        size_t end = std::min(text.find('|', at), text.size());
        int key = FromName(text.substr(at, end - at));
        if (key >= 0 && std::find(keys.begin(), keys.end(), key) == keys.end()) keys.push_back(key);
        at = end + 1;
    }
    return keys;
}

std::array<std::vector<int>, kActions>& Table() {
    static std::array<std::vector<int>, kActions> table = [] {
        std::array<std::vector<int>, kActions> t;
        for (int i = 0; i < kActions; i++) t[i] = Parse(kInfo[i].defaults);
        return t;
    }();
    return table;
}

}  // namespace

int FromName(const std::string& name) {
    for (size_t i = 0; i < std::size(kKnown); i++)
        if (!_stricmp(name.c_str(), kKnown[i].name)) return int(i);
    if (!_stricmp(name.c_str(), "Enter")) return kEnter;
    return -1;
}
int FromWindows(int virtual_key) {
    for (size_t i = kWheelDown + 1; i < std::size(kKnown); i++)
        if (kKnown[i].virtual_key == virtual_key) return int(i);
    return -1;
}
const char* Name(int key) { return key >= 0 && size_t(key) < std::size(kKnown) ? kKnown[key].name : ""; }

const std::vector<int>& Bound(Action action) { return Table()[action]; }
void Bind(Action action, std::vector<int> keys) { Table()[action] = std::move(keys); }
void Defaults() {
    for (int i = 0; i < kActions; i++) Table()[i] = Parse(kInfo[i].defaults);
}

std::string Text(Action action) {
    std::string text;
    for (int key : Bound(action)) text += (text.empty() ? "" : "|") + std::string(Name(key));
    return text;
}

void Load(const toml::table& t) {
    for (int i = 0; i < kActions; i++)
        if (auto text = t[kInfo[i].key].value<std::string>()) Table()[i] = Parse(*text);
}
void Save(toml::table& t) {
    for (int i = 0; i < kActions; i++) t.insert_or_assign(kInfo[i].key, Text(Action(i)));
}

}  // namespace keys
