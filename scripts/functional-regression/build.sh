#!/usr/bin/env bash
# PROJECT:     LiberNT functional regression tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Cross-build the functional regression guest helpers
# COPYRIGHT:   Copyright 2026 LiberNT contributors
set -eu
cd "$(dirname "$0")"
mkdir -p bin
cc=("${CC:-x86_64-w64-mingw32-gcc}")
if [[ -n "${ZIG:-}" ]]; then
  cc=("$ZIG" cc -target x86_64-windows-gnu)
fi
flags=(-Os -std=c11 -DUNICODE -D_UNICODE -DWINVER=0x0600 -D_WIN32_WINNT=0x0600 -municode -Wall -Wextra -s)
for n in regress tui page; do
    "${cc[@]}" "${flags[@]}" src/"$n".c -o bin/"$n".exe -luser32
done
"${cc[@]}" "${flags[@]}" src/probe.c src/steps.c -o bin/guitest.exe -luser32
