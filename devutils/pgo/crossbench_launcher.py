#!/usr/bin/env python3

# Copyright 2026 The Helium Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.
"""Runs crossbench with the fixes that Helium needs."""

import mimetypes
import sys
from pathlib import Path


def fix_mime_types():
    """Makes python serve scripts with the right MIME types"""
    mimetypes.init()
    for suffix, mime in (('.js', 'text/javascript'), ('.mjs', 'text/javascript'),
                         ('.css', 'text/css'), ('.json', 'application/json'),
                         ('.wasm', 'application/wasm'), ('.svg', 'image/svg+xml')):
        mimetypes.add_type(mime, suffix)


def fix_psutil():
    """Makes psutil.cpu_freq exist on Apple Silicon"""
    # pylint: disable=import-outside-toplevel,import-error
    import psutil

    if not hasattr(psutil, 'cpu_freq'):

        def cpu_freq(percpu=False):
            raise RuntimeError('cpu_freq is not available on this platform')

        psutil.cpu_freq = cpu_freq


def main():
    """CLI entrypoint"""
    fix_mime_types()
    fix_psutil()

    crossbench = Path(sys.argv[1]).resolve()
    sys.path.insert(0, str(crossbench))

    # pylint: disable=import-outside-toplevel,import-error
    from crossbench.cli.cli import CrossBenchCLI

    CrossBenchCLI().run(sys.argv[2:])


if __name__ == '__main__':
    main()
