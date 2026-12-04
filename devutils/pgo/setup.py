#!/usr/bin/env python3

# Copyright 2026 The Helium Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.
"""Fetches the tools that training or merging needs."""

import argparse
import base64
import json
import os
import shutil
import subprocess
import sys
import time
import urllib.error
import urllib.request
import venv
from pathlib import Path

GOOGLESOURCE = 'https://chromium.googlesource.com'

# of the helium-chromium checkout that this is in
CHROMIUM_VERSION = (Path(__file__).resolve().parents[2] /
                    'chromium_version.txt').read_text(encoding='utf-8').strip()

FROM_CHROMIUM = (
    ('third_party/crossbench', 'crossbench.git', 'crossbench'),
    # where crossbench looks for it
    ('third_party/webpagereplay', 'webpagereplay.git', 'crossbench/third_party/webpagereplay'),
    ('third_party/speedometer/v3.1', 'external/github.com/WebKit/Speedometer.git', 'speedometer'),
    ('third_party/jetstream/v3.0', 'external/github.com/WebKit/JetStream.git', 'jetstream'),
)


def venv_bin(path, name):
    """Returns the executable name of the environment at path"""
    if sys.platform == 'win32':
        return path / 'Scripts' / f'{name}.exe'

    return path / 'bin' / name


def gitiles(chromium_version, path, fmt, attempts=5):
    """Returns a file or directory of chromium_version from gitiles"""
    url = f'{GOOGLESOURCE}/chromium/src/+/refs/tags/{chromium_version}/{path}?format={fmt}'

    def read():
        with urllib.request.urlopen(url, timeout=60) as response:
            return response.read()

    # it answers 503 now and then
    for attempt in range(1, attempts):
        try:
            return read()
        except urllib.error.HTTPError as error:
            if error.code < 500:
                raise

            time.sleep(30 * attempt)

    return read()


def chromium_revision(chromium_version, path):
    """Returns the revision that chromium_version pins path to"""
    parent, _, name = path.rpartition('/')
    # skips the XSSI prefix
    listing = json.loads(gitiles(chromium_version, parent, 'JSON').split(b'\n', 1)[1])
    for entry in listing['entries']:
        if entry['name'] == name and entry['type'] == 'commit':
            return entry['id']

    raise RuntimeError(f'Chromium {chromium_version} has no {path}')


def fetch_revision(path, url, revision):
    """Checks out revision of url at path, unless it is there already"""
    current = subprocess.run(['git', '-C', path, 'rev-parse', 'HEAD'],
                             capture_output=True,
                             text=True,
                             check=False)
    if current.returncode == 0 and current.stdout.strip() == revision:
        return

    shutil.rmtree(path, ignore_errors=True)
    subprocess.run(['git', 'init', '-q', path], check=True)
    subprocess.run(['git', '-C', path, 'fetch', '-q', '--depth=1', url, revision], check=True)
    subprocess.run(
        ['git', '-C', path, '-c', 'advice.detachedHead=false', 'checkout', '-q', 'FETCH_HEAD'],
        check=True)


def crossbench_requirements(crossbench):
    """Returns the packages that crossbench runs with"""
    # merging doesn't need it, nor python 3.11
    import tomllib # pylint: disable=import-outside-toplevel,import-error

    with open(crossbench / 'vpython.toml', 'rb') as file:
        dependencies = tomllib.load(file)['dependencies']

    # PyPI has the releases that Chromium's own builds of them are of
    return [dependency.split('+chromium')[0] for dependency in dependencies]


def setup_python(tools, crossbench):
    """Makes the Python environment that crossbench runs in"""
    uv_bin = venv_bin(tools / 'uv', 'uv')
    if not uv_bin.exists():
        venv.create(tools / 'uv', with_pip=True)
        subprocess.run([venv_bin(tools / 'uv', 'python'), '-m', 'pip', 'install', '-q', 'uv'],
                       check=True)

    if not venv_bin(tools / 'venv', 'python').exists():
        subprocess.run([uv_bin, 'venv', '-q', '--python', '3.11', tools / 'venv'], check=True)

    subprocess.run([uv_bin, 'pip', 'install', '-q', *crossbench_requirements(crossbench)],
                   env=dict(os.environ, VIRTUAL_ENV=str(tools / 'venv')),
                   check=True)


def setup_llvm_profdata(tools, chromium_version):
    """Downloads the llvm-profdata of chromium_version"""
    update = tools / 'update.py'
    update.write_bytes(
        base64.b64decode(gitiles(chromium_version, 'tools/clang/scripts/update.py', 'TEXT')))
    subprocess.run(
        [sys.executable, update, '--package=coverage_tools', f'--output-dir={tools / "llvm"}'],
        check=True)


def main():
    """CLI entrypoint"""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--for', dest='step', choices=('train', 'merge'), required=True)
    parser.add_argument('--tools', type=Path, required=True, help='output directory')
    args = parser.parse_args()

    tools = args.tools.resolve()
    tools.mkdir(parents=True, exist_ok=True)

    if args.step == 'merge':
        setup_llvm_profdata(tools, CHROMIUM_VERSION)
        return

    for path, repo, target in FROM_CHROMIUM:
        revision = chromium_revision(CHROMIUM_VERSION, path)
        fetch_revision(tools / target, f'{GOOGLESOURCE}/{repo}', revision)

    setup_python(tools, tools / 'crossbench')


if __name__ == '__main__':
    main()
