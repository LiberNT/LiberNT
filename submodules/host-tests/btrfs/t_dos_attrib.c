/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The user.DOSATTRIB xattr round-trips the DOS attribute bits NTFS persists
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/btrfs/btrfsp.h"
#include "drivers/filesystems/btrfs/attributes.c"
#include <hostrt.h>

/* The test stands in for the tree layer: the written xattr record is captured here and replayed into the read path */
static UCHAR Stored[256];
static ULONG StoredSize;
static BTRFS_KEY StoredKey;
static BTRFS_VCB Vcb;
static BTRFS_LIVE_ROOT LiveRoot;
static BTRFS_ITEM FakeItem;

LONG BtrfsCompareKeys(const BTRFS_KEY *First, const BTRFS_KEY *Second)
{
    if (First->ObjectId != Second->ObjectId) return First->ObjectId < Second->ObjectId ? -1 : 1;
    if (First->Type != Second->Type) return First->Type < Second->Type ? -1 : 1;
    if (First->Offset != Second->Offset) return First->Offset < Second->Offset ? -1 : 1;
    return 0;
}

VOID BtrfsAcquireTreeShared(PBTRFS_VCB Volume) { }
VOID BtrfsReleaseTree(PBTRFS_VCB Volume) { }

NTSTATUS BtrfsSearch(PBTRFS_VCB Volume, const BTRFS_ROOT *Root, const BTRFS_KEY *Key, PBTRFS_PATH Path)
{
    return StoredSize ? STATUS_SUCCESS : STATUS_NOT_FOUND;
}

VOID BtrfsReleasePath(PBTRFS_VCB Vcb, PBTRFS_PATH Path) { }

PBTRFS_ITEM BtrfsPathItem(PBTRFS_PATH Path)
{
    FakeItem.Key = StoredKey;
    return &FakeItem;
}

PVOID BtrfsPathItemData(PBTRFS_VCB Volume, PBTRFS_PATH Path, PULONG Size)
{
    *Size = StoredSize;
    return Stored;
}

PBTRFS_LIVE_ROOT BtrfsLiveRoot(PBTRFS_VCB Volume, ULONGLONG Id)
{
    return &LiveRoot;
}

NTSTATUS BtrfsInsertItem(PBTRFS_VCB Volume, PBTRFS_LIVE_ROOT Root, const BTRFS_KEY *Key, const VOID *Data, ULONG Size, PVOID *Written)
{
    if (Size > sizeof(Stored)) return STATUS_DISK_FULL;
    RtlCopyMemory(Stored, Data, Size);
    StoredSize = Size;
    StoredKey = *Key;
    return STATUS_SUCCESS;
}

NTSTATUS BtrfsUpdateItem(PBTRFS_VCB Volume, PBTRFS_LIVE_ROOT Root, const BTRFS_KEY *Key, const VOID *Data, ULONG Size)
{
    if (Size > sizeof(Stored)) return STATUS_DISK_FULL;
    RtlCopyMemory(Stored, Data, Size);
    StoredSize = Size;
    StoredKey = *Key;
    return STATUS_SUCCESS;
}

static ULONG RoundTrip(ULONG Attributes)
{
    static BTRFS_FCB Fcb;
    ULONG Read = 0;
    NTSTATUS Status;

    RtlZeroMemory(&Fcb, sizeof(Fcb));
    RtlZeroMemory(&Vcb, sizeof(Vcb));
    RtlZeroMemory(&LiveRoot, sizeof(LiveRoot));
    Vcb.NodeSize = 4096;
    Vcb.TransId = 7;
    LiveRoot.Root.Id = 5;
    Fcb.Vcb = &Vcb;
    Fcb.Root.Id = 5;
    Fcb.Inode = 257;
    Fcb.Attributes = Attributes;
    StoredSize = 0;
    ExInitializeResourceLite(&Vcb.TreeLock);
    ExAcquireResourceExclusiveLite(&Vcb.TreeLock, TRUE);

    Status = BtrfsWriteDosAttributes(&Fcb, Attributes);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "write of 0x%x returned 0x%08X", (unsigned)Attributes, (unsigned)Status);
    ExReleaseResourceLite(&Vcb.TreeLock);

    Status = BtrfsReadDosAttributes(&Vcb, &LiveRoot.Root, 257, &Read);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "read of 0x%x returned 0x%08X", (unsigned)Attributes, (unsigned)Status);
    ExDeleteResourceLite(&Vcb.TreeLock);
    return Read;
}

int main(void)
{
    static const struct { ULONG Bit; const CHAR *Name; } Cases[] = {
        { FILE_ATTRIBUTE_READONLY, "readonly" },
        { FILE_ATTRIBUTE_HIDDEN, "hidden" },
        { FILE_ATTRIBUTE_SYSTEM, "system" },
        { FILE_ATTRIBUTE_ARCHIVE, "archive" },
        { FILE_ATTRIBUTE_TEMPORARY, "temporary" },
        { FILE_ATTRIBUTE_OFFLINE, "offline" },
        { FILE_ATTRIBUTE_NOT_CONTENT_INDEXED, "not-indexed" },
    };
    ULONG Index, Read;

    /* Each bit NTFS persists through FileBasicInformation round-trips through the xattr */
    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        Read = RoundTrip(Cases[Index].Bit);
        HOST_CHECK_MSG((Read & Cases[Index].Bit) == Cases[Index].Bit, "%s (0x%x) reads back as 0x%x",
                       Cases[Index].Name, (unsigned)Cases[Index].Bit, (unsigned)Read);
    }

    /* The combination round-trips whole */
    Read = RoundTrip(FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE);
    HOST_CHECK_MSG((Read & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE)) ==
                   (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE),
                   "combination reads back as 0x%x", (unsigned)Read);

    /* Bits NTFS does not persist through attribute sets stay out of the xattr */
    Read = RoundTrip(FILE_ATTRIBUTE_COMPRESSED | FILE_ATTRIBUTE_ENCRYPTED | FILE_ATTRIBUTE_ARCHIVE);
    HOST_CHECK_MSG((Read & (FILE_ATTRIBUTE_COMPRESSED | FILE_ATTRIBUTE_ENCRYPTED)) == 0 &&
                   (Read & FILE_ATTRIBUTE_ARCHIVE) == FILE_ATTRIBUTE_ARCHIVE,
                   "non-persistent bits leak into the readback 0x%x", (unsigned)Read);
    return HOST_CHECK_DONE();
}
