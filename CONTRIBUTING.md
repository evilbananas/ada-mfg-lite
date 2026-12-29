# Contributing

For a bug fix, go ahead and open a pull request. For anything else, please open an issue first so we can agree on it
before you spend time on the code.

This covers building and testing Ada MFG Lite. For installing and using it, see the [README](README.md). Comments in
`src/` explain how each patch works.

## What belongs here

Ada MFG Lite is only the RTX 40 unlock, kept small enough to maintain.

- The unlock and the timing fix go in together or not at all. If a DLL doesn't look as expected, leave it alone.
- Find code by its structure. Don't tie a patch to one DLL size or version.
- Change only the copy in memory. Don't ship or edit NVIDIA's files.
- Fix a game's problem only when someone can reproduce it. Its setting goes under **Fixes** in the panel.
- No RTX 20 or 30 support, because there's no card to test it on.
- No support for online games or games with anti-cheat.

## Setup

You need Visual Studio with C++, CMake, and a folder with the ReShade, Streamline and MinHook sources. A
[RenoDX](https://github.com/clshortfuse/renodx) checkout next to this one has all three.

## Building

```powershell
cmake -B build -A x64
cmake --build build --config Release
```

If the sources are somewhere else, add `-DDEPENDENCIES_DIR=<folder>` to the first command. The addon is
`build\Release\ada-mfg-lite.addon64`.

## Tests

None of these start a game, so they can't tell you whether the picture looks right.

- `check.exe <dll>...` checks that your RTX 40 card is found and whether the patches fit an `nvngx_dlssg.dll` or
  `sl.dlss_g.dll`, puts the original bytes back, and has your driver compile the timing fix. Run it on NVIDIA's new DLLs
  too. The ones the driver downloads are `.bin` files under `C:\ProgramData\NVIDIA\NGX\models\dlssg`.
- `host.exe <addon> <nvngx_dlssg DLL> <sl.interposer.dll>` loads the addon the way ReShade does, then the DLLs the way a
  game does. More DLLs can follow.
- `tags.exe <addon>` checks which of a game's images reach Streamline. Run it with `HudImages` set to 0, 1 and 2 in the
  environment.
- `options.exe <addon> <nvngx_dlssg DLL>` checks which multiplier and mode reach Streamline. Run it with `Multiplier` set
  to 0, 1 (Dynamic) and 2 to 6 in the environment.

## Testing in a game

1. Close the game and copy the addon in. Make sure it's the only frame generation unlock there. Others can be an
   `.addon64` file, or a DLL such as `version.dll`.
2. Turn on frame generation and check the **MFG Lite** tab.
3. Look for `[Ada MFG Lite]` in `ReShade.log`. There should be an `Unlocked` line for 310.7 or newer, and a line like
   `the game asked for 4x, Streamline got 4x (result 0)`.
4. If something looks wrong, compare it with 2x and with frame generation off in the same spot. Change one thing at a
   time.

| Problem | Try |
|---|---|
| Outlines around objects | **HUD images** set to Ignore |
| Stutters or freezes at 3x or higher, but smooth at 2x | **Software pacing** set to On, then restart. If that fixes it, add the game to `src/pacing.hpp` |
| Fps is right but motion is uneven | The other timing fix (see below), then restart |
| Fps stops at half the refresh rate | Turning off V-Sync for the game in the NVIDIA driver |
| No 3x or 4x in the game's menu | **Multiplier** |

The timing fix has two versions. The addon edits NVIDIA's RTX 40 kernel, or builds the RTX 50 one for RTX 40 if NVIDIA
has changed the RTX 40 one. To pick one yourself, close the game and set `TimingFix` under `[ADA_MFG_LITE]` in
`ReShade.ini` to 1 for the edited RTX 40 kernel or 2 for the RTX 50 one. 0 is automatic. The `Unlocked` line in
`ReShade.log` says which one is in use.

## Tested games

All on an RTX 4080 SUPER with driver 617.14 and RenoDX's HDR addon, in short sessions, in December 2026.

| Game | API | Result |
|---|---|---|
| Black Myth: Wukong | DirectX 12 | 4x works with the Streamline 2.7.4 it ships |
| Clair Obscur: Expedition 33 | DirectX 12 | 4x works |
| Cyberpunk 2077 | DirectX 12 | 4x works, including the benchmark. Tested with the game's own HDR and no RenoDX. It loads NVIDIA's Streamline 2.14.16 and uses that instead of its own 2.7.1. In the benchmark on a 360 Hz monitor, **Dynamic** held 5x at 73 real fps (365 fps), and went to 6x and back during a dip at the start. Fixed 6x gave 415 fps. With V-Sync forced on in the driver, **Dynamic** switched between 4x and 5x and held 325 fps. Frames were evenly spaced in all three. The two timing fixes looked the same at 4x, with some shimmer on edges in motion with either one |
| DOOM: The Dark Ages | Vulkan | 3x and 4x work, and so does 2x in the game with **Multiplier** set to 4x. With the Streamline 2.11.1 it ships, 4x stutters without **Software pacing**, so Automatic turns it on. 2.14.16 doesn't need it. The crosshair dot jumps around whenever frame generation is on, at 2x too, and no setting fixes it |
| Grand Theft Auto V Enhanced | DirectX 12 | 4x works, with Streamline 2.14.16 and with the 2.9.1 it ships. Automatic ignores its HUD images, which removes white outlines |
| RoboCop: Rogue City - Unfinished Business | DirectX 12 | 4x works. The game loads NVIDIA's Streamline 2.14.16 as well as the 2.7.30 it ships |

Not tested in a game yet: **Dynamic** at 2x and 3x.

## Before a release

Raise the version in `CMakeLists.txt`. The addon shows it in its tab and in `ReShade.log`.

Ship `LICENSE` and `THIRD_PARTY_NOTICES.txt` with the addon. When a library is added, removed or updated, check that
`THIRD_PARTY_NOTICES.txt` still matches it.
