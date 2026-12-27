#!/usr/bin/env python3
"""The notes of a release, made from CHANGELOG.md (its newest entry) and the commit messages since the previous release.

Usage:  python tools/release_notes.py VERSION [--sha SHA] [--ref REF] [--run N] [--out FILE]
Never fails for a missing changelog or git history: the notes then say so (a build is never held back by its notes).
"""
import argparse
import re
import subprocess
import sys


def newest_entry(path='CHANGELOG.md'):
    try:
        text = open(path, encoding='utf-8').read()
    except OSError:
        return None
    parts = re.split(r'(?m)^## ', text)[1:]
    if not parts:
        return None
    head, _, body = parts[0].partition('\n')
    return head.strip(), body.strip()


def git(*args):
    try:
        r = subprocess.run(['git', *args], capture_output=True, text=True, timeout=30)
        return r.stdout.strip() if r.returncode == 0 else ''
    except Exception:
        return ''


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('version')
    ap.add_argument('--sha', default='')
    ap.add_argument('--ref', default='')
    ap.add_argument('--run', default='')
    ap.add_argument('--out', default='release-notes.md')
    a = ap.parse_args()
    out = []
    entry = newest_entry()
    out.append(f'# {a.version}')
    meta = ', '.join(x for x in (f'build {a.run}' if a.run else '', f'`{a.ref}`' if a.ref else '', a.sha[:9] if a.sha else '') if x)
    if meta:
        out.append(f'_{meta}_')
    out.append('')
    if entry:
        out.append(f'## What is new ({entry[0]})')
        out.append('')
        out.append(entry[1])
    else:
        out.append('## What is new')
        out.append('')
        out.append('_CHANGELOG.md has no entry for this build._')
    out.append('')
    prev = git('describe', '--tags', '--abbrev=0', 'HEAD~1') if git('rev-parse', '--verify', 'HEAD~1') else ''
    rng = f'{prev}..HEAD' if prev else '-30'
    log = git('log', '--no-merges', '--pretty=format:- %s (%h)', *( [rng] if prev else ['-30'] ))
    if log:
        out.append(f'## Commits{f" since {prev}" if prev else ""}')
        out.append('')
        out.append(log)
        out.append('')
    out.append('Unzip over your game folder, or use F1 > Update in a build from this repository.')
    with open(a.out, 'w', encoding='utf-8') as f:
        f.write('\n'.join(out) + '\n')
    print(f'release notes for {a.version} written to {a.out} ({"with" if entry else "WITHOUT"} a changelog entry)')


if __name__ == '__main__':
    main()
