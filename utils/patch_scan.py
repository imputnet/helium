# -*- coding: utf-8 -*-

# Copyright (c) 2026 The Helium Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.
"""Scans the patch series for files that mount.py must handle specially.

Files modified by a patch are copied rather than symlinked, because applying
a patch to a symlink would modify the file in chromium/. Files that are
listed in GN and present in the tree, but missing from chromium/, were
never added and are reported.
"""

import collections
import re
from pathlib import PurePosixPath

from _common import ENCODING, parse_series

_SERIES_NAMES = ('series', 'series.merged')

# Matches source file names in GN files
_GN_SOURCE = re.compile(
    r'"((?://)?[^"$:*]+\.(?:cc|h|mm|ts|js|html|css|mojom|py|icon|proto|webidl))"')
_GN_SUFFIXES = ('BUILD.gn', '.gni')

PatchScan = collections.namedtuple('PatchScan', ('touched', 'added', 'gn_sources'))


def has_series(patches_dir):
    """Returns whether patches_dir has a series file, merged or not"""
    return any((patches_dir / name).is_file() for name in _SERIES_NAMES)


def _series_file(patches_dir):
    for name in _SERIES_NAMES:
        if (patches_dir / name).is_file():
            return patches_dir / name

    raise FileNotFoundError(f'no series file in {patches_dir}')


def _gn_sources(text, directory):
    for name in _GN_SOURCE.findall(text):
        yield name[2:] if name.startswith('//') else (directory / name).as_posix()


def _header_path(line):
    return line[4:].split('\t')[0].strip()


def _scan_patch(patch_path, scan):
    current = previous = ''
    added_sources, removed_sources = set(), set()

    with patch_path.open(encoding=ENCODING) as patch_file:
        for line in patch_file:
            if line.startswith('+++ ') and previous.startswith('--- '):
                name = _header_path(line)
                if name == '/dev/null':
                    name = _header_path(previous)
                elif previous.startswith('--- /dev/null'):
                    scan.added.add(name.partition('/')[2])

                current = name.partition('/')[2]
                scan.touched.add(current)
            elif line.startswith(('+', '-')) and current.endswith(_GN_SUFFIXES):
                names = added_sources if line.startswith('+') else removed_sources
                names.update(_gn_sources(line, PurePosixPath(current).parent))

            previous = line

    # Reformatting a GN list can remove and re-add existing entries.
    scan.gn_sources.update(added_sources - removed_sources)


def scan_patches(patches_dirs):
    """
    Scans the patches in the series of each directory.

    Returns a PatchScan: files the patches touch, files they add, and source
    files they newly list in GN files.
    """
    scan = PatchScan(set(), set(), set())
    seen = set()

    for patches_dir in patches_dirs:
        for patch in parse_series(_series_file(patches_dir)):
            # A merged series also has the main repo's patches, skip duplicates
            if patch not in seen:
                seen.add(patch)
                _scan_patch(patches_dir / patch, scan)

    return scan


def stray_files(sources_dir, files, tree, scan):
    """
    Returns files in the tree that a GN file lists, but that are not in
    sources_dir and not added by any patch. These are usually new files that
    were created in the tree and never added.

    files are the relative paths of the files in sources_dir.
    """
    named = set(scan.gn_sources)
    for path in files:
        if path.endswith(_GN_SUFFIXES):
            text = (sources_dir / path).read_text(encoding=ENCODING)
            named.update(_gn_sources(text, PurePosixPath(path).parent))

    stray = []
    for path in sorted(named - scan.added - set(files)):
        target = tree / path
        if target.is_symlink() or not target.is_file():
            continue

        with target.open(encoding=ENCODING, errors='replace') as target_file:
            # Patches can list Chromium's own files too, skip those
            if 'The Chromium Authors' not in target_file.read(1000):
                stray.append(path)

    return stray
