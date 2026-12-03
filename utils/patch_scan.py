# -*- coding: utf-8 -*-

# Copyright (c) 2026 The Helium Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.
"""Scans the patch series for files that mount.py must handle specially.

Files modified by a patch are copied rather than symlinked, because applying
a patch to a symlink would modify the file in chromium/.
"""

from _common import ENCODING, parse_series

_SERIES_NAMES = ('series', 'series.merged')


def _series_file(patches_dir):
    for name in _SERIES_NAMES:
        if (patches_dir / name).is_file():
            return patches_dir / name

    raise FileNotFoundError(f'no series file in {patches_dir}')


def _header_path(line):
    return line[4:].split('\t')[0].strip()


def _touched_paths(patch_path):
    previous = ''

    with patch_path.open(encoding=ENCODING) as patch_file:
        for line in patch_file:
            if line.startswith('+++ ') and previous.startswith('--- '):
                name = _header_path(line)
                if name == '/dev/null':
                    name = _header_path(previous)

                yield name.partition('/')[2]

            previous = line


def patched_paths(patches_dirs):
    """Returns the files that the patches in the series of each directory touch"""
    paths = set()
    seen = set()

    for patches_dir in patches_dirs:
        for patch in parse_series(_series_file(patches_dir)):
            # A merged series also has the main repo's patches, skip duplicates
            if patch not in seen:
                seen.add(patch)
                paths.update(_touched_paths(patches_dir / patch))

    return paths
