#!/bin/bash
# run-w11-payload.sh — end-to-end Windows 11 FAT-payload validation harness.
#
# Boots a throwaway qcow2 overlay backed by win11-debloated.qcow2, attaches a
# partitioned FAT raw image as a removable USB drive, waits for the guest xshell
# command channel, locates X:\RUNTESTS.BAT on that drive, executes it, waits for
# the guest to shut down, then harvests RESULTS/ back from the raw image with
# pyfatfs.  The base image is never opened read-write and is never modified.
#
# Usage:
#   ./run-w11-payload.sh -s STAGEDIR [options]
#   ./run-w11-payload.sh -p PAYLOAD.raw [options]
#
# Options:
#   -s DIR        build a fresh payload image from DIR (must contain RUNTESTS.BAT)
#   -p IMAGE      use an existing payload image (the guest writes into it)
#   -n NAME       run prefix (default: w11test)
#   -t SECONDS    boot/channel timeout (default: 900)
#   -T SECONDS    RUNTESTS.BAT response timeout (default: 600)
#   -m MB         guest memory (default: 2048)
#   --smp N       vCPUs (default: 2)
#   --channel M   auto, reverse, or legacy (default: reverse)
#   --no-wait     refuse instead of waiting for another host qemu to finish
#
# Channel notes:
#   reverse = xshell5 inside the debloated image connects outbound to host
#             127.0.0.1:2324 through qemu's 10.0.2.2 host alias.  This is the
#             channel known to work with the debloated image.
#   legacy  = old guest listener on guest TCP 2323, reached through hostfwd
#             127.0.0.1:2323 and xshc.py's protocol.  auto probes both.
#
# Exit codes: 0 success + harvest, 2 usage/refusal, 3 payload/overlay error,
# 4 qemu start error, 10 channel timeout, 11 bad channel, 12 batch/channel error,
# 6 missing harvest path, 5 qemu did not exit cleanly.
set -uo pipefail
cd "$(dirname "$0")"

NAME=w11test
PAY=""
STAGE=""
BOOTWAIT=900
BATCHTMO=600
MEM=2048
SMP=2
CHANNEL=reverse
NOWAIT=0
QEMU_WAIT=${QEMU_WAIT:-1800}
SHUTDOWN_WAIT=${SHUTDOWN_WAIT:-300}

usage() { sed -n '1,45p' "$0"; exit 2; }

while [ $# -gt 0 ]; do
  case "$1" in
    -s) STAGE=$2; shift 2;;
    -p) PAY=$2; shift 2;;
    -n) NAME=$2; shift 2;;
    -t) BOOTWAIT=$2; shift 2;;
    -T) BATCHTMO=$2; shift 2;;
    -m) MEM=$2; shift 2;;
    --smp) SMP=$2; shift 2;;
    --channel) CHANNEL=$2; shift 2;;
    --no-wait) NOWAIT=1; shift;;
    -h|--help) usage;;
    *) echo "unknown argument: $1" >&2; usage;;
  esac
done

case "$CHANNEL" in auto|reverse|legacy) ;; *) echo "bad --channel $CHANNEL" >&2; exit 2;; esac
if [ -n "$STAGE" ] && [ -n "$PAY" ]; then echo "use either -s or -p, not both" >&2; exit 2; fi
if [ -z "$STAGE" ] && [ -z "$PAY" ]; then echo "need -s STAGEDIR or -p PAYLOAD.raw" >&2; exit 2; fi
if [ -n "$STAGE" ]; then
  [ -f "$STAGE/RUNTESTS.BAT" ] || [ -f "$STAGE/runtests.bat" ] || { echo "FATAL: $STAGE has no RUNTESTS.BAT" >&2; exit 3; }
  PAY="$NAME-payload.raw"
  python3 w11payload.py create "$PAY" "$STAGE" || exit 3
else
  [ -f "$PAY" ] || { echo "FATAL: payload missing: $PAY" >&2; exit 3; }
fi

OVERLAY="$NAME-overlay.qcow2"
VARS="$NAME-OVMF_VARS.fd"
PIDF="qemu-$NAME.pid"
MON="mon-$NAME.sock"
SERIAL="serial-$NAME.log"
XOUT="$NAME-xshell.out"
XERR="$NAME-xshell.err"
HAR="$NAME-harvest"
PKG="$NAME-harvest.tar.zst"

echo "=== w11-payload start $(date -u +%Y-%m-%dT%H:%M:%SZ) name=$NAME ==="

qemu_running() { ps -eo comm= 2>/dev/null | grep -q '^qemu-system-'; }
if qemu_running; then
  if [ "$NOWAIT" = 1 ]; then
    echo "REFUSE: another qemu is already running:" >&2
    ps -eo pid,etime,comm,args 2>/dev/null | grep '[q]emu-system' | head -3 >&2
    exit 2
  fi
  echo "another qemu is running; waiting up to ${QEMU_WAIT}s without touching it"
  startwait=$SECONDS
  while qemu_running; do
    if [ $((SECONDS-startwait)) -ge "$QEMU_WAIT" ]; then
      echo "REFUSE: qemu still busy after ${QEMU_WAIT}s" >&2
      exit 2
    fi
    ps -eo pid,etime,comm,args 2>/dev/null | grep '[q]emu-system' | head -1 | sed 's/^/waiting-for: /'
    sleep 15
  done
  echo "qemu slot is free; continuing"
fi

# A stale listener on 2324 makes the reverse channel impossible.  A stale listener
# on 2323 makes qemu's legacy hostfwd fail.  Never kill either automatically.
if [ "$CHANNEL" != "legacy" ] && ss -ltn 2>/dev/null | grep -q ':2324 '; then
  echo "REFUSE: host TCP 127.0.0.1:2324 is busy" >&2
  exit 2
fi
if [ "$CHANNEL" != "reverse" ] && ss -ltn 2>/dev/null | grep -q ':2323 '; then
  echo "REFUSE: host TCP 127.0.0.1:2323 is busy" >&2
  exit 2
fi

rm -f "$OVERLAY" "$VARS" "$PIDF" "$MON" "$SERIAL" "$XOUT" "$XERR"
./mk-w11-overlay.sh "$OVERLAY" || exit 3
cp /usr/share/OVMF/OVMF_VARS_4M.fd "$VARS" || { echo "FATAL: OVMF_VARS_4M.fd missing" >&2; rm -f "$OVERLAY"; exit 4; }

echo "launching qemu mem=${MEM}M smp=$SMP payload=$PAY"
qemu-system-x86_64 \
  -machine q35,accel=kvm -cpu host -smp "$SMP" -m "$MEM" \
  -drive if=pflash,format=raw,unit=0,file=/usr/share/OVMF/OVMF_CODE_4M.fd,readonly=on \
  -drive if=pflash,format=raw,unit=1,file="$VARS" \
  -device qemu-xhci,id=xhci -device usb-tablet \
  -drive file="$OVERLAY",if=ide,format=qcow2,media=disk \
  -drive file="$PAY",if=none,id=w11pay,format=raw,media=disk \
  -device usb-storage,drive=w11pay,removable=on \
  -netdev user,id=n0,hostfwd=tcp:127.0.0.1:2323-:2323 \
  -device e1000,netdev=n0 \
  -display none \
  -monitor unix:"$MON",server,nowait \
  -serial file:"$SERIAL" \
  -pidfile "$PIDF" \
  -daemonize
qrc=$?
if [ "$qrc" != 0 ]; then
  echo "FATAL: qemu failed to start rc=$qrc" >&2
  rm -f "$OVERLAY" "$VARS"
  exit 4
fi
echo "qemu started pid $(cat "$PIDF" 2>/dev/null) $(date -u +%Y-%m-%dT%H:%M:%SZ)"

# Wait for reverse xshell5 and/or legacy hostfwd xshell, then run the payload.
python3 - "$BOOTWAIT" "$BATCHTMO" "$CHANNEL" >"$XOUT" 2>"$XERR" <<'PYEOF'
import base64
import select
import socket
import sys
import time

bootwait = int(sys.argv[1])
batchtmo = int(sys.argv[2])
mode = sys.argv[3]

BOOT_BATCH = """@echo off\r
set "DRIVE="\r
for %%d in (D E F G H I J K L M N O P Q R S T U V W X Y Z) do (\r
  if not defined DRIVE if exist "%%d:\\RUNTESTS.BAT" set "DRIVE=%%d:"\r
)\r
echo WIN11_PAYLOAD_DRIVE=[%DRIVE%]\r
if not defined DRIVE (\r
  echo WIN11_NO_PAYLOAD_DRIVE_FOUND\r
  goto :end\r
)\r
call %DRIVE%\\RUNTESTS.BAT\r
:end\r
"""

IDENTITY_BATCH = "@echo off\r\nwhoami\r\nwhoami /groups | findstr /i \"S-1-16\"\r\nreg query \"HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System\" /v EnableLUA\r\n"


def exchange(conn, f, command, timeout):
    if isinstance(command, str):
        command = command.encode()
    conn.sendall(command + b"\n")
    conn.settimeout(timeout)
    out = b""
    while True:
        line = f.readline()
        if not line:
            raise RuntimeError("guest connection closed while reading output")
        stripped = line.rstrip(b"\r\n")
        if stripped == b"===" + b"EOF===":
            break
        if stripped.startswith(b"XSHELL3-DONE") or stripped.startswith(b"XSHELL-DONE"):
            break
        out += line
    return out.decode(errors="replace")


def b64cmd(conn, f, text, timeout):
    if isinstance(text, str):
        text = text.encode()
    return exchange(conn, f, "B64:" + base64.b64encode(text).decode(), timeout)


def validate_conn(conn):
    conn.settimeout(3)
    f = conn.makefile("rb")
    try:
        banner = f.readline()
    except Exception:
        try:
            conn.close()
        except OSError:
            pass
        return None, None, None
    if not banner.startswith(b"XSHELL"):
        try:
            conn.close()
        except OSError:
            pass
        return None, None, None
    return conn, f, banner


def try_legacy():
    try:
        conn = socket.create_connection(("127.0.0.1", 2323), timeout=1.2)
    except OSError:
        return None, None, None
    return validate_conn(conn)


listener = None
if mode in ("reverse", "auto"):
    listener = socket.socket()
    listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    listener.bind(("127.0.0.1", 2324))
    listener.listen(4)
    listener.setblocking(False)

deadline = time.monotonic() + bootwait
conn = f = banner = None
kind = None
next_legacy = 0.0
while time.monotonic() < deadline:
    now = time.monotonic()
    if listener is not None:
        try:
            r, _, _ = select.select([listener], [], [], 0.8)
        except InterruptedError:
            r = []
        if r:
            c, _addr = listener.accept()
            conn, f, banner = validate_conn(c)
            if conn is not None:
                kind = "reverse"
                break
    # qemu slirp may accept a hostfwd TCP connection before the guest service
    # exists and then produce no banner.  Probe legacy only occasionally so
    # those waits cannot starve the reverse-channel accept loop.
    if mode in ("legacy", "auto") and now >= next_legacy:
        conn, f, banner = try_legacy()
        next_legacy = time.monotonic() + 5.0
        if conn is not None:
            kind = "legacy"
            break

if listener is not None:
    try:
        listener.close()
    except OSError:
        pass

if conn is None:
    print("CHANNEL-TIMEOUT mode=%s after=%ds" % (mode, bootwait))
    sys.exit(10)

print("CHANNEL-UP kind=%s banner=%s" % (kind, banner.strip().decode(errors="replace")))
sys.stdout.flush()
rc = 0
try:
    print("----- identity -----")
    try:
        sys.stdout.write(b64cmd(conn, f, IDENTITY_BATCH, 25))
    except Exception as exc:
        print("identity-probe-error: %s" % exc)
    print("----- payload batch -----")
    sys.stdout.flush()
    out = b64cmd(conn, f, BOOT_BATCH, batchtmo)
    sys.stdout.write(out)
    if not out.endswith("\n"):
        sys.stdout.write("\n")
    print("----- payload batch EOF -----")
    sys.stdout.flush()
    if "OUTER_SAW_REBOOT_MARKER" not in out:
        try:
            exchange(conn, f, "shutdown /s /t 2", 10)
        except Exception:
            pass
except (socket.timeout, TimeoutError):
    print("BATCH-TIMEOUT after=%ds (batch may still be running in guest)" % batchtmo)
    rc = 12
except Exception as exc:
    print("CHANNEL-ERROR: %s" % exc)
    rc = 12

try:
    f.close()
except Exception:
    pass
try:
    conn.close()
except Exception:
    pass
sys.exit(rc)
PYEOF
CHANRC=$?
echo "channel rc=$CHANRC $(date -u +%Y-%m-%dT%H:%M:%SZ)"
[ -s "$XERR" ] && { echo "--- channel stderr ---"; cat "$XERR"; }

# Wait first for the batch's own shutdown.  Then use ACPI powerdown, and only as
# a last resort the qemu monitor's quit.  Never touch any qemu other than ours.
wait_exit() {
  local limit=$1 n=0
  while [ "$n" -lt "$limit" ]; do
    pgrep -F "$PIDF" >/dev/null 2>&1 || return 0
    sleep 2
    n=$((n+2))
  done
  return 1
}
moncmd() {
  # Round-1 lesson: the monitor command was lost when the socket was closed
  # immediately after send.  Settle properly: consume the greeting until the
  # (qemu) prompt, send the command, then read the echo/ack before closing.
  python3 - "$MON" "$1" <<'PYEOF' >/dev/null 2>&1
import socket, sys
def read_avail(s, budget):
    import time
    data = b""
    end = time.time() + budget
    while time.time() < end:
        try:
            chunk = s.recv(4096)
            if not chunk:
                break
            data += chunk
            if b"(qemu)" in data:
                return data, True
        except socket.timeout:
            break
        except OSError:
            break
    return data, False
try:
    s = socket.socket(socket.AF_UNIX)
    s.settimeout(3)
    s.connect(sys.argv[1])
    read_avail(s, 3)
    s.sendall(sys.argv[2].encode() + b"\n")
    cmd = sys.argv[2]
    if cmd == "quit":
        # qemu exits: the socket closes itself; wait briefly for that EOF.
        try:
            while s.recv(4096):
                pass
        except OSError:
            pass
    else:
        read_avail(s, 3)
    s.close()
except Exception:
    pass
PYEOF
}

QEMU_RC=0
if ! wait_exit "$SHUTDOWN_WAIT"; then
  echo "guest still running after ${SHUTDOWN_WAIT}s; requesting ACPI system_powerdown"
  moncmd system_powerdown
  if ! wait_exit 120; then
    echo "guest still running; monitor quit (throwaway overlay)"
    moncmd quit
    if ! wait_exit 20; then
      echo "ERROR: our qemu did not exit after monitor quit" >&2
      QEMU_RC=5
    fi
  fi
fi

if pgrep -F "$PIDF" >/dev/null 2>&1; then
  echo "ERROR: win11 qemu still running; leaving it alive for manual investigation" >&2
  exit 5
fi

echo "qemu exited; harvesting payload offline $(date -u +%Y-%m-%dT%H:%M:%SZ)"
rm -rf "$HAR" "$PKG"
mkdir -p "$HAR"
python3 w11payload.py harvest "$PAY" "$HAR" --path /RESULTS >"$NAME-harvest.log" 2>&1
HARRC=$?
cat "$NAME-harvest.log"
cp "$SERIAL" "$HAR/serial-win11-qemu.log" 2>/dev/null || true
cp "$XOUT" "$HAR/xshell.out" 2>/dev/null || true
cp "$XERR" "$HAR/xshell.err" 2>/dev/null || true
if command -v zstd >/dev/null 2>&1; then
  tar -cf - -C "$HAR" . 2>/dev/null | zstd -q -19 -o "$PKG" 2>/dev/null && sha256sum "$PKG" > "$NAME-harvest.sha256" 2>/dev/null || true
fi

echo "--- harvest files ---"
find "$HAR" -maxdepth 3 -type f -printf '%P %s bytes\n' 2>/dev/null | sort | head -80

if [ "$QEMU_RC" != 0 ]; then
  FINAL=$QEMU_RC
elif [ "$CHANRC" != 0 ]; then
  FINAL=$CHANRC
elif [ "$HARRC" != 0 ]; then
  FINAL=6
else
  FINAL=0
fi

rm -f "$OVERLAY" "$VARS" "$MON" "$PIDF"
echo "=== w11-payload done rc=$FINAL $(date -u +%Y-%m-%dT%H:%M:%SZ) harvest=$HAR ==="
exit "$FINAL"
