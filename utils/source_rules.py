# -*- coding: utf-8 -*-

# Copyright (c) 2026 The Helium Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.
"""License header and include guard rules for the files in chromium/"""

from pathlib import PurePosixPath

HELIUM_LICENSE = 'terms of the GPL-3.0 license'

_LICENSE_MARKS = (HELIUM_LICENSE, 'Mozilla Public')
_HEADER_LINES = 10

# Chromium doesn't put license headers in these
_HEADERLESS_NAMES = ('DEPS', 'README.chromium')
_HEADERLESS_SUFFIXES = ('.html', '.grd', '.grdp', '.xtb', '.plist')


def needs_license_header(path):
    """Returns whether the file at path needs a license header"""
    name = PurePosixPath(path).name
    return not (name in _HEADERLESS_NAMES or name.startswith('LICENSE')
                or name.endswith(_HEADERLESS_SUFFIXES))


def has_license_header(text):
    """Returns whether text starts with a Helium or MPL license header"""
    head = '\n'.join(text.split('\n', _HEADER_LINES)[:_HEADER_LINES])
    return any(mark in head for mark in _LICENSE_MARKS)


def header_guard(path):
    """Returns the include guard macro for the header at path"""
    return path.upper().replace('.', '_').replace('/', '_') + '_'
