# Copyright 2026 The Helium Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.
"""Helpers for running crossbench against a Helium build."""

import json
import os
import subprocess
import sys
from pathlib import Path

import browsing
from setup import CHROMIUM_VERSION, venv_bin

LAUNCHER = Path(__file__).resolve().parent / 'crossbench_launcher.py'

MIN_PAGE_BYTES = 2048


def exe(name):
    """Returns the file name of an executable on this platform"""
    return f'{name}.exe' if sys.platform == 'win32' else name


def browser_path(build_dir):
    """Returns the browser in build_dir"""
    if sys.platform == 'darwin':
        return build_dir / 'Helium.app'

    if sys.platform == 'win32':
        return build_dir / 'chrome.exe'

    return build_dir / 'helium'


def write_browser_config(name, build_dir, path):
    """Writes a crossbench browser config for build_dir, and returns its path"""
    # HTTPS_PROXY is for the recorder, and a proxy would load replayed sites live
    flags = {'--ignore-gpu-blocklist': '', '--no-proxy-server': ''}
    if os.environ.get('HELIUM_PGO_NO_SANDBOX'):
        flags['--no-sandbox'] = ''

    config = {
        'flags': {
            'helium': flags
        },
        'browsers': {
            name: {
                'path': str(browser_path(build_dir)),
                'type': 'chromium',
                # macOS and Windows report Helium's own version, not Chromium's
                'version': CHROMIUM_VERSION,
                'driver': {
                    'path': str(build_dir / exe('chromedriver'))
                },
                'flags': ['helium'],
            },
        },
    }
    path.write_text(json.dumps(config, indent=2), encoding='utf-8')
    return path


def wpr_args(tools):
    """Builds wpr if needed, and returns the crossbench arguments that use it"""
    # crossbench can only build it in a gclient checkout
    source = tools / 'crossbench' / 'third_party' / 'webpagereplay'
    binary = source / exe('wpr')
    if not binary.exists():
        env = dict(os.environ, GOPATH=str(tools / 'gopath'), GOCACHE=str(tools / 'gocache'))
        subprocess.run(['go', 'build', '-o', binary, './src/wpr.go'],
                       cwd=source,
                       env=env,
                       check=True)

    return ['--bin-override', f'wpr={binary}']


def benchmark_args(name, tools):
    """Returns the crossbench arguments of a benchmark"""
    if name == 'speedometer3':
        return ['speedometer3.1', f'--local-file-server={tools / "speedometer"}']

    if name == 'jetstream3':
        return ['jetstream3.0', f'--local-file-server={tools / "jetstream"}']

    if name == 'motionmark':
        return ['motionmark1.3.1']

    raise ValueError(f'unknown benchmark: {name}')


def crossbench_command(tools, browser_config, out_dir, *args):
    """Returns the command that runs crossbench with args"""
    return [
        venv_bin(tools / 'venv', 'python'),
        LAUNCHER,
        tools / 'crossbench',
        *args,
        f'--browser-config={browser_config}',
        '--no-splash',
        '--env-validation=warn',
        '--out-dir',
        out_dir,
    ]


def load_site(tools, browser_config, site, output, *extra, env=None):
    """Loads one site with crossbench, and returns what went wrong, or None"""
    config = output.parent / f'{site}.json'
    config.write_text(json.dumps(browsing.page_config([site]), indent=2), encoding='utf-8')
    cmd = crossbench_command(tools, browser_config, output, 'loading', f'--page-config={config}',
                             '--probe=performance.entries', *extra)
    returncode = subprocess.run(cmd, env=env, cwd=tools / 'crossbench', check=False).returncode
    if returncode:
        return f'crossbench exited with {returncode}'

    return page_problem(output)


def page_problem(output):
    """Returns what is wrong with the page loaded into output, or None"""
    files = list(output.glob('*/stories/*/*/0_default/performance.entries.json'))
    if not files:
        return 'it did not load'

    data = json.loads(files[0].read_text(encoding='utf-8'))
    status = data.get('navigation/responseStatus')
    if not status or status >= 400:
        return f'status {status}'

    size = data.get('navigation/decodedBodySize') or 0
    if size < MIN_PAGE_BYTES:
        return f'only {size} bytes'

    return None
