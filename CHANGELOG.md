# Changelog

The newest entry is on top. Every build's release notes are made from the newest entry plus the commit messages since the previous release
(`tools/release_notes.py`), and CI refuses a build whose CHANGELOG.md has no entry with bullet points (`tools/preflight.py`).
Older history, with the reasoning: `docs/COMBAT_MOD.md`.

## v63 (build fix and build safety)
- Fix: the Windows build of v62 failed with `'host/launcher_link.h' file not found` (`overlay.cpp`, `recomp_options.cpp`). v62's `overlay.cpp` and
  `recomp_options.cpp` came from a newer base than this repository and include `host/launcher_link.h` and `host/menu_look.h`, which the repository
  does not have. Both headers are now in the package as small header-only stand-ins: no "Open Launcher" button (there is no launcher here) and the
  menu keeps the system font, no disc logo, and the palette this fork's menu has always had. If you merge the upstream project later, delete the two
  stand-ins and take the real files (with their `.cpp`).
- Fix: `ImGuiCol_NavCursor` only exists from ImGui 1.91.4; older versions get `ImGuiCol_NavHighlight` (same ring) so the menu builds with either.
- New: `tools/preflight.py` runs first in the Windows job (seconds) and lists every problem at once: project includes with no file, CMake sources that
  do not exist (and runtime sources CMake does not build), plugin/runtime API members that do not exist, a missing or empty changelog entry.
- New: `tools/check_patch.py`, the check a package gets before it is handed over (new includes without a file, headers that lost fields).
- New: release notes with the changelog and the commit messages for every build (automatic and tagged), and `repo-files.txt` (the repository's file
  list) attached to each release, to build the next package against.
- New: `docs/RELEASE_CHECKLIST.md`, the rules every package follows.

## v62 / v61 (button prompts per device)
- With `[input] button_prompts = auto` the prompts follow the last device used: controller (Xbox / PlayStation / Nintendo) or keyboard and mouse; a
  switch is accepted at most every 1.2 s. New style `keyboard`: each prompt becomes the key bound to that button.
- v62 rebuilt v61 on the current files (v61 erased newer settings fields and broke the build).

## v60 (package fix)
- v59's compile error (`playActive` missing in `tz::net`) came from an incomplete package: `imports_net.cpp` and `net/session.h` are in it now.

## v59 (hot fix)
- Hook marker and hook reach limited to `hook_marker_range` (800 units from the chest by default).
- Ground hook: the zip state (35) is requested after the throw animation instead of waiting about 2 s (`hook_native_force`).
- Aim zoom: the view is only translated, not rotated, so shuriken and arrows go where the aim points (the target had stayed 100 units ahead of the head).
- Door peek: no-door probe 260 ms (was 500), cancel press 140 ms (was 200).

## v54 - v58
- v54: the hook marker is judged by edges (geometry, rays of the plugin's own) instead of attribute/sphere/height lists.
- v55 - v58: multiplayer study, the mod acts on this machine's character only, safe mode on the network (`net_safe`).
