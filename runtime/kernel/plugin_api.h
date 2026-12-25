#pragma once
// Plugin ABI (version 1): a DLL in <game folder>/plugins/ (or mods/plugins/) that changes how the
// game plays without rebuilding TenchuZ.exe. Plain C types only, so any compiler can build one;
// this header is all a plugin needs. The DLL exports
//     int TzPluginInit(const TzPluginApi* api, TzPluginHooks* hooks);
// which fills `hooks` and returns 0 (anything else unloads the plugin). Every hook may be null.
// All hooks run on the game's own threads: keep them fast and never block.
// Guest addresses are Xbox 360 virtual addresses (0x82xxxxxx); load32/store32 are big-endian
// aware (they read and write the value as the game sees it). See docs/PLUGINS.md.
#include <stdint.h>

#define TZ_PLUGIN_API_VERSION 1

#ifdef __cplusplus
extern "C" {
#endif

// Player 1's pad as the game is about to read it (XInput layout: buttons 0x1000 A, 0x2000 B, 0x4000 X,
// 0x8000 Y, 0x0100 LB, 0x0200 RB, 0x0040 L3, 0x0080 R3, 0x0010 Start, 0x0020 Back, d-pad 1/2/4/8).
typedef struct TzPad {
    uint16_t buttons;
    uint8_t leftTrigger, rightTrigger;
    int16_t leftX, leftY, rightX, rightY;
} TzPad;

typedef struct TzPluginApi {
    uint32_t version;  // TZ_PLUGIN_API_VERSION of the game
    uint32_t size;     // sizeof(TzPluginApi) in the game
    uint32_t (*load32)(uint32_t guestAddress);
    void (*store32)(uint32_t guestAddress, uint32_t value);
    void (*log)(const char* utf8Line);              // into TenchuZ.log
    int (*traceEnabled)(const char* category);      // TENCHU_TRACE=<category>
    int (*cheatEnabled)(const char* cheatId);       // F1 > Cheats toggle by id ("jump", "gravity", ...)
    const char* modsDirUtf8;                        // the mods folder (next to TenchuZ.ini)
    // The hook point the marker probe found a moment ago (world x, y, z): 1 = valid (under 0.4 s old), 0 = none.
    int (*hookPoint)(float* out3);
    // Plays a motion (animation) of the player: the id is an index of player.m (the game's own call, sub_822CBAF8). Runs at the
    // next camera copy of the frame. Returns 1 when queued.
    int (*playMotion)(int motion);
    // Sets the player's action state (the game's sub_822CAA18, e.g. 15 = falling). Queued like playMotion.
    int (*setState)(int state);
    // Length in seconds of a motion of player.m (the game's own animation, read from the disc): 0 = unknown. Check that
    // `size` covers this field before calling it.
    float (*motionSeconds)(int motion);
    // The wall's unit normal (toward the player) at the hook point of the last probe: 1 and fills out3, 0 when not known. Check `size`.
    int (*hookNormal)(float* out3);
    // The surface of the point the hook marker shows: attribute word, unit normal, hit position. 1 = filled in, 0 = no marker. Check `size`.
    int (*hookSurface)(uint32_t* attr, float* normal3, float* hit3);
    // The actor of this machine's character (in a network game it may not be the game's global *0x82B58A58). 0 = none. Check `size`.
    uint32_t (*localPlayer)(void);
    // 1 while a network game is running (the title's game packets seen in the last 3 s), 0 offline. Check `size`.
    int (*netPlay)(void);
} TzPluginApi;

typedef struct TzPostureEnemy { float x, y, z, fill, maxLife; } TzPostureEnemy;

typedef struct TzPluginHooks {
    uint32_t version;  // set to TZ_PLUGIN_API_VERSION
    uint32_t size;     // set to sizeof(TzPluginHooks)
    const char* name;  // shown in the log

    // Once per frame, between two frames.
    void (*applyFrame)(void);
    // Every poll of player 1's pad: left trigger (guard) 0-255.
    void (*noteInput)(uint8_t leftTrigger);
    // Damage routine: may rewrite *damage (positive hits only are worth touching).
    void (*adjustDamage)(uint32_t target, uint32_t attacker, double* damage);
    // After a blocked hit: `gauge` is the guard gauge left after it; return the gauge to use.
    double (*adjustGuardGauge)(uint32_t character, double gauge);
    // Factor for the player's top run speed.
    float (*runSpeedScale)(void);
    // Fall height above which a landing staggers (the game's own: 600); return the one to use.
    double (*landingStaggerHeight)(double original);
    // Grappling hook aiming ray (the game's own: 1400 units); return the length to use.
    // (Added after the first release: older plugins leave it null.)
    double (*grappleRayLength)(double original);
    // The gameplay camera as the renderer gets it each frame: eye[4] and target[4] (x, y, z, w) in
    // world units, both modifiable. Cutscene and first-person cameras pass through too: check
    // distances before moving them. (Added after the first release: older plugins leave it null.)
    void (*adjustCamera)(float* eye, float* target);
    // Player 1's pad at every poll, after the game's remapping and before the game reads it: change
    // the fields to remap, latch or suppress inputs. (Added after the first release.)
    void (*filterPad)(TzPad* pad);
    // Nonzero: the runtime helps the grappling hook find a wall or ledge in third person (it scans a fan of
    // directions in front of the camera and shows a marker when a hook point exists). (Added after the first release.)
    int (*hookAssist)(void);
    // +1 / -1: which way the camera's right vector points in world space ((fz,0,-fx) or its opposite, learnt by the
    // plugin from the real movement); 0 = not known yet. Used to place the hook marker on the screen.
    int (*rightSign)(void);
    // Posture bars for the on-screen display: fills 0..1 (1 = about to break). Returns bit 1 = player bar, bit 2 = enemy bar.
    int (*postureHud)(float* player, float* enemy);
    // The one-button hook's phase: 0 idle, 1 aiming, 2 firing, 3 waiting for the throw, 4 leaving.
    int (*hookPhase)(void);
    // Enemies whose posture bar should be drawn above their heads (world position of the head, fill 0..1, base life).
    // Returns how many entries were written (at most max). (Added in a later release.)
    int (*postureEnemies)(TzPostureEnemy* out, int max);
    // Rules for the hook marker's points (added in v44): *maxNormalY = a surface whose unit normal has |y| above it is refused (1 = no
    // limit); up to max surface attribute words are written to attrs, a point on a surface with any of those bits is refused. Returns how many.
    int (*hookRules)(float* maxNormalY, uint32_t* attrs, int max);
    // A white dot is drawn on the screen at this world position (the locked target): 1 = yes. (Added in v47.)
    int (*lockDot)(float* xyz);
    // Spheres around hook points the player reported as wrong: up to max entries of (x, y, z, radius) are written to out; a point inside is refused. (Added in v50.)
    int (*hookBans)(float* out, int max);
} TzPluginHooks;

#ifdef __cplusplus
}
#endif
