#!/usr/bin/env python3
"""The check a package gets BEFORE it is handed over (zip or folder), against the package or the repository state it was made from.

Every build that failed after a package had one of these causes:
  - a source includes a header that is neither in the package nor in the base (v62: host/launcher_link.h, host/menu_look.h);
  - a package carried an OLD copy of a file and erased fields the current one had (v61: settings.h lost lightSources, consoleGamma, cheats, ...);
  - a package left out the files that define what the others use (v59: imports_net.cpp / net/session.h for net::playActive).

Usage:  python tools/check_patch.py NEW [--base BASE] [--known FILE] [--strict]
  NEW, BASE   a .zip or a folder. BASE = the previous package (or a checkout of the repository); without it only the includes are checked.
  --known     a text file: repository paths that exist although neither NEW nor BASE has them
Exit status 1 on an error (--strict: on a warning too).
"""
import argparse
import os
import re
import sys
import zipfile

EXTERNAL = re.compile(r'^(imgui|backends/|SDL3?/|SDL3|libav|libsw|simde/|ppc_|xenon|stb_|miniaudio|d3d|dxgi|vulkan/|vk_|glslang|zstd|zlib|lz4|fmt/|spdlog/|nlohmann/)', re.I)
SOURCE_EXT = ('.cpp', '.cc', '.c', '.h', '.hpp', '.inl')


def load(path):
    files = {}
    if path.endswith('.zip'):
        with zipfile.ZipFile(path) as z:
            for n in z.namelist():
                if not n.endswith('/'):
                    files[n.replace('\\', '/')] = z.read(n)
    else:
        for r, dirs, fs in os.walk(path):
            dirs[:] = [d for d in dirs if d not in ('.git', 'build', 'dist')]
            for f in fs:
                p = os.path.join(r, f)
                files[os.path.relpath(p, path).replace('\\', '/')] = open(p, 'rb').read()
    return files


def text(b):
    return b.decode('utf-8', errors='replace')


def includes(src):
    return set(re.findall(r'^\s*#\s*include\s+"([^"]+)"', src, re.M))


def members(src):
    """Identifiers that look like declared fields / functions in a header."""
    src = re.sub(r'//[^\n]*|/\*.*?\*/', '', src, flags=re.S)
    return set(re.findall(r'\b([A-Za-z_]\w*)\s*(?:\[[^\]]*\])?\s*(?:=[^;{}]*)?;', src)) | set(re.findall(r'\b([A-Za-z_]\w*)\s*\(', src))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('new')
    ap.add_argument('--base')
    ap.add_argument('--known')
    ap.add_argument('--strict', action='store_true')
    a = ap.parse_args()
    new = load(a.new)
    base = load(a.base) if a.base else {}
    known = set()
    if a.known:
        known = {l.strip() for l in open(a.known, encoding='utf-8') if l.strip() and not l.startswith('#')}
    present = set(new) | set(base) | known
    errors = warnings = 0

    for rel in sorted(new):
        if not rel.endswith(SOURCE_EXT):
            continue
        src = text(new[rel])
        old_inc = includes(text(base[rel])) if rel in base else set()
        for inc in sorted(includes(src) - old_inc):
            cands = [os.path.normpath(os.path.join(os.path.dirname(rel), inc)).replace('\\', '/')]
            cands += [os.path.normpath(os.path.join(r, inc)).replace('\\', '/') for r in ('runtime', 'runtime/kernel', 'plugins')]
            if any(c in present for c in cands) or EXTERNAL.match(inc):
                continue
            errors += 1
            print(f"ERROR: {rel}: the new include '{inc}' has no file in this package, in the base or in the known files. "
                  f"Add the file to the package, or take the changes that need it out.")
        if rel in base and rel.endswith(('.h', '.hpp')):
            lost = sorted(members(text(base[rel])) - members(src))
            lost = [m for m in lost if len(m) > 3]
            if lost:
                warnings += 1
                print(f"WARNING: {rel}: names the previous copy declares and this one does not: {', '.join(lost[:20])}{' ...' if len(lost) > 20 else ''}. "
                      f"Was this package built on an old copy of the file?")
    print(f'check_patch: {len(new)} files, {errors} error(s), {warnings} warning(s)')
    sys.exit(1 if errors or (a.strict and warnings) else 0)


if __name__ == '__main__':
    main()
