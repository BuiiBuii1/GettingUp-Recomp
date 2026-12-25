#pragma once
#include <cstdint>
#include <filesystem>

#include "core/input.h"

// Keyboard and mouse as player 1's controller, beside a real one. The mouse turns the camera itself (game/hooks.cpp), not
// through a stick.
namespace keyboard {

void Load(const void* table);  // GameInfo::load and save: the keys, "key_jump" = 'Space'
void Save(void* table);
void Window(void* hwnd);
bool Message(void* hwnd, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result);
void Pad(int port, input::Pad& pad);  // after the exit menu took its share
bool Active();                        // used last, for the prompts; any thread

// what the mouse moved since the last call, in radians; false while a controller has the camera
bool Look(float& yaw, float& pitch);

// pictures of the keys as they are set, made when they change; empty when that fails
const std::filesystem::path& Prompts();

}  // namespace keyboard
