#!/usr/bin/env python3

# Copyright 2025 The Helium Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.
"""
Replaces Chromium resources with Helium assets.
"""

from pathlib import Path
import shutil
import sys


def copy_resources(resource_list, resource_dir, chromium_dir):
    """Copy each listed Helium asset to its targets in the Chromium tree."""
    resource_dir = Path(resource_dir)
    chromium_dir = Path(chromium_dir)

    with open(resource_list, 'r', encoding='utf-8') as file:
        for line_number, line in enumerate(file, start=1):
            line = line.strip()
            if not line or line.startswith('#'):
                continue

            line_parts = line.split()

            if len(line_parts) != 2:
                raise ValueError(f"Line {line_number} in the resource file is invalid.")

            asset, target = line_parts
            source = resource_dir / asset

            # "stub.png components/resources/default_*_percent/autofill/**/*.png"
            # replaces all Autofill PNGs at every scale with one transparent pixel.
            if '*' in target:
                destinations = sorted(chromium_dir.glob(target))
                # Chromium may have moved the files since the last update.
                if not destinations:
                    raise ValueError(f"Line {line_number}: no resources matched {target}")
            else:
                destinations = [chromium_dir / target]

            for dest in destinations:
                shutil.copyfile(source, dest)
                print(f"Copied {asset} to {dest.relative_to(chromium_dir)}")


def main():
    """CLI entrypoint"""
    if len(sys.argv) != 4:
        print(
            "Usage: python3 replace_resources.py <helium_resources.txt> " \
            "<resources_dir> <chromium_src_dir>"
        )
        sys.exit(1)

    resource_list = sys.argv[1]
    resource_dir = sys.argv[2]
    chromium_dir = sys.argv[3]

    copy_resources(resource_list, resource_dir, chromium_dir)


if __name__ == "__main__":
    main()
