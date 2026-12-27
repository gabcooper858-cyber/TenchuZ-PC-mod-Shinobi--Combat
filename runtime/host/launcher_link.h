#pragma once
// "Back to Recomp Hub" (the launcher that starts the game): this repository has no launcher, so the link is never available and the menu
// and the options do not show the button. Header-only on purpose (no CMake change). If a real host/launcher_link.h/.cpp comes with a merge
// of the upstream project, delete this file and use that one.
namespace launcher_link {

inline bool available() { return false; }  // true when the game was started from the launcher and can go back to it
inline bool open() { return false; }       // starts the launcher again; true when it did (the caller then exits the game)

}  // namespace launcher_link
