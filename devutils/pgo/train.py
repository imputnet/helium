#!/usr/bin/env python3

# Copyright 2026 The Helium Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.
"""
Trains a PGO profile on an instrumented Helium build.

    setup.py --for train --tools <tools>
    <tools>/venv/bin/python train.py run -C <build dir> --tools <tools> --work-dir <work dir>
    setup.py --for merge --tools <tools>
    train.py merge --llvm-profdata <tools>/llvm/bin/llvm-profdata --work-dir <work dir> -o <file>
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import browsing
import common
from setup import CHROMIUM_VERSION

UI_SCRIPT = Path(__file__).resolve().parent / 'ui.sh'

BENCHMARKS = ('speedometer3', 'jetstream3', 'motionmark')

DEFAULT_SHARES = {
    'speedometer3': 45,
    'jetstream3': 20,
    'browsing': 25,
    'motionmark': 5,
    'ui': 5,
}


def default_workloads():
    """Returns the workloads that run unless told otherwise"""
    workloads = [*BENCHMARKS, 'browsing']
    if sys.platform == 'linux':
        workloads.append('ui')

    return workloads


def parse_shares(value):
    """Parses a list of name:share"""
    shares = {}
    for item in value.split(','):
        name, _, share = item.partition(':')
        shares[name] = float(share)

    return shares


def profile_env(work_dir):
    """Returns the environment that writes profiles into work_dir"""
    profraw_dir = work_dir / 'profraw'
    profraw_dir.mkdir(parents=True, exist_ok=True)
    return dict(os.environ, LLVM_PROFILE_FILE=str(profraw_dir / 'default-%2m.profraw'))


def driver_profiles(args):
    """Returns how the names of the profiles that chromedriver writes start"""
    work_dir = args.work_dir / 'chromedriver'
    shutil.rmtree(work_dir, ignore_errors=True)
    subprocess.run([args.build_dir / common.exe('chromedriver'), '--version'],
                   env=profile_env(work_dir),
                   check=True,
                   capture_output=True)
    return {path.name.rpartition('_')[0] for path in (work_dir / 'profraw').glob('*.profraw')}


def run_attempt(name, args, browser_config, work_dir):
    """Runs a benchmark or the ui workload once, and returns its exit code"""
    shutil.rmtree(work_dir, ignore_errors=True)
    env = profile_env(work_dir)

    if name == 'ui':
        cmd = [UI_SCRIPT, common.browser_path(args.build_dir), work_dir / 'user-data']
        return subprocess.run(cmd, env=env, check=False).returncode

    cmd = common.crossbench_command(args.tools, browser_config, work_dir / 'crossbench',
                                    *common.benchmark_args(name, args.tools))
    return subprocess.run(cmd, env=env, cwd=args.tools / 'crossbench', check=False).returncode


def run_browsing(args, browser_config, work_dir):
    """Loads each site, from its recording when there is one"""
    shutil.rmtree(work_dir, ignore_errors=True)
    env = profile_env(work_dir)

    recorded = {
        site
        for site in browsing.SITES if args.archives and (args.archives / f'{site}.wprgo').exists()
    }
    sites = [site for site in browsing.SITES if site in recorded or not args.recorded_only]
    if not sites:
        raise RuntimeError('there are no recorded sites')

    print(f'{len(recorded)} of {len(sites)} sites are recorded', flush=True)
    wpr = common.wpr_args(args.tools) if recorded else []
    failed = []
    for site in sites:
        network = [f'--network={args.archives / f"{site}.wprgo"}', *wpr] if site in recorded else []
        problem = common.load_site(args.tools,
                                   browser_config,
                                   site,
                                   work_dir / site,
                                   *network,
                                   env=env)
        print(f'  {site}: {problem or "loaded"}', flush=True)
        if problem:
            failed.append(site)

    # mostly error pages are not worth a profile
    if len(failed) * 2 > len(sites):
        raise RuntimeError(f'{len(failed)} of {len(sites)} pages failed: {", ".join(failed)}')


def run_workload(name, args, browser_config):
    """Runs a workload, and fails when it produced no profiles"""
    work_dir = args.work_dir / name
    if name == 'browsing':
        run_browsing(args, browser_config, work_dir)
    else:
        # a failed run has only profiled startup
        for attempt in range(1, args.retries + 1):
            returncode = run_attempt(name, args, browser_config, work_dir)
            if returncode == 0:
                break

            print(f'warning: {name} exited with {returncode}, attempt {attempt} of {args.retries}',
                  flush=True)
        else:
            raise RuntimeError(f'{name} failed {args.retries} times')

    profraw_dir = work_dir / 'profraw'
    for prefix in args.driver_profiles:
        for path in profraw_dir.glob(f'{prefix}_*.profraw'):
            path.unlink()

    if not any(profraw_dir.glob('*.profraw')):
        raise RuntimeError(f'{name} produced no profiles')


def run(args):
    """Runs the workloads against an instrumented build"""
    args.build_dir = args.build_dir.resolve()
    args.tools = args.tools.resolve()
    args.work_dir = args.work_dir.resolve()
    args.work_dir.mkdir(parents=True, exist_ok=True)

    if args.archives:
        args.archives = args.archives.resolve()

    (args.work_dir / 'chromium_version.txt').write_text(f'{CHROMIUM_VERSION}\n', encoding='utf-8')
    args.driver_profiles = driver_profiles(args)

    browser_config = common.write_browser_config('helium', args.build_dir,
                                                 args.work_dir / 'browser.json')
    for name in args.workloads:
        print(f'running {name}', flush=True)
        run_workload(name, args, browser_config)


def llvm_profdata(args, *cmd):
    """Runs llvm-profdata"""
    return subprocess.run([args.llvm_profdata, *cmd], check=True, stdout=subprocess.PIPE, text=True)


def total_count(args, profdata):
    """Returns the sum of all counters in profdata"""
    summary = llvm_profdata(args, 'show', profdata).stdout
    return int(re.search(r'Total count: (\d+)', summary).group(1))


def merge_weights(totals, shares):
    """Returns the weights that give each profile its share of the merged one"""
    per_count = {name: shares[name] / totals[name] for name in totals}
    scale = 10 / min(per_count.values())
    return {name: round(value * scale) for name, value in per_count.items()}


def merge(args):
    """Merges the profiles of the workloads, weighted by their shares"""
    work_dir = args.work_dir.resolve()

    profiles = {}
    for name in args.shares:
        profraws = sorted((work_dir / name / 'profraw').glob('*.profraw'))
        if not profraws:
            print(f'no profiles for {name}, skipping')
            continue

        profdata = work_dir / f'{name}.profdata'
        llvm_profdata(args, 'merge', '--failure-mode=all', '-o', profdata, *profraws)
        profiles[name] = profdata

    totals = {name: total_count(args, profdata) for name, profdata in profiles.items()}
    weights = merge_weights(totals, args.shares)
    print(f'merge weights: {weights}')

    inputs = [f'--weighted-input={weights[name]},{profdata}' for name, profdata in profiles.items()]
    llvm_profdata(args, 'merge', '-o', args.output, *inputs)
    print(f'wrote {args.output}')


def main():
    """CLI entrypoint"""
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    subparsers = parser.add_subparsers(dest='command', required=True)

    run_parser = subparsers.add_parser('run', help='run workloads against an instrumented build')
    run_parser.add_argument('-C', '--build-dir', type=Path, required=True)
    run_parser.add_argument('--tools', type=Path, required=True, help='directory from setup.py')
    run_parser.add_argument('--work-dir', type=Path, required=True)
    run_parser.add_argument('--workloads',
                            type=lambda value: value.split(','),
                            default=default_workloads())
    run_parser.add_argument('--retries',
                            type=int,
                            default=3,
                            help='how many times to try a workload that fails')
    run_parser.add_argument('--archives',
                            type=Path,
                            help='the recorded sites to replay, from archive.py, and the sites '
                            'that have no recording here are loaded from the network')
    run_parser.add_argument('--recorded-only',
                            action='store_true',
                            help='leave out the sites that have no recording, so that every run '
                            'loads the same pages')
    run_parser.set_defaults(func=run)

    merge_parser = subparsers.add_parser('merge', help='merge the profiles of finished runs')
    merge_parser.add_argument('--llvm-profdata', type=Path, required=True)
    merge_parser.add_argument('--work-dir', type=Path, required=True)
    merge_parser.add_argument('-o', '--output', type=Path, required=True)
    merge_parser.add_argument('--shares',
                              type=parse_shares,
                              default=DEFAULT_SHARES,
                              help='name:share list, where share is the relative part of the '
                              'merged profile that the workload is meant to have')
    merge_parser.set_defaults(func=merge)

    args = parser.parse_args()
    args.func(args)


if __name__ == '__main__':
    sys.exit(main())
