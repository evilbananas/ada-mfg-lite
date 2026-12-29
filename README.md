# Ada MFG Lite

A [ReShade](https://reshade.me) addon that lets GeForce RTX 40 cards use 3x to 6x DLSS Frame Generation in games that
already have DLSS Frame Generation. NVIDIA limits them to 2x. Ada is NVIDIA's name for the RTX 40 generation.

This is a prototype. So far 4x works in Grand Theft Auto V Enhanced, Clair Obscur: Expedition 33 and DOOM: The Dark
Ages, all tested only briefly and with RenoDX's HDR addons.

Don't use it in online games or with anti-cheat running. It changes NVIDIA's code in the game's memory, and people have
reported bans with similar mods.

## What it does

- Unlocks 3x and higher in NVIDIA's frame generation DLL.
- Fixes the timing of the extra frames. Without this, 4x shows the same halfway frame three times, so the FPS counter
  goes up but motion doesn't get smoother.
- Can set the multiplier itself, for games that only have an on/off switch.

The unlock and the timing fix are applied together or not at all. If a DLL looks unfamiliar, the addon leaves it alone
and says so. Files on disk are never changed.

## Requirements

- A GeForce RTX 40 card. On other cards the addon changes nothing. RTX 30 cards need far more work, which
  [MFGAmpereUnlock-RenoDx](https://github.com/nefh/MFGAmpereUnlock-RenoDx) does.
- ReShade with full add-on support
- DLSS Frame Generation 310.7 or newer. If the game ships an older one, set **DLSS Override - Frame Generation** to
  **Latest** in the NVIDIA App.

## Install

1. Remove other frame generation unlocks from the game, such as MFG Unlock or MFG Unlocker.
2. Copy `ada-mfg-lite.addon64` to the folder ReShade loads addons from, usually the one with the game's exe.
3. Turn on frame generation in the game, then open ReShade and go to the **MFG Lite** tab.

## Settings

**Multiplier** overrides what the game asks for. Leave it on "Game's choice" if the game has its own 3x and 4x options.

**HUD images**, under Fixes, decides whether frame generation uses the separate HUD images some games send, including
a copy of the picture without the HUD. An HDR mod can leave that copy in a different format from the final picture,
and then moving objects get white outlines. Automatic ignores the images when the formats differ. Try Ignore if you
still see outlines, and Use if the HUD smears. It takes effect right away.

**Software pacing** is for games where the picture freezes at 3x or higher. It needs a restart.

**Timing fix** picks which corrected kernel to use. "Edited RTX 40 kernel" changes NVIDIA's RTX 40 version, and "RTX 50
kernel" builds NVIDIA's RTX 50 version for RTX 40. Automatic uses the first one, and switches to the second if NVIDIA
changes the RTX 40 version. It needs a restart.

The addon writes what it found and changed to `ReShade.log`.

## Build

You need Visual Studio with C++, CMake, and a folder with the ReShade, Streamline and MinHook sources. A
[RenoDX](https://github.com/clshortfuse/renodx) checkout next to this one has all three.

```
cmake -B build -A x64
cmake --build build --config Release
```

If the sources are somewhere else, add `-DDEPENDENCIES_DIR=<folder>` to the first command.

## Check a new NVIDIA DLL

`build\Release\check.exe <dll>...` says whether the patches still fit a new `nvngx_dlssg.dll` or `sl.dlss_g.dll`, and
has your driver compile the timing fix. It doesn't start a game, so it can't tell you whether the result looks right.

## Credits

- [dashdogy](https://github.com/dashdogy/MFG-Unlocker) found the timing problem and its fix.
- [Dreamt](https://github.com/ImDreamt/MFGAdaUnlock-RenoDx) made the ReShade addon this is based on.
- [mavismmg](https://github.com/mavismmg/MFGAdaUnlock-RenoDx) added DLSS 310.9 support and found the frame limit fix for
  S.T.A.L.K.E.R. 2.
- [Matias Lombo](https://github.com/matiasLombo/mfg-unlock) showed that NVIDIA's RTX 50 kernels can be built for RTX 40.
