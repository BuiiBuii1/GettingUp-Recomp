# Marc Ecko's Getting Up - XBE Recomp

An unofficial native PC port of the original Xbox version of Marc Ecko's Getting Up, with extended graphics options and other enhancements.

This port was created using the [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp) tool.

> [!NOTE]
> This project does not include any game assets. You must provide the files from your own legally acquired copy of the game to install or build.

## Installation

1. Download `GettingUp.zip` from [Releases](https://github.com/BuiiBuii1/GettingUp-Recomp/releases) and unpack it into a folder of its own.
2. Run `GettingUpLauncher.exe` and choose your copy of the game: a disc image (`.iso`), or a folder with the extracted files. The launcher checks it and puts it in place.
3. The game is then prepared for your PC. This happens once and can take a few minutes.

Change settings and start the game from the launcher. Settings are kept in `settings.toml` beside it. You can also put the game files into the `assets` folder yourself and run `GettingUp.exe`.
### Linux (beta)

`GettingUp-x86_64.AppImage` runs on desktop Linux and `GettingUp-Linux.tar.gz` also on Steam Deck, both through Wine or Proton. See [its instructions](linux/README-Linux.md).

## Features

### Display
- True widescreen, with the HUD, menus and messages in their real shape.
- Any resolution, high frame rates, VSync, HDR output and brightness.

### Graphics
- Render resolution up to 300%, texture filtering, replacement textures.
- Direct3D 12, Direct3D 11 and Vulkan.

### Controller
Supports Xbox, PlayStation and Switch controllers, with hot plugging and rumble. The first controller to press a button is player 1, and it keeps its place when it drops out for a moment.

Button prompts for current Xbox, PS4 and PS5 controllers. They follow the controller in use, or can be chosen in the launcher.

### Your Own iPod Songs
On the launcher's iPod page, replace any song on the game's iPod with your own MP3, FLAC, WAV, M4A or WMA file and give it a title and artist. Songs are converted to the game's format (128 kbit/s WMA) into a `custom` folder. The game's own files are never changed: restore one song or all of them at any time, or switch your songs off.

- The first five songs are on the iPod from the start, the others once they are found in the game.
- Songs that also play in levels are replaced there too.

### General
- Discord status: shows the level you are on, your health, skills and rep, and the time played while Discord is running. It can be switched off on the launcher's Game page.
- Exit menu: hold View (Share, Create) for a moment or press Esc. The game stops while it is open.
- Skip the startup logos, field of view, camera distance, FPS counter.
- Back up saves from the launcher.

### Miscellaneous
- **Boot Splash** - Place a `splash.png` (or `.bmp`) beside the exe to display a splash screen at launch.

## System Requirements

### Minimum
- **OS**
  - Windows 10 64-bit
- **GPU** with support for Direct3D 12, Direct3D 11 or Vulkan 1.3

## Building

### 1. Clone the Repository
Clone this repository using [Git](https://git-scm.com/).

### 2. Add the Required Game Files
Place your extracted game data files in the `assets` folder. `default.xbe` must be there, with the game's folders beside it.

### 3. Install Dependencies
Install Visual Studio 2022 with **Desktop development with C++**, **C++ Clang tools for Windows** and **C++ CMake tools for Windows** (`build.bat` offers to add the last two).

### 4. Build the Project
Run `build.bat`. The first build recompiles the game and takes a while. The exe is written to `out\build\release`.

## Credits

- [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp), the recompiler and runtime this is built on, by TGP482 (MIT License). `sdk/` is a copy of commit `87fae9b` that includes fixes for this game.
- [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) for the overridable function layout and instruction hooks.
- [Zydis](https://github.com/zyantific/zydis) for decoding x86 instructions, [toml++](https://github.com/marzer/tomlplusplus) for the configs, [Dear ImGui](https://github.com/ocornut/imgui) for the settings overlay and [SDL](https://github.com/libsdl-org/SDL) for the window, input and controllers.
