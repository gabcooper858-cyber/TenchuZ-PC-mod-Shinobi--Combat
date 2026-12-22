#include "motion_info.h"
#include "kernel.h"
#include "mod_manager.h"
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

namespace tz::motioninfo {
namespace {

constexpr size_t kBones = 28;
constexpr float kTicksPerSecond = 160.0f * 30.0f;  // 160 ticks per frame, 30 frames per second

std::mutex g_mutex;
bool g_tried = false;
std::vector<float> g_seconds;

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint16_t be16(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }

// Walks the motions of player.m (the same layout tools/make_hook_motion.py walks) and keeps each one's length.
void load() {
    const auto game = mods::gameAccess();
    std::vector<uint8_t> d;
    if (!game.read) return;
    if (!game.read("DATA/MOTION/player.m", d) && !game.read("data/motion/player.m", d)) {
        logf("[motion-info] player.m not found on the disc");
        return;
    }
    if (d.size() < 8 || std::memcmp(d.data(), "mOT\0", 4) != 0 || be16(&d[6]) != kBones) {
        logf("[motion-info] player.m has an unexpected layout");
        return;
    }
    const size_t count = be16(&d[4]);
    size_t off = 8;
    std::vector<float> out;
    out.reserve(count);
    for (size_t m = 0; m < count; ++m) {
        if (off + 8 > d.size()) break;
        const uint32_t bits = be32(&d[off]);
        float length;
        std::memcpy(&length, &bits, 4);
        out.push_back(length / kTicksPerSecond);
        off += 8;
        bool ok = true;
        for (size_t b = 0; b < kBones && ok; ++b) {
            if (off + 4 > d.size()) { ok = false; break; }
            off += 4 + size_t(be16(&d[off])) * 20 + size_t(be16(&d[off + 2])) * 16;
        }
        if (!ok) break;
    }
    g_seconds = std::move(out);
    logf("[motion-info] player.m: %u motion lengths read", unsigned(g_seconds.size()));
}

}  // namespace

float seconds(int motion) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_tried) { g_tried = true; load(); }
    if (motion < 0 || size_t(motion) >= g_seconds.size()) return 0.0f;
    const float s = g_seconds[size_t(motion)];
    return s > 0.02f && s < 20.0f ? s : 0.0f;
}

}  // namespace tz::motioninfo
