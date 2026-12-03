#!/bin/sh
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
truncate -s 32M "$work/base"
"$2" -FQ -c 4096 "$work/base" >/dev/null 2>&1
dd if=/dev/zero bs=65536 count=2 2>/dev/null | tr '\000' x > "$work/payload"
"$3" "$work/base" "$work/payload" /payload
for compressed in 0 1; do
    if [ "$compressed" = 1 ]; then
        "$5" --set-compression "$work/base" /payload 1
    fi
    for recovery in recovered uncertain; do
        cp --sparse=always "$work/base" "$work/test"
        "$1" "$work/test" "$recovery"
        "$4" "$work/test" /payload > "$work/reopened"
        cmp "$work/payload" "$work/reopened"
    done
done
