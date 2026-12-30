#!/usr/bin/env bash

set -eu

uv run yapf --style "$(dirname $(readlink -f $0))/.style.yapf" -rpi $@
