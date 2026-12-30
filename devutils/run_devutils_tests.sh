#!/usr/bin/env bash

set -eu

_root_dir=$(dirname $(dirname $(readlink -f $0)))
cd ${_root_dir}/devutils
uv run pytest -c ${_root_dir}/devutils/pytest.ini
