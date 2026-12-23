#!/bin/sh
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: CC0-1.0
# The README's pictures, made on the PC as the panel shows them (800x480, with the words):
# tools/stills.sh [DIR]   (default docs). Needs desktop/light (make -C desktop) and ffmpeg.
# Each picture is the last of a third of a second of film, so the glow of the picture before it is right.
set -e
dir=$(dirname "$0")/..; out=${1:-$dir/docs}; raw=$(mktemp --suffix=.raw); mkdir -p "$out"
for shot in title:20.5 dive:30.2 town:46.8 aurora:53 balloons:94 sunrise:101.5 coast:116.5 day:142; do
    name=${shot%%:*}; t=${shot##*:}
    "$dir/desktop/light" large 30 "$raw" "$(awk "BEGIN { print $t - 0.34 }")" "$t" 2>/dev/null
    n=$(( $(stat -c %s "$raw") / 768000 ))
    ffmpeg -v error -y -f rawvideo -pix_fmt rgb565le -s 800x480 -i "$raw" -vf "select=eq(n\,$((n - 1)))" -frames:v 1 "$out/$name.png"
done
rm -f "$raw"
