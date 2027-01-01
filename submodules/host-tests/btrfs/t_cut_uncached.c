/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A cut drops what the memory holds of a file that was filled through a view and never cached
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "btrfs_file_shim.h"
#include "drivers/filesystems/btrfs/create.c"

static FILE_OBJECT Object;
static BTRFS_CCB Ccb;

static VOID SetEnd(ULONG Size)
{
    FILE_END_OF_FILE_INFORMATION End = { .EndOfFile.QuadPart = Size };

    HOST_CHECK(SetInformation(&Object, FileEndOfFileInformation, &End, sizeof(End)) == STATUS_SUCCESS);
    HOST_CHECK(File.Header.FileSize.QuadPart == Size && Disk.Size == Size);
}

static VOID FillThroughView(VOID)
{
    MakeFile(1);
    OpenFcb(&File, &Object, &Ccb);
    SetEnd(4 * SECTOR);
    Dirty = 4 * SECTOR;
}

int main(void)
{
    static const ULONG Cuts[] = { 0, 100, SECTOR, SECTOR + 100, 3 * SECTOR + 1 };
    FILE_OBJECT Opened = { 0 };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cuts); i++)
    {
        FillThroughView();
        SetEnd(Cuts[i]);
        HOST_CHECK_MSG(Dirty == Cuts[i], "cut to %u: %u bytes are in memory", (unsigned)Cuts[i], (unsigned)Dirty);
        SetEnd(4 * SECTOR);
        HOST_CHECK_MSG(Dirty == Cuts[i], "cut to %u and grown: %u bytes are in memory", (unsigned)Cuts[i], (unsigned)Dirty);
    }

    FillThroughView();
    HOST_CHECK(BtrfsOverwrite(&File, &Opened) == STATUS_SUCCESS && File.Header.FileSize.QuadPart == 0);
    HOST_CHECK_MSG(Dirty == 0, "overwritten: %u bytes are in memory", (unsigned)Dirty);
    return HOST_CHECK_DONE();
}
