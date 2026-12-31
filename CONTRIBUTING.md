# Contributing

Pull requests for bug fixes are welcome. For anything else, please open an issue first.

## Guidelines

- Keep it to the RTX 40 unlock. No RTX 20 or 30 support, online games or anti-cheat.
- Apply the unlock and the timing fix together or not at all. Without the timing fix, the extra frames all show the same
  moment.
- If a DLL looks unfamiliar, leave it alone.
- Find code by its structure, not by DLL size or version.
- Only change the copy in memory. Don't ship or edit NVIDIA's files.

## Building

You need Visual Studio with C++, CMake, and a [RenoDX](https://github.com/clshortfuse/renodx) checkout next to this one.
It has the ReShade, Streamline and MinHook sources. If they're somewhere else, add `-DDEPENDENCIES_DIR=<folder>` to the
first command.

```powershell
cmake -B build -A x64
cmake --build build --config Release
```

The addon is `build\Release\ada-mfg-lite.addon64`.

## Tests

These run without a game.

| Command | Checks |
|---|---|
| `check.exe <dll>...` | The patches fit an `nvngx_dlssg.dll` or `sl.dlss_g.dll`, and the driver can compile the timing fix |
| `host.exe <addon> <nvngx_dlssg DLL> <sl.interposer.dll>` | The addon loads and patches the DLLs as it would in a game. Run with `OnScreenStats` set to 0 and 1 in the environment |
| `tags.exe <addon>` | Which HUD images reach Streamline. Run with `HudImages` set to 0, 1 and 2 in the environment |
| `options.exe <addon> <nvngx_dlssg DLL> [1 or 2]` | Which multiplier reaches Streamline. Run with `Multiplier` set to 0 to 6 in the environment (1 is Dynamic). Add 1 or 2 to test with another addon hooking Streamline first |
| `status.exe` | What the **MFG Lite** tab and the on-screen stats say in each situation |

Run `check.exe` on new NVIDIA DLLs too. The driver downloads them as `.bin` files to
`C:\ProgramData\NVIDIA\NGX\models\dlssg`.

A [daily workflow](.github/workflows/nvidia-releases.yml) opens an issue when NVIDIA releases a new Streamline or DLSS
version on GitHub, and comments with the result of `check.exe --no-gpu`. That skips compiling the timing fix, which needs
an RTX 40 card, so run `check.exe` without `--no-gpu` on your PC too.

The driver can download a version before it's on GitHub. After building, run `tools\mfg-update-check.ps1 -Install` to have
`check.exe` run on each new download, with a notification for the result. It starts a small program with Windows that
waits for changes in NVIDIA's folder. `-Uninstall` removes it.

## Testing in a game

1. Make sure no other MFG unlock mod is installed.
2. Turn on frame generation and check the **MFG Lite** tab.
3. Look for `[Ada MFG Lite]` in `ReShade.log`. It should have an `Unlocked` line and one like
   `the game asked for 4x, Streamline got 4x (result 0)`.
4. Look for a line like `Showing 4x | 60 / 240 fps. Streamline says 4x.` The two multipliers should match. The second one
   is left out when Streamline hasn't given it. To check the fps too, compare it with
   [PresentMon](https://github.com/GameTechDev/PresentMon).
5. If something looks wrong, compare it with 2x in the same spot and change one thing at a time.

If motion is uneven, try the other timing fix. Set `TimingFix` under `[ADA_MFG_LITE]` in `ReShade.ini` to 1 for the
edited RTX 40 kernel or 2 for the RTX 50 one. 0 is automatic.

## Before a release

- Raise the version in `CMakeLists.txt`.
- Update `THIRD_PARTY_NOTICES.txt` if a library changed, and ship it and `LICENSE` with the addon.
