# -*- coding: utf-8 -*-

# Copyright (c) 2026 The Helium Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.
"""The record of mounted files that mount.py keeps in a source tree"""

import hashlib
import os
from pathlib import Path

from _common import ENCODING

# Files placed by the last mount, one per line. Copies also have a tab and
# their sha256. A line in brackets names the directory the files below it
# came from.
_MANIFEST = '.helium_mount'


def digest_of(data):
    """Returns the digest that the manifest stores for a copy with these contents"""
    return hashlib.sha256(data).hexdigest()


def origin_of(sources_dir, tree):
    """Returns the name of sources_dir in the manifest: its path relative to tree"""
    try:
        return Path(os.path.relpath(sources_dir, os.path.realpath(tree))).as_posix()
    except ValueError:
        # No relative path between two drives on Windows
        return Path(sources_dir).as_posix()


def read_manifest(tree):
    """
    Reads the manifest. Returns {origin: {path: sha256 for copies, '' for links}}.
    Files from a manifest without origins are under ''.
    """
    manifest = tree / _MANIFEST
    sections = {}
    if not manifest.is_file():
        return sections

    entries = sections.setdefault('', {})
    for line in manifest.read_text(encoding=ENCODING).splitlines():
        if line.startswith('[') and line.endswith(']'):
            entries = sections.setdefault(line[1:-1], {})
        elif line:
            path, _, digest = line.partition('\t')
            entries[path] = digest

    return sections


def write_manifest(tree, sections):
    """Writes the manifest from what read_manifest returns"""
    lines = []
    for origin, entries in sorted(sections.items()):
        if origin and entries:
            lines.append(f'[{origin}]\n')

        for path, digest in sorted(entries.items()):
            lines.append(f'{path}\t{digest}\n' if digest else f'{path}\n')

    (tree / _MANIFEST).write_text(''.join(lines), encoding=ENCODING)
