#!/bin/sh
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Link a host test on macOS with every symbol nothing defines at address 0, as --unresolved-symbols=ignore-all does
# COPYRIGHT:   Copyright 2026 LiberNT
#
# link-unresolved.sh <program> <link command>...
# ld64 has no such option, but a symbol of a weakly linked library that is not there at run time has address 0. The first
# link finds the unresolved symbols, and the second one takes them from the description of a library that never exists.

set -e
Program=$1
shift
"$@" -Wl,-undefined,dynamic_lookup
Symbols=$(nm -m "$Program" | sed -n 's/^.*(undefined).* external \([^ ]*\) (dynamically looked up)$/\1/p' | sort -u)
[ -n "$Symbols" ] || exit 0
Stub=$Program.unresolved.tbd
{
    echo '--- !tapi-tbd'
    echo 'tbd-version: 4'
    echo 'targets: [ arm64-macos, arm64e-macos, x86_64-macos ]'
    echo "install-name: '/nonexistent/libhostunresolved.dylib'"
    echo 'exports:'
    echo '  - targets: [ arm64-macos, arm64e-macos, x86_64-macos ]'
    echo '    symbols: ['
    echo "$Symbols" | sed "s/.*/      '&',/; \$s/,\$/ ]/"
    echo '...'
} > "$Stub"
"$@" -Wl,-weak_library,"$Stub"
