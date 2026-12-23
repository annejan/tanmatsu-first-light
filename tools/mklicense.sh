#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: CC0-1.0
#
# Writes metadata/LICENSE, the licence file that goes into the app
# repository package with the binary: an overview, then the full text of
# every licence in the binary. The BSD 2-Clause licence asks that its text
# travels with the binary.
#   tools/mklicense.sh

set -euo pipefail
cd "$(dirname "$0")/.."

rule() { printf '\n\n==============================================================================\n%s\n==============================================================================\n\n' "$1"; }

out=metadata/LICENSE
{
    cat <<'TEXT'
First Light
===========

First Light is a demo for the Tanmatsu.
Copyright (c) 2026 Anne Jan Brouwer.
Source: https://github.com/annejan/tanmatsu-first-light

The parts of the app have these licences:

1. The demo itself (src and main) is under the MIT licence.

2. Four components of tanmatsu-port-kit
   (https://github.com/annejan/tanmatsu-port-kit, a copy in port-kit) are
   built into the app. tpk_display and tpk_crashlog are under the MIT
   licence. tpk_audio and tpk_sdlog are under the BSD 2-Clause licence.
   All four are copyright (c) 2026 Anne Jan Brouwer.

The full text of both licences follows.
TEXT
    rule MIT
    cat LICENSE
    rule BSD-2-Clause
    sed 's/^Copyright (c) <year> <owner> *$/Copyright (c) 2026 Anne Jan Brouwer/' LICENSES/BSD-2-Clause.txt
} > "$out"
grep -q '<year>' "$out" && { echo "$out still has a placeholder"; exit 1; }
echo "$out: $(wc -c < "$out") bytes"
