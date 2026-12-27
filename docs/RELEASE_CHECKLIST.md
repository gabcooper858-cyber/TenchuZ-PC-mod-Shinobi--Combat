# Release checklist

For whoever makes a package (a zip of changed files) for this repository, person or AI. The CI builds on Windows; ninja stops at the first error, so a
build that fails costs one full run per mistake. These rules keep the mistakes out.

## Before a package is handed over
1. **Build it on the repository's files, not on another copy.** Ask for `repo-files.txt` (attached to every release; or `git ls-files > repo-files.txt`)
   and for the current copy of every file the package changes. A file taken from a newer or older base brings includes, fields and functions the
   repository does not have (v59: files left out; v61: an old `settings.h`; v62: headers of a newer base).
2. **Every new file goes in the package** (`.h`, `.cpp`), and a new `.cpp` is added to `CMakeLists.txt`.
3. **Run the checks** (both take seconds):
   - `python tools/check_patch.py NEW.zip --base PREVIOUS.zip_or_checkout --known repo-files.txt`: new includes without a file, headers that lost fields.
   - `python tools/preflight.py` on the repository with the package applied: the same checks CI runs first.
4. **Syntax-check what can be**: `clang++ -std=c++20 -fsyntax-only -Wall -Wextra -I runtime plugins/combat/combat_plugin.cpp`. The runtime files only compile
   on Windows; say so in the notes instead of claiming they were tested.
5. **Add the entry to `CHANGELOG.md`** (newest on top, `## vNN (title)` and bullet points): it becomes the release notes. CI fails without it.
6. Say what changed in `runtime/` (the player then deletes `%APPDATA%\TenchuZRecomp\tenchu_game.dll`) and what was not tested in the game.

## What CI does
- `tools/preflight.py` first, in the Windows job: missing project includes, CMake sources that do not exist, runtime sources CMake does not build
  (warning), plugin API members that do not exist, plugin/runtime calls that `plugins.h` does not declare, a missing changelog entry. Errors appear as
  annotations on the file and line.
- Then the build, the package and the checks that were already there.
- The release gets notes made from `CHANGELOG.md` (newest entry) and the commit messages, and `repo-files.txt`.

## When a build fails anyway
Copy the first `error:` line and the lines around it (the log shows `FAILED:` and the compiler's message). A missing header is almost always a package that
does not carry its files or was made on another base; a field or function that does not exist is a file taken from another base.
