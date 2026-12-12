#!/bin/sh
# PROJECT:     LiberNT cppcheck hardening
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Run the documented per-diff cppcheck hardening with the LiberNT library and addon
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
#
# Usage: cppcheck-libernt.sh [build-dir] file...
#   build-dir  CMake build directory for the compile database
#              (default: output-Clang-amd64-debug)
#   file       changed C/C++ file, one --file-filter glob each
#              (example: '*/ntos/alpc/alpcport.c')
#
# The compile database is written to /tmp/compdb.json as documented in
# AGENTS.md; reuse an existing one by placing it there beforehand.

set -e

BUILDDIR=output-Clang-amd64-debug
case "${1:-}" in
    output-*|*output-*)
        BUILDDIR=$1; shift ;;
    *)
        if [ -n "${1:-}" ] && [ -f "$1/CMakeCache.txt" ]; then
            BUILDDIR=$1; shift
        fi ;;
esac

if [ $# -eq 0 ]; then
    echo "usage: $0 [build-dir] file..." >&2
    exit 2
fi

SCRIPTDIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)

if [ ! -f /tmp/compdb.json ]; then
    if [ ! -f "$BUILDDIR/build.ninja" ]; then
        echo "$0: $BUILDDIR is not a configured ninja build directory" >&2
        exit 2
    fi
    # cppcheck rejects the database when a generated file in it is missing,
    # which they all are before the build produces them; keep only the
    # entries whose file exists
    ninja -C "$BUILDDIR" -t compdb | python3 -c '
import json, os, sys
db = json.load(sys.stdin)
db = [e for e in db if e.get("command") and os.path.exists(
    e["file"] if os.path.isabs(e["file"]) else os.path.join(e["directory"], e["file"]))]
json.dump(db, sys.stdout)
' > /tmp/compdb.json
fi

FILTERARGS=
for f in "$@"; do
    case "$f" in
        \**) ;;
        *)  f="*/$f" ;;
    esac
    FILTERARGS="$FILTERARGS
--file-filter=$f"
done

echo "$FILTERARGS" | {
    set -- --project=/tmp/compdb.json \
        -D_WIN32 -D_WIN64 -D_M_AMD64 -D__x86_64__ -D__clang__ -D__GNUC__=4 \
        '-D__has_cpp_attribute(x)=0' '-D__has_builtin(x)=0' '-D__has_attribute(x)=0' '-D__has_feature(x)=0' \
        --library="$SCRIPTDIR/libernt.cfg" \
        --addon="$SCRIPTDIR/libernt_checks.py" \
        --enable=warning,performance,portability --platform=win64 --inline-suppr --quiet
    while IFS= read -r filter; do
        [ -n "$filter" ] && set -- "$@" "$filter"
    done
    exec cppcheck "$@"
}
