// Native versions of hot guest functions (same results and side effects, faster host
// code; TENCHU_TRACE=verifynative also runs the original and reports differences,
// nonative disables them) and frame-rate fixes for code written for 30 fps.
#include "kernel.h"
#include "plugins.h"
#include "network.h"
#include "kernel/memory.h"
#include "host/settings.h"
#include "host/aspect.h"
#include "host/frame_delta.h"
#include "host/animation_timing.h"
#include "host/overlay.h"
#include "gpu/gpu_progress.h"
#include "guest/host.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <vector>

using namespace tz;

// The network object's destructor joins its worker. That worker drains TCP
// until peer EOF (82377B10); two native peers can otherwise both wait forever.
// Send FIN first, retaining the socket and the original receive/cleanup path.
TZ_OVERRIDE(82375C10) {
    if (net::enabled() && ctx.r3.u32) net::beginDisconnect(load32(ctx.r3.u32 + 8));
    __imp__sub_82375C10(ctx, base);
}

// Ultrawide ([display] aspect_ratio, host/aspect.h): the camera's aspect getter (its only
// caller is the camera setup sub_823E0F90, which feeds the projection sub_823E1128 and the
// game's view culling). The vertical field of view stays: Hor+. The renderer draws the
// scene that much wider and keeps the HUD at 16:9.
TZ_OVERRIDE(822A6C30) {
    __imp__sub_822A6C30(ctx, base);
    const float wide = host::wideFactor();
    if (wide > 1.0f) ctx.f1.f64 = double(float(ctx.f1.f64 * wide));
}

// System Link can run without voice chat. The title ignores XHV engine creation
// failure, then calls through the null engine in these voice-manager methods.
// Preserve the original behavior when an engine exists; no voice state is
// fabricated. Addresses and the engine field were checked against the disc.
#define TZ_VOICE_GUARD(address) \
    TZ_OVERRIDE(address) { \
        if (net::enabled() && ctx.r3.u32 && !load32(ctx.r3.u32)) { ctx.r3.u64 = 0; return; } \
        __imp__sub_##address(ctx, base); \
    }
TZ_VOICE_GUARD(823781D0)
TZ_VOICE_GUARD(82378250)
TZ_VOICE_GUARD(82378320)
TZ_VOICE_GUARD(823783A0)
TZ_VOICE_GUARD(82378478)
TZ_VOICE_GUARD(82378620)
TZ_VOICE_GUARD(823786A8)
TZ_VOICE_GUARD(82378758)
#undef TZ_VOICE_GUARD

namespace {
bool nativeEnabled() {
    static const bool enabled = !traceEnabled("nonative");
    return enabled;
}
bool verifyNative() {
    static const bool verify = traceEnabled("verifynative");
    return verify;
}
}  // namespace

// D3D's GPU wait step (sub_82425790): one round of a busy wait for a fence or command buffer
// space (callers sub_82425B10, 82425BA8, 824267D0, 82431820 loop while it returns 1; 0 after a
// 5000-unit hang timeout). The Xbox 360's waiting hardware thread spins; on a PC the frame
// thread spun a whole core (99% even at 31 fps on an integrated GPU), which a 2-4 core CPU
// needs for the command processor and the graphics driver, and a laptop APU's GPU for power.
// After 50 us of spinning (short waits keep their latency) the thread sleeps until the command
// processor makes progress (gpu/gpu_progress.h), at most 1 ms at a time; the check itself stays
// the game's. TENCHU_TRACE=gpuspin keeps the original spin.
TZ_OVERRIDE(82425790) {
    static const bool spin = traceEnabled("gpuspin");
    const uint32_t seen = gpu::progress();
    __imp__sub_82425790(ctx, base);
    if (spin || ctx.r3.u32 == 0) return;
    using Clock = std::chrono::steady_clock;
    thread_local Clock::time_point spinStart, lastRound;
    const auto now = Clock::now();
    if (now - lastRound > std::chrono::microseconds(200)) spinStart = now;  // a new wait began
    lastRound = now;
    if (now - spinStart < std::chrono::microseconds(50)) return;
    gpu::waitProgress(seen, 1000);
    lastRound = Clock::now();
}

// Zone iterator: returns the first 80-byte record in the table at 0x833B1DD8
// ({u32 count, u32 records}) whose key (+0) matches r3 and whose order value (+4,
// signed) is greater than the cursor at 0x833B1ED4, and advances the cursor to it
// (-1 and null when there is none). Callers walk every record of a key one call at
// a time, so the original scan from the start dominated the frame thread (~1/3).
TZ_OVERRIDE(823D4440) {
    if (!nativeEnabled()) return __imp__sub_823D4440(ctx, base);
    constexpr uint32_t kTable = 0x833B1DD8, kCursor = 0x833B1ED4;
    const uint32_t records = load32(kTable + 4);
    uint32_t result = 0;
    int32_t cursor = -1;
    bool writeCursor = true;
    if (!records) {
        writeCursor = false;  // the original returns without touching the cursor
    } else {
        // An iteration (cursor -1) scans the table once and keeps the key's records
        // in table order; its next calls pick from them instead of rescanning.
        struct Match { uint32_t index; int32_t order; };
        thread_local std::vector<Match> matches;  // per thread, like the guest loop using it
        thread_local uint32_t cachedKey = 0, cachedRecords = 0, cachedCount = ~0u;
        const uint32_t count = load32(kTable);
        const int32_t after = int32_t(load32(kCursor));
        if (after == -1 || ctx.r3.u32 != cachedKey || records != cachedRecords || count != cachedCount) {
            matches.clear();
            const uint32_t key = _byteswap_ulong(ctx.r3.u32);  // compare in guest byte order
            const uint8_t* record = memory->host(records);
            for (uint32_t i = 0; i < count; ++i, record += 80)
                if (*reinterpret_cast<const uint32_t*>(record) == key)
                    matches.push_back({i, int32_t(_byteswap_ulong(*reinterpret_cast<const uint32_t*>(record + 4)))});
            cachedKey = ctx.r3.u32;
            cachedRecords = records;
            cachedCount = count;
        }
        for (const auto& match : matches) {
            if (match.order > after) {
                result = records + match.index * 80;
                cursor = match.order;
                break;
            }
        }
    }
    if (verifyNative()) {
        const uint32_t key = ctx.r3.u32, before = load32(kCursor);
        __imp__sub_823D4440(ctx, base);
        const uint32_t expectedCursor = load32(kCursor);
        store32(kCursor, before);
        if (ctx.r3.u32 != result || (writeCursor && expectedCursor != uint32_t(cursor)))
            logf("[native] sub_823D4440 mismatch: key %08X native %08X/%d original %08X/%d", key, result,
                 cursor, ctx.r3.u32, int32_t(expectedCursor));
    }
    if (writeCursor) store32(kCursor, uint32_t(cursor));
    ctx.r3.u64 = result;
}

// Frame delta (sub_8228E5C8: QueryPerformanceCounter delta in seconds at 0x82B577BC, which
// everything that moves reads through sub_8228E5B8). The title's thread wakes at irregular
// moments relative to the display, so at 120 fps the measured delta swings between 7 and
// 10 ms around 8.3 and the player's movement per frame by +-15%: it shakes against the
// smoothly following camera, a double image while running. The game gets a smoothed delta:
// the display period while it keeps up with the frame-rate limit, else a running average.
// What it did not get yet is carried, so game time still follows the clock.
TZ_OVERRIDE(8228E5C8) {
    __imp__sub_8228E5C8(ctx, base);
    static const bool raw = traceEnabled("rawdelta");
    if (raw) return;
    const uint32_t bits = load32(0x82B577BC);
    float measured;
    std::memcpy(&measured, &bits, 4);
    static host::FrameDeltaSmoother smoother;
    const float out = smoother.update(measured, host::activeFrameRateLimit(), host::overlay::takePause());
    uint32_t outBits;
    std::memcpy(&outBits, &out, 4);
    store32(0x82B577BC, outBits);
}

// Game camera (class vtable 0x821DB970, update sub_823E1F30). It adds the frame's ms to a
// carry (+348) and advances in fixed 16 ms steps (+432: steps this frame), so above 62.5 fps
// it only moves on some frames: every other frame at 120 fps, while the player moves every
// frame (the character shook on screen while running). For the frame's view, the camera copy
// (sub_823E0C40, which hands eye +16 and target +32 to the renderer) gets the camera
// interpolated between its last two steps by the carry, as fixed-step games render: the
// interpolated eye and target are written into the camera for the copy (at its view-matrix
// call, sub_823E1328) and the true ones put back before the camera's next update.
// TENCHU_TRACE=nocamlerp disables it.
namespace {
struct CameraSteps {
    float previous[8] = {}, current[8] = {};  // eye xyzw, target xyzw
    float fraction = 1.0f;                    // carry / 16 ms
    bool shown = false;                       // the camera holds the interpolated values
};
std::unordered_map<uint32_t, CameraSteps> g_cameraSteps;  // title thread only

void storeFloat(uint32_t address, float value) {
    uint32_t bits;
    std::memcpy(&bits, &value, 4);
    store32(address, bits);
}
float loadFloat(uint32_t address) {
    const uint32_t bits = load32(address);
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
}
void readCamera(uint32_t camera, float out[8]) {
    for (uint32_t i = 0; i < 4; ++i) {
        out[i] = loadFloat(camera + 16 + i * 4);
        out[4 + i] = loadFloat(camera + 32 + i * 4);
    }
}
void writeCamera(uint32_t camera, const float values[8]) {
    for (uint32_t i = 0; i < 8; ++i) {
        uint32_t bits;
        std::memcpy(&bits, &values[i], 4);
        store32(camera + (i < 4 ? 16 + i * 4 : 32 + (i - 4) * 4), bits);
    }
}
// As lvx loads it: the 16 big-endian bytes of x, y, z, w, reversed.
void setVector(PPCVRegister& v, const float values[4]) {
    uint8_t bytes[16];
    for (int i = 0; i < 4; ++i) {
        uint32_t bits;
        std::memcpy(&bits, &values[i], 4);
        bits = _byteswap_ulong(bits);
        std::memcpy(bytes + i * 4, &bits, 4);
    }
    for (int i = 0; i < 16; ++i) v.u8[i] = bytes[15 - i];
}
}  // namespace

TZ_OVERRIDE(823E1F30) {
    const uint32_t camera = ctx.r3.u32;
    CameraSteps& steps = g_cameraSteps[camera];
    if (steps.shown) {  // the true state back before the camera moves on
        writeCamera(camera, steps.current);
        steps.shown = false;
    }
    float before[8], after[8];
    readCamera(camera, before);
    __imp__sub_823E1F30(ctx, base);
    readCamera(camera, after);
    const uint32_t count = load32(camera + 432);
    if (count >= 1) {
        // The state one step back: several steps in a frame (60 fps and below) are taken
        // as even parts of the frame's move.
        for (int i = 0; i < 8; ++i) steps.previous[i] = before[i] + (after[i] - before[i]) * float(count - 1) / float(count);
        std::memcpy(steps.current, after, sizeof(after));
    } else if (std::memcmp(after, steps.current, sizeof(after)) != 0) {
        // Moved without a step (a cut): show the camera as it is.
        std::memcpy(steps.previous, after, sizeof(after));
        std::memcpy(steps.current, after, sizeof(after));
    }
    steps.fraction = std::clamp(loadFloat(camera + 348) / 16.0f, 0.0f, 1.0f);
}


// ---- Hook assist (Shinobi Combat plugin, hookAssist) -------------------------------------------
// The game decides "is there something to hook" in sub_82363860: it takes the camera's look vector from the
// renderer globals 0x8340BD80 / 0x8340BD50 (eye and target), needs it to point more than 14.5 degrees up,
// casts a 1400-unit ray and checks the hit (not an attribute 0x44 surface, within reach of bone 24). In third
// person nobody looks that far up. The assist runs the original verdict on a fan of directions (the camera's own
// first, then raised pitches and small turns) by rewriting the target global for the call, keeps the first one
// that works (the verdict stores the hook point in the player), and restores the camera. Outside the aim state
// it also probes every few frames to drive the on-screen marker.
namespace {
float g_shownCamera[8];
bool g_haveShownCamera = false;
std::atomic<bool> g_inHookProbe{false};
float g_hookAimDir[3] = {0, 0, 0};   // the direction of the last fan success found by the game's own verdict call
int64_t g_hookAimAtMs = 0;

constexpr uint32_t kCamGlobalA = 0x8340BD80, kCamGlobalB = 0x8340BD50;

void loadVec3(uint32_t address, float out[3]) {
    for (int i = 0; i < 3; ++i) out[i] = loadFloat(address + i * 4);
}
void storeVec3(uint32_t address, const float v[3]) {
    for (int i = 0; i < 3; ++i) storeFloat(address + i * 4, v[i]);
}

// Runs the verdict (original) on the fan. Returns the context of the first success, else of the plain call.
// The result of the last scene ray cast made by the hook verdict (captured by the override of sub_823DC650): the surface attribute word
// (+0x24) and the surface unit normal (+0x60..+0x68) of the hit. Used to refuse ceilings/floors and listed attributes.
struct VerdictRay { bool valid = false; uint32_t attr = 0; float normal[3] = {0, 0, 0}; float hit[3] = {0, 0, 0}; };
VerdictRay g_lastRay;
VerdictRay g_fanRay;     // the surface of the point the last fan search chose
VerdictRay g_probeRay;   // ... of the point the marker shows
// The wall's normal at the point the last probe chose (two more hits around it give a plane); valid only if both extra rays hit.
float g_fanNormal[3] = {0, 0, 0};
bool g_fanNormalOk = false;
// A ray the plugin casts itself with the game's scene ray cast (sub_823DC650; ABI read from the [ray] log: r3 = a result buffer, r4 = 0,
// r5 = 1, r6 = 0, v1 = start, v2 = end, each as (f32[0] = unused, f32[1] = z, f32[2] = y, f32[3] = x); the result buffer has the hit
// at +0x00 (x, y, z), the surface attribute at +0x24 and the unit normal at +0x60). No 14.5-degree rule, no reach rule, no attribute rule:
// only geometry. Defined after the override of that function.
struct RawHit { float pos[3]; float normal[3]; float dist; uint32_t attr; };
bool rawRay(PPCContext& ctx, uint8_t* base, const float* a, const float* b, RawHit* out);
int g_rawState = 0;   // 0 = not tested yet, 1 = the ABI works (a vertical ray hits what is under the player), -1 = it does not
bool hookFan(PPCContext& ctx, uint8_t* base, uint32_t player, PPCFunc* verdict, bool remember) {
    float a[3], b[3];
    loadVec3(kCamGlobalA, a);
    loadVec3(kCamGlobalB, b);
    // Which global is the eye: the one nearer the eye the camera copy last stored.
    uint32_t eyeAddr = kCamGlobalA, targetAddr = kCamGlobalB;
    if (g_haveShownCamera) {
        auto d2 = [](const float* p, const float* q) {
            return (p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]);
        };
        const float* e = g_shownCamera;
        const float* t = g_shownCamera + 4;
        if (d2(a, e) + d2(b, t) > d2(a, t) + d2(b, e)) std::swap(eyeAddr, targetAddr);
    }
    float eye[3], target[3];
    loadVec3(eyeAddr, eye);
    loadVec3(targetAddr, target);
    const float dx = target[0] - eye[0], dy = target[1] - eye[1], dz = target[2] - eye[2];
    const float horizontal = std::sqrt(dx * dx + dz * dz);
    const float length = std::sqrt(horizontal * horizontal + dy * dy);
    if (length < 1.0f) return false;
    // The plugin's rules for hook points: a wall only (the surface normal is not up or down), and no listed surface attributes.
    float maxNormalY = 1.0f;
    uint32_t rejectAttrs[32];
    const int rejectCount = plugins::hookRules(&maxNormalY, rejectAttrs, 32);   // (mask, value) pairs
    float bans[96];
    const int banCount = plugins::hookBans(bans, 24);   // (x, y, z, radius) spheres
    const bool planeCheck = plugins::hookPlaneCheck();
    static int s_rejHoriz = 0, s_rejAttr = 0, s_seenAttrs = 0, s_rejPlane = 0, s_rejPos = 0;
    const int h0 = s_rejHoriz, a0 = s_rejAttr, p0 = s_rejPos, pl0 = s_rejPlane;
    VerdictRay sample; const char* sampleWhy = nullptr;   // the first refused surface of this search, for the "[hook-miss]" line
    auto note = [&](const char* why) { if (!sampleWhy) { sample = g_lastRay; sampleWhy = why; } };
    static uint32_t s_seen[48];
    auto surfaceBad = [&]() -> bool {   // the verdict just accepted a point: is its surface one to refuse?
        const VerdictRay& r = g_lastRay;
        if (!r.valid) return false;
        const float nl = std::sqrt(r.normal[0] * r.normal[0] + r.normal[1] * r.normal[1] + r.normal[2] * r.normal[2]);
        const bool normalOk = nl > 0.8f && nl < 1.2f;
        if (normalOk && maxNormalY < 1.0f && std::fabs(r.normal[1]) / nl > maxNormalY) { ++s_rejHoriz; note("horizontal"); return true; }
        for (int i = 0; i < banCount; ++i) {
            if (bans[i * 4 + 3] < -1.5f) {   // radius -2: how far the hook point may be from the player's chest (v59: the marker covered far too much)
                const float rx = r.hit[0] - loadFloat(player + 0x70), ry = r.hit[1] - (loadFloat(player + 0x74) + 120.0f), rz = r.hit[2] - loadFloat(player + 0x78);
                if (rx * rx + ry * ry + rz * rz > bans[i * 4] * bans[i * 4]) { ++s_rejPos; note("too far"); return true; }
                continue;
            }
            if (bans[i * 4 + 3] < 0.0f) {   // a height limit above the player's feet
                if (r.hit[1] - loadFloat(player + 0x74) > bans[i * 4]) { ++s_rejPos; note("height"); return true; }
                continue;
            }
            const float bx = r.hit[0] - bans[i * 4], by = r.hit[1] - bans[i * 4 + 1], bz = r.hit[2] - bans[i * 4 + 2];
            if (bx * bx + by * by + bz * bz < bans[i * 4 + 3] * bans[i * 4 + 3]) { ++s_rejPos; note("banned area"); return true; }
        }
        for (int i = 0; i + 1 < rejectCount; i += 2)
            if (rejectAttrs[i] && (r.attr & rejectAttrs[i]) == rejectAttrs[i + 1]) { ++s_rejAttr; note("attribute"); return true; }   // masked value
        bool seen = false;
        for (int i = 0; i < s_seenAttrs; ++i) seen = seen || s_seen[i] == r.attr;
        if (!seen && s_seenAttrs < 48) {
            s_seen[s_seenAttrs++] = r.attr;
            logf("[hook-surface] attribute 0x%X normal (%.2f, %.2f, %.2f) at (%.0f, %.0f, %.0f); refused so far: %d horizontal, %d by attribute", r.attr,
                 normalOk ? r.normal[0] / nl : 0.0f, normalOk ? r.normal[1] / nl : 0.0f, normalOk ? r.normal[2] / nl : 0.0f, r.hit[0], r.hit[1], r.hit[2], s_rejHoriz, s_rejAttr);
        }
        return false;
    };
    const float yaw0 = std::atan2(dx, dz);
    const float pitch0 = std::atan2(dy, horizontal);
    constexpr float kDeg = 3.14159265f / 180.0f;
    // Only what the player can see: inside the camera's field of view (vertical 48 degrees, horizontal from the
    // picture's shape), a little inside its edges. The columns are tried from the middle of the screen outwards; in
    // the first column that has a hookable point the HIGHEST one wins (the top of the wall, the ledge), so the hook
    // goes to the edge and not to the middle of the wall. The game's own test needs the view more than 14.5 degrees up.
    const float tanV = std::tan(24.0f * kDeg);
    const float tanH = tanV * (16.0f / 9.0f) * std::max(0.5f, host::wideFactor());
    const float halfYaw = std::atan(tanH) * 0.85f;
    const float lowPitch = std::max(pitch0 - 24.0f * kDeg * 0.9f, 15.2f * kDeg);
    const float highPitch = std::min(pitch0 + 24.0f * kDeg * 0.9f, 75.0f * kDeg);
    if (highPitch < lowPitch) return false;
    // Is the way from the character's chest to the point clear? A second verdict from the chest toward the point: if the
    // game's ray then starts at the character and not at the camera, a corner between the two shows up as a different hit
    // (or none). 1 = clear, 0 = blocked, -1 = cannot tell (the game's test refuses a ray under 14.5 degrees up). If the
    // ray does not start where assumed the answer is always "clear" and nothing changes. The point the verdict stores
    // in the player is put back afterwards.
    // One verdict ray from `start` along the unit vector `d` (the camera globals are rewritten for the call and put back, and
    // so is the point the verdict stores in the player). Returns whether it hit something it accepts, and where.
    auto castRay = [&](const float* start, const float* d, float* hit) -> bool {
        const float end[3] = {start[0] + d[0] * length, start[1] + d[1] * length, start[2] + d[2] * length};
        uint32_t saved[8];
        for (int i = 0; i < 4; ++i) { saved[i] = load32(player + 4416 + 4 * i); saved[4 + i] = load32(player + 5200 + 4 * i); }
        storeVec3(eyeAddr, start);
        storeVec3(targetAddr, end);
        PPCContext path = ctx;
        path.r3.u64 = player;
        verdict(path, base);
        const bool ok = int32_t(path.r3.u32) > 0;
        hit[0] = loadFloat(player + 4416); hit[1] = loadFloat(player + 4420); hit[2] = loadFloat(player + 4424);
        for (int i = 0; i < 4; ++i) { store32(player + 4416 + 4 * i, saved[i]); store32(player + 5200 + 4 * i, saved[4 + i]); }
        storeVec3(eyeAddr, eye);
        return ok;
    };
    // Is the way from the character to the point clear? The game's ray cast is run from the character (chest) toward the
    // point, and then the same ray from the feet and from the head: an eave or a ledge that the chest ray passes can still
    // block the body, and a roof's tip is exactly where that happens. 1 = clear, 0 = blocked, -1 = cannot tell (the game's
    // test refuses a ray under 14.5 degrees up). If the rays do not start where assumed, the answer is always "clear".
    auto pathClear = [&](const float* cand, bool chestOnly = false) -> int {
        const float chest[3] = {loadFloat(player + 0x70), loadFloat(player + 0x74) + 120.0f, loadFloat(player + 0x78)};
        float d[3] = {cand[0] - chest[0], cand[1] - chest[1], cand[2] - chest[2]};
        const float dl = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        const float dh = std::sqrt(d[0] * d[0] + d[2] * d[2]);
        if (dl < 150.0f || std::atan2(d[1], dh) < 16.0f * kDeg) return -1;
        for (float& v : d) v /= dl;
        const float start[3] = {chest[0] + d[0] * 45.0f, chest[1] + d[1] * 45.0f, chest[2] + d[2] * 45.0f};  // outside the body
        float hit[3];
        if (!castRay(start, d, hit)) return 0;
        const float ex = hit[0] - cand[0], ey = hit[1] - cand[1], ez = hit[2] - cand[2];
        if (std::sqrt(ex * ex + ey * ey + ez * ez) >= 90.0f) return 0;
        if (chestOnly) return 1;
        const float expected = dl - 45.0f;  // how far a ray parallel to the chest ray should go before it meets the wall
        for (float h : {-90.0f, 55.0f}) {   // feet (chest - 90) and head (chest + 55)
            const float s[3] = {start[0], start[1] + h, start[2]};
            float hit2[3];
            if (castRay(s, d, hit2)) {
                const float fx = hit2[0] - s[0], fy = hit2[1] - s[1], fz = hit2[2] - s[2];
                if (std::sqrt(fx * fx + fy * fy + fz * fz) < expected - 130.0f) return 0;  // met something well before the wall
            }
        }
        return 1;
    };
    // Is the point on a real wall? Two more verdict rays 1.5 degrees to the side and below make a plane with it; the three hits must
    // lie close together (one surface, not an edge or a thin branch) and the plane must be steep (the engine's own normal is not
    // trusted alone: ceilings and tops were still offered). Writes the plane's normal (toward the camera) into n. The point the
    // verdict stores in the player is put back.
    auto wallOk = [&](float yaw, float pitch, const float* top, float* n) -> bool {
        uint32_t keep[8];
        for (int i = 0; i < 4; ++i) { keep[i] = load32(player + 4416 + 4 * i); keep[4 + i] = load32(player + 5200 + 4 * i); }
        auto hitAt = [&](float y, float p, float* out) -> bool {
            const float cp = std::cos(p);
            const float dir[3] = {cp * std::sin(y), std::sin(p), cp * std::cos(y)};
            const float t[3] = {eye[0] + dir[0] * length, eye[1] + dir[1] * length, eye[2] + dir[2] * length};
            storeVec3(targetAddr, t);
            PPCContext trial = ctx;
            trial.r3.u64 = player;
            g_lastRay.valid = false;
            verdict(trial, base);
            if (int32_t(trial.r3.u32) <= 0) return false;
            out[0] = loadFloat(player + 4416); out[1] = loadFloat(player + 4420); out[2] = loadFloat(player + 4424);
            const float ex = out[0] - top[0], ey = out[1] - top[1], ez = out[2] - top[2];
            const float dl = std::sqrt(ex * ex + ey * ey + ez * ez);
            return dl > 5.0f && dl < 250.0f;
        };
        float a[3], b[3];
        bool okA = hitAt(yaw + 1.5f * kDeg, pitch, a);
        if (!okA) okA = hitAt(yaw - 1.5f * kDeg, pitch, a);
        const bool okB = hitAt(yaw, pitch - 1.5f * kDeg, b);
        for (int i = 0; i < 4; ++i) { store32(player + 4416 + 4 * i, keep[i]); store32(player + 5200 + 4 * i, keep[4 + i]); }
        if (!okA || !okB) return false;
        const float u[3] = {a[0] - top[0], a[1] - top[1], a[2] - top[2]}, v[3] = {b[0] - top[0], b[1] - top[1], b[2] - top[2]};
        float m[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
        const float nl = std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
        if (nl < 1.0f) return false;
        for (float& c : m) c /= nl;
        if (m[0] * (eye[0] - top[0]) + m[1] * (eye[1] - top[1]) + m[2] * (eye[2] - top[2]) < 0.0f)
            for (float& c : m) c = -c;
        if (maxNormalY < 1.0f && std::fabs(m[1]) > std::min(1.0f, maxNormalY + 0.2f)) return false;
        for (int i = 0; i < 3; ++i) n[i] = m[i];
        return true;
    };
    // Two passes: the usual columns first and, only if nothing usable was found, the columns in between (half a step
    // lower). A point whose path is blocked is skipped (a lower point of the column or another column may be reachable);
    // if every point found has a blocked path, the best of those is still offered, as before.
    static const float yawStepsA[] = {0, 6, -6, 12, -12, 18, -18, 24, -24, 30, -30, 36, -36};
    static const float yawStepsB[] = {3, -3, 9, -9, 15, -15, 21, -21, 27, -27, 33, -33};
    const bool pathCheck = plugins::hookPathCheck();
    if (plugins::hookEdgeMode() && g_rawState == 0) {   // does a ray of our own work? one straight down from the chest must hit the ground below
        static int tries = 0;
        const float sx = loadFloat(player + 0x70), sy = loadFloat(player + 0x74) + 60.0f, sz = loadFloat(player + 0x78);
        const float a3[3] = {sx, sy, sz}, b3[3] = {sx, sy - 600.0f, sz};
        RawHit h;
        const bool ok = rawRay(ctx, base, a3, b3, &h) && std::fabs(h.pos[0] - sx) < 5.0f && std::fabs(h.pos[2] - sz) < 5.0f && h.pos[1] < sy &&
                        h.normal[1] > 0.5f;
        if (ok) {
            g_rawState = 1;
            logf("[ray] own rays work: a ray down from (%.0f, %.0f, %.0f) hit (%.1f, %.1f, %.1f), normal (%.2f, %.2f, %.2f), attribute 0x%X", sx, sy, sz, h.pos[0], h.pos[1], h.pos[2],
                 h.normal[0], h.normal[1], h.normal[2], h.attr);
        } else if (++tries >= 6) {
            g_rawState = -1;
            logf("[ray] own rays do not work (the ray down from the player gave (%.1f, %.1f, %.1f), normal (%.2f, %.2f, %.2f)): the old filters stay", h.pos[0], h.pos[1], h.pos[2],
                 h.normal[0], h.normal[1], h.normal[2]);
        }
    }
    const bool edgeMode = plugins::hookEdgeMode() && g_rawState > 0;
    bool found = false, haveFallback = false, usedFallback = false;
    VerdictRay bestRay;
    float bestYaw = 0, bestPitch = 0, fallbackYaw = 0, fallbackPitch = 0;
    int checks = 0, skipped = 0, planeChecks = 0;
    if (edgeMode) {
        // A hook point is the EDGE of something: the top of a wall or its cap, the tip of an eave. Lists of attributes, spheres and heights
        // could not tell those from the middle of a wall or from an invisible box, and refused real eaves (the underside of a roof is a
        // surface that faces down). So each candidate the game's verdict accepts is checked by the geometry around it, with rays of our own:
        //  - the surface faces up (a floor, a roof's top): refused;
        //  - a wall (faces sideways): first climbed to its top in half-degree steps; two horizontal rays at 30 and 65 units above the
        //    point, toward the wall, must find nothing (if the wall goes on above the point it is the middle of a wall);
        //  - the underside of something (faces down): an eave or a ledge only if the surface ends close by, toward the player (a ray up
        //    from 50 or 90 units out finds nothing). A ceiling goes on and is refused.
        // The first candidate of each column is the highest one; up to three candidates per column are judged, the rest of the column is
        // under them. A judgement is kept for 4 s per 40-unit cell, and at most 6 new ones are made per search (the rest next time).
        struct Cell { int32_t x, y, z; int8_t cls, ok; int64_t at; };
        static std::vector<Cell> s_cells;
        static int s_stats[6] = {};   // wall edge, mid-wall, eave edge, ceiling, up-facing, unjudged
        static int s_edgeProbes = 0;
        const int64_t clock = int64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
        int evalsLeft = 6;
        auto edgeDecide = [&](const VerdictRay& r, const float* P) -> int {   // 1 = an edge, 0 = not, -1 = cannot tell
            if (!r.valid) return -1;
            const float nl = std::sqrt(r.normal[0] * r.normal[0] + r.normal[1] * r.normal[1] + r.normal[2] * r.normal[2]);
            if (nl < 0.8f || nl > 1.2f) return -1;
            const float nx = r.normal[0] / nl, ny = r.normal[1] / nl, nz = r.normal[2] / nl;
            if (ny > 0.5f) { ++s_stats[4]; return 0; }
            const int cls = ny < -0.5f ? 1 : 0;
            const int32_t cx = int32_t(std::floor(P[0] / 40.0f)), cy = int32_t(std::floor(P[1] / 40.0f)), cz = int32_t(std::floor(P[2] / 40.0f));
            for (const Cell& c : s_cells)
                if (c.x == cx && c.y == cy && c.z == cz && c.cls == cls && clock - c.at < 4000) return c.ok;
            if (evalsLeft <= 0) return 0;
            --evalsLeft;
            int ok = 0;
            RawHit h;
            if (cls == 0) {
                const float nh = std::sqrt(nx * nx + nz * nz);
                if (nh < 0.3f) return 0;
                const float hx = nx / nh, hz = nz / nh;
                ok = 1;
                for (float up : {30.0f, 65.0f}) {
                    const float s0[3] = {P[0] + hx * 60.0f, P[1] + up, P[2] + hz * 60.0f};
                    const float e0[3] = {s0[0] - hx * 140.0f, s0[1], s0[2] - hz * 140.0f};
                    if (rawRay(ctx, base, s0, e0, &h) && h.dist < 80.0f) { ok = 0; break; }   // the wall goes on above the point
                }
                ++s_stats[ok ? 0 : 1];
            } else {
                const float b0[3] = {P[0], P[1] - 30.0f, P[2]}, b1[3] = {P[0], P[1] + 40.0f, P[2]};
                if (!rawRay(ctx, base, b0, b1, &h) || h.dist > 45.0f) {
                    ok = -1;   // the surface is not where the verdict said: cannot tell
                    ++s_stats[5];
                } else {
                    float ox = eye[0] - P[0], oz = eye[2] - P[2];
                    float ol = std::sqrt(ox * ox + oz * oz);
                    if (ol < 40.0f) { ox = -dx; oz = -dz; ol = std::sqrt(ox * ox + oz * oz); }   // right above the camera: use the view direction
                    ox /= std::max(ol, 1.0f); oz /= std::max(ol, 1.0f);
                    bool edge = false;
                    for (float r2 : {50.0f, 90.0f}) {   // toward the player: does the underside go on?
                        const float s0[3] = {P[0] + ox * r2, P[1] - 30.0f, P[2] + oz * r2};
                        const float e0[3] = {s0[0], s0[1] + 70.0f, s0[2]};
                        if (!rawRay(ctx, base, s0, e0, &h)) { edge = true; break; }
                    }
                    ok = edge ? 1 : 0;
                    ++s_stats[edge ? 2 : 3];
                }
            }
            if (s_cells.size() >= 256) s_cells.erase(s_cells.begin(), s_cells.begin() + 128);
            s_cells.push_back({cx, cy, cz, int8_t(cls), int8_t(ok), clock});
            return ok;
        };
        // Climb a candidate to the top of its column in half-degree steps (up to 2 degrees) while a point is still hit close to the last
        // one and higher. The point the verdict stores in the player is left at the top one; `topCtx` is the context of that call.
        auto climb = [&](float yaw, float pitch, const VerdictRay& first, PPCContext& topCtx, float* top, float& topPitch, VerdictRay& topRay) {
            uint32_t keep[8];
            for (int i = 0; i < 4; ++i) { keep[i] = load32(player + 4416 + 4 * i); keep[4 + i] = load32(player + 5200 + 4 * i); }
            for (int i = 0; i < 3; ++i) top[i] = loadFloat(player + 4416 + 4 * i);
            topPitch = pitch;
            topRay = first;
            for (float p = pitch + 0.5f * kDeg; p <= pitch + 2.0f * kDeg && p <= 75.0f * kDeg; p += 0.5f * kDeg) {
                const float cp = std::cos(p);
                const float dir2[3] = {cp * std::sin(yaw), std::sin(p), cp * std::cos(yaw)};
                const float t2[3] = {eye[0] + dir2[0] * length, eye[1] + dir2[1] * length, eye[2] + dir2[2] * length};
                storeVec3(targetAddr, t2);
                PPCContext trial2 = ctx;
                trial2.r3.u64 = player;
                g_lastRay.valid = false;
                verdict(trial2, base);
                if (int32_t(trial2.r3.u32) <= 0) continue;
                const float np[3] = {loadFloat(player + 4416), loadFloat(player + 4420), loadFloat(player + 4424)};
                const float ex = np[0] - top[0], ey = np[1] - top[1], ez = np[2] - top[2];
                if (np[1] > top[1] + 1.0f && std::sqrt(ex * ex + ey * ey + ez * ez) < 150.0f) {
                    for (int i = 0; i < 3; ++i) top[i] = np[i];
                    topPitch = p;
                    topCtx = trial2;
                    topRay = g_lastRay;
                    for (int i = 0; i < 4; ++i) { keep[i] = load32(player + 4416 + 4 * i); keep[4 + i] = load32(player + 5200 + 4 * i); }
                }
            }
            for (int i = 0; i < 4; ++i) { store32(player + 4416 + 4 * i, keep[i]); store32(player + 5200 + 4 * i, keep[4 + i]); }
        };
        for (int pass = 0; pass < 2 && !found; ++pass) {
            const float* steps = pass == 0 ? yawStepsA : yawStepsB;
            const int count = pass == 0 ? 13 : 12;
            const float shift = pass == 0 ? 0.0f : kDeg;
            for (int si = 0; si < count && !found; ++si) {
                const float yawOff = steps[si] * kDeg;
                if (std::fabs(yawOff) > halfYaw) continue;
                const float yaw = yaw0 + yawOff;
                int judged = 0;
                for (float pitch = highPitch - shift; pitch >= lowPitch; pitch -= 2.0f * kDeg) {
                    const float cp = std::cos(pitch);
                    const float dir[3] = {cp * std::sin(yaw), std::sin(pitch), cp * std::cos(yaw)};
                    const float t[3] = {eye[0] + dir[0] * length, eye[1] + dir[1] * length, eye[2] + dir[2] * length};
                    storeVec3(targetAddr, t);
                    PPCContext trial = ctx;
                    trial.r3.u64 = player;
                    g_lastRay.valid = false;
                    verdict(trial, base);
                    if (int32_t(trial.r3.u32) <= 0) continue;
                    const VerdictRay first = g_lastRay;
                    PPCContext topCtx = trial;
                    float top[3], topPitch;
                    VerdictRay topRay;
                    climb(yaw, pitch, first, topCtx, top, topPitch, topRay);
                    int d = edgeDecide(topRay, top);
                    if (d != 0) {   // what the player reported with Back (small spheres) and the optional height limit still count
                        for (int bi = 0; bi < banCount; ++bi) {
                            if (bans[bi * 4 + 3] < -1.5f) {   // radius -2: the distance limit from the chest
                                const float rx = top[0] - loadFloat(player + 0x70), ry = top[1] - (loadFloat(player + 0x74) + 120.0f), rz = top[2] - loadFloat(player + 0x78);
                                if (rx * rx + ry * ry + rz * rz > bans[bi * 4] * bans[bi * 4]) { d = 0; break; }
                                continue;
                            }
                            if (bans[bi * 4 + 3] < 0.0f) { if (top[1] - loadFloat(player + 0x74) > bans[bi * 4]) { d = 0; break; } continue; }
                            const float bx = top[0] - bans[bi * 4], by = top[1] - bans[bi * 4 + 1], bz = top[2] - bans[bi * 4 + 2];
                            if (bx * bx + by * by + bz * bz < bans[bi * 4 + 3] * bans[bi * 4 + 3]) { d = 0; break; }
                        }
                    }
                    if (d == 1 || d == -1) {   // an edge (or no way to tell): is the way there clear? the chest ray alone: the game's own zip does the collision
                        if (pathCheck && checks < 40) {
                            ++checks;
                            if (pathClear(top, true) == 0) { ++skipped; d = 0; }
                        }
                    }
                    if (d == 0) {
                        if (++judged >= 3) break;
                        continue;   // the rest of the column is lower: it is not an edge either, but a wall may sit under an eave
                    }
                    found = true;
                    bestRay = topRay;
                    bestYaw = yaw;
                    bestPitch = topPitch;
                    ctx = topCtx;
                    break;
                }
            }
        }
        if (!remember && ++s_edgeProbes >= 400) {
            logf("[hook] edge test, last %d probes: %d wall edges, %d mid-wall refused, %d eave edges, %d ceilings refused, %d up-facing refused, %d unjudged", s_edgeProbes,
                 s_stats[0], s_stats[1], s_stats[2], s_stats[3], s_stats[4], s_stats[5]);
            s_edgeProbes = 0;
            for (int& v : s_stats) v = 0;
        }
        if (found) {   // the engine's own normal for the plugin (the end point of a pull is kept in front of the wall); an eave has none
            const float nl = std::sqrt(bestRay.normal[0] * bestRay.normal[0] + bestRay.normal[1] * bestRay.normal[1] + bestRay.normal[2] * bestRay.normal[2]);
            g_fanNormalOk = false;
            if (bestRay.valid && nl > 0.8f && nl < 1.2f && std::fabs(bestRay.normal[1] / nl) <= 0.5f && !remember) {
                for (int i = 0; i < 3; ++i) g_fanNormal[i] = bestRay.normal[i] / nl;
                g_fanNormalOk = true;
            }
        }
    }
    for (int pass = 0; pass < 2 && !found && !edgeMode; ++pass) {
        const float* steps = pass == 0 ? yawStepsA : yawStepsB;
        const int count = pass == 0 ? 13 : 12;
        const float shift = pass == 0 ? 0.0f : kDeg;
        for (int s = 0; s < count && !found; ++s) {
            const float yawOff = steps[s] * kDeg;
            if (std::fabs(yawOff) > halfYaw) continue;
            const float yaw = yaw0 + yawOff;
            for (float pitch = highPitch - shift; pitch >= lowPitch; pitch -= 2.0f * kDeg) {
                const float cp = std::cos(pitch);
                const float dir[3] = {cp * std::sin(yaw), std::sin(pitch), cp * std::cos(yaw)};
                const float t[3] = {eye[0] + dir[0] * length, eye[1] + dir[1] * length, eye[2] + dir[2] * length};
                storeVec3(targetAddr, t);
                PPCContext trial = ctx;
                trial.r3.u64 = player;
                g_lastRay.valid = false;
                verdict(trial, base);
                if (int32_t(trial.r3.u32) > 0) {
                    if (surfaceBad()) continue;   // a ceiling, a floor, a roof's top or a listed surface: not a hook point
                    const VerdictRay candRay = g_lastRay;   // the checks below cast more rays
                    int path = 1;
                    if (pathCheck && checks < 40) {
                        ++checks;
                        const float cand[3] = {loadFloat(player + 4416), loadFloat(player + 4420), loadFloat(player + 4424)};
                        path = pathClear(cand);
                    }
                    if (path == 0) {
                        ++skipped;
                        if (!sampleWhy) { sample = candRay; sampleWhy = "way blocked"; }
                        continue;  // keep going down the column; a point whose way is blocked is never offered
                    }
                    if (planeCheck) {
                        const float cand[3] = {loadFloat(player + 4416), loadFloat(player + 4420), loadFloat(player + 4424)};
                        float pn[3];
                        if (planeChecks >= 30 || !wallOk(yaw, pitch, cand, pn)) { ++s_rejPlane; ++planeChecks; if (!sampleWhy) { sample = candRay; sampleWhy = "not a wall (plane)"; } continue; }
                        ++planeChecks;
                    }
                    found = true;
                    bestRay = candRay;
                    bestYaw = yaw;
                    bestPitch = pitch;
                    ctx = trial;  // the scan goes down from the top, so this is the highest reachable point of the column
                    break;
                }
            }
        }
    }
    if (!found && haveFallback) {  // nothing reachable: offer the best point with a blocked path rather than none
        const float cp = std::cos(fallbackPitch);
        const float dir[3] = {cp * std::sin(fallbackYaw), std::sin(fallbackPitch), cp * std::cos(fallbackYaw)};
        const float t[3] = {eye[0] + dir[0] * length, eye[1] + dir[1] * length, eye[2] + dir[2] * length};
        storeVec3(targetAddr, t);
        PPCContext trial = ctx;
        trial.r3.u64 = player;
        g_lastRay.valid = false;
        verdict(trial, base);
        if (int32_t(trial.r3.u32) > 0) {
            bestRay = g_lastRay;
            found = usedFallback = true;
            bestYaw = fallbackYaw;
            bestPitch = fallbackPitch;
            ctx = trial;
        }
    }
    if (found && !usedFallback && !edgeMode) {
        // The scan goes up and down in steps of 2 degrees, which is 35-60 units on a wall 1000-1400 units away: the point can sit
        // that far below the real edge, and the end point is built from it. Climb in half-degree steps while a point is still hit
        // close to the last one and higher: that is the edge itself (a roof's tip, a ledge).
        PPCContext accepted = ctx;
        uint32_t keep[8];
        for (int i = 0; i < 4; ++i) { keep[i] = load32(player + 4416 + 4 * i); keep[4 + i] = load32(player + 5200 + 4 * i); }
        float top[3] = {loadFloat(player + 4416), loadFloat(player + 4420), loadFloat(player + 4424)};
        float topPitch = bestPitch;
        for (float p = bestPitch + 0.5f * kDeg; p <= bestPitch + 2.0f * kDeg && p <= 75.0f * kDeg; p += 0.5f * kDeg) {
            const float cp = std::cos(p);
            const float dir[3] = {cp * std::sin(bestYaw), std::sin(p), cp * std::cos(bestYaw)};
            const float t[3] = {eye[0] + dir[0] * length, eye[1] + dir[1] * length, eye[2] + dir[2] * length};
            storeVec3(targetAddr, t);
            PPCContext trial = ctx;
            trial.r3.u64 = player;
            g_lastRay.valid = false;
            verdict(trial, base);
            if (int32_t(trial.r3.u32) <= 0) continue;
            if (surfaceBad()) continue;
            const VerdictRay climbRay = g_lastRay;
            const float np[3] = {loadFloat(player + 4416), loadFloat(player + 4420), loadFloat(player + 4424)};
            const float ex = np[0] - top[0], ey = np[1] - top[1], ez = np[2] - top[2];
            float cn[3];
            if (np[1] > top[1] + 1.0f && std::sqrt(ex * ex + ey * ey + ez * ez) < 150.0f && (!planeCheck || wallOk(bestYaw, p, np, cn)) &&
                (!pathCheck || pathClear(np) != 0)) {
                for (int i = 0; i < 3; ++i) top[i] = np[i];
                topPitch = p;
                accepted = trial;
                bestRay = climbRay;
                for (int i = 0; i < 4; ++i) { keep[i] = load32(player + 4416 + 4 * i); keep[4 + i] = load32(player + 5200 + 4 * i); }
            }
        }
        for (int i = 0; i < 4; ++i) { store32(player + 4416 + 4 * i, keep[i]); store32(player + 5200 + 4 * i, keep[4 + i]); }
        ctx = accepted;
        bestPitch = topPitch;
    }
    if (!edgeMode) g_fanNormalOk = false;
    g_fanRay = bestRay;
    if (found && !usedFallback && !remember && !edgeMode) {
        // The wall around the chosen point: one more hit to the side and one lower (1.5 degrees each) make a plane with it. The normal
        // lets the plugin end a pull in front of the wall instead of along it (a pull thrown sideways ended inside the wall).
        uint32_t keep[8];
        for (int i = 0; i < 4; ++i) { keep[i] = load32(player + 4416 + 4 * i); keep[4 + i] = load32(player + 5200 + 4 * i); }
        const float top[3] = {loadFloat(player + 4416), loadFloat(player + 4420), loadFloat(player + 4424)};
        auto hitAt = [&](float yaw, float pitch, float* out) -> bool {
            const float cp = std::cos(pitch);
            const float dir[3] = {cp * std::sin(yaw), std::sin(pitch), cp * std::cos(yaw)};
            const float t[3] = {eye[0] + dir[0] * length, eye[1] + dir[1] * length, eye[2] + dir[2] * length};
            storeVec3(targetAddr, t);
            PPCContext trial = ctx;
            trial.r3.u64 = player;
            verdict(trial, base);
            if (int32_t(trial.r3.u32) <= 0) return false;
            out[0] = loadFloat(player + 4416); out[1] = loadFloat(player + 4420); out[2] = loadFloat(player + 4424);
            const float ex = out[0] - top[0], ey = out[1] - top[1], ez = out[2] - top[2];
            const float dl = std::sqrt(ex * ex + ey * ey + ez * ez);
            return dl > 5.0f && dl < 250.0f;  // close enough to be the same wall
        };
        float a[3], b[3];
        bool okA = hitAt(bestYaw + 1.5f * kDeg, bestPitch, a);
        if (!okA) okA = hitAt(bestYaw - 1.5f * kDeg, bestPitch, a);
        const bool okB = hitAt(bestYaw, bestPitch - 1.5f * kDeg, b);
        if (okA && okB) {
            const float u[3] = {a[0] - top[0], a[1] - top[1], a[2] - top[2]}, v[3] = {b[0] - top[0], b[1] - top[1], b[2] - top[2]};
            float n[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
            const float nl = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (nl > 1.0f) {
                for (float& c : n) c /= nl;
                if (n[0] * (eye[0] - top[0]) + n[1] * (eye[1] - top[1]) + n[2] * (eye[2] - top[2]) < 0.0f)
                    for (float& c : n) c = -c;  // toward the player
                for (int i = 0; i < 3; ++i) g_fanNormal[i] = n[i];
                g_fanNormalOk = true;
            }
        }
        for (int i = 0; i < 4; ++i) { store32(player + 4416 + 4 * i, keep[i]); store32(player + 5200 + 4 * i, keep[4 + i]); }
    }
    if (pathCheck && !remember) {  // a line in the log now and then, to see whether the path test is doing anything
        static int probes = 0, withPoint = 0, fallbacks = 0, skippedPoints = 0;
        ++probes;
        if (found) ++withPoint;
        if (usedFallback) ++fallbacks;
        skippedPoints += skipped;
        if (probes >= 400) {
            logf("[hook] point search, last %d probes: %d with a point, %d only with a blocked path, %d candidate points skipped for a blocked path",
                 probes, withPoint, fallbacks, skippedPoints);
            probes = withPoint = fallbacks = skippedPoints = 0;
        }
    }
    if (found && remember) {
        const float cp = std::cos(bestPitch);
        g_hookAimDir[0] = cp * std::sin(bestYaw);
        g_hookAimDir[1] = std::sin(bestPitch);
        g_hookAimDir[2] = cp * std::cos(bestYaw);
        g_hookAimAtMs = int64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    }
    if (!found && !remember && !edgeMode) {   // nothing offered: say now and then what was refused (a missing marker where one was expected)
        static int missLogs = 0;
        static int64_t lastMiss = 0;
        const int64_t t = int64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
        const int refused = (s_rejHoriz - h0) + (s_rejAttr - a0) + (s_rejPos - p0) + (s_rejPlane - pl0) + skipped;
        if (refused > 0 && missLogs < 60 && t - lastMiss > 1500) {
            lastMiss = t; ++missLogs;
            logf("[hook-miss] nothing offered, refused: %d horizontal, %d attribute, %d banned area/height, %d plane, %d blocked way; first: %s attr 0x%X normal (%.2f, %.2f, %.2f) at (%.0f, %.0f, %.0f), player (%.0f, %.0f, %.0f)",
                 s_rejHoriz - h0, s_rejAttr - a0, s_rejPos - p0, s_rejPlane - pl0, skipped, sampleWhy ? sampleWhy : "-", sample.attr, sample.normal[0], sample.normal[1], sample.normal[2],
                 sample.hit[0], sample.hit[1], sample.hit[2], loadFloat(player + 0x70), loadFloat(player + 0x74), loadFloat(player + 0x78));
        }
    }
    storeVec3(targetAddr, target);
    return found;
}
}  // namespace

// ---- Collision ray study (diagnostic) ----------------------------------------------------------------------------
// sub_823DC650 is the game's scene ray cast (the hook verdict calls it with r3 = a result buffer, r4 = 0, r5 = 1, r6 = 0;
// the ray itself arrives in vector registers). To build the plugin's own collision test the ABI has to be known, so the first
// calls are logged with the arguments, the vector registers that hold plausible coordinates and the result buffer, next to
// the player and camera positions: "[ray] ..." lines in TenchuZ.log. Limited to a few dozen lines per session.
namespace {
std::atomic<int> g_rayLogs{0};
}  // namespace

static void rayStudy(PPCContext& ctx, uint8_t* base);
TZ_OVERRIDE(823DC650) {
    const uint32_t caller = uint32_t(ctx.lr);
    const uint32_t out = ctx.r3.u32;
    rayStudy(ctx, base);
    if (out && caller >= 0x82363860 && caller < 0x82363A38 && (ctx.r3.u32 & 0xFF)) {   // the hook verdict's own ray: keep what it hit
        g_lastRay.valid = true;
        g_lastRay.attr = load32(out + 0x24);
        for (int i = 0; i < 3; ++i) { g_lastRay.normal[i] = loadFloat(out + 0x60 + 4 * i); g_lastRay.hit[i] = loadFloat(out + 4 * i); }
    }
}

static void rayStudy(PPCContext& ctx, uint8_t* base) {
    const int logged = g_rayLogs.load(std::memory_order_relaxed);
    if (logged >= 60) { __imp__sub_823DC650(ctx, base); return; }
    const uint32_t caller = uint32_t(ctx.lr);
    const uint32_t out = ctx.r3.u32;
    const bool fromVerdict = caller >= 0x82363860 && caller < 0x82363A38;
    if (!fromVerdict && logged >= 40) { __imp__sub_823DC650(ctx, base); return; }  // keep room for the verdict's calls
    g_rayLogs.fetch_add(1);
    // Vector registers in, before the call (the ones that look like coordinates or directions).
    char vecs[700];
    size_t used = 0;
    vecs[0] = 0;
    int shown = 0;
    auto dumpV = [&](int idx, const PPCVRegister& v) {
        bool plausible = true, any = false;
        for (int i = 0; i < 4; ++i) {
            const float f = v.f32[i];
            if (!(std::fabs(f) < 1.0e6f)) plausible = false;
            if (f != 0.0f) any = true;
        }
        if (!plausible || !any || shown >= 8 || used + 90 > sizeof(vecs)) return;
        ++shown;
        used += size_t(std::snprintf(vecs + used, sizeof(vecs) - used, " v%d(%.1f,%.1f,%.1f,%.1f)", idx, v.f32[0], v.f32[1], v.f32[2], v.f32[3]));
    };
    dumpV(0, ctx.v0); dumpV(1, ctx.v1); dumpV(2, ctx.v2); dumpV(3, ctx.v3); dumpV(4, ctx.v4); dumpV(5, ctx.v5);
    dumpV(6, ctx.v6); dumpV(7, ctx.v7); dumpV(8, ctx.v8); dumpV(9, ctx.v9); dumpV(10, ctx.v10); dumpV(11, ctx.v11);
    dumpV(12, ctx.v12); dumpV(13, ctx.v13); dumpV(62, ctx.v62); dumpV(63, ctx.v63);
    const uint32_t player = plugins::localPlayer();
    logf("[ray] call %d caller %08X r3 %08X r4 %u r5 %u r6 %u | player (%.0f, %.0f, %.0f) camera eye (%.0f, %.0f, %.0f) target (%.0f, %.0f, %.0f) | in:%s",
         logged, caller, out, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, player ? loadFloat(player + 0x70) : 0.0f, player ? loadFloat(player + 0x74) : 0.0f,
         player ? loadFloat(player + 0x78) : 0.0f, g_shownCamera[0], g_shownCamera[1], g_shownCamera[2], g_shownCamera[4], g_shownCamera[5],
         g_shownCamera[6], vecs);
    __imp__sub_823DC650(ctx, base);
    char words[700];
    size_t w = 0;
    words[0] = 0;
    if (out) {
        for (uint32_t i = 0; i < 0x80 && w + 40 < sizeof(words); i += 4) {
            const uint32_t bits = load32(out + i);
            float f;
            std::memcpy(&f, &bits, 4);
            w += size_t(std::snprintf(words + w, sizeof(words) - w, " +%02X:%s%g", i, std::fabs(f) < 1.0e6f && std::fabs(f) > 1.0e-6f ? "" : "#", std::fabs(f) < 1.0e6f && std::fabs(f) > 1.0e-6f ? double(f) : double(bits)));
        }
    }
    logf("[ray]   -> r3 %u, result buffer:%s", ctx.r3.u32 & 0xFF, words);
}

namespace {
// The plugin's own ray (see RawHit): a copy of the caller's context, a result buffer reserved on the guest stack above the callee's frame, the
// ray in v1 (start) and v2 (end). Returns whether it hit anything; `out` is the hit (position, unit normal, distance from the start, attribute).
bool rawRay(PPCContext& ctx, uint8_t* base, const float* a, const float* b, RawHit* out) {
    PPCContext rc = ctx;
    const uint32_t buf = (ctx.r1.u32 - 0x300u) & ~0xFu;   // [buf, buf + 0x100): above the callee's frame, below the caller's
    rc.r1.u64 = buf;
    for (uint32_t i = 0; i < 0x100; i += 4) store32(buf + i, 0);
    rc.r3.u64 = buf;
    rc.r4.u64 = 0;
    rc.r5.u64 = 1;
    rc.r6.u64 = 0;
    rc.v1.f32[0] = 10.0f; rc.v1.f32[1] = a[2]; rc.v1.f32[2] = a[1]; rc.v1.f32[3] = a[0];
    rc.v2.f32[0] = 10.0f; rc.v2.f32[1] = b[2]; rc.v2.f32[2] = b[1]; rc.v2.f32[3] = b[0];
    for (int i = 0; i < 4; ++i) rc.v0.f32[i] = rc.v2.f32[i] - rc.v1.f32[i];
    __imp__sub_823DC650(rc, base);
    const bool hit = (rc.r3.u32 & 0xFF) != 0;
    if (out) {
        for (int i = 0; i < 3; ++i) { out->pos[i] = hit ? loadFloat(buf + 4 * i) : b[i]; out->normal[i] = hit ? loadFloat(buf + 0x60 + 4 * i) : 0.0f; }
        out->attr = hit ? load32(buf + 0x24) : 0;
        const float dx = out->pos[0] - a[0], dy = out->pos[1] - a[1], dz = out->pos[2] - a[2];
        out->dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    }
    return hit;
}
}  // namespace

TZ_OVERRIDE(82363860) {
    // The fan only runs while the hook macro is active; other aimed items (shurikens...) keep the game's own verdict.
    if (!plugins::hookAssist() || plugins::hookPhase() == 0 || g_inHookProbe.load(std::memory_order_relaxed)) {
        __imp__sub_82363860(ctx, base);
        return;
    }
    PPCContext fan = ctx;
    if (hookFan(fan, base, ctx.r3.u32, &__imp__sub_82363860, true)) {
        ctx = fan;
        return;
    }
    __imp__sub_82363860(ctx, base);
}

// Where the hook point is on the screen, as view-space x/z and y/z. false when the camera's handedness is not
// known yet (the plugin learns it from the real movement) or the point is behind the camera.
static std::atomic<float> g_dotTx{0}, g_dotTy{0};
static std::atomic<int64_t> g_dotAt{0};
static int64_t g_frameCounter() { return int64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()); }
static bool projectHookPoint(const float* point, float& tx, float& ty) {
    const int sign = plugins::rightSign();
    if (sign == 0 || !g_haveShownCamera) return false;
    const float* eye = g_shownCamera;
    const float* target = g_shownCamera + 4;
    float f[3] = {target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]};
    const float fl = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    const float hn = std::sqrt(f[0] * f[0] + f[2] * f[2]);
    if (fl < 1.0f || hn < 1e-3f) return false;
    for (float& v : f) v /= fl;
    const float right[3] = {sign * f[2] * fl / hn, 0.0f, -sign * f[0] * fl / hn};
    float up[3] = {-f[1] * f[0], 1.0f - f[1] * f[1], -f[1] * f[2]};
    const float ul = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
    if (ul < 1e-3f) return false;
    for (float& v : up) v /= ul;
    const float v[3] = {point[0] - eye[0], point[1] - eye[1], point[2] - eye[2]};
    const float dz = v[0] * f[0] + v[1] * f[1] + v[2] * f[2];
    if (dz < 10.0f) return false;
    tx = (v[0] * right[0] + v[1] * right[1] + v[2] * right[2]) / dz;
    ty = (v[0] * up[0] + v[1] * up[1] + v[2] * up[2]) / dz;
    return true;
}

namespace {
float g_probePoint[3];
float g_probeNormal[3];
bool g_probeNormalOk = false;
std::atomic<int64_t> g_probeAtMs{0};
std::atomic<int> g_motionRequest{-1};
std::atomic<int> g_stateRequest{-1};
}  // namespace
namespace tz::plugins {
int requestState(int state) {
    if (state < 0 || state > 60) return 0;
    g_stateRequest.store(state);
    return 1;
}
int requestMotion(int motion) {
    if (motion < 0 || motion > 2000) return 0;
    g_motionRequest.store(motion);
    return 1;
}
int probedHookPoint(float* out3) {
    const int64_t at = g_probeAtMs.load();
    const int64_t now = int64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    if (!at || now - at > 400 || !out3) return 0;
    for (int i = 0; i < 3; ++i) out3[i] = g_probePoint[i];
    return 1;
}
// The wall's unit normal (toward the player) at the point the probe found, if the probe could work it out; same freshness as the point.
int probedHookNormal(float* out3) {
    const int64_t at = g_probeAtMs.load();
    const int64_t now = int64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    if (!at || now - at > 400 || !out3 || !g_probeNormalOk) return 0;
    for (int i = 0; i < 3; ++i) out3[i] = g_probeNormal[i];
    return 1;
}
// The surface of the point the marker shows: attribute word, unit normal and the hit position (same freshness as the point).
int probedHookSurface(uint32_t* attr, float* normal3, float* hit3) {
    const int64_t at = g_probeAtMs.load();
    const int64_t now = int64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    if (!at || now - at > 400 || !g_probeRay.valid) return 0;
    if (attr) *attr = g_probeRay.attr;
    for (int i = 0; i < 3; ++i) { if (normal3) normal3[i] = g_probeRay.normal[i]; if (hit3) hit3[i] = g_probeRay.hit[i]; }
    return 1;
}
bool projectWorldPoint(const float* point, float& tx, float& ty) { return projectHookPoint(point, tx, ty); }
// The lock-on dot as view-space tangents, worked out on the game's thread with the camera of that same frame (fresh for 150 ms).
bool lockDotScreen(float& tx, float& ty) {
    const int64_t at = g_dotAt.load();
    if (!at || g_frameCounter() - at > 150) return false;
    tx = g_dotTx.load(); ty = g_dotTy.load();
    return true;
}
}  // namespace tz::plugins

// Once per frame (from the camera copy): is a hook point available? Drives the on-screen marker. The search runs every
// fourth frame; the marker follows the found point on every frame.
void hookAssistProbe(PPCContext& ctx, uint8_t* base) {
    static uint32_t frame = 0;
    static bool shown = false;
    static float point[3];
    const bool enabled = plugins::hookAssist();
    if (!enabled) {
        if (shown) host::overlay::setHookMarker(false);
        shown = false;
        return;
    }
    bool changed = false;
    if (++frame % 4 == 0) {
        const uint32_t player = plugins::localPlayer();
        bool available = false;
        if (player) {
            const uint32_t state = load32(player + 0x1220);
            const bool hooking = state >= 32 && state <= 35;  // thrown, zipping, hanging, letting go
            const bool alive = loadFloat(player + 0x118C) > 0.0f;
            if (!hooking && alive && state != 36) {  // not while swimming either
                // The verdict writes the hook point into the player; a stale point would make any aimed item snap to
                // it, so the fields are saved and restored around the probe.
                uint32_t saveA[4], saveB[4];
                for (int i = 0; i < 4; ++i) { saveA[i] = load32(player + 4416 + 4 * i); saveB[i] = load32(player + 5200 + 4 * i); }
                g_inHookProbe.store(true, std::memory_order_relaxed);
                PPCContext probe = ctx;
                available = hookFan(probe, base, player, &__imp__sub_82363860, false);
                g_inHookProbe.store(false, std::memory_order_relaxed);
                if (available) {
                    for (int i = 0; i < 3; ++i) point[i] = loadFloat(player + 4416 + 4 * i);
                    for (int i = 0; i < 3; ++i) g_probePoint[i] = point[i];
                    for (int i = 0; i < 3; ++i) g_probeNormal[i] = g_fanNormal[i];
                    g_probeNormalOk = g_fanNormalOk;
                    g_probeRay = g_fanRay;
                    g_probeAtMs.store(int64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count()));
                }
                if (plugins::hookPhase() == 0)
                    for (int i = 0; i < 4; ++i) { store32(player + 4416 + 4 * i, saveA[i]); store32(player + 5200 + 4 * i, saveB[i]); }
            }
        }
        // A short hold: a probe that misses for a moment (a column of the scan between two walls) does not blink the marker.
        static int64_t lastFoundMs = 0;
        const int64_t nowMs = int64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
        if (available) lastFoundMs = nowMs;
        const bool display = available || (shown && nowMs - lastFoundMs < 250);
        changed = display != shown;
        shown = display;
    }
    if (shown) {
        float tx = 0, ty = 0;
        const bool has = projectHookPoint(point, tx, ty);
        const bool onScreen = has && std::fabs(tx) < 0.4452869f * 1.7778f * std::max(0.5f, host::wideFactor()) && std::fabs(ty) < 0.4452869f;
        static const bool trace = traceEnabled("hook");
        static int traceFrames = 0;
        if (trace && ++traceFrames % 30 == 0) {
            const uint32_t pl = plugins::localPlayer();
            logf("[hook] point (%.0f, %.0f, %.0f) eye (%.0f, %.0f, %.0f) target (%.0f, %.0f, %.0f) player (%.0f, %.0f, %.0f) "
                 "side %d -> screen %s tan (%.3f, %.3f)", point[0], point[1], point[2], g_shownCamera[0], g_shownCamera[1],
                 g_shownCamera[2], g_shownCamera[4], g_shownCamera[5], g_shownCamera[6], pl ? loadFloat(pl + 0x70) : 0.0f,
                 pl ? loadFloat(pl + 0x74) : 0.0f, pl ? loadFloat(pl + 0x78) : 0.0f, plugins::rightSign(), has ? "yes" : "no", tx, ty);
        }
        {   // how far the point is, and how far the hook reaches (the plugin scales the game's squared reach constant)
            const uint32_t pl = plugins::localPlayer();
            const float reach2 = loadFloat(0x820242BC);
            float dist = -1.0f;
            if (pl) {
                const float ex = point[0] - loadFloat(pl + 0x70), ey = point[1] - (loadFloat(pl + 0x74) + 120.0f), ez = point[2] - loadFloat(pl + 0x78);
                dist = std::sqrt(ex * ex + ey * ey + ez * ez);
            }
            float reach = reach2 > 1.0e4f && reach2 < 1.0e8f ? std::sqrt(reach2) : 0.0f;
            {   // the plugin's own distance limit (ban radius -2) is the reach the marker's size follows
                float lim[96];
                const int nl = plugins::hookBans(lim, 24);
                for (int li = 0; li < nl; ++li)
                    if (lim[li * 4 + 3] < -1.5f && lim[li * 4] > 100.0f && (reach <= 0.0f || lim[li * 4] < reach)) reach = lim[li * 4];
            }
            host::overlay::setHookMarkerRange(dist, reach);
        }
        host::overlay::setHookMarker(!has || onScreen, has, tx, ty);  // not drawn while the point is out of view
    } else if (changed) {
        host::overlay::setHookMarker(false);
    }
}

TZ_OVERRIDE(823E1328) {
    static const bool off = traceEnabled("nocamlerp");
    if (!off && uint32_t(ctx.lr) == 0x823E0D3C) {  // the per-frame camera copy (r31: the camera)
        const uint32_t camera = ctx.r31.u32;
        const auto it = g_cameraSteps.find(camera);
        float now[8];
        if (it != g_cameraSteps.end() && !it->second.shown &&
            (readCamera(camera, now), std::memcmp(now, it->second.current, sizeof(now)) == 0)) {
            CameraSteps& steps = it->second;
            float shown[8];
            for (int i = 0; i < 8; ++i) shown[i] = steps.previous[i] + (steps.current[i] - steps.previous[i]) * steps.fraction;
            plugins::noteGameCamera(shown, shown + 4);
            plugins::adjustCamera(shown, shown + 4);  // plugins (Shinobi Combat): shoulder camera
            {   // While the hook is aimed or thrown the view looks along the fan direction that found the point,
                // so the game's own throw (which follows the view) goes to the marked wall or ledge.
                const uint32_t pl = plugins::localPlayer();
                const uint32_t st = pl ? load32(pl + 0x1220) : 0;
                const int64_t nowMs = int64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count());
                const int phase = plugins::hookPhase();  // 2 = the macro is firing, 3 = waiting for the throw
                // Only while the throw is on its way: steering the camera in a hand-held first-person aim locked it.
                if (plugins::hookAssist() && g_hookAimAtMs && nowMs - g_hookAimAtMs < 900 && (st == 34 || phase == 2 || phase == 3)) {
                    const float dx = shown[4] - shown[0], dy = shown[5] - shown[1], dz = shown[6] - shown[2];
                    const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
                    if (len > 1.0f)
                        for (int i = 0; i < 3; ++i) shown[4 + i] = shown[i] + g_hookAimDir[i] * len;
                }
            }
            std::memcpy(g_shownCamera, shown, sizeof(shown));
            g_haveShownCamera = true;
            {   // The lock-on dot: the target and the camera read at the same moment, on the game's thread, so the dot does not lag.
                float w[3], tx = 0, ty = 0;
                if (plugins::lockDot(w) && projectHookPoint(w, tx, ty)) { g_dotTx.store(tx); g_dotTy.store(ty); g_dotAt.store(g_frameCounter()); }
                else g_dotAt.store(0);
            }
            hookAssistProbe(ctx, base);
            {   // A motion the plugin asked for: the game's own animation call, made on the game's thread.
                const int newState = g_stateRequest.exchange(-1);
                if (newState >= 0) {
                    const uint32_t player = plugins::localPlayer();
                    PPCFunc* setState = player ? PPC_LOOKUP_FUNC(base, 0x822CAA18) : nullptr;
                    if (setState) {
                        PPCContext call = ctx;
                        call.r1.u64 = (call.r1.u64 - 0x200) & ~uint64_t(15);
                        call.r3.u64 = player;
                        call.r4.u64 = uint64_t(newState);
                        setState(call, base);
                    }
                }
                const int motion = g_motionRequest.exchange(-1);
                const uint32_t pl = motion >= 0 ? plugins::localPlayer() : 0;
                PPCFunc* play = pl ? PPC_LOOKUP_FUNC(base, 0x822CBAF8) : nullptr;
                if (play) {
                    PPCContext call = ctx;
                    call.r1.u64 = (call.r1.u64 - 0x200) & ~uint64_t(15);
                    call.r3.u64 = pl;
                    call.r4.u64 = uint64_t(motion);
                    call.r5.u64 = 0;
                    call.r6.u64 = 0;
                    call.r7.u64 = 0;
                    call.r8.u64 = 0;
                    {   // which player.m motion that logical id is for this equipment set (for authoring animations)
                        const uint32_t set = load32(pl + 0xE1C) & 0xFFFF;  // halfword at +0xE1E
                        const uint32_t table = load32(pl + 0x1240);
                        const uint32_t entry = load32(table + (uint32_t(motion) * 2 + set) * 4);
                        logf("[motion] logical %d -> player.m motion %u (second %u), set %u", motion, entry >> 16, entry & 0xFFFF, set);
                    }
                    call.f1.f64 = 2.0;  // the blend the hook's own code passes
                    play(call, base);
                }
            }
            writeCamera(camera, shown);  // the copy stores these after this call
            steps.shown = true;
            setVector(ctx.v1, shown);      // eye
            setVector(ctx.v2, shown + 4);  // target
        }
    }
    __imp__sub_823E1328(ctx, base);
}

// Frame time (sub_822929D0 stores milliseconds per frame at 0x82B57824). Effect code
// rounds it to whole 30 Hz ticks, int(ms * 0.03 + 0.5), which is 0 at 120 fps (water
// ripples never expired), or to whole milliseconds. The midasm hooks in config/tenchuz.toml
// give those sites carried whole values whose running sum follows real time.
namespace {
std::atomic<float> g_quantizedStep{0.0f};
std::atomic<float> g_ticks30{0.0f};
}
TZ_OVERRIDE(822929D0) {
    __imp__sub_822929D0(ctx, base);
    static double carry = 0.0;
    uint32_t bits = load32(0x82B57824);
    float step;
    std::memcpy(&step, &bits, 4);
    carry += step;
    const double whole = std::floor(carry);
    carry -= whole;
    g_quantizedStep.store(float(whole), std::memory_order_relaxed);
    // 30 Hz ticks for sites computing int(ms * 0.03 + 0.5): carried so that the ticks
    // follow real time at any rate (1 per frame at 30 fps as before; 0,0,0,1... at 120).
    static double ticks = 0.0;
    ticks += step * 0.03;
    const double tickCount = std::floor(ticks + 0.5);
    ticks -= tickCount;
    g_ticks30.store(float(tickCount), std::memory_order_relaxed);
}

// Before the fctiwz of int(ms * 0.03 + 0.5): the carried tick count (+0.25 truncates to it).
void FrameTicks30MidAsmHook(PPCRegister& f0) {
    static const bool off = traceEnabled("noquantstep");
    if (!off) f0.f64 = g_ticks30.load(std::memory_order_relaxed) + 0.25;
}
TZ_MIDASM_HOOK1(FrameTicks30MidAsmHook);

// After loads of the frame time that are truncated to whole milliseconds.
void QuantizedFrameStepMidAsmHook(PPCRegister& f0) {
    static const bool off = traceEnabled("noquantstep");
    if (!off) f0.f64 = g_quantizedStep.load(std::memory_order_relaxed);
}
TZ_MIDASM_HOOK1(QuantizedFrameStepMidAsmHook);

// HUD indicator (sub_822BE208). Its fade rates are computed once from the tick count
// (64 or 32 per tick) and then applied every frame; with ticks they would latch 0 on
// most frames above 30 fps. These give the per-frame rate for the real frame time
// instead (16 and 8 at 120 fps; 64 and 32 at 30 fps as before).
namespace {
float frameMilliseconds() {
    const uint32_t bits = load32(0x82B57824);
    float ms;
    std::memcpy(&ms, &bits, 4);
    return ms;
}
}  // namespace

void IndicatorFadeInRateMidAsmHook(PPCRegister& r11) {
    r11.u64 = uint64_t((std::max)(1, int(64.0f * frameMilliseconds() * 0.03f + 0.5f)));
}
TZ_MIDASM_HOOK1(IndicatorFadeInRateMidAsmHook);

void IndicatorFadeOutRateMidAsmHook(PPCRegister& r9) {
    r9.u64 = uint64_t((std::max)(1, int(32.0f * frameMilliseconds() * 0.03f + 0.5f)));
}
TZ_MIDASM_HOOK1(IndicatorFadeOutRateMidAsmHook);

// The display timer (+288) is pinned at 150 while the indicator fades out; a frame that
// adds no tick must not drop back to the "not expired" branch (which restores alpha).
void IndicatorHoldMidAsmHook(PPCRegister& r11, PPCRegister& r29) {
    if (r29.s32 == 0 && r11.s32 == 150) r11.s64 = 151;
}
TZ_MIDASM_HOOK2(IndicatorHoldMidAsmHook);

// Wave water (sub_823C30E8, type 1): each wave's phase advances by a constant per
// frame (the type 2 water beside it uses the frame time). Scaled to the real frame
// time so the waves keep their 30 fps speed (unchanged at 30 fps).
void WavePhaseStepMidAsmHook(PPCRegister& f0) {
    f0.f64 *= frameMilliseconds() * 0.03;
}
TZ_MIDASM_HOOK1(WavePhaseStepMidAsmHook);

// Stage texture atlas (including the water caustics on mission 1's walls).
// f2 is already elapsed time in 30 Hz ticks, but the original zero-delay branch
// advances once per call, even when only a fraction of a tick has passed.
TZ_OVERRIDE(823A0AB0) {
    if (ctx.f1.f64 != 0.0 || ctx.r5.s32 <= 0)
        return __imp__sub_823A0AB0(ctx, base);
    const uint32_t material = ctx.r3.u32;
    uint32_t bits = load32(material + 0x130);
    float fraction;
    std::memcpy(&fraction, &bits, sizeof(fraction));
    uint32_t frame = load32(material + 0x134);
    const uint32_t count = ctx.r5.u32;
    const bool advance = host::advanceFrameAtlas(fraction, frame, ctx.f2.f64, count);
    if (advance) {
        // Use the original atlas UV calculation, including its row layout.
        store32(material + 0x134, frame ? frame - 1 : count - 1);
        store32(material + 0x130, 0);
        ctx.f2.f64 = 1.0;
        __imp__sub_823A0AB0(ctx, base);
    }
    std::memcpy(&bits, &fraction, sizeof(bits));
    store32(material + 0x130, bits);
}

// In-engine cutscene player: the event script advances a 16-bit frame at +0x22
// (822733E4), and the camera advances its frame at +0x1968 (82273494). Events use
// exact frame equality, so keep the whole scene at its authored rate rather than
// skipping script frames or changing just the camera. The hold expires when the
// player stops being called, restoring the selected gameplay limit.
TZ_OVERRIDE(82273428) {
    const uint32_t player = ctx.r3.u32;
    if (player && load32(player + 0xC) && memory->host(player + 8)[0] == 0)
        host::noteCutsceneFrame();
    __imp__sub_82273428(ctx, base);
}

// Front end (title screen, load prompt, main menu): the game mode's per-frame
// callbacks (task at the head of the scheduler, +24/+28). Their animations (the
// flashing "Press Start", the burning Z) advance per frame, so presents are held to
// 30 fps while they run (host::activeFrameRateLimit).
#define TZ_FRONT_END(address) \
    TZ_OVERRIDE(address) { \
        host::noteFrontEndFrame(); \
        __imp__sub_##address(ctx, base); \
    }
TZ_FRONT_END(822A5CB8)  // title screen
TZ_FRONT_END(822A2370)
TZ_FRONT_END(822A2CC0)  // "Load game?"
TZ_FRONT_END(822A55B8)  // main menu
TZ_FRONT_END(822A24B8)
