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

typedef struct TzPluginApi {
    uint32_t version;  // TZ_PLUGIN_API_VERSION of the game
    uint32_t size;     // sizeof(TzPluginApi) in the game
    uint32_t (*load32)(uint32_t guestAddress);
    void (*store32)(uint32_t guestAddress, uint32_t value);
    void (*log)(const char* utf8Line);              // into TenchuZ.log
    int (*traceEnabled)(const char* category);      // TENCHU_TRACE=<category>
    int (*cheatEnabled)(const char* cheatId);       // F1 > Cheats toggle by id ("jump", "gravity", ...)
    const char* modsDirUtf8;                        // the mods folder (next to TenchuZ.ini)
} TzPluginApi;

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
} TzPluginHooks;

#ifdef __cplusplus
}
#endif
