#!/usr/bin/env python3
"""Makes a restored build folder useful on CI: actions/checkout stamps every source with "now", so ninja
rebuilt everything. Files whose content did not change get back the time of the build that filled the
cache; changed and new files keep the checkout time and are recompiled.
Usage: python tools/keep_mtimes.py <manifest.json>   (inside the cached build folder)"""
import hashlib, json, os, subprocess, sys


def main(manifest):
    try:
        with open(manifest, encoding="utf-8") as f:
            old = json.load(f)
    except (OSError, ValueError):
        old = {}
    new, kept = {}, 0
    for path in subprocess.check_output(["git", "ls-files", "-z"]).decode().split("\0"):
        if not path or not os.path.isfile(path):
            continue
        with open(path, "rb") as f:
            digest = hashlib.sha256(f.read()).hexdigest()
        previous = old.get(path)
        if previous and previous[0] == digest:
            os.utime(path, ns=(previous[1], previous[1]))
            kept += 1
        new[path] = [digest, os.stat(path).st_mtime_ns]
    os.makedirs(os.path.dirname(manifest) or ".", exist_ok=True)
    with open(manifest, "w", encoding="utf-8") as f:
        json.dump(new, f)
    print(f"{kept} unchanged files kept their time, {len(new) - kept} new or changed")


if __name__ == "__main__":
    main(sys.argv[1])
