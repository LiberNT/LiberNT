/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Setting the times of a file or its name does not undo what the lazy writer writes at the same time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "btrfs_file_shim.h"

static FILE_OBJECT FileObject;
static BTRFS_CCB Ccb;

NTSTATUS BtrfsLookupName(PBTRFS_VCB Volume, const BTRFS_ROOT *Root, ULONGLONG Directory, PCUNICODE_STRING Name,
                         BOOLEAN IgnoreCase, PBTRFS_KEY Location, PUCHAR Type, PWCHAR OpenComponent)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

/* The lazy writer waits for the trees and gets them as soon as the other request lets go of them */
static VOID LazyWriterRuns(VOID)
{
    LazyWrite(&FileObject);
}

int main(void)
{
    FILE_BASIC_INFORMATION Basic = { .LastWriteTime.QuadPart = 132223104000000000LL };

    MakeFile(1);
    OpenFcb(&File, &FileObject, &Ccb);
    HOST_CHECK(Write(&FileObject, 0, 0, 3 * SECTOR) == STATUS_SUCCESS && Dirty == 3 * SECTOR && Disk.Size == 0);

    TreeReleased = LazyWriterRuns;
    HOST_CHECK(SetInformation(&FileObject, FileBasicInformation, &Basic, sizeof(Basic)) == STATUS_SUCCESS);
    HOST_CHECK(Dirty == 0 && Disk.Size == 3 * SECTOR && Disk.Bytes == 3 * SECTOR);
    HOST_CHECK_MSG(File.InodeItem.Size == Disk.Size && File.InodeItem.Bytes == Disk.Bytes,
                   "the open file has %llu bytes, the disk %llu", (unsigned long long)File.InodeItem.Size,
                   (unsigned long long)Disk.Size);
    HOST_CHECK(Disk.ModifyTime.Seconds == BtrfsFromNtTime(Basic.LastWriteTime).Seconds);

    /* The next write to the start of the file must not make it shorter */
    HOST_CHECK(Write(&FileObject, 0, 0, SECTOR) == STATUS_SUCCESS);
    LazyWrite(&FileObject);
    HOST_CHECK_MSG(Disk.Size == 3 * SECTOR, "the file on the disk was cut to %llu bytes", (unsigned long long)Disk.Size);
    HOST_CHECK(!Vcb.Resource.ActiveCount && !Vcb.TreeLock.ActiveCount && !File.MainResource.ActiveCount);

    /* A second name is still counted when data goes to the disk right after it was given */
    MakeFile(1);
    OpenFcb(&File, &FileObject, &Ccb);
    HOST_CHECK(Write(&FileObject, 0, 0, SECTOR) == STATUS_SUCCESS);
    TreeReleased = LazyWriterRuns;
    HOST_CHECK(GiveName(&FileObject, FileLinkInformation, L"b.txt") == STATUS_SUCCESS);
    HOST_CHECK(Dirty == 0 && Disk.Size == SECTOR);
    HOST_CHECK_MSG(Disk.LinkCount == 2 && File.InodeItem.LinkCount == 2, "the disk counts %u names, the open file %u",
                   (unsigned)Disk.LinkCount, (unsigned)File.InodeItem.LinkCount);
    HOST_CHECK(!Vcb.Resource.ActiveCount && !Vcb.TreeLock.ActiveCount && !File.MainResource.ActiveCount);
    return HOST_CHECK_DONE();
}
