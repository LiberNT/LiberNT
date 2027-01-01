/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A file that loses one of its names keeps the data that is still in the cache
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "btrfs_file_shim.h"

static FILE_OBJECT FileObject, OtherObject;
static BTRFS_FCB Other;
static BTRFS_CCB Ccb, OtherCcb;
static ULONGLONG Taken;

NTSTATUS BtrfsLookupName(PBTRFS_VCB Volume, const BTRFS_ROOT *Root, ULONGLONG Directory, PCUNICODE_STRING Name,
                         BOOLEAN IgnoreCase, PBTRFS_KEY Location, PUCHAR Type, PWCHAR OpenComponent)
{
    if (!Taken)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    Location->ObjectId = Taken;
    Location->Type = BTRFS_INODE_ITEM_KEY;
    Location->Offset = 0;
    *Type = BTRFS_FT_REG_FILE;
    return STATUS_SUCCESS;
}

static VOID DeleteName(ULONG LinkCount)
{
    FILE_DISPOSITION_INFORMATION Disposition = { TRUE };

    MakeFile(LinkCount);
    OpenFcb(&File, &FileObject, &Ccb);
    HOST_CHECK(Write(&FileObject, 0, 0, 3 * SECTOR) == STATUS_SUCCESS && Dirty == 3 * SECTOR);
    HOST_CHECK(SetInformation(&FileObject, FileDispositionInformation, &Disposition, sizeof(Disposition)) == STATUS_SUCCESS);
    HOST_CHECK(Send(BtrfsDispatchCleanup, &FileObject, 0, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Disk.LinkCount == LinkCount - 1 && File.InodeItem.LinkCount == LinkCount - 1 && !File.DeletePending);
    HOST_CHECK(File.Removed == (LinkCount == 1));
}

static VOID ReplaceName(ULONG LinkCount)
{
    MakeFile(LinkCount);
    OpenFcb(&File, &FileObject, &Ccb);
    HOST_CHECK(Write(&FileObject, 0, 0, 3 * SECTOR) == STATUS_SUCCESS);
    HOST_CHECK(Send(BtrfsDispatchCleanup, &FileObject, 0, NULL, NULL) == STATUS_SUCCESS && Dirty == 3 * SECTOR);

    RtlZeroMemory(&Other, sizeof(Other));
    ExInitializeResourceLite(&Other.MainResource);
    InitializeListHead(&Other.OpenFiles);
    InsertTailList(&Vcb.FcbList, &Other.VcbLinks);
    Other.Signature = BTRFS_FCB_SIGNATURE;
    Other.Vcb = &Vcb;
    Other.Inode = OTHER_INODE;
    Inodes[1].LinkCount = 1;
    Other.InodeItem = Inodes[1];
    OpenFcb(&Other, &OtherObject, &OtherCcb);
    Taken = FILE_INODE;
    HOST_CHECK(GiveName(&OtherObject, FileRenameInformation, L"b.txt") == STATUS_SUCCESS);
    Taken = 0;
    HOST_CHECK(Disk.LinkCount == LinkCount - 1 && File.Removed == (LinkCount == 1) && Inodes[1].LinkCount == 1);
}

int main(void)
{
    /* The last name takes the data along */
    DeleteName(1);
    HOST_CHECK(Dirty == 0 && File.Header.FileSize.QuadPart == 0);
    ReplaceName(1);
    HOST_CHECK(Dirty == 0);

    DeleteName(2);
    HOST_CHECK_MSG(Dirty == 3 * SECTOR, "%u of %u bytes are left for the other name", (unsigned)Dirty, 3 * SECTOR);
    HOST_CHECK(File.Header.FileSize.QuadPart == 3 * SECTOR);
    LazyWrite(&FileObject);
    HOST_CHECK_MSG(Disk.Size == 3 * SECTOR && Disk.LinkCount == 1, "%llu bytes and %u names are on the disk",
                   (unsigned long long)Disk.Size, (unsigned)Disk.LinkCount);

    ReplaceName(2);
    HOST_CHECK_MSG(Dirty == 3 * SECTOR, "%u of %u bytes are left for the name that was not replaced", (unsigned)Dirty, 3 * SECTOR);
    HOST_CHECK(File.InodeItem.LinkCount == 1);
    LazyWrite(&FileObject);
    HOST_CHECK_MSG(Disk.Size == 3 * SECTOR && Disk.LinkCount == 1, "%llu bytes and %u names are on the disk",
                   (unsigned long long)Disk.Size, (unsigned)Disk.LinkCount);
    return HOST_CHECK_DONE();
}
