#pragma once
#include <string>
#include <vector>

#include <toml++/toml.hpp>

// the keys and what they do, for the game and the launcher
namespace keys {

enum Action {
    kForward, kBackward, kLeft, kRight, kJump, kUse, kPunch, kKick, kBlock, kGraffiti, kInventory, kIntuition,
    kOne, kTwo, kThree, kFour, kCamera, kLeftStick, kPause, kBack, kActions
};
struct ActionInfo {
    const char* key;       // in settings.toml
    const char* label;
    const char* defaults;  // names joined by |
};
extern const ActionInfo kInfo[kActions];
constexpr size_t kMostKeys = 3;  // for one action

// the ones the code names, in the order of the table in keys.cpp
enum Named { kMouseLeft, kMouseRight, kMouseMiddle, kMouse4, kMouse5, kWheelUp, kWheelDown, kEnter, kBackspace, kX, kY };
constexpr int kCount = 80;

int FromName(const std::string& name);  // -1 for none
int FromWindows(int virtual_key);       // -1 for a key the game does not take
const char* Name(int key);              // empty past the last
inline bool IsMouse(int key) { return key <= kWheelDown; }

const std::vector<int>& Bound(Action action);
void Bind(Action action, std::vector<int> keys);
void Defaults();
std::string Text(Action action);  // as the file has it
void Load(const toml::table& t);
void Save(toml::table& t);

}  // namespace keys
