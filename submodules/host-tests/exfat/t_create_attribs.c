/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/gpl-2.0-or-later)
 * PURPOSE:     Creation-time FileAttributes land on the new file and directory, the way NTFS applies them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/exfat/exfat.h"
#include <hostrt.h>

#define CLUSTER 4096

static BYTE ChmodValue, ChmodMask;
static int ChmodCalls, CloseCalls, UnlinkCalls;
static BOOLEAN FailChmod, ReadOnly, FileOpen, UnlinkedWhileOpen;
static FRESULT UnlinkResult;

#include "drivers/filesystems/exfat/create.c"
#include "drivers/filesystems/exfat/misc.c"

static EXFAT_GLOBAL_DATA GlobalData;
PEXFAT_GLOBAL_DATA ExFatGlobalData = &GlobalData;

FRESULT f_open(FIL *fp, const TCHAR *path, BYTE mode)
{
    FileOpen = TRUE;
    RtlZeroMemory(fp, sizeof(*fp));
    return FR_OK;
}

FRESULT f_close(FIL *fp)
{
    CloseCalls++;
    FileOpen = FALSE;
    return FR_OK;
}

FRESULT f_mkdir(const TCHAR *path)
{
    return FR_OK;
}

FRESULT f_chmod(const TCHAR *path, BYTE attr, BYTE mask)
{
    ChmodValue = attr;
    ChmodMask = mask;
    ChmodCalls++;
    ReadOnly = BooleanFlagOn(attr, AM_RDO);
    if (FailChmod && ChmodCalls == 1)
        return FR_DISK_ERR;
    return FR_OK;
}

FRESULT f_unlink(const TCHAR *path)
{
    UnlinkCalls++;
    UnlinkedWhileOpen |= FileOpen;
    return ReadOnly ? FR_DENIED : UnlinkResult;
}

/* the parent directory reads as empty: every probe finds the leaf missing */
FRESULT f_opendir(DIR *dp, const TCHAR *path)
{
    RtlZeroMemory(dp, sizeof(*dp));
    return FR_OK;
}

FRESULT f_readdir(DIR *dp, FILINFO *fno)
{
    fno->fname[0] = 0;
    return FR_OK;
}

FRESULT f_closedir(DIR *dp)
{
    return FR_OK;
}

FRESULT f_stat(const TCHAR *path, FILINFO *fno)
{
    return FR_NO_FILE;
}

BOOLEAN NTAPI MmCanFileBeTruncated(PSECTION_OBJECT_POINTERS SectionPointer, PLARGE_INTEGER NewFileSize)
{
    return TRUE;
}

BOOLEAN NTAPI MmFlushImageSection(PSECTION_OBJECT_POINTERS SectionPointer, MMFLUSH_TYPE FlushType)
{
    return TRUE;
}

VOID NTAPI InitializeSListHead(PSLIST_HEADER SListHead)
{
}

VOID NTAPI FsRtlInitializeFileLock(PFILE_LOCK FileLock, PCOMPLETE_LOCK_IRP_ROUTINE CompleteLockIrpRoutine,
                                   PUNLOCK_ROUTINE UnlockRoutine)
{
}

NTSTATUS NTAPI IoCheckShareAccess(ACCESS_MASK DesiredAccess, ULONG DesiredShareAccess, PFILE_OBJECT FileObject,
                                  PSHARE_ACCESS ShareAccess, BOOLEAN Update)
{
    return STATUS_SUCCESS;
}

VOID NTAPI IoSetShareAccess(ACCESS_MASK DesiredAccess, ULONG DesiredShareAccess, PFILE_OBJECT FileObject,
                            PSHARE_ACCESS ShareAccess)
{
}

VOID NTAPI ExSystemTimeToLocalTime(PLARGE_INTEGER SystemTime, PLARGE_INTEGER LocalTime)
{
    *LocalTime = *SystemTime;
}

VOID NTAPI RtlTimeToTimeFields(PLARGE_INTEGER Time, PTIME_FIELDS TimeFields)
{
    static const TIME_FIELDS Fields = { .Year = 2026, .Month = 12, .Day = 26 };

    *TimeFields = Fields;
}

BOOLEAN NTAPI RtlTimeFieldsToTime(PTIME_FIELDS TimeFields, PLARGE_INTEGER Time)
{
    Time->QuadPart = 0;
    return TRUE;
}

VOID NTAPI ExLocalTimeToSystemTime(PLARGE_INTEGER LocalTime, PLARGE_INTEGER SystemTime)
{
    *SystemTime = *LocalTime;
}

static PEXFAT_FCB LastFcb;

static VOID Run(BOOLEAN Directory, ULONG CreateAttributes, ULONG ExpectedNt, BYTE ExpectedFat, BOOLEAN ExpectChmod)
{
    static EXFAT_VCB Vcb;
    static DEVICE_OBJECT Device, Global;
    static FILE_OBJECT FileObject;
    static WCHAR Name[] = L"\\a.txt";
    IO_SECURITY_CONTEXT Security = { .DesiredAccess = FILE_WRITE_DATA };
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    PIRP Irp;

    RtlZeroMemory(&Vcb, sizeof(Vcb));
    ExInitializeResourceLite(&Vcb.Resource);
    ExInitializeResourceLite(&Vcb.FatFsResource);
    InitializeListHead(&Vcb.FcbListHead);
    InitializeListHead(&Vcb.NotifyListHead);
    Vcb.Mounted = TRUE;
    Vcb.BytesPerCluster = CLUSTER;
    Device.DeviceExtension = &Vcb;
    GlobalData.DeviceObject = &Global;
    ExInitializeNPagedLookasideList(&GlobalData.CcbLookaside, NULL, NULL, 0, sizeof(EXFAT_CCB), 'cCxE', 0);
    RtlZeroMemory(&FileObject, sizeof(FileObject));
    FileObject.FileName.Buffer = Name;
    FileObject.FileName.Length = sizeof(Name) - sizeof(UNICODE_NULL);
    FileObject.FileName.MaximumLength = sizeof(Name);
    Irp = IoAllocateIrp(1, FALSE);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->FileObject = &FileObject;
    Stack->Parameters.Create.SecurityContext = &Security;
    Stack->Parameters.Create.Options = (FILE_CREATE << 24) | (Directory ? FILE_DIRECTORY_FILE : FILE_NON_DIRECTORY_FILE);
    Stack->Parameters.Create.ShareAccess = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    Stack->Parameters.Create.FileAttributes = CreateAttributes;
    FileOpen = ReadOnly = UnlinkedWhileOpen = FALSE;
    ChmodCalls = CloseCalls = UnlinkCalls = 0;
    ChmodValue = ChmodMask = 0;

    Status = ExFatCreate(&Device, Irp);

    IoFreeIrp(Irp);
    if (FailChmod)
    {
        UNICODE_STRING Root = RTL_CONSTANT_STRING(L"\\");

        HOST_CHECK_MSG(Status == STATUS_IO_DEVICE_ERROR, "lost attribute error 0x%08X", (unsigned)Status);
        HOST_CHECK_MSG(!FileOpen && CloseCalls == (Directory ? 0 : 1), "wrong close count %d", CloseCalls);
        HOST_CHECK_MSG(UnlinkCalls == ((CreateAttributes & FILE_ATTRIBUTE_READONLY) ? 2 : 1) &&
                       !ReadOnly && !UnlinkedWhileOpen, "incorrect rollback after attribute failure");
        HOST_CHECK_MSG(IsListEmpty(&Vcb.FcbListHead) && !Vcb.OpenHandleCount, "failed create published a handle");
        HOST_CHECK_MSG(!Vcb.Resource.ActiveCount && !Vcb.FatFsResource.ActiveCount, "failed create retained a lock");
        HOST_CHECK_MSG(UnlinkResult == FR_OK ||
                       (Vcb.NamespaceGeneration != 0 && !ExFatLookupDirIndex(&Vcb, &Root)),
                       "failed rollback left a stale index");
        return;
    }

    /* find the FCB the creation linked into the volume */
    LastFcb = NULL;
    if (!IsListEmpty(&Vcb.FcbListHead))
        LastFcb = CONTAINING_RECORD(Vcb.FcbListHead.Flink, EXFAT_FCB, ListEntry);

    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "create with attributes 0x%x returned 0x%08X",
                   CreateAttributes, (unsigned)Status);
    HOST_CHECK_MSG(ChmodCalls == (ExpectChmod ? 1 : 0),
                   "create with attributes 0x%x: f_chmod ran %d times", CreateAttributes, ChmodCalls);
    if (ExpectChmod)
        HOST_CHECK_MSG(ChmodValue == ExpectedFat && ChmodMask == (AM_RDO | AM_HID | AM_SYS | AM_ARC),
                       "create with attributes 0x%x: f_chmod wrote value 0x%x mask 0x%x",
                       CreateAttributes, ChmodValue, ChmodMask);
    if (LastFcb)
        HOST_CHECK_MSG(LastFcb->FileAttributes == ExpectedNt,
                       "create with attributes 0x%x: the FCB reads back 0x%x",
                       CreateAttributes, LastFcb->FileAttributes);
    else
        HOST_CHECK_MSG(FALSE, "create with attributes 0x%x linked no FCB", CreateAttributes);
}

int main(void)
{
    /* Windows 11 evidence: create readbacks RDONLY=0x21 HIDDEN=0x22 R|H=0x23 SYSTEM=0x24 ARCHIVE=0x20 R|H|S=0x27 */
    Run(FALSE, FILE_ATTRIBUTE_READONLY, FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_ARCHIVE, AM_RDO | AM_ARC, TRUE);
    Run(FALSE, FILE_ATTRIBUTE_HIDDEN, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_ARCHIVE, AM_HID | AM_ARC, TRUE);
    Run(FALSE, FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM,
            FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE,
            AM_RDO | AM_HID | AM_SYS | AM_ARC, TRUE);
    Run(FALSE, FILE_ATTRIBUTE_ARCHIVE, FILE_ATTRIBUTE_ARCHIVE, 0, FALSE);
    Run(FALSE, FILE_ATTRIBUTE_NORMAL, FILE_ATTRIBUTE_ARCHIVE, 0, FALSE);
    /* Windows 11 evidence: file-TEMP create-rb=0x120 — the bit never reaches the disk,
       it rides the FCB and the directory index in memory */
    Run(FALSE, FILE_ATTRIBUTE_TEMPORARY, FILE_ATTRIBUTE_TEMPORARY | FILE_ATTRIBUTE_ARCHIVE, 0, FALSE);

    /* a directory takes the bits it is given, without archive */
    Run(TRUE, FILE_ATTRIBUTE_READONLY, FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_DIRECTORY, AM_RDO, TRUE);
    Run(TRUE, FILE_ATTRIBUTE_HIDDEN, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_DIRECTORY, AM_HID, TRUE);
    Run(TRUE, FILE_ATTRIBUTE_NORMAL, FILE_ATTRIBUTE_DIRECTORY, 0, FALSE);

    /* An attribute write may fail during sync, after setting the read-only bit. */
    FailChmod = TRUE;
    Run(FALSE, FILE_ATTRIBUTE_READONLY, 0, 0, FALSE);
    Run(TRUE, FILE_ATTRIBUTE_READONLY, 0, 0, FALSE);
    UnlinkResult = FR_NOT_READY;
    Run(FALSE, FILE_ATTRIBUTE_HIDDEN, 0, 0, FALSE);
    return HOST_CHECK_DONE();
}
