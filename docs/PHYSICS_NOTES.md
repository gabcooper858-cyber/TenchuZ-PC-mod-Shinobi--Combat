# Game physics (Tenchu Z), read from default.xex

Units: world units (about 1 per cm), time in **milliseconds** for the formulas (the frame time is the float at 0x82B57824, in ms).

## Movement model
- Every actor holds a **displacement vector for the current frame** at +0xD60 (x), +0xD64 (y), +0xD68 (z) (w at +0xD6C). The state handlers
  fill it (walking from the stick, the jump curve, the hook zip), then movement code applies it with collision and stores the position at
  +0xD80/+0xD84/+0xD88 (copied to +0x70/+0x74/+0x78). The yaw is +0xDA4 (+0xDA0 while turning, previous in +0x10DC); the action state is +0x1220 with
  a step counter +0x1224 and a jump type +0x10D8.
- Horizontal collision: sub_822CD1A0 takes the x/z displacement, rotates it by the yaw (sub_82273650 is sin/cos) and probes the world with
  segment queries (sub_823DCDC0, next to the ray cast sub_823DC650); sub_822CD0F0 zeroes +0xD60/+0xD68 when a probe hits a blocking surface
  (attribute tests 0x00800000 and (attr & 0xF00) == 0xA00 let some surfaces through). So a wall does not push back: it removes the part of
  the move that goes into it (and the game slides along by trying the components).
- The hook zip (state 35, handler 0x82364DA0) writes displacement = normalize(point - position) * speed * frameMs (speed float 0x820242D4);
  another chase state (0x822E3440) writes displacement = (point - position) * k each frame. Both rely on the same collision.

## Jump (states 11/12, handler 0x822E2EB4)
- Table 0x829D4998, 32-byte rows indexed by the jump type (+0x10D8): words +0/+4/+8/+0xC are motion ids (start, rise, fall, landing; 0 = none),
  +0x10/+0x14 floats (3000 / 400 on the normal rows: air steering), **+0x18 = T, +0x1C = H**.
- Height curve (sub_822CAF88): y(t) = H * (1 - ((t - T) / T)^2), t in ms since take-off, T = time to the top in ms, H = height in units: a
  parabola that is 0 at t = 0 and t = 2T, with its top H at T. Each frame the vertical displacement is y(t) - y(t_prev), clamped to a floor.
  Normal jump row 0: T = 367 ms, H = 170 (effective gravity 2H/T^2 = 2524 u/s^2, launch speed 2H/T = 926 u/s). Running jump row 1: T 410, H 250.
  Other rows: 4 = (400, 150), 5 = (600, 200), 6/7 = (500, 340), 8/9 = (300, 150), 12 = (670, 500), 13 = (400, 300). The plugin's jump_height scales H.
- After the rise the character falls (state 15, sub_822CAFF0): y = -g t^2 with g = 0.00064 (float 0x8200E600, units per ms^2) and t starting at
  310 ms (float 0x8200E604): the fall starts at 2 g t = 0.397 u/ms = 397 u/s and speeds up by 2 g = 1280 u/s^2; the per-frame drop is
  clamped to -100 units (float 0x8200EA4C, per frame, so the cap depends on the frame rate).
  That start speed is why a hook release or a hop is followed by a quick fall: the fall always starts at 397 u/s, not from rest.

## What this means for the plugin
- Moving by writing the position bypasses everything above (collision, ground snap, ledge rules). Better: add to the displacement
  (+0xD60/+0xD64/+0xD68) before the movement code runs (an override of sub_822CD1A0 that adds the plugin's step first) so the game's own collision
  resolves it. The `[phys]` log lines (v35) show the displacement and positions of the game's own zip to confirm the order.
- A hop that feels like the game's jump: use y(t) = H (1 - ((t - T)/T)^2) (for example T 367, H 120) instead of a fixed upward speed, and hand over to the
  fall (which starts at 397 u/s) only after the top.
- Facing: the yaw field is +0xDA4; the orientation rows are rebuilt from it (virtual slot +0x88), so turning means writing +0xDA4.

## Still unknown
- The vertical collision step (ground snap, ceilings: the readers of +0xD64 around 0x822DBAF4-0x822DCCA4 and 0x82303B00), and what +0x10/+0x14 of the jump rows
  do (steering acceleration and cap, by their values).
