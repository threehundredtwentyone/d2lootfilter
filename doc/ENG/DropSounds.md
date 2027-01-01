# Hidden drop sounds in Diablo II 1.13c

Hidden items keep their normal drop sounds by default. Existing filters need no changes. To silence both the falling sound and the impact sound for hidden items, add this line to `item.filter` and type `/reload` in game.

```text
PlayHiddenDrops False
```

In the [sample filter](item.filter), edit the existing line just above the final `Hide`. The setting applies to the whole file, regardless of its position. Visible drops, inventory sounds and chat notifications keep their usual behavior.

## Use the ping level

Replace the setting with the following line to hear hidden drops only at ping level 4 or higher.

```text
PlayHiddenDrops "Ping Level" >= 4
```

After `/reload`, compare the same kind of hidden drop at `/pl 3` and `/pl 4`. At level 3 the drop is silent. At level 4 the original sound plays. The change applies immediately to subsequent drops and chat rules that use the ping level.

On supported 1.13c clients, `/pl` and `/pinglevel` save the level for the current character in [`d2lootfilter.state`](../../README.md#character-settings). The `PingLevel` setting in `d2lootfilter.ini` supplies the default until the character has a saved value. Restore your preferred level after testing.

| Value after `PlayHiddenDrops` | When hidden drops make a sound |
|---|---|
| `True` or no directive | Whenever the game would normally play one |
| `False` | Never while the item is hidden |
| `"Ping Level" = 4` | Only at level 4 |
| `"Ping Level" < 4` | Below level 4 |

Use one comparison with a whole number. Supported operators are `=`, `==`, `!=`, `<`, `<=`, `>` and `>=`. Use one setting across the profile and all its includes. A malformed or duplicate setting rejects the reload and preserves the previous audio setting. If the first load fails, normal game sounds remain enabled.

## Check what you hear

* **Temporary override.** `/mutedrops` toggles muting and reports how many drops have been muted during the session. “Mute on” means hidden drops are silent. Use `/reload` to restore the file setting. Changing the ping level or restarting the game also clears the override.
* **Debug mode.** `/debug` reveals hidden items and lets their sounds through. Turn debug mode off for a listening test.
* **Timing.** The filter uses the final visibility decision when the game processes a drop. A later change cannot cancel a sound already scheduled. If a rule should match both falling and landed items, use `Mode 3, 5` instead of `Mode 3`.
* **Version compatibility.** The sound option is available only on 1.13c. If `/mutedrops` reports that muting is unavailable, the plugin leaves the game's audio alone. Remove or comment out the line before using an older DLL that cannot parse it.

[Back to the README](../../README.md#hidden-drop-sounds)
