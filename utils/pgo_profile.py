#!/usr/bin/env python3

# Copyright 2026 The Helium Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.
"""Downloads the PGO profile that Helium published for this Chromium version, if there is one."""

import argparse
import http.client
import json
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

URL = 'https://pgo.helium.computer'

# Cloudflare turns away the default one of urllib
USER_AGENT = 'helium-pgo-resolve/1'

CHROMIUM_VERSION = (Path(__file__).resolve().parents[1] /
                    'chromium_version.txt').read_text(encoding='utf-8').strip()


def parse_version(version):
    """Returns the parts of a version as numbers"""
    return tuple(int(part) for part in version.split('.'))


def branch(version):
    """Returns the milestone and the branch number of a version"""
    parts = parse_version(version)
    return parts[0], parts[2]


def pick(entries, version):
    """Returns the profile of the same branch that is closest to version, or None"""
    patch = parse_version(version)[3]
    same_branch = [entry for entry in entries if branch(entry['version']) == branch(version)]
    return min(same_branch,
               key=lambda entry: abs(parse_version(entry['version'])[3] - patch),
               default=None)


def fetch(url, timeout=20, retries=3):
    """Returns the body of the url, and tries again when the network fails"""
    request = urllib.request.Request(url, headers={'User-Agent': USER_AGENT})

    def read():
        with urllib.request.urlopen(request, timeout=timeout) as response:
            return response.read()

    for attempt in range(retries - 1):
        try:
            return read()
        except (OSError, http.client.HTTPException):
            time.sleep(1 + attempt)

    return read()


def main():
    """CLI entrypoint"""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--id', required=True, help='platform and architecture, like linux-arm64')
    parser.add_argument('-o', '--output', type=Path, required=True)
    args = parser.parse_args()

    base = f'{URL}/profiles/{args.id}'
    partial = args.output.with_name(f'{args.output.name}.part')
    try:
        entry = pick(json.loads(fetch(f'{base}/index.json')), CHROMIUM_VERSION)
        if not entry:
            print(f'no pgo profile for {CHROMIUM_VERSION}')
            return 0

        args.output.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(['zstd', '-d', '-q', '-f', '-o', partial],
                       input=fetch(f'{base}/{entry["file"]}', timeout=120),
                       check=True)
        partial.replace(args.output)
    except Exception as error: # pylint: disable=broad-except
        print(f'no pgo profile, since it could not be fetched: {error}')
        partial.unlink(missing_ok=True)
        return 0

    print(f'pgo profile of {entry["version"]}, sha256 {entry["sha256"]}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
