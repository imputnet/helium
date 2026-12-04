#!/usr/bin/env python3
# -*- coding: utf-8 -*-

# Copyright (c) 2026 The Helium Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.

# TODO: Remove this script once every branch and every platform repository
# has moved its files into chromium/.
"""
Moves files that patches add into chromium/, and updates the patches.

New files from a patch are written to chromium/. Hunks that edit files
already in chromium/ are applied to them. Both are then removed from the
patch, and patches that end up empty are removed from the series. Files
added by ungoogled-chromium patches are left alone.

Only reports what would change unless --write is given.

To migrate a branch that predates chromium/:
  1. Rebase it onto the commit that added this script.
  2. Run this script with --write, then devutils/i18n.py generate.
  3. git reset --soft to the last commit this script produced on the main
     branch, then commit.
This only works if those commits are this script's output, unmodified.
"""

import argparse
import dataclasses
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / 'third_party'))
import unidiff
from unidiff.constants import LINE_TYPE_NO_NEWLINE

sys.path.pop(0)

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'utils'))
from _common import ENCODING, parse_series
from mount import SOURCES_DIR

sys.path.pop(0)

_KEPT_PREFIXES = ('ungoogled-chromium/', )
_HUNK_HEADER = re.compile(r'@@ -\d+(?:,(\d+))? \+\d+(?:,(\d+))? @@')


class _FoldError(Exception):
    """A hunk does not apply to the file in chromium/"""


@dataclasses.dataclass
class _Patch:
    """A patch, the files it touches, and which of those move to chromium/"""
    name: str
    paths: list = dataclasses.field(default_factory=list)
    moved: set = dataclasses.field(default_factory=set)

    @property
    def emptied(self):
        """Whether nothing is left in the patch"""
        return self.moved == set(self.paths)


def _hunk_blocks(hunk):
    """Returns the (source, target) line lists of a hunk"""
    source, target = [], []
    previous = None
    for line in hunk:
        if line.line_type == LINE_TYPE_NO_NEWLINE:
            for block in previous or ():
                block[-1] = block[-1].rstrip('\n')
            continue
        if line.is_added:
            previous = (target, )
        elif line.is_removed:
            previous = (source, )
        else:
            previous = (source, target)
        for block in previous:
            block.append(line.value)
    return source, target


def _apply_hunks(lines, patched_file):
    """Applies the hunks of patched_file to lines in place"""
    # Go bottom-up so the line numbers of earlier hunks stay valid
    for hunk in reversed(patched_file):
        source, target = _hunk_blocks(hunk)
        start = hunk.source_start - 1 if source else hunk.source_start
        if lines[start:start + len(source)] != source:
            matches = [
                i for i in range(len(lines) - len(source) + 1) if lines[i:i + len(source)] == source
            ]
            if len(matches) != 1:
                raise _FoldError(f'hunk at line {hunk.source_start} does not apply')
            start = matches[0]
        lines[start:start + len(source)] = target


def _read_lines(path):
    """Returns the lines of a file with their line endings"""
    with path.open(encoding=ENCODING, newline='') as source_file:
        lines = [line + '\n' for line in source_file.read().split('\n')]
    lines[-1] = lines[-1][:-1]
    return lines if lines[-1] else lines[:-1]


def _collect(patches_dir, sources_dir):
    """Returns (new chromium/ contents by path, created paths, patches, errors)"""
    contents = {}
    created = set()
    patches = []
    errors = []
    for name in parse_series(patches_dir / 'series'):
        patch = _Patch(name)
        patches.append(patch)
        patch_set = unidiff.PatchSet.from_filename(str(patches_dir / name), encoding=ENCODING)
        for patched_file in patch_set:
            path = patched_file.path
            patch.paths.append(path)
            exists = path in contents or (sources_dir / path).is_file()

            if patched_file.is_added_file:
                if name.startswith(_KEPT_PREFIXES):
                    continue
                if exists:
                    errors.append(f'{name} adds {path}, which is already in {SOURCES_DIR}/')
                    continue
                contents[path] = []
                created.add(path)
            elif not exists:
                continue
            elif patched_file.is_removed_file:
                errors.append(f'{name} deletes {path}; delete it from {SOURCES_DIR}/ instead')
                continue
            elif path not in contents:
                contents[path] = _read_lines(sources_dir / path)

            try:
                _apply_hunks(contents[path], patched_file)
            except _FoldError as exc:
                errors.append(f'{name}: {path}: {exc}')
                continue
            patch.moved.add(path)
    return contents, created, patches, errors


def _split_patch(text):
    """Returns (header, [(path, section)]) with the patch text preserved verbatim"""
    lines = [line + '\n' for line in text.split('\n')]
    lines[-1] = lines[-1][:-1]

    header = []
    sections = []
    current = header
    source_left = target_left = 0
    for index, line in enumerate(lines):
        if source_left > 0 or target_left > 0:
            if line.startswith('+'):
                target_left -= 1
            elif line.startswith('-'):
                source_left -= 1
            elif not line.startswith('\\'):
                source_left -= 1
                target_left -= 1
        elif line.startswith('--- ') and ''.join(lines[index + 1:index + 2]).startswith('+++ '):
            path = lines[index + 1][4:].rstrip('\n').split('\t')[0]
            if path == '/dev/null':
                path = line[4:].rstrip('\n').split('\t')[0]
            current = []
            sections.append((path.split('/', 1)[1], current))
        else:
            match = _HUNK_HEADER.match(line)
            if match:
                source_left, target_left = (int(length or 1) for length in match.groups())
        current.append(line)
    return ''.join(header), [(path, ''.join(section)) for path, section in sections]


def _trim_patch(patches_dir, patch):
    """Returns the patch text without the sections that moved to chromium/"""
    with (patches_dir / patch.name).open(encoding=ENCODING, newline='') as patch_file:
        header, sections = _split_patch(patch_file.read())
    if [path for path, _ in sections] != patch.paths:
        raise ValueError(f'{patch.name}: file sections do not match the parsed patch')
    return header + ''.join(section for path, section in sections if path not in patch.moved)


def _write(patches_dir, sources_dir, contents, trimmed):
    """Writes chromium/ files, trimmed patches and the series"""
    for path, lines in contents.items():
        target = sources_dir / path
        target.parent.mkdir(parents=True, exist_ok=True)
        with target.open('w', encoding=ENCODING, newline='') as source_file:
            source_file.write(''.join(lines))

    for name, text in trimmed.items():
        target = patches_dir / name
        if text is not None:
            with target.open('w', encoding=ENCODING, newline='') as patch_file:
                patch_file.write(text)
            continue
        target.unlink()
        parent = target.parent
        while parent != patches_dir and not any(parent.iterdir()):
            parent.rmdir()
            parent = parent.parent

    removed = {name for name, text in trimmed.items() if text is None}
    with (patches_dir / 'series').open(encoding=ENCODING) as series_file:
        series = [line for line in series_file if line.strip().split(' #')[0] not in removed]
    with (patches_dir / 'series').open('w', encoding=ENCODING) as series_file:
        series_file.writelines(series)


def _report(contents, created, patches, verbose):
    """Prints a summary of what moves to chromium/"""
    emptied = [patch.name for patch in patches if patch.moved and patch.emptied]
    shrunk = [patch.name for patch in patches if patch.moved and not patch.emptied]
    updated = sorted(set(contents) - created)
    print(f'{SOURCES_DIR}/: {len(created)} added, {len(updated)} updated')
    print(f'patches: {len(shrunk)} trimmed, {len(emptied)} removed, '
          f'{len(patches) - len(shrunk) - len(emptied)} unchanged')
    if not verbose:
        return
    for title, items in (('Added files', sorted(created)), ('Updated files', updated),
                         ('Trimmed patches', shrunk), ('Removed patches', emptied)):
        if items:
            print(f'\n{title}')
            for item in items:
                print(f'  {item}')


def main():
    """CLI Entrypoint"""
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('-t',
                        '--tree',
                        type=Path,
                        default=Path(__file__).resolve().parent.parent,
                        help='Root of the repository to migrate. Default: %(default)s')
    parser.add_argument('-w',
                        '--write',
                        action='store_true',
                        help='Apply the changes instead of only reporting them.')
    parser.add_argument('-v',
                        '--verbose',
                        action='store_true',
                        help='List every affected patch and file.')
    args = parser.parse_args()

    tree = args.tree.resolve()
    patches_dir = tree / 'patches'
    if not (patches_dir / 'series').is_file():
        parser.error(f'no series file in {patches_dir}')
    if (tree.parent / 'patches' / 'series.merged').exists():
        parser.error('the patch series is merged; run "he unmerge" first')

    contents, created, patches, errors = _collect(patches_dir, tree / SOURCES_DIR)
    if errors:
        parser.error('nothing written:\n  ' + '\n  '.join(errors))
    try:
        trimmed = {
            patch.name: None if patch.emptied else _trim_patch(patches_dir, patch)
            for patch in patches if patch.moved
        }
    except ValueError as exc:
        parser.error(str(exc))

    _report(contents, created, patches, args.verbose)
    if not trimmed:
        print('Nothing to move.')
    elif args.write:
        _write(patches_dir, tree / SOURCES_DIR, contents, trimmed)
    else:
        print('Nothing written; pass --write to apply.')


if __name__ == '__main__':
    main()
