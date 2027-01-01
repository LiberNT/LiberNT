/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The file system controls of files, directories and volumes on a mounted NTFS volume
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mounted_volume.h"

NTSTATUS NtfsReadVolume(ULONGLONG Offset, ULONG Length, PUCHAR Buffer);
NTSTATUS NtfsWriteVolume(ULONGLONG Offset, ULONG Length, PUCHAR Buffer);

static POBJECT_TYPE FileObjectType;
POBJECT_TYPE *const __imp_IoFileObjectType[1] = {&FileObjectType};
static PIRP TopLevel;
static BOOLEAN Caller32;

PIRP NTAPI IoGetTopLevelIrp(VOID) { return TopLevel; }
VOID NTAPI IoSetTopLevelIrp(PIRP Irp) { TopLevel = Irp; }
BOOLEAN NTAPI IoIs32bitProcess(PIRP Irp) { return Caller32; }
VOID NTAPI IoAcquireVpbSpinLock(PKIRQL Irql) { *Irql = PASSIVE_LEVEL; }
VOID NTAPI IoReleaseVpbSpinLock(KIRQL Irql) { }
NTSTATUS NTAPI ExUuidCreate(UUID *Uuid) { static UCHAR Next; memset(Uuid, 0x11 + Next++, sizeof(*Uuid)); return STATUS_SUCCESS; }
BOOLEAN NTAPI FsRtlOplockIsSharedRequest(PIRP Irp) { return FALSE; }
BOOLEAN NTAPI FsRtlCheckLockForOplockRequest(PFILE_LOCK Lock, PLARGE_INTEGER Size) { return TRUE; }
BOOLEAN NTAPI ObReferenceObjectSafeWithTag(PVOID Object, ULONG Tag) { return TRUE; }
VOID NtfsUsnDismountVolume(PVolumeContextBlock VolCB) { Note("journal closed"); }
NTSTATUS NtfsDiskReadKm(PDEVICE_OBJECT Disk, ULONG SectorBytes, ULONGLONG Offset, ULONG Length, PVOID Buffer) { return NtfsReadVolume(Offset, Length, Buffer); }
NTSTATUS NtfsDiskWriteKm(PDEVICE_OBJECT Disk, ULONG SectorBytes, ULONGLONG Offset, ULONG Length, const VOID *Buffer) { return NtfsWriteVolume(Offset, Length, (PUCHAR)Buffer); }
NTSTATUS NtfsDiskFlushMediaKm(PDEVICE_OBJECT Disk) { Note("media flush"); return STATUS_SUCCESS; }

NTSTATUS NTAPI FsRtlGetSectorSizeInformation(PDEVICE_OBJECT Disk, PFILE_FS_SECTOR_SIZE_INFORMATION Sizes)
{
    memset(Sizes, 0, sizeof(*Sizes));
    Sizes->LogicalBytesPerSector = Sizes->PhysicalBytesPerSectorForAtomicity = Sizes->PhysicalBytesPerSectorForPerformance = 512;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI FsRtlOplockFsctrl(POPLOCK Oplock, PIRP Irp, ULONG OpenCount)
{
    Note("oplock request %u", OpenCount);
    Irp->IoStatus.Status = STATUS_OPLOCK_NOT_GRANTED;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_OPLOCK_NOT_GRANTED;
}

NTSTATUS NtfsUsnFileSystemControl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    Note("journal control %x", IoGetCurrentIrpStackLocation(Irp)->Parameters.FileSystemControl.FsControlCode);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static NTSTATUS SendControl(HOST_FILE *File, BOOLEAN User, ACCESS_MASK Granted, ULONG Code, PVOID In, ULONG InLength, PVOID Out, ULONG OutLength,
                        ULONG_PTR *Information)
{
    ULONG Completed = HostCompletedIrps, Method = Code & 3, Length = max(InLength, OutLength);
    PIRP Irp;
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    if ((((Code >> 14) & FILE_READ_ACCESS) && !(Granted & FILE_READ_DATA)) || (((Code >> 14) & FILE_WRITE_ACCESS) && !(Granted & FILE_WRITE_DATA)))
        return STATUS_ACCESS_DENIED;
    Irp = HostAllocateIrp(1);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Irp->RequestorMode = User ? UserMode : KernelMode;
    Stack->MajorFunction = IRP_MJ_FILE_SYSTEM_CONTROL;
    Stack->MinorFunction = IRP_MN_USER_FS_REQUEST;
    Stack->DeviceObject = Device;
    Stack->FileObject = &File->Object;
    Stack->Parameters.FileSystemControl.FsControlCode = Code;
    Stack->Parameters.FileSystemControl.InputBufferLength = InLength;
    Stack->Parameters.FileSystemControl.OutputBufferLength = OutLength;
    if (Method == METHOD_NEITHER)
    {
        Stack->Parameters.FileSystemControl.Type3InputBuffer = In;
        Irp->UserBuffer = Out;
    }
    else if (Length)
    {
        Irp->AssociatedIrp.SystemBuffer = malloc(Length);
        memset(Irp->AssociatedIrp.SystemBuffer, 0xCC, Length);
        memcpy(Irp->AssociatedIrp.SystemBuffer, In, InLength);
    }
    Status = NtfsFsdFileSystemControl(Device, Irp);
    if (HostCompletedIrps != Completed + 1 || Irp->IoStatus.Status != Status)
        HostFail("control %x returned %x with %x and %u completions", Code, Status, Irp->IoStatus.Status, HostCompletedIrps - Completed);
    CheckIdle("control");
    if (TopLevel)
        HostFail("control %x left a top level request", Code);
    *Information = Irp->IoStatus.Information;
    if (Irp->AssociatedIrp.SystemBuffer)
    {
        if (!NT_ERROR(Status))
            memcpy(Out, Irp->AssociatedIrp.SystemBuffer, min(*Information, OutLength));
        free(Irp->AssociatedIrp.SystemBuffer);
    }
    free(Irp);
    return Status;
}

#include "modules/rostests/apitests/ntfs/controlcases.h"

#define FULL_ACCESS (FILE_GENERIC_READ | FILE_GENERIC_WRITE)
#define FILE_DATA_LENGTH 8192

VOID RamVolumeSetReadOnly(PNtfsVolume DiskVolume, BOOLEAN ReadOnly);

static const struct
{
    PCWSTR Name;
    ACCESS_MASK Access;
    ULONG Options;
    BOOLEAN HasData;
} Opens[CONTROL_HANDLES] =
{
    [CONTROL_FILE] = { L"\\file", FULL_ACCESS, 0, TRUE },
    [CONTROL_READ] = { L"\\read", FILE_READ_DATA, 0, TRUE },
    [CONTROL_APPEND] = { L"\\append", FILE_APPEND_DATA, 0, FALSE },
    [CONTROL_ATTRIBUTES] = { L"\\attributes", FILE_WRITE_ATTRIBUTES, 0, FALSE },
    [CONTROL_STREAM] = { L"\\stream:s", FULL_ACCESS, 0, TRUE },
    [CONTROL_DIRECTORY] = { L"\\directory", FULL_ACCESS, FILE_DIRECTORY_FILE, FALSE },
    [CONTROL_JUNCTION] = { L"\\junction", FULL_ACCESS, FILE_DIRECTORY_FILE, FALSE },
    [CONTROL_VOLUME] = { NULL, FULL_ACCESS, 0, FALSE },
};

static HOST_FILE Files[CONTROL_HANDLES];
static LONGLONG Input[CONTROL_BUFFER_LENGTH / sizeof(LONGLONG)], Output[CONTROL_BUFFER_LENGTH / sizeof(LONGLONG)];
static ULONG_PTR Information;

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object,
                                         POBJECT_HANDLE_INFORMATION Info)
{
    ULONG_PTR Index = (ULONG_PTR)Handle / 4;

    if (Index - 1 >= CONTROL_HANDLES)
        return STATUS_INVALID_HANDLE;
    if (Mode != KernelMode && (Access & ~Opens[Index - 1].Access))
        return STATUS_ACCESS_DENIED;
    *Object = &Files[Index - 1].Object;
    return STATUS_SUCCESS;
}

static NTSTATUS Ask(ULONG Handle, ULONG Code, PVOID In, ULONG InLength, PVOID Out, ULONG OutLength)
{
    return SendControl(&Files[Handle], TRUE, Opens[Handle].Access, Code, In, InLength, Out, OutLength, &Information);
}

static VOID WriteData(ULONG Handle, LONGLONG Offset, ULONG Length)
{
    static UCHAR Data[65536];
    PFileContextBlock File = Context(&Files[Handle]);
    LARGE_INTEGER Start = { .QuadPart = Offset };
    NTSTATUS Status;

    memset(Data, 'd', sizeof(Data));
    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(NtfsGetMainResource(File), TRUE);
    NtfsAcquireMetadata(Volume);
    Status = NtfsFileRecordWriteFileData(File->FileRec, TypeData, File->RequestedStream, Data, &Length, &Start);
    NtfsReleaseMetadata(Volume);
    NtfsRefreshFileSizes(Volume, File, &Files[Handle].Object);
    ExReleaseResourceLite(NtfsGetMainResource(File));
    KeLeaveCriticalRegion();
    if (Status != STATUS_SUCCESS)
        HostFail("write %x", Status);
}

static VOID OpenAll(VOID)
{
    ULONG Index;

    if (RamVolumeFormat() != STATUS_SUCCESS)
        HostFail("the volume was not formatted");
    LockCount = 0;
    RtlZeroMemory(&Vpb, sizeof(Vpb));
    Storage.Vpb = &Vpb;
    MountVolume();
    Kernel.PartitionBytes = 4 << 20;
    for (Index = 0; Index < CONTROL_HANDLES; Index++)
    {
        HOST_OPEN Open = { .Name = Opens[Index].Name, .Disposition = Opens[Index].Name ? FILE_OPEN_IF : FILE_OPEN, .Share = 7,
                           .Options = Opens[Index].Options | FILE_OPEN_REPARSE_POINT, .Access = Opens[Index].Access, .User = TRUE };

        if (Create(&Open, &Files[Index]) != STATUS_SUCCESS)
            HostFail("open %u: %x", Index, Files[Index].Status);
        if (Opens[Index].HasData)
            WriteData(Index, 0, FILE_DATA_LENGTH);
    }
    memcpy(Input, ControlJunction, sizeof(ControlJunction));
    if (Ask(CONTROL_JUNCTION, FSCTL_SET_REPARSE_POINT, Input, sizeof(ControlJunction), NULL, 0) != STATUS_SUCCESS)
        HostFail("the junction was not made");
    ClearNotes();
}

static VOID CloseAll(VOID)
{
    ULONG Index;

    for (Index = 0; Index < CONTROL_HANDLES; Index++)
        Close(&Files[Index]);
}

static VOID CheckAnswers(PCSTR When, const CONTROL_CASE *Case)
{
    PCSTR Answers = Case->Answers;
    CHAR Expected[32], Answer[32];
    NTSTATUS Status;
    ULONG Handle;

    for (Handle = 0; Handle < CONTROL_HANDLES; Handle++)
    {
        if (!ControlNextAnswer(&Answers, Expected))
            continue;
        ControlFillInput(Case->Code, Input);
        Status = Ask(Handle, Case->Code, Input, Case->InputLength, Output, Case->OutputLength);
        ControlDescribe(Answer, Status, Information);
        HOST_CHECK_MSG(!strcmp(Answer, Expected), "%s%s, %u in, %u out, handle %u: %s, expected %s", When, Case->Name,
                       Case->InputLength, Case->OutputLength, Handle, Answer, Expected);
    }
}

static VOID TestAnswers(VOID)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(ControlCases); Index++)
    {
        OpenAll();
        CheckAnswers("", &ControlCases[Index]);
        CloseAll();
    }
}

/* The same handles after another handle dismounted the volume */
static VOID TestDismounted(VOID)
{
    static const CONTROL_CASE Cases[] =
    {
        { "is mounted", FSCTL_IS_VOLUME_MOUNTED, 0, 0, "26e 26e 26e 26e 26e 26e 26e 26e" },
        { "mark dirty", FSCTL_MARK_VOLUME_DIRTY, 0, 0, "26e 26e 26e 26e 26e 26e 26e 26e" },
        { "is dirty", FSCTL_IS_VOLUME_DIRTY, 0, 4, "d d d d d d d 26e" },
        { "volume data", FSCTL_GET_NTFS_VOLUME_DATA, 0, 96, "26e 26e 26e 26e 26e 26e 26e 26e" },
        { "file record", FSCTL_GET_NTFS_FILE_RECORD, 8, 1036, "26e 26e 26e 26e 26e 26e 26e 26e" },
        { "bitmap", FSCTL_GET_VOLUME_BITMAP, 8, 64, "22 22 22 22 22 22 22 26e" },
        { "pointers", FSCTL_GET_RETRIEVAL_POINTERS, 8, 64, "26e 26e 26e 26e 26e 26e 26e 26e" },
        { "move", FSCTL_MOVE_FILE, 32, 0, "26e 26e 26e 26e 26e 26e 26e 26e" },
        { "shrink", FSCTL_SHRINK_VOLUME, 24, 0, "26e 26e 26e 26e 26e 26e 26e 26e" },
        { "set reparse point", FSCTL_SET_REPARSE_POINT, 36, 0, "26e 26e 26e 26e 26e 26e 26e d" },
        { "get reparse point", FSCTL_GET_REPARSE_POINT, 0, 64, "26e 26e 26e 26e 26e 26e 26e d" },
        { "delete reparse point", FSCTL_DELETE_REPARSE_POINT, 8, 0, "26e 26e 26e 26e 26e 26e 26e d" },
        { "make id", FSCTL_CREATE_OR_GET_OBJECT_ID, 0, 64, "26e 26e 26e 26e 26e 26e 26e d" },
        { "get id", FSCTL_GET_OBJECT_ID, 0, 64, "26e 26e 26e 26e 26e 26e 26e d" },
        { "set id", FSCTL_SET_OBJECT_ID, 64, 0, "26e 26e 26e 26e 26e 26e 26e d" },
        { "set id extended", FSCTL_SET_OBJECT_ID_EXTENDED, 48, 0, "26e 26e 26e 26e 26e 26e 26e d" },
        { "delete id", FSCTL_DELETE_OBJECT_ID, 0, 0, "26e 26e 26e 26e 26e 26e 26e d" },
        { "get compression", FSCTL_GET_COMPRESSION, 0, 2, "26e 26e 26e 26e 26e 26e 26e d" },
        { "set compression", FSCTL_SET_COMPRESSION, 2, 0, "26e 22 22 22 26e 26e 26e d" },
        { "sparse", FSCTL_SET_SPARSE, 0, 0, "26e 22 26e 26e 26e d d d" },
        { "zero", FSCTL_SET_ZERO_DATA, 16, 0, "26e 22 22 22 26e 26e 26e d" },
        { "ranges", FSCTL_QUERY_ALLOCATED_RANGES, 16, 16, "26e 26e 22 22 26e d d d" },
        { "unknown", FS_CONTROL(1023, METHOD_BUFFERED, FILE_ANY_ACCESS), 4, 4, "10 10 10 10 10 10 10 10" },
    };
    HOST_OPEN Open = { .Disposition = FILE_OPEN, .Access = FULL_ACCESS, .Share = 7, .User = TRUE };
    HOST_FILE Other;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        OpenAll();
        if (Create(&Open, &Other) != STATUS_SUCCESS)
            HostFail("the volume was not opened");
        HOST_CHECK(SendControl(&Other, TRUE, FULL_ACCESS, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &Information) == STATUS_SUCCESS);
        CheckAnswers("dismounted, ", &Cases[Index]);
    }
}

static VOID TestReadOnly(VOID)
{
    static const CONTROL_CASE Cases[] =
    {
        { "mark dirty", FSCTL_MARK_VOLUME_DIRTY, 0, 0, "22 22 22 22 22 22 22 a2" },
        { "is dirty", FSCTL_IS_VOLUME_DIRTY, 0, 4, "d d d d d d d 0:4" },
        { "move", FSCTL_MOVE_FILE, 31, 0, "22 22 22 22 22 22 22 23" },
        { "move", FSCTL_MOVE_FILE, 32, 0, "22 22 22 22 22 22 22 a2" },
        { "extend", FSCTL_EXTEND_VOLUME, 7, 0, "d d d d d d d d" },
        { "extend", FSCTL_EXTEND_VOLUME, 8, 0, "d d d d d d d a2" },
        { "shrink", FSCTL_SHRINK_VOLUME, 23, 0, "d d d d d d d d" },
        { "shrink", FSCTL_SHRINK_VOLUME, 24, 0, "d d d d d d d a2" },
        { "set reparse point", FSCTL_SET_REPARSE_POINT, 36, 0, "a2 22 a2 a2 a2 a2 a2 d" },
        { "get reparse point", FSCTL_GET_REPARSE_POINT, 0, 64, "275 275 275 275 275 275 0:36 d" },
        { "delete reparse point", FSCTL_DELETE_REPARSE_POINT, 8, 0, "a2 22 a2 a2 a2 a2 a2 d" },
        { "delete reparse point", FSCTL_DELETE_REPARSE_POINT, 8, 8, "d d d d d d d d" },
        { "make id", FSCTL_CREATE_OR_GET_OBJECT_ID, 0, 64, "a2 a2 a2 a2 a2 a2 a2 d" },
        { "get id", FSCTL_GET_OBJECT_ID, 0, 64, "2f0 2f0 2f0 2f0 2f0 2f0 2f0 d" },
        { "set id", FSCTL_SET_OBJECT_ID, 63, 0, "d d d d d d d d" },
        { "set id", FSCTL_SET_OBJECT_ID, 64, 0, "a2 a2 a2 a2 a2 a2 a2 d" },
        { "set id extended", FSCTL_SET_OBJECT_ID_EXTENDED, 48, 0, "a2 a2 a2 a2 a2 a2 a2 d" },
        { "delete id", FSCTL_DELETE_OBJECT_ID, 0, 0, "a2 a2 a2 a2 a2 a2 a2 d" },
        { "set compression", FSCTL_SET_COMPRESSION, 1, 0, "d 22 22 22 d d d d" },
        { "set compression", FSCTL_SET_COMPRESSION, 2, 0, "a2 22 22 22 a2 a2 a2 d" },
        { "sparse", FSCTL_SET_SPARSE, 0, 0, "a2 a2 a2 a2 a2 d d d" },
        { "zero", FSCTL_SET_ZERO_DATA, 15, 0, "d 22 22 22 d d d d" },
        { "zero", FSCTL_SET_ZERO_DATA, 16, 0, "a2 22 22 22 a2 d d d" },
        { "ranges", FSCTL_QUERY_ALLOCATED_RANGES, 16, 16, "0:16 0:16 22 22 0:16 d d d" },
    };
    ULONGLONG Before;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        OpenAll();
        RamVolumeSetReadOnly(Volume->DiskVolume, TRUE);
        Before = RamVolumeHash();
        CheckAnswers("read only, ", &Cases[Index]);
        HOST_CHECK_MSG(RamVolumeHash() == Before, "read only, %s wrote to the disk", Cases[Index].Name);
        RamVolumeSetReadOnly(Volume->DiskVolume, FALSE);
        CloseAll();
    }
}

static VOID CheckReason(PCSTR What, ULONG Handle, ULONG Reason)
{
    CHAR Text[64];

    sprintf(Text, "journal %s %x []", Files[Handle].Name, Reason);
    HOST_CHECK_MSG(Reason ? Noted(Text) : !Noted("journal"), "%s: %s", What, Log);
}

static VOID TestJournal(VOID)
{
    static const struct { ULONG Handle; LONGLONG Start, End; ULONG Reason; } Zeros[] =
    {
        { CONTROL_FILE, 0, 0, 0 },
        { CONTROL_FILE, FILE_DATA_LENGTH, 0x20000, 0 },
        { CONTROL_FILE, 4096, 0x20000, USN_REASON_DATA_OVERWRITE },
        { CONTROL_FILE, 0, 1, USN_REASON_DATA_OVERWRITE },
        { CONTROL_STREAM, 0, 4096, USN_REASON_NAMED_DATA_OVERWRITE },
    };
    static const struct { PCSTR What; ULONG Code; ULONG Value, InputLength, OutputLength, Reason; } Changes[] =
    {
        { "deleting no id", FSCTL_DELETE_OBJECT_ID, 0, 0, 0, 0 },
        { "making an id", FSCTL_CREATE_OR_GET_OBJECT_ID, 0, 0, 64, USN_REASON_OBJECT_ID_CHANGE },
        { "getting an id", FSCTL_CREATE_OR_GET_OBJECT_ID, 0, 0, 64, 0 },
        { "deleting an id", FSCTL_DELETE_OBJECT_ID, 0, 0, 0, USN_REASON_OBJECT_ID_CHANGE },
        { "ending no holes", FSCTL_SET_SPARSE, 0, 1, 0, 0 },
        { "ending no compression", FSCTL_SET_COMPRESSION, COMPRESSION_FORMAT_NONE, 2, 0, 0 },
        { "allowing holes", FSCTL_SET_SPARSE, 1, 1, 0, USN_REASON_BASIC_INFO_CHANGE },
        { "allowing holes again", FSCTL_SET_SPARSE, 1, 1, 0, 0 },
        { "ending holes", FSCTL_SET_SPARSE, 0, 1, 0, USN_REASON_BASIC_INFO_CHANGE },
        { "compressing", FSCTL_SET_COMPRESSION, COMPRESSION_FORMAT_DEFAULT, 2, 0, USN_REASON_COMPRESSION_CHANGE },
        { "compressing again", FSCTL_SET_COMPRESSION, COMPRESSION_FORMAT_LZNT1, 2, 0, 0 },
        { "setting a reparse point", FSCTL_SET_REPARSE_POINT, 0x80001234, 8, 0, USN_REASON_REPARSE_POINT_CHANGE },
        { "deleting a reparse point", FSCTL_DELETE_REPARSE_POINT, 0x80001234, 8, 0, USN_REASON_REPARSE_POINT_CHANGE },
        { "deleting no reparse point", FSCTL_DELETE_REPARSE_POINT, 0x80001234, 8, 0, 0 },
    };
    ULONG Index;

    OpenAll();
    for (Index = 0; Index < ARRAYSIZE(Zeros); Index++)
    {
        Input[0] = Zeros[Index].Start;
        Input[1] = Zeros[Index].End;
        ClearNotes();
        HOST_CHECK(Ask(Zeros[Index].Handle, FSCTL_SET_ZERO_DATA, Input, 16, NULL, 0) == STATUS_SUCCESS);
        CheckReason("zero", Zeros[Index].Handle, Zeros[Index].Reason);
    }
    for (Index = 0; Index < ARRAYSIZE(Changes); Index++)
    {
        Input[0] = Changes[Index].Value;
        ClearNotes();
        Ask(CONTROL_FILE, Changes[Index].Code, Input, Changes[Index].InputLength, Output, Changes[Index].OutputLength);
        CheckReason(Changes[Index].What, CONTROL_FILE, Changes[Index].Reason);
    }
    CloseAll();
}

/* Cached data reaches the record before its clusters change, and the lock of the file is held for both */
static VOID TestCache(VOID)
{
    static const struct { PCSTR What; ULONG Code; LONGLONG First, Second; ULONG InputLength; BOOLEAN Flushes, Purges; } Changes[] =
    {
        { "zero", FSCTL_SET_ZERO_DATA, 0, 4096, 16, TRUE, TRUE },
        { "sparse", FSCTL_SET_SPARSE, 1, 0, 1, FALSE, FALSE },
        { "compression", FSCTL_SET_COMPRESSION, COMPRESSION_FORMAT_DEFAULT, 0, 2, TRUE, FALSE },
    };
    static UCHAR CacheMap;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Changes); Index++)
    {
        PFILE_OBJECT File = &Files[CONTROL_FILE].Object;
        PCSTR What = Changes[Index].What;
        ULONGLONG Before;

        OpenAll();
        File->SectionObjectPointer->SharedCacheMap = &CacheMap;
        File->Flags &= ~FO_FILE_MODIFIED;
        Input[0] = Changes[Index].First;
        Input[1] = Changes[Index].Second;

#define CHANGE() Ask(CONTROL_FILE, Changes[Index].Code, Input, Changes[Index].InputLength, NULL, 0)
        Before = RamVolumeHash();
        if (Changes[Index].Flushes)
        {
            Kernel.FlushStatus = STATUS_DISK_FULL;
            HOST_CHECK_MSG(CHANGE() == STATUS_DISK_FULL, "%s after a failed flush", What);
            Kernel.FlushStatus = STATUS_SUCCESS;
        }
        if (Changes[Index].Purges)
        {
            Kernel.CachePinned = TRUE;
            HOST_CHECK_MSG(CHANGE() == STATUS_USER_MAPPED_FILE, "%s of a mapped file", What);
            Kernel.CachePinned = FALSE;
        }
        HOST_CHECK_MSG(RamVolumeHash() == Before && !(File->Flags & FO_FILE_MODIFIED) && !Noted("journal"),
                       "the refused %s left a trace", What);

        ClearNotes();
        HOST_CHECK_MSG(CHANGE() == STATUS_SUCCESS, "%s", What);
        HOST_CHECK_MSG(Noted("cache flush [M]") == Changes[Index].Flushes && Noted("cache purge [M]") == Changes[Index].Purges &&
                       Noted("cache sizes"), "%s: %s", What, Log);
        HOST_CHECK_MSG(File->Flags & FO_FILE_MODIFIED, "%s is no change of the file", What);
        File->SectionObjectPointer->SharedCacheMap = NULL;
        CloseAll();
#undef CHANGE
    }
}

static VOID TestCallerBuffers(VOID)
{
    static const struct { PCSTR What; ULONG Handle, Code, InputLength; } Controls[] =
    {
        { "bitmap", CONTROL_VOLUME, FSCTL_GET_VOLUME_BITMAP, 8 },
        { "pointers", CONTROL_FILE, FSCTL_GET_RETRIEVAL_POINTERS, 8 },
        { "ranges", CONTROL_FILE, FSCTL_QUERY_ALLOCATED_RANGES, 16 },
    };
    ULONG Index;

    OpenAll();
    for (Index = 0; Index < ARRAYSIZE(Controls); Index++)
    {
        ULONG Handle = Controls[Index].Handle, Code = Controls[Index].Code, Length = Controls[Index].InputLength;

        Input[0] = 0;
        Input[1] = 0x100000;
        HOST_CHECK_MSG(Ask(Handle, Code, NULL, Length, Output, 64) == STATUS_INVALID_USER_BUFFER, "%s, no input", Controls[Index].What);
        HOST_CHECK_MSG(Ask(Handle, Code, (PVOID)0x10, Length, Output, 64) == STATUS_INVALID_USER_BUFFER, "%s, bad input",
                       Controls[Index].What);
        HOST_CHECK_MSG(Ask(Handle, Code, Input, Length, NULL, 64) == STATUS_INVALID_USER_BUFFER, "%s, no output", Controls[Index].What);
        HOST_CHECK_MSG(Ask(Handle, Code, Input, Length, (PVOID)0x10, 64) == STATUS_INVALID_USER_BUFFER, "%s, bad output",
                       Controls[Index].What);
        HOST_CHECK_MSG(NT_ERROR(Ask(Handle, Code, (PUCHAR)Input + 1, Length, Output, 64)) == (Code == FSCTL_QUERY_ALLOCATED_RANGES),
                       "%s, odd input", Controls[Index].What);
    }
    CloseAll();
}

static VOID TestShrinkOwner(VOID)
{
    HOST_OPEN Open = { .Disposition = FILE_OPEN, .Access = FULL_ACCESS, .Share = 7, .User = TRUE };
    SHRINK_VOLUME_INFORMATION Request = { .ShrinkRequestType = ShrinkPrepare, .NewNumberOfSectors = 8000 };
    HOST_FILE Other;

#define SHRINK(File) SendControl(File, TRUE, FULL_ACCESS, FSCTL_SHRINK_VOLUME, &Request, sizeof(Request), NULL, 0, &Information)
    OpenAll();
    if (Create(&Open, &Other) != STATUS_SUCCESS)
        HostFail("the volume was not opened");
    HOST_CHECK(SHRINK(&Other) == STATUS_SUCCESS);
    HOST_CHECK(SHRINK(&Files[CONTROL_VOLUME]) == STATUS_DEVICE_BUSY);
    Request.ShrinkRequestType = ShrinkAbort;
    HOST_CHECK(SHRINK(&Other) == STATUS_INVALID_PARAMETER);
    Request.NewNumberOfSectors = 0;
    HOST_CHECK(SHRINK(&Files[CONTROL_VOLUME]) == STATUS_INVALID_PARAMETER);
    Close(&Other);
    Request.ShrinkRequestType = ShrinkPrepare;
    Request.NewNumberOfSectors = 8000;
    HOST_CHECK(SHRINK(&Files[CONTROL_VOLUME]) == STATUS_SUCCESS);
    Request.ShrinkRequestType = ShrinkCommit;
    HOST_CHECK(SHRINK(&Files[CONTROL_VOLUME]) == STATUS_INVALID_PARAMETER);
    Request.NewNumberOfSectors = 0;
    HOST_CHECK(SHRINK(&Files[CONTROL_VOLUME]) == STATUS_SUCCESS);
    HOST_CHECK(SHRINK(&Files[CONTROL_VOLUME]) == STATUS_INVALID_PARAMETER);
    CloseAll();
#undef SHRINK
}

static VOID TestVolumeData(VOID)
{
    PNTFS_FILE_RECORD_OUTPUT_BUFFER Record = (PNTFS_FILE_RECORD_OUTPUT_BUFFER)Output;
    PNTFS_VOLUME_DATA_BUFFER Data = (PNTFS_VOLUME_DATA_BUFFER)Output;
    PNTFS_EXTENDED_VOLUME_DATA Extended = (PNTFS_EXTENDED_VOLUME_DATA)(Data + 1);
    PVOLUME_BITMAP_BUFFER Bitmap = (PVOLUME_BITMAP_BUFFER)Output;
    LONGLONG Clusters;

    OpenAll();
    memset(Output, 0xEE, sizeof(Output));
    HOST_CHECK(Ask(CONTROL_FILE, FSCTL_GET_NTFS_VOLUME_DATA, NULL, 0, Output, 113) == STATUS_SUCCESS);
    HOST_CHECK(Extended->ByteCount == 16 && Extended->MajorVersion == 3 && Extended->MinorVersion == 1);
    HOST_CHECK(Extended->BytesPerPhysicalSector == 512 && Extended->LfsMajorVersion == 1 && Extended->LfsMinorVersion == 1);
    Clusters = Data->TotalClusters.QuadPart;
    Input[0] = Data->MftValidDataLength.QuadPart / Data->BytesPerFileRecordSegment;
    HOST_CHECK(Ask(CONTROL_VOLUME, FSCTL_GET_NTFS_FILE_RECORD, Input, 8, Output, 1036) == STATUS_INVALID_PARAMETER);

    Input[0] = 0x0009000100000005LL;
    HOST_CHECK(Ask(CONTROL_VOLUME, FSCTL_GET_NTFS_FILE_RECORD, Input, 8, Output, 100) == STATUS_BUFFER_OVERFLOW && Information == 100);
    HOST_CHECK(Record->FileReferenceNumber.QuadPart == 5 && Record->FileRecordLength == 1024);
    HOST_CHECK(!memcmp(Record->FileRecordBuffer, "FILE", 4));

    Input[0] = Clusters;
    HOST_CHECK(Ask(CONTROL_VOLUME, FSCTL_GET_VOLUME_BITMAP, Input, 8, Output, 24) == STATUS_INVALID_PARAMETER);
    Input[0] = -1;
    HOST_CHECK(Ask(CONTROL_VOLUME, FSCTL_GET_VOLUME_BITMAP, Input, 8, Output, 24) == STATUS_INVALID_PARAMETER);
    Input[0] = Clusters - 1;
    HOST_CHECK(Ask(CONTROL_VOLUME, FSCTL_GET_VOLUME_BITMAP, Input, 8, Output, 24) == STATUS_SUCCESS);
    HOST_CHECK(Information == FIELD_OFFSET(VOLUME_BITMAP_BUFFER, Buffer) + 1);
    HOST_CHECK(Bitmap->StartingLcn.QuadPart == ((Clusters - 1) & ~7LL));
    HOST_CHECK(Bitmap->BitmapSize.QuadPart == Clusters - ((Clusters - 1) & ~7LL));
    CloseAll();
}

static VOID TestRanges(VOID)
{
    OpenAll();
    Input[0] = 4096;
    Input[1] = 0x100000;
    HOST_CHECK(Ask(CONTROL_FILE, FSCTL_QUERY_ALLOCATED_RANGES, Input, 16, Output, 64) == STATUS_SUCCESS && Information == 16);
    HOST_CHECK(Output[0] == 4096 && Output[1] == 4096);
    Input[0] = FILE_DATA_LENGTH;
    HOST_CHECK(Ask(CONTROL_FILE, FSCTL_QUERY_ALLOCATED_RANGES, Input, 16, Output, 64) == STATUS_SUCCESS && Information == 0);
    Input[0] = COMPRESSION_FORMAT_LZNT1;
    HOST_CHECK(Ask(CONTROL_STREAM, FSCTL_SET_COMPRESSION, Input, 2, NULL, 0) == STATUS_SUCCESS);
    Input[0] = 0;
    HOST_CHECK(Ask(CONTROL_STREAM, FSCTL_QUERY_ALLOCATED_RANGES, Input, 16, Output, 64) == STATUS_SUCCESS && Information == 16);
    HOST_CHECK(Output[0] == 0 && Output[1] == FILE_DATA_LENGTH);

    WriteData(CONTROL_FILE, 0x80000, 0x10000);
    HOST_CHECK(Ask(CONTROL_FILE, FSCTL_SET_SPARSE, NULL, 0, NULL, 0) == STATUS_SUCCESS);
    Input[0] = 0x10000;
    Input[1] = 0x80000;
    HOST_CHECK(Ask(CONTROL_FILE, FSCTL_SET_ZERO_DATA, Input, 16, NULL, 0) == STATUS_SUCCESS);
    Input[0] = 0;
    Input[1] = 0x100000;
    HOST_CHECK(Ask(CONTROL_FILE, FSCTL_QUERY_ALLOCATED_RANGES, Input, 16, Output, 31) == STATUS_BUFFER_OVERFLOW && Information == 16);
    HOST_CHECK(Ask(CONTROL_FILE, FSCTL_QUERY_ALLOCATED_RANGES, Input, 16, Output, 64) == STATUS_SUCCESS && Information == 32);
    HOST_CHECK(Output[0] == 0 && Output[1] == 0x10000 && Output[2] == 0x80000 && Output[3] == 0x10000);
    Input[0] = -1;
    HOST_CHECK(Ask(CONTROL_FILE, FSCTL_QUERY_ALLOCATED_RANGES, Input, 16, Output, 64) == STATUS_INVALID_PARAMETER);
    Input[0] = 1;
    Input[1] = MAXLONGLONG;
    HOST_CHECK(Ask(CONTROL_FILE, FSCTL_QUERY_ALLOCATED_RANGES, Input, 16, Output, 64) == STATUS_INVALID_PARAMETER);
    CloseAll();
}

static VOID TestReparse(VOID)
{
    static const ULONG Tagged[] = { 0x80001234, 16, 1, 2, 3, 4 }, Reserved[] = { 1, 0 }, Other[] = { 0x80001235, 0 };
    static const ULONG Named[] = { 0x1234, 4, 11, 12, 13, 14, 15 }, OtherName[] = { 0x1234, 4, 11, 12, 13, 99, 15 };

#define SET(Handle, Point) Ask(Handle, FSCTL_SET_REPARSE_POINT, (PVOID)Point, sizeof(Point), NULL, 0)
    OpenAll();
    HOST_CHECK(SET(CONTROL_FILE, Reserved) == STATUS_IO_REPARSE_TAG_INVALID);
    HOST_CHECK(SET(CONTROL_FILE, Tagged) == STATUS_SUCCESS);
    HOST_CHECK(SET(CONTROL_FILE, Other) == STATUS_IO_REPARSE_TAG_MISMATCH);
    HOST_CHECK(Ask(CONTROL_FILE, FSCTL_GET_REPARSE_POINT, NULL, 0, Output, 23) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(Ask(CONTROL_FILE, FSCTL_GET_REPARSE_POINT, NULL, 0, Output, 24) == STATUS_SUCCESS && Information == 24);
    HOST_CHECK(!memcmp(Output, Tagged, sizeof(Tagged)));
    HOST_CHECK(SET(CONTROL_STREAM, Named) == STATUS_SUCCESS);
    HOST_CHECK(SET(CONTROL_STREAM, OtherName) == STATUS_REPARSE_ATTRIBUTE_CONFLICT);
    HOST_CHECK(Ask(CONTROL_STREAM, FSCTL_DELETE_REPARSE_POINT, (PVOID)Other, 8, NULL, 0) == STATUS_IO_REPARSE_TAG_MISMATCH);
    HOST_CHECK(Ask(CONTROL_JUNCTION, FSCTL_GET_REPARSE_POINT, NULL, 0, Output, 30) == STATUS_BUFFER_OVERFLOW && Information == 30);
    HOST_CHECK(!memcmp(Output, ControlJunction, 30));
    CloseAll();
#undef SET
}

int main(void)
{
    TestAnswers();
    TestDismounted();
    TestReadOnly();
    TestJournal();
    TestCache();
    TestCallerBuffers();
    TestShrinkOwner();
    TestVolumeData();
    TestRanges();
    TestReparse();
    return HOST_CHECK_DONE();
}
