/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Adding a name to a btrfs item that does not fit its leaf is refused
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/btrfs/btrfsp.h"
#define BtrfsSearchForWrite DriverSearchForWrite
#define BtrfsInsertItem DriverInsertItem
#include "drivers/filesystems/btrfs/cow.c"
#undef BtrfsSearchForWrite
#undef BtrfsInsertItem
#include "drivers/filesystems/btrfs/tree.c"
#include "drivers/filesystems/btrfs/modify.c"
#include <hostrt.h>

#define NODE_SIZE 4096
#define GUARD 256
#define DATA_AREA (NODE_SIZE - (ULONG)sizeof(BTRFS_HEADER))
#define NAME "name"
#define NAME_LENGTH 4

static __declspec(align(16)) UCHAR Space[GUARD + NODE_SIZE + GUARD];
static BTRFS_NODE Leaf;
static BTRFS_VCB Vcb;
static int Inserts;

NTSTATUS BtrfsSearchForWrite(PBTRFS_VCB Volume, PBTRFS_LIVE_ROOT Root, const BTRFS_KEY *Key, LONG InsertLength, PBTRFS_PATH Path)
{
    RtlZeroMemory(Path, sizeof(*Path));
    Leaf.References++;
    Path->Nodes[0] = &Leaf;
    Path->Levels = 1;
    return STATUS_SUCCESS;
}

NTSTATUS BtrfsInsertItem(PBTRFS_VCB Volume, PBTRFS_LIVE_ROOT Root, const BTRFS_KEY *Key, const VOID *Data, ULONG Size,
                         PVOID *Written)
{
    Inserts++;
    return STATUS_SUCCESS;
}

static PBTRFS_ITEM BuildLeaf(ULONGLONG ObjectId, UCHAR Type, ULONGLONG Offset, ULONG ItemOffset, ULONG ItemSize)
{
    PBTRFS_ITEM Item;

    RtlFillMemory(Space, sizeof(Space), 0xA5);
    RtlZeroMemory(Space + GUARD, NODE_SIZE);
    Leaf.Dirty = TRUE;
    Leaf.References = 1;
    Leaf.Header = (PBTRFS_HEADER)(Space + GUARD);
    Leaf.Header->ItemCount = 1;
    Item = (PBTRFS_ITEM)(Leaf.Header + 1);
    Item->Key.ObjectId = ObjectId;
    Item->Key.Type = Type;
    Item->Key.Offset = Offset;
    Item->Offset = ItemOffset;
    Item->Size = ItemSize;
    Vcb.NodeSize = NODE_SIZE;
    Inserts = 0;
    return Item;
}

static BOOLEAN GuardsIntact(VOID)
{
    ULONG Index;

    for (Index = 0; Index < GUARD; Index++)
    {
        if (Space[Index] != 0xA5 || Space[GUARD + NODE_SIZE + Index] != 0xA5)
            return FALSE;
    }
    return TRUE;
}

/* A damaged item may send the driver to any address: a fault counts as a status of its own */
static NTSTATUS AddDirEntries(VOID)
{
    NTSTATUS Status;

    _SEH2_TRY
    {
        Status = BtrfsAddDirEntries(&Vcb, NULL, 256, 2, 257, 1, NAME, NAME_LENGTH);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = STATUS_ACCESS_VIOLATION;
    }
    _SEH2_END;
    return Status;
}

static NTSTATUS AddInodeRef(VOID)
{
    NTSTATUS Status;

    _SEH2_TRY
    {
        Status = BtrfsAddInodeRef(&Vcb, NULL, 257, 256, 2, NAME, NAME_LENGTH);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = STATUS_ACCESS_VIOLATION;
    }
    _SEH2_END;
    return Status;
}

int main(void)
{
    ULONG Hash = BtrfsNameHash(NAME, NAME_LENGTH);
    PBTRFS_ITEM Item;
    NTSTATUS Status;

    ExInitializeFastMutex(&Vcb.NodeCacheLock);
    BuildLeaf(256, BTRFS_DIR_ITEM_KEY, Hash, DATA_AREA + 8, 8);
    Status = AddDirEntries();
    HOST_CHECK_MSG(Status == STATUS_FILE_CORRUPT_ERROR && !Inserts,
                   "a directory item past the end of its leaf was answered with 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(GuardsIntact(), "a directory item past the end of its leaf was written past the leaf");

    BuildLeaf(257, BTRFS_INODE_REF_KEY, 256, DATA_AREA + 8, 8);
    Status = AddInodeRef();
    HOST_CHECK_MSG(Status == STATUS_FILE_CORRUPT_ERROR,
                   "an inode reference past the end of its leaf was answered with 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(GuardsIntact(), "an inode reference past the end of its leaf was written past the leaf");

    Item = BuildLeaf(256, BTRFS_DIR_ITEM_KEY, Hash, DATA_AREA - 64, 64);
    Status = AddDirEntries();
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Inserts == 1 && GuardsIntact(),
                   "a name that collides with a directory item was answered with 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(Item->Size == 64 + BTRFS_DIR_ITEM_FIXED_SIZE + NAME_LENGTH, "the directory item has %u bytes",
                   (unsigned)Item->Size);
    HOST_CHECK_MSG(!memcmp((PUCHAR)(Leaf.Header + 1) + Item->Offset + Item->Size - NAME_LENGTH, NAME, NAME_LENGTH),
                   "the name is not at the end of the directory item");
    return HOST_CHECK_DONE();
}
