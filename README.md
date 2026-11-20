# SoulKeys

SoulKeys adds keyboard shortcuts for memorized spells and quick items in **Dark Souls II: Scholar of the First Sin** on Windows x64.

## Installation

Choose the archive for the loader you have installed. Download the version 1.0.0 ZIPs from [Releases](../../releases) or build them using the commands below.

| Loader | Archive | Installed module |
| --- | --- | --- |
| Lazy Loader | `SoulKeys-1.0.0-lazy-loader.zip` | `dllMods/SoulKeys.dll` |
| ASI Loader x64 | `SoulKeys-1.0.0-asi-loader.zip` | `scripts/SoulKeys.asi` |

Close the game and extract one archive into the `Game` folder next to `DarkSoulsII.exe`. Each archive contains the module, its `SoulKeys.ini` file, and its license. Install the loader separately.

- **Updating** — Replace the module and keep your `SoulKeys.ini`.
- **Migrating from Item and Spell Hotkeys** — Remove `ItemSpellHotkeysSotFS.dll` or `ItemSpellHotkeysSotFS.asi` and rename your old INI file to `SoulKeys.ini` to keep your settings.
- **Uninstalling** — Remove the `SoulKeys.*` files from `dllMods` or `scripts`.

## Shortcuts

| Default keys | Selection |
| --- | --- |
| Number row `1 2 3 4 5 6 7 8 9 0` | Distinct spells in attunement order. Duplicate spells and empty slots are skipped. |
| Numpad `1 2 3 4 5 6 7 8 9 0` | Quick item slots 1–10. Empty slots keep their assigned numbers and do nothing. |

The number keys use their physical positions, including on AZERTY keyboards. The shortcuts work with Num Lock and Caps Lock on or off. Custom letter bindings follow the active keyboard layout.

- Press a shortcut once to select a spell or item. Press the same key again within **280 ms** to cast the spell or use the item. For actions that support holding, keep the key down on the second press.
- For casting, SoulKeys uses an active compatible casting tool whenever possible. If a switch is needed, it plays the game's weapon switch animation and restores the original weapon and grip after the sequence ends.
- During an action, the HUD previews the most recent queued selection. SoulKeys applies it after the current action recovers. The standard item-use or cast input can also confirm the selection. Spells confirmed this way use the hand and casting motion of the input you pressed.
- Manual weapon and grip changes take priority. The shortcuts work alongside the game's existing bindings.

## Configuration

Edit `SoulKeys.ini` next to the module, then restart the game. The `[NumberRow]` and `[Numpad]` sections can be configured independently.

| Setting | Default | Effect |
| --- | --- | --- |
| `Enabled` | `true` | Enables SoulKeys. |
| `DoubleTapWindowMs` | `280` | Double-tap window in milliseconds. Set it to `0` to disable double-tap use. |
| `Target` | `spells` / `items` | Selects spells or items. Use `off` to disable the key group. |
| `UseOnSinglePress` | `false` | Uses the selection on the first press when enabled. Hold that press to sustain the action. |
| `RestorePreviousSelection` | `true` | Restores the selection from before the first press of an action or sequence. A manual selection takes priority for the affected type. |

See the [advanced settings](docs/advanced-settings.ini) for casting hand preference, timeouts, starting slots, and custom bindings. Configuration and compatibility errors are logged to `SoulKeys.log`.

## Building

You need Windows x64, MSVC with the x64 C++ tools and Windows SDK, and CMake 3.21 or later. Creating the ZIPs also requires PowerShell 7.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
pwsh -File tools/package-release.ps1
```

The modules go in `build/Release/` and the ZIPs in `dist/`. See [Validation](docs/validation.md) to check signatures against a local copy of `DarkSoulsII.exe`. The [native integration notes](docs/native-layout.md) describe the entry points and data structures.

The documented in-game tests used Lazy Loader. Automated tests cover ASI loading. In-game ASI behavior, the keyboard update, and multiplayer compatibility still need testing.

## License and credits

SoulKeys is released under the MIT license. The [distribution license](LICENSE.txt) includes the notices for MinHook and its HDE disassembler. The repository includes the source of [MinHook][minhook] and its [license](third_party/minhook/LICENSE.txt).

[DS2S META][ds2s-meta] and [Boblord's DS2 SotFS cheat table][boblord-table] served as references during research.

[minhook]: https://github.com/TsudaKageyu/minhook
[ds2s-meta]: https://github.com/pseudostripy/DS2S-META
[boblord-table]: https://github.com/boblord14/Dark-Souls-2-SotFS-CT-Bob-Edition
