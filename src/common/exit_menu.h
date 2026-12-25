#pragma once
#include <cstdint>
#include <string>

#include "core/input.h"

// Leaving the game: Back held for a moment, or Esc, stops it behind a menu. The console had nothing of the kind, there
// one switched it off.
namespace exit_menu {

void LoadFonts(void* hwnd);  // GameInfo::window
bool Message(void* hwnd, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result);
void Pad(int port, input::Pad& pad);  // sees each polled pad first, and keeps it from the game while the menu is up
void Draw();                          // in the ImGui frame
bool FrontEnd();                      // the game's menus, not a level
bool Up();                            // any thread: the game stands still
void Opened(const std::string& name);  // a file the game opens: tells the front end from a level
void MovieFrame();                    // a movie is on, no hint over it

}  // namespace exit_menu
