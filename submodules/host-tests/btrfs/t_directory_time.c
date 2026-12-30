/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A handle to a directory sees the times that a change in the directory gives it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "btrfs_file_shim.h"
#include "drivers/filesystems/btrfs/dirctrl.c"

#define CREATED 132223104000000000LL
#define CHOSEN (CREATED - 315360000000000LL)

static FILE_OBJECT First, Second;
static BTRFS_CCB FirstCcb, SecondCcb;
static LONGLONG Clock;

LARGE_INTEGER BtrfsTime(const BTRFS_TIME *Time)
{
    LARGE_INTEGER Result;

    Result.QuadPart = Time->Seconds * 10000000 + Time->Nanoseconds / 100 + BTRFS_UNIX_EPOCH_100NS;
    return Result;
}

NTSTATUS BtrfsUnicodeToUtf8(PCUNICODE_STRING Name, PCHAR Buffer, ULONG BufferSize, PULONG Length)
{
    ULONG i;

    *Length = Name->Length / sizeof(WCHAR);
    HOST_CHECK(*Length <= BufferSize);
    for (i = 0; i < *Length; i++)
        Buffer[i] = (CHAR)Name->Buffer[i];
    return STATUS_SUCCESS;
}

ULONG BtrfsNameHash(const CHAR *Name, SIZE_T Length) { return (ULONG)Length; }
/* No item is there yet */
NTSTATUS BtrfsSearchForWrite(PBTRFS_VCB Volume, PBTRFS_LIVE_ROOT Root, const BTRFS_KEY *Key, LONG InsertLength, PBTRFS_PATH Path)
{
    static BTRFS_HEADER Header;
    static BTRFS_NODE Leaf = { .Header = &Header };

    RtlZeroMemory(Path, sizeof(*Path));
    Path->Nodes[0] = &Leaf;
    return STATUS_SUCCESS;
}

ULONGLONG BtrfsFileId(const BTRFS_ROOT *Root, ULONGLONG Inode) { return Inode; }

/* An empty directory with two handles */
static VOID Start(VOID)
{
    MakeFile(1);
    Clock = CREATED;
    Disk.Mode = BTRFS_S_IFDIR | 0755;
    Disk.CreateTime = Disk.AccessTime = Disk.ModifyTime = Disk.ChangeTime = BtrfsFromNtTime((LARGE_INTEGER){ .QuadPart = CREATED });
    File.InodeItem = Disk;
    File.Directory = TRUE;
    OpenFcb(&File, &First, &FirstCcb);
    OpenFcb(&File, &Second, &SecondCcb);
}

static LONGLONG Later(VOID)
{
    Clock += 600000000;
    HostSetSystemTime(Clock);
    return Clock;
}

static VOID AddFile(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"new.txt");

    BtrfsAcquireTreeExclusive(&Vcb);
    HOST_CHECK(RealLinkEntry(&Vcb, &File.Root, FILE_INODE, &Name, OTHER_INODE, BTRFS_FT_REG_FILE) == STATUS_SUCCESS);
    BtrfsReleaseTree(&Vcb);
}

static VOID TakeFile(VOID)
{
    BtrfsAcquireTreeExclusive(&Vcb);
    HOST_CHECK(BtrfsTouchDirectory(&Vcb, &File.Root, FILE_INODE, -14) == STATUS_SUCCESS);
    BtrfsReleaseTree(&Vcb);
}

static VOID Query(PFILE_OBJECT FileObject, FILE_INFORMATION_CLASS Class, PVOID Buffer, ULONG Length)
{
    IO_STACK_LOCATION Stack = { 0 };

    Stack.Parameters.QueryFile.FileInformationClass = Class;
    Stack.Parameters.QueryFile.Length = Length;
    HOST_CHECK(Send(BtrfsDispatchQueryInformation, FileObject, 0, &Stack, Buffer) == STATUS_SUCCESS);
}

static VOID CheckOne(const char *What, const char *Class, LARGE_INTEGER Created, LARGE_INTEGER Written, LARGE_INTEGER Changed,
                     LONGLONG Write, LONGLONG Change)
{
    HOST_CHECK(Created.QuadPart == CREATED);
    HOST_CHECK_MSG(Written.QuadPart == Write, "%s, %s: last write time off by %lld s", What, Class,
                   (long long)(Written.QuadPart - Write) / 10000000);
    HOST_CHECK_MSG(Changed.QuadPart == Change, "%s, %s: change time off by %lld s", What, Class,
                   (long long)(Changed.QuadPart - Change) / 10000000);
}

/* Every way to ask a handle that was open before the change */
static VOID Check(const char *What, LONGLONG Write, LONGLONG Change)
{
    union { FILE_ALL_INFORMATION Info; UCHAR Space[sizeof(FILE_ALL_INFORMATION) + 64]; } All;
    union { FILE_DIRECTORY_INFORMATION Info; UCHAR Space[sizeof(FILE_DIRECTORY_INFORMATION) + 64]; } Listed;
    PFILE_OBJECT Handles[] = { &First, &Second };
    FILE_NETWORK_OPEN_INFORMATION Network;
    FILE_BASIC_INFORMATION Basic;
    PIO_STACK_LOCATION Stack;
    PIRP Irp;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Handles); i++)
    {
        Query(Handles[i], FileBasicInformation, &Basic, sizeof(Basic));
        CheckOne(What, "basic", Basic.CreationTime, Basic.LastWriteTime, Basic.ChangeTime, Write, Change);
        Query(Handles[i], FileNetworkOpenInformation, &Network, sizeof(Network));
        CheckOne(What, "network", Network.CreationTime, Network.LastWriteTime, Network.ChangeTime, Write, Change);
        Query(Handles[i], FileAllInformation, &All, sizeof(All));
        CheckOne(What, "all", All.Info.BasicInformation.CreationTime, All.Info.BasicInformation.LastWriteTime,
                 All.Info.BasicInformation.ChangeTime, Write, Change);

        Irp = IoAllocateIrp(1, FALSE);
        IoSetNextIrpStackLocation(Irp);
        Stack = IoGetCurrentIrpStackLocation(Irp);
        Stack->MinorFunction = IRP_MN_QUERY_DIRECTORY;
        Stack->Flags = SL_RESTART_SCAN | SL_RETURN_SINGLE_ENTRY;
        Stack->FileObject = Handles[i];
        Stack->Parameters.QueryDirectory.FileInformationClass = FileDirectoryInformation;
        Stack->Parameters.QueryDirectory.Length = sizeof(Listed);
        Irp->UserBuffer = &Listed;
        HOST_CHECK(BtrfsDispatchDirectoryControl(&Device, Irp) == STATUS_SUCCESS);
        HOST_CHECK(Listed.Info.FileNameLength == sizeof(WCHAR) && Listed.Info.FileName[0] == L'.');
        CheckOne(What, "listed", Listed.Info.CreationTime, Listed.Info.LastWriteTime, Listed.Info.ChangeTime, Write, Change);
        Irp->UserBuffer = NULL;
        IoFreeIrp(Irp);
    }
    HOST_CHECK(!Vcb.TreeLock.ActiveCount && !File.MainResource.ActiveCount);
}

int main(void)
{
    FILE_BASIC_INFORMATION Basic = { .LastWriteTime.QuadPart = CHOSEN };
    LONGLONG Now;

    BtrfsGlobal.FsDeviceObject = NULL;

    Start();
    Later();
    Check("nothing changed", CREATED, CREATED);
    Now = Later();
    AddFile();
    Later();
    Check("new file", Now, Now);
    Now = Later();
    TakeFile();
    Later();
    Check("file gone", Now, Now);

    Now = Later();
    HOST_CHECK(SetInformation(&First, FileBasicInformation, &Basic, sizeof(Basic)) == STATUS_SUCCESS);
    Later();
    Check("time set", CHOSEN, Now);
    Now = Later();
    AddFile();
    Check("new file after a time was set", Now, Now);

    /* A directory that is deleted while a handle is open has no inode on the disk any more */
    TakeFile();
    File.InodeItem = Disk;
    File.Removed = TRUE;
    RtlZeroMemory(&Disk, sizeof(Disk));
    Check("deleted", Now, Now);
    return HOST_CHECK_DONE();
}
