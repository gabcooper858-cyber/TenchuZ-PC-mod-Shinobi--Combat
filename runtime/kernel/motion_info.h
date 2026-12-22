#pragma once
// Read-only facts about the game's own animations, taken from the player's disc (nothing is modified or stored).
namespace tz::motioninfo {

// Length in seconds of a motion of DATA/MOTION/player.m (the length its header stores, in ticks of 1/4800 s); 0 when the
// file cannot be read or the motion is unknown. The first call reads the file once.
float seconds(int motion);

}  // namespace tz::motioninfo
