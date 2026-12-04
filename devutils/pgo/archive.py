#!/usr/bin/env python3

# Copyright 2026 The Helium Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.
"""Records the sites of the browsing workload, for training to replay."""

import argparse
import base64
import gzip
import json
import shutil
import sys
from pathlib import Path

import browsing
import common

MIN_ARCHIVE_BYTES = 20 * 1024

MAX_FAILED_SHARE = 0.25


def status(entry):
    """Returns the HTTP status of a recorded response"""
    return int(base64.b64decode(entry['SerializedResponse']).split(b' ', 2)[1])


def failed_share(archive):
    """Returns the share of the URLs in archive that the recorder could not fetch"""
    requests = json.loads(gzip.decompress(archive.read_bytes()))['Requests']
    urls = [entries for by_url in requests.values() for entries in by_url.values()]
    # the recorder stores what it could not fetch as a server error
    failed = [entries for entries in urls if min(map(status, entries)) >= 500]
    return len(failed) / max(len(urls), 1)


def record_site(args, config, site):
    """Records site, and returns the archive, or what is wrong with it"""
    work_dir = args.work_dir / site
    shutil.rmtree(work_dir, ignore_errors=True)
    problem = common.load_site(args.tools, config, site, work_dir, '--probe=wpr',
                               *common.wpr_args(args.tools))
    if problem:
        return None, problem

    # the top one has all runs merged
    archives = sorted(work_dir.rglob('archive.wprgo'), key=lambda path: len(path.parts))
    if not archives or archives[0].stat().st_size < MIN_ARCHIVE_BYTES:
        return None, 'the archive came out empty'

    try:
        share = failed_share(archives[0])
    except Exception as error: # pylint: disable=broad-except
        return None, f'the archive could not be read: {error}'

    if share > MAX_FAILED_SHARE:
        return None, f'{share:.0%} of its requests failed'

    return archives[0], None


def refresh(args):
    """Records the sites, and keeps the previous archive of those that fail"""
    args.tools = args.tools.resolve()
    args.build_dir = args.build_dir.resolve()
    args.archives = args.archives.resolve()
    args.archives.mkdir(parents=True, exist_ok=True)
    args.work_dir = args.work_dir.resolve()
    args.work_dir.mkdir(parents=True, exist_ok=True)

    config = common.write_browser_config('record', args.build_dir,
                                         args.work_dir / 'browser-record.json')

    sites = args.sites or list(browsing.SITES)
    failed = []
    for site in sites:
        for attempt in range(1, args.attempts + 1):
            archive, problem = record_site(args, config, site)
            if not problem:
                shutil.move(archive, args.archives / f'{site}.wprgo')
                print(f'{site}: recorded', flush=True)
                break

            print(f'{site}: attempt {attempt} of {args.attempts}: {problem}', flush=True)
        else:
            failed.append(site)

    print(
        f'{len(sites) - len(failed)} of {len(sites)} recorded, failed: '
        f'{", ".join(failed) or "none"}',
        flush=True)

    # the recorder itself is broken then, which keeping the old archives would hide
    if len(failed) == len(sites):
        raise RuntimeError('no site was recorded')


def main():
    """CLI entrypoint"""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('-C', '--build-dir', type=Path, required=True)
    parser.add_argument('--tools', type=Path, required=True)
    parser.add_argument('--work-dir', type=Path, required=True)
    parser.add_argument('--archives', type=Path, required=True)
    parser.add_argument('--sites', nargs='*', help='only these sites, which is all by default')
    parser.add_argument('--attempts', type=int, default=3)
    refresh(parser.parse_args())


if __name__ == '__main__':
    sys.exit(main())
