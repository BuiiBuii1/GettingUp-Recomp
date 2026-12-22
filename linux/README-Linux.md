# Getting Up on Linux (beta)

This is the Windows program with a script that runs it through Wine or Proton. It draws with Vulkan, which Linux runs as it is.
You need your own copy of the original Xbox game, a 64-bit processor and a graphics driver with Vulkan 1.3.

## Desktop Linux

1. Install `wine` (64-bit, version 9 or newer) from your distribution, or have Steam with Proton.
2. Unpack this folder somewhere in your home folder.
3. Run `./GettingUp.sh` and choose your disc image (`.iso`) or folder of extracted files. The game is prepared once, then it starts.
4. `./GettingUp.sh --install` adds it to your application menu.

## Steam Deck

1. In Desktop Mode, unpack this folder into your home folder.
2. In Steam: **Games > Add a Non-Steam Game to My Library > Browse**, choose `GettingUpLauncher.exe`.
3. In its **Properties > Compatibility**, force Proton Experimental.
4. Start it once in Desktop Mode to choose your copy of the game. After that it also runs in Gaming Mode. Always start the launcher, not `GettingUp.exe`: it sets up what the game needs from Proton.

## Good to know

- Saves are in the `hdd` folder and settings in `settings.toml`, both in this folder.
- `GETTINGUP_RUNNER=wine`, `umu` or `proton` in front of `./GettingUp.sh` picks what it runs with.
- The launcher cannot convert your own iPod songs on Linux. Do it with the launcher on a Windows PC, then copy its `custom` folder here.
- The game needs a sound device: without any it closes at the start.
- When something goes wrong, the newest file in `logs` tells what happened. `WINEDEBUG=fixme-all ./GettingUp.sh` shows Wine's own messages.
