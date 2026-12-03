#!/usr/bin/env python3
# Copyright 2026 The Helium Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.
"""
Vendors files from brave-core into chromium/brave.

Updating to a new revision does a three-way merge per file, so Helium's
changes are kept. Conflicts are left in the files as merge markers.
"""

import argparse
import difflib
import re
import subprocess
import sys
import tempfile
from pathlib import Path

_SOURCES = Path('chromium')
_PREFIX = 'brave'
_README = _SOURCES / 'third_party' / 'brave' / 'README.chromium'
_REV_LINE = re.compile(r'^Revision: ([0-9a-f]{40})$', re.MULTILINE)
# Conflict markers that _merge leaves in a file
_MARKERS = (b'<<<<<<< helium', b'>>>>>>> brave-core')

# Tests need brave's test harness.
_SKIPPED = re.compile(r'(^|/)(test|android|ios)/|_(unit|browser)?tests?\.|'
                      r'_test_(utils|api|support)|(^|/)mock_|\.(md|java|swift)$')


def _git(brave_core, *args):
    return subprocess.run(['git', '-C', brave_core, *args], check=True,
                          stdout=subprocess.PIPE).stdout


def _commit(brave_core, rev):
    """Returns the full hash of rev. Exits if the checkout doesn't have it."""
    result = subprocess.run(
        ['git', '-C', brave_core, 'rev-parse', '--verify', '--quiet', f'{rev}^{{commit}}'],
        check=False,
        stdout=subprocess.PIPE)
    if result.returncode:
        sys.exit(f'{brave_core} does not have commit {rev}, fetch it first')
    return result.stdout.decode().strip()


def _files_at(brave_core, rev, paths):
    """Returns the files that brave-core has at rev under paths"""
    return set(
        _git(brave_core, 'ls-tree', '-r', '--name-only', rev, '--',
             *sorted(paths)).decode().splitlines())


def _blobs(brave_core, rev, paths):
    """Returns {path: contents} at rev. Paths that don't exist there are left out."""
    paths = sorted(paths)
    output = subprocess.run(['git', '-C', brave_core, 'cat-file', '--batch'],
                            check=True,
                            input=''.join(f'{rev}:{path}\n' for path in paths).encode(),
                            stdout=subprocess.PIPE).stdout
    blobs = {}
    position = 0
    for path in paths:
        end = output.index(b'\n', position)
        header = output[position:end].split()
        position = end + 1
        if header[-1] != b'missing':
            size = int(header[-1])
            blobs[path] = output[position:position + size]
            position += size + 1
    return blobs


def _merge(ours, base, theirs):
    """Returns (merged content, number of conflicts)"""
    with tempfile.TemporaryDirectory() as tmp:
        names = []
        # The file names end up in the conflict markers, see _MARKERS
        for name, content in (('helium', ours), ('base', base), ('brave-core', theirs)):
            Path(tmp, name).write_bytes(content)
            names.append(name)
        result = subprocess.run(['git', 'merge-file', '-p', *names],
                                check=False,
                                cwd=tmp,
                                stdout=subprocess.PIPE)
    if not 0 <= result.returncode <= 127:
        sys.exit('git merge-file failed')
    return result.stdout, result.returncode


def _has_markers(path):
    return any(line.startswith(_MARKERS) for line in path.read_bytes().splitlines())


def _check_resolved(root, paths):
    """Exits if a file still has conflict markers from an earlier update"""
    conflicted = [path for path in sorted(paths) if _has_markers(root / path)]
    if conflicted:
        sys.exit('resolve the conflicts from the last update first:\n  ' + '\n  '.join(conflicted))


def _print_diff(root, vendored, local):
    """Prints Helium's changes to the vendored files"""
    for path, base in sorted(vendored.items()):
        base = base.decode()
        ours = (root / path).read_bytes().decode()
        sys.stdout.writelines(
            difflib.unified_diff(base.splitlines(keepends=True), ours.splitlines(keepends=True),
                                 f'a/{_PREFIX}/{path}', f'b/{_PREFIX}/{path}'))
    for path in sorted(local - set(vendored)):
        print(f'Only in Helium: {_PREFIX}/{path}', file=sys.stderr)


def _new_paths(brave_core, rev, paths, vendored, local):
    """Returns the files under paths at rev that are not vendored yet"""
    if not paths:
        return set()
    listed = _files_at(brave_core, rev, paths)
    if not listed:
        sys.exit(f'nothing matches {paths} at {rev}')
    added = {path for path in listed if not _SKIPPED.search(path)} - set(vendored)
    if added & local:
        sys.exit(f'already in {_SOURCES / _PREFIX}, but not from brave-core: ' +
                 ', '.join(sorted(added & local)))
    return added


def _update(path, target, base, theirs):
    """
    Updates one vendored file. base and theirs are upstream's old and new
    contents, theirs is None if upstream removed the file.

    Returns whether the merge left conflicts
    """
    ours = target.read_bytes()
    if theirs is None:
        if ours == base:
            target.unlink()
            print(f'removed upstream: {path}')
        else:
            print(f'removed upstream, kept because we changed it: {path}')
        return False
    if theirs == base:
        return False
    conflicts = 0
    if ours != base:
        theirs, conflicts = _merge(ours, base, theirs)
    target.write_bytes(theirs)
    return conflicts > 0


def main():
    """Vendors the given paths, or updates the vendored files to --rev"""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--brave-core', required=True, help='path to a brave-core checkout')
    parser.add_argument('--rev', help='brave-core commit (default: the one in README.chromium)')
    parser.add_argument('--diff',
                        action='store_true',
                        help="print Helium's changes to the vendored files and exit")
    parser.add_argument('-t',
                        '--tree',
                        type=Path,
                        default=Path(__file__).resolve().parent.parent,
                        help='root of the helium-chromium tree. Default: %(default)s')
    parser.add_argument('paths', nargs='*', help='brave-core files or directories to add')
    args = parser.parse_args()

    root = args.tree / _SOURCES / _PREFIX
    readme = args.tree / _README
    match = _REV_LINE.search(readme.read_text(encoding='utf-8'))
    if not match:
        sys.exit(f'no Revision in {readme}')
    # Fail early if the pinned commit is missing, e.g. in a shallow clone
    old = _commit(args.brave_core, match.group(1))

    local = {path.relative_to(root).as_posix() for path in root.rglob('*') if path.is_file()}
    vendored = _blobs(args.brave_core, old, local)
    if args.diff:
        _print_diff(root, vendored, local)
        return

    # The revision is already bumped after an update with conflicts, so running
    # it again would find nothing to do
    _check_resolved(root, local)
    new = _commit(args.brave_core, args.rev or old)
    added = _new_paths(args.brave_core, new, args.paths, vendored, local)
    upstream = _blobs(args.brave_core, new, added.union(vendored))
    for path in sorted(added):
        (root / path).parent.mkdir(parents=True, exist_ok=True)
        (root / path).write_bytes(upstream[path])

    conflicts = []
    for path, base in sorted(vendored.items()):
        if _update(path, root / path, base, upstream.get(path)):
            conflicts.append(path)

    readme.write_text(_REV_LINE.sub(f'Revision: {new}', readme.read_text(encoding='utf-8')),
                      encoding='utf-8')
    print(f'vendored {len(added.union(vendored))} files from brave-core {new}')
    if conflicts:
        sys.exit('resolve the conflicts in:\n  ' + '\n  '.join(conflicts))


if __name__ == '__main__':
    main()
