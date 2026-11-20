# Native integration notes

These relative virtual addresses (RVAs) come from the local game executable and serve as reference points for analysis. SoulKeys resolves addresses at load time.

| Function or data | Observed RVA | Purpose |
| --- | --- | --- |
| `ChrPadManipulator::Update` | `0x367750` | Owner at `+0x10` and input view at `+0x20`. A RIP-relative reference identifies the local manager. |
| Input translation | `0x364e40` | Runs after the game's standard input translation and before combat handles the inputs. |
| Equipment configuration selection | `0x347c70` | Copies grip style `+0x10`, slots `+0x14/+0x18`, and the active spell slot `+0x508`. Preserves both ammo IDs and flags the data for updates. |
| Combat action selector | `0x396680` | Returns an input ID such as `1` or `3`. Spellcasting is identified from the resulting motion. |
| Weapon position | `0x397a80` | Identifies the grip variant for each hand used to look up the motion. |
| Weapon motion lookup | `0x397510` | Called from `0x395b40`. Returns `WeaponAttackMotionParam`, whose field at `+4` identifies magic types 8 through 12. |
| `ItemParam` cache | `0x1bb0f0` | Maps an inventory item to its `ItemParam`. The field at `ItemParam+0x24` references `SpellParam`. The field at `+0x18` references `ArmorParam`. |
| `SpellParam` lookup | `0x359030` | Looks up spell data in the loaded table at `params+0x540`. The offset `params+0x4a0` points to a separate table. |
| Active spell refresh | `0x1b3b10` | Updates the handle at `inventory+0x259ea` and the cache after changing the selected index. SoulKeys calls this routine directly. |
| Action availability | `0x38e850` | The predicate used by the game's own input manipulator. |
| Item and spell selectors | `0x1b3c60/0x1b3c90` | Identify the index offsets `0x259ee/0x259ef`. |
| Weapon switch animation event | `0x36b9d0` | The context contains the character at `+0x20`. The arguments specify the hand, slot, and game flag. The event calls selector `0x349d30` and then synchronizes the character. SoulKeys substitutes the slot only for a pending local request. |
| Spell cycling | `0x1b2870` | Uses the persistent cache at `inventory+0x25990` and the byte at `+0xf001`. It merges some duplicate spells, which makes it unsuitable for selecting an exact slot. |

The RIP-relative reference resolves the local manager. The player is at `manager->+0x50->+0x10` and the inventory at `manager->+0xa8->+0x10->+0x10->+0x10`. The same player must own the active input manipulator. The inventory exposes its lists through virtual method `+0x48`. Category 4 contains quick items, and category 5 contains spells.

Equipment is at `player->+0x378->+0x28`. It contains six entries grouped by hand, starting at `+0x50` with a stride of `0x48`. Each entry holds the ID, `WeaponParam` at `+8`, `WeaponActionCategoryParam` at `+0x10`, and `WeaponTypeParam` at `+0x18`. In `WeaponTypeParam`, the capabilities are sorcery `+0`, miracles `+1`, pyromancy `+2`, staff hexes `+3`, and chime hexes `+0x53`. SoulKeys reads the data the game has loaded, including data supplied by mods.

## Keyboard and game inputs

Number shortcuts use physical DirectInput indices from the game's active keyboard caches. For custom letter bindings, `MapVirtualKeyEx` maps the key using the active layout. The numpad and navigation keys have distinct indices. Generic modifier bindings accept either the left or right key.

The input view exposes pressed, held, and released inputs at `+0x128`, `+0x12c`, and `+0x130`. Bits 0 through 3 represent right and left light attacks, followed by right and left heavy attacks. Bit 7 is item use, and bits 10 and 11 are weapon switches. Manual confirmation keeps the exact cast input and checks that it still produces a spellcasting motion.

## Selection, use, and restoration

Selecting a spell synchronizes the inventory and equipment. The shortcut slots group entries by `SpellParam` identity and prefer a copy with casts remaining. An equivalent equipment row can serve as an alias when the equipment row for the inventory copy is empty.

Both the temporary switch to a casting tool and the switch back use the game's weapon switch animation event. SoulKeys substitutes the slot once for the expected character and hand. When the final weapon is restored, the game's setter can restore the two-handed grip in the same event. Grip styles 2 and 3 correspond to the right hand, and styles 5 and 6 to the left. The game continues to control action locks.

The engine keeps one pending selection or use request. Whether the game allows item use also depends on bit 12 at `status+0x4c8` and the counter at `status+0x598`. When a request selects a different item, the game receives the selection on an update before receiving the use input. A held action keeps the identity of the original key press. Losing the local player or their input manipulator cancels the action sequence.

## HUD preview

The adapter exposes the pending selection to the local player's equipment panel. It substitutes the item description when the panel requests it and passes an equipment copy to the spell reader. The HUD displays counts from the game's data. The combat selection changes when the request runs.

## Signature resolution

SoulKeys resolves functions by signature at load time. A missing or ambiguous required signature disables the module and logs a diagnostic in `SoulKeys.log`. Some signatures match the body of a function after its entry point so they can still resolve if the entry point has already been hooked. The `signatures` test checks resolution against a local game image.

- [DirectInput immediate keyboard state](https://learn.microsoft.com/en-us/previous-versions/windows/desktop/ee418261(v=vs.85))
- [DirectInput physical key codes](https://learn.microsoft.com/en-us/previous-versions/windows/desktop/ee418641(v=vs.85))
