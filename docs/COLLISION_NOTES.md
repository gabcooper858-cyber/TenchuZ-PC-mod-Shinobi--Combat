# Collision notes (Tenchu Z), for the plugin's own collision test

What static reading of default.xex gives so far (addresses are guest addresses; nothing here is game data, only facts about code).

## Scene ray cast: sub_823DC650
- Called by the hook verdict (sub_82363860 at 0x82363960) as `r3 = result buffer (player's stack, 0xC0 bytes in), r4 = 0, r5 = 1, r6 = 0`. The
  ray (start and direction/end) arrives in vector registers (VMX128; this repo's disassembler script does not decode them).
  With r3 = 0 the function uses a buffer of its own on its stack.
- Big function (0x7A0-byte frame). Globals at 0x833B0000 + offsets: `+0x1DBD` an enable byte (0 = the call returns at once), `+0x1DE0` a count (at most
  0x40) of objects tested one by one through sub_823DA1F0, `+0x1ED8` their per-object enable bytes, `+0x1DE8` a second count of
  static parts tested through sub_823CC8A0, `+0x23A8` their table. The result's return value (r3, low byte) is "hit".
- The verdict reads from the result buffer: the surface attribute word (bits 0x44 reject a hook point) and the hit position (it then needs the
  hit within 1100 units of bone 24 and the ray length 1400).
- To use it from the plugin the vector inputs must be known. native_overrides.cpp therefore logs the first calls (`[ray] call N caller ... in: vK(x,y,z,w) ...`
  and the result buffer as floats/words, next to the player and camera positions). Reading such a log pairs each ray with the camera/player
  numbers and gives which vector register is the start and which the direction.

## Player movement and the hook zip (state 35)
- Handler at 0x82364DA0: direction = (hook point at player+0x1140) - (player position), normalized; distance this frame = zip speed
  (float at 0x820242D4, units per ms) * frame ms (0x82B57824) via sub_822CAF78; the displacement vector is stored at player+0xD60;
  the yaw is stored at player+0xDA0 (and the previous one kept at +0x10DC) and applied through virtual slot +0x88. The game's own movement
  and collision then use that displacement: the plugin does not need to move the player in this mode.
- Position fields: +0x70/+0x74/+0x78 and the copy at +0xD80/+0xD84/+0xD88. Gravity: float at 0x8200E600 (per ms^2; 0.00064 = 640 units/s^2).
- Jump table at 0x829D4998: 32-byte rows; +0x18 = 367/410 (speed), +0x1C = 170/250 (height).

## What is still unknown
- Which vector registers carry the ray, and the layout of the result buffer (the log answers both).
- How the character's movement is clipped against walls (the displacement at +0xD60 is consumed by code after the state handler): a log of
  position / +0xD60 / +0xD80 in state 35 would show whether the game resolves it before or after the plugin runs.

## Decoded from the v33 log (sub_823DC650 from the hook verdict, caller 0x82363964)
- Arguments: r3 = result buffer, r4 = 0, r5 = 1, r6 = 0. The ray is in two vector registers, lanes numbered as the host struct prints them
  (f32[0..3]): **v1 = start, v2 = end**, each as (f32[0] = junk/w, f32[1] = z, f32[2] = y, f32[3] = x). v0 (not an argument, scratch) holds
  end - start. Example: eye (-5, 123.9, -571) gave v1 = (10.0, -571.0, 123.9, -5.0), and v2 = v1 + v0 with v0 = (-92.8, 1952.5, 773.1, 0.0)
  (length ~2100 = the 1400 ray x grapple_range 1.5). f32[0] of v1/v2 varies from call to call and does not look like an input. v3...v8 are
  leftovers of the caller (the camera caller at 0x823E3CB4 has them zero), probably not arguments.
- Result buffer (floats from the dump): +0x00/+0x04/+0x08 = hit position (x, y, z); +0x0C a float (-31.3 / -21.9 on the hits seen); +0x20 = the
  squared distance start -> hit (873484 for a hit at (-5, 468, 298) from (-5, 124, -571)); +0x24 an integer (the surface attribute word,
  1761 / 1764 / 1833 / 3348 in the samples); **+0x60/+0x64/+0x68 = the surface normal (x, y, z)**: (0, 0, -1) for a wall facing the camera,
  (0.66, 0, -0.74) for an angled one. +0x30.. +0x58 hold three more points per hit (probably the triangle).
- r3 low byte on return = hit. To call it from the host: reserve a buffer above the callee's frame (`ctx.r1 -= 0x100`, buffer at the new r1,
  restore r1 after), set r3..r6, v1, v2 (and v0 = v2 - v1), call __imp__sub_823DC650. A self-test is easy: cast the verdict's own ray (eye ->
  eye + direction x length) and compare the hit with the point the verdict keeps at player+0x1140; if they differ the ABI guess is wrong.
- Not decoded yet: what f32[0] of the vectors is (if it is a radius or a cell id), and the r5 flag.
