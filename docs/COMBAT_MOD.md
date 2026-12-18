# Shinobi Combat (combat overhaul mod)

A plugin (`plugins/ShinobiCombat.dll`, see [PLUGINS.md](PLUGINS.md)): it scales numbers the game already computes and
adds a Sekiro-style deflect on top of the game's own guard gauge. No game files are changed. Code:
`plugins/combat/combat_plugin.cpp`.

Settings: `mods/combat.ini` (next to `TenchuZ.ini`), written with comments on the first start. Restart to apply.
`enabled = false` (or deleting the DLL) turns the whole mod off.

## What it does

| Area | Setting | Effect |
| --- | --- | --- |
| Balance | `damage_dealt`, `damage_taken` | Multipliers on damage you deal / take. Heals and stealth kills (>= 1000) are left alone. |
| Posture | `guard_damage_to_enemies`, `guard_damage_to_player` | Blocked hits drain the guard gauge (the game's "posture", 0-100) faster or slower. A gauge not above 0 breaks the guard, as in the original. |
| Deflect | `deflect_window_ms`, `deflect_gauge_gain`, `deflect_punish` | Guard pressed (LT) within the window before a hit: the hit costs (almost) no posture and gives some back. Stay on guard and it is an ordinary block. |
| Posture from hits | `posture_on_hit_enemies`, `posture_on_hit_player` | Landed hits also take posture (a share of the damage), never below 1; the next blocked hit then breaks the guard. |
| Posture recovery | `player_posture_regen` | Your gauge refills while you are not holding guard, so attacking and moving recovers it (Sekiro's rhythm). |
| Movement | `run_speed`, `jump_height`, `gravity`, `landing_stagger_height` | Run speed, jump rows, gravity and the fall height that staggers a landing. The Cheats menu's own Fast run / Super jump / Low gravity stack on top or take over. |
| Grappling hook | `grapple_speed`, `grapple_range` | Pull speed and reach of the hook (aiming ray and hit distance). The Cheats menu's Fast / Long grapple take over while on. |
| Camera | `camera_shoulder_offset`, `camera_distance`, `camera_height` | Over-the-shoulder follow camera (sideways offset, closer, higher). Cutscenes and first-person are left alone; negative offset = left shoulder. |
| One-button hook (experimental) | `hook_button` | Taps R3, waits for a hookable point (measured: the vector at player+4416 has w > 1), taps LB, leaves the aim view. Off by default. |
| Inputs | `block_on_lt`, `roll_button`, `roll_ms`, `lock_on_latch`, `disable_r3` | Block with LT alone; roll on one button (default Y, instead of RB + A, which replaces "recenter camera"); lock-on on a tap of RT (off); swallow R3 (off; it also blocks the hook's aim). |

Debug: `TENCHU_TRACE=combat` logs every blocked hit (gauge before and after) and every deflect with its timing.
`TENCHU_TRACE=combatprobe` logs changes of the player's small state fields and each enemy's AI state, life and guard: do one action at a time (a grab, a stealth kill, a dodge) and send the log, so the matching game states can be hooked.

## Status: not tested in game

Written without the game disc, so it was only syntax-checked. Things to verify first, in this order:

1. Blocked hit on an enemy with `TENCHU_TRACE=combat`: does the log show `gauge X -> Y` with sensible numbers?
   The hook (`GuardBreakMidAsmHook`, `0x822DE0E4`) assumes `f0` is the gauge after the hit and the stored gauge
   (+0x1190) is still the old one; for the player the mod keeps its own per-frame copy, for enemies it reads the field.
2. Deflect: press LT just before an enemy swing; the log should print `DEFLECT`.
3. Run speed / jump: the numbers should match the table above.

## Next steps (need game-code addresses, found with the traces above)

- Deathblow: what the game does to an enemy whose guard breaks (state value to hook), so a broken posture opens a finisher.
- Dodge / Mikiri counter: the player's state numbers for roll and enemy thrust attacks.
- Smoother movement: acceleration and turn rate (player state tables), not only top speed.
- Enemy aggression and combo tables.
