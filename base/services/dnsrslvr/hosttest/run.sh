#!/bin/bash
# Host unit test of the LLMNR codec (llmnr_core.h) against llmnr_responder.py, with one mutation
# per check: the id check and the case-insensitive match. Run under the machine lock:
#   flock -w 3600 /tmp/smb-machine.lock -c "bash base/services/dnsrslvr/hosttest/run.sh [outdir]"
# Exit 0 when the unmutated test passed and every mutation was caught.
set -u
cd "$(dirname "$0")" || exit 2
OUT=${1:-/tmp/llmnr-hosttest}
CC=${CC:-cc}
mkdir -p "$OUT" || exit 2

build() {   # $1 = binary, $2 = the directory llmnr_core.h comes from
    $CC -std=gnu99 -Wall -Wextra -Werror -O1 -g -I"$2" -o "$1" llmnr_host_test.c
}

run() {     # $1 = binary, $2 = log; the responder drops the first query for nas-box
    python3 llmnr_responder.py --bind 127.0.0.1 --names winpc,nas-box --address 10.0.2.2 --drop nas-box=1 \
        2>"$2.responder.log" &
    RESP=$!
    sleep 0.5
    "$1" 127.0.0.1 10.0.2.2 >"$2" 2>&1
    RC=$?
    kill $RESP 2>/dev/null
    wait $RESP 2>/dev/null
    return $RC
}

mutate() {  # $1 = "old => new" (the old text must be unique), $2 = directory of the mutated header
    mkdir -p "$2"
    python3 - "$1" "$2" <<'EOF'
import sys, pathlib
old, new = sys.argv[1].split("=>")
src = pathlib.Path("../llmnr_core.h").read_text()
assert src.count(old) == 1, "mutation anchor not unique: %r" % old
pathlib.Path(sys.argv[2], "llmnr_core.h").write_text(src.replace(old, new))
EOF
}

Status=0
build "$OUT/llmnr_host_test" .. || exit 2
if run "$OUT/llmnr_host_test" "$OUT/test.log"; then
    echo "unmutated: PASS ($(tail -1 "$OUT/test.log"))"
else
    echo "unmutated: FAIL"
    cat "$OUT/test.log"
    Status=1
fi
echo "responder log:"; cat "$OUT/test.log.responder.log"

for M in "M1 id check:Packet[1]) != Id)=>Packet[1]) != Id && 0)" \
         "M2 case:return Ch >= 'A' && Ch <= 'Z' ? Ch + ('a' - 'A') : Ch;=>return Ch;"; do
    Name=${M%%:*}
    mutate "${M#*:}" "$OUT/${Name// /_}" || { echo "$Name: mutation failed"; Status=1; continue; }
    build "$OUT/${Name// /_}/llmnr_host_test" "$OUT/${Name// /_}" || { echo "$Name: build failed"; Status=1; continue; }
    if run "$OUT/${Name// /_}/llmnr_host_test" "$OUT/${Name// /_}/test.log"; then
        echo "$Name: NOT CAUGHT"
        Status=1
    else
        echo "$Name: caught ($(grep -c '^FAIL' "$OUT/${Name// /_}/test.log") failing case(s): $(grep '^FAIL' "$OUT/${Name// /_}/test.log" | cut -c6- | tr '\n' ';'))"
    fi
done
exit $Status
