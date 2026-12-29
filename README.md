# Ada MFG Lite

A [ReShade](https://reshade.me) addon that lets GeForce RTX 40 cards use 3x to 6x DLSS Frame Generation in games that
already have DLSS Frame Generation. NVIDIA limits them to 2x. Ada is NVIDIA's name for the RTX 40 generation.

This is a prototype, tested only briefly. So far 4x works in these games, all with RenoDX's HDR addons except Cyberpunk
2077:

- Black Myth: Wukong
- Clair Obscur: Expedition 33
- Cyberpunk 2077
- DOOM: The Dark Ages
- Grand Theft Auto V Enhanced
- RoboCop: Rogue City - Unfinished Business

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

Its **Dynamic** option changes the multiplier while you play, to match your screen's refresh rate. So far it has
been tested only in Cyberpunk 2077. It needs DirectX 12 and a Streamline version that has it: 2.14.0 and 2.14.16 do,
2.9.1 and older don't. If it can't be used, the addon keeps the game's own multiplier and the tab says why.

NVIDIA doesn't support Dynamic together with V-Sync, but it was smooth in Cyberpunk 2077 with V-Sync forced on in the
driver. Fps then stayed just below the refresh rate, which G-SYNC needs. With V-Sync off it often went above it.

**Software pacing** fixes games that stutter or freeze at 3x or higher but are smooth at 2x. Try updating the game's
Streamline files to 2.14.16 first, because software pacing spaces frames less evenly. Replace all of its `sl.*.dll`
files with ones from the same version, and keep a backup. If that doesn't help, try On. Automatic turns it on only for
games known to need it, which so far is DOOM: The Dark Ages with Streamline older than 2.14.16. It needs a restart.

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
