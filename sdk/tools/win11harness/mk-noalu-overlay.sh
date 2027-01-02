#!/bin/bash
# mk-noalu-overlay.sh — create a fresh win11 overlay with UAC token filtering disabled
# (HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Policies\System\EnableLUA = 0)
# by offline registry hive edit, so that in-guest processes (xshell commands included)
# run with a full administrator token at first boot, with zero interactive input.
#
# Usage:  ./mk-noalu-overlay.sh <new-overlay.qcow2>
#
# Safety contract:
#  - never touches the pristine base win11.qcow2 (qemu-img/qemu-nbd open backing RO)
#  - refuses to overwrite an existing overlay
#  - refuses to run while the same overlay is in use by a qemu process
#  - always unmounts + disconnects nbd before exit (trap), even on error
#  - the overlay must NOT be booted while this script has it nbd-connected;
#    the script never exits in that state.
set -euo pipefail
cd "$(dirname "$0")"

OVERLAY="${1:-}"
if [ -z "$OVERLAY" ]; then
  echo "usage: $0 <new-overlay.qcow2>" >&2
  exit 2
fi
# Local reconstruction note: the surviving upstream copy hard-coded win11.qcow2.
# This tree carries the debloated standalone image under its explicit name; the
# variable remains overridable for the original Lenovo layout.
BASE=${W11_BASE:-win11-debloated.qcow2}
HIVE_REL=Windows/System32/config/SOFTWARE
MNT="$(mktemp -d /tmp/noalu-mnt.XXXXXX)"
BAKDIR=hive-backups
NBD=""

log() { echo "[mk-noalu] $*"; }

cleanup() {
  set +e
  if mountpoint -q "$MNT"; then
    log "cleanup: unmounting $MNT"
    sudo -n umount "$MNT" || sudo -n umount -l "$MNT"
  fi
  if [ -n "$NBD" ] && [ -e "/sys/block/${NBD##*/}/pid" ]; then
    log "cleanup: disconnecting $NBD"
    sudo -n qemu-nbd --disconnect "$NBD" >/dev/null 2>&1
  fi
  rmdir "$MNT" 2>/dev/null
}
trap cleanup EXIT

# --- preconditions ---------------------------------------------------------
[ -f "$BASE" ] || { echo "FATAL: $BASE missing" >&2; exit 1; }
if [ -e "$OVERLAY" ]; then
  echo "FATAL: $OVERLAY already exists — pick a fresh name (overlays are throwaway)" >&2
  exit 1
fi
if sudo -n lsof "$OVERLAY" >/dev/null 2>&1; then
  echo "FATAL: $OVERLAY is in use" >&2
  exit 1
fi
AVAIL=$(df --output=avail -B1M / | tail -1 | tr -d ' ')
if [ "$AVAIL" -lt 2048 ]; then
  echo "FATAL: less than 2G free on / (${AVAIL}M) — booting windows needs headroom" >&2
  exit 1
fi
sudo -n true 2>/dev/null || { echo "FATAL: passwordless sudo required" >&2; exit 1; }
command -v qemu-nbd  >/dev/null || { echo "FATAL: qemu-nbd missing" >&2; exit 1; }
command -v ntfs-3g   >/dev/null || { echo "FATAL: ntfs-3g missing" >&2; exit 1; }
command -v hivexsh   >/dev/null || { echo "FATAL: hivexsh missing" >&2; exit 1; }

# --- 1. fresh overlay -------------------------------------------------------
log "creating overlay $OVERLAY backed by $BASE"
qemu-img create -q -f qcow2 -F qcow2 -b "$BASE" "$OVERLAY" 64G
qemu-img info "$OVERLAY" | grep -q "^backing file: $BASE" \
  || { echo "FATAL: backing chain wrong" >&2; exit 1; }

# --- 2. connect qemu-nbd ----------------------------------------------------
for i in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
  if [ -b "/dev/nbd$i" ] && [ ! -e "/sys/block/nbd$i/pid" ]; then
    NBD=/dev/nbd$i
    break
  fi
done
[ -n "$NBD" ] || { echo "FATAL: no free nbd device" >&2; exit 1; }
log "connecting $OVERLAY to $NBD"
sudo -n qemu-nbd --format=qcow2 --connect="$NBD" "$OVERLAY"

# wait for the kernel partition scan
PARTS=0
for n in $(seq 1 20); do
  PARTS=$(lsblk -lnbo NAME,TYPE "$NBD" 2>/dev/null | awk '$2=="part"' | wc -l)
  [ "$PARTS" -ge 1 ] && break
  sleep 0.5
done
[ "$PARTS" -ge 1 ] || { echo "FATAL: no partitions appeared on $NBD" >&2; exit 1; }

# --- 3. pick the largest partition = the windows volume ---------------------
WPART=$(lsblk -lnbo PATH,SIZE,TYPE "$NBD" | awk '$3=="part"' | sort -k2 -n | tail -1 | awk '{print $1}')
[ -n "$WPART" ] || { echo "FATAL: could not determine windows partition" >&2; exit 1; }
log "windows partition: $WPART"

# --- 4. mount rw ------------------------------------------------------------
log "ntfsfix + mount"
sudo -n ntfsfix -d "$WPART" 2>&1 | tail -2 || true
sudo -n ntfs-3g -o rw,remove_hiberfile,big_writes "$WPART" "$MNT"
mountpoint -q "$MNT" || { echo "FATAL: mount failed" >&2; exit 1; }
[ -f "$MNT/$HIVE_REL" ] || { echo "FATAL: SOFTWARE hive not found in image" >&2; exit 1; }

# --- 5. back up the hive (one copy suffices: the pre-edit hive is identical
#        in every fresh overlay, so reuse a single fixed backup name) ---------
mkdir -p "$BAKDIR"
if [ ! -f "$BAKDIR/SOFTWARE.pre-noalu.bak" ]; then
  cp "$MNT/$HIVE_REL" "$BAKDIR/SOFTWARE.pre-noalu.bak"
  log "hive backed up to $BAKDIR/SOFTWARE.pre-noalu.bak"
fi

# --- 6. edit EnableLUA = 0 ---------------------------------------------------
log "editing SOFTWARE hive: EnableLUA = 0"
sudo -n hivexsh -w "$MNT/$HIVE_REL" >/dev/null 2>&1 <<'HIVEEOF'
cd Microsoft
cd Windows
cd CurrentVersion
cd Policies
cd System
setval 1
EnableLUA
dword:0x00000000
commit
HIVEEOF

# --- 7. verify the edit landed ----------------------------------------------
RB=$(sudo -n hivexsh "$MNT/$HIVE_REL" 2>/dev/null <<'HIVEEOF' | grep -i '"EnableLUA"' || true
cd Microsoft
cd Windows
cd CurrentVersion
cd Policies
cd System
lsval
HIVEEOF
)
log "readback: $RB"
case "$RB" in
  *EnableLUA*'=dword:00000000'*) ;;
  *) echo "FATAL: EnableLUA edit did not land (readback: $RB)" >&2; exit 1 ;;
esac

# --- 8. sync + orderly teardown (trap covers the rest) -----------------------
sync
sudo -n umount "$MNT"
sudo -n qemu-nbd --disconnect "$NBD" >/dev/null
NBD=""
log "DONE: $OVERLAY has EnableLUA=0 — safe to boot (MEM=2048 ./start-win11ref.sh $OVERLAY)"
trap - EXIT
rmdir "$MNT" 2>/dev/null || true
