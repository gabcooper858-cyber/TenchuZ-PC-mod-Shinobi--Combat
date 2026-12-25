#pragma once
// Which actor is the character of THIS machine. The game's global *0x82B58A58 is assumed by the mod to be it, which holds with one
// player; in a network game it may be the other player's actor (report: only the host could use the mod). The game's follow camera
// always follows the local character, so with two or more player actors the one under the camera's target wins.
// Header-only and free of game calls, so it can be tested on its own: load32(address) reads a guest word.
#include <cmath>
#include <cstdint>
#include <cstring>

namespace tz::localplayer {

constexpr uint32_t kGlobal = 0x82B58A58, kList = 0x82B57930, kCount = 0x82B58E6C, kVtable = 0x82023BC0;
constexpr int kFrames = 15;        // camera frames in a row before the choice changes
constexpr float kMargin = 40.0f;   // and the other actor must be this much closer (players standing side by side)

struct State {
    uint32_t chosen = 0;   // 0: use the game's global
    uint32_t pending = 0;
    int frames = 0;
};

template <class Load> float loadF(const Load& load32, uint32_t a) {
    const uint32_t bits = load32(a);
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

// The global (when valid) plus every player-type actor of the list. Returns how many.
template <class Load> int candidates(const Load& load32, uint32_t* out, int max) {
    int n = 0;
    const uint32_t g = load32(kGlobal);
    if (g && load32(g) == kVtable && n < max) out[n++] = g;
    uint32_t count = load32(kCount);
    if (count > 64) count = 64;
    for (uint32_t i = 0; i < count && n < max; ++i) {
        const uint32_t e = load32(kList + 4 * i);
        if (!e || e == g || !(load32(e + 0xA0) & 0x1000)) continue;
        out[n++] = e;
    }
    return n;
}

// The local character, or 0 when there is none. With one player actor this is exactly the old behaviour (the global).
template <class Load> uint32_t get(const Load& load32, const State& s) {
    uint32_t list[8];
    const int n = candidates(load32, list, 8);
    if (n >= 2)
        for (int i = 0; i < n; ++i)
            if (list[i] == s.chosen) return s.chosen;
    return n ? list[0] : 0;  // list[0] is the global whenever the global is valid
}

// The game's own camera (before any mod moves it), once per frame. Returns true when the choice changed.
template <class Load> bool noteCamera(const Load& load32, State& s, const float* eye, const float* target) {
    uint32_t list[8];
    const int n = candidates(load32, list, 8);
    if (n < 2) { s = State{}; return false; }
    const float ex = eye[0] - target[0], ey = eye[1] - target[1], ez = eye[2] - target[2];
    const float away = std::sqrt(ex * ex + ey * ey + ez * ez);
    if (!(away > 100.0f && away < 1000.0f)) { s.frames = 0; return false; }  // not a follow camera (first person, cutscene)
    const uint32_t current = get(load32, s);
    uint32_t best = 0;
    float bestD = 300.0f, currentD = 1.0e9f;
    for (int i = 0; i < n; ++i) {
        const float dx = loadF(load32, list[i] + 0x70) - target[0], dz = loadF(load32, list[i] + 0x78) - target[2];
        const float dy = loadF(load32, list[i] + 0x74) - target[1];
        const float d = std::sqrt(dx * dx + dz * dz);
        if (!(std::fabs(dy) < 400.0f)) continue;
        if (list[i] == current) currentD = d;
        if (d < bestD) { bestD = d; best = list[i]; }
    }
    if (!best || best == current || !(bestD + kMargin < currentD)) { s.frames = 0; return false; }
    if (best != s.pending) { s.pending = best; s.frames = 0; }
    if (++s.frames < kFrames) return false;
    s.chosen = best;
    s.frames = 0;
    return true;
}

}  // namespace tz::localplayer
