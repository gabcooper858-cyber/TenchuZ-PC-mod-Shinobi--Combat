# Plugins

A plugin is a DLL in `plugins/` next to `TenchuZ.exe` (or in `mods/plugins/`). The game loads every DLL
there at the first frame and logs it (`[plugins] ShinobiCombat.dll loaded (Shinobi Combat)` in
`TenchuZ.log`). Installing one means copying the file; removing it means deleting the file. Nothing
on your disc or in your saves changes.

## Installing Shinobi Combat

1. Use a release (or CI build) of the game that includes the plugin loader (this change).
2. Make sure `plugins/ShinobiCombat.dll` sits next to `TenchuZ.exe` (the package already carries it).
3. Start the game once: `mods/combat.ini` is created with every setting commented. Edit it and restart.
4. To disable: set `enabled = false` in `combat.ini`, or delete the DLL.

Later versions of the plugin are just a new `ShinobiCombat.dll` dropped over the old one.

## What a plugin can do (API version 1)

`runtime/kernel/plugin_api.h` is the whole contract (plain C, any compiler). The DLL exports
`int TzPluginInit(const TzPluginApi*, TzPluginHooks*)`. The game offers memory access (`load32`, `store32`
on Xbox 360 addresses), logging, trace flags, cheat state and the mods folder, and calls these hooks:

| Hook | When |
| --- | --- |
| `applyFrame` | once a frame |
| `noteInput` | each poll of player 1's pad (left trigger = guard) |
| `adjustDamage` | every hit, before it is applied (damage routine `sub_822D8C20`) |
| `adjustGuardGauge` | after a blocked hit (guard gauge test in `sub_822DDF68`) |
| `runSpeedScale` | the player's top run speed |
| `landingStaggerHeight` | the fall height that staggers a landing |

Plugins can also poke game memory every frame (constants, character fields), which is how Shinobi Combat
changes jump height and gravity. Hooking a game function that has no hook above needs a change to the
game module (`config/overrides.txt`) and a new release; then the new hook is added to the API.

Source of the first plugin: `plugins/combat/combat_plugin.cpp`. See `docs/COMBAT_MOD.md` for its settings.
Build it with the rest of the game on Windows (`tools/build.ps1 -SkipRecomp`): the DLL lands in `build/windows-clang/plugins`.
