#pragma once
// Plugin loader (plugin_api.h): finds DLLs in <exe folder>/plugins and <mods folder>/plugins the
// first time a hook is needed, and chains their hooks. With no plugins every call is a no-op.
#include <cstdint>

#include "kernel/plugin_api.h"

namespace tz::plugins {

void applyFrame();
// The actor of this machine's character (kernel/local_player.h), 0 when there is none.
uint32_t localPlayer();
// The game's own gameplay camera, before plugins move it: tells which player actor is the local one.
void noteGameCamera(const float* eye, const float* target);
void noteInput(uint8_t leftTrigger);
void adjustDamage(uint32_t target, uint32_t attacker, double& damage);
double adjustGuardGauge(uint32_t character, double gauge);
float runSpeedScale();
double landingStaggerHeight(double original);
double grappleRayLength(double original);
void adjustCamera(float* eye, float* target);
void filterPad(TzPad& pad);
bool hookAssist();
// The plugin asked the hook point search to check that the way from the character to the point is clear (hookAssist bit 1).
bool hookPathCheck();
bool hookPlaneCheck();
// The hook point search judges each candidate by the geometry around it (edges) instead of lists of attributes, spheres and heights (hookAssist bit 8).
bool hookEdgeMode();
// The plugin's rules for hook points (maxNormalY 1 and no attributes when there is none): returns how many attributes.
int hookRules(float* maxNormalY, uint32_t* attrs, int max);
float motionSeconds(int motion);
int rightSign();
int hookPhase();
int postureHud(float* player, float* enemy);
// The last hook point the marker probe found (see TzPluginApi::hookPoint).
int probedHookPoint(float* out3);
int probedHookNormal(float* out3);
int probedHookSurface(uint32_t* attr, float* normal3, float* hit3);
int lockDot(float* xyz);
int hookBans(float* out, int max);
int requestMotion(int motion);
int requestState(int state);
int postureEnemies(TzPostureEnemy* out, int max);
// Projects a world point with the camera last shown: view-space x/z and y/z. false when unknown or behind the camera.
bool projectWorldPoint(const float* point, float& tx, float& ty);
bool lockDotScreen(float& tx, float& ty);

}  // namespace tz::plugins
