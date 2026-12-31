# Ada MFG Lite

A minimal [ReShade](https://reshade.me) add-on that focuses only on unlocking frame multipliers on GeForce RTX 40 cards.

The games it has been tried in, and what each one needs, are under [Compatibility](#compatibility).

> [!WARNING]
> Don't use it in online games or with anti-cheat running. It changes NVIDIA's code in the game's memory, and people have
> reported bans with similar mods.

## Requirements

- A GeForce RTX 40 series card
- ReShade with full add-on support
- DLSS Frame Generation 310.7 or newer. If the game ships an older one, set **DLSS Override - Frame Generation** to
  **Latest** in the NVIDIA App.

## Install

1. Install the latest [ReShade](https://reshade.me) with full add-on support for the game.
2. Download the zip from the [latest release](https://github.com/evilbananas/ada-mfg-lite/releases/latest) and copy
   `ada-mfg-lite.addon64` from it to your ReShade add-on folder, default is next to the game's exe.
3. Start the game and pick a higher multiplier in its settings. You can also override it with **Multiplier override** in
   ReShade's **MFG Lite** tab. The top of the tab shows the multiplier in use, or what to do if it isn't working.

> [!NOTE]
> Make sure any existing MFG unlock mods are uninstalled.

## Compatibility

Games that aren't in this table may still work. They just haven't been tested.

| Game | Working | Multipliers tested | NVIDIA App override | Notes |
|---|---|---|---|---|
| Black Myth: Wukong | Yes | 6x, Dynamic | Needed | Update Streamline to 2.14.16 or newer for 6x and Dynamic. |
| Clair Obscur: Expedition 33 | Yes | 6x, Dynamic | Needed | Gets the latest Streamline from NVIDIA's driver. |
| Cyberpunk 2077 | Yes | 6x, Dynamic | Needed | Gets the latest Streamline from NVIDIA's driver. |
| DOOM: The Dark Ages | Yes | 6x | Not needed | Update Streamline to 2.14.16 or newer, because it stutters above 2x with the 2.11.1 it ships. Frame pacing seems to be tied to GPU utilization. |
| Final Fantasy VII Rebirth | Yes | 6x, Dynamic | Needed | Update Streamline to 2.14.16 or newer for 6x and Dynamic. |
| Grand Theft Auto V Enhanced | Yes | 6x, Dynamic | Needed | Update Streamline to 2.14.16 or newer for 6x and Dynamic. |
| Metal Eden | Yes | 6x, Dynamic | Needed | Gets the latest Streamline from NVIDIA's driver. |
| Resident Evil Requiem | Yes | 6x, Dynamic | Needed | Update Streamline to 2.14.16 or newer for 6x and Dynamic. |
| RoboCop: Rogue City - Unfinished Business | Yes | 6x, Dynamic | Needed | Gets the latest Streamline from NVIDIA's driver. |
| Satisfactory | Yes | 6x, Dynamic | Needed | Gets the latest Streamline from NVIDIA's driver. |
| The Elder Scrolls IV: Oblivion Remastered | Yes | 6x, Dynamic | Needed | Gets the latest Streamline from NVIDIA's driver. |
| The Witcher 3: Wild Hunt - Remastered | Yes | 6x, Dynamic | Not needed | |

> [!NOTE]
> The NVIDIA App override is **DLSS Override - Frame Generation** set to **Latest**. Games marked "Needed" ship a version
> older than 310.7.

> [!NOTE]
> To update Streamline, replace all of the game's `sl.*.dll` files with ones from
> [NVIDIA's release](https://github.com/NVIDIA-RTX/Streamline/releases), all from the same version, and keep a backup. A
> game update can put the old ones back.

## Settings

<ins>Multiplier override:</ins> Replaces the game's own setting. The **Dynamic** option changes the multiplier while you play, to match your screen's refresh rate. It needs
DirectX 12 and Streamline 2.11.1 or newer.

<ins>Software pacing:</ins> Off by default. Try it if the game stutters, flickers or freezes at 3x or higher. Streamline's normal pacing is preferred over this. It needs a restart when changed.

<ins>HUD images:</ins> Can fix issues with RenoDX or another HDR mod. Some games send frame generation separate HUD images, including a copy of the picture without the HUD. An HDR mod can leave that copy in a different format from the final picture. Automatic ignores the images when that copy has fewer bits than the final picture. Try Ignore if you see issues, and Use if the HUD smears. It takes effect right away.

## Credits

- [dashdogy](https://github.com/dashdogy/MFG-Unlocker) found the timing problem and its fix.
- [Dreamt](https://github.com/ImDreamt/MFGAdaUnlock-RenoDx) made the ReShade add-on this is based on.
- [mavismmg](https://github.com/mavismmg/MFGAdaUnlock-RenoDx) added DLSS 310.9 support and found the frame limit fix for
  S.T.A.L.K.E.R. 2.
- [Matias Lombo](https://github.com/matiasLombo/mfg-unlock) showed that NVIDIA's RTX 50 kernels can be built for RTX 40.

## License

[MIT](LICENSE). The licenses of the libraries it's built with are in [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).
