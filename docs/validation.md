# Validation

## Automated tests

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

| CTest test | Coverage |
| --- | --- |
| `behavior` | Configuration, physical key bindings, AZERTY and QWERTY layouts, double taps and holds, selection, queued requests, and weapon switching and restoration. |
| `native_adapter` | Simulated game memory, keyboard, inventory, equipment, inputs, and HUD preview. Includes selection synchronization, cancellation, and manual overrides. |
| `signatures` | Rejects an empty image by default. With `GAME_EXE`, checks that signatures resolve in the original and relocated game images and that ambiguous matches are rejected. |
| `loader_dll` and `loader_asi` | Module loading, the `InitializeASI` export, repeated initialization calls, and rejection of a host that lacks the game's signatures. |

To run the full signature check, provide the path to a local installation. The test reads the executable as a data file.

```powershell
cmake -S . -B build -A x64 "-DGAME_EXE=C:/path/to/Game/DarkSoulsII.exe"
ctest --test-dir build -C Release -R '^signatures$' --output-on-failure
```

## In-game validation

Tests with Lazy Loader confirmed item selection and use, the sequence from Estus Flask to Lifegem, HUD previews of queued selections, spellcasting, and animated restoration of the original weapon and grip. The standard use input was also tested with a queued item and a queued spell. Full compatibility with Dedicated Actions, Seamless Co-op, and multiplayer sessions remains to be verified.

| Scenario | Expected result |
| --- | --- |
| Number row and numpad on AZERTY and QWERTY with Num Lock and Caps Lock on or off | Presses, double taps, and holds respond to the same physical positions. Arrow and navigation keys remain separate. |
| Charging or channeling an item or spell | Releasing the key releases the input. The next selection waits for the game's recovery window. Holding an item-use input still needs in-game testing. |
| Compatible casting tool in another slot or hand, with the original weapon held in two hands | Animated weapon switch, spellcast, then restoration of the original weapon and grip. |
| Empty slot, spell with no casts left, loss of control, death, or character change | An invalid selection leaves the standard input or a valid queued choice in effect. An action sequence is canceled if it becomes invalid. |
| `UseOnSinglePress` and `RestorePreviousSelection` for both key groups | Each group applies its own settings. A manual selection takes priority for the affected type. |
| ASI installation | Verify that the module loads and run the scenarios above in-game. |
