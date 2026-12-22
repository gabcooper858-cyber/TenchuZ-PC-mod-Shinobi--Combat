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
