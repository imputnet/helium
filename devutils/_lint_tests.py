# pylint: disable=missing-function-docstring,invalid-name,global-statement,missing-module-docstring
# Copyright 2025 The Helium Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.

import functools
import sys
import xml.etree.ElementTree as xml
from pathlib import Path

from third_party import unidiff

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'utils'))
import mount # pylint: disable=wrong-import-order
import source_rules # pylint: disable=wrong-import-order
import name_substitution_utils as namesub # pylint: disable=wrong-import-order

sys.path.pop(0)

patches_dir = None
sources_dir = None
series = None


def _read_text(path):
    with open(patches_dir / path, "r", encoding="utf-8") as f:
        return filter(str, f.read().split('\n'))


@functools.lru_cache(maxsize=None)
def _read_patch(path):
    return unidiff.PatchSet('\n'.join(_read_text(path)))


@functools.lru_cache(maxsize=None)
def _source_files():
    return mount.source_files(sources_dir) if sources_dir.is_dir() else []


def _read_source(path):
    with open(sources_dir / path, "r", encoding="utf-8") as f:
        return f.read()


def _new_files():
    """Yields (origin, path, contents) for files in chromium/ and files that patches add"""
    for path in _source_files():
        yield f'{mount.SOURCES_DIR}/', path, _read_source(path)

    for patch in series:
        if 'helium' not in patch:
            continue

        for file in _read_patch(patch):
            if file.is_added_file:
                lines = (line.value for hunk in file for line in hunk if line.is_added)
                yield patch, file.path, ''.join(lines)


def _init(root):
    global patches_dir
    global sources_dir
    global series
    patches_dir = root / "patches"
    sources_dir = root / mount.SOURCES_DIR
    series = set(_read_text("series"))


def a_all_patches_in_series_exist():
    for patch in series:
        assert (patches_dir / patch).is_file(), \
               f"{patch} is in series, but does not exist in the source tree"


def a_all_patches_in_tree_are_in_series():
    for patch in patches_dir.rglob('*'):
        if not patch.is_file() or patch == patches_dir / "series":
            continue

        assert str(patch.relative_to(patches_dir)) in series, \
               f"{patch} exists in source tree, but is not included in the series"


def b_all_patches_have_meaningful_contents():
    for patch in series:
        assert any(l.startswith('+++ ') for l in _read_text(patch)), \
               f"{patch} does not have any meaningful content"


def b_all_patches_have_no_trailing_whitespace():
    for patch in series:
        for i, line in enumerate(_read_text(patch)):
            if not line.startswith('+ '):
                continue

            assert not line.endswith(' '), \
                   f"{patch} contains trailing whitespace on line {i + 1}"


def b_all_patches_have_no_text_after_hunks():
    for patch in series:
        # drop "\ No newline at end of file" markers so every hunk ends on a numbered line
        lines = [l for l in _read_text(patch) if not l.startswith('\\')]
        for file in unidiff.PatchSet('\n'.join(lines)):
            for hunk in file:
                end = hunk[-1].diff_line_no

                # patch ignores anything past the hunk's declared length, so leftover
                # lines here usually mean the hunk would be applied truncated
                assert end == len(lines) or lines[end].startswith('@@ ') \
                       or [l[:4] for l in lines[end:end + 2]] == ['--- ', '+++ '], \
                       f"{patch} has text after the hunk at {file.path}:{hunk.target_start}, " \
                       "is its line count too low?"


def b_all_patches_keep_newline_at_end_of_file():
    for patch in series:
        for file in _read_patch(patch):
            for hunk in file:
                # "\ No newline at end of file" applies to the line before it
                unterminated = {
                    line.line_type
                    for line, next_line in zip(hunk, hunk[1:]) if next_line.line_type == '\\'
                }

                # only fine if the file already ended without a newline upstream
                assert '+' not in unterminated or '-' in unterminated, \
                       f"{patch} leaves {file.path} without a newline at the end"


def c_all_new_files_have_license_header():
    for origin, path, text in _new_files():
        if source_rules.needs_license_header(path):
            assert source_rules.has_license_header(text), \
                   f"File {path} in {origin} has no license header in its first lines"


def c_all_new_headers_have_correct_guard():
    for origin, path, text in _new_files():
        if not path.endswith('.h') or source_rules.HELIUM_LICENSE not in text:
            continue

        macro = source_rules.header_guard(path)
        assert f'#ifndef {macro}\n#define {macro}\n' in text, \
               f"Header {path} in {origin} has no guard named {macro}"


def c_source_grit_files_need_no_name_substitution():
    # they are linked into dev trees, where name substitution would edit them in place
    for path in _source_files():
        if not path.endswith(('.grd', '.grdp')):
            continue

        tree = xml.fromstring(_read_source(path), namesub.get_parser())
        for message in tree.findall('.//message'):
            before = xml.tostring(message, encoding='unicode')
            namesub.replace_grit_message(message)
            assert before == xml.tostring(message, encoding='unicode'), \
                   f"{path}: {message.get('name')} would be changed by name substitution, " \
                   "write the product name as Helium"


def d_no_patch_touches_source_files():
    sources = set(_source_files())

    for patch in series:
        for file in _read_patch(patch):
            assert file.path not in sources, \
                   f"{patch} touches {file.path}, which is in chromium/; edit the file instead"


def d_no_whitespace_only_changes():
    for patch in series:
        if 'helium' not in patch:
            continue

        for file in _read_patch(patch):
            for hunk in file:
                seen_nonws = False
                for line in hunk:
                    line = str(line)

                    if line.startswith('+') or line.startswith('-'):
                        seen_nonws = seen_nonws or len(line.rstrip()) > 1

                assert seen_nonws, \
                    f"Patch {patch} contains hunk consisting of "\
                    f"only whitespace characters in {file.path}: {hunk}"
