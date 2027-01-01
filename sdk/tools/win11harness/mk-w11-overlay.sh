#!/bin/bash
# mk-w11-overlay.sh — create a fresh throwaway qcow2 overlay for the local
# Windows 11 validation image.  The backing image is never opened read-write.
#
# Usage: ./mk-w11-overlay.sh <new-overlay.qcow2>
# Environment:
#   W11_BASE     backing image (default: win11-debloated.qcow2 in this directory)
#   W11_VSIZE    virtual size passed to qemu-img when qemu-img is used (64G)
#
# Fast path: for the standard debloated image this copies the pristine empty
# overlay template empty-w11deb-overlay.template.qcow2.  Besides being fast and
# byte-exact, that avoids depending on qemu-img on heavily loaded hosts.  The
# template was itself generated with:
#   qemu-img create -f qcow2 -F qcow2 -b win11-debloated.qcow2 <template> 64G
# and its qcow2 backing string is verified before every use.
set -euo pipefail
cd "$(dirname "$0")"

OVERLAY="${1:-}"
if [ -z "$OVERLAY" ]; then
  echo "usage: $0 <new-overlay.qcow2>" >&2
  exit 2
fi
if [ -e "$OVERLAY" ]; then
  echo "FATAL: $OVERLAY already exists — overlays are throwaway; remove it explicitly first" >&2
  exit 1
fi

BASE=${W11_BASE:-win11-debloated.qcow2}
VSIZE=${W11_VSIZE:-64G}
TEMPLATE=empty-w11deb-overlay.template.qcow2

[ -f "$BASE" ] || { echo "FATAL: backing base missing: $BASE" >&2; exit 1; }

verify_backing() {
  python3 - "$OVERLAY" "$BASE" <<'PY'
import os, struct, sys
overlay, expected = sys.argv[1], sys.argv[2]
with open(overlay, 'rb') as f:
    h = f.read(4096)
if len(h) < 104 or h[:4] != b'QFI\xfb':
    raise SystemExit('FATAL: %s is not qcow2' % overlay)
version = struct.unpack('>I', h[4:8])[0]
if version not in (2, 3):
    raise SystemExit('FATAL: unsupported qcow2 version %d' % version)
bo = struct.unpack('>Q', h[8:16])[0]
bs = struct.unpack('>I', h[16:20])[0]
if not bo or not bs or bo + bs > len(h):
    raise SystemExit('FATAL: %s has no readable backing filename' % overlay)
backing = h[bo:bo+bs].decode('utf-8', 'replace')
base_dir = os.path.dirname(os.path.abspath(overlay)) or os.getcwd()
resolved = backing if os.path.isabs(backing) else os.path.join(base_dir, backing)
if os.path.realpath(resolved) != os.path.realpath(expected):
    raise SystemExit('FATAL: backing mismatch: overlay=%r resolved=%r expected=%r' % (backing, resolved, expected))
print('overlay-ready backing=%s' % backing)
PY
}

if [ "$BASE" = "win11-debloated.qcow2" ] && [ -f "$TEMPLATE" ]; then
  cp --reflink=auto "$TEMPLATE" "$OVERLAY"
  verify_backing
  exit 0
fi

if ! command -v qemu-img >/dev/null 2>&1; then
  echo "FATAL: qemu-img missing and no matching pristine overlay template is available" >&2
  exit 1
fi

# qemu-img has occasionally been very slow on this host under memory pressure;
# bound the attempt so a harness failure is diagnosable instead of infinite.
timeout 30 qemu-img create -q -f qcow2 -F qcow2 -b "$BASE" "$OVERLAY" "$VSIZE" || {
  rc=$?
  rm -f "$OVERLAY"
  echo "FATAL: qemu-img create failed/timed out (rc=$rc)" >&2
  exit 1
}
verify_backing
