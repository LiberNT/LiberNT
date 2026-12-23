#!/bin/sh
# A volume is opened for writing only when its state is known to be clean:
# an LFS 1.1 log left open is replayed first and stays read-only when it
# cannot be, and a hibernated system keeps its volume read-only.
set -eu

driver=$1
mkntfs=$2
ntfsinfo=$3
ntfscp=$4
ntfscat=$5

workdir=$(mktemp -d "${TMPDIR:-/tmp}/ntfslib-dirtylog.XXXXXX")
trap 'rm -rf "$workdir"' EXIT HUP INT TERM

state() {
    "$driver" --recover "$1" 2>/dev/null || true
}

make_image() {
    truncate -s 32M "$1"
    "$mkntfs" -F -Q -q "$1" >/dev/null 2>&1
}

# Write two LFS restart pages of version 1.1 at the start of $LogFile;
# $3 = 1 gives them the record layout a replay needs
write_log() {
    offset=$("$ntfsinfo" -f -v -i 2 "$1" 2>/dev/null | awk '/Runlist:/ { getline; print $2; exit }')
    cluster=$("$ntfsinfo" -f -m "$1" 2>/dev/null | awk '/Cluster Size:/ { print $3; exit }')
    python3 - "$1" "$offset" "$cluster" "$2" "${3:-0}" <<'PY'
import struct, sys
image, lcn, cluster, flags, layout = sys.argv[1], int(sys.argv[2], 16), int(sys.argv[3]), int(sys.argv[4]), int(sys.argv[5])
page = 4096
def restart_page():
    p = bytearray(page)
    p[0:4] = b'RSTR'
    struct.pack_into('<HH', p, 4, 0x1e, page // 512 + 1)
    struct.pack_into('<IIHHH', p, 0x10, page, page, 0x30, 1, 1)
    area = 0x30
    struct.pack_into('<QHHHHI', p, area, 0x1000, 1, 0xffff, 0, flags, 44)
    struct.pack_into('<HHQ', p, area + 0x14, 0x30, 0x30, 2 * 1024 * 1024)
    if layout:
        struct.pack_into('<Q', p, area + 0x18, 64 * 1024)
        struct.pack_into('<HH', p, area + 0x24, 0x30, 0x40)
    usn = 1
    struct.pack_into('<H', p, 0x1e, usn)
    for i in range(page // 512):
        end = (i + 1) * 512 - 2
        p[0x20 + 2 * i:0x22 + 2 * i] = p[end:end + 2]
        struct.pack_into('<H', p, end, usn)
    return p
with open(image, 'r+b') as f:
    f.seek(lcn * cluster)
    f.write(restart_page() + restart_page())
PY
}

image="$workdir/clean.ntfs"
make_image "$image"
result=$(state "$image")
[ "$result" = writable ] || { echo "blank log: $result, expected writable"; exit 1; }

write_log "$image" 2
result=$(state "$image")
[ "$result" = writable ] || { echo "clean 1.1 log: $result, expected writable"; exit 1; }

image="$workdir/dirty.ntfs"
make_image "$image"
write_log "$image" 0
result=$(state "$image")
[ "$result" = read-only ] || { echo "unclean 1.1 log without a record layout: $result, expected read-only"; exit 1; }

image="$workdir/replayed.ntfs"
make_image "$image"
write_log "$image" 0 1
result=$(state "$image")
[ "$result" = writable ] || { echo "unclean 1.1 log with nothing to redo: $result, expected writable"; exit 1; }
log="$workdir/logfile"
"$ntfscat" -f -i 2 "$image" > "$log" 2>/dev/null || { echo "unclean 1.1 log could not be read after its replay"; exit 1; }
head -c 8192 "$log" > "$log.start"
size=$(stat -c %s "$log.start")
[ "$size" = 8192 ] || { echo "only $size bytes of the replayed 1.1 log were read, expected 8192"; exit 1; }
[ -z "$(LC_ALL=C tr -d '\377' < "$log.start" | od -An -v -tx1)" ] || { echo "unclean 1.1 log was not reset after its replay"; exit 1; }

image="$workdir/hibernated.ntfs"
make_image "$image"
printf 'hibr' > "$workdir/hiberfil.sys"
"$ntfscp" -f -q "$image" "$workdir/hiberfil.sys" /hiberfil.sys
result=$(state "$image")
[ "$result" = read-only ] || { echo "hibernated: $result, expected read-only"; exit 1; }

echo "dirty log read-only smoke passed"
