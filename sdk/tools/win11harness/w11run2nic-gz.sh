#!/bin/bash
# w11run.sh — reliable win11 command-execution harness (reverse-xshell channel).
# Boots a throwaway overlay chained on the debloated image with reverse xshell
# baked in (win11-debloated.qcow2 <- w11run-ovl.qcow2), waits for the guest to
# reverse-connect outbound to 10.0.2.2:2324 (firewall-proof, no hostfwd needed),
# runs commands, streams their output to stdout. NO keystrokes, NO GUI.
# The base image is never modified (backing files open read-only).
#
# Usage:
#   w11run.sh [opts] -e "batch command"      run one batch command line
#   w11run.sh [opts] scriptfile.bat          run a batch file (whole file, one round trip)
#   w11run.sh [opts] < scriptfile.bat        batch from stdin
#   w11run.sh [opts] -u local.exe [-u l2.exe:r.exe] -e "C:\pl\local.exe"
#   w11run.sh [opts] -g 'C:\pl\out.txt':local-out.txt ...
# opts: -t bootwait(540s) -T cmdtimeout(120s) -k keep-vm -v verbose
# exit: 0 ok, 2 refused usage/busy, 3 overlay, 4 qemu, 10 channel timeout, 11-13 channel error, 12 cmd error
set -uo pipefail
cd "$(dirname "$0")"

BOOTWAIT=720; CMDTMO=120; KEEP=0; VERBOSE=0
UPFILE=w11run-ups.txt; DLFILE=w11run-dls.txt; CMDFILE=w11run-cmds.json
rm -f "$UPFILE" "$DLFILE" "$CMDFILE"
declare -a CMDARR=()
while [ $# -gt 0 ]; do
  case "$1" in
    -t) BOOTWAIT=$2; shift 2;;
    -T) CMDTMO=$2; shift 2;;
    -k) KEEP=1; shift;;
    -v) VERBOSE=1; shift;;
    -u) echo "$2" >> "$UPFILE"; shift 2;;
    -g) echo "$2" >> "$DLFILE"; shift 2;;
    -e) CMDARR+=("$2"); shift 2;;
    *)  if [ -f "$1" ]; then CMDARR+=("$(cat "$1")"); else CMDARR+=("$1"); fi; shift;;
  esac
done
if [ ${#CMDARR[@]} -eq 0 ] && [ ! -t 0 ]; then CMDARR+=("$(cat)"); fi
if [ ${#CMDARR[@]} -eq 0 ]; then echo "no command given (-e, file, or stdin)" >&2; exit 2; fi

# serialize commands to json (python for correct escaping)
python3 - "${CMDARR[@]}" <<'PYEOF'
import sys, json
json.dump(sys.argv[1:], open("w11run-cmds.json","w"))
PYEOF

echo "=== w11run start $(date -u +%H:%M:%S) ===" >&2
QC=$(ps -eo comm= 2>/dev/null | grep -c '^qemu-system-' || true)
if [ "$QC" -ge 2 ]; then
  echo "REFUSE: $QC qemu already running (cap 2):" >&2; exit 2
fi
if ! python3 -c 'import socket; s=socket.socket(); s.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1); s.bind(("127.0.0.1",2324)); s.close()' 2>/dev/null; then
  echo "REFUSE: 127.0.0.1:2324 busy" >&2; exit 2
fi

OVERLAY=w11run-ovl.qcow2
VARS=w11run-OVMF_VARS.fd
rm -f "$OVERLAY"
if [ -n "${W11_OVERLAY_BACKING:-}" ]; then
  timeout 30 qemu-img create -q -f qcow2 -F qcow2 -b "$W11_OVERLAY_BACKING" "$OVERLAY" "${W11_VSIZE:-64G}" || {
    echo "overlay create failed" >&2; exit 3; }
else
  ./mk-w11-overlay.sh "$OVERLAY" || { echo "overlay create failed" >&2; exit 3; }
fi
cp OVMF_VARS.fd "$VARS" 2>/dev/null || cp /usr/share/OVMF/OVMF_VARS_4M.fd "$VARS"

rm -f mon-w11run.sock qga-w11run.sock serial-w11run.log w11run-job.json
# merge job spec
python3 - <<'PYEOF'
import json, os
spec = {"uploads": [], "downloads": [], "cmds": []}
if os.path.exists("w11run-ups.txt"):  spec["uploads"]   = [l for l in open("w11run-ups.txt").read().splitlines() if l]
if os.path.exists("w11run-dls.txt"):  spec["downloads"] = [l for l in open("w11run-dls.txt").read().splitlines() if l]
if os.path.exists("w11run-cmds.json"): spec["cmds"]     = json.load(open("w11run-cmds.json"))
json.dump(spec, open("w11run-job.json","w"))
PYEOF

qemu-system-x86_64 \
  -machine q35,accel=kvm -cpu host -smp "${W11_SMP:-1}" -m "${W11_MEM:-1536}" \
  -drive if=pflash,format=raw,unit=0,file=/usr/share/OVMF/OVMF_CODE_4M.fd,readonly=on \
  -drive if=pflash,format=raw,unit=1,file="$VARS" \
  -device qemu-xhci,id=xhci -device usb-tablet \
  -drive file="$OVERLAY",if=ide,format=qcow2,media=disk \
  -netdev user,id=n0,net=10.0.2.0/24,dns=192.0.2.1 -device e1000,netdev=n0,mac=52:54:00:12:34:65,id=net0 \
  -netdev user,id=n1,net=10.0.3.0/24,dns=192.0.2.1 -device e1000,netdev=n1,mac=52:54:00:12:34:66,id=net1 \
  -chardev socket,path=qga-w11run.sock,server=on,wait=off,id=qga0 \
  -device virtio-serial -device virtserialport,chardev=qga0,name=org.qemu.guest_agent.0 \
  -vnc 127.0.0.1:98 \
  -monitor unix:mon-w11run.sock,server,nowait \
  -serial file:serial-w11run.log \
  -pidfile qemu-w11run.pid \
  -daemonize || { echo "qemu start failed" >&2; exit 4; }
echo "qemu started pid $(cat qemu-w11run.pid 2>/dev/null) $(date -u +%H:%M:%S)" >&2

python3 - "$BOOTWAIT" "$CMDTMO" "$VERBOSE" > w11run-chan.out 2> w11run-chan.err <<'PYEOF'
import socket, base64, sys, os, time

bootwait, cmdtmo, verbose = int(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3]) == 1
def vlog(*a):
    if verbose: print("[chan]", *a, file=sys.stderr)

import json
spec = json.load(open("w11run-job.json"))
HOST, PORT = "127.0.0.1", 2324
srv = socket.socket()
srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind((HOST, PORT))
srv.listen(1)
deadline = time.monotonic() + bootwait
conn = None
f = None
banner = b""
while time.monotonic() < deadline:
    srv.settimeout(max(1, int(deadline - time.monotonic())))
    vlog("listening for guest reverse conn on", PORT)
    try:
        candidate, addr = srv.accept()
    except socket.timeout:
        break
    candidate.settimeout(5)
    candidate_file = candidate.makefile("rb")
    try:
        candidate_banner = candidate_file.readline()
    except (socket.timeout, OSError):
        candidate_banner = b""
    if candidate_banner.startswith(b"XSHELL"):
        conn = candidate
        f = candidate_file
        banner = candidate_banner
        break
    print("CHANNEL-IGNORED-BAD-BANNER: %r" % candidate_banner)
    try:
        candidate.close()
    except OSError:
        pass
if conn is None:
    print("CHANNEL-TIMEOUT: no guest connection after %ds" % bootwait)
    sys.exit(10)
srv.close()
conn.settimeout(20)
print("CHANNEL-UP banner=%s" % banner.strip().decode(errors="replace"))
sys.stdout.flush()

def exchange(cmd, timeout):
    conn.sendall(cmd.encode() + b"\n")
    conn.settimeout(timeout)
    out = b""
    while True:
        line = f.readline()
        if not line: raise RuntimeError("conn-closed")
        if line.rstrip(b"\r\n") == b"===EOF===": break
        out += line
    return out.decode(errors="replace")

def b64cmd(cmdtext, timeout):
    return exchange("B64:" + base64.b64encode(cmdtext.encode()).decode(), timeout)

def upload(local, remote):
    import gzip as gzmod
    data = open(local, "rb").read()
    usegz = len(data) > 300000
    payload = gzmod.compress(data, 9) if usegz else data
    b64 = base64.b64encode(payload).decode()
    lines = ["@echo off", "mkdir C:\\pl 2>nul"]
    chunk = 4000
    first = True
    for i in range(0, len(b64), chunk):
        op = ">" if first else ">>"
        first = False
        lines.append("echo %s %s C:\\pl\\%s.b64" % (b64[i:i+chunk], op, remote))
    if usegz:
        psdec = "$c=[IO.File]::ReadAllText('C:\\\\pl\\\\%s.b64') -join '';$c=$c -replace '\\s','';$b=[Convert]::FromBase64String($c);$ms=New-Object IO.MemoryStream(,$b);$gz=New-Object IO.Compression.GzipStream($ms,[IO.Compression.CompressionMode]::Decompress);$o=New-Object IO.MemoryStream;$gz.CopyTo($o);[IO.File]::WriteAllBytes('C:\\\\pl\\\\%s',$o.ToArray())" % (remote, remote)
        lines.append('powershell -NoProfile -ExecutionPolicy Bypass -Command "%s"' % psdec)
    else:
        lines.append("certutil -decode -f C:\\pl\\%s.b64 C:\\pl\\%s >nul" % (remote, remote))
    lines.append("for %%%%I in (C:\\pl\\%s) do echo UPLOADED %s size=%%%%~zI" % (remote, remote))
    out = b64cmd("\r\n".join(lines), max(cmdtmo, 120))
    if "UPLOADED" in out:
        print("UPLOAD-OK %s -> C:\\pl\\%s (%d bytes)" % (local, remote, len(data)))
        sys.stdout.flush()
        return True
    print("UPLOAD-FAIL %s: %s" % (local, out[-400:]))
    return False

def download(remote, local):
    import gzip as gzmod
    psremote = remote.replace(chr(39), chr(39)+chr(39))
    ps = ("$b=[IO.File]::ReadAllBytes(" + chr(39) + psremote + chr(39) + ");" +
          "$o=New-Object IO.MemoryStream;" +
          "$gz=New-Object IO.Compression.GzipStream($o,[IO.Compression.CompressionMode]::Compress);" +
          "$gz.Write($b,0,$b.Length);$gz.Close();" +
          "[Console]::Out.WriteLine(" + chr(39) + "DLB64:" + chr(39) + "+[Convert]::ToBase64String($o.ToArray()))")
    cmdtext = "@echo off\r\npowershell -NoProfile -ExecutionPolicy Bypass -Command \"" + ps + "\"\r\n"
    last_out = ""
    for attempt in range(2):
        try:
            out = b64cmd(cmdtext, max(cmdtmo, 120))
        except Exception as e:
            if attempt == 0:
                continue
            print("DOWNLOAD-FAIL %s: %s" % (remote, e)); return False
        last_out = out
        body = None
        for ln in out.splitlines():
            if ln.startswith("DLB64:"):
                body = ln[6:].strip()
        if body is None:
            if attempt == 0:
                continue
            print("DOWNLOAD-FAIL %s: %s" % (remote, out[-300:])); return False
        try:
            open(local, "wb").write(gzmod.decompress(base64.b64decode(body)))
            print("DOWNLOAD-OK %s -> %s (%d bytes)" % (remote, local, os.path.getsize(local)))
            return True
        except Exception as e:
            if attempt == 0:
                continue
            print("DOWNLOAD-FAIL %s decode: %s" % (remote, e)); return False
    print("DOWNLOAD-FAIL %s: %s" % (remote, last_out[-300:])); return False

try:
    ok = True
    for up in spec["uploads"]:
        local, _, remote = up.partition(":")
        if not remote: remote = os.path.basename(local)
        ok = upload(local, remote) and ok
    for cmdtext in spec["cmds"]:
        print("----- CMD OUTPUT -----")
        sys.stdout.flush()
        try:
            out = b64cmd(cmdtext, cmdtmo)
        except Exception as e:
            print("CMD-ERROR: %s" % e); ok = False; break
        sys.stdout.write(out)
        if not out.endswith("\n"): sys.stdout.write("\n")
        print("----- CMD END -----")
        sys.stdout.flush()
    for dl in spec["downloads"]:
        remote, _, local = dl.rpartition(":")
        download(remote, local)
    sys.exit(0 if ok else 12)
except Exception as e:
    print("CHANNEL-FATAL: %s" % e)
    sys.exit(13)
PYEOF
CHANRC=$?
echo "channel rc=$CHANRC $(date -u +%H:%M:%S)" >&2

if [ $CHANRC -eq 10 ]; then
  echo "--- post-mortem: reading guest logs from the booted overlay offline ---" >&2
  if sudo -n qemu-nbd --read-only --shared=2 -c /dev/nbd2 "$PWD/$OVERLAY" >/dev/null 2>&1; then
    sleep 2; mkdir -p /tmp/w11pm
    MT=0
    sudo -n ntfs-3g -o ro /dev/nbd2p3 /tmp/w11pm 2>/dev/null && MT=1
    [ $MT -eq 0 ] && sudo -n ntfs-3g -o ro,force /dev/nbd2p3 /tmp/w11pm 2>/dev/null && MT=1
    if [ $MT -eq 1 ]; then
      echo "--- xshell-startup.log (last entries) ---" >&2
      tail -5 "/tmp/w11pm/Users/apitest/xshell-startup.log" 2>&1 >&2
      echo "--- xshell5.log (last entries) ---" >&2
      tail -15 "/tmp/w11pm/Users/apitest/xshell5.log" 2>&1 >&2
      sudo -n umount /tmp/w11pm 2>/dev/null
    else
      echo "post-mortem mount failed" >&2
    fi
    sudo -n qemu-nbd -d /dev/nbd2 >/dev/null 2>&1
  fi
fi

if [ $KEEP -eq 0 ]; then
  python3 - >/dev/null 2>&1 <<'PYEOF'
import socket
try:
    s=socket.socket(socket.AF_UNIX); s.settimeout(4)
    s.connect("mon-w11run.sock")
    try: s.recv(999)
    except OSError: pass
    s.sendall(b"quit\n"); s.close()
except Exception: pass
PYEOF
  for i in 1 2 3 4 5; do pgrep -F qemu-w11run.pid >/dev/null 2>&1 || break; sleep 2; done
  pgrep -F qemu-w11run.pid >/dev/null 2>&1 && kill "$(cat qemu-w11run.pid)" 2>/dev/null
  sleep 1
  rm -f "$OVERLAY" "$VARS"
  echo "vm stopped, overlay deleted $(date -u +%H:%M:%S)" >&2
else
  echo "KEEP: vm left running, overlay $OVERLAY, monitor mon-w11run.sock" >&2
fi
echo "=== w11run end rc=$CHANRC $(date -u +%H:%M:%S) ===" >&2
cat w11run-chan.out
exit $CHANRC
