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

## Grappling hook, Sekiro style (v10)

- `hook_button = r3` (default): R3 throws the hook. The first-person view no longer opens by hand; the
  plugin taps R3, waits for the game to find a point, taps LB and leaves, while `hide_aim_view = true`
  keeps the third-person camera on screen.
- `hook_assist = true`: you do not need to look up. The game's own hook test (a ray against walls and
  ledges, within reach) runs on a fan of directions in front of the camera (raised up to 60 degrees,
  turned up to 28 degrees each way) and the first one that works is used. A white ring above the middle of
  the screen shows that a hook point is available.
- Set `hook_button = none` for the game's original R3 + LB, `hook_assist = false` to switch the fan off.
- Experimental: the camera direction of the fan and the marker's position are not measured in game yet.
  Send TenchuZ.log (look for `[plugins]`) and say whether the ring appears next to walls.

## Movement (v11)

- `air_control` (default 0.6): in a jump or fall the left stick, relative to the camera, steers you
  sideways (about 200 units/s at 1). It learns on the ground which way the stick's X goes in the world,
  so the first seconds of running calibrate it. It moves the character without collision checks: keep it
  low near edges, or set it to 0.
- New defaults: `run_speed = 1.3`, `jump_height = 1.2`, `landing_stagger_height = 1400` (hard landings
  rarely stagger you). An existing `combat.ini` keeps its old values: delete it to get the new ones.

## Buttons (v13)

- `hook_button = lb2` (default): a double tap on LB throws the hook; a single LB still uses the item. R3 is
  free again for aiming items (shurikens...) in first person. The hook keeps the third-person view.
  Double taps do nothing while you aim in first person. Existing `combat.ini` files keep `hook_button = r3`
  until you edit the line.
- (`crouch_toggle` was removed in v43: L3 is the game's own again.)
  The wall hug that was on L3 is lost.
- The hook marker now sits on the hook point on the screen. It needs a few seconds of running to learn the
  camera's side (like `air_control`); until then it stays above the middle of the screen.

## Deflect, posture bars, wall hug (v14)

- Deflect chain (`deflect_chain_ms = 700`): after one deflect, the next blocked hits within 700 ms deflect too, so enemy
  combos and a second enemy hitting right after the first can be deflected without re-timing each one.
  `deflect_window_ms` is now 280.
- Wide guard (`wide_guard = 0.4`): while LT is held, hits that slip past the block do 40% less damage.
- Posture bars (`posture_bar = true`): the enemy you last fought at the top, yours at the bottom; they fill from
  both sides to the middle and turn red near breaking. The fill is the game's guard gauge, lost.
- `wall_button = y`: Y does the wall hug (the game: click LS). `roll_button` is now `none`; roll with RB + A,
  or crouch with L3 and press A.

## Posture and hook fixes (v15)

- Enemy posture is now tracked by the plugin itself (the game's gauge regenerated or was ignored): it grows when you
  deflect (`deflect_posture_damage`, the nearest enemy), when an enemy blocks your hit, and when you hit it
  (`posture_on_hit_enemies` 0.8). It recovers after 2.5 s (`enemy_posture_regen`). At 100 the enemy loses
  `posture_break_damage` (30%) of its life and starts again. The enemy bar shows this value.
- First-person aim with the hook no longer locks the camera: the view follows the found point only while a
  one-button hook is being thrown.
- `TENCHU_TRACE=hook` logs, twice a second while a hook point exists, the point, the camera, the player and where
  the ring is drawn. Send that part of the log if the ring is off the point.

## Hook aim by field of view (v16)

- The hook search only looks at what the camera shows: inside its field of view (48 degrees vertical, the horizontal
  one from the picture's shape), from the middle of the screen outwards. In the first column with a hookable point the
  HIGHEST point wins, so the hook goes to the top of the wall or the ledge, not the middle of the wall.
- The ring is drawn only while the point is on the screen: look at the ledge and it appears; a wall you do not see
  gives nothing.

## Posture and air hook (v17)

- The enemy posture bar also follows the drop of each enemy's own guard gauge (a block), so it fills even if the
  guard-break hook does not report the block; every reported block gives at least 10.
- `hook_in_air = true` (experimental): while jumping or falling, the one-button hook writes the current state into
  player+0x12C4 (the "state that can aim" the game keeps) and logs `[hook-air]` lines with the aim flags. If the hook
  still does not start in the air, send those lines.

## v18
- Shuriken and other aimed items: the hook assist only acts while the hook macro (double-tap LB) runs, and the
  probe that draws the marker restores the hook point it writes, so other items no longer snap to a reticle.
- Hook in the air uses the third-person view as on the ground.
- Posture bars: the enemy's bar floats above its head (smaller with distance, narrower for weaker enemies, scaled
  by its base life); yours is a small bar at the bottom.
- Lock-on target switch (`lock_switch = true`): while locked with RT, flick the right stick left or right. The plugin
  learns which player field holds the target (`[lock] target field learned` in TenchuZ.log); send the log if it
  never appears.

## v19
- Ground hook: the first LB press of the double tap is no longer sent to the game (the hook item fired by itself with
  the game's own aim, then the macro fought it: log showed state 34 during the aim phase). A single tap is replayed
  250 ms later, a hold passes through after 220 ms. In first person LB passes at once.
- Air hook: the log showed the game clears its aim gate (+0x12CC) every frame while the action kind (+0x1128) is 5
  (airborne), so LB did nothing. While the hook runs in the air the kind is set to 0 and the gate to 1.
- `[hook] fire at point ...` is logged when the macro fires.

## v20
- Air hook: the kind/gate fix moved into a runtime override of the player's aim gate (sub_823404C8, new line in
  `config/overrides.txt`: the module rebuilds once, about 2 minutes). The plugin's own write was overwritten by the
  game's state update before the aim code ran.
- Lock-on switch: pushing the right stick to a side (above ~50%) switches to the next target that way, repeating every
  600 ms while held. The target field is learned with gentler scoring, and the log says what it sees
  (`[lock] locked on, target field not learned: best +0x...`, `[lock] switch ... requested`).

## v21: the plugin's own systems
- Air hook (`hook_own_air = true`): the game's aim code refuses the hook in the air, so the plugin pulls the player
  itself. Double-tap LB in the air while looking at a wall or ledge (the marker is shown) pulls the character to that
  point (accelerating, 0.15-0.55 s; gravity is held off during the pull and a 0.35 s hang). No rope is drawn.
  The runtime exposes the probe's point to plugins (TzPluginApi::hookPoint). The overrides.txt line of v20 is removed.
- Lock-on switch: the plugin keeps its own target (the enemy nearest the middle of the view when the lock starts).
  Pushing the right stick to a side picks the next enemy that way and the plugin turns the camera to it by driving the
  right stick, so the character faces it and the game's lock-on follows. If the camera turns the wrong way, the game's
  right-stick X is inverted: tell me. Log lines: `[lock] own target`, `[lock] target A -> B`, `[hook-own] pull ...`.

## v22
- Lock-on switch: it only ran with `lock_on_latch` on (the default is off), which is why the log had no `[lock]` lines.
  Now RT held = locked, always.
- Air pull animation: the runtime can play a motion of player.m with the game's own call (sub_822CBAF8, on the game's
  thread, TzPluginApi::playMotion). The pull plays motion 281 (what the hook's throw step plays) and 282 halfway
  (the step after it); the jump/fall motion is restored at the end. Both numbers are `hook_motion_throw` and
  `hook_motion_pull` in combat.ini (-1 = none); they come from reading the game's hook code, not from seeing the
  animation, so try neighbours (283, 284, 0x11A..0x11C = 282..284) if they look wrong.

## v23
- The plugin's own pull now also drives the ground hook (`hook_own_air = true` covers both; the game's macro is bypassed).
  Phases: windup (0.16 s: the left stick is driven toward the point so the character faces it, throw motion plays) ->
  fly (accelerating, 0.15-0.55 s, pull motion) -> hang (0.22 s). From the ground the player is first put in the
  falling state (sub_822CAA18) so the floor does not hold it.
- Facing fix: the old pull moved the player without turning it, so a sideways player flew sideways. The stick drive
  turns the character to the target before and during the pull.
- Fling (the old "flies the other way" bug, kept as a mechanic): holding the hook button until the pull ends flings
  the player 750 units in the direction of the left stick (the camera forward without stick) on an arc.
- `[motion]` log lines say which player.m motion the logical ids 281/282 map to, the starting point for authoring a
  new animation file.

## Hook animation (tools/make_hook_motion.py)
`tools/make_hook_motion.py <player.m> <motion index> <out player.m>` writes an original pose timeline (ready -> throw
-> fly -> arrive: body leaning forward, throwing arm extended, legs trailing) over one motion of the game's
DATA/MOTION/player.m. The file layout is unchanged: only key values are replaced, resampled at the motion's own key
times, with no root motion (the plugin moves the player). The result is a private mod file
(`mods/files/<name>/DATA/MOTION/player.m`), never to be committed. The motion to replace is the one the log reports as
`[motion-map] logical 281 -> player.m motion N`. Motion 281 and 282 as raw indices are NOT the hook (they are other
animations), which is why the log is needed.

## v25: the hook's speed and walls
- Speed: the pull now has a constant cruise speed (`hook_pull_speed`, default 2000 units/s). The time follows the
  distance (0.12-1.6 s). Until v24 the time was clamped to 0.55 s, so a far point (over about 1000 units) was pulled at
  2500-3400 units/s and the player stepped 40-60 units per frame, through thin walls. The speed profile is a trapezoid
  (starts at 40%, full speed after 15% of the time, slows to 40% over the last 20%) and never goes above the cruise speed.
- Frame hitches: the pull has its own clock, and each frame adds at most 0.05 s to it, so a stutter slows the pull
  instead of teleporting the player.
- Walls: `hook_block_check = true`. Each frame, before it writes the new position, the plugin reads the player's
  position back. If the game has moved the player more than 25 units away from what was written, two frames in a row
  (its own collision pushing the player out of a wall), the pull ends. This is a guess about how the game reacts, so
  every pull now ends with a log line: `[hook-own] end (arrived|blocked|state|timeout|fling done): player at (...),
  N from the end point, largest push-back M`. The push-back number tells whether the game resists at all.
- `hook_keep_mirror = true` (experimental, off): during the fly phase the plugin writes the position (+0x70) but not
  its mirror (+0xD80), so the game's own collision may see the move. Try it if "blocked" never shows up in the log.
- `hook_standoff` (20) and `hook_rise` (45): where the pull ends, in front of the hook point and above it (were fixed).
- Still missing: a real line-of-sight test from the player to the hook point. The point is found by a ray from the camera,
  and the path from the player can be blocked where the camera's is not.

## v28: the game's own animations, a hook that curves in the air, and reachable points only
- The generated hook animation of v27 (`hook_anim.cpp`) is gone: motions 95 (throw) and 94 (pull) play as the game made them.
  `player.m` is not rewritten or redirected any more. If `<user folder>/generated/hook_anim_player.m` exists from v27 it is
  never used and can be deleted. `tools/make_hook_motion.py` stays only as an authoring reference.
- Timing follows those animations. The runtime reads the length of each motion from the header of the disc's own
  `DATA/MOTION/player.m` (`runtime/kernel/motion_info.cpp`, read-only, once; the log says `[motion-info] ...`). On the
  ground the pull starts when the throw is about 75% played (0.18-0.60 s); the pull animation starts together with the
  pull; the arrival is held until the pull animation has played out (0.15-0.50 s). `hook_throw_sec`, `hook_air_throw_sec`
  and `hook_arrive_sec` override this (seconds; -1 = from the animations). Each pull logs the lengths it used.
- In the air (`hook_air_momentum = true`) the pull does not stop the player: the throw plays while the player keeps flying
  with the speed it had, then the velocity follows the direction to the point (`hook_air_turn`, default 10), so the path is a
  curve out of the current speed. Speed never goes above `hook_pull_speed`.
- Wall check: the log of v25 showed that the game adds about 25-45 units of its own drift to the position every frame (mostly
  downward), which v25's check took for walls (14 of 27 pulls "blocked" in open air). The plugin now measures that drift
  while it holds still or coasts, and only a push beyond drift + 80 units for 3 frames in a row ends the pull. The end line
  of each pull shows the drift and the largest residual.
- Reachable points (`hook_path_check = true`): when the point search finds a hookable point, a second verdict of the game
  is run from the character's chest toward it. If its path is blocked the point is skipped and the search goes on (down the
  column, then the other columns, then a second pass with the columns in between). If every point found is blocked, the best
  one is still offered, as before. The log has `[hook] point search, last N probes: ...` every 400 probes: the number of
  probes that found a point, how many only had a blocked path, and how many candidates were skipped. If "skipped" stays 0
  the second ray starts where the first one does and the check changes nothing.

## v29: throw on the ground, the game's air animation, a hop instead of a drop, always facing forward
- Ground: the character stays on the ground while the throw plays and the hook flies out (`hook_rope_speed`, 4000 u/s; the pull
  starts when the hook has reached the point). Only then does it leave the ground (state 15) and play the pull animation.
- The plugin keeps the game's own animation playing during the throw, the pull and the arrival (the game's state handlers put their
  own animation back within a frame, which is why the pull animation was hardly ever seen). Thrown from the air it plays
  `hook_motion_pull_air` (284, the game's flagged variant) instead of 282; set it to 282 to play the same as on the ground.
- Arrival and fling are a hop under the game's own gravity (the float at 0x8200E600 is per ms^2: 0.00064 = 640 u/s^2): forward and
  upward speeds `hook_coast_*` / `hook_fling_*`, handed back to the game just after the top, so the fall starts slowly like after a
  jump. `hook_coast = false` stops where it arrives.
- Facing: during the whole hook the orientation rows of the player (+0x40/+0x50/+0x60, mirror +0xD50/+0xD60/+0xD70) are turned toward
  where it is going (18 rad/s), only if they look like an orientation (unit length, level); the log says `[face] ...` the first time.
  The left stick is still driven toward the same direction. `hook_face = false` turns the writes off.
- A pull the game's collision stops backs the player out 35 units (+8 up) and hands it back falling. Stand-off 35, rise 55.

## v30: the game's own hook (collision, animations, facing) with the own pull as a fallback
- `hook_native = true` (default): the plugin writes the hook point where the game's verdict keeps it (player+0x1140 and +0x1450) and
  sets the throw state (34). The game's handlers do the rest: the throw (logical 281), the zip with its own collision (the handler
  at 0x82364DA0 sets the frame's move vector at +0xD60 from the direction to the point and its own yaw at +0xDA0), the animations and
  the arrival. The zip speed (0x820242D4, units per ms) is set to `hook_native_speed`/1000 for the hook and restored after.
- If the state does not become 34 or 35 within 0.45 s the plugin's own pull takes over from the same point (the log says
  `[hook-native] the game did not start the hook`). `hook_native = false` always uses the own pull.
- The log shows every state change (`[hook-native] state N at T s, player at ...`) and the end (`end (done) after T s`). Holding the hook
  button when the zip ends still flings (the same hop as the own pull).

## v32: what the v30 log showed
- On the ground the game's own hook works: throw (state 34), zip (35) to the point, then the hang state 32 or a fall. The throw state waits a
  fixed 2 s (a timer at player+0x10E8, compared with 2000 ms by the handler at 0x82364654), which is the long pause before the zip.
  `hook_native_wait` (default: from the distance, 0.25-0.6 s) lets the zip go earlier by setting that timer past 2000.
- In the air the game never accepts its own hook (state 15 within 0.03 s in every air attempt), so the plugin's own pull now starts at once
  instead of after a 0.45 s fall. State 13 counts as air too.
- The `[ray]` lines need the module rebuilt: `config/overrides.txt` gained 823DC650 in v31, and a log with 263 host functions and no
  `[ray]` lines is from a module built before it.

## v33: the air arrival, and recognition at a roof's tip
- The flick and slide after an air hook was the arrival hop (`hook_coast`: 220 forward, 260 up under the game's gravity). In the air it
  is now off (`hook_coast_air = false`): the player stays pinned at the end point for the arrival hold and is then handed back
  without a push. The hop on the ground's own pull and the fling are unchanged.
- Point search, edge: after a point is chosen the search climbs in half-degree steps (the scan itself uses 2 degrees, 35-60
  units on a wall 1000-1400 units away) while a point is still hit close to the last one and higher. The point (and the end
  point built from it) now sits on the real edge of a roof's tip or ledge, not a step below it.
- Point search, body: the path check no longer tests the chest ray only. The same ray is cast from the feet and from the head
  (parallel to the chest ray), and a hit clearly short of where the wall should be (130 units) marks the point as blocked: an eave
  that the chest passes can still catch the feet or the head. Blocked points are skipped as before (and offered only if nothing
  else is reachable). The `[hook] point search` line in the log counts them.

## v34: facing in the air, and a marker that follows the distance
- Facing: the v33 log has no `[face]` line at all, so the strict check on the orientation rows (unit length, level forward row) failed on every
  pull and the character never turned: backward or sideways pulls in the air. The check now accepts any row of a plausible length (0.5-2)
  and keeps the rows' scale, turns at 24 rad/s, and logs `[face] cannot turn the character: rows ...` (at most every 5 s) when it still
  cannot, `[face] orientation rows accepted ...` (with the yaw field +0xDA0 next to the rows' angle) when it can, and `[face] the game
  rewrote the orientation` if the game turns it back after a write. Those lines say which of the three it is.
- Marker: it grows as the player gets closer (1x at a quarter of the reach, 0.55x at the reach) and dims and shrinks as it moves away, a slow
  pulse and an expanding ring when it is close, a fade in (0.07 s) and a fade out (0.17 s) instead of switching on and off, and a 0.25 s
  hold so a probe that misses for a moment does not blink it. A point farther than the reach is not found by the game's test, so the marker
  is gone there and comes back with the same fade when the player is close enough again.

## v36: facing by yaw, learned from walking; and a look for the throw state's clock
- The v34 log showed why nothing turned: the "orientation rows" at +0x40..+0x68 are zero (right, forward) or change like a velocity (the
  "up" row), they are not an orientation. The game keeps the yaw as an angle (+0xDA4 current, +0x10DC previous, +0xDA0 while turning) and
  rebuilds the orientation from it. The convention is unknown, so the plugin learns it while the player walks on the ground: it tries
  the two distinct ways to turn the heading (x, z) into an angle (it grows or shrinks with atan2(x, z); the other axis choices differ only by
  a constant), for both yaw fields, and keeps the one for which (yaw - angle) stays constant
  (at least 40 samples, at least 3 of 8 heading sectors, consistency 0.85 and 0.08 above the next form). The log says
  `[face] yaw convention learned from walking: ...` when it is done, and until then `[face] the yaw convention is not learned yet`
  when a hook asks for a turn. The hook then writes the yaw (current and previous) at 40 rad/s toward the direction of the pull. If the
  game turns it back, `[face] the game changed the yaw after it was written` says so.
- Throw state: the skip of +0x10E8 is logged but the zip still starts at 1.9-2.3 s in every ground hook of the v34 log, so the clock the
  state waits on is another field (or +0x10E8 is zeroed before the comparison). During the first three hooks the log now has
  `[hook-native] throw state discovery ...`: the value of +0x10E8 and of the step counter, and the floats of the player block
  (+0x1080..+0x117F) that grew by about the elapsed time in 0.24 s: the candidates for the real clock.

## v37: the air hook on the game's own zip, a pose like the game's, and the wall's normal
- Why the air hook flicked: it ended 55 units above the point and 35 in front of it, but the game's own zip ends where it is about
  165-182 units (3D) from the point (every ground hook of the logs), and hangs the character there (state 32). So the game's ledge logic
  snapped the character from the plugin's pose to its own: the flick.
- Air, first choice: the game's own zip. The point goes where the verdict puts it, the state is set to 35 straight away (the throw state
  34 is what the game refuses in the air) and `nativeFrame` watches it: if the state stays 35 and the player has moved 100 units, the game
  does the rest (movement with its collision, the turn, the hang at the end, like on the ground: `[hook-native] the game's zip works from
  the air`). If not (the state is not 35 after 0.10 s, or no movement in 0.6 s) the log says `the game did not keep the zip in the air`
  and the plugin's own pull starts. `hook_air_native = false` skips the attempt.
- The plugin's own pull (the fallback, and the ground when the native hook is off) now ends `hook_stop_dist` (175) units short of the point
  along the line from the player, like the game's zip, not above and in front. And when the wall's normal is known it keeps the end point at
  least `hook_wall_margin` (60) units in front of the wall (`[hook-own] end point moved ...`): thrown sideways along a wall, the old end
  point was inside it.
- The wall's normal comes from the point search (`hookFan`): after the point is chosen, one more hit 1.5 degrees to the side and one 1.5
  degrees lower make a plane with it (new API field `hookNormal`, toward the player; 0 when either ray misses).

## v41 (part 1): door peek on the wall-hug button (first try)
- Holding the wall-hug button (Y) for `door_peek_ms` (350) also taps R3 once: the game's own R3 looks through a door gap when a door is in
  front. The plugin does not know where doors are, the game decides. Without a door R3 opens the first-person view (press R3 to leave).
- Every R3 press (real or tapped) is logged for 2.5 s: `[peek] state N motion M kind K firstPerson F pos`. With one log of a real peek at a
  door the plugin can tell a peek from a plain aim (state/motion) and only tap R3 at doors.


## v41 (part 2): the door peek only on the wall-hug button
- From the v39 log: R3 at a door while standing (state 0) walks to the door and peeks (state 45, motion 518, kind 13; R3 again = motion 522,
  back to state 2/0); in the wall hug (state 16) R3 does nothing. The v39 tap never fired because the hug is a toggle: nobody held Y.
- Now (`door_peek_ms` = 300): a short press of Y = wall hug (an L3 click on release); held 300 ms = R3 for the game (if hugging, L3
  first to leave the hug, then R3 200 ms later); a press while peeking leaves it. The real R3 is not touched. `door_peek_ms = 0` restores the old behaviour. Everything is logged as `[peek]`.

## v41 (part 3): aim as an over-the-shoulder zoom, no fixed crouch
- The first-person aim view (eye at the head, any state except the door peek 45) is shown from behind and beside the head instead
  (`aim_shoulder*`), gliding in from the last follow camera over 0.25 s. Only the displayed camera changes; the direction is the game's. The
  macro hook (lb2) still hides its aim view as before. Log: `[aim] over-the-shoulder zoom on`.
- L3 no longer toggles a fixed crouch (`crouch_toggle` is ignored): L3 is the game's own again.

## v41 (part 4): the peek also from the crouch
- The v42 log: at the second door the real R3 peeked from state 6 (crouched: 6 -> 45, motion 517/521), and the long press was ignored
  there ("the peek needs state 0"): the long press now also runs in states 6 and 7. Away from a door the long press opens the first-person
  view (log: firstPerson 1), as an R3 does.

## v42: the shoulder zoom without a stick, and a slow walk while aiming
- The zoom showed only while the left stick moved: the test `eye-target distance > 1.0` is false when the game's aim camera has a unit
  distance and still (it passes only when the view moves). Now `> 0.001`, the head distance limit is 260, and when the zoom is not shown the
  log says why (`[aim] zoom not shown: state .. head distance .. eye-target ..`).
- `aim_walk` (true), `aim_walk_speed` (110 units/s at full stick): in the aim view (the shoulder zoom on) the left stick walks the character
  along the aim direction (forward/strafe) by writing x/z of the position (+0x70/+0x78 and the copy at +0xD80/+0xD88). The stick is zeroed
  for the game meanwhile (the right stick is untouched). No collision: it is slow, but walls are not checked yet. No walking animation.
  Log: `[aim] walking while aiming`.

## v43: the aim zoom and the aim walk only where the game really aims
- The v42 log: `[aim] walking while aiming` ran in states 160, 123, 36, 9, 5 and 2 (after hooks, hanging, odd camera states). The relaxed
  camera test of v42 took every non-follow camera near the head for the aim view, so the zoom was applied there and the left stick was zeroed
  for the game, which is a character that does not answer. Now the aim view needs state 0, 6 or 7 and no pull running.
- The air zip that ends in the hang state (32) before it has moved 100 units (a point that is close) counts as accepted, not "refused".

## v44: no throw-off after the hook, and a hook marker that only takes walls
- `hook_fling` (false) and `hook_coast` (false by default now): no fling when the button is held at the end of the hook, no hop on arrival;
  the character stays where the zip leaves it.
- The hook marker refuses ceilings, floors and the tops of roofs: the game's ray cast result buffer has the surface's normal (+0x60..+0x68)
  and attribute word (+0x24); the host keeps them from the verdict's own ray and `hook_max_normal_y` (0.5) refuses a point whose normal
  points up or down more than that. New plugin hook `hookRules` (maxNormalY and a list of attribute bits to refuse).
- Trees and the start area: their surface attribute is not known. Each new attribute the marker meets is logged once as
  `[hook-surface] attribute 0x... normal (..) at (x, y, z)`; with the position of a tree or of the start area in the log, put that
  attribute (hex) in `hook_reject_attr = 0x..., 0x...` and those surfaces are refused (a point is refused when its attribute has all the bits of an entry; v47).
- Rebuild note: native_overrides.cpp changed (the ray override), so delete `%APPDATA%\TenchuZRecomp\tenchu_game.dll`.

## v45: parry window, posture bar of the enemy, and a study of the guard and the stagger
- `deflect_window_ms` is 200 now (12 frames at 60 fps; it counts from the press of the guard).
- Enemy posture bar: it no longer recovers 2.5 s after the last hit. `posture_hold_ms` (3000) with no recovery after the last hit or block,
  plus `posture_hold_per_hit` (300 ms per recent hit, at most `posture_hold_max_extra` 2000): a string of hits keeps the bar up longer.
  Then it recovers from a quarter of `enemy_posture_regen` (9/s, was 12) to full over `posture_ramp_ms` (1500). Below half life the
  recovery is multiplied from 1 down to `posture_low_life_regen` (0.25) at no life.
- Not done: the guard's speed and the recovery from the stagger. The states of the game for them are not known. The log now has
  `[guard] +N ms state .. motion ..` (800 ms after each LT press, 14 times) and `[hit-stun] +N ms state ..` (1.8 s after each hit taken, 14 times).

## v46: the Y long press looks for a door without opening the first-person view
- From the logs: with a door the game answers the R3 with state 45 (motion 517) within one sample (150 ms); without a door it opens the
  first-person aim only after ~1.4 s. So the long press now sends R3, keeps the third-person camera on the screen meanwhile, and:
  state 45 -> the peek runs as the game has it (its own first-person view at the gap is the peek itself);
  no state 45 after 500 ms -> R3 again (leaves the aim before it shows), the camera comes back 1.2 s later. Log: `[peek] door found` / `[peek] no door`.

## v47: marker reports, no posture system, a faster guard, a dot on the lock-on target
- The v44 log: the marker accepted tall flat walls (planes x = -2139, -2099, -2130, -999 and z = 3300, 3700, 3731 at heights 450-780 above
  the ground: probably invisible collision or the map's limits) and the surface attributes vary a lot (0x4xx, 0x5xx, 0x2xxx, 0x42xx...), so
  they cannot be listed by guess. Back = "this marker is wrong": it logs `[hook-bad] attribute .. normal .. hit .. height .. distance ..`
  and bans that attribute (all its bits) until the game closes. Send the log: the ones you reported give the rule.
- `posture_system = false`: no enemy posture, no break, no bars (the game's own guard gauge stays).
- `deflect_from_guard` (true): the 200 ms window counts from the guard state (3), which the game enters ~100 ms after the LT press (v45 log).
- `guard_fast`: LT standing/running -> setState(3) at once. `guard_cancel_stun`: LT in the stagger (states 46, 49, 50 of the v45 log) -> guard.
  `stun_max_ms` (450): those states end after that long; `guard_hit_ms` (250): the reaction to a blocked hit (state 4). Logs `[guard]`, `[stun]`.
- `lock_dot`: a white dot on the locked target (the game's target field when learned, otherwise the plugin's own), at chest height.
- Rebuild note: native_overrides.cpp / plugins / overlay changed, so delete `%APPDATA%\TenchuZRecomp\tenchu_game.dll`.

## v48

- **Pulo alto (LT + A)**: `guard_fast` agora vem desligado (ele forçava o estado de guarda no instante do LT e engolia o A); `block_delay_ms` 110. A janela do perry conta a partir do estado de guarda (`deflect_from_guard`), então o atraso não come o perry. `guard_cancel_stun` e os limites de atordoamento continuam.
- **Bolinha do lock-on**: posição do alvo e câmera lidas no mesmo instante, na thread do jogo (`lockDotScreen`), sem defasagem. Altura em `lock_dot_height` (115).
- **Retícula**: `hook_reject_attr` aceita `valor` exato ou `valor/máscara`; padrão `0x500/0xFFFFFF00` (classe 0x5xx: paredes da área inicial). Continue usando o botão Back para reportar pontos errados.

## v49

- Guarda voltou ao comportamento anterior: `guard_fast`, `guard_cancel_stun`, `stun_max_ms` e `guard_hit_ms` desligados por padrão (o texto do combat.ini ainda trazia `guard_fast = true`, por isso o v48 não resolveu); `block_delay_ms` 90.

## v50

- Retícula: sem ponto de reserva com caminho bloqueado; todo ponto passa por (1) superfície (normal do motor, atributo, esferas banidas), (2) caminho livre do corpo (também depois de "subir até a borda"), (3) plano de 3 raios (`hook_plane_check`): três acertos próximos formam uma parede inclinada o bastante; teto, topo, aresta fina e galho são recusados.
- Back agora bane uma esfera (`hook_ban_radius`, 600) em volta do marcador e escreve no log `hook_reject_pos = x y z r` para colar no ini (`hook_reject_pos = x y z r; x y z r`).
- Novo hook de plugin `hookBans`; `hookAssist` bit 4 = plane check.

## v51

- `hook_max_height = 400`: pontos de gancho mais de 400 acima dos pés são recusados (os 3 reports do Back no log estavam 426–472 acima, em atributos diferentes: caixa de colisão alta invisível). 0 desliga.

## v52

- `hook_max_height` voltou a 0 (desligado): o limite de 400 recusava também bordas de telhado legítimas e deixava o marcador no meio da parede. Os pontos errados reportados com Back entram como esferas fixas em `hook_reject_pos` (raio 400).

## v53

- Removida a regra padrão `hook_reject_attr = 0x500/0xFFFFFF00`: no log a classe 0x5xx recusava ~22 mil pontos (paredes legítimas da área inicial). Ficam só as esferas de `hook_reject_pos`.
- Novo diagnóstico `[hook-miss]`: quando a busca não oferece ponto, a cada 1,5 s (até 60 linhas) o log diz quantos pontos foram recusados por motivo (normal horizontal, atributo, área banida, plano, caminho bloqueado) e a primeira superfície recusada, com atributo, normal e posição.

## v54: the hook marker judged by geometry (edges), not by lists
Why the lists failed (from the v53 log and report): of the "nothing offered" lines, the dominant reason was "banned area/height" (up to 173 candidates per
search): the five default spheres (radius 400) and the Back bans (radius 600) covered the very wall (x about -2100..-2139, y 400-610) where the ground
hooks of the earlier logs had worked. "horizontal" came second (1603 refusals): the points the verdict gives for the underside of an eave, or of a
gate roof like the one in the photo, face down, and the "walls only" rule refused all of them. Both rules were written against real problems (markers
on ceilings, in the sky, in the middle of a wall) but cut real hooks too.
- A hook point is now an EDGE, judged with rays the plugin casts itself (`rawRay`: the game's scene ray cast, ABI from the [ray] log in COLLISION_NOTES.md;
  nothing about the 14.5-degree or reach rules of the verdict, no attribute rules). The verdict still supplies the candidates (its reach and its own
  rules), each candidate is first climbed to the top of its column in half-degree steps, then:
  - the surface faces up (a floor, a roof's top): refused;
  - a wall (faces sideways): two horizontal rays toward it, 30 and 65 units above the point, must find nothing close (the wall must not go on above the point:
    that is the middle of a wall, or of an invisible box);
  - the underside of something (faces down): an eave or ledge only if the surface ends within 50-90 units toward the player (a ray up from there finds nothing);
    a ceiling goes on and is refused.
  Up to three candidates per column are judged; each judgement is kept for 4 s per 40-unit cell and at most 6 new ones are made per search.
- Before any of that the plugin checks that its own rays work: a ray straight down from the player must hit the ground under it at the same x/z. The log says
  `[ray] own rays work: ...` or `[ray] own rays do not work ...` (then the old filters of v53 stay in use). `hook_edge_mode = false` also brings them back.
- Removed: the default `hook_reject_pos` spheres; `hook_ban_radius` is 150 (was 600); `hook_plane_check` is false (it failed on thin eaves, edges, by design);
  the body check (feet and head rays) is dropped in edge mode: only the chest ray, since the game's own zip does the collision now.
  The Back button and `hook_max_height` still apply in edge mode.
- The wall's normal for the plugin comes straight from the engine's result (not from three extra rays) in edge mode.
- Log: `[hook] edge test, last 400 probes: N wall edges, N mid-wall refused, N eave edges, N ceilings refused, N up-facing refused, N unjudged`. If the marker is
  missing where it should be, those numbers say which rule refused it; "unjudged" counts eave candidates whose surface the baseline ray could not find (they are accepted).
- `[hook-native] throw state discovery 2`: the v36 look at +0x1080..+0x117F found no clock ("none" in the v53 log), so the comparison now covers +0x1000..+0x13FF as floats
  and integers.

## v55

- LB duplo (gancho) não funcionava com a câmera que não é a de seguimento comum (câmera do lock-on, câmera empurrada por parede, câmera do mouse): o plugin a tratava como primeira pessoa e deixava o LB passar. Agora só conta como primeira pessoa quando o olho está a menos de 200 do personagem (`g_headDist`). O log escreve `[hook] LB double tap ignored: ...` quando ainda ignora o toque.

## v55: estudo do multijogador

- Relato: no multijogador só o anfitrião consegue usar os comandos do mod. Hipótese: o plugin age no ponteiro global do jogador (`*0x82B58A58`), que no cliente pode ser o personagem do outro jogador.
- Novo log `[players]` a cada 2 s (até 60 linhas): ponteiro global, todos os atores de tipo jogador (ponteiro, estado, posição, vida) e o analógico/botões do controle local. Rodar uma partida a dois e mandar o `TenchuZ.log` das DUAS máquinas; o ator que se mexe com o controle local é o que o mod deveria usar.
- Sem mudança de comportamento ainda.

## v56: multijogador, o mod age no personagem desta máquina
- `runtime/kernel/local_player.h`: com dois ou mais atores de jogador, o local é o que está sob o alvo da câmera do jogo (15 quadros seguidos e pelo menos 40 unidades mais perto que o atual). Com um só jogador nada muda (ponteiro global).
- Plugin, gancho/retícula do runtime e cheats usam essa escolha (`TzPluginApi::localPlayer`).
- A guarda/deflect do plugin não é mais aplicada ao outro jogador; o outro jogador não conta mais como inimigo na barra de postura por bloqueio.
- Log: `[players] local character is X (global Y)` na troca; as linhas periódicas marcam `= LOCAL`.
- Não testado em partida a dois.

## v57: modo seguro em rede (`net_safe`)

- Evidência dos logs de uma partida a dois (anfitrião e cliente, os dois lados): o gancho no chão parava no estado 34 até o tempo limite de 5 s sempre que o jogador era o **cliente** (nos dois logs: o amigo como cliente, e o dono como cliente depois de trocarem o anfitrião); como anfitrião tudo funcionava (gancho no ar, estado 35, e depois o gancho no chão do amigo chegando ao estado 35). Nunca havia dois atores de jogador na lista (`[players]`), então o problema não era o ponteiro global.
- Causa provável: o mod escreve estado e posição no personagem (estado 34/35, posição na puxada própria, estados da guarda rápida, caminhada ao mirar). Na rede o personagem pertence ao jogo de rede: no cliente o estado forçado não avança.
- `net::playActive()` (runtime/kernel/imports_net.cpp): verdadeiro quando pacotes do jogo (UDP 11000) passaram nos últimos 3 s; exposto ao plugin como `TzPluginApi::netPlay`.
- Com `net_safe = true` (padrão) e partida em rede: o gancho usa a macro de botões do jogo (R3 de mira, depois LB) em vez do arremesso/puxada própria; sem caminhada ao mirar (o analógico fica com o jogo); guarda rápida, corte de atordoamento e tetos de atordoamento não forçam estado. Entradas (LT bloqueia, lock-on, câmera, espiada) seguem iguais. Log: `[net-safe] ...` na troca.
- Não mexe nos multiplicadores (corrida, pulo, dano): valem para quem tem o mod; para evitar diferença entre máquinas os dois jogadores devem usar a mesma versão e o mesmo `combat.ini`.
- Não testado em partida a dois.

## v59 (hot fix)
- Marker and hook reach: `hook_marker_range` (default 800 units, 3D from the chest; a character is about 175 tall; 0 = off). Until v58 the marker covered the game's whole reach
  (`grapple_range` 1.5 x 1100 = 1650 units). The plugin hands the limit to the runtime as a ban entry with radius -2 (the value is the distance); the point search drops
  candidates farther than that, and the marker's size follows it (full size within a quarter of the range, small and dim at the range).
- Ground hook, throw wait: the log of v58 shows state 35 at 1.87-2.87 s in every ground hook, later the later the "timer skip" was written (skip at 0.27 s -> 1.87 s, at 0.53 s -> 2.87 s): the skip
  of +0x10E8 does nothing useful, and the discovery lines found no field that counts the time (+0x10E8 stays 0.0-0.9 in the throw state). `hook_native_force = true` (default) requests
  state 35 after the throw animation (the same request that works from the air); if the game is still in state 34 0.3 s later the timer skip is used again (the log says which).
- Aim zoom and thrown items: the over-the-shoulder aim camera moved the eye back (150) and to the side (45) and left the target where it was, only 100 units ahead of the head, so the
  view direction was turned by atan(45 / 250), about 10 degrees to the side and 3 down. Everything the game throws along the view (shuriken, arrows) went that far off the aim; the hook
  had its own correction. The target now moves with the eye (a pure translation), the direction is the head's. What is left is the parallax of the offset: the item flies along the
  aim line from the head, not from the shoulder camera (`aim_shoulder_offset` 45 makes it pass 45 units beside the crosshair line; a smaller offset shrinks that).
- Door peek: when there is no door the character stays in the aim view until the second R3: the probe waited 500 ms, then held R3 for 200 ms. The game answers a door in 33-34 ms in the
  logs, so the wait is 260 ms and the cancel press 140 ms. With a door nothing changed: the log shows the walk to the door with the third-person view (about 0.9 s, the last 0.6 s moves
  less than 4 units) and the first-person view (kind 13) only after it; that part is the game's own camera, and is not touched yet.

## v60 (correção do pacote)

- O erro de compilação do v59 (`no member named 'playActive' in namespace 'tz::net'`) veio do **meu pacote do v57**: faltavam nele `runtime/kernel/imports_net.cpp` e `runtime/net/session.h` (definição e declaração de `net::playActive()`). O pacote passa a levá-los. Nenhuma lógica nova.

## v61/v62 (ícones de botão por dispositivo)

- O port já trocava os ícones do Xbox por PlayStation/Nintendo conforme o controle usado (`[input] button_prompts = auto`). Agora o modo **auto** também detecta **teclado/mouse**: o último
  dispositivo pressionado (tecla/botão do mouse, ou botão/analógico do controle) decide. A troca só é aceita a cada 1,2 s, para quem usa os dois não ver os ícones piscando.
- Novo estilo **Keyboard** (`button_prompts = keyboard`, também no menu F1 e em Opções > Recomp Settings): cada ícone (A/B/X/Y, LB/RB/LT/RT, Start/Back) vira a **tecla ligada a ele**
  em `[keyboard]` (ex.: SPC, M1, F, Q, TAB), desenhada com fonte vetorial própria. Se você trocar um bind no F1, os ícones são redesenhados. Botão sem tecla ligada fica como estava.
- Arquivos: `runtime/host/input.{h,cpp}` (`noteInputDevice`, `lastInputDevice`, `promptKeyLabel`), `runtime/host/gamepad.cpp`, `runtime/gpu/d3d11/button_prompts.{h,cpp}`,
  `runtime/host/settings.{h,cpp}`, `overlay.cpp`, `recomp_options.cpp`. Mudança de runtime: apagar `%APPDATA%\TenchuZRecomp\tenchu_game.dll`. Não testado no jogo.
- v62: o pacote v61 levava `settings.h/.cpp`, `overlay.cpp`, `recomp_options.cpp` e `gamepad.cpp` de uma versão antiga e apagava campos novos (`lightSources`, `consoleGamma`, `cheats`, dead zones...), o que quebrou o build (`no member named 'lightSources'`). Refeito em cima das versões atuais do repositório original; só as linhas do botão/teclado mudam.

## v63 (correção do build e segurança de build)

- O build do v62 falhou com `'host/launcher_link.h' file not found`: o `overlay.cpp` e o `recomp_options.cpp` do v62 vieram de uma base **mais nova** que a deste repositório e incluem
  `host/launcher_link.h` e `host/menu_look.h`, que o repositório não tem. Agora os dois vão no pacote como cabeçalhos mínimos (só `inline`, sem `.cpp`, sem mudar o CMake): sem botão "Open
  Launcher" e o menu continua com a fonte do sistema, sem o logo do disco e com a paleta que este fork sempre teve. Se um dia vier um merge do projeto de origem, apague os dois e use os reais.
- `ImGuiCol_NavCursor` só existe a partir do ImGui 1.91.4: com versão anterior o código usa `ImGuiCol_NavHighlight` (o mesmo anel).
- `tools/preflight.py` (primeiro passo do job Windows): lista de uma vez includes de projeto sem arquivo, fontes do CMake que não existem, fontes de `runtime/` que o CMake não compila (aviso),
  membros da API do plugin que não existem (`g_api->x`, `api.x =`), chamadas `plugins::x()` que o `plugins.h` não declara, e `CHANGELOG.md` ausente ou sem itens. `tools/check_patch.py`: a checagem
  de um pacote antes de ser entregue. `docs/RELEASE_CHECKLIST.md`: as regras. `CHANGELOG.md` + `tools/release_notes.py`: notas de cada release (changelog + commits) e `repo-files.txt` anexado.
