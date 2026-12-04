#!/usr/bin/env python3
# -*- coding: utf-8 -*-

# Copyright (c) 2026 The Helium Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.
"""Mounts the Helium-owned source files in chromium/ into a Chromium source tree"""

import argparse
import os
import shutil
import sys
from pathlib import Path, PurePath

from _common import ENCODING, get_logger, add_common_params
from mount_manifest import digest_of, origin_of, read_manifest, write_manifest
from patch_scan import has_series, scan_patches, stray_files

SOURCES_DIR = 'chromium'

# Translations get written into these in place, so they are always copied
_REWRITTEN_SUFFIXES = ('.xtb', )

_KEEP, _REPLACE, _CONFLICT = range(3)


def find_sources(patches_dir):
    """Returns the chromium/ directory next to patches_dir, or None if there isn't one"""
    sources_dir = patches_dir.resolve().parent / SOURCES_DIR
    return sources_dir if sources_dir.is_dir() else None


def source_files(sources_dir):
    """Returns the relative paths of all files in sources_dir"""
    files = [
        path.relative_to(sources_dir).as_posix() for path in sources_dir.rglob('*')
        if path.is_file()
    ]

    # rglob order depends on the file system, sort for stable output
    return sorted(files)


def _place(source, target, link):
    target.parent.mkdir(parents=True, exist_ok=True)

    if not link:
        shutil.copy(str(source), str(target))
        return

    try:
        target.symlink_to(os.path.relpath(source, os.path.realpath(target.parent)))
    except ValueError:
        # No relative path between two drives on Windows
        target.symlink_to(source)


def owning_patch(tree, path):
    """Returns the applied quilt patch that has path in it, or None"""
    applied = tree / '.pc' / 'applied-patches'
    if not applied.is_file():
        return None

    for patch in applied.read_text(encoding=ENCODING).splitlines():
        if patch and (tree / '.pc' / patch / path).exists():
            return patch

    return None


def _remove_stale(tree, mounted, files):
    """Removes mounted files that are no longer in the sources"""
    for path in sorted(set(mounted).difference(files)):
        target = tree / path

        if not target.is_symlink():
            if not target.exists():
                continue

            # A copy is only removed if it's still what was mounted
            if digest_of(target.read_bytes()) != mounted[path]:
                get_logger().warning('No longer in the sources, but changed in the tree: %s', path)
                continue

        target.unlink()


def _settle_copy(tree, path, source, link, mounted):
    """
    Decides what to do with a regular file that is already in the tree.

    Returns (_KEEP, _REPLACE or _CONFLICT, digest to store in the manifest)
    """
    current = (tree / path).read_bytes()
    owner = owning_patch(tree, path)

    if current == source.read_bytes():
        if link and not owner:
            return _REPLACE, ''

        return _KEEP, digest_of(current)

    # A patch changed this file, leave it alone
    if owner:
        return _KEEP, mounted.get(path, '')

    # Still the same as when it was mounted, so it's just out of date
    if digest_of(current) == mounted.get(path):
        return _REPLACE, ''

    return _CONFLICT, mounted.get(path, '')


def mount_sources(sources_dir, tree, symlink=False, patched=frozenset()):
    """
    Copies or links the files in sources_dir into tree, and removes mounted
    files that are gone from sources_dir.

    symlink: link files instead of copying them. Files in patched are still
        copied, otherwise patches would modify the files in sources_dir.

    Out-of-date copies are replaced, unless something else changed them in the
    tree. Returns the paths that could not be mounted because the tree has a
    different file there.

    Files mounted from other directories are left alone.
    """
    sources_dir = Path(os.path.realpath(sources_dir))
    files = source_files(sources_dir)
    origin = origin_of(sources_dir, tree)

    sections = read_manifest(tree)
    # A manifest without origins is from when there was only one
    mounted = sections.pop('', {})
    mounted.update(sections.pop(origin, {}))

    _remove_stale(tree, mounted, files)

    conflicts = []
    placed = {}
    for path in files:
        source = sources_dir / path
        target = tree / path
        link = symlink and path not in patched and source.suffix not in _REWRITTEN_SUFFIXES

        if any(path in entries for entries in sections.values()):
            # Another directory already mounted a file here
            conflicts.append(path)
            continue

        placed[path] = ''

        if target.is_symlink():
            if link and os.path.realpath(target) == str(source):
                continue

            target.unlink()
        elif target.exists():
            action, placed[path] = _settle_copy(tree, path, source, link, mounted)

            if action is _CONFLICT:
                if source.suffix in _REWRITTEN_SUFFIXES:
                    get_logger().warning('Changed in the tree, not refreshed: %s', path)
                else:
                    conflicts.append(path)

            if action is not _REPLACE:
                continue

            target.unlink()

        _place(source, target, link)
        if not link:
            placed[path] = digest_of(source.read_bytes())

    sections[origin] = placed
    write_manifest(tree, sections)

    get_logger().info('Mounted %d files from %s', len(files), sources_dir)
    return conflicts


def mount_file(sources_dir, tree, path):
    """Links one file of sources_dir into tree and adds it to the manifest"""
    sources_dir = Path(os.path.realpath(sources_dir))
    source = sources_dir / path
    link = source.suffix not in _REWRITTEN_SUFFIXES
    _place(source, tree / path, link)

    sections = read_manifest(tree)
    mounted = sections.setdefault(origin_of(sources_dir, tree), {})
    mounted[path] = '' if link else digest_of(source.read_bytes())
    write_manifest(tree, sections)


def detach_paths(tree, paths):
    """Replaces mounted links in tree with copies, so that patches can change them"""
    sections = read_manifest(tree)

    try:
        for path in paths:
            path = tree_path(tree, path)
            target = tree / path
            if not target.is_symlink():
                raise ValueError(f'not a mounted link: {path}')

            source = os.path.realpath(target)
            target.unlink()
            shutil.copy(source, str(target))

            # Lets a later mount tell whether the copy was changed
            digest = digest_of(target.read_bytes())
            for entries in sections.values():
                if path in entries:
                    entries[path] = digest
    finally:
        write_manifest(tree, sections)


def tree_path(tree, path):
    """Makes path relative to tree. It can be given relative to tree or to the cwd."""
    absolute = os.path.abspath(path)
    root = os.path.realpath(tree)
    if absolute.startswith(root + os.sep):
        return Path(absolute).relative_to(root).as_posix()

    # PurePath, so that backslashes on Windows become forward slashes
    relative = PurePath(path)
    if relative.anchor or '..' in relative.parts:
        raise ValueError(f'not inside the source tree: {path}')

    return relative.as_posix()


def _mount_callback(args, parser_error):
    if not args.dir.is_dir():
        parser_error(f'directory does not exist: {args.dir}')

    patches_dirs = list(args.patches)
    own_patches = args.dir.resolve().parent / 'patches'
    # Also scan the main repo's patches, args.patches lacks them when unmerged
    if args.symlink and has_series(own_patches):
        patches_dirs.append(own_patches)

    scan = scan_patches(patches_dirs)
    conflicts = mount_sources(args.dir, args.tree, symlink=args.symlink, patched=scan.touched)
    for path in conflicts:
        get_logger().error('Differs from the source, not linked: %s', path)

    if conflicts:
        sys.exit(1)

    if args.symlink:
        for path in stray_files(args.dir, source_files(args.dir), args.tree, scan):
            get_logger().warning('Listed in a GN file but not in %s/, run new_source.py on it: %s',
                                 SOURCES_DIR, path)


def _detach_callback(args, parser_error):
    try:
        detach_paths(args.tree, args.paths)
    except ValueError as exc:
        parser_error(str(exc))


def main():
    """CLI Entrypoint"""
    parser = argparse.ArgumentParser(description=__doc__)
    add_common_params(parser)
    subparsers = parser.add_subparsers()

    mount_parser = subparsers.add_parser(
        'mount', help='Copies or links the Helium sources into the specified source tree')
    mount_parser.add_argument('-d',
                              '--dir',
                              type=Path,
                              default=Path(__file__).resolve().parent.parent / SOURCES_DIR,
                              help='The directory of Helium sources to mount. Default: %(default)s')
    mount_parser.add_argument('-s',
                              '--symlink',
                              action='store_true',
                              help='Link files into the tree instead of copying them.')
    mount_parser.add_argument('-p',
                              '--patches',
                              type=Path,
                              action='append',
                              default=[],
                              help=('Patches directory applied on top of the mounted files. Files '
                                    'its patches touch are copied even with --symlink.'))
    mount_parser.add_argument('tree', type=Path, help='The source tree to mount into.')
    mount_parser.set_defaults(callback=_mount_callback)

    detach_parser = subparsers.add_parser(
        'detach', help='Replaces mounted links in the source tree with copies')
    detach_parser.add_argument('tree', type=Path, help='The source tree the files are mounted in.')
    detach_parser.add_argument('paths',
                               nargs='+',
                               help='Files to detach, relative to the tree or the cwd.')
    detach_parser.set_defaults(callback=_detach_callback)

    args = parser.parse_args()
    if 'callback' not in args:
        parser.error('Must specify subcommand mount or detach')
    args.callback(args, parser.error)


if __name__ == '__main__':
    main()
