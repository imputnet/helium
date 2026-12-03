#!/usr/bin/env python3
# -*- coding: utf-8 -*-

# Copyright (c) 2026 The Helium Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.
"""Adds new Helium-owned files to chromium/ and links them into a source tree"""

import argparse
import os
import shutil
from datetime import date
from pathlib import Path, PurePosixPath

from _common import ENCODING, get_logger, add_common_params
from mount import SOURCES_DIR, mount_file, owning_patch, tree_path
from source_rules import has_license_header, header_guard, needs_license_header

_HEADER = ('Copyright {year} The Helium Authors',
           'You can use, redistribute, and/or modify this source code under',
           'the terms of the GPL-3.0 license that can be found in the LICENSE file.')
_COMMENT_PREFIXES = {
    '//': ('.h', '.cc', '.mm', '.mojom', '.ts', '.js', '.proto', '.icon', '.webidl'),
    '#': ('.gn', '.gni', '.py', '.star'),
}


def _template(path):
    """Returns the contents for a new file: a license header, and a guard for .h files"""
    name = PurePosixPath(path).name
    lines = [line.format(year=date.today().year) for line in _HEADER]
    prefix = next(
        (prefix for prefix, suffixes in _COMMENT_PREFIXES.items() if name.endswith(suffixes)), None)

    if name.endswith('.css'):
        text = '/* ' + '\n * '.join(lines) + ' */\n'
    elif prefix and needs_license_header(path):
        text = ''.join(f'{prefix} {line}\n' for line in lines)
    else:
        return ''

    if name.endswith('.h'):
        guard = header_guard(path)
        text += f'\n#ifndef {guard}\n#define {guard}\n\n#endif  // {guard}\n'

    return text


def _check_addable(sources_dir, tree, path):
    """Raises ValueError if path cannot be added to sources_dir"""
    target = tree / path
    if (sources_dir / path).exists():
        raise ValueError(f'already in {SOURCES_DIR}/: {path}')
    if target.is_symlink() or target.is_dir():
        raise ValueError(f'not a regular file: {path}')
    if not target.exists():
        return

    owner = owning_patch(tree, path)
    if owner:
        raise ValueError(f'{path} belongs to {owner}')

    text = target.read_text(encoding=ENCODING, errors='replace')
    if needs_license_header(path) and not has_license_header(text):
        raise ValueError(f'{path} has no Helium license header. Add one first, '
                         'unless this is one of Chromium\'s own files')


def _add_file(sources_dir, tree, path):
    """Moves one file into sources_dir, or creates it there, and links it back"""
    source = sources_dir / path
    target = tree / path
    source.parent.mkdir(parents=True, exist_ok=True)

    adopted = target.exists()
    if adopted:
        shutil.move(str(target), str(source))
    else:
        source.write_text(_template(path), encoding=ENCODING)

    try:
        mount_file(sources_dir, tree, path)
    except OSError as exc:
        # Put the file back, so it isn't lost and this can be run again
        if target.is_symlink():
            target.unlink()

        if adopted:
            shutil.move(str(source), str(target))
        else:
            source.unlink()

        hint = '. On Windows, symlinks need Developer Mode' if os.name == 'nt' else ''
        raise ValueError(f'could not link {path}: {exc}{hint}') from exc


def add_paths(sources_dir, tree, paths):
    """
    Moves files from tree into sources_dir and links them back into the tree.
    Paths that don't exist yet are created with a license header.
    """
    sources_dir = Path(os.path.realpath(sources_dir))
    # foo.cc and ./foo.cc are the same file
    paths = list(dict.fromkeys(tree_path(tree, path) for path in paths))

    for path in paths:
        _check_addable(sources_dir, tree, path)

    for path in paths:
        # Again, in case an earlier path was this file under another name,
        # like Foo.cc and foo.cc on a case-insensitive file system
        _check_addable(sources_dir, tree, path)
        _add_file(sources_dir, tree, path)

    return paths


def main():
    """CLI Entrypoint"""
    parser = argparse.ArgumentParser(description=__doc__)
    add_common_params(parser)
    parser.add_argument('-d',
                        '--dir',
                        type=Path,
                        default=Path(__file__).resolve().parent.parent / SOURCES_DIR,
                        help='The directory of Helium sources. Default: %(default)s')
    parser.add_argument('tree', type=Path, help='The source tree the files are mounted in.')
    parser.add_argument('paths', nargs='+', help='Files to add, relative to the tree or the cwd.')
    args = parser.parse_args()

    try:
        for path in add_paths(args.dir, args.tree, args.paths):
            get_logger().info('Added %s/%s', SOURCES_DIR, path)
    except ValueError as exc:
        parser.error(str(exc))


if __name__ == '__main__':
    main()
