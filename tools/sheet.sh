#!/bin/sh
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: CC0-1.0
# A sheet of pictures from the film, made on the PC: tools/sheet.sh FROM TO COUNT OUT.png [COLUMNS]
# (seconds; COUNT pictures evenly between them). Needs desktop/light (make -C desktop) and ffmpeg.
# LARGE=1 tools/sheet.sh ...: the pictures as the panel shows them, 800x480 with the words (each at half
# size on the sheet; LARGE=2: at full size).
set -e
from=$1; to=$2; n=$3; out=$4; cols=${5:-4}
dir=$(dirname "$0")/..; raw=$(mktemp --suffix=.raw)
fps=$(awk "BEGIN { printf \"%.6f\", $n / ($to - $from) }")
rows=$(( (n + cols - 1) / cols ))
if [ -n "$LARGE" ]; then
    "$dir/desktop/light" large "$fps" "$raw" "$from" "$to" 2>/dev/null
    [ "$LARGE" = 2 ] && scale="" || scale="scale=400:240:flags=area,"
    ffmpeg -v error -y -f rawvideo -pix_fmt rgb565le -s 800x480 -i "$raw" -vf "${scale}tile=${cols}x${rows}:padding=2" -frames:v 1 "$out"
else
    "$dir/desktop/light" "$fps" "$raw" "$from" "$to" 2>/dev/null
    ffmpeg -v error -y -f rawvideo -pix_fmt rgb565le -s 400x240 -i "$raw" -vf "tile=${cols}x${rows}:padding=2" -frames:v 1 "$out"
fi
rm -f "$raw"
