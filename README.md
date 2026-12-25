# Marc Ecko's Getting Up - PC Port

Play the original Xbox version of **Marc Ecko's Getting Up: Contents Under Pressure** on a modern PC: true widescreen, high frame rates, current controllers, keyboard and mouse, and your own music on the in-game iPod.

It is not an emulator. The Xbox game's code is recompiled into a program for your PC with [Xbox XBE Recomp](https://github.com/TGP482/XboxXBERecomp).

### [Download the latest version](https://github.com/BuiiBuii1/GettingUp-Recomp/releases/latest)

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

> [!IMPORTANT]
> **You need your own copy of the original Xbox game.** No game files are included here, and please do not ask for them.

| Display settings | Your own iPod songs |
|---|---|
| ![The launcher's display settings](docs/launcher-display.png) | ![The launcher's iPod page with replaced songs](docs/launcher-ipod.png) |

## Highlights

- **Looks right on today's screens.** True widescreen with an unstretched HUD, any resolution, up to 300% render resolution, HDR.
- **Runs smoothly.** Frame rates up to your monitor's, on Direct3D 12, Direct3D 11 or Vulkan.
- **Controllers just work.** Xbox, PlayStation and Switch, with rumble and matching Xbox, PS4 or PS5 button prompts.
- **Keyboard and mouse.** Real mouse look, keys you can change, and the prompts show your keys.
- **Your music on the iPod.** Replace songs with your MP3, FLAC, WAV, M4A or WMA files, and restore the originals at any time.
- **Discord status.** Shows your level, health, skills, rep and time played.
- **Easy setup.** The launcher checks your disc image, puts it in place and prepares the game.

## Install

### Windows

1. Download `GettingUp.zip` from the [latest release](https://github.com/BuiiBuii1/GettingUp-Recomp/releases/latest) and unpack it into a folder of its own.
2. Open `GettingUpLauncher.exe` and choose your copy of the game: a disc image (`.iso`) or a folder with the extracted files.
3. Wait while the game is prepared for your PC. This happens once and can take a few minutes. Then play.

**To update,** unpack the new zip over the old folder. Your saves, settings, songs and game stay.

### Linux and Steam Deck (beta)

A native Linux version, without Wine or Proton.

1. Download `GettingUp-x86_64.AppImage` from the [latest release](https://github.com/BuiiBuii1/GettingUp-Recomp/releases/latest), make it executable and open it. `GettingUp-Linux.tar.gz` is the same as a folder to unpack.
2. Choose your copy of the game, as on Windows, and wait while it is prepared.

More, also for the Steam Deck, is in [the instructions](linux/README-Linux.md). It has not been tested on a real Linux PC, a real graphics card on Linux or a Steam Deck yet, so reports are very welcome.

### What your PC needs

- Windows 10 or 11, 64-bit, or a 64-bit Linux from 2022 or later
- A graphics card with Direct3D 12, Direct3D 11 or Vulkan 1.3. On Linux: Vulkan 1.3
- Room for the game, up to about 8 GB. A disc image on the same drive takes no extra room.

## Features

**Display and graphics**
- True widescreen that shows more of the world, with the HUD, menus and messages in their real shape
- Fullscreen, borderless or windowed, frame rate limit, VSync, HDR output (Windows), brightness
- Render resolution from 50% to 300%, texture filtering, replacement textures, movies in their real proportions

**Controls**
- Plug in or switch controllers at any time. The first one to press a button is player 1.
- Button prompts follow what you play with, or choose a set in the launcher, the original one included
- **To leave the game,** hold View (Share, Create) for a moment or press Esc. The game stops while you choose.

**Keyboard and mouse**

| | | | |
|---|---|---|---|
| Move | W A S D | Camera | Mouse |
| Jump | Space | Use, pick up, evade | E |
| Punch, paint | Left button | Kick, throw | Right button |
| Block, sneak, lock on | Shift | Graffiti mode | Ctrl (hold) |
| Inventory | Tab (hold) | Intuition | Q |
| Larger, smaller | 1 and 3, or the wheel | Previous and next piece | 2 and 4 |
| Reset camera | C | Pause | Enter or P |

- Change the keys and the mouse speed on the launcher's Controls page. To turn the camera the other way, use the game's own Options, Camera Controls.
- In menus, Enter or the left button selects, Backspace or the right button goes back.
- Switch between controller and keyboard at any time

**Your own iPod songs** (converted on Windows)
- Choose a song on the launcher's iPod page, pick your file, and give it a title and artist
- The game's own files are never changed. Restore one song, restore all, or switch yours off.
- The first five songs are on the iPod from the start, the others once you find them in the game
- Songs that also play in levels are replaced there too

**More**
- Field of view, camera distance, skipping the startup logos, frame rate counter
- Save backups from the launcher
- Discord status, which can be switched off on the launcher's Game page
- Your own splash screen: put a `splash.png` or `splash.bmp` beside the exe (Windows)

## Questions

**Which version of the game do I need?** The original Xbox version. The launcher checks your copy and tells you if it is another release.

**Where are my saves and settings?** In the `hdd` folder and `settings.toml`, beside the launcher.

**It says a controller is missing, or the wrong one is player 1.** Press a button on the one you want to use. Programs that add virtual controllers, such as Moonlight, can get in the way: close them and try again.

**The picture has problems, or the game closes by itself.** Try 100% render resolution on the launcher's Graphics page and, on Windows, another graphics API.

**Something else is wrong.** [Open an issue](https://github.com/BuiiBuii1/GettingUp-Recomp/issues) with what you did, your graphics card, and the newest file from the `logs` folder. Please never attach game files.

## Building it yourself

Players do not need this, the downloads are ready to use.

### 1. Clone the Repository
`git clone https://github.com/BuiiBuii1/GettingUp-Recomp.git`

### 2. Add the Required Game Files
Place your extracted game data files in the `assets` folder. `default.xbe` must be there, with the game's folders beside it.

### 3. Install Dependencies
Install Visual Studio 2022 with **Desktop development with C++**, **C++ Clang tools for Windows** and **C++ CMake tools for Windows** (`build.bat` offers to add the last two).

### 4. Build the Project
Run `build.bat`. The first build recompiles the game and takes a while. The exe is written to `out\build\release`.

### Linux
With clang 19, CMake, Ninja and SDL's build dependencies (`linux/Dockerfile` has them all): `cmake --preset linux && cmake --build --preset linux`. `linux/release.sh` and `linux/make-appimage.sh` make the downloads.

## Credits

- [Xbox XBE Recomp](https://github.com/TGP482/XboxXBERecomp), the recompiler and runtime this is built on, by TGP482 (MIT License). `sdk/` is a copy of commit `87fae9b` that includes fixes for this game.
- [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) for the overridable function layout and instruction hooks.
- [Zydis](https://github.com/zyantific/zydis) for decoding x86 instructions, [toml++](https://github.com/marzer/tomlplusplus) for the configs, [Dear ImGui](https://github.com/ocornut/imgui) for the settings overlay and [SDL](https://github.com/libsdl-org/SDL) for the window, input and controllers.

## Legal

This is an unofficial fan project. It is not affiliated with or endorsed by the game's developers, publishers or Marc Ecko. The game, its name, artwork and music belong to their owners.
