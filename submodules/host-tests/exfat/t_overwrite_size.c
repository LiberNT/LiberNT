/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Overwriting an exFAT file keeps the size that a write through another handle sets, and fails for a mapped image
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/exfat/exfat.h"
#include <hostrt.h>

#define OLD_SIZE 10000
#define NEW_SIZE 3000
#define CLUSTER 4096

static PEXFAT_FCB Fcb;
static LONGLONG CacheFileSize;
static BOOLEAN WriteWaiting, WriteHolds, WriteLate, WriteRan, InWrite;
static BOOLEAN ImageMapped, CheckedUnlocked;

static VOID WaitingWriteGetsResource(VOID);

static VOID ReleaseResource(PERESOURCE Resource)
{
    ExReleaseResourceLite(Resource);
    if (Fcb && Resource == &Fcb->MainResource && WriteWaiting && !Resource->ActiveCount)
    {
        WriteWaiting = FALSE;
        WaitingWriteGetsResource();
    }
}

#define ExReleaseResourceLite ReleaseResource
#include "drivers/filesystems/exfat/create.c"
#include "drivers/filesystems/exfat/misc.c"

static EXFAT_GLOBAL_DATA GlobalData;
PEXFAT_GLOBAL_DATA ExFatGlobalData = &GlobalData;

/* The size change of the cached path of ExFatWrite, under MainResource exclusive */
static VOID Write(VOID)
{
    InWrite = TRUE;
    Fcb->Header.FileSize.QuadPart = NEW_SIZE;
    Fcb->Header.AllocationSize.QuadPart = CLUSTER;
    Fcb->Header.ValidDataLength.QuadPart = NEW_SIZE;
    CcSetFileSizes(NULL, (PCC_FILE_SIZES)&Fcb->Header.AllocationSize);
    InWrite = FALSE;
    WriteHolds = FALSE;
    WriteRan = TRUE;
    ExReleaseResourceLite(&Fcb->MainResource);
}

static VOID WaitingWriteGetsResource(VOID)
{
    ExAcquireResourceExclusiveLite(&Fcb->MainResource, TRUE);
    WriteHolds = TRUE;
    if (!WriteLate)
        Write();
}

/* A write that holds the resource runs after the create has read the sizes it passes here */
VOID NTAPI CcSetFileSizes(PFILE_OBJECT FileObject, PCC_FILE_SIZES FileSizes)
{
    LONGLONG Size = FileSizes->FileSize.QuadPart;

    if (!InWrite && WriteHolds)
        Write();
    CacheFileSize = Size;
}

BOOLEAN NTAPI MmCanFileBeTruncated(PSECTION_OBJECT_POINTERS SectionPointer, PLARGE_INTEGER NewFileSize)
{
    return TRUE;
}

BOOLEAN NTAPI MmFlushImageSection(PSECTION_OBJECT_POINTERS SectionPointer, MMFLUSH_TYPE FlushType)
{
    if (!Fcb->MainResource.ActiveCount)
        CheckedUnlocked = TRUE;
    return !ImageMapped;
}

FRESULT f_open(FIL *fp, const TCHAR *path, BYTE mode)
{
    RtlZeroMemory(fp, sizeof(*fp));
    return FR_OK;
}

FRESULT f_close(FIL *fp)
{
    return FR_OK;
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

VOID NTAPI ExSystemTimeToLocalTime(PLARGE_INTEGER SystemTime, PLARGE_INTEGER LocalTime)
{
    *LocalTime = *SystemTime;
}

VOID NTAPI RtlTimeToTimeFields(PLARGE_INTEGER Time, PTIME_FIELDS TimeFields)
{
    static const TIME_FIELDS Fields = { .Year = 2026, .Month = 12, .Day = 16 };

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

static VOID Run(ULONG Disposition, ACCESS_MASK Access, BOOLEAN WithWrite, BOOLEAN Late)
{
    static EXFAT_VCB Vcb;
    static DEVICE_OBJECT Device, Global;
    static FILE_OBJECT FileObject;
    static WCHAR Name[] = L"\\a.txt";
    IO_SECURITY_CONTEXT Security = { .DesiredAccess = Access };
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\a.txt");
    FILINFO Information = { .fsize = OLD_SIZE, .fattrib = AM_ARC };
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
    WriteWaiting = FALSE;
    Fcb = ExFatCreateFcb(&Vcb, &Path, &Information, FALSE);
    Fcb->OpenHandleCount = 1;
    Fcb->SectionObjectPointers.SharedCacheMap = Fcb;
    CacheFileSize = OLD_SIZE;
    RtlZeroMemory(&FileObject, sizeof(FileObject));
    FileObject.FileName.Buffer = Name;
    FileObject.FileName.Length = sizeof(Name) - sizeof(UNICODE_NULL);
    FileObject.FileName.MaximumLength = sizeof(Name);
    Irp = IoAllocateIrp(1, FALSE);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->FileObject = &FileObject;
    Stack->Parameters.Create.SecurityContext = &Security;
    Stack->Parameters.Create.Options = (Disposition << 24) | FILE_NON_DIRECTORY_FILE;
    Stack->Parameters.Create.ShareAccess = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    WriteWaiting = WithWrite;
    WriteLate = Late;
    WriteHolds = WriteRan = CheckedUnlocked = FALSE;

    Status = ExFatCreate(&Device, Irp);
    HOST_CHECK_MSG(!CheckedUnlocked, "disposition %u: the image was checked without the file lock", (unsigned)Disposition);
    if (ImageMapped)
    {
        HOST_CHECK_MSG(Status == STATUS_SHARING_VIOLATION && !Fcb->MainResource.ActiveCount && !Vcb.Resource.ActiveCount,
                       "disposition %u, access 0x%X on a mapped image returned 0x%08X", (unsigned)Disposition,
                       (unsigned)Access, (unsigned)Status);
        HOST_CHECK_MSG(Fcb->Header.FileSize.QuadPart == OLD_SIZE && CacheFileSize == OLD_SIZE && Fcb->OpenHandleCount == 1,
                       "disposition %u, access 0x%X changed the file of a mapped image", (unsigned)Disposition,
                       (unsigned)Access);
        return;
    }
    if (WriteHolds)
        Write();
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && WriteRan == WithWrite && !Fcb->MainResource.ActiveCount,
                   "disposition %u returned 0x%08X", (unsigned)Disposition, (unsigned)Status);
    HOST_CHECK_MSG(Fcb->Header.FileSize.QuadPart == (WithWrite ? NEW_SIZE : 0) &&
                   Fcb->Header.ValidDataLength.QuadPart == (WithWrite ? NEW_SIZE : 0) &&
                   Fcb->Header.AllocationSize.QuadPart == (WithWrite ? CLUSTER : 0),
                   "disposition %u, %s write: the FCB shows a size of %lld", (unsigned)Disposition,
                   !WithWrite ? "no" : Late ? "a late" : "an immediate", (long long)Fcb->Header.FileSize.QuadPart);
    HOST_CHECK_MSG(CacheFileSize == (WithWrite ? NEW_SIZE : 0), "disposition %u, %s write: the cache map shows a size of %lld",
                   (unsigned)Disposition, !WithWrite ? "no" : Late ? "a late" : "an immediate", (long long)CacheFileSize);
}

int main(void)
{
    Run(FILE_OVERWRITE, FILE_WRITE_DATA, FALSE, FALSE);
    Run(FILE_OVERWRITE, FILE_WRITE_DATA, TRUE, FALSE);
    Run(FILE_OVERWRITE, FILE_WRITE_DATA, TRUE, TRUE);
    Run(FILE_SUPERSEDE, FILE_WRITE_DATA, TRUE, FALSE);
    Run(FILE_SUPERSEDE, FILE_WRITE_DATA, TRUE, TRUE);

    ImageMapped = TRUE;
    Run(FILE_OPEN, FILE_WRITE_DATA, FALSE, FALSE);
    Run(FILE_OVERWRITE, FILE_READ_DATA, FALSE, FALSE);
    Run(FILE_OVERWRITE_IF, FILE_READ_DATA, FALSE, FALSE);
    return HOST_CHECK_DONE();
}
