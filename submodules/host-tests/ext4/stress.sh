#!/bin/sh
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Formats an image with mkfs.ext4, runs the ext4 core stress on it and checks the result with e2fsck
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
# usage: stress.sh TOOL LAYOUT
TOOL="$1"; LAYOUT="$2"
PATH="$PATH:/usr/sbin:/sbin"
command -v mkfs.ext4 > /dev/null && command -v e2fsck > /dev/null && command -v debugfs > /dev/null || exit 77
case "$LAYOUT" in
    default) ARGS="" ;;
    nojournal) ARGS="-O ^has_journal" ;;
    nocsum) ARGS="-O ^metadata_csum,^metadata_csum_seed" ;;
    ext3) ARGS="-t ext3" ;;
    ext2) ARGS="-t ext2" ;;
    bs1k) ARGS="-b 1024" ;;
    groups) ARGS="-b 4096 -g 8192" ;;
    staged) ARGS="-b 1024 -g 8192 -I 256 -O has_journal,extent,64bit,flex_bg,metadata_csum,resize_inode,sparse_super,^sparse_super2,^meta_bg,^bigalloc" ;;
    *) exit 2 ;;
esac
DIR="$(mktemp -d)" || exit 2
trap 'rm -rf "$DIR"' EXIT
cd "$DIR" || exit 2
truncate -s 128M image && mkfs.ext4 -q -F $ARGS image 2> /dev/null || exit 2
# The groups past the first that hold a copy of the descriptor table and have no bitmap yet
unbuilt() {
    dumpe2fs image 2> /dev/null | awk '/^Group [0-9]+:/ { Group = $2 + 0; Unbuilt = /BLOCK_UNINIT/ } / superblock at / && Group && Unbuilt { printf "%s ", Group }'
}
# The size, the features and every group; mounting alone counts the free blocks in the superblock again
state() {
    dumpe2fs image 2> /dev/null | grep '^Filesystem features:\|^Block count:\|^Reserved GDT blocks:\|^Group \|^  '
}
# refused GROUP BLOCKS: while GROUP claims more free blocks than it can have, a resize to BLOCKS fails and leaves the volume as it was
refused() {
    cp image whole && printf 'set_bg %s free_blocks_count 8192\nset_bg %s checksum calc\n' "$1" "$1" | debugfs -w -f - image > /dev/null 2>&1
    state > before
    grep -A 8 "^Group $1:.*BLOCK_UNINIT" before | grep -q "^  8192 free blocks" || { echo "group $1 has a bitmap or did not take the count"; exit 1; }
    "$TOOL" image resize "$2" > output 2>&1
    grep -q "^resize: error 5$" output || { echo "a resize to $2 blocks with 8192 free blocks in group $1:"; cat output; exit 1; }
    state | diff before - || exit 1
    mv whole image
}
if [ "$LAYOUT" = staged ]; then
    # 49 groups take four descriptor blocks and 40 take three: groups 25 and 27 lose one while they have no bitmap
    # A fresh volume need not have such a group, so the refused growth starts from one that has grown before
    cp image fresh && "$TOOL" image resize 327681 > /dev/null || exit 1
    refused 25 398216
    mv fresh image
    for BLOCKS in 398216 327681; do
        "$TOOL" image resize $BLOCKS > /dev/null || exit 1
        case " $(unbuilt)" in
            *" 25 27 "*) ;;
            *) echo "groups 25 and 27 have a bitmap at $BLOCKS blocks"; exit 1 ;;
        esac
        e2fsck -fn image || exit 1
        [ $BLOCKS = 327681 ] || refused 25 327681
    done
    exit 0
fi
E4_NAME="$LAYOUT" "$TOOL" image stress 7 1500 150 || exit 1
e2fsck -fn image > /dev/null 2>&1 || exit 1
# The volume grows into a partial last group, then shrinks as far as it can; the files must stay what they were.
# A volume without extents only grows.
BLOCKS=$(dumpe2fs -h image 2> /dev/null | sed -n 's/^Block count: *//p')
"$TOOL" image resize $((BLOCKS * 3 + 5000)) -- verify > /dev/null || exit 1
e2fsck -fn image > /dev/null 2>&1 || exit 1
case "$LAYOUT" in
    ext2|ext3) ;;
    *)
        "$TOOL" image resize min -- verify > /dev/null || exit 1
        e2fsck -fn image > /dev/null 2>&1 || exit 1
        ;;
esac
exit 0
