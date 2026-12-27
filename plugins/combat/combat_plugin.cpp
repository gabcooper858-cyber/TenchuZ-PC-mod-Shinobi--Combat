// Shinobi Combat: a TenchuZ plugin (runtime/kernel/plugin_api.h). Combat overhaul mod. Addresses come from the translated code (CLAUDE.md, "Cheats"):
// characters keep life at +0x118C (max +0x1188) and the guard gauge at +0x1190 (full = 100, a
// guard breaks when it is not above 0); the player is *0x82B58A58; AI list u32[64] at 0x82B57930,
// count 0x82B58E6C; every hit goes through sub_822D8C20; sub_822DDF68 tests the gauge after a
// blocked hit; sub_8233F240 computes the player's top run speed; jump table 0x829D4998.
//
// Design: nothing here replaces game logic. It scales numbers the game already computes (damage,
// guard damage, run speed, fall height) and rewrites a few float constants, so a game update
// of the translated code only needs the addresses in this file checked again.
#include "../../runtime/kernel/plugin_api.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdarg>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <string>

#ifdef _WIN32
#define TZ_EXPORT extern "C" __declspec(dllexport)
#else
#define TZ_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {

const TzPluginApi* g_api = nullptr;

uint32_t load32(uint32_t a) { return g_api->load32(a); }
void store32(uint32_t a, uint32_t v) { g_api->store32(a, v); }
void logf(const char* format, ...) {
    char text[512];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    g_api->log(text);
}
bool traceOn(const char* category) { return g_api->traceEnabled(category) != 0; }
#define TZ_TRACE(category, ...) do { if (traceOn(category)) logf(__VA_ARGS__); } while (0)

struct Config {
    bool enabled = true;
    // Rebalance (multipliers on the damage the game computes)
    float damageDealt = 1.35f;       // your hits on enemies
    float damageTaken = 1.25f;       // enemy hits on you
    float guardDamageToEnemies = 1.5f;  // posture pressure: blocked hits drain an enemy's gauge faster
    float guardDamageToPlayer = 1.0f;   // ... and yours
    // Deflect: guard pressed just before the hit
    int deflectWindowMs = 200;          // 0 = off
    float deflectPostureDamage = 28.0f;  // posture the nearest enemy gains when you deflect (of 100)
    float postureBreakDamage = 0.3f;     // when an enemy's posture fills: this share of its life is lost
    float enemyPostureRegen = 9.0f;      // posture an enemy recovers per second once the hold below has passed
    int postureHoldMs = 3000;            // no recovery for this long after the last hit or block on the enemy
    int postureHoldPerHit = 300;         // ... plus this per recent hit (pressure), up to postureHoldMaxExtra
    int postureHoldMaxExtra = 2000;
    float postureLowLifeRegen = 0.25f;   // recovery multiplier at no life left (rises to 1 at half life and above)
    float postureRampMs = 1500.0f;       // after the hold the recovery grows from a quarter to full speed over this time
    int deflectChainMs = 700;           // after a deflect, further blocked hits this soon (combos, a second enemy) deflect too
    float wideGuard = 0.4f;             // while guarding, hits that get past the block do this much less damage
    bool lockSwitch = true;             // flick the right stick while locked on (RT) to change target
    bool postureSystem = false;         // the posture system (enemy posture, its break, the bars): removed in v47
    float lockDotHeight = 115.0f;       // dot height above the target's feet
    bool lockDot = true;                // a white dot on the locked target
    bool deflectFromGuard = true;       // the deflect window counts from the guard state (not from the LT press)
    bool guardFast = false;              // LT pressed standing or running: the guard state at once, not ~100 ms later
    bool guardCancelStun = false;        // LT pressed in the stagger after a hit: the guard
    int stunMaxMs = 0;                // the stagger states below end after this long
    int guardHitMs = 0;               // the reaction to a blocked hit (state 4) ends after this long
    std::vector<uint32_t> stunStates = {46, 49, 50};
    bool postureBar = true;             // posture bars on the screen (yours and your enemy's)
    int doorPeekMs = 300;               // hold the wall-hug button this long: also taps R3, the game's own look through a door gap (0 = off)
    std::string wallButton = "y";       // wall hug (the game: click LS) on one button; the roll then keeps RB + A
    float deflectGaugeGain = 12.0f;     // gauge restored by a successful deflect (of 100)
    float deflectPunish = 0.0f;         // guard damage still taken on a deflect, as a share of the hit
    // Posture damage from hits that land (not blocked): share of the damage taken off the gauge
    float postureOnHitEnemies = 0.8f;
    float postureOnHitPlayer = 0.2f;
    // Posture (your own gauge) recovers while you keep moving
    float playerPostureRegen = 14.0f;   // gauge per second while not blocking (0 = game's own only)
    // Movement
    float runSpeed = 1.3f;
    float jumpHeight = 1.2f;
    float airControl = 0.6f;     // steering in the air (jump, fall): 0 = off, 1 = about 200 units/s of drift
    float gravity = 1.0f;
    float landingStaggerHeight = 1400.0f;  // the game's own is 600
    // Grappling hook
    float grappleSpeed = 1.6f;   // pull speed
    float grappleRange = 1.5f;   // reach (aiming ray and hit distance)
    // Inputs
    bool lockOnLatch = false;    // tap RT to lock on, tap again to release (instead of holding)
    int blockDelayMs = 90;       // LT must be held this long before the block starts (keeps LT + A, the long jump)
    bool blockOnLt = true;       // LT alone blocks (the game wants LT + X)
    std::string rollButton = "none";  // one button for the roll (the game wants RB + A): y, back, ls, rs, none
    int rollMs = 170;
    std::string hookButton = "lb2";  // one-button hook: enters the aim view, fires if a point is valid, leaves
    int hookMotionThrow = 281;   // player.m motion played when the air pull starts (the game's hook throw)
    int hookMotionPull = 282;    // ... and halfway through the pull (-1 = none)
    bool hookOwnAir = true;      // the air hook is the plugin's own pull (the game's aim code refuses it in the air)
    float hookPullSpeed = 2000.0f;  // cruise speed of the plugin's own pull (units/s); the time follows the distance
    float hookStandoff = 35.0f;     // the pull ends this far in front of the hook point (away from the wall)
    float hookRise = 55.0f;         // ... and this far above it
    bool hookBlockCheck = true;     // end the pull when the game pushes the player off the path (a wall)
    bool hookKeepMirror = false;    // experimental: during the fly phase do not write the position mirror (+0xD80)
    float hookThrowSec = -1.0f;     // ground: seconds of throw animation before the pull starts (-1 = from the animation's length)
    float hookAirThrowSec = -1.0f;  // air: the same, the player keeps flying meanwhile (-1 = from the animation's length)
    float hookArriveSec = -1.0f;    // seconds the arrival is held at the end (-1 = what is left of the pull animation)
    bool hookAirMomentum = true;    // air: the pull starts from the current speed and curves toward the point
    int hookMotionPullAir = 284;     // pull animation when the hook was thrown from the air (the game's flagged variant)
    float hookRopeSpeed = 4000.0f;   // ground: the throw lasts until the hook has reached the point at this speed (units/s)
    float hookMaxNormalY = 0.5f;     // the hook point's surface must be a wall: |normal.y| above this (ceilings, floors, roof tops) is refused; 1 = off
    std::vector<float> hookRejectPos;       // (x, y, z, radius) spheres: hook points inside are refused
    float hookMaxHeight = 0.0f;             // hook points higher than this above the player's feet are refused (0 = off); the 3 reports so far were 426-472 up
    float hookMarkerRange = 800.0f;         // v59: the marker and the hook only reach points this close (3D, from the chest); 0 = the game's own reach
    bool hookNativeForce = true;            // v59: after the throw animation the zip state (35) is requested instead of waiting for the game's ~2 s timer
    float hookBanRadius = 150.0f;           // radius of the sphere a Back report bans (v53: 600, which hid whole walls)
    bool hookPlaneCheck = false;            // old filter (edge mode off): every point must sit on a real wall: three nearby hits make a plane
    bool hookEdgeMode = true;               // a hook point must be an EDGE: the top of a wall, the tip of an eave (judged with rays of the plugin's own)
    std::vector<uint32_t> hookRejectAttrs;  // surface attribute words (all their bits set) whose points are refused (trees, ...); see [hook-surface] in the log
    bool hookFling = false;          // button held when the hook ends: fling off along the stick (removed by default in v44)
    bool hookCoast = false;          // (default off in v44)           // after arriving the player is handed over in a short hop (the game's gravity), not dropped
    bool hookCoastAir = false;       // ... the same after a pull that started in the air (false: it stays where it arrived)
    float hookCoastForward = 220.0f; // ... forward speed of that hop (toward the wall/ledge)
    float hookCoastUp = 260.0f;      // ... and upward speed
    float hookFlingForward = 650.0f; // fling (button held): forward speed, then the game's gravity
    float hookFlingUp = 330.0f;
    bool hookFace = true;            // the character always faces the way it is going during the hook
    bool hookNative = true;          // use the game's own hook states (throw + zip, its collision, animations and facing)
    bool hookAirNative = true;       // air: try the game's own zip (state 35) first; if it refuses, the plugin's own pull
    float hookStopDist = 175.0f;     // the own pull ends this far from the point, like the game's zip (165-182 in the log); 0 = the old stand-off/rise
    float hookWallMargin = 60.0f;    // the own pull's end point is kept at least this far in front of the wall (when the wall's normal is known)
    float hookNativeWait = -1.0f;    // ground: seconds in the throw state before the zip (-1 = from the distance; the game's own is a fixed 2 s)
    float hookNativeSpeed = 1500.0f; // ... with this zip speed (units/s; the game's own is about 727)
    float hookAirTurn = 10.0f;      // air: how fast the velocity follows the point (1/s; higher = sharper turn)
    bool hookPathCheck = true;      // the runtime only offers hook points whose path from the player is clear
    bool hookInAir = false;       // experimental: lets the hook be aimed while jumping or falling
    bool hookAssist = true;      // the game looks for a wall/ledge in a fan of directions (no need to look up) + on-screen marker
    bool hideAimView = true;     // during the one-button hook the camera stays in third person (no first-person flash)
    bool disableR3 = false;      // swallow R3 (the first-person view; it also blocks aiming the hook)
    // Over-the-shoulder camera
    bool netSafe = true;             // in a network game the mod stops forcing states and positions (the network owns them): the game's own hook through the buttons, no aim walk
    bool aimWalk = true;             // in the aim view the left stick walks slowly (the game keeps the character still there)
    float aimWalkSpeed = 110.0f;     // units per second at full stick
    bool aiStudy = true;             // v66: [ai] log of the enemies (classes, state changes, the fields that change with them); no effect on play
    bool aimShoulder = false;        // first-person aim (hold Y with no door / R3) shows an over-the-shoulder zoom instead; the aim stays
    float aimDistance = 150.0f;      // the zoom camera sits this far behind the head ...
    float aimOffset = 45.0f;         // ... this far to the side (sign of camera_shoulder_offset) ...
    float aimHeight = 12.0f;         // ... and this much higher
    float shoulderOffset = 45.0f;   // units to the right (negative = left shoulder), 0 = off
    float cameraDistance = 0.9f;    // the follow distance, as a share of the game's own
    float cameraHeight = 8.0f;      // units up
};

Config g_config;

std::filesystem::path configPath() {
    const char* dir = g_api->modsDirUtf8;
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(dir))) / "combat.ini";
}

const char* kDefaultText = R"(; Shinobi Combat: combat overhaul settings. Edit and restart the game.
; Delete this file to restore the defaults. Multipliers: 1.0 = the game's own value.
[combat]
enabled = true

; --- Balance -------------------------------------------------------------------
; Damage you deal / take (poison and stealth kills are not scaled).
damage_dealt = 1.35
damage_taken = 1.25
; How fast blocked hits wear down the guard gauge ("posture"). A guard that runs
; dry breaks and leaves its owner open, as the game already does.
guard_damage_to_enemies = 1.5
guard_damage_to_player = 1.0

; --- Deflect (Sekiro-style) ----------------------------------------------------
; Press guard (LT by default) just before a hit lands: the hit costs no posture
; and gives some back. 0 turns it off. About 220 ms is generous; 120 is strict.
deflect_window_ms = 200
; After a successful deflect, the next blocked hits within this many ms deflect as well (enemy combos,
; or a second enemy hitting right after the first). 0 = only the first window.
deflect_chain_ms = 700
; While you guard (LT), hits that slip past the block (side, late, a second enemy) do this much less
; damage: a wider, more forgiving guard. 0 = off, 1 = full protection.
wide_guard = 0.4
; Posture bars: yours at the bottom, your enemy's (the last one you fought) at the top.
posture_bar = true
; Lock-on target switch: with RT locked, flick the right stick left or right. The plugin learns which player field
; holds the target (see TenchuZ.log: [lock]).
lock_switch = true
; Posture an enemy gains when you deflect, and when it blocks or takes your hits (see posture_on_hit_enemies).
; When it fills (100) the enemy loses this share of its life (a posture break). It recovers on its own.
deflect_posture_damage = 28
posture_break_damage = 0.3
enemy_posture_regen = 9
; Pressure: no recovery for posture_hold_ms after the last hit or block (blocked hits count too), plus posture_hold_per_hit for each
; recent hit (at most posture_hold_max_extra more); then the recovery builds up over posture_ramp_ms. An enemy below half life recovers
; slower, down to posture_low_life_regen times the speed at no life.
posture_hold_ms = 3000
posture_hold_per_hit = 300
posture_hold_max_extra = 2000
posture_low_life_regen = 0.25
posture_ramp_ms = 1500
; Wall hug (the game: click LS, which now toggles the crouch) on one button. Values: y, back, rs, none.
wall_button = y
; The wall-hug button: a short press = wall hug; held this many ms = R3 for the game, which plays its own look through a door gap if a
; door is in front (else it opens the first-person view). The real R3 is left alone. 0 = off (old behaviour). Every R3 is logged as [peek] with the state/motion, send the log.
door_peek_ms = 300
deflect_gauge_gain = 12
; Share of the guard damage you still take on a deflect (0 = none).
deflect_punish = 0.0

; Posture also drops when a hit lands (not only when blocked): this share of the damage
; is taken off the target's gauge (0 = off). An empty gauge breaks the guard on the next
; blocked hit, so pressure builds up like Sekiro's posture.
posture_on_hit_enemies = 0.8
posture_on_hit_player = 0.2

; Posture points per second you recover while not blocking (of 100).
player_posture_regen = 14

; --- Movement ------------------------------------------------------------------
run_speed = 1.3
jump_height = 1.2
; Steering in the air (jump, fall): the left stick, relative to the camera, drifts you sideways
; while airborne. 0 = off, 1 = about 200 units/s. Not used while hooking.
air_control = 0.6
gravity = 1.0
; Falls shorter than this land without a stagger (game units, the game's own: 600).
landing_stagger_height = 1400

; --- Grappling hook --------------------------------------------------------------
; How fast the hook pulls you and how far it reaches (1.0 = the game's own: 1100 units).
grapple_speed = 1.6
grapple_range = 1.5

; --- Over-the-shoulder camera ----------------------------------------------------
; Shifts the third-person camera sideways (units; negative = left shoulder, 0 = off),
; brings it closer (1.0 = the game's own distance) and raises it. Cutscenes and the
; first-person view are left alone. If the shoulder is on the wrong side, flip the sign.
camera_shoulder_offset = 45
camera_distance = 0.9
camera_height = 8

; --- Inputs ------------------------------------------------------------------------
; Lock-on latch: tap the lock-on trigger (RT) to lock, tap again to release, so the lock does not
; drop when your finger moves. Use it only if the game's lock-on needs RT held (if the game already
; toggles, leave it false or the lock cannot be released).
lock_on_latch = false
; Block with LT alone (the game wants LT + X): hold LT, you guard. It also makes the deflect
; window start the moment you block.
block_on_lt = true
; The block starts only after LT has been held this long, so LT + A (long jump) still works.
block_delay_ms = 90
; One button for the roll (the game wants RB + A, plus the left stick for the direction):
; y (replaces "recenter camera"), back, ls, rs, or none. The stick still picks the direction.
roll_button = none
roll_ms = 170
; Swallow R3, the button that opens the first-person view. It is also how the hook is aimed, so
; the grappling hook stops working while this is true.
disable_r3 = false
; Sekiro-style grappling hook: one button throws it. The button taps R3 (aim view), waits for the
; game to find a hookable point (wall or ledge), taps LB to fire and leaves the aim view. If
; nothing is hookable within about 0.7 s it leaves again. Default r3: pressing R3 throws the hook
; (R3 itself is then free for aiming items in first person). Values: lb2 = double tap on LB (a single
; LB still uses the item; not while aiming in first person), r3, none (the game's own R3 + LB),
; back, ls, dpad_up, dpad_down, dpad_left, dpad_right (that button's own job is lost).
hook_button = lb2
; Study of the enemy AI (v66): the [ai] lines of the log list the enemy classes and every change of an enemy's state with the fields that changed with it.
; Only reads memory (500 lines at most); false turns it off.
ai_study = true
; The first-person aim view is replaced by an over-the-shoulder zoom (the camera glides back and to the side of the head, the aim direction
; is the same). The door peek keeps its own camera. aim_shoulder_distance / _offset / _height tune it; the side follows camera_shoulder_offset.
; v65: off by default. The game aims thrown items (shurikens...) from this displaced camera (it stayed 155 units from the head during the throw in
; the logs), so in corners and next to walls the throw went to another direction. true = the old zoom, with that risk.
aim_shoulder = false
; While aiming the left stick walks slowly (aim_walk_speed units/s at full stick) and is not sent to the game; the right stick is untouched.
; In a network game the mod stops forcing states and positions (the network owns the characters): the hook goes through the game's own
; buttons (aim view, then fire) instead of the mod's own throw and pull, and there is no aim walk. false = the mod behaves as offline.
net_safe = true
aim_walk = true
aim_walk_speed = 110
aim_shoulder_distance = 150
aim_shoulder_offset = 45
aim_shoulder_height = 12
; Hook assist: the game checks a fan of directions in front of the camera (raised up to 60 degrees,
; turned up to 28 degrees each way) for a wall or ledge it can hook, so you do not need to look
; up. A ring appears on screen while a hook point is available.
hook_assist = true
; Experimental: aim the hook while jumping or falling (the log shows [hook-air] lines to tune it).
hook_own_air = true   ; ground and air: the plugin pulls you itself; hold the button when the pull ends to be flung
; Animations of the air pull: motion numbers of player.m (281 throw, 282 pull; -1 = none). Try others if they look wrong.
hook_motion_throw = 281
hook_motion_pull = 282
; The plugin's own pull: cruise speed in units/s (the time follows the distance, so a far point is no longer faster),
; where it ends (units in front of the hook point and above it), and a check that ends the pull when the game pushes
; the player off the path (a wall). hook_keep_mirror = true is experimental: it lets the game see the move.
hook_pull_speed = 2000
hook_standoff = 35
hook_rise = 55
hook_block_check = true
hook_keep_mirror = false
; Timing that follows the game's own hook animations (their lengths are read from the disc): seconds of the throw animation
; before the pull starts on the ground, the same in the air (the player keeps flying meanwhile), and how long the arrival is
; held at the end. -1 = taken from the animations; a number in seconds overrides it.
hook_throw_sec = -1
hook_air_throw_sec = -1
hook_arrive_sec = -1
; In the air the pull does not stop you: it starts from your current speed and curves toward the point (hook_air_turn:
; higher turns sharper). false = the old straight line from a standstill.
hook_air_momentum = true
hook_air_turn = 10
; The hook runs through the game's OWN states (throw, then the zip with its collision, animations and facing); the plugin
; only hands it the point. If the game does not start it within 0.45 s the plugin's own pull below takes over (the log says
; which). false = always the plugin's own pull. hook_native_speed = zip speed in units/s (the game's own is about 727).
hook_native = true
hook_native_speed = 1500
; The game's throw waits a fixed 2 s before the zip starts (a timer at player+0x10E8). The plugin shortens it to the time the hook
; needs to reach the point (distance / hook_rope_speed + 0.12 s, between 0.25 and 0.6 s). Set seconds here to force a value.
hook_native_wait = -1
; In the air the game's own zip is tried first (its throw state is skipped); if the game refuses it, the plugin's own pull runs.
hook_air_native = true
; The plugin's own pull stops this far from the point, like the game's zip (165-182 units in the log), and its end point is kept at
; least hook_wall_margin units in front of the wall when the wall's direction is known (hook_stop_dist = 0: the old stand-off/rise).
hook_stop_dist = 175
hook_wall_margin = 60
; Pull animation when thrown from the air (284 = the game's flagged variant; 282 = same as on the ground).
hook_motion_pull_air = 284
; Ground: the character stays on the ground while the hook flies out (speed in units/s), then is pulled.
hook_rope_speed = 4000
; After arriving you are handed over in a hop (units/s forward and up; the game's own gravity pulls you down), and the fling
; (button held) is a jump with these speeds. hook_face = the character always faces where it is going.
hook_coast = false
; Throw off after the hook (hold the button / short hop on arrival): removed in v44, set true to get it back.
hook_fling = false
; The hook marker only accepts walls: a surface whose normal points up or down by more than this (ceiling, floor, a roof's top) is refused.
hook_max_normal_y = 0.5
; ---- v47: defence ---------------------------------------------------------------
; The posture system (enemy posture bars, posture break) is off. true brings it back.
posture_system = false
; The deflect window (deflect_window_ms) counts from the moment the game enters the guard state (about 100 ms after the LT press),
; so the whole window can be used.
deflect_from_guard = true
; LT pressed standing or running: the guard state starts at once.
guard_fast = false
; LT pressed in the stagger after a hit (states in stun_states): the guard starts at once. The stagger also ends after stun_max_ms,
; and the reaction to a blocked hit (state 4) after guard_hit_ms (0 = no limit).
guard_cancel_stun = false
stun_max_ms = 0
guard_hit_ms = 0
stun_states = 46, 49, 50
; A white dot on the locked-on target.
lock_dot = true
; Surface attributes (hex, comma separated) to refuse: a point is refused when its attribute has all the bits of an entry. Press Back while a
; wrong marker is shown: the log gets a [hook-bad] line with its attribute and a sphere around it is banned until the game closes. The log lists each surface attribute the marker meets as
; [hook-surface] attribute 0x... at (x, y, z): find the attribute of a tree or of the start area there and list it here.
hook_reject_attr =
; Spheres (x y z radius; ...) where no hook point is allowed (invisible walls, trees). The Back button adds one around the marker for the session
; and writes "[hook-bad]" in the log with the numbers to paste here.
hook_reject_pos =
hook_ban_radius = 150
; highest hook point above the character's feet (0 = no limit)
hook_max_height = 0
; every marker point is checked on three nearby hits: they must form a wall (not a ceiling, an edge or a thin object)
hook_plane_check = false
; v54: a hook point has to be an edge (the top of a wall, the tip of an eave), judged by rays the plugin casts itself; the lists above (attributes,
; spheres, height, plane) are only used when this is false or when the own rays do not work (the log says so).
hook_edge_mode = true
; v59: how far a hook point may be, in units from the chest (a character is about 175 tall). The marker (and the throw) only reach this far; the game's own
; reach is grapple_range x 1100 = 1650. 0 = no limit of the plugin's own.
hook_marker_range = 800
; v59: after the throw animation the zip (state 35) is requested at once; the game's own throw state waits about 2 s (the log: state 35 at 1.9-2.9 s whatever
; the timer skip did). If the game does not take it, the old timer skip is used again.
hook_native_force = true
; In the air the hop at the arrival made the character flick up and slide off; false keeps it at the point instead.
hook_coast_air = false
hook_coast_forward = 220
hook_coast_up = 260
hook_fling_forward = 650
hook_fling_up = 330
hook_face = true
; The hook only offers points whose path from the character is clear (a second ray from the chest), so the reticle does
; not show a point behind a corner. If it never shows anything, set false.
hook_path_check = true
; (hook_in_air = true: the old attempt to make the game's own aim work in the air; off.)
hook_in_air = false
; Keep the third-person camera while the hook is being thrown (no flash of first person).
hide_aim_view = true
)";

float parseFloat(const std::string& v, float fallback) {
    char* end = nullptr;
    const float f = std::strtof(v.c_str(), &end);
    return end == v.c_str() ? fallback : f;
}
bool parseBool(const std::string& v, bool fallback) {
    if (v == "true" || v == "1" || v == "on" || v == "yes") return true;
    if (v == "false" || v == "0" || v == "off" || v == "no") return false;
    return fallback;
}
std::string trim(std::string s) {
    const auto b = s.find_first_not_of(" \t\r");
    if (b == std::string::npos) return "";
    return s.substr(b, s.find_last_not_of(" \t\r") - b + 1);
}

void load() {
    const auto path = configPath();
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        std::filesystem::create_directories(path.parent_path(), ec);
        std::ofstream out(path, std::ios::binary);
        out << kDefaultText;
    }
    std::ifstream in(path);
    std::string line;
    Config& c = g_config;
    while (std::getline(in, line)) {
        const auto comment = line.find(';');
        if (comment != std::string::npos) line.resize(comment);
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
        if (key == "enabled") c.enabled = parseBool(value, c.enabled);
        else if (key == "damage_dealt") c.damageDealt = parseFloat(value, c.damageDealt);
        else if (key == "damage_taken") c.damageTaken = parseFloat(value, c.damageTaken);
        else if (key == "guard_damage_to_enemies") c.guardDamageToEnemies = parseFloat(value, c.guardDamageToEnemies);
        else if (key == "guard_damage_to_player") c.guardDamageToPlayer = parseFloat(value, c.guardDamageToPlayer);
        else if (key == "deflect_window_ms") c.deflectWindowMs = int(parseFloat(value, float(c.deflectWindowMs)));
        else if (key == "deflect_chain_ms") c.deflectChainMs = int(parseFloat(value, float(c.deflectChainMs)));
        else if (key == "deflect_posture_damage") c.deflectPostureDamage = parseFloat(value, c.deflectPostureDamage);
        else if (key == "posture_break_damage") c.postureBreakDamage = parseFloat(value, c.postureBreakDamage);
        else if (key == "posture_hold_ms") c.postureHoldMs = std::clamp(int(parseFloat(value, float(c.postureHoldMs))), 0, 20000);
        else if (key == "posture_hold_per_hit") c.postureHoldPerHit = std::clamp(int(parseFloat(value, float(c.postureHoldPerHit))), 0, 5000);
        else if (key == "posture_hold_max_extra") c.postureHoldMaxExtra = std::clamp(int(parseFloat(value, float(c.postureHoldMaxExtra))), 0, 20000);
        else if (key == "posture_low_life_regen") c.postureLowLifeRegen = std::clamp(parseFloat(value, c.postureLowLifeRegen), 0.0f, 1.0f);
        else if (key == "posture_ramp_ms") c.postureRampMs = std::clamp(parseFloat(value, c.postureRampMs), 1.0f, 20000.0f);
        else if (key == "enemy_posture_regen") c.enemyPostureRegen = parseFloat(value, c.enemyPostureRegen);
        else if (key == "wide_guard") c.wideGuard = parseFloat(value, c.wideGuard);
        else if (key == "lock_switch") c.lockSwitch = parseBool(value, c.lockSwitch);
        else if (key == "posture_bar") c.postureBar = parseBool(value, c.postureBar);
        else if (key == "wall_button") c.wallButton = value;
        else if (key == "door_peek_ms") c.doorPeekMs = std::clamp(int(parseFloat(value, float(c.doorPeekMs))), 0, 3000);
        else if (key == "deflect_gauge_gain") c.deflectGaugeGain = parseFloat(value, c.deflectGaugeGain);
        else if (key == "deflect_punish") c.deflectPunish = parseFloat(value, c.deflectPunish);
        else if (key == "posture_on_hit_enemies") c.postureOnHitEnemies = parseFloat(value, c.postureOnHitEnemies);
        else if (key == "posture_on_hit_player") c.postureOnHitPlayer = parseFloat(value, c.postureOnHitPlayer);
        else if (key == "player_posture_regen") c.playerPostureRegen = parseFloat(value, c.playerPostureRegen);
        else if (key == "run_speed") c.runSpeed = parseFloat(value, c.runSpeed);
        else if (key == "jump_height") c.jumpHeight = parseFloat(value, c.jumpHeight);
        else if (key == "air_control") c.airControl = parseFloat(value, c.airControl);
        else if (key == "gravity") c.gravity = parseFloat(value, c.gravity);
        else if (key == "landing_stagger_height") c.landingStaggerHeight = parseFloat(value, c.landingStaggerHeight);
        else if (key == "grapple_speed") c.grappleSpeed = parseFloat(value, c.grappleSpeed);
        else if (key == "grapple_range") c.grappleRange = parseFloat(value, c.grappleRange);
        else if (key == "net_safe") c.netSafe = parseBool(value, c.netSafe);
        else if (key == "aim_walk") c.aimWalk = parseBool(value, c.aimWalk);
        else if (key == "aim_walk_speed") c.aimWalkSpeed = std::clamp(parseFloat(value, c.aimWalkSpeed), 0.0f, 400.0f);
        else if (key == "ai_study") c.aiStudy = parseBool(value, c.aiStudy);
        else if (key == "aim_shoulder") c.aimShoulder = parseBool(value, c.aimShoulder);
        else if (key == "aim_shoulder_distance") c.aimDistance = std::clamp(parseFloat(value, c.aimDistance), 0.0f, 400.0f);
        else if (key == "aim_shoulder_offset") c.aimOffset = std::clamp(parseFloat(value, c.aimOffset), 0.0f, 150.0f);
        else if (key == "aim_shoulder_height") c.aimHeight = std::clamp(parseFloat(value, c.aimHeight), -50.0f, 100.0f);
        else if (key == "camera_shoulder_offset") c.shoulderOffset = parseFloat(value, c.shoulderOffset);
        else if (key == "camera_distance") c.cameraDistance = parseFloat(value, c.cameraDistance);
        else if (key == "camera_height") c.cameraHeight = parseFloat(value, c.cameraHeight);
        else if (key == "lock_on_latch") c.lockOnLatch = parseBool(value, c.lockOnLatch);
        else if (key == "block_delay_ms") c.blockDelayMs = int(parseFloat(value, float(c.blockDelayMs)));
        else if (key == "block_on_lt") c.blockOnLt = parseBool(value, c.blockOnLt);
        else if (key == "roll_button") c.rollButton = value;
        else if (key == "roll_ms") c.rollMs = int(parseFloat(value, float(c.rollMs)));
        else if (key == "hook_button") c.hookButton = value;
        else if (key == "crouch_toggle") { /* removed in v43: L3 is the game's own again */ }
        else if (key == "hook_motion_throw") c.hookMotionThrow = int(parseFloat(value, float(c.hookMotionThrow)));
        else if (key == "hook_motion_pull") c.hookMotionPull = int(parseFloat(value, float(c.hookMotionPull)));
        else if (key == "hook_own_air") c.hookOwnAir = parseBool(value, c.hookOwnAir);
        else if (key == "hook_pull_speed") c.hookPullSpeed = parseFloat(value, c.hookPullSpeed);
        else if (key == "hook_standoff") c.hookStandoff = parseFloat(value, c.hookStandoff);
        else if (key == "hook_rise") c.hookRise = parseFloat(value, c.hookRise);
        else if (key == "hook_block_check") c.hookBlockCheck = parseBool(value, c.hookBlockCheck);
        else if (key == "hook_keep_mirror") c.hookKeepMirror = parseBool(value, c.hookKeepMirror);
        else if (key == "hook_throw_sec") c.hookThrowSec = std::min(parseFloat(value, c.hookThrowSec), 1.5f);
        else if (key == "hook_air_throw_sec") c.hookAirThrowSec = std::min(parseFloat(value, c.hookAirThrowSec), 1.0f);
        else if (key == "hook_arrive_sec") c.hookArriveSec = std::min(parseFloat(value, c.hookArriveSec), 1.5f);
        else if (key == "hook_air_momentum") c.hookAirMomentum = parseBool(value, c.hookAirMomentum);
        else if (key == "hook_motion_pull_air") c.hookMotionPullAir = int(parseFloat(value, float(c.hookMotionPullAir)));
        else if (key == "hook_rope_speed") c.hookRopeSpeed = std::clamp(parseFloat(value, c.hookRopeSpeed), 800.0f, 12000.0f);
        else if (key == "posture_system") c.postureSystem = parseBool(value, c.postureSystem);
        else if (key == "lock_dot_height") c.lockDotHeight = std::clamp(parseFloat(value, c.lockDotHeight), 0.0f, 300.0f);
        else if (key == "lock_dot") c.lockDot = parseBool(value, c.lockDot);
        else if (key == "deflect_from_guard") c.deflectFromGuard = parseBool(value, c.deflectFromGuard);
        else if (key == "guard_fast") c.guardFast = parseBool(value, c.guardFast);
        else if (key == "guard_cancel_stun") c.guardCancelStun = parseBool(value, c.guardCancelStun);
        else if (key == "stun_max_ms") c.stunMaxMs = std::clamp(int(parseFloat(value, float(c.stunMaxMs))), 0, 3000);
        else if (key == "guard_hit_ms") c.guardHitMs = std::clamp(int(parseFloat(value, float(c.guardHitMs))), 0, 3000);
        else if (key == "stun_states") {
            c.stunStates.clear();
            std::string tok;
            for (size_t i = 0; i <= value.size(); ++i) {
                if (i == value.size() || value[i] == ',' || value[i] == ' ') { if (!tok.empty()) { c.stunStates.push_back(uint32_t(std::strtoul(tok.c_str(), nullptr, 0))); tok.clear(); } }
                else tok += value[i];
            }
        }
        else if (key == "hook_max_normal_y") c.hookMaxNormalY = std::clamp(parseFloat(value, c.hookMaxNormalY), 0.0f, 1.0f);
        else if (key == "hook_reject_attr") {   // "0x528" (exact) or "0x500/0xFFFFFF00" (value/mask: a whole class)
            c.hookRejectAttrs.clear();
            std::string tok;
            for (size_t i = 0; i <= value.size(); ++i) {
                if (i == value.size() || value[i] == ',' || value[i] == ' ') {
                    if (!tok.empty()) {
                        const size_t sl = tok.find('/');
                        const uint32_t v = uint32_t(std::strtoul(tok.c_str(), nullptr, 0));
                        const uint32_t m = sl == std::string::npos ? 0xFFFFFFFFu : uint32_t(std::strtoul(tok.c_str() + sl + 1, nullptr, 0));
                        c.hookRejectAttrs.push_back(m); c.hookRejectAttrs.push_back(v & m);
                        tok.clear();
                    }
                } else tok += value[i];
            }
        }
        else if (key == "hook_reject_pos") {   // "x y z r; x y z r"
            c.hookRejectPos.clear();
            std::string tok; std::vector<float> cur;
            auto flush = [&]() { if (!tok.empty()) { cur.push_back(std::strtof(tok.c_str(), nullptr)); tok.clear(); } };
            auto endEntry = [&]() { flush(); if (cur.size() == 4) for (float f : cur) c.hookRejectPos.push_back(f); cur.clear(); };
            for (size_t i = 0; i <= value.size(); ++i) {
                if (i == value.size() || value[i] == ';') endEntry();
                else if (value[i] == ' ' || value[i] == ',') flush();
                else tok += value[i];
            }
        }
        else if (key == "hook_max_height") c.hookMaxHeight = std::clamp(parseFloat(value, c.hookMaxHeight), 0.0f, 3000.0f);
        else if (key == "hook_ban_radius") c.hookBanRadius = std::clamp(parseFloat(value, c.hookBanRadius), 50.0f, 3000.0f);
        else if (key == "hook_plane_check") c.hookPlaneCheck = parseBool(value, c.hookPlaneCheck);
        else if (key == "hook_edge_mode") c.hookEdgeMode = parseBool(value, c.hookEdgeMode);
        else if (key == "hook_marker_range") c.hookMarkerRange = std::clamp(parseFloat(value, c.hookMarkerRange), 0.0f, 5000.0f);
        else if (key == "hook_native_force") c.hookNativeForce = parseBool(value, c.hookNativeForce);
        else if (key == "hook_fling") c.hookFling = parseBool(value, c.hookFling);
        else if (key == "hook_coast") c.hookCoast = parseBool(value, c.hookCoast);
        else if (key == "hook_coast_air") c.hookCoastAir = parseBool(value, c.hookCoastAir);
        else if (key == "hook_coast_forward") c.hookCoastForward = std::clamp(parseFloat(value, c.hookCoastForward), 0.0f, 1200.0f);
        else if (key == "hook_coast_up") c.hookCoastUp = std::clamp(parseFloat(value, c.hookCoastUp), 0.0f, 900.0f);
        else if (key == "hook_fling_forward") c.hookFlingForward = std::clamp(parseFloat(value, c.hookFlingForward), 0.0f, 2000.0f);
        else if (key == "hook_fling_up") c.hookFlingUp = std::clamp(parseFloat(value, c.hookFlingUp), 0.0f, 1200.0f);
        else if (key == "hook_face") c.hookFace = parseBool(value, c.hookFace);
        else if (key == "hook_native") c.hookNative = parseBool(value, c.hookNative);
        else if (key == "hook_air_native") c.hookAirNative = parseBool(value, c.hookAirNative);
        else if (key == "hook_stop_dist") c.hookStopDist = std::clamp(parseFloat(value, c.hookStopDist), 0.0f, 400.0f);
        else if (key == "hook_wall_margin") c.hookWallMargin = std::clamp(parseFloat(value, c.hookWallMargin), 0.0f, 200.0f);
        else if (key == "hook_native_wait") c.hookNativeWait = std::clamp(parseFloat(value, c.hookNativeWait), -1.0f, 2.0f);
        else if (key == "hook_native_speed") c.hookNativeSpeed = std::clamp(parseFloat(value, c.hookNativeSpeed), 300.0f, 4000.0f);
        else if (key == "hook_air_turn") c.hookAirTurn = std::clamp(parseFloat(value, c.hookAirTurn), 2.0f, 40.0f);
        else if (key == "hook_path_check") c.hookPathCheck = parseBool(value, c.hookPathCheck);
        else if (key == "hook_in_air") c.hookInAir = parseBool(value, c.hookInAir);
        else if (key == "hook_assist") c.hookAssist = parseBool(value, c.hookAssist);
        else if (key == "hide_aim_view") c.hideAimView = parseBool(value, c.hideAimView);
        else if (key == "disable_r3") c.disableR3 = parseBool(value, c.disableR3);
    }
    c.damageDealt = std::clamp(c.damageDealt, 0.0f, 20.0f);
    c.damageTaken = std::clamp(c.damageTaken, 0.0f, 20.0f);
    c.guardDamageToEnemies = std::clamp(c.guardDamageToEnemies, 0.0f, 20.0f);
    c.guardDamageToPlayer = std::clamp(c.guardDamageToPlayer, 0.0f, 20.0f);
    c.deflectWindowMs = std::clamp(c.deflectWindowMs, 0, 1000);
    c.deflectChainMs = std::clamp(c.deflectChainMs, 0, 3000);
    c.wideGuard = std::clamp(c.wideGuard, 0.0f, 0.95f);
    std::transform(c.wallButton.begin(), c.wallButton.end(), c.wallButton.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
    c.runSpeed = std::clamp(c.runSpeed, 0.25f, 4.0f);
    c.jumpHeight = std::clamp(c.jumpHeight, 0.25f, 4.0f);
    c.airControl = std::clamp(c.airControl, 0.0f, 3.0f);
    c.gravity = std::clamp(c.gravity, 0.25f, 4.0f);
    c.grappleSpeed = std::clamp(c.grappleSpeed, 0.25f, 6.0f);
    c.grappleRange = std::clamp(c.grappleRange, 0.5f, 4.0f);
    c.shoulderOffset = std::clamp(c.shoulderOffset, -200.0f, 200.0f);
    c.cameraDistance = std::clamp(c.cameraDistance, 0.3f, 2.0f);
    c.cameraHeight = std::clamp(c.cameraHeight, -100.0f, 100.0f);
    c.rollMs = std::clamp(c.rollMs, 80, 600);
    c.blockDelayMs = std::clamp(c.blockDelayMs, 0, 500);
    std::transform(c.hookButton.begin(), c.hookButton.end(), c.hookButton.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
    std::transform(c.rollButton.begin(), c.rollButton.end(), c.rollButton.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
    logf("[combat] %s (%s): damage x%.2f/x%.2f, guard x%.2f/x%.2f, deflect %d ms, run x%.2f, jump x%.2f",
         c.enabled ? "on" : "off", path.string().c_str(), c.damageDealt, c.damageTaken, c.guardDamageToEnemies,
         c.guardDamageToPlayer, c.deflectWindowMs, c.runSpeed, c.jumpHeight);
}

const Config& config() { return g_config; }

using Clock = std::chrono::steady_clock;
int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}

float loadFloat(uint32_t address) {
    const uint32_t bits = load32(address);
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
}
void storeFloat(uint32_t address, float value) {
    uint32_t bits;
    std::memcpy(&bits, &value, 4);
    store32(address, bits);
}

// This machine's character. The game decides (kernel/local_player.h); the global is the fallback for an older game.
uint32_t player() {
    if (g_api && g_api->size >= offsetof(TzPluginApi, localPlayer) + sizeof(void*) && g_api->localPlayer) return g_api->localPlayer();
    const uint32_t p = load32(0x82B58A58);
    return p && load32(p) == 0x82023BC0 ? p : 0;
}
bool playerType(uint32_t object) { return object && (load32(object + 0xA0) & 0x1000); }

constexpr uint32_t kGauge = 0x1190;
constexpr double kGaugeMax = 100.0;

// Guard input: the moment LT went down (ms, 0 = up) and the held state.
std::atomic<int64_t> g_guardDownAt{0};
std::atomic<int64_t> g_guardStateAt{0};   // the game entered the guard state (3) at this time
std::atomic<bool> g_guardHeld{false};

// The gauge before this frame's hits: the mid-asm hook sees only the value after the hit.
std::atomic<float> g_playerGaugeBefore{100.0f};
std::atomic<int64_t> g_lastDeflectAt{0};
std::atomic<int64_t> g_selfGaugeDropAt{0};
std::atomic<int64_t> g_blockHookAt{0};
std::atomic<uint32_t> g_lastEnemy{0};
std::atomic<int64_t> g_lastEnemyAt{0};
struct EnemyPosture { float value = 0; int64_t changedAt = 0; float pressure = 0; };
std::map<uint32_t, EnemyPosture> g_enemyPosture;
std::mutex g_postureMutex;

// The nearest living enemy within maxDist of the player (the AI list), or 0.
uint32_t nearestEnemy(float maxDist) {
    const uint32_t p = player();
    if (!p) return 0;
    const float px = loadFloat(p + 0x70), pz = loadFloat(p + 0x78);
    uint32_t best = 0;
    float bestD = maxDist;
    const uint32_t count = std::min<uint32_t>(load32(0x82B58E6C), 64);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t e = load32(0x82B57930 + 4 * i);
        if (!e || e == p || !(loadFloat(e + 0x118C) > 0.0f)) continue;
        const float dx = loadFloat(e + 0x70) - px, dz = loadFloat(e + 0x78) - pz;
        const float d = std::sqrt(dx * dx + dz * dz);
        if (d < bestD) { bestD = d; best = e; }
    }
    return best;
}

// Posture an enemy gains (the bar). At 100 the enemy loses a share of its life and starts again from 0.
void addPosture(uint32_t enemy, float amount, const Config& c) {
    if (!c.postureSystem || !enemy || amount <= 0.0f) return;
    std::lock_guard lock(g_postureMutex);
    EnemyPosture& e = g_enemyPosture[enemy];
    e.value += amount;
    e.changedAt = nowMs();
    e.pressure = std::min(12.0f, e.pressure + 1.0f);   // one more hit in the string
    if (e.value >= 100.0f) {
        e.value = 0.0f;
        const float life = loadFloat(enemy + 0x118C), maxLife = loadFloat(enemy + 0x1188);
        if (life > 1.0f && maxLife > 0.0f && c.postureBreakDamage > 0.0f)
            storeFloat(enemy + 0x118C, std::max(1.0f, life - maxLife * c.postureBreakDamage));
        logf("[combat] posture break on %08X", enemy);
    }
}

void noteEnemy(uint32_t enemy) {
    if (!enemy) return;
    g_lastEnemy = enemy;
    g_lastEnemyAt = nowMs();
}
int64_t g_lastFrameMs = 0;

// Float constants rewritten while the mod is on (originals kept; the cheats' own patches of
// the same words win while they are on).
struct Patch {
    uint32_t address;
    uint32_t original = 0;
    bool saved = false;
};
Patch g_jumpRows[] = {{0x829D49B4}, {0x829D49F4}, {0x829D4A34}, {0x829D4A54}};  // rows 0/2/4/5 height
Patch g_gravityWord[] = {{0x8200E600}};
Patch g_zipSpeed[] = {{0x820242D4}};     // grapple pull speed
Patch g_hitDistance[] = {{0x820242BC}};  // grapple hit distance, squared (1100^2)

void scalePatches(Patch* patches, size_t count, float scale, bool yield) {
    for (size_t i = 0; i < count; ++i) {
        Patch& p = patches[i];
        if (!p.saved) {
            p.original = load32(p.address);
            p.saved = true;
        }
        if (yield) continue;  // a cheat owns these words right now
        float value;
        std::memcpy(&value, &p.original, 4);
        storeFloat(p.address, value * scale);
    }
}

bool cheatOn(const char* id) { return g_api->cheatEnabled(id) != 0; }


// Discovery aid, TENCHU_TRACE=combatprobe: logs when small integer fields of the player (state
// numbers: idle, run, grapple, stealth kill...) change, and each enemy's AI state (+0x1420), life
// and guard gauge. Do one action at a time (a grab, a stealth kill, a dodge) and send the log.
void probe() {
    static const bool on = traceOn("combatprobe");
    if (!on) return;
    constexpr uint32_t kWords = 0x1800 / 4;
    static uint32_t previous[kWords];
    static uint32_t lastPlayer = 0;
    static bool havePrevious = false;
    const uint32_t p = player();
    if (p != lastPlayer) {
        lastPlayer = p;
        havePrevious = false;
    }
    if (p) {
        for (uint32_t i = 0; i < kWords; ++i) {
            const uint32_t value = load32(p + i * 4);
            if (havePrevious && value != previous[i] && value < 0x100 && previous[i] < 0x100)
                logf("[probe] player+0x%X: %u -> %u", i * 4, previous[i], value);
            previous[i] = value;
        }
        havePrevious = true;
        // The hook point the grapple verdict stores (player+4416 / +5200): it should appear when you aim at a hookable spot.
        static float hookPrevious[8] = {};
        float hookNow[8];
        for (int i = 0; i < 4; ++i) {
            hookNow[i] = loadFloat(p + 4416 + i * 4);
            hookNow[4 + i] = loadFloat(p + 5200 + i * 4);
        }
        for (int i = 0; i < 8; ++i)
            if (!(std::fabs(hookNow[i] - hookPrevious[i]) < 0.5f)) {
                logf("[probe] hook point: +4416 (%.1f %.1f %.1f %.1f)  +5200 (%.1f %.1f %.1f %.1f)", hookNow[0], hookNow[1],
                     hookNow[2], hookNow[3], hookNow[4], hookNow[5], hookNow[6], hookNow[7]);
                std::memcpy(hookPrevious, hookNow, sizeof(hookNow));
                break;
            }
    }
    struct Seen { uint32_t state; float life, gauge; };
    static std::map<uint32_t, Seen> enemies;
    const uint32_t count = std::min<uint32_t>(load32(0x82B58E6C), 64);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t e = load32(0x82B57930 + 4 * i);
        if (!e || e == p) continue;
        const Seen now{load32(e + 0x1420), loadFloat(e + 0x118C), loadFloat(e + kGauge)};
        auto [it, fresh] = enemies.try_emplace(e, now);
        if (!fresh && (it->second.state != now.state || it->second.life != now.life ||
                       std::abs(it->second.gauge - now.gauge) > 0.5f)) {
            logf("[probe] enemy %08X: state %u -> %u, life %.1f -> %.1f, guard %.1f -> %.1f", e, it->second.state,
                 now.state, it->second.life, now.life, it->second.gauge, now.gauge);
            it->second = now;
        }
    }
}

void noteInput(uint8_t leftTrigger) {
    const bool down = leftTrigger > 100;
    if (down && !g_guardHeld.exchange(true)) g_guardDownAt = nowMs();
    else if (!down) g_guardHeld = false;
}

// ---- Air control ----------------------------------------------------------------------------
// The game gives no steering once you leave the ground. While airborne (jump 11/12, fall 15) the left
// stick, relative to the camera, moves the player sideways by writing its position (+0x70 and its
// mirror +0xD80). Which way the stick's X goes in world space is not known up front, so it is learnt
// from the first runs on the ground: the mapping whose prediction matches how the player actually moved wins.
float g_stickX = 0.0f, g_stickY = 0.0f;   // left stick, -1..1 (up = +Y), as the game sees it
std::atomic<bool> g_pullActive{false};
std::atomic<bool> g_hookBtnHeld{false};
std::atomic<int64_t> g_peekHideUntil{0};  // the door-peek probe: until then the camera stays third person (no first-person flash when there is no door)
std::atomic<int64_t> g_aimAt{0};  // the last frame the over-the-shoulder aim camera was shown
float g_aimForward[2] = {0.0f, 1.0f};  // its heading on the ground
float g_camForward[2] = {0.0f, 1.0f};     // camera forward on the ground plane
double g_mapScore = 0.0;                  // > 0: right = (fz, -fx); < 0: right = (-fz, fx)
float g_lastPos[2] = {0.0f, 0.0f};
bool g_lastPosValid = false;
int64_t g_lastPosMs = 0;

void steer(uint32_t p, const Config& c, double dt) {
    const uint32_t state = load32(p + 0x1220);
    const float pos[2] = {loadFloat(p + 0x70), loadFloat(p + 0x78)};
    const int64_t now = nowMs();
    const float mag = std::sqrt(g_stickX * g_stickX + g_stickY * g_stickY);
    const float fx = g_camForward[0], fz = g_camForward[1];
    const float rx = fz, rz = -fx;  // candidate A: right = up x forward
    if (state <= 10 && mag > 0.7f && g_lastPosValid && now - g_lastPosMs > 0 && now - g_lastPosMs < 100) {
        // on the ground, running: compare the real move with both candidate mappings
        const float mx = pos[0] - g_lastPos[0], mz = pos[1] - g_lastPos[1];
        const float ax = fx * g_stickY + rx * g_stickX, az = fz * g_stickY + rz * g_stickX;
        const float bx = fx * g_stickY - rx * g_stickX, bz = fz * g_stickY - rz * g_stickX;
        g_mapScore = std::clamp(g_mapScore * 0.995 + double(mx * ax + mz * az) - double(mx * bx + mz * bz), -50000.0, 50000.0);
    }
    g_lastPos[0] = pos[0];
    g_lastPos[1] = pos[1];
    g_lastPosValid = true;
    g_lastPosMs = now;

    const bool airborne = state == 11 || state == 12 || state == 15;
    if (!airborne || c.airControl <= 0.0f || mag < 0.25f || dt <= 0.0) return;
    const float sign = g_mapScore >= 0.0 ? 1.0f : -1.0f;
    float dx = fx * g_stickY + sign * rx * g_stickX;
    float dz = fz * g_stickY + sign * rz * g_stickX;
    const float n = std::sqrt(dx * dx + dz * dz);
    if (n < 0.01f) return;
    const float amount = std::min(1.0f, mag) * 200.0f * c.airControl * float(dt);
    dx = dx / n * amount;
    dz = dz / n * amount;
    storeFloat(p + 0x70, pos[0] + dx);
    storeFloat(p + 0x78, pos[1] + dz);
    storeFloat(p + 0xD80, loadFloat(p + 0xD80) + dx);
    storeFloat(p + 0xD88, loadFloat(p + 0xD88) + dz);
}

// ---- Lock-on target switching ----------------------------------------------------------------------------
// The field of the player object that holds the locked target is unknown, so it is learned: while RT is held a
// field that keeps pointing at an enemy (and is not an enemy pointer when RT is up) scores up.
std::atomic<bool> g_lockHeld{false};
std::atomic<int> g_switchDir{0};
int g_lockScore[0x600];
uint32_t g_ownTarget = 0, g_turnTarget = 0;
int64_t g_turnUntil = 0;
uint32_t g_lockOffset = 0;

void pullFrame();
void trackPlayerMotion();
void sampleYaw(uint32_t pl, float vx, float vy, float vz);

void lockSwitchFrame() {
    const uint32_t pl = player();
    if (!pl) return;
    const uint32_t count = std::min<uint32_t>(load32(0x82B58E6C), 64);
    uint32_t foes[64];
    uint32_t n = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t e = load32(0x82B57930 + 4 * i);
        if (e && e != pl && loadFloat(e + 0x118C) > 0.0f) foes[n++] = e;
    }
    const bool locked = g_lockHeld.load();
    static uint32_t frame = 0;
    if (!g_lockOffset && ++frame % 2 == 0 && n > 0) {
        for (uint32_t k = 0x100 / 4; k < 0x600; ++k) {
            const uint32_t v = load32(pl + 4 * k);
            bool isFoe = false;
            for (uint32_t i = 0; i < n; ++i) if (foes[i] == v) { isFoe = true; break; }
            int& sc = g_lockScore[k];
            if (locked) sc += isFoe ? 2 : -1; else sc += isFoe ? -1 : 0;
            sc = std::clamp(sc, -400, 400);
            if (sc >= 60) {
                g_lockOffset = 4 * k;
                logf("[lock] target field learned at player+0x%X", g_lockOffset);
                break;
            }
        }
    }
    if (!g_lockOffset && locked && n > 0) {  // not learned yet: say what the best candidates are
        static int64_t lastDiag = 0;
        const int64_t t = nowMs();
        if (t - lastDiag > 3000) {
            lastDiag = t;
            int b1 = 0, b2 = 0;
            for (int k = 0x100 / 4; k < 0x600; ++k) {
                if (g_lockScore[k] > g_lockScore[b1]) { b2 = b1; b1 = k; } else if (g_lockScore[k] > g_lockScore[b2]) b2 = k;
            }
            logf("[lock] locked on, target field not learned: best +0x%X score %d, +0x%X score %d, %u enemies", 4 * b1,
                 g_lockScore[b1], 4 * b2, g_lockScore[b2], n);
        }
    }
    const int dir = g_switchDir.exchange(0);
    if (dir && locked) logf("[lock] switch %s requested (field %s, %u enemies)", dir > 0 ? "right" : "left", g_lockOffset ? "known" : "unknown", n);
    if (!locked) { g_turnTarget = 0; g_ownTarget = 0; }
    if (!locked || n == 0) return;
    // The plugin's own target: the enemy nearest the middle of the view when the lock starts, then whichever the
    // player pushes the camera towards. The camera is then turned to it through the right stick (lockTurnStick), so
    // the game's own lock-on, which follows where the character faces, ends up on that enemy.
    const float fx = g_camForward[0], fz = g_camForward[1];
    const float sgn = g_mapScore >= 0.0 ? 1.0f : -1.0f;
    const float rx = sgn * fz, rz = -sgn * fx;
    const float px = loadFloat(pl + 0x70), pz = loadFloat(pl + 0x78);
    auto angleOf = [&](uint32_t e) {
        const float dx = loadFloat(e + 0x70) - px, dz = loadFloat(e + 0x78) - pz;
        return std::atan2(dx * rx + dz * rz, dx * fx + dz * fz);
    };
    auto near = [&](uint32_t e) {
        const float dx = loadFloat(e + 0x70) - px, dz = loadFloat(e + 0x78) - pz;
        return dx * dx + dz * dz < 1500.0f * 1500.0f;
    };
    bool ownAlive = false;
    for (uint32_t i = 0; i < n; ++i) if (foes[i] == g_ownTarget && near(g_ownTarget)) ownAlive = true;
    if (!ownAlive) {  // pick the enemy nearest the view's centre
        g_ownTarget = 0;
        float bestA = 1e9f;
        for (uint32_t i = 0; i < n; ++i) {
            if (!near(foes[i])) continue;
            const float a = std::fabs(angleOf(foes[i]));
            if (a < bestA) { bestA = a; g_ownTarget = foes[i]; }
        }
        if (g_ownTarget) logf("[lock] own target %08X", g_ownTarget);
    }
    if (!dir || !g_ownTarget) return;
    const float curA = angleOf(g_ownTarget);
    uint32_t best = 0;
    float bestGap = 1e9f;
    for (uint32_t i = 0; i < n; ++i) {
        if (foes[i] == g_ownTarget || !near(foes[i])) continue;
        const float gap = (angleOf(foes[i]) - curA) * float(dir);
        if (gap > 0.02f && gap < bestGap) { bestGap = gap; best = foes[i]; }
    }
    if (!best) return;
    logf("[lock] target %08X -> %08X (%s)", g_ownTarget, best, dir > 0 ? "right" : "left");
    g_ownTarget = best;
    g_turnTarget = best;
    g_turnUntil = nowMs() + 900;
    if (g_lockOffset) store32(pl + g_lockOffset, best);  // and the game's own field, when it was learned
}

// Right-stick value (-1..1) that turns the camera towards the chosen target after a switch; 0 when there is nothing to do.
float lockTurnStick() {
    if (!g_turnTarget || nowMs() > g_turnUntil) { g_turnTarget = 0; return 0.0f; }
    const uint32_t pl = player();
    if (!pl || !(loadFloat(g_turnTarget + 0x118C) > 0.0f)) { g_turnTarget = 0; return 0.0f; }
    const float fx = g_camForward[0], fz = g_camForward[1];
    const float sgn = g_mapScore >= 0.0 ? 1.0f : -1.0f;
    const float dx = loadFloat(g_turnTarget + 0x70) - loadFloat(pl + 0x70), dz = loadFloat(g_turnTarget + 0x78) - loadFloat(pl + 0x78);
    const float angle = std::atan2(dx * sgn * fz + dz * -sgn * fx, dx * fx + dz * fz);
    if (std::fabs(angle) < 0.07f) { g_turnTarget = 0; return 0.0f; }
    const float v = std::clamp(angle * 1.5f, -1.0f, 1.0f);
    return std::fabs(v) < 0.3f ? (v < 0 ? -0.3f : 0.3f) : v;
}

// A network game is running (the title's game packets seen in the last 3 s) and net_safe is on. The game's network code owns the
// characters then: what the mod writes into one (state, position) is lost, ignored or, worse, wrong on the other machine. The
// features that force a state or a position stand down; the input-level ones (blocking on LT, the hook through the game's buttons,
// the camera, the lock-on) stay.
bool netSafeNow() {
    static std::atomic<bool> was{false};
    const Config& c = config();
    const bool on = c.enabled && c.netSafe && g_api && g_api->size >= offsetof(TzPluginApi, netPlay) + sizeof(g_api->netPlay) && g_api->netPlay && g_api->netPlay();
    if (on != was.exchange(on)) logf("[net-safe] %s", on ? "network game: no forced states or positions (the hook goes through the game's own buttons, no aim walk)" : "no network game: all features back");
    return on;
}
bool api_ok() { return g_api && g_api->setState && !netSafeNow(); }

// Multiplayer study: the mod acts on the global player (*0x82B58A58). With two players the local character may be another actor of the
// list. Every 2 s (60 lines at most) every player-type actor is logged with its state and position, next to the global pointer, so a log
// from each machine shows which actor moves with the local pad.
uint16_t g_rawButtons = 0;  // the pad as the game's player pressed it, before this filter changed it
std::atomic<int> g_padLeftX{0}, g_padLeftY{0};
void playersStudy() {
    static int64_t last = 0;
    static int lines = 0;
    const int64_t t = nowMs();
    if (t - last < 2000 || lines >= 60) return;
    last = t;
    const uint32_t g = load32(0x82B58A58);
    const uint32_t count = std::min<uint32_t>(load32(0x82B58E6C), 64);
    int players = 0;
    std::string list;
    char buf[160];
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t e = load32(0x82B57930 + 4 * i);
        if (!e || !playerType(e)) continue;
        ++players;
        std::snprintf(buf, sizeof buf, " [%08X%s%s state %u pos (%.0f, %.0f, %.0f) life %.0f]", e, e == g ? " = global" : "", e == player() ? " = LOCAL" : "", load32(e + 0x1220),
                      loadFloat(e + 0x70), loadFloat(e + 0x74), loadFloat(e + 0x78), loadFloat(e + 0x118C));
        list += buf;
    }
    if (players < 2 && lines > 0) return;   // a single player: said once
    ++lines;
    logf("[players] global %08X, %d player actor(s) of %u:%s | pad: buttons %04X left (%d, %d)", g, players, count, list.c_str(), g_rawButtons, g_padLeftX.load(), g_padLeftY.load());
}

// Enemy AI study (v66): reads only. Every enemy within 2500 units is followed; a change of its state (+0x1220) is logged with its class (vtable),
// type word (+0xA0), the distance to the player and the words of 0x1000..0x13FF that changed since the last quiet snapshot (at most 10, the step counter
// +0x1224 left out): the alert level, the target and the timers of the AI should show up among them. A summary of the nearest ones every 3 s.
void aiStudy() {
    static int lines = 0;
    if (lines >= 500) return;
    const uint32_t pl = player();
    if (!pl) return;
    struct Snap { uint32_t state = 0xFFFFFFFF; int64_t at = 0, since = 0; uint32_t words[256] = {}; };
    static std::map<uint32_t, Snap> snaps;
    static std::map<uint32_t, int> classes;
    const int64_t t = nowMs();
    const uint32_t count = std::min<uint32_t>(load32(0x82B58E6C), 64);
    const float px = loadFloat(pl + 0x70), pz = loadFloat(pl + 0x78);
    if (count == 0) { snaps.clear(); return; }
    static int64_t lastSummary = 0;
    const bool summary = t - lastSummary >= 3000;
    std::string list;
    int listed = 0;
    for (uint32_t i = 0; i < count && lines < 500; ++i) {
        const uint32_t e = load32(0x82B57930 + 4 * i);
        if (!e || e == pl || playerType(e)) continue;
        const float dx = loadFloat(e + 0x70) - px, dz = loadFloat(e + 0x78) - pz;
        const float d = std::sqrt(dx * dx + dz * dz);
        const uint32_t vt = load32(e), type = load32(e + 0xA0), st = load32(e + 0x1220);
        if (!classes.count(vt)) { classes[vt] = 0; ++lines; logf("[ai] enemy class vtable %08X: type word %08X, first seen as %08X in state %u, life %.0f/%.0f", vt, type, e, st, loadFloat(e + 0x118C), loadFloat(e + 0x1188)); }
        if (d > 2500.0f) continue;
        Snap& s = snaps[e];
        uint32_t now[256];
        for (int w = 0; w < 256; ++w) now[w] = load32(e + 0x1000 + 4 * w);
        if (s.state != 0xFFFFFFFF && st != s.state) {
            std::string ch;
            int n = 0;
            for (int w = 0; w < 256 && n < 10; ++w) {
                const uint32_t off = 0x1000 + 4 * w;
                if (off == 0x1220 || off == 0x1224 || now[w] == s.words[w]) continue;
                char b[48];
                std::snprintf(b, sizeof b, " +%X %X>%X", off, s.words[w], now[w]);
                ch += b;
                ++n;
            }
            ++lines;
            logf("[ai] %08X vt %08X state %u -> %u after %lld ms, dist %.0f, life %.0f, player state %u |%s", e, vt, s.state, st, (long long)(t - s.since), d, loadFloat(e + 0x118C), load32(pl + 0x1220), ch.c_str());
            s.since = t;
            std::memcpy(s.words, now, sizeof now);
            s.at = t;
        } else if (s.state == 0xFFFFFFFF || t - s.at >= 250) {
            std::memcpy(s.words, now, sizeof now);
            s.at = t;
            if (s.state == 0xFFFFFFFF) s.since = t;
        }
        s.state = st;
        if (summary && listed < 6) {
            char b[96];
            std::snprintf(b, sizeof b, " [%08X vt %08X st %u d %.0f life %.0f]", e, vt, st, d, loadFloat(e + 0x118C));
            list += b;
            ++listed;
        }
    }
    if (summary) {
        lastSummary = t;
        if (listed) { ++lines; logf("[ai] nearby:%s | player state %u", list.c_str(), load32(pl + 0x1220)); }
    }
}

void applyFrame() {
    const Config& c = config();
    if (!c.enabled) return;
    playersStudy();
    if (c.aiStudy) aiStudy();
    const int64_t now = nowMs();
    const double dt = g_lastFrameMs ? std::min<double>(0.1, (now - g_lastFrameMs) / 1000.0) : 0.0;
    g_lastFrameMs = now;
    if (c.lockSwitch) lockSwitchFrame();
    trackPlayerMotion();
    pullFrame();

    {   // enemy posture recovers when it is not pressed
        std::lock_guard lock(g_postureMutex);
        for (auto it = g_enemyPosture.begin(); it != g_enemyPosture.end();) {
            EnemyPosture& e = it->second;
            e.pressure = std::max(0.0f, e.pressure - 0.6f * float(dt));
            const int64_t hold = c.postureHoldMs + std::min<int64_t>(c.postureHoldMaxExtra, int64_t(e.pressure * float(c.postureHoldPerHit)));
            const int64_t since = now - e.changedAt;
            if (since > hold && e.value > 0.0f) {
                const float life = loadFloat(it->first + 0x118C), maxLife = loadFloat(it->first + 0x1188);
                const float frac = maxLife > 1.0f ? std::clamp(life / maxLife, 0.0f, 1.0f) : 1.0f;
                const float lowMul = frac >= 0.5f ? 1.0f : c.postureLowLifeRegen + (1.0f - c.postureLowLifeRegen) * (frac / 0.5f);
                const float ramp = std::clamp(float(since - hold) / c.postureRampMs, 0.25f, 1.0f);
                e.value = std::max(0.0f, e.value - c.enemyPostureRegen * lowMul * ramp * float(dt));
            }
            if (e.value <= 0.0f && since > 10000 + hold) it = g_enemyPosture.erase(it);
            else ++it;
        }
    }
    {   // The game's own guard gauge of every enemy: a drop is a block (or a hit). It feeds the posture bar even
        // when the guard-break hook does not report it.
        static std::map<uint32_t, float> lastGauge;
        const uint32_t pl = player();
        const uint32_t count = std::min<uint32_t>(load32(0x82B58E6C), 64);
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t e = load32(0x82B57930 + 4 * i);
            if (!e || e == pl || playerType(e)) continue;   // the other player is not an enemy
            const float gauge = loadFloat(e + kGauge);
            auto [it, fresh] = lastGauge.try_emplace(e, gauge);
            if (!fresh) {
                if (it->second - gauge > 0.5f && g_lastDeflectAt.load() + 50 < now && g_selfGaugeDropAt.load() + 50 < now && g_blockHookAt.load() + 120 < now) {
                    noteEnemy(e);
                    addPosture(e, (it->second - gauge) * c.guardDamageToEnemies, c);
                }
                it->second = gauge;
            }
        }
    }
    scalePatches(g_jumpRows, 4, c.jumpHeight, cheatOn("jump"));
    scalePatches(g_gravityWord, 1, c.gravity, cheatOn("gravity"));
    scalePatches(g_zipSpeed, 1, c.grappleSpeed, cheatOn("zip"));
    scalePatches(g_hitDistance, 1, c.grappleRange * c.grappleRange, cheatOn("grapple"));
    probe();

    const uint32_t p = player();
    if (!p) return;
    {   // study of the guard and of the stagger after a hit: states and motions around a guard press and after damage ([guard], [hit-stun])
        static int64_t lastDown = 0, guardWatch = 0, hitWatch = 0, nextLog = 0;
        static float lastLife = -1.0f, lastG = -1.0f;
        static int guardRuns = 0, hitRuns = 0;
        const int64_t nowT = nowMs();
        const int64_t down = g_guardDownAt.load();
        {   // the guard state, the stagger after a hit, and a guard that comes at once
            static uint32_t lastSt = 0;
            static int64_t stunSince = 0, guardHitSince = 0;
            const uint32_t st = load32(p + 0x1220);
            if (st == 3 && lastSt != 3) g_guardStateAt = nowT;
            lastSt = st;
            bool stun = false;
            for (uint32_t v : c.stunStates) stun = stun || v == st;
            const bool pressed = down != lastDown && down;
            if (pressed && !g_pullActive.load() && api_ok()) {
                if (c.guardCancelStun && stun) { g_api->setState(3); logf("[guard] LT in the stagger (state %u): guard at once", st); stunSince = 0; }
                else if (c.guardFast && (st == 0 || st == 1 || st == 2)) { g_api->setState(3); TZ_TRACE("combat", "[guard] LT pressed in state %u: guard at once", st); }
            }
            if (stun) {
                if (!stunSince) stunSince = nowT;
                if (c.stunMaxMs > 0 && nowT - stunSince > c.stunMaxMs && api_ok()) {
                    logf("[stun] state %u cut after %lld ms", st, (long long)(nowT - stunSince));
                    g_api->setState(g_guardHeld.load() ? 3 : 0); stunSince = 0;
                }
            } else stunSince = 0;
            if (st == 4) {
                if (!guardHitSince) guardHitSince = nowT;
                if (c.guardHitMs > 0 && nowT - guardHitSince > c.guardHitMs && api_ok()) {
                    logf("[stun] blocked-hit reaction cut after %lld ms", (long long)(nowT - guardHitSince));
                    g_api->setState(g_guardHeld.load() ? 3 : 0); guardHitSince = 0;
                }
            } else guardHitSince = 0;
        }
        if (down != lastDown) { lastDown = down; if (down && guardRuns < 14) { ++guardRuns; guardWatch = down + 800; nextLog = 0; logf("[guard] LT pressed (run %d)", guardRuns); } }
        const float life = loadFloat(p + 0x118C), gg = loadFloat(p + kGauge);
        if (lastLife >= 0.0f && hitRuns < 14 && (life < lastLife - 0.5f || gg < lastG - 2.0f)) {
            ++hitRuns; hitWatch = nowT + 1800; nextLog = 0;
            logf("[hit-stun] hit %d: life %.1f -> %.1f, guard %.1f -> %.1f, state %u", hitRuns, lastLife, life, lastG, gg, load32(p + 0x1220));
        }
        lastLife = life; lastG = gg;
        if ((nowT < guardWatch || nowT < hitWatch) && nowT >= nextLog) {
            nextLog = nowT + 80;
            logf("[%s] +%lld ms state %u motion %u kind %u guard %.0f held %d", nowT < hitWatch ? "hit-stun" : "guard",
                 (long long)(nowT < hitWatch ? 1800 - (hitWatch - nowT) : 800 - (guardWatch - nowT)), load32(p + 0x1220), load32(p + 0xE34),
                 load32(p + 0x1128), loadFloat(p + kGauge), g_guardHeld.load() ? 1 : 0);
        }
    }
    if (!g_pullActive.load()) steer(p, c, dt);
    if (c.aimWalk && !netSafeNow() && !g_pullActive.load() && nowMs() - g_aimAt.load() < 150 && load32(p + 0x1220) != 45 && dt > 0.0) {   // slow walk while aiming
        const float sx = g_stickX, sy = g_stickY, mag = std::min(1.0f, std::sqrt(sx * sx + sy * sy));
        if (mag > 0.15f) {
            const float fx = g_aimForward[0], fz = g_aimForward[1], rx = fz, rz = -fx;
            const float wx = fx * sy + rx * sx, wz = fz * sy + rz * sx, wl = std::sqrt(wx * wx + wz * wz);
            if (wl > 0.01f) {
                const float step = c.aimWalkSpeed * mag * float(dt) / wl;
                const float nx = loadFloat(p + 0x70) + wx * step, nz = loadFloat(p + 0x78) + wz * step;
                storeFloat(p + 0x70, nx); storeFloat(p + 0x78, nz);
                storeFloat(p + 0xD80, nx); storeFloat(p + 0xD88, nz);
                static int64_t lastLog = 0;
                if (nowMs() - lastLog > 2000) { lastLog = nowMs(); logf("[aim] walking while aiming: %.0f units/s, state %u", c.aimWalkSpeed * mag, load32(p + 0x1220)); }
            }
        }
    }
    float gauge = loadFloat(p + kGauge);
    g_playerGaugeBefore = gauge;
    // Posture recovers while you are not holding guard (the game's own recovery stays).
    if (c.playerPostureRegen > 0.0f && !g_guardHeld.load() && gauge > 0.0f && gauge < kGaugeMax && dt > 0.0) {
        gauge = std::min<float>(float(kGaugeMax), gauge + c.playerPostureRegen * float(dt));
        storeFloat(p + kGauge, gauge);
        g_playerGaugeBefore = gauge;
    }
}

// Posture lost to a landed hit. Never below 1: the break itself happens at the next blocked hit
// (the game's own test), so nothing here can leave a character in a state the game does not know.
void dropPosture(uint32_t character, double amount) {
    if (!config().postureSystem || amount <= 0.0) return;
    const float gauge = loadFloat(character + kGauge);
    if (!(gauge > 1.0f)) return;
    storeFloat(character + kGauge, float(std::max(1.0, double(gauge) - amount)));
    g_selfGaugeDropAt = nowMs();
}

void adjustDamage(uint32_t target, uint32_t attacker, double* damagePtr) {
    double& damage = *damagePtr;
    const Config& c = config();
    if (!c.enabled || !target || damage <= 0.0 || damage >= 1000.0) return;  // heals and stealth kills untouched
    if (playerType(target)) {
        damage *= c.damageTaken;
        if (target == player() && g_guardHeld.load() && c.wideGuard > 0.0f) damage *= 1.0 - c.wideGuard;  // a forgiving guard
        if (attacker) {
            const uint32_t at = load32(attacker + 0xA0);
            if (!(at & 0x1000) && !(at & 0x10000)) noteEnemy(attacker);
        }
        dropPosture(target, damage * c.postureOnHitPlayer);
        return;
    }
    const uint32_t p = player();
    const uint32_t type = attacker ? load32(attacker + 0xA0) : 0;
    const bool byPlayer = (type & 0x1000) || ((type & 0x10000) && p && load32(attacker + 0xCC) == load32(p + 0x9C));
    if (byPlayer) {
        noteEnemy(target);
        damage *= c.damageDealt;
        dropPosture(target, damage * c.postureOnHitEnemies);
        addPosture(target, float(damage * c.postureOnHitEnemies), c);
    }
}

double adjustGuardGauge(uint32_t character, double gauge) {
    const Config& c = config();
    if (!c.enabled || !character) return gauge;
    const bool isPlayer = playerType(character);
    // Network game: the other player's guard is decided by their own machine (our LT and gauge history are not theirs).
    if (isPlayer && character != player()) return gauge;
    // Gauge before the hit: tracked per frame for the player; read from the character otherwise
    // (the game stores the new value after this test).
    const double before = isPlayer ? double(g_playerGaugeBefore.load()) : double(loadFloat(character + kGauge));
    double spent = std::max(0.0, before - gauge);

    if (isPlayer) {
        const int64_t down = g_guardDownAt.load();
        const int64_t nowT = nowMs();
        const int64_t lastDeflect = g_lastDeflectAt.load();
        const int64_t gs = g_guardStateAt.load();
        const int64_t from = (c.deflectFromGuard && gs >= down) ? gs : down;   // the window starts when the guard really exists
        const bool fresh = down && nowT - from <= c.deflectWindowMs;
        const bool chained = lastDeflect && nowT - lastDeflect <= c.deflectChainMs;
        const bool deflect = c.deflectWindowMs > 0 && g_guardHeld.load() && (fresh || chained);
        if (deflect) {
            g_lastDeflectAt = nowT;
            const uint32_t foe = nearestEnemy(450.0f);
            noteEnemy(foe);
            addPosture(foe, c.deflectPostureDamage, c);
            spent *= c.deflectPunish;
            const double result = std::min(kGaugeMax, before - spent + c.deflectGaugeGain);
            TZ_TRACE("combat", "[combat] DEFLECT %.1f ms after guard: gauge %.1f -> %.1f", double(nowMs() - down), before, result);
            return result;
        }
        spent *= c.guardDamageToPlayer;
    } else {
        spent *= c.guardDamageToEnemies;
        noteEnemy(character);
        g_blockHookAt = nowMs();
        addPosture(character, std::max(float(spent), 10.0f), c);  // a block always costs the enemy some posture
    }
    const double result = before - spent;
    TZ_TRACE("combat", "[combat] blocked hit on %08X (%s): gauge %.1f -> %.1f", character, isPlayer ? "player" : "enemy",
             before, result);
    return result;
}

float distance3(const float* a, const float* b) {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return std::sqrt(x * x + y * y + z * z);
}

// Over-the-shoulder camera: only for the gameplay follow camera (target near the player, eye
// well back), so first-person views and cutscene cameras pass through untouched. World is y-up,
// left-handed (Direct3D): right = up x forward.
int g_hookPhase = 0;              // the one-button hook's phase (0 idle), set by hookMacro
bool g_hookHideView = false;      // that hook started on the ground: keep the third-person view
float g_thirdPerson[8];           // the last third-person camera handed out (eye, target)
bool g_haveThirdPerson = false;
bool g_firstPerson = false;       // the camera is at the head and is not a follow camera (first-person aim)
float g_headDist = 0.0f;          // eye to player distance of the last camera that was not the plain follow camera

void adjustCamera(float* eye, float* target) {
    const Config& c = config();
    if (c.enabled && c.hideAimView && g_hookPhase != 0 && g_hookHideView && g_haveThirdPerson) {  // the aim view is hidden
        for (int i = 0; i < 4; ++i) { eye[i] = g_thirdPerson[i]; target[i] = g_thirdPerson[4 + i]; }
        return;
    }
    if (c.enabled && nowMs() < g_peekHideUntil.load() && g_haveThirdPerson) {   // probing for a door: the first-person view is kept off the screen
        for (int i = 0; i < 4; ++i) { eye[i] = g_thirdPerson[i]; target[i] = g_thirdPerson[4 + i]; }
        return;
    }
    struct Remember {  // saves the camera on the way out when it is a normal follow camera
        float* e; float* t; bool ok = false;
        ~Remember() {
            if (!ok) return;
            for (int i = 0; i < 4; ++i) { g_thirdPerson[i] = e[i]; g_thirdPerson[4 + i] = t[i]; }
            g_haveThirdPerson = true;
        }
    } remember{eye, target};
    if (!c.enabled) return;
    const uint32_t p = player();
    if (!p) return;
    g_firstPerson = true;
    const float position[3] = {loadFloat(p + 0x70), loadFloat(p + 0x74), loadFloat(p + 0x78)};
    const float away = distance3(eye, target);
    if (!(away > 100.0f) || !(away < 1000.0f) || distance3(target, position) > 300.0f) {
        // Not a follow camera. A first-person aim view (eye at the head, not the door peek) becomes an over-the-shoulder zoom.
        static int64_t zoomT0 = 0;
        const float headDist = std::sqrt((eye[0] - position[0]) * (eye[0] - position[0]) + (eye[1] - position[1]) * (eye[1] - position[1]) + (eye[2] - position[2]) * (eye[2] - position[2]));
        g_headDist = headDist;
        // A camera that is not the plain follow camera but sits far from the player (the lock-on camera, a camera pushed in by a wall,
        // a mouse-driven camera) is a third-person view: LB double taps for the hook must keep working there (v55).
        if (headDist > 200.0f) g_firstPerson = false;
        const uint32_t ps = load32(p + 0x1220);
        const bool aim = c.aimShoulder && (ps == 0 || ps == 6 || ps == 7) && !g_pullActive.load() && headDist < 260.0f && away > 0.001f && g_haveThirdPerson;
        if (!aim) {
            zoomT0 = 0;
            static int64_t lastNote = 0;
            if (c.aimShoulder && headDist < 600.0f && load32(p + 0x1220) != 45 && nowMs() - lastNote > 1500) {
                lastNote = nowMs();
                logf("[aim] zoom not shown: state %u head distance %.0f, eye-target %.3f, third-person camera known %d", load32(p + 0x1220), headDist, away, g_haveThirdPerson ? 1 : 0);
            }
            return;
        }
        const int64_t now = nowMs();
        if (!zoomT0) zoomT0 = now;
        const float k = std::clamp(float(now - zoomT0) / 250.0f, 0.0f, 1.0f), blend = k * k * (3.0f - 2.0f * k);
        float fw[3] = {target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]};
        for (float& v : fw) v /= away;
        g_aimAt.store(nowMs());
        {
            const float fl = std::sqrt(fw[0] * fw[0] + fw[2] * fw[2]);
            if (fl > 0.05f) { g_aimForward[0] = fw[0] / fl; g_aimForward[1] = fw[2] / fl; }
        }
        float rt[3] = {fw[2], 0.0f, -fw[0]};
        const float flat2 = std::sqrt(rt[0] * rt[0] + rt[2] * rt[2]);
        if (flat2 < 0.05f) return;
        rt[0] /= flat2; rt[2] /= flat2;
        const float side = c.shoulderOffset < 0.0f ? -c.aimOffset : c.aimOffset;
        float e2[3];
        for (int i = 0; i < 3; ++i) e2[i] = eye[i] - fw[i] * c.aimDistance + rt[i] * side;
        e2[1] += c.aimHeight;
        // glide from the last follow camera (eye and target) to the zoom camera
        // v59: the target moves with the eye (the view is only translated). Until v58 the target stayed where it was, only 100 units ahead of the head, so the
        // view direction (and with it everything the game throws along the view: shuriken, arrows) was turned by atan(offset / (100 + distance)): about 10 degrees
        // to the side and 3 down with the defaults.
        for (int i = 0; i < 3; ++i) {
            const float tEye = g_thirdPerson[i], tTar = g_thirdPerson[4 + i];
            const float t2 = e2[i] + fw[i] * away;
            eye[i] = tEye + (e2[i] - tEye) * blend;
            target[i] = tTar + (t2 - tTar) * blend;
        }
        static bool logged = false;
        if (!logged) { logged = true; logf("[aim] over-the-shoulder zoom on (head distance %.0f)", headDist); }
        return;
    }
    remember.ok = true;  // a follow camera
    g_firstPerson = false;
    {
        const float fx = target[0] - eye[0], fz = target[2] - eye[2];
        const float n = std::sqrt(fx * fx + fz * fz);
        if (n > 1.0f) { g_camForward[0] = fx / n; g_camForward[1] = fz / n; }
    }
    if (c.shoulderOffset == 0.0f && c.cameraDistance == 1.0f && c.cameraHeight == 0.0f) return;
    float forward[3] = {target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]};
    for (float& v : forward) v /= away;
    float right[3] = {forward[2], 0.0f, -forward[0]};  // (0,1,0) x forward
    const float flat = std::sqrt(right[0] * right[0] + right[2] * right[2]);
    if (flat < 0.05f) return;  // looking straight up or down
    right[0] /= flat;
    right[2] /= flat;
    for (int i = 0; i < 3; ++i) eye[i] = target[i] + (eye[i] - target[i]) * c.cameraDistance;
    for (int i = 0; i < 3; ++i) {
        eye[i] += right[i] * c.shoulderOffset;
        target[i] += right[i] * c.shoulderOffset;
    }
    eye[1] += c.cameraHeight;
    target[1] += c.cameraHeight;
}

uint16_t hookButtonBit(const std::string& name) {
    if (name == "r3" || name == "lb2") return name == "lb2" ? 0x0100 : 0x0080;
    if (name == "back") return 0x0020;
    if (name == "ls") return 0x0040;
    if (name == "dpad_up") return 0x0001;
    if (name == "dpad_down") return 0x0002;
    if (name == "dpad_left") return 0x0004;
    if (name == "dpad_right") return 0x0008;
    return 0;
}

// Measured in a play log: while the aim view looks at a hookable spot, the vector at player+4416
// carries that point with w above 1 (6-9, easing in) and equals the one at +5200; otherwise it
// sits at the player's feet with w = 1.0. The player's state is +0x1220: 34 = hook thrown, 35 = zipping.
bool hookPointValid() {
    const uint32_t p = player();
    return p && loadFloat(p + 4416 + 12) > 1.5f;
}
uint32_t playerState() {
    const uint32_t p = player();
    return p ? load32(p + 0x1220) : 0;
}

// ---- The plugin's own hook pull (ground and air) -------------------------------------------------------
// The game's own hook needs its aim state, which it refuses in the air and which fought the macro on the ground. The
// plugin pulls the player itself: it takes the hook point the runtime's probe found (a wall or ledge in view), turns the
// character toward it (the left stick is driven toward the point), plays the hook motions, moves the player there along
// an accelerating line by writing its position, and holds gravity off during the pull and a short hang. Holding the hook
// button when the pull ends flings the player off in the direction of the left stick (or the camera).
enum PullPhase { PullWindup, PullFly, PullHang, PullLaunch };
struct Pull {
    bool active = false;
    int phase = PullWindup;
    bool air = false;               // started in the air with momentum: it keeps flying while the throw plays and then curves in
    float from[3] = {0, 0, 0}, to[3] = {0, 0, 0};
    float cur[3] = {0, 0, 0};       // air: the position the plugin integrates (it overwrites the game's position each frame)
    float vel[3] = {0, 0, 0};       // air: velocity in units/s
    float v0 = 0.0f;                // air: speed when the pull started
    float dir[2] = {0, 1};          // ground-plane direction the character should face
    double clock = 0.0;             // the pull's own clock (s): each frame adds the real time, capped, so a hitch slows it down
    double phaseT0 = 0.0;           // clock at the start of the current phase
    int64_t lastMs = 0;             // wall clock at the last frame, and at the start of the pull
    int64_t startMs = 0;
    float dur = 0.3f;               // length of the fly / launch phase (air: an estimate)
    float throwSec = 0.3f;          // the throw animation plays this long before the pull starts
    float arriveSec = 0.22f;        // the arrival is held this long at the end
    uint32_t gravityBits = 0;
    bool gravityOff = false;
    uint32_t prevMotion = 0xFFFFFFFF;
    uint32_t startState = 0;
    bool pullMotionPlayed = false;
    float written[3] = {0, 0, 0};   // the position this plugin wrote last frame
    bool haveWritten = false;
    float drift[3] = {0, 0, 0};     // what the game itself adds to the position each frame (measured while holding still)
    bool driftSeen = false;
    int driftFrames = 0;
    int blockedFrames = 0;          // frames in a row the game moved the player off the path by more than the drift
    float maxResidual = 0.0f;       // the largest such move seen in this pull (logged at the end)
    float cruise = 0.0f;
    bool fromAir = false;           // the pull started in the air (it picks the pull animation)
    float coastTime = 0.0f;         // PullLaunch: how long the hop lasts
    float coastVel[3] = {0, 0, 0};
    int64_t lastMotionReqMs = 0;
    bool native = false;            // the game's own hook states are running (nothing is written by the plugin)
    bool nativeSeen = false;        // the state became 34 or 35
    double nativeT = 0.0;
    uint32_t nativeLastState = 0xFFFFFFFF;
    uint32_t zipSpeedBits = 0;
    float nativePt[3] = {0, 0, 0};
    float nativeWait = 0.4f;        // seconds of the game's throw state before the zip is let go
    bool nativeSkipped = false;
    bool forced = false, forceFailed = false;   // state 35 was requested during the throw state / the game did not take it
    double forcedAt = 0.0;
    float lastTravel[2] = {0, 1};   // ground-plane direction of the last travel (the hop continues it)
    bool nativeAir = false;         // the game's own zip was started from the air (state 35 straight away)
    bool airAccepted = false;       // ... and it has moved the player
    float nativeStart[3] = {0, 0, 0};
} g_pull;
constexpr uint32_t kGravityAddr = 0x8200E600;
constexpr double kMaxFrameSec = 0.05;     // a frame longer than this (a hitch) advances the pull by this much only
constexpr float kBlockPush = 80.0f;       // units over the measured drift: the game moved the player off the path
constexpr int kBlockFrames = 3;

// Where the player was and how fast it was moving, tracked every frame outside a pull (the air pull starts from this).
float g_trackPos[3] = {0, 0, 0}, g_trackVel[3] = {0, 0, 0};
int64_t g_trackMs = 0;
void trackPlayerMotion() {
    const uint32_t pl = player();
    if (!pl || g_pull.active) { g_trackMs = 0; return; }
    const int64_t now = nowMs();
    const float pos[3] = {loadFloat(pl + 0x70), loadFloat(pl + 0x74), loadFloat(pl + 0x78)};
    if (g_trackMs && now > g_trackMs) {
        const double dt = (now - g_trackMs) / 1000.0;
        float v[3];
        double sp2 = 0.0;
        for (int i = 0; i < 3; ++i) { v[i] = float((pos[i] - g_trackPos[i]) / dt); sp2 += double(v[i]) * v[i]; }
        const bool sane = dt < 0.1 && sp2 < 6000.0 * 6000.0;  // a teleport or a long stall is not a speed
        for (int i = 0; i < 3; ++i) g_trackVel[i] = sane ? g_trackVel[i] * 0.5f + v[i] * 0.5f : 0.0f;
    }
    for (int i = 0; i < 3; ++i) g_trackPos[i] = pos[i];
    g_trackMs = now;
    sampleYaw(pl, g_trackVel[0], g_trackVel[1], g_trackVel[2]);
}

// Length in seconds of the game's animation behind a logical motion id (through the player's motion table, as the
// [motion-map] lines of the log do; the length itself is read from the disc by the runtime). 0 = unknown.
float animSeconds(int logicalId) {
    if (logicalId < 0 || !g_api->motionSeconds || g_api->size < offsetof(TzPluginApi, motionSeconds) + sizeof(void*)) return 0.0f;
    const uint32_t pl = player();
    if (!pl) return 0.0f;
    const uint32_t set = load32(pl + 0xE1C) & 0xFFFF, table = load32(pl + 0x1240);
    if (!table) return 0.0f;
    const uint32_t e = load32(table + (uint32_t(logicalId) * 2 + set) * 4);
    return g_api->motionSeconds(int(e >> 16));
}

// Speed profile of the fly phase as a share of the cruise speed along u = 0..1: it starts at 40%, reaches the cruise
// speed after 15% of the time and slows back to 40% over the last 20%. It never goes above the cruise speed, whatever
// the distance, so the pull no longer gets faster the farther the point is.
float pullSpeedAt(float u) {
    constexpr float kIn = 0.15f, kOut = 0.20f, kEdge = 0.40f;
    if (u < kIn) return kEdge + (1.0f - kEdge) * (u / kIn);
    if (u > 1.0f - kOut) return kEdge + (1.0f - kEdge) * ((1.0f - u) / kOut);
    return 1.0f;
}
// Integral of the profile from 0 to u (midpoint rule): the distance covered, in cruise-speed seconds.
float pullDistanceAt(float u) {
    constexpr int kSteps = 64;
    float sum = 0.0f;
    for (int i = 0; i < kSteps; ++i) sum += pullSpeedAt((float(i) + 0.5f) / float(kSteps) * u);
    return sum / float(kSteps) * u;
}

// Keeps the game's own animation playing: its state handlers put their own animation back within a frame.
void holdMotion(int logical) {
    const uint32_t pl = player();
    if (!pl || logical < 0 || !g_api->playMotion) return;
    if (load32(pl + 0xE34) == uint32_t(logical)) return;
    const int64_t now = nowMs();
    if (now - g_pull.lastMotionReqMs < 70) return;
    g_pull.lastMotionReqMs = now;
    g_api->playMotion(logical);
}

// Turns the character toward the ground-plane direction (dx, dz) by writing the rows of its orientation matrix, but only
// where they look like one (unit length, level): rows at +0x40 right, +0x50 up, +0x60 forward, mirrored at +0xD50...; the
// first valid use is logged. The left stick is driven toward the same direction as well (faceStick).
// Facing. The v34 log showed that the "orientation rows" at +0x40..+0x68 are not an orientation at all (right and forward are zero, the
// "up" row changes like a velocity), so nothing was ever written. The game keeps the yaw as an angle: +0xDA4 (current), +0xDA0 (while
// turning, 0 otherwise) and +0x10DC (previous), and rebuilds the orientation from it. The convention (which axis the angle counts from,
// its direction and an offset) is not known, so it is learned from the player walking: while it moves on the ground its heading is its
// facing, and the form and the offset that keep (yaw - angle) constant are the answer. Only two forms are distinct: the angle grows with
// atan2(x, z) (form 0) or shrinks with it (form 1); the other axis choices only differ by a constant, which the offset takes up.
constexpr float kPi = 3.14159265f;
constexpr uint32_t kYawOffsets[2] = {0xDA4, 0x10DC};
float wrapAngle(float a) {
    while (a > kPi) a -= 2.0f * kPi;
    while (a < -kPi) a += 2.0f * kPi;
    return a;
}
float yawForm(int form, float x, float z) { return form == 0 ? std::atan2(x, z) : std::atan2(-x, z); }
struct YawCal {
    double c[2][2] = {}, s[2][2] = {};
    int n = 0;
    int bins[8] = {};
    bool ready = false;
    int field = 0, form = 0;
    float offset = 0.0f;
} g_yawCal;
// One sample: the player's velocity (units/s) and its yaw fields. Called every frame outside a pull.
void sampleYaw(uint32_t pl, float vx, float vy, float vz) {
    if (g_yawCal.ready) return;
    const float hs = std::sqrt(vx * vx + vz * vz);
    if (hs < 300.0f || std::fabs(vy) > 150.0f) return;  // walking or running on the ground
    float y[2];
    for (int f = 0; f < 2; ++f) {
        y[f] = loadFloat(pl + kYawOffsets[f]);
        if (!std::isfinite(y[f]) || std::fabs(y[f]) > 7.0f) return;  // not an angle in radians
    }
    for (int f = 0; f < 2; ++f)
        for (int k = 0; k < 2; ++k) {
            const float d = wrapAngle(y[f] - yawForm(k, vx, vz));
            g_yawCal.c[f][k] += std::cos(d);
            g_yawCal.s[f][k] += std::sin(d);
        }
    ++g_yawCal.n;
    g_yawCal.bins[int((std::atan2(vx, vz) + kPi) / (2.0f * kPi) * 8.0f) & 7]++;
    if (g_yawCal.n < 40 || g_yawCal.n % 20 != 0) return;
    int covered = 0;
    for (int b : g_yawCal.bins) covered += b >= 4 ? 1 : 0;
    if (covered < 3) return;  // walked in too few directions to tell the two forms apart
    double best = -1.0, second = -1.0;
    int bf = 0, bk = 0;
    for (int f = 0; f < 2; ++f)
        for (int k = 0; k < 2; ++k) {
            const double r = std::sqrt(g_yawCal.c[f][k] * g_yawCal.c[f][k] + g_yawCal.s[f][k] * g_yawCal.s[f][k]) / g_yawCal.n;
            if (r > best) { second = best; best = r; bf = f; bk = k; }
            else if (r > second) second = r;
        }
    if (best >= 0.85 && best - second >= 0.08) {
        g_yawCal.ready = true;
        g_yawCal.field = bf;
        g_yawCal.form = bk;
        g_yawCal.offset = float(std::atan2(g_yawCal.s[bf][bk], g_yawCal.c[bf][bk]));
        logf("[face] yaw convention learned from walking: +0x%X = form %d of the heading + %.3f (%d samples, consistency %.2f, next best %.2f)",
             unsigned(kYawOffsets[bf]), bk, g_yawCal.offset, g_yawCal.n, best, second);
    }
}
// Turns the character toward (dx, dz) at 40 rad/s by writing the yaw (current and previous, so the game does not turn it back
// by interpolating). Waits for the convention to be learned (a few seconds of walking in different directions).
void faceDirection(float dx, float dz, float dt) {
    if (!config().hookFace) return;
    const uint32_t pl = player();
    if (!pl) return;
    const float n = std::sqrt(dx * dx + dz * dz);
    if (n < 0.1f) return;
    static int64_t lastNoteMs = -100000;
    if (!g_yawCal.ready) {
        const int64_t now = nowMs();
        if (now - lastNoteMs > 5000) {
            lastNoteMs = now;
            logf("[face] the yaw convention is not learned yet (%d walking samples): walk around in a few directions first", g_yawCal.n);
        }
        return;
    }
    static float lastWrite = 0.0f;
    static bool haveWrite = false, logged = false;
    static int changed = 0;
    const float cur = loadFloat(pl + kYawOffsets[g_yawCal.field]);
    if (!std::isfinite(cur)) return;
    if (haveWrite && changed < 3 && std::fabs(wrapAngle(cur - lastWrite)) > 0.25f) {  // somebody else turned it between two writes
        ++changed;
        logf("[face] the game changed the yaw after it was written: wrote %.3f, found %.3f", lastWrite, cur);
    }
    const float want = wrapAngle(yawForm(g_yawCal.form, dx / n, dz / n) + g_yawCal.offset);
    const float d = wrapAngle(want - cur);
    const float step = 40.0f * dt;
    const float next = wrapAngle(cur + (std::fabs(d) <= step ? d : (d > 0.0f ? step : -step)));
    if (!logged) {
        logged = true;
        logf("[face] turning the character: yaw %.3f -> %.3f (heading (%.2f, %.2f)), written to +0xDA4 and +0x10DC", cur, want, dx / n, dz / n);
    }
    storeFloat(pl + 0xDA4, next);
    storeFloat(pl + 0x10DC, next);
    lastWrite = next;
    haveWrite = true;
}

void endPull(const char* why = "done") {
    const uint32_t pl = player();
    if (g_pull.active && pl) {
        const float x = loadFloat(pl + 0x70), y = loadFloat(pl + 0x74), z = loadFloat(pl + 0x78);
        const float ex = g_pull.to[0] - x, ey = g_pull.to[1] - y, ez = g_pull.to[2] - z;
        logf("[hook-own] end (%s): player at (%.0f, %.0f, %.0f), %.0f from the end point, game drift (%.0f, %.0f, %.0f)/frame, largest residual %.0f",
             why, x, y, z, std::sqrt(ex * ex + ey * ey + ez * ez), g_pull.drift[0], g_pull.drift[1], g_pull.drift[2], g_pull.maxResidual);
    }
    if (g_api->playMotion && g_pull.active && pl && g_pull.fromAir && g_pull.prevMotion < 1000 && config().hookMotionThrow >= 0) {
        const uint32_t st = load32(pl + 0x1220);
        if (st == 11 || st == 12 || st == 15) g_api->playMotion(int(g_pull.prevMotion));  // back to the jump/fall animation
    }
    if (g_pull.gravityOff) store32(kGravityAddr, g_pull.gravityBits);
    g_pull.gravityOff = false;
    g_pull.active = false;
    g_pullActive.store(false);
}

void startOwn(const float* pt) {
    const uint32_t pl = player();
    if (!pl || g_pull.active) return;
    const float px = loadFloat(pl + 0x70), py = loadFloat(pl + 0x74), pz = loadFloat(pl + 0x78);
    float dx = pt[0] - px, dz = pt[2] - pz;
    const float h = std::sqrt(dx * dx + dz * dz);
    if (h < 40.0f) { logf("[hook-own] point too close"); return; }
    dx /= h; dz /= h;
    g_pull.from[0] = px; g_pull.from[1] = py; g_pull.from[2] = pz;
    const Config& c = config();
    {   // like the game's own zip, which stops about 175 units from the point (165-182 in the log) and hangs the character there
        const float lx = pt[0] - px, ly = pt[1] - py, lz = pt[2] - pz;
        const float ll = std::sqrt(lx * lx + ly * ly + lz * lz);
        if (c.hookStopDist > 0.0f && ll > 1.0f) {
            const float stop = std::min(c.hookStopDist, ll * 0.6f);
            g_pull.to[0] = pt[0] - lx / ll * stop; g_pull.to[1] = pt[1] - ly / ll * stop; g_pull.to[2] = pt[2] - lz / ll * stop;
        } else {
            g_pull.to[0] = pt[0] - dx * c.hookStandoff; g_pull.to[1] = pt[1] + c.hookRise; g_pull.to[2] = pt[2] - dz * c.hookStandoff;
        }
        // Thrown sideways along a wall, the end point would be inside it or against it: keep it in front of the wall (its normal comes
        // from the probe that found the point).
        float nrm[3];
        if (c.hookWallMargin > 0.0f && g_api->hookNormal && g_api->size >= offsetof(TzPluginApi, hookNormal) + sizeof(void*) && g_api->hookNormal(nrm)) {
            const float nh = std::sqrt(nrm[0] * nrm[0] + nrm[2] * nrm[2]);
            if (nh > 0.4f) {
                const float nx = nrm[0] / nh, nz = nrm[2] / nh;
                const float sd = (g_pull.to[0] - pt[0]) * nx + (g_pull.to[2] - pt[2]) * nz;  // how far in front of the wall the end point is
                if (sd < c.hookWallMargin) {
                    g_pull.to[0] += nx * (c.hookWallMargin - sd);
                    g_pull.to[2] += nz * (c.hookWallMargin - sd);
                    logf("[hook-own] end point moved %.0f units out of the wall (normal (%.2f, %.2f))", c.hookWallMargin - sd, nx, nz);
                }
            }
        }
    }
    g_pull.dir[0] = dx; g_pull.dir[1] = dz;
    const float dist = std::sqrt((g_pull.to[0] - px) * (g_pull.to[0] - px) + (g_pull.to[1] - py) * (g_pull.to[1] - py) +
                                 (g_pull.to[2] - pz) * (g_pull.to[2] - pz));
    // Constant cruise speed: the time follows the distance (the old clamp to 0.55 s made far points much faster).
    g_pull.cruise = std::max(200.0f, c.hookPullSpeed);
    g_pull.dur = std::clamp(dist / (g_pull.cruise * pullDistanceAt(1.0f)), 0.12f, 1.6f);
    g_pull.phase = PullWindup;
    g_pull.startMs = g_pull.lastMs = nowMs();
    g_pull.clock = 0.0;
    g_pull.phaseT0 = 0.0;
    g_pull.haveWritten = false;
    g_pull.blockedFrames = 0;
    g_pull.maxResidual = 0.0f;
    g_pull.driftFrames = 0;
    g_pull.driftSeen = false;
    for (int i = 0; i < 3; ++i) g_pull.drift[i] = 0.0f;
    g_pull.active = true;
    g_pullActive.store(true);
    g_pull.pullMotionPlayed = false;
    g_pull.startState = load32(pl + 0x1220);
    {   // once: which player.m motions the hook's logical ids are, for authoring (tools/make_hook_motion.py)
        static bool logged = false;
        if (!logged) {
            logged = true;
            const uint32_t set = load32(pl + 0xE1C) & 0xFFFF, table = load32(pl + 0x1240);
            for (uint32_t id = 280; id <= 285; ++id) {
                const uint32_t e = table ? load32(table + (id * 2 + set) * 4) : 0;
                logf("[motion-map] logical %u -> player.m motion %u (second %u), equipment set %u", id, e >> 16, e & 0xFFFF, set);
            }
        }
    }
    g_pull.prevMotion = load32(pl + 0xE34);
    const bool air = g_pull.startState == 11 || g_pull.startState == 12 || g_pull.startState == 13 || g_pull.startState == 15;
    g_pull.air = air && c.hookAirMomentum;
    if (g_pull.air) {   // in the air the pull starts from the speed the player already has
        float sp = 0.0f;
        for (int i = 0; i < 3; ++i) { g_pull.vel[i] = g_trackVel[i]; g_pull.cur[i] = g_pull.from[i]; sp += g_trackVel[i] * g_trackVel[i]; }
        sp = std::sqrt(sp);
        if (sp > 2500.0f) for (float& v : g_pull.vel) v *= 2500.0f / sp;
        g_pull.vel[1] *= 0.5f;  // a fall is not carried into the pull
        g_pull.v0 = std::sqrt(g_pull.vel[0] * g_pull.vel[0] + g_pull.vel[1] * g_pull.vel[1] + g_pull.vel[2] * g_pull.vel[2]);
    }
    g_pull.fromAir = air;  // from the ground the character stays on the ground while the throw plays (state 15 comes with the pull)
    g_pull.lastTravel[0] = dx; g_pull.lastTravel[1] = dz;
    g_pull.lastMotionReqMs = nowMs();
    if (g_api->playMotion && config().hookMotionThrow >= 0) g_api->playMotion(config().hookMotionThrow);
    g_pull.gravityBits = load32(kGravityAddr);
    store32(kGravityAddr, 0);
    g_pull.gravityOff = true;
    // Timing from the game's own animations: the pull starts when the throw is nearly done, and the arrival is held until the
    // pull animation has played out. Without the lengths (or with the config set) the fixed values are used.
    const float throwLen = animSeconds(c.hookMotionThrow), pullLen = animSeconds(c.hookMotionPull);
    if (g_pull.air) g_pull.dur = std::clamp(dist / (g_pull.cruise * 0.9f), 0.15f, 1.6f);  // an estimate: the path is a curve
    g_pull.throwSec = (g_pull.air ? c.hookAirThrowSec : c.hookThrowSec) >= 0.0f
                          ? (g_pull.air ? c.hookAirThrowSec : c.hookThrowSec)
                          : throwLen > 0.0f ? (g_pull.air ? std::clamp(throwLen * 0.35f, 0.10f, 0.25f) : std::clamp(throwLen * 0.75f, 0.18f, 0.60f))
                                            : (g_pull.air ? 0.12f : 0.30f);
    if (!g_pull.air && c.hookThrowSec < 0.0f) {  // the hook flies out first: the pull starts when it is there
        const float rope = std::clamp(dist / c.hookRopeSpeed, 0.10f, 0.45f);
        g_pull.throwSec = std::max(g_pull.throwSec, rope + 0.06f);
    }
    g_pull.arriveSec = c.hookArriveSec >= 0.0f ? c.hookArriveSec
                       : pullLen > 0.0f        ? std::clamp(pullLen - g_pull.dur, 0.15f, 0.50f)
                                               : 0.22f;
    logf("[hook-own] %s pull from (%.0f, %.0f, %.0f) to (%.0f, %.0f, %.0f) in about %.2f s (%.0f units, cruise %.0f/s%s, start speed %.0f); animations: throw %.2f s, pull %.2f s -> throw phase %.2f s, hold %.2f s",
         air ? "air" : "ground", px, py, pz, g_pull.to[0], g_pull.to[1], g_pull.to[2], g_pull.dur, dist, g_pull.cruise,
         g_pull.air ? ", momentum" : "", g_pull.air ? g_pull.v0 : 0.0f, throwLen, pullLen, g_pull.throwSec, g_pull.arriveSec);
}

void startHop(float dx, float dz, float forward, float up, const char* what);
constexpr uint32_t kZipSpeedAddr = 0x820242D4;  // the game's own zip speed (units per ms)

void endNative(const char* why) {
    const uint32_t pl = player();
    if (pl) logf("[hook-native] end (%s) after %.2f s: state %u, player at (%.0f, %.0f, %.0f)", why, g_pull.nativeT, load32(pl + 0x1220),
                 loadFloat(pl + 0x70), loadFloat(pl + 0x74), loadFloat(pl + 0x78));
    if (g_pull.zipSpeedBits) store32(kZipSpeedAddr, g_pull.zipSpeedBits);
    g_pull.zipSpeedBits = 0;
    g_pull.native = false;
    g_pull.active = false;
    g_pullActive.store(false);
}

void startPull() {
    const uint32_t pl = player();
    if (!pl || g_pull.active) return;
    float pt[3];
    if (!g_api->hookPoint || !g_api->hookPoint(pt)) { logf("[hook-own] no hook point in view (look up at a wall or ledge)"); return; }
    const Config& c = config();
    const float dx0 = pt[0] - loadFloat(pl + 0x70), dz0 = pt[2] - loadFloat(pl + 0x78);
    const uint32_t s0 = load32(pl + 0x1220);
    const bool inAir = s0 == 11 || s0 == 12 || s0 == 13 || s0 == 15;
    // In the air the game refuses its own throw state (the log: state 15 within 0.03 s, every time). The zip state (35) is tried straight
    // away instead, and if the game does not keep it (see nativeFrame) the plugin's own pull takes over.
    if (!c.hookNative || (inAir && !c.hookAirNative) || !g_api->setState || std::sqrt(dx0 * dx0 + dz0 * dz0) < 40.0f) { startOwn(pt); return; }
    // The game's own hook: the point goes where its verdict stores it (+0x1140 and +0x1450), then the throw state (34); the
    // game's handlers play the animations, zip with its own collision and face the character.
    for (int i = 0; i < 3; ++i) { storeFloat(pl + 0x1140 + 4 * i, pt[i]); storeFloat(pl + 0x1450 + 4 * i, pt[i]); }
    g_pull.zipSpeedBits = load32(kZipSpeedAddr);
    storeFloat(kZipSpeedAddr, c.hookNativeSpeed / 1000.0f);
    for (int i = 0; i < 3; ++i) g_pull.nativePt[i] = pt[i];
    g_pull.native = true;
    g_pull.nativeSeen = false;
    g_pull.nativeT = 0.0;
    g_pull.nativeLastState = 0xFFFFFFFF;
    g_pull.nativeSkipped = false;
    g_pull.forced = false;
    g_pull.forceFailed = false;
    {
        const float dxp = pt[0] - loadFloat(pl + 0x70), dyp = pt[1] - loadFloat(pl + 0x74), dzp = pt[2] - loadFloat(pl + 0x78);
        const float d = std::sqrt(dxp * dxp + dyp * dyp + dzp * dzp);
        g_pull.nativeWait = c.hookNativeWait >= 0.0f ? c.hookNativeWait : std::clamp(d / c.hookRopeSpeed + 0.12f, 0.25f, 0.6f);
    }
    g_pull.lastMs = g_pull.startMs = nowMs();
    g_pull.fromAir = inAir;
    g_pull.nativeAir = inAir;
    g_pull.airAccepted = false;
    for (int i = 0; i < 3; ++i) g_pull.nativeStart[i] = loadFloat(pl + 0x70 + 4 * i);
    g_pull.active = true;
    g_pullActive.store(true);
    g_api->setState(inAir ? 35 : 34);
    logf("[hook-native] point (%.0f, %.0f, %.0f), state %u -> %d, zip speed %.0f/s%s", pt[0], pt[1], pt[2], load32(pl + 0x1220), inAir ? 35 : 34,
         c.hookNativeSpeed, inAir ? " (from the air: the zip state straight away)" : "");
}

void nativeFrame(uint32_t pl, double dt) {
    g_pull.nativeT += dt;
    const uint32_t st = load32(pl + 0x1220);
    if (st != g_pull.nativeLastState) {
        g_pull.nativeLastState = st;
        logf("[hook-native] state %u at %.2f s, player at (%.0f, %.0f, %.0f)", st, g_pull.nativeT, loadFloat(pl + 0x70), loadFloat(pl + 0x74), loadFloat(pl + 0x78));
    }
    if (st == 34 || st == 35) g_pull.nativeSeen = true;
    if (g_pull.nativeAir) {   // from the air: has the game kept the zip and moved the player? if not, the plugin's own pull
        const float mx = loadFloat(pl + 0x70) - g_pull.nativeStart[0], my = loadFloat(pl + 0x74) - g_pull.nativeStart[1], mz = loadFloat(pl + 0x78) - g_pull.nativeStart[2];
        const float moved = std::sqrt(mx * mx + my * my + mz * mz);
        if (((st == 35 && moved > 100.0f) || st == 32) && !g_pull.airAccepted) {
            g_pull.airAccepted = true;
            logf("[hook-native] the game's zip works from the air: moved %.0f units in %.2f s", moved, g_pull.nativeT);
        }
        if (!g_pull.airAccepted && ((g_pull.nativeT > 0.10 && st != 35) || g_pull.nativeT > 0.60)) {
            float pt[3] = {g_pull.nativePt[0], g_pull.nativePt[1], g_pull.nativePt[2]};
            logf("[hook-native] the game did not keep the zip in the air (state %u after %.2f s, moved %.0f): the plugin's own pull", st, g_pull.nativeT, moved);
            if (st == 35 && g_api->setState) g_api->setState(15);
            endNative("air refused");
            startOwn(pt);
            return;
        }
    }
    {   // physics study: what the game's own zip writes each frame (displacement +0xD60/+0xD64/+0xD68, position +0x70 and +0xD80)
        static int logged = 0;
        if (st == 35 && logged < 40) {
            ++logged;
            logf("[phys] zip frame %d: pos (%.1f, %.1f, %.1f) mirror (%.1f, %.1f, %.1f) displacement (%.2f, %.2f, %.2f) yaw %.3f/%.3f",
                 logged, loadFloat(pl + 0x70), loadFloat(pl + 0x74), loadFloat(pl + 0x78), loadFloat(pl + 0xD80), loadFloat(pl + 0xD84),
                 loadFloat(pl + 0xD88), loadFloat(pl + 0xD60), loadFloat(pl + 0xD64), loadFloat(pl + 0xD68), loadFloat(pl + 0xDA0), loadFloat(pl + 0xDA4));
        }
    }
    {   // discovery: the skip below writes +0x10E8 but the zip still starts at about 2 s, so something else counts the throw state's time. The v36 look
        // at 0x1080..0x117F (floats) found nothing, so now 0x1000..0x13FF is compared 0.24 s apart, as floats and as integers; the fields that grew by
        // about the elapsed time (in ms or in s) are listed, and so are the ones that count down.
        static uint32_t snapA[256];
        static bool haveA = false, reported = false;
        static double tA = 0.0;
        static int reports = 0;
        if (st != 34) { haveA = false; reported = false; }
        else if (reports < 3) {
            if (!haveA) {
                for (int i = 0; i < 256; ++i) snapA[i] = load32(pl + 0x1000 + 4 * i);
                tA = g_pull.nativeT;
                haveA = true;
            } else if (!reported && g_pull.nativeT - tA >= 0.24) {
                reported = true;
                ++reports;
                const double el = g_pull.nativeT - tA;
                char list[640];
                int len = 0;
                list[0] = 0;
                for (int i = 0; i < 256 && len < 560; ++i) {
                    const uint32_t at = 0x1000 + 4 * i;
                    if (at == 0x10E8) continue;
                    const uint32_t ub = load32(pl + at);
                    float fa, fb;
                    std::memcpy(&fa, &snapA[i], 4);
                    std::memcpy(&fb, &ub, 4);
                    const double di = double(int64_t(ub) - int64_t(snapA[i]));
                    const bool intGrew = std::fabs(di) > el * 600.0 && std::fabs(di) < el * 1500.0 && ub < 100000000u && snapA[i] < 100000000u;
                    const bool floatGrew = std::isfinite(fa) && std::isfinite(fb) && std::fabs(fb) < 1.0e7f && std::fabs(fa) < 1.0e7f &&
                                           ((std::fabs(double(fb) - fa) > el * 600.0 && std::fabs(double(fb) - fa) < el * 1500.0) ||
                                            (std::fabs(double(fb) - fa) > el * 0.6 && std::fabs(double(fb) - fa) < el * 1.5));
                    if (intGrew) len += std::snprintf(list + len, sizeof(list) - size_t(len), " +0x%X int %u->%u", unsigned(at), snapA[i], ub);
                    else if (floatGrew) len += std::snprintf(list + len, sizeof(list) - size_t(len), " +0x%X float %.2f->%.2f", unsigned(at), fa, fb);
                }
                logf("[hook-native] throw state discovery 2 after %.2f s: +0x10E8 = %.1f, step counter +0x1224 = %u; fields that moved by about the elapsed time:%s",
                     el, loadFloat(pl + 0x10E8), load32(pl + 0x1224), len ? list : " none");
            }
        }
    }
    // The game's throw state waits until a timer (float at +0x10E8, ms, zeroed by an earlier step of the state) passes 2000 before
    // the zip starts. Once the hook has had the time it needs, the timer is set past that.
    if (st == 34 && g_pull.nativeT >= g_pull.nativeWait && !(config().hookNativeWait > 1.99f)) {
        // v59: the timer skip never worked (state 35 came at 1.9-2.9 s in every log, later the later the skip). The zip state is requested instead,
        // as it is from the air (where it works); if the game stays in the throw state 0.3 s after that, the timer skip below is used again.
        if (config().hookNativeForce && g_api->setState && !g_pull.forceFailed) {
            if (!g_pull.forced) {
                g_pull.forced = true;
                g_pull.forcedAt = g_pull.nativeT;
                g_api->setState(35);
                logf("[hook-native] throw wait cut: state 35 requested after %.2f s (the game's own wait is about 2 s)", g_pull.nativeT);
            } else if (g_pull.nativeT - g_pull.forcedAt > 0.30) {
                g_pull.forceFailed = true;
                logf("[hook-native] the game stayed in the throw state 0.30 s after state 35 was requested: the timer skip again");
            }
        }
        if (!config().hookNativeForce || g_pull.forceFailed) {
            storeFloat(pl + 0x10E8, 2100.0f);
            if (!g_pull.nativeSkipped) { g_pull.nativeSkipped = true; logf("[hook-native] throw timer skipped ahead after %.2f s (the game's own wait is 2 s)", g_pull.nativeT); }
        }
    }
    if (!g_pull.nativeSeen) {
        if (g_pull.nativeT > 0.45) {   // the game did not take it: the plugin's own pull
            float pt[3] = {g_pull.nativePt[0], g_pull.nativePt[1], g_pull.nativePt[2]};
            logf("[hook-native] the game did not start the hook in 0.45 s: falling back to the plugin's own pull");
            endNative("not started");
            startOwn(pt);
        }
        return;
    }
    if (st != 34 && st != 35) {
        const bool held = g_hookBtnHeld.load() && config().hookFling;
        endNative("done");
        if (held) {   // the button still held when the zip ends: fling off like with the own pull
            const uint32_t p2 = player();
            if (p2) {
                float lx = g_stickX, ly = g_stickY;
                if (std::sqrt(lx * lx + ly * ly) < 0.3f) { lx = 0.0f; ly = 1.0f; }
                const float fx = g_camForward[0], fz = g_camForward[1], sgn = g_mapScore >= 0.0 ? 1.0f : -1.0f;
                float dx = ly * fx + lx * sgn * fz, dz = ly * fz + lx * -sgn * fx;
                const float n = std::sqrt(dx * dx + dz * dz);
                if (n > 0.01f) { dx /= n; dz /= n; } else { dx = fx; dz = fz; }
                g_pull.active = true; g_pullActive.store(true);
                g_pull.gravityBits = load32(kGravityAddr);
                g_pull.lastMs = nowMs(); g_pull.clock = 0.0; g_pull.phaseT0 = 0.0; g_pull.startMs = nowMs();
                g_pull.haveWritten = false; g_pull.blockedFrames = 0; g_pull.gravityOff = false; g_pull.fromAir = false;
                store32(kGravityAddr, 0); g_pull.gravityOff = true;
                startHop(dx, dz, config().hookFlingForward, config().hookFlingUp, "fling");
            }
        }
        return;
    }
    if (g_pull.nativeT > 5.0) endNative("timeout");
}

// Left-stick direction (camera relative) that makes the character face the ground-plane direction (dx, dz).
void faceStick(float dx, float dz, TzPad* pad) {
    const float fx = g_camForward[0], fz = g_camForward[1];
    const float sgn = g_mapScore >= 0.0 ? 1.0f : -1.0f;
    const float sy = dx * fx + dz * fz;
    const float sx = dx * sgn * fz + dz * -sgn * fx;
    pad->leftX = int16_t(std::clamp(sx, -1.0f, 1.0f) * 32000.0f);
    pad->leftY = int16_t(std::clamp(sy, -1.0f, 1.0f) * 32000.0f);
}

// The game's gravity in units/s^2 (the float at kGravityAddr is per ms^2: 0.00064 = 640 u/s^2, which with the jump table's
// speeds 367-410 gives the jump heights it lists).
float g_gravityUnits = 640.0f;
float loadFloatBits(uint32_t bits) { float f; std::memcpy(&f, &bits, 4); return f; }
void startHop(float dx, float dz, float forward, float up, const char* what) {
    const uint32_t pl = player();
    if (!pl) return;
    const float gv = std::fabs(loadFloatBits(g_pull.gravityBits)) * 1.0e6f;
    g_gravityUnits = gv > 100.0f && gv < 5000.0f ? gv : 640.0f;
    for (int i = 0; i < 3; ++i) g_pull.cur[i] = loadFloat(pl + 0x70 + 4 * i);
    g_pull.coastVel[0] = dx * forward; g_pull.coastVel[1] = up; g_pull.coastVel[2] = dz * forward;
    g_pull.coastTime = up / g_gravityUnits + 0.05f;  // handed over just after the top of the hop
    g_pull.dir[0] = dx; g_pull.dir[1] = dz;
    g_pull.phase = PullLaunch;
    g_pull.phaseT0 = g_pull.clock;
    logf("[hook-own] %s hop: forward %.0f, up %.0f, gravity %.0f u/s^2, %.2f s", what, forward, up, g_gravityUnits, g_pull.coastTime);
}

void pullFrame() {
    if (!g_pull.active) return;
    const uint32_t pl = player();
    const int64_t now = nowMs();
    const Config& c = config();
    const double dt = std::min(kMaxFrameSec, std::max(0.0, (now - g_pull.lastMs) / 1000.0));
    g_pull.clock += dt;
    g_pull.lastMs = now;
    const double t = g_pull.clock - g_pull.phaseT0;
    const uint32_t st = pl ? load32(pl + 0x1220) : 0;
    if (g_pull.native) {
        if (!pl || st == 36 || !(loadFloat(pl + 0x118C) > 0.0f)) { endNative("state"); return; }
        nativeFrame(pl, dt);
        return;
    }
    if (!pl || st == 36 || !(loadFloat(pl + 0x118C) > 0.0f)) { endPull("state"); return; }
    if (t > 2.0 || now - g_pull.startMs > 4000) { endPull("timeout"); return; }

    // What the game did to the position since our last write. Holding still or coasting, that is its own drift (the log
    // showed 25-45 units per frame, mostly downward). While flying, only what is more than that drift counts as a wall
    // pushing back, and it takes several frames in a row (a single big jump is the game snapping to a ledge).
    const bool moving = g_pull.phase == PullFly || g_pull.phase == PullLaunch;
    if (g_pull.haveWritten) {
        float d[3];
        for (int i = 0; i < 3; ++i) d[i] = loadFloat(pl + 0x70 + 4 * i) - g_pull.written[i];
        if (!moving) {
            if (++g_pull.driftFrames > 2) {
                for (int i = 0; i < 3; ++i) g_pull.drift[i] = g_pull.driftSeen ? g_pull.drift[i] * 0.7f + d[i] * 0.3f : d[i];
                g_pull.driftSeen = true;
            }
        } else {
            float r = 0.0f, dm = 0.0f;
            for (int i = 0; i < 3; ++i) { r += (d[i] - g_pull.drift[i]) * (d[i] - g_pull.drift[i]); dm += g_pull.drift[i] * g_pull.drift[i]; }
            r = std::sqrt(r);
            g_pull.maxResidual = std::max(g_pull.maxResidual, r);
            g_pull.blockedFrames = r > kBlockPush + 2.0f * std::sqrt(dm) ? g_pull.blockedFrames + 1 : 0;
            if (c.hookBlockCheck && g_pull.blockedFrames >= kBlockFrames) {
                // Back out of the wall (the game's own collision has not resolved it) and hand the player back to the game.
                const float bx = g_pull.lastTravel[0], bz = g_pull.lastTravel[1];
                const float back[3] = {g_pull.written[0] - bx * 35.0f, g_pull.written[1] + 8.0f, g_pull.written[2] - bz * 35.0f};
                storeFloat(pl + 0x70, back[0]); storeFloat(pl + 0x74, back[1]); storeFloat(pl + 0x78, back[2]);
                storeFloat(pl + 0xD80, back[0]); storeFloat(pl + 0xD84, back[1]); storeFloat(pl + 0xD88, back[2]);
                if (g_api->setState) g_api->setState(15);
                endPull("blocked");
                return;
            }
        }
    }

    float pos[3];
    bool mirror = true;
    const float dtf = float(dt);
    if (g_pull.phase == PullWindup) {  // the throw animation plays
        holdMotion(c.hookMotionThrow);
        faceDirection(g_pull.dir[0], g_pull.dir[1], dtf);
        if (g_pull.air) {              // ... while the player keeps flying with the speed it had
            const float damp = std::exp(-2.0f * dtf);
            for (int i = 0; i < 3; ++i) { g_pull.cur[i] += g_pull.vel[i] * dtf; g_pull.vel[i] *= damp; pos[i] = g_pull.cur[i]; }
        } else {
            for (int i = 0; i < 3; ++i) pos[i] = g_pull.from[i];
        }
        if (t >= g_pull.throwSec) {
            g_pull.phase = PullFly;
            g_pull.phaseT0 = g_pull.clock;
            if (!g_pull.fromAir && g_api->setState) g_api->setState(15);  // the ground lets go as the pull starts
            const int pm = g_pull.fromAir ? c.hookMotionPullAir : c.hookMotionPull;
            if (!g_pull.pullMotionPlayed && g_api->playMotion && pm >= 0) {  // the game's own move-through-the-air animation
                g_pull.pullMotionPlayed = true;
                g_pull.lastMotionReqMs = nowMs();
                g_api->playMotion(pm);
            }
        }
    } else if (g_pull.phase == PullFly && g_pull.air) {
        holdMotion(g_pull.fromAir ? c.hookMotionPullAir : c.hookMotionPull);
        // Steering: the velocity follows the direction to the point, so the path is a curve out of the speed the player had.
        const float to[3] = {g_pull.to[0] - g_pull.cur[0], g_pull.to[1] - g_pull.cur[1], g_pull.to[2] - g_pull.cur[2]};
        const float dist = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
        const float ramp = std::min(1.0f, float(t) / 0.20f);
        float wanted = g_pull.v0 + (g_pull.cruise - g_pull.v0) * (ramp * ramp * (3.0f - 2.0f * ramp));  // from the speed it had
        const float slowRadius = 260.0f;
        if (dist < slowRadius) wanted *= std::max(0.45f, dist / slowRadius);                              // slows near the point
        const float inv = dist > 1.0f ? 1.0f / dist : 0.0f;
        const float follow = 1.0f - std::exp(-c.hookAirTurn * dtf);
        for (int i = 0; i < 3; ++i) g_pull.vel[i] += (to[i] * inv * wanted - g_pull.vel[i]) * follow;
        float sp = std::sqrt(g_pull.vel[0] * g_pull.vel[0] + g_pull.vel[1] * g_pull.vel[1] + g_pull.vel[2] * g_pull.vel[2]);
        if (sp > g_pull.cruise * 1.1f) { for (float& v : g_pull.vel) v *= g_pull.cruise * 1.1f / sp; sp = g_pull.cruise * 1.1f; }
        for (int i = 0; i < 3; ++i) g_pull.cur[i] += g_pull.vel[i] * dtf;
        const float hs = std::sqrt(g_pull.vel[0] * g_pull.vel[0] + g_pull.vel[2] * g_pull.vel[2]);
        if (hs > 100.0f) { g_pull.dir[0] = g_pull.vel[0] / hs; g_pull.dir[1] = g_pull.vel[2] / hs; }  // face where it is going
        const float along = g_pull.vel[0] * to[0] + g_pull.vel[1] * to[1] + g_pull.vel[2] * to[2];
        if (dist <= std::max(30.0f, sp * dtf * 1.5f) || (t > 0.15 && along <= 0.0f)) {  // arrived, or flew past
            for (int i = 0; i < 3; ++i) { g_pull.cur[i] = g_pull.to[i]; g_pull.from[i] = g_pull.to[i]; }
            g_pull.phase = PullHang;
            g_pull.phaseT0 = g_pull.clock;
        }
        for (int i = 0; i < 3; ++i) pos[i] = g_pull.cur[i];
        if (c.hookKeepMirror) mirror = false;
    } else if (g_pull.phase == PullFly) {
        holdMotion(g_pull.fromAir ? c.hookMotionPullAir : c.hookMotionPull);
        const float u = std::min(1.0f, float(t / g_pull.dur));
        const float k = pullDistanceAt(u) / pullDistanceAt(1.0f);
        for (int i = 0; i < 3; ++i) pos[i] = g_pull.from[i] + (g_pull.to[i] - g_pull.from[i]) * k;
        if (c.hookKeepMirror) mirror = false;
        if (u >= 1.0f) {
            g_pull.phase = PullHang;
            g_pull.phaseT0 = g_pull.clock;
            for (int i = 0; i < 3; ++i) g_pull.from[i] = g_pull.to[i];
        }
    } else if (g_pull.phase == PullHang) {
        holdMotion(g_pull.fromAir ? c.hookMotionPullAir : c.hookMotionPull);
        for (int i = 0; i < 3; ++i) pos[i] = g_pull.to[i];
        // The button still held: fling off to the side the stick (or the camera) points to.
        if (c.hookFling && g_hookBtnHeld.load() && t >= 0.06) {
            float lx = g_stickX, ly = g_stickY;
            if (std::sqrt(lx * lx + ly * ly) < 0.3f) { lx = 0.0f; ly = 1.0f; }
            const float fx = g_camForward[0], fz = g_camForward[1];
            const float sgn = g_mapScore >= 0.0 ? 1.0f : -1.0f;
            float dx = ly * fx + lx * sgn * fz, dz = ly * fz + lx * -sgn * fx;  // the stick turned into a world direction
            const float n = std::sqrt(dx * dx + dz * dz);
            if (n > 0.01f) { dx /= n; dz /= n; } else { dx = fx; dz = fz; }
            g_pull.dir[0] = dx; g_pull.dir[1] = dz;
            startHop(dx, dz, c.hookFlingForward, c.hookFlingUp, "fling");
        } else if (t >= g_pull.arriveSec) {
            if ((g_pull.fromAir ? c.hookCoastAir : c.hookCoast) && (c.hookCoastForward > 0.0f || c.hookCoastUp > 0.0f)) startHop(g_pull.lastTravel[0], g_pull.lastTravel[1], c.hookCoastForward, c.hookCoastUp, "arrival");
            else { endPull("arrived"); return; }
        }
        faceDirection(g_pull.dir[0], g_pull.dir[1], dtf);
    } else {  // PullLaunch: a ballistic hop under the game's own gravity (the jump's physics), handed over near its top
        const float g = g_gravityUnits;
        g_pull.coastVel[1] -= g * dtf;
        for (int i = 0; i < 3; ++i) g_pull.cur[i] += g_pull.coastVel[i] * dtf;
        for (int i = 0; i < 3; ++i) pos[i] = g_pull.cur[i];
        faceDirection(g_pull.dir[0], g_pull.dir[1], dtf);
        if (t >= g_pull.coastTime) { endPull("hop done"); return; }
    }
    if (g_pull.phase == PullFly || g_pull.phase == PullHang) {
        const float hs = std::sqrt(g_pull.dir[0] * g_pull.dir[0] + g_pull.dir[1] * g_pull.dir[1]);
        if (hs > 0.01f && g_pull.phase == PullFly) faceDirection(g_pull.dir[0] / hs, g_pull.dir[1] / hs, dtf);
        if (g_pull.phase == PullFly) { g_pull.lastTravel[0] = g_pull.dir[0]; g_pull.lastTravel[1] = g_pull.dir[1]; }
    }
    storeFloat(pl + 0x70, pos[0]); storeFloat(pl + 0x74, pos[1]); storeFloat(pl + 0x78, pos[2]);
    if (mirror) { storeFloat(pl + 0xD80, pos[0]); storeFloat(pl + 0xD84, pos[1]); storeFloat(pl + 0xD88, pos[2]); }
    for (int i = 0; i < 3; ++i) g_pull.written[i] = pos[i];
    g_pull.haveWritten = true;
}

// The one-button hook: R3 (aim view) -> wait for a valid point -> LB -> R3 (leave). Timeline in ms from the press.
void hookMacro(TzPad* pad, const Config& c) {
    static int phase = 0;  // 0 idle, 1 aiming, 2 firing, 3 waiting for the throw, 4 leaving
    static int64_t t0 = 0, tPhase = 0;
    static bool prev = false;
    const uint16_t bit = hookButtonBit(c.hookButton);
    if (!bit) { g_hookPhase = 0; return; }
    const int64_t now = nowMs();
    // Network game (v67): the game's own aim and throw do the hook, so the macro waits for the game's aim flag (+0x112C = 1, set within ~100 ms of R3 in
    // the logs) instead of a fixed delay, holds LB until the throw starts, and the air tweaks below are on (the game refuses the aim in the air).
    const bool net = netSafeNow();
    bool down;
    if (c.hookButton == "lb2") {
        // Double tap on LB. The first press is withheld from the game (the hook item would fire by itself with the
        // game's own aim and the macro then fought it): released within the window with no second press it is
        // replayed as a short tap, held longer it passes through, a second press starts the hook. In first person
        // (shurikens...) LB passes at once.
        enum { Idle, Held1, Gap, Pass, Replay, Hooked };
        static int st = Idle;
        static int64_t tMark = 0;
        const bool lb = (pad->buttons & 0x0100) != 0;
        g_hookBtnHeld.store(lb);
        down = false;
        if (g_firstPerson || phase != 0) { if (st != Hooked) st = Idle; }
        switch (st) {
        case Idle:
            if (lb && !g_firstPerson && phase == 0) { st = Held1; tMark = now; pad->buttons &= ~uint16_t(0x0100); }
            else if (lb && g_firstPerson) {
                static int64_t notedAt = 0;
                if (now - notedAt > 3000) { notedAt = now; logf("[hook] LB double tap ignored: the camera counts as first person (eye %.0f from the player)", g_headDist); }
            }
            break;
        case Held1:
            if (lb) {
                if (now - tMark > 220) st = Pass;  // a hold: the game gets it (the press is late by 220 ms)
                else pad->buttons &= ~uint16_t(0x0100);
            } else { st = Gap; tMark = now; }
            break;
        case Gap:
            if (lb) { st = Hooked; down = true; pad->buttons &= ~uint16_t(0x0100); }
            else if (now - tMark >= 250) { st = Replay; tMark = now; }
            break;
        case Pass:
            if (!lb) st = Idle;
            break;
        case Replay:  // the withheld single tap, as a 90 ms press
            if (now - tMark < 90) pad->buttons |= 0x0100; else st = Idle;
            break;
        case Hooked:
            pad->buttons &= ~uint16_t(0x0100);
            if (!lb) st = Idle;
            break;
        }
        prev = false;  // every double tap is a fresh press
    } else {
        down = (pad->buttons & bit) != 0;
        if (down) pad->buttons &= ~bit;
    }
    if (down && phase == 0 && player() && c.hookOwnAir && !netSafeNow()) { startPull(); down = false; }  // the plugin's own pull, ground and air
    if (down && !prev && phase == 0 && player()) {
        const uint32_t st = playerState();
        g_hookHideView = true;  // third-person view on the ground and in the air
        if (st == 11 || st == 12 || st == 15) logf("hook started in the air (state %u)", st);
        phase = 1;
        t0 = tPhase = now;
    }
    prev = down;
    if (phase >= 1 && phase <= 3 && (c.hookInAir || net)) {
        // In the air the game does not register the state as one that can aim. The state that may aim is kept in
        // player+0x12C4 (the game fills it from its action states); it is set here to the current state.
        const uint32_t pl = player();
        if (pl) {
            store32(pl + 0x12c4, load32(pl + 0x1220));
            // The game's aim code treats the airborne action kind (+0x1128 = 5) as "no aiming": it clears the aim gate
            // (+0x12CC) every frame, and the command mapper then ignores LB. While the hook runs in the air the kind
            // is set to the grounded one (0) and the gate to 1, as seen on the ground (log: kind 0, gate 1).
            const uint32_t air = load32(pl + 0x1220);
            if (air == 11 || air == 12 || air == 15) store32(pl + 0x12cc, 1);  // (the kind is set by the runtime override of 0x823404C8)
            static int64_t lastLog = 0;
            if (now - lastLog > 150) {
                lastLog = now;
                logf("[hook-air] phase %d state %u aimflag %u aimkind %u gate %u", phase, load32(pl + 0x1220),
                     load32(pl + 0x112c), load32(pl + 0x1128), load32(pl + 0x12cc));
            }
        }
    }
    switch (phase) {
    case 1:  // aim view: R3 for 90 ms, then wait for a valid point
        if (now - t0 < 90) pad->buttons |= 0x0080;
        else if (now - t0 >= 200 && hookPointValid() && (!net || (player() && load32(player() + 0x112c) == 1))) {
            const uint32_t pl = player();
            logf("[hook] fire at point (%.0f, %.0f, %.0f) w %.1f, player (%.0f, %.0f, %.0f) state %u", loadFloat(pl + 4416),
                 loadFloat(pl + 4420), loadFloat(pl + 4424), loadFloat(pl + 4428), loadFloat(pl + 0x70), loadFloat(pl + 0x74),
                 loadFloat(pl + 0x78), load32(pl + 0x1220));
            phase = 2; tPhase = now;
        }
        else if (now - t0 > (net ? 1500 : 900)) {
            if (net && player() && load32(player() + 0x112c) != 1) { logf("[hook] net: the game's aim never started (aim flag %u, state %u)", load32(player() + 0x112c), load32(player() + 0x1220)); phase = 0; }
            else { phase = 4; tPhase = now; }
        }
        break;
    case 2:  // fire: LB for 110 ms
        pad->buttons |= 0x0100;
        {
            const uint32_t st2 = playerState();
            if (now - tPhase >= (net ? 900 : 110) || (net && (st2 == 34 || st2 == 35))) {
                if (net && st2 != 34 && st2 != 35) logf("[hook] net: LB held %lld ms and the throw did not start (state %u)", (long long)(now - tPhase), st2);
                phase = 3; tPhase = now;
            }
        }
        break;
    case 3: {  // the throw starts (state 34/35) or 600 ms pass, then leave the aim view
        const uint32_t state = playerState();
        if (state == 34 || state == 35 || now - tPhase > 600) { phase = 4; tPhase = now; }
        break;
    }
    case 4:  // leave: R3 for 90 ms
        pad->buttons |= 0x0080;
        if (now - tPhase >= 90) phase = 0;
        break;
    }
    g_hookPhase = phase;
}

uint16_t rollButtonBit(const std::string& name) {
    if (name == "y") return 0x8000;
    if (name == "back") return 0x0020;
    if (name == "ls") return 0x0040;
    if (name == "rs") return 0x0080;
    return 0;
}

// Input simplifications on the XInput bits the game reads: LB 0x100, RB 0x200, A 0x1000, X 0x4000.
// Posture bars: 0..1 fill (how much of the guard gauge is gone). Returns bit 1 for the player, bit 2 for the enemy.
int postureHud(float* player, float* enemy) {
    const Config& c = config();
    int flags = 0;
    if (!c.enabled || !c.postureBar || !c.postureSystem) return 0;
    const uint32_t p = ::player();
    if (p && loadFloat(p + 0x118C) > 0.0f) {
        const float fill = 1.0f - std::clamp(loadFloat(p + kGauge) / float(kGaugeMax), 0.0f, 1.0f);
        if (fill > 0.02f) { *player = fill; flags |= 1; }
    }
    const uint32_t e = g_lastEnemy.load();
    if (e && nowMs() - g_lastEnemyAt.load() < 6000 && loadFloat(e + 0x118C) > 0.0f) {
        std::lock_guard lock(g_postureMutex);
        *enemy = std::clamp(g_enemyPosture[e].value / 100.0f, 0.0f, 1.0f);
        flags |= 2;
    }
    return flags;
}
// Enemies with a recently changed posture: the head position (feet + 190 up), fill and base life.
int postureEnemies(TzPostureEnemy* out, int max) {
    const Config& c = config();
    if (!c.enabled || !c.postureBar || !c.postureSystem) return 0;
    int n = 0;
    const int64_t t = nowMs();
    std::lock_guard lock(g_postureMutex);
    for (const auto& [e, post] : g_enemyPosture) {
        if (n >= max) break;
        if (t - post.changedAt > 6000 || post.value <= 0.5f || !(loadFloat(e + 0x118C) > 0.0f)) continue;
        out[n++] = TzPostureEnemy{loadFloat(e + 0x70), loadFloat(e + 0x74) + 190.0f, loadFloat(e + 0x78),
                                  std::clamp(post.value / 100.0f, 0.0f, 1.0f), loadFloat(e + 0x1188)};
    }
    return n;
}
int lockDot(float* xyz) {
    const Config& c = config();
    if (!c.enabled || !c.lockDot || !g_lockHeld.load()) return 0;
    const uint32_t pl = ::player();
    if (!pl) return 0;
    uint32_t t = g_lockOffset ? load32(pl + g_lockOffset) : 0;
    if (!t || !(loadFloat(t + 0x118C) > 0.0f)) t = g_ownTarget;
    if (!t || !(loadFloat(t + 0x118C) > 0.0f)) return 0;
    const float dx = loadFloat(t + 0x70) - loadFloat(pl + 0x70), dz = loadFloat(t + 0x78) - loadFloat(pl + 0x78);
    if (dx * dx + dz * dz > 2500.0f * 2500.0f) return 0;
    xyz[0] = loadFloat(t + 0x70); xyz[1] = loadFloat(t + 0x74) + c.lockDotHeight; xyz[2] = loadFloat(t + 0x78);
    return 1;
}
int hookPhaseNow() { return g_hookPhase; }
int rightSign() {
    if (g_mapScore > 200.0) return 1;
    if (g_mapScore < -200.0) return -1;
    return 0;
}
std::vector<float> g_bannedPos;   // spheres (x, y, z, r) the player reported with the Back button this session
int hookRules(float* maxNormalY, uint32_t* attrs, int max) {
    const Config& c = config();
    if (!c.enabled) { *maxNormalY = 1.0f; return 0; }
    *maxNormalY = c.hookMaxNormalY;
    int n = 0;
    for (size_t i = 0; i + 1 < c.hookRejectAttrs.size(); i += 2) if (n + 1 < max) { attrs[n++] = c.hookRejectAttrs[i]; attrs[n++] = c.hookRejectAttrs[i + 1]; }   // (mask, value) pairs
    return n;
}
int hookBans(float* out, int max) {
    const Config& c = config();
    if (!c.enabled) return 0;
    int n = 0;
    if (c.hookMaxHeight > 0.0f && max > 0) { out[0] = c.hookMaxHeight; out[1] = out[2] = 0.0f; out[3] = -1.0f; n = 1; }   // radius -1: a height limit
    if (c.hookMarkerRange > 0.0f && n < max) { out[n * 4] = c.hookMarkerRange; out[n * 4 + 1] = out[n * 4 + 2] = 0.0f; out[n * 4 + 3] = -2.0f; ++n; }   // radius -2: a distance limit
    for (size_t i = 0; i + 3 < c.hookRejectPos.size(); i += 4) if (n < max) { for (int k = 0; k < 4; ++k) out[n * 4 + k] = c.hookRejectPos[i + k]; ++n; }
    for (size_t i = 0; i + 3 < g_bannedPos.size(); i += 4) if (n < max) { for (int k = 0; k < 4; ++k) out[n * 4 + k] = g_bannedPos[i + k]; ++n; }
    return n;
}
int hookAssist() { return config().enabled && config().hookAssist ? (1 | (config().hookPathCheck ? 2 : 0) | (config().hookPlaneCheck ? 4 : 0) | (config().hookEdgeMode ? 8 : 0)) : 0; }  // bit 1: path check, 2: path, 4: plane, 8: edge mode

void filterPad(TzPad* pad) {
    const Config& c = config();
    g_stickX = std::clamp(pad->leftX / 32767.0f, -1.0f, 1.0f);
    g_stickY = std::clamp(pad->leftY / 32767.0f, -1.0f, 1.0f);
    g_rawButtons = pad->buttons;
    g_padLeftX = pad->leftX;
    g_padLeftY = pad->leftY;
    {   // Back = "this hook marker is wrong": log the surface it sits on and ban its attribute for the rest of the session
        static bool backPrev = false;
        const bool back = (pad->buttons & 0x0020) != 0 && c.wallButton != "back";
        if (back && !backPrev && g_api && g_api->size >= offsetof(TzPluginApi, hookSurface) + sizeof(void*) && g_api->hookSurface) {
            uint32_t attr = 0;
            float nrm[3] = {0, 0, 0}, hit[3] = {0, 0, 0};
            if (g_api->hookSurface(&attr, nrm, hit)) {
                const uint32_t pl = player();
                const float px = pl ? loadFloat(pl + 0x70) : 0.0f, py = pl ? loadFloat(pl + 0x74) : 0.0f, pz = pl ? loadFloat(pl + 0x78) : 0.0f;
                logf("[hook-bad] attribute 0x%X normal (%.2f, %.2f, %.2f) hit (%.0f, %.0f, %.0f) player (%.0f, %.0f, %.0f) height %.0f distance %.0f; the area is banned until the game closes",
                     attr, nrm[0], nrm[1], nrm[2], hit[0], hit[1], hit[2], px, py, pz, hit[1] - py,
                     std::sqrt((hit[0] - px) * (hit[0] - px) + (hit[1] - py) * (hit[1] - py) + (hit[2] - pz) * (hit[2] - pz)));
                if (g_bannedPos.size() < 4 * 24) { g_bannedPos.push_back(hit[0]); g_bannedPos.push_back(hit[1]); g_bannedPos.push_back(hit[2]); g_bannedPos.push_back(c.hookBanRadius); }
                logf("[hook-bad] to keep it: hook_reject_pos = %.0f %.0f %.0f %.0f", hit[0], hit[1], hit[2], c.hookBanRadius);
                pad->buttons &= ~uint16_t(0x0020);
            }
        }
        backPrev = back;
    }
    if (c.aimWalk && !netSafeNow() && nowMs() - g_aimAt.load() < 150) { pad->leftX = 0; pad->leftY = 0; }   // the aim view: the left stick walks (applyFrame), the game does not see it
    const bool r3Hook = hookButtonBit(c.hookButton) == 0x0080;
    if (c.disableR3 && !r3Hook) pad->buttons &= ~uint16_t(0x0080);

    // Wall hug on one button (the game: click LS).
    if (c.wallButton != "none") {
        const uint16_t wb = c.wallButton == "y" ? 0x8000 : c.wallButton == "back" ? 0x0020 : c.wallButton == "rs" ? 0x0080 : 0;
        if (wb && wb != hookButtonBit(c.hookButton) && !(c.doorPeekMs > 0 && (wb == 0x8000 || wb == 0x0020))) {
            if (pad->buttons & wb) { pad->buttons &= ~wb; pad->buttons |= 0x0040; }
        }
    }

    // Door peek on the wall-hug button. The game's R3 at a door (standing still, state 0) walks to the door and looks through its gap
    // (state 45, motion 518; R3 again leaves it); in the wall hug (state 16) R3 does nothing. So: a short press of the button is the
    // wall hug (an L3 click when released), a long press (doorPeekMs) is R3 for the game (a hug is left first), and the real R3 is
    // left alone. Every R3 is logged ([peek]).
    {
        static int64_t yDownAt = 0, l3Until = 0, r3From = 0, r3Until = 0, watchUntil = 0, lastLog = 0;
        static bool longFired = false, r3Prev = false, probing = false, cancelSent = false;
        static int64_t probeAt = 0, cancelAt = 0;
        const uint16_t wb = c.wallButton == "y" ? 0x8000 : c.wallButton == "back" ? 0x0020 : 0;
        const bool own = c.doorPeekMs > 0 && wb && wb != hookButtonBit(c.hookButton);
        const int64_t now = nowMs();
        const uint32_t pl = player();
        const uint32_t st = pl ? load32(pl + 0x1220) : 0;
        const bool inPeek = st == 45 || g_firstPerson;
        if (own) {
            const bool yDown = (g_rawButtons & wb) != 0;
            pad->buttons &= ~wb;
            if (yDown && !yDownAt) { yDownAt = now; longFired = false; }
            if (yDown && yDownAt && !longFired && now - yDownAt >= c.doorPeekMs) {
                longFired = true;
                if (inPeek) { r3From = now; r3Until = now + 200; logf("[peek] long press: R3 to leave (state %u)", st); }
                else if (st == 16) { l3Until = now + 80; r3From = now + 200; r3Until = now + 420; probing = true; cancelSent = false; probeAt = now + 200; g_peekHideUntil = now + 2600; logf("[peek] long press in the wall hug: L3 to leave it, then R3"); }
                else if (st == 0 || st == 6 || st == 7) { r3From = now; r3Until = now + 220; probing = true; cancelSent = false; probeAt = now; g_peekHideUntil = now + 2600; logf("[peek] long press: R3 (state %u), looking for a door", st); }   // standing (0) or crouched (6/7): the v42 log peeked from 6
                else logf("[peek] long press ignored: state %u (the peek needs state 0, 6 or 7)", st);
            }
            if (!yDown && yDownAt) {
                if (!longFired) {
                    if (inPeek) { r3From = now; r3Until = now + 200; logf("[peek] short press in a peek: R3 to leave"); }
                    else l3Until = now + 80;  // the wall hug (the game toggles it on a click of LS)
                }
                yDownAt = 0;
            }
            pad->buttons &= ~uint16_t(0x0040);
            if (now < l3Until) pad->buttons |= 0x0040;
        }
        if (probing) {   // is there a door? the game answers with state 45 within about 150 ms; if not, R3 again before the first-person view opens
            if (st == 45) { probing = false; g_peekHideUntil = 0; logf("[peek] door found (state 45 after %lld ms)", (long long)(now - probeAt)); }
            else if (!cancelSent && now - probeAt > 260) {   // v59: the game answers a door within 35-150 ms (500 ms kept the character in the aim view)
                cancelSent = true; cancelAt = now; r3From = now; r3Until = now + 140;
                g_peekHideUntil = now + 1200;
                logf("[peek] no door (state %u after %lld ms): R3 again to leave the aim view", st, (long long)(now - probeAt));
            } else if (cancelSent && now - cancelAt > 1000) { probing = false; g_peekHideUntil = 0; }
        }
        if (own && c.hookButton != "r3") {
            if (now >= r3From && now < r3Until) pad->buttons |= 0x0080;
        }
        const bool r3 = (pad->buttons & 0x0080) != 0;
        if (r3 && !r3Prev) { watchUntil = now + 2500; lastLog = 0; logf("[peek] R3 down"); }
        r3Prev = r3;
        if (now < watchUntil && now - lastLog >= 150) {
            lastLog = now;
            if (pl)
                logf("[peek] state %u motion %u kind %u firstPerson %d pos (%.0f, %.0f, %.0f)", load32(pl + 0x1220), load32(pl + 0xE34), load32(pl + 0x1128),
                     g_firstPerson ? 1 : 0, loadFloat(pl + 0x70), loadFloat(pl + 0x74), loadFloat(pl + 0x78));
        }
    }

    // Roll on one button: RB, then A a moment later, held for rollMs (the stick keeps choosing the direction).
    static int64_t rollStart = 0;
    static bool rollPrev = false;
    if (const uint16_t bit = rollButtonBit(c.rollButton)) {
        const bool down = (pad->buttons & bit) != 0;
        if (down && !rollPrev) rollStart = nowMs();
        rollPrev = down;
        pad->buttons &= ~bit;
        if (rollStart) {
            const int64_t t = nowMs() - rollStart;
            if (t < c.rollMs) {
                pad->buttons |= 0x0200;
                if (t >= 40) pad->buttons |= 0x1000;
            } else {
                rollStart = 0;
            }
        }
    }

    hookMacro(pad, c);
    if (g_pullActive.load() && !g_pull.native && g_pull.phase != PullHang) faceStick(g_pull.dir[0], g_pull.dir[1], pad);

    // Block on LT alone.
    static int64_t ltDownAt = 0;
    static bool ltPrev = false;
    const bool ltDown = pad->leftTrigger > 100;
    if (ltDown && !ltPrev) ltDownAt = nowMs();
    ltPrev = ltDown;
    if (c.blockOnLt && ltDown && !(pad->buttons & 0x1000) && nowMs() - ltDownAt >= c.blockDelayMs) pad->buttons |= 0x4000;

    // Lock-on latch on RT.
    if (c.lockOnLatch) {
        static bool rawDown = false, latched = false, suppress = false;
        const bool down = pad->rightTrigger > 30;
        if (down && !rawDown) {
            latched = !latched;
            suppress = !latched;  // toggled off: no trigger until the finger is up
        }
        if (!down) suppress = false;
        rawDown = down;
        if (latched) pad->rightTrigger = 255;
        else if (suppress) pad->rightTrigger = 0;
    }

    // Lock-on target switch (independent of the latch): RT held = locked.
    if (c.lockSwitch) {
        static bool flicked = false;
        static int64_t lastSwitch = 0;
        const bool held = pad->rightTrigger > 30;
        g_lockHeld.store(held);
        if (held) {
            const int64_t t = nowMs();
            // Camera pushed to a side: switch to the next target that way; held, it repeats every 600 ms.
            if (std::abs(int(pad->rightX)) > 17000 && (!flicked || t - lastSwitch > 600)) {
                g_switchDir.store(pad->rightX > 0 ? 1 : -1);
                flicked = true;
                lastSwitch = t;
            }
            if (std::abs(int(pad->rightX)) < 9000) flicked = false;
            const float turn = lockTurnStick();
            if (turn != 0.0f) pad->rightX = int16_t(std::clamp(turn, -1.0f, 1.0f) * 32000.0f);
        }
    }
}

double grappleRayLength(double original) {
    const Config& c = config();
    return c.enabled ? original * c.grappleRange : original;
}

float runSpeedScale() {
    const Config& c = config();
    return c.enabled ? c.runSpeed : 1.0f;
}

double landingStaggerHeight(double original) {
    const Config& c = config();
    return c.enabled && c.landingStaggerHeight > original ? c.landingStaggerHeight : original;
}


}  // namespace

TZ_EXPORT int TzPluginInit(const TzPluginApi* api, TzPluginHooks* hooks) {
    if (!api || api->version != TZ_PLUGIN_API_VERSION || api->size < offsetof(TzPluginApi, localPlayer)) return 1;
    g_api = api;
    load();
    hooks->name = "Shinobi Combat";
    if (!g_config.enabled) return 2;  // switched off in combat.ini: unload quietly
    hooks->applyFrame = &applyFrame;
    hooks->noteInput = &noteInput;
    hooks->adjustDamage = &adjustDamage;
    hooks->adjustGuardGauge = &adjustGuardGauge;
    hooks->runSpeedScale = &runSpeedScale;
    hooks->landingStaggerHeight = &landingStaggerHeight;
    hooks->grappleRayLength = &grappleRayLength;
    hooks->adjustCamera = &adjustCamera;
    hooks->filterPad = &filterPad;
    hooks->hookAssist = &hookAssist;
    hooks->hookRules = &hookRules;
    hooks->lockDot = &lockDot;
    hooks->hookBans = &hookBans;
    hooks->rightSign = &rightSign;
    hooks->hookPhase = &hookPhaseNow;
    hooks->postureHud = &postureHud;
    hooks->postureEnemies = &postureEnemies;
    return 0;
}
