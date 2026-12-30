#!/usr/bin/env bash

set -eu

_root_dir=$(dirname $(dirname $(readlink -f $0)))
uv run yapf --style "$_root_dir/.style.yapf" -e '*/third_party/*' -rpi "$_root_dir/utils"
