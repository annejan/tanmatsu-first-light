#!/bin/sh
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: CC0-1.0
# The whole film as a video, made on the PC: tools/video.sh OUT.mp4 [FPS] [FROM TO]
# 800x480 as the panel shows it (the picture scaled, the words over it), with the music. 30 pictures a
# second if FPS is not given. Needs desktop/light (make -C desktop) and ffmpeg with libx264.
set -e
out=${1:?tools/video.sh OUT.mp4 [FPS] [FROM TO]}; fps=${2:-30}; from=${3:-0}; to=${4:-}
dir=$(dirname "$0")/..; wav=$(mktemp --suffix=.wav)
"$dir/desktop/light" wav "$wav"
if [ -n "$to" ]; then span="$from $to"; cut="-ss $from -t $(awk "BEGIN { print $to - $from }")"; else span=""; cut=""; fi
"$dir/desktop/light" large "$fps" - $span | ffmpeg -v error -stats -y -f rawvideo -pix_fmt rgb565le -s 800x480 -r "$fps" -i pipe:0 $cut -i "$wav" \
    -c:v libx264 -preset slow -crf 16 -pix_fmt yuv420p -c:a aac -b:a 192k -shortest -movflags +faststart "$out"
rm -f "$wav"
