# Ada MFG Lite

A [ReShade](https://reshade.me) addon that lets GeForce RTX 40 cards use 3x to 6x frame multipliers in games that
already have DLSS Frame Generation.

The games it has been tried in, and what each one needs, are under [Compatibility](#compatibility).

> [!WARNING]
> Don't use in online games or with anti-cheat running. It changes NVIDIA's code in the game's memory, and people have
> reported bans with similar mods.

## What it does

- Unlocks 3x and higher in NVIDIA's frame generation DLL, with the extra frames timed correctly.
- Selectable frame multiplier.
- Fix for some HDR mods running with frame generation.

## Requirements

- A GeForce RTX 40 series card
- ReShade with full add-on support
- DLSS Frame Generation 310.7 or newer. If the game ships an older one, set **DLSS Override - Frame Generation** to
  **Latest** in the NVIDIA App.

## Install

1. Copy `ada-mfg-lite.addon64` to your ReShade addon folder, which is next to the game's exe by default.
2. Start the game and pick a higher multiplier in its settings. You can also override it with **Multiplier** in ReShade's
   **MFG Lite** tab.

> [!NOTE]
> Make sure any existing MFG unlock mods are uninstalled.

## Compatibility

The below table shows what has been tested and will be updated over time with any new results.

| Game | Working | Multipliers tested | NVIDIA App override | Notes |
|---|---|---|---|---|
| Black Myth: Wukong | Yes | 4x | Needed | |
| Clair Obscur: Expedition 33 | Yes | 4x | Needed | |
| Cyberpunk 2077 | Yes | 4x, 6x, Dynamic | Needed | |
| DOOM: The Dark Ages | Yes | 3x, 4x | Not needed | Update Streamline to 2.14.16, because it stutters above 2x with the 2.11.1 it ships. The crosshair dot jumps around with frame generation on, even at 2x. Dynamic doesn't work, because the game uses Vulkan |
| Grand Theft Auto V Enhanced | Yes | 4x | Needed | |
| RoboCop: Rogue City - Unfinished Business | Yes | 4x | Needed | |

> [!NOTE]
> The NVIDIA App override is **DLSS Override - Frame Generation** set to **Latest**. Games marked "Needed" ship a version
> older than 310.7.

> [!NOTE]
> To update Streamline, replace all of the game's `sl.*.dll` files with ones from
> [NVIDIA's release](https://github.com/NVIDIA-RTX/Streamline/releases), all from the same version, and keep a backup. A
> game update can put the old ones back.

## Settings

**Multiplier** overrides what the game asks for.

Its **Dynamic** option changes the multiplier while you play, to match your screen's refresh rate. It needs
DirectX 12 and Streamline 2.11.1 or newer.

**Software pacing** is off by default. Try it if the game stutters or freezes at 3x or higher. Streamline's normal pacing is preferred over this. It needs a restart when changed.

**HUD images** is for games with RenoDX or another HDR mod. Some games send frame generation separate HUD images,
including a copy of the picture without the HUD. An HDR mod can leave that copy in a different format from the final
picture, and then moving objects get white outlines. Automatic ignores the images when that copy has fewer bits than
the final picture. Try Ignore if you still see outlines, and Use if the HUD smears. It takes effect right away.

The addon writes what it found and changed to `ReShade.log`.

To build it or check it against a new NVIDIA DLL, see [CONTRIBUTING.md](CONTRIBUTING.md).

## Credits

- [dashdogy](https://github.com/dashdogy/MFG-Unlocker) found the timing problem and its fix.
- [Dreamt](https://github.com/ImDreamt/MFGAdaUnlock-RenoDx) made the ReShade addon this is based on.
- [mavismmg](https://github.com/mavismmg/MFGAdaUnlock-RenoDx) added DLSS 310.9 support and found the frame limit fix for
  S.T.A.L.K.E.R. 2.
- [Matias Lombo](https://github.com/matiasLombo/mfg-unlock) showed that NVIDIA's RTX 50 kernels can be built for RTX 40.

## License

[MIT](LICENSE). The licenses of the libraries it's built with are in [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).
