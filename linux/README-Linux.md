# Getting Up on Linux (beta)

This is a native Linux program: no Wine, no Proton. It draws with Vulkan.

You need your own copy of the original Xbox game, a 64-bit Intel or AMD processor, a graphics driver with Vulkan 1.3, and a distribution from 2022 or later (glibc 2.35), such as Ubuntu 22.04, Debian 12, Fedora, Arch, Linux Mint 21 or SteamOS 3.

## AppImage

1. Make the AppImage executable, in its file properties or with `chmod +x`, and open it.
2. Choose your disc image (`.iso`) or folder of extracted files. The game is prepared once, then it starts.
3. **Tools > Desktop shortcut** in the launcher adds it to your application menu and desktop.

The game, saves, settings and songs are in `~/.local/share/gettingup/game`. To update, open the new AppImage: they are kept, also those of the older version that ran through Wine. If it does not open, your system lacks FUSE: start it with `--appimage-extract-and-run`.

## Package (`.tar.gz`)

1. Unpack it somewhere in your home folder.
2. Open `GettingUpLauncher` and choose your disc image or folder of extracted files.

To update, unpack the new package over the old folder.

## Steam Deck

1. In Desktop Mode, download the AppImage, make it executable, open it and choose your copy of the game.
2. Add it to Steam: **Games > Add a Non-Steam Game to My Library > Browse**. Do not force a Proton version in its properties.
3. After that it also runs in Gaming Mode.

## Good to know

- Saves are in the `hdd` folder and settings in `settings.toml`, both in the game's folder.
- `--game` starts the game without the launcher, `--game=/path/to/game.iso` with that copy, and `--folder` prints where the game's folder is (AppImage only).
- The launcher cannot convert your own iPod songs on Linux yet. Do it with the launcher on a Windows PC, then copy its `custom` folder here.
- There is no HDR output on Linux.
- When something goes wrong, `logs/gettingup.log` in the game's folder tells what happened.
- To build it yourself, see `linux/release.sh` in the source code.
