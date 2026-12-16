#!/bin/sh
# PROJECT:     LiberNT build tools
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check configure.sh argument handling before toolchain setup
# COPYRIGHT:   Copyright 2026 LiberNT
set -eu
tmp=$(mktemp -d)
tmp=$(cd "$tmp" && pwd -P)
trap 'rm -rf "$tmp"' EXIT
cp configure.sh "$tmp/"
cd "$tmp"
export HOME="$tmp" ROSBE_DOCKER_ACTIVE=0
mkdir .rosconfig
failed=0
check() {
    expected=$1
    pattern=$2
    shift 2
    status=0
    "${TEST_SHELL:-sh}" configure.sh "$@" >out 2>&1 || status=$?
    if [ "$status" != "$expected" ] || ! grep -q "$pattern" out ||
       { [ "$pattern" = "unsupported architecture" ] && grep -q "^Usage:" out; } ||
       grep -q 'no RosBE' out || [ ! -d .rosconfig ]; then
        echo "FAIL $* (exit $status)"
        cat out >&2
        failed=1
    fi
}
check 0 '^Usage:' --help
check 0 '^Usage:' -h
check 0 '^Usage:' --arch=x64 --help
check 1 '^Usage:' --unknown
check 1 'missing architecture' -a
check 1 'missing CMake argument' -D
check 0 '^Usage:' -a arm64 -D FOO=bar --help
export ROSBE_DOCKER_ACTIVE=1
check 1 'unsupported architecture' --arch=bad --help
check 1 'unsupported architecture' -a bad --help
check 1 'unsupported architecture' --arch= --help
exit "$failed"
