#!/bin/sh
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: CC0-1.0
# The map from above with the shots' ways: tools/map.sh OUT.png
set -e
dir=$(dirname "$0")/..; raw=$(mktemp --suffix=.raw)
cc -O2 -ffast-math -fno-finite-math-only -Wno-misleading-indentation -o "$dir/desktop/mapview" "$dir/desktop/map.c" "$dir"/src/*.c -lm -lpthread
"$dir/desktop/mapview" "$raw"
ffmpeg -v error -y -f rawvideo -pix_fmt rgb565le -s 1024x1024 -i "$raw" -frames:v 1 "$1"; rm -f "$raw"
