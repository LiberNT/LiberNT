#!/bin/bash
# The host test of the WS-Discovery client (wsd_host_test.c): one compile, one run against the
# responder on the loopback. A compile and a run: on a shared host take the machine lock around
# it (flock -w 3600 <lock> -c 'bash run.sh'). The tree is never written: the outputs go to a
# temporary directory.
set -u
cd "$(dirname "$0")" || exit 1
OUT=${TMPDIR:-/tmp}/smbc-wsd-hosttest
mkdir -p "$OUT"
CC=${CC:-gcc}
# shellcheck disable=SC2086
"$CC" -g -O1 -fsanitize=address -fno-omit-frame-pointer -Wall -Wextra -DSMBC_DISCOVERY_HOST -I.. \
    wsd_host_test.c -o "$OUT/wsd_host_test" || exit 1
python3 wsd_responder.py 127.0.0.1 127.0.0.1 > "$OUT/responder.log" 2>&1 &
RESPONDER=$!
trap 'kill "$RESPONDER" 2>/dev/null' EXIT
sleep 0.5
ASAN_OPTIONS=detect_leaks=0 "$OUT/wsd_host_test" --responder
RESULT=$?
sleep 0.2
echo "--- responder log ---"
cat "$OUT/responder.log"
exit "$RESULT"
