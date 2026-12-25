#include "kernel/plugins.h"
#include "net/session.h"

#include "host/settings.h"
#include "kernel/cheats.h"
#include "kernel/kernel.h"
#include "kernel/local_player.h"
#include "kernel/motion_info.h"
#include "kernel/plugin_api.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#ifndef _WIN32
#include <dlfcn.h>
#endif

namespace tz::plugins {
namespace {

std::vector<TzPluginHooks> g_plugins;
std::once_flag g_loaded;
std::string g_modsDir;

int apiCheatEnabled(const char* id) {
    const int index = cheats::find(id ? id : "");
    return index >= 0 && cheats::enabled(index) ? 1 : 0;
}
void apiLog(const char* line) { logf("[plugin] %s", line ? line : ""); }
int apiTrace(const char* category) { return category && traceEnabled(category) ? 1 : 0; }

std::filesystem::path executableFolder() {
#ifdef _WIN32
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return std::filesystem::path(path).parent_path();
#else
    std::error_code ec;
    return std::filesystem::read_symlink("/proc/self/exe", ec).parent_path();
#endif
}

void loadOne(const std::filesystem::path& file, const TzPluginApi& api) {
#ifdef _WIN32
    HMODULE module = LoadLibraryW(file.wstring().c_str());
    auto init = module ? reinterpret_cast<int (*)(const TzPluginApi*, TzPluginHooks*)>(GetProcAddress(module, "TzPluginInit"))
                       : nullptr;
#else
    void* module = dlopen(file.string().c_str(), RTLD_NOW | RTLD_LOCAL);
    auto init = module ? reinterpret_cast<int (*)(const TzPluginApi*, TzPluginHooks*)>(dlsym(module, "TzPluginInit")) : nullptr;
#endif
    const std::string name = file.filename().string();
    if (!module) {
        logf("[plugins] %s: could not be loaded", name.c_str());
        return;
    }
    if (!init) {
        logf("[plugins] %s: no TzPluginInit export, skipped", name.c_str());
        return;
    }
    TzPluginHooks hooks{};
    hooks.version = TZ_PLUGIN_API_VERSION;
    hooks.size = sizeof(hooks);
    const int result = init(&api, &hooks);
    if (result != 0 || hooks.version != TZ_PLUGIN_API_VERSION) {
        logf("[plugins] %s: refused to start (code %d, hooks version %u, game version %u)", name.c_str(), result,
             hooks.version, unsigned(TZ_PLUGIN_API_VERSION));
        return;
    }
    logf("[plugins] %s loaded (%s)", name.c_str(), hooks.name ? hooks.name : "unnamed");
    g_plugins.push_back(hooks);
}

void loadAll() {
    static TzPluginApi api{};
    api.version = TZ_PLUGIN_API_VERSION;
    api.size = sizeof(api);
    api.load32 = &tz::load32;
    api.store32 = &tz::store32;
    api.log = &apiLog;
    api.traceEnabled = &apiTrace;
    api.cheatEnabled = &apiCheatEnabled;
    api.hookPoint = &plugins::probedHookPoint;
    api.playMotion = &plugins::requestMotion;
    api.setState = &plugins::requestState;
    api.motionSeconds = &plugins::motionSeconds;
    api.hookNormal = &plugins::probedHookNormal;
    api.hookSurface = &plugins::probedHookSurface;
    api.localPlayer = &plugins::localPlayer;
    api.netPlay = +[]() -> int { return 0; };  // TEMPORARY: net::playActive() is missing (imports_net.cpp, net/session.h)
    g_modsDir = host::modsDirectory().string();
    api.modsDirUtf8 = g_modsDir.c_str();

    std::vector<std::filesystem::path> files;
#ifdef _WIN32
    const char* extension = ".dll";
#else
    const char* extension = ".so";
#endif
    for (const auto& folder : {executableFolder() / "plugins", host::modsDirectory() / "plugins"}) {
        std::error_code ec;
        for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
            if (it->is_regular_file(ec) && it->path().extension() == extension) files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());
    files.erase(std::unique(files.begin(), files.end()), files.end());
    for (const auto& file : files) loadOne(file, api);
}

const std::vector<TzPluginHooks>& all() {
    std::call_once(g_loaded, loadAll);
    return g_plugins;
}

localplayer::State g_local;              // written by the camera (game thread) only
std::atomic<uint32_t> g_localChosen{0};  // read from any thread

}  // namespace

uint32_t localPlayer() {
    localplayer::State s;
    s.chosen = g_localChosen.load(std::memory_order_relaxed);
    return localplayer::get([](uint32_t a) { return tz::load32(a); }, s);
}
void noteGameCamera(const float* eye, const float* target) {
    const auto load = [](uint32_t a) { return tz::load32(a); };
    const bool changed = localplayer::noteCamera(load, g_local, eye, target);
    g_localChosen.store(g_local.chosen, std::memory_order_relaxed);
    if (changed) logf("[players] local character is %08X (global %08X), by the camera", g_local.chosen, tz::load32(localplayer::kGlobal));
}

void applyFrame() {
    for (const auto& p : all())
        if (p.applyFrame) p.applyFrame();
}
void noteInput(uint8_t leftTrigger) {
    for (const auto& p : all())
        if (p.noteInput) p.noteInput(leftTrigger);
}
void adjustDamage(uint32_t target, uint32_t attacker, double& damage) {
    for (const auto& p : all())
        if (p.adjustDamage) p.adjustDamage(target, attacker, &damage);
}
double adjustGuardGauge(uint32_t character, double gauge) {
    for (const auto& p : all())
        if (p.adjustGuardGauge) gauge = p.adjustGuardGauge(character, gauge);
    return gauge;
}
float runSpeedScale() {
    float scale = 1.0f;
    for (const auto& p : all())
        if (p.runSpeedScale) scale *= p.runSpeedScale();
    return scale;
}
double landingStaggerHeight(double original) {
    double height = original;
    for (const auto& p : all())
        if (p.landingStaggerHeight) height = p.landingStaggerHeight(height);
    return height;
}
double grappleRayLength(double original) {
    double length = original;
    for (const auto& p : all())
        if (p.grappleRayLength) length = p.grappleRayLength(length);
    return length;
}
int postureHud(float* player, float* enemy) {
    int flags = 0;
    for (const auto& p : all())
        if (p.postureHud) flags |= p.postureHud(player, enemy);
    return flags;
}
int postureEnemies(TzPostureEnemy* out, int max) {
    int n = 0;
    for (const auto& p : all())
        if (p.postureEnemies && n < max) n += p.postureEnemies(out + n, max - n);
    return n;
}
int hookPhase() {
    for (const auto& p : all())
        if (p.hookPhase) if (int v = p.hookPhase()) return v;
    return 0;
}
int rightSign() {
    for (const auto& p : all())
        if (p.rightSign) if (int v = p.rightSign()) return v;
    return 0;
}
bool hookAssist() {
    for (const auto& p : all())
        if (p.hookAssist && p.hookAssist()) return true;
    return false;
}
bool hookPathCheck() {
    for (const auto& p : all())
        if (p.hookAssist && (p.hookAssist() & 2)) return true;
    return false;
}
bool hookEdgeMode() {
    for (const auto& p : all())
        if (p.hookAssist && (p.hookAssist() & 8)) return true;
    return false;
}
bool hookPlaneCheck() {
    for (const auto& p : all())
        if (p.hookAssist && (p.hookAssist() & 4)) return true;
    return false;
}
int hookRules(float* maxNormalY, uint32_t* attrs, int max) {
    *maxNormalY = 1.0f;
    for (const auto& p : all())
        if (p.hookRules) return p.hookRules(maxNormalY, attrs, max);
    return 0;
}
int hookBans(float* out, int max) {
    for (const auto& p : all())
        if (p.hookBans) return p.hookBans(out, max);
    return 0;
}
int lockDot(float* xyz) {
    for (const auto& p : all())
        if (p.lockDot && p.lockDot(xyz)) return 1;
    return 0;
}
float motionSeconds(int motion) { return motioninfo::seconds(motion); }
void adjustCamera(float* eye, float* target) {
    for (const auto& p : all())
        if (p.adjustCamera) p.adjustCamera(eye, target);
}
void filterPad(TzPad& pad) {
    for (const auto& p : all())
        if (p.filterPad) p.filterPad(&pad);
}

}  // namespace tz::plugins
