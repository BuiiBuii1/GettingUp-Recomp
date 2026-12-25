#pragma once
#include <cstdint>

// the game's own options, kept in settings.toml beside the runtime's and set in the launcher
namespace options {

inline bool widescreen = true;       // draw the 3D view for the screen's shape instead of stretching a 4:3 one
inline bool hud_fix = true;          // the HUD, menus and text in their own shape
inline bool movie_fix = true;        // movies in their own shape, their black bars cropped
inline bool skip_intros = false;     // the five clips before the title screen
inline bool fps_counter = false;
inline uint32_t button_prompts = 0;  // PromptSet
inline bool vibration = true;
inline bool keyboard_mouse = true;
inline uint32_t mouse_sensitivity = 100;  // percent
inline bool discord = true;          // the level and rep on Discord
inline bool custom_songs = true;     // the custom folder: the player's own songs on the iPod
inline uint32_t fov = 65;            // defaultfov, degrees
inline uint32_t camera_distance = 100;
inline uint32_t brightness = 100;    // percent

enum PromptSet : uint32_t { kPromptsAuto, kPromptsXbox, kPromptsPs4, kPromptsPs5, kPromptsOriginal, kPromptsKeyboard };

// any thread: the shape the frame is shown at
float FrameAspect();

}  // namespace options
