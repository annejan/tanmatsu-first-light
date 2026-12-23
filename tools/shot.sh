#!/bin/sh
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: CC0-1.0
# The panel's own picture as a PNG, the right way up: tools/shot.sh IN.raw OUT.png
# IN.raw is what the badge writes to /sd/firstlight/ when autorun.txt has "shot" as its fourth word
# (main/main.c): the panel's framebuffer with the words on it, 480x800 RGB565, a quarter turn.
set -e
ffmpeg -v error -y -f rawvideo -pix_fmt rgb565le -s 480x800 -i "${1:?tools/shot.sh IN.raw OUT.png}" -vf transpose=2 -frames:v 1 "${2:?tools/shot.sh IN.raw OUT.png}"
