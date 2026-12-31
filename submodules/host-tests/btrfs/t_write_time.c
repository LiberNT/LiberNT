/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Writing to a file moves its last write time and its change time, unless the program set them itself
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "btrfs_file_shim.h"
#include "drivers/filesystems/btrfs/create.c"

#define YEAR 315360000000000LL
#define CREATED 132223104000000000LL
#define CHOSEN (CREATED - 3 * YEAR)

static FILE_OBJECT First, Second;
static BTRFS_CCB FirstCcb, SecondCcb;
static LONGLONG Clock;

NTSTATUS BtrfsLookupName(PBTRFS_VCB Volume, const BTRFS_ROOT *Root, ULONGLONG Directory, PCUNICODE_STRING Name,
                         BOOLEAN IgnoreCase, PBTRFS_KEY Location, PUCHAR Type, PWCHAR OpenComponent)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

LARGE_INTEGER BtrfsTime(const BTRFS_TIME *Time)
{
    LARGE_INTEGER Result;

    Result.QuadPart = Time->Seconds * 10000000 + Time->Nanoseconds / 100 + BTRFS_UNIX_EPOCH_100NS;
    return Result;
}

static LONGLONG Later(VOID)
{
    Clock += 600000000;
    HostSetSystemTime(Clock);
    return Clock;
}

static VOID Start(VOID)
{
    MakeFile(1);
    Clock = CREATED;
    Disk.CreateTime = Disk.AccessTime = Disk.ModifyTime = Disk.ChangeTime = BtrfsFromNtTime((LARGE_INTEGER){ .QuadPart = CREATED });
    File.InodeItem = Disk;
    OpenFcb(&File, &First, &FirstCcb);
    OpenFcb(&File, &Second, &SecondCcb);
}

static FILE_BASIC_INFORMATION Query(PFILE_OBJECT FileObject)
{
    FILE_BASIC_INFORMATION Basic = { 0 };
    IO_STACK_LOCATION Stack = { 0 };

    Stack.Parameters.QueryFile.FileInformationClass = FileBasicInformation;
    Stack.Parameters.QueryFile.Length = sizeof(Basic);
    HOST_CHECK(Send(BtrfsDispatchQueryInformation, FileObject, 0, &Stack, &Basic) == STATUS_SUCCESS);
    return Basic;
}

static VOID Set(PFILE_OBJECT FileObject, LONGLONG Write, LONGLONG Change, ULONG Attributes)
{
    FILE_BASIC_INFORMATION Basic = { .LastWriteTime.QuadPart = Write, .ChangeTime.QuadPart = Change, .FileAttributes = Attributes };

    HOST_CHECK(SetInformation(FileObject, FileBasicInformation, &Basic, sizeof(Basic)) == STATUS_SUCCESS);
}

/* What an open handle sees, and what is on the disk once the data is there */
static VOID Check(const char *What, LONGLONG Write, LONGLONG Change)
{
    FILE_BASIC_INFORMATION Basic = Query(&Second);

    HOST_CHECK_MSG(Basic.LastWriteTime.QuadPart == Write, "%s: last write time off by %lld s", What,
                   (long long)(Basic.LastWriteTime.QuadPart - Write) / 10000000);
    HOST_CHECK_MSG(Basic.ChangeTime.QuadPart == Change, "%s: change time off by %lld s", What,
                   (long long)(Basic.ChangeTime.QuadPart - Change) / 10000000);
    HOST_CHECK(Basic.CreationTime.QuadPart == CREATED);
    Later();
    LazyWrite(&First);
    HOST_CHECK_MSG(BtrfsTime(&Disk.ModifyTime).QuadPart == Write, "%s: last write time on the disk off by %lld s", What,
                   (long long)(BtrfsTime(&Disk.ModifyTime).QuadPart - Write) / 10000000);
    HOST_CHECK_MSG(BtrfsTime(&Disk.ChangeTime).QuadPart == Change, "%s: change time on the disk off by %lld s", What,
                   (long long)(BtrfsTime(&Disk.ChangeTime).QuadPart - Change) / 10000000);
    HOST_CHECK(Query(&Second).LastWriteTime.QuadPart == Write);
}

/* The packet and the list of the reserved ranges still get their memory, the data does not */
static VOID FailedWrite(ULONG Offset)
{
    const LONGLONG Size = File.Header.FileSize.QuadPart;

    HostPoolFailAfter = File.ReservedCount ? 2 : 1;
    HOST_CHECK(Write(&First, IRP_NOCACHE, Offset, SECTOR) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(HostPoolFailAfter == -1 && File.Header.FileSize.QuadPart == Size);
    HostPoolFailAfter = -1;
}

int main(void)
{
    FILE_DISPOSITION_INFORMATION Disposition = { TRUE };
    FILE_END_OF_FILE_INFORMATION End = { .EndOfFile.QuadPart = 2 * SECTOR };
    LONGLONG Now, Before;

    BtrfsGlobal.FsDeviceObject = NULL;

    Start();
    Now = Later();
    HOST_CHECK(Write(&First, 0, 0, SECTOR) == STATUS_SUCCESS);
    Check("cached write", Now, Now);

    Now = Later();
    HOST_CHECK(Write(&First, IRP_NOCACHE, 0, SECTOR) == STATUS_SUCCESS);
    Check("uncached write", Now, Now);

    Now = Later();
    HOST_CHECK(SetInformation(&First, FileEndOfFileInformation, &End, sizeof(End)) == STATUS_SUCCESS);
    Check("new size", Now, Now);

    Later();
    HOST_CHECK(SetInformation(&First, FileEndOfFileInformation, &End, sizeof(End)) == STATUS_SUCCESS);
    Check("same size", Now, Now);

    Now = Later();
    HOST_CHECK(BtrfsOverwrite(&File, &First) == STATUS_SUCCESS);
    Check("overwrite", Now, Now);

    /* A write that is refused changes nothing */
    Before = Now;
    Later();
    Vcb.Writable = FALSE;
    HOST_CHECK(Write(&First, 0, 0, SECTOR) == STATUS_MEDIA_WRITE_PROTECTED);
    Vcb.Writable = TRUE;
    Check("refused write", Before, Before);

    /* Nor does a write that fails before any data is on the disk */
    Later();
    FailedWrite(0);
    Check("failed write", Before, Before);
    Later();
    FailedWrite(2 * SECTOR);
    Check("failed write at the end", Before, Before);
    Now = Later();
    HOST_CHECK(Write(&First, 0, 0, SECTOR) == STATUS_SUCCESS);
    Later();
    FailedWrite(SECTOR);
    Check("failed write after a cached one", Now, Now);
    Now = Later();
    HOST_CHECK(Write(&First, IRP_NOCACHE, SECTOR, SECTOR) == STATUS_SUCCESS);
    Check("uncached write after a failed one", Now, Now);
    Before = Later();
    HOST_CHECK(Write(&First, 0, 0, SECTOR) == STATUS_SUCCESS);
    FailedWrite(SECTOR);
    Now = Later();
    Set(&First, 0, 0, FILE_ATTRIBUTE_NORMAL);
    Check("attributes after a failed write", Before, Now);

    /* A copy writes the data and gives the new file the time of the old one before the data is on the disk */
    Start();
    Later();
    HOST_CHECK(Write(&First, 0, 0, SECTOR) == STATUS_SUCCESS);
    Now = Later();
    Set(&First, CHOSEN, 0, 0);
    Check("copy", CHOSEN, Now);

    /* The same handle leaves the time alone from then on, another handle does not */
    Now = Later();
    HOST_CHECK(Write(&First, 0, 0, SECTOR) == STATUS_SUCCESS);
    Check("write after own time", CHOSEN, Now);
    Now = Later();
    HOST_CHECK(Write(&Second, 0, 0, SECTOR) == STATUS_SUCCESS);
    Check("write through another handle", Now, Now);

    /* -1 stops the updates for the handle, -2 lets them go on */
    Start();
    Set(&First, -1, -1, 0);
    Later();
    HOST_CHECK(Write(&First, 0, 0, SECTOR) == STATUS_SUCCESS);
    Check("updates stopped", CREATED, CREATED);
    Later();
    HOST_CHECK(Write(&First, IRP_NOCACHE, 0, SECTOR) == STATUS_SUCCESS);
    Check("updates stopped, uncached", CREATED, CREATED);
    Set(&First, -2, -2, 0);
    Now = Later();
    HOST_CHECK(Write(&First, 0, 0, SECTOR) == STATUS_SUCCESS);
    Check("updates resumed", Now, Now);

    /* New attributes move the change time only, and do not lose the time of a write that is still in the cache */
    Now = Later();
    HOST_CHECK(Write(&First, 0, 0, SECTOR) == STATUS_SUCCESS);
    Before = Now;
    Now = Later();
    Set(&First, 0, 0, FILE_ATTRIBUTE_NORMAL);
    Check("attributes", Before, Now);

    /* Nor does a second name */
    Before = Later();
    HOST_CHECK(Write(&First, 0, 0, SECTOR) == STATUS_SUCCESS);
    Now = Later();
    HOST_CHECK(GiveName(&First, FileLinkInformation, L"b.txt") == STATUS_SUCCESS);
    Check("second name", Before, Now);

    /* Nor does a name that goes away */
    Before = Later();
    HOST_CHECK(Write(&First, 0, 0, SECTOR) == STATUS_SUCCESS);
    HOST_CHECK(SetInformation(&First, FileDispositionInformation, &Disposition, sizeof(Disposition)) == STATUS_SUCCESS);
    HOST_CHECK(Send(BtrfsDispatchCleanup, &First, 0, NULL, NULL) == STATUS_SUCCESS && Disk.LinkCount == 2);
    Now = Later();
    HOST_CHECK(Send(BtrfsDispatchCleanup, &Second, 0, NULL, NULL) == STATUS_SUCCESS && Disk.LinkCount == 1);
    Check("name deleted", Before, Now);
    HOST_CHECK(!Vcb.Resource.ActiveCount && !Vcb.TreeLock.ActiveCount && !File.MainResource.ActiveCount &&
               !File.PagingIoResource.ActiveCount);
    return HOST_CHECK_DONE();
}
