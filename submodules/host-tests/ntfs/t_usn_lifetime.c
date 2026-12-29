/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep waiting journal reads with the journal that accepted them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/usn.c"
#include "drivers/filesystems/ntfs_new/volumelock.c"
#include "drivers/filesystems/ntfs_new/dismount.c"
#include <hostrt.h>

PDEVICE_OBJECT NtfsDiskFileSystemDeviceObject;
static VolumeContextBlock Volume;
static DEVICE_OBJECT Device, Storage;
static VPB Vpb;
static FILE_OBJECT Object, ClosingObject;
static FileContextBlock File, ClosingFile;
NTSTATUS NtfsVolumeTrackUse(PNtfsVolume DiskVolume, BOOLEAN Enable) { return STATUS_SUCCESS; }

static BOOLEAN DismountOnRelease, CleanupOnProbe, CancelOnInsert;
static BOOLEAN ChangeOnJournalLock, ChangeOnMetadata;
static PFILE_OBJECT NewLockOwner;
static BOOLEAN UnlockOnChange;
static ULONG LateQueries;
static NTSTATUS LockFlushStatus;
static PCWSTR LinkName;
static PIRP NewRead;
static struct
{
    USN Next;
    UCHAR Records[512];
} Output[6];

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }

VOID NTAPI IoAcquireVpbSpinLock(PKIRQL Irql) { KeRaiseIrql(DISPATCH_LEVEL, Irql); }
VOID NTAPI IoReleaseVpbSpinLock(KIRQL Irql) { KeLowerIrql(Irql); }
VOID NtfsCancelShrink(PVolumeContextBlock VolCB, PFILE_OBJECT FileObject)
{
    HOST_CHECK(!VolCB->VolumeStateMutex.Owner && VolCB->VolumeLockOwner == FileObject);
}

NTSTATUS NTAPI FsRtlNotifyVolumeEvent(PFILE_OBJECT Object, ULONG Event) { return STATUS_SUCCESS; }
NTSTATUS NtfsFlushVolume(PVolumeContextBlock VolCB, BOOLEAN Purge)
{
    HOST_CHECK(VolCB == &Volume && Purge && !Volume.UsnMutex.Owner && !Volume.VolumeStateMutex.Owner);
    return LockFlushStatus;
}

static VOID ChangeBeforeLock(PBOOLEAN Pending)
{
    if (*Pending)
    {
        *Pending = FALSE;
        HOST_CHECK(!Volume.UsnMutex.Owner);
        HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
        if (NewLockOwner)
        {
            IO_STACK_LOCATION Stack = {0};
            NTSTATUS Status;

            Stack.FileObject = NewLockOwner;
            Status = NtfsLockOrUnlockVolume(&Device, &Stack, TRUE);
            HOST_CHECK(Status == STATUS_SUCCESS && Volume.VolumeLockOwner == NewLockOwner);
            if (UnlockOnChange)
            {
                Status = NtfsLockOrUnlockVolume(&Device, &Stack, FALSE);
                HOST_CHECK(Status == STATUS_SUCCESS && !Volume.VolumeLockOwner);
            }
            return;
        }
        WriteBooleanRelease(&Volume.Dismounted, TRUE);
        NtfsUsnDismountVolume(&Volume);
    }
}

VOID NTAPI ExAcquireFastMutex(PFAST_MUTEX Mutex)
{
    KIRQL OldIrql;

    if (Mutex == &Volume.UsnMutex)
        ChangeBeforeLock(&ChangeOnJournalLock);
    KeRaiseIrql(APC_LEVEL, &OldIrql);
    ExAcquireFastMutexUnsafe(Mutex);
    Mutex->OldIrql = OldIrql;
}

VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock)
{
    ChangeBeforeLock(&ChangeOnMetadata);
}
VOID FASTCALL ExfAcquirePushLockShared(PEX_PUSH_LOCK Lock)
{
    ChangeBeforeLock(&ChangeOnMetadata);
}
VOID FASTCALL ExfReleasePushLockShared(PEX_PUSH_LOCK Lock) { }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock)
{
    if (DismountOnRelease)
    {
        DismountOnRelease = FALSE;
        HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
        WriteBooleanRelease(&Volume.Dismounted, TRUE);
        NtfsUsnDismountVolume(&Volume);
    }
}

VOID NTAPI MmProbeAndLockPages(PMDL Mdl, KPROCESSOR_MODE AccessMode, LOCK_OPERATION Operation)
{
    Mdl->MdlFlags |= MDL_PAGES_LOCKED;
    if (CleanupOnProbe)
    {
        CleanupOnProbe = FALSE;
        HOST_CHECK(!Volume.UsnMutex.Owner);
        ClosingFile.CleanupComplete = TRUE;
        NtfsUsnCleanupVolumeOpen(&Volume, &ClosingObject);
    }
}

BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume Disk) { return FALSE; }
ULONG NtfsVolumeGetBytesPerSector(PNtfsVolume Disk) { return 512; }
UINT8 NtfsVolumeGetSectorsPerCluster(PNtfsVolume Disk) { return 8; }
UINT64 NtfsVolumeGetClustersInVolume(PNtfsVolume Disk)
{
    if (Volume.Dismounted || Volume.VolumeLockOwner)
        LateQueries++;
    return 65536;
}
PNtfsMasterFileTable NtfsVolumeGetMft(PNtfsVolume Disk) { return (PNtfsMasterFileTable)Disk; }

NTSTATUS NtfsVolumeQueryInformation(PNtfsVolume Disk, PNtfsVolumeInformation Information)
{
    if (Volume.Dismounted || Volume.VolumeLockOwner)
        LateQueries++;
    RtlZeroMemory(Information, sizeof(*Information));
    Information->BytesPerFileRecordSegment = 1024;
    return STATUS_SUCCESS;
}

ULONGLONG NtfsFileRecordGetReference(PNtfsFileRecord Record)
{
    if (Volume.Dismounted || Volume.VolumeLockOwner)
        LateQueries++;
    return 44;
}

NTSTATUS NtfsFileRecordGetBasicInformation(PNtfsFileRecord Record, PNtfsFileBasicInformation Information)
{
    RtlZeroMemory(Information, sizeof(*Information));
    return STATUS_SUCCESS;
}

NTSTATUS NtfsMasterFileTableEnumerateLinks(PNtfsMasterFileTable Mft, PNtfsFileRecord Record, PULONG Context,
                                          PULONGLONG Parent, PUNICODE_STRING Name)
{
    *Parent = 5;
    RtlInitUnicodeString(Name, LinkName);
    return STATUS_SUCCESS;
}

static PIRP Request(ULONG Code, PVOID Input, ULONG Size)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);

    Stack->DeviceObject = &Device;
    Stack->MajorFunction = IRP_MJ_FILE_SYSTEM_CONTROL;
    Stack->FileObject = &Object;
    Stack->Parameters.FileSystemControl.FsControlCode = Code;
    Stack->Parameters.FileSystemControl.InputBufferLength = Size;
    if (Code == FSCTL_DELETE_USN_JOURNAL)
        Irp->AssociatedIrp.SystemBuffer = Input;
    else
        Stack->Parameters.FileSystemControl.Type3InputBuffer = Input;
    return Irp;
}

static NTSTATUS CreateJournal(void)
{
    CREATE_USN_JOURNAL_DATA Create = {0};
    PIRP Irp = Request(FSCTL_CREATE_USN_JOURNAL, &Create, sizeof(Create));
    NTSTATUS Status = NtfsUsnFileSystemControl(&Device, Irp);

    HOST_CHECK(Irp->IoStatus.Status == Status);
    IoFreeIrp(Irp);
    return Status;
}

static NTSTATUS NTAPI CancelledOnInsert(PDEVICE_OBJECT Target, PIRP Irp, PVOID Context)
{
    HOST_CHECK(!Volume.UsnMutex.Owner);
    HOST_CHECK(KeGetCurrentIrql() < DISPATCH_LEVEL);
    HOST_CHECK(Irp->IoStatus.Status == STATUS_CANCELLED);
    return STATUS_SUCCESS;
}

static PIRP ReadSized(PFILE_OBJECT Owner, ULONG Index, USN Start, ULONGLONG Wait, ULONGLONG Timeout,
                      ULONG Mask, ULONG Size, NTSTATUS Expected)
{
    READ_USN_JOURNAL_DATA_V0 Read = {0};
    PIRP Irp = Request(FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read));
    NTSTATUS Status;

    IoGetCurrentIrpStackLocation(Irp)->FileObject = Owner;
    Read.StartUsn = Start;
    Read.Timeout = Timeout;
    Read.BytesToWaitFor = Wait;
    Read.ReasonMask = Mask;
    Read.UsnJournalID = Volume.UsnJournal->JournalId;
    if (CancelOnInsert)
    {
        PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
        Stack->CompletionRoutine = CancelledOnInsert;
        Stack->Control |= SL_INVOKE_ON_CANCEL | SL_INVOKE_ON_ERROR;
        Irp->Cancel = TRUE;
        CancelOnInsert = FALSE;
    }
    Irp->UserBuffer = &Output[Index];
    IoGetCurrentIrpStackLocation(Irp)->Parameters.FileSystemControl.OutputBufferLength = Size;
    Status = NtfsUsnFileSystemControl(&Device, Irp);
    HOST_CHECK(Status == Expected);
    return Irp;
}

static PIRP ReadFiltered(PFILE_OBJECT Owner, ULONG Index, USN Start, ULONGLONG Wait, ULONG Mask, NTSTATUS Expected)
{
    return ReadSized(Owner, Index, Start, Wait, 0, Mask, sizeof(Output[Index]), Expected);
}

static PIRP ReadFrom(PFILE_OBJECT Owner, ULONG Index, USN Start, ULONGLONG Wait, NTSTATUS Expected)
{
    return ReadFiltered(Owner, Index, Start, Wait, MAXULONG, Expected);
}

static PIRP ReadChanges(PFILE_OBJECT Owner, ULONG Index, NTSTATUS Expected)
{
    return ReadFrom(Owner, Index, 0, 1, Expected);
}

static NTSTATUS NTAPI Recreate(PDEVICE_OBJECT Target, PIRP Irp, PVOID Context)
{
    NTSTATUS Status;

    HOST_CHECK(!Volume.UsnMutex.Owner);
    HOST_CHECK(!Volume.UsnJournal);
    HOST_CHECK(Irp->IoStatus.Status == STATUS_JOURNAL_DELETE_IN_PROGRESS);
    Status = CreateJournal();
    HOST_CHECK(Status == STATUS_SUCCESS);
    NewRead = ReadChanges(&Object, 2, STATUS_PENDING);
    return STATUS_SUCCESS;
}

static VOID FreeRead(PIRP Irp)
{
    HOST_CHECK(!Irp->Tail.Overlay.DriverContext[0]);
    MmUnlockPages(Irp->MdlAddress);
    IoFreeMdl(Irp->MdlAddress);
    IoFreeIrp(Irp);
}

static VOID FinishRead(PIRP Irp, NTSTATUS Status)
{
    HOST_CHECK(Irp->IoStatus.Status == Status);
    if (Status == STATUS_SUCCESS)
        HOST_CHECK(Irp->IoStatus.Information > sizeof(USN) && Irp->IoStatus.Information <= sizeof(Output[0]));
    else
        HOST_CHECK(Irp->IoStatus.Information == (Status == STATUS_JOURNAL_ENTRY_DELETED ? sizeof(USN) : 0));
    FreeRead(Irp);
}

static VOID CheckReadSize(USN Start, ULONG Length, ULONGLONG Wait, ULONG Mask, USN Next, ULONG Payload)
{
    FILE_OBJECT Reader = {0};
    ULONG Completed = HostCompletedIrps;
    PIRP Irp;

    Reader.FsContext2 = &File;
    RtlFillMemory(&Output[2], sizeof(Output[2]), 0x5a);
    Irp = ReadSized(&Reader, 2, Start, Wait, 0, Mask, Length, STATUS_SUCCESS);
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    if (Irp->Tail.Overlay.DriverContext[0])
        NtfsUsnCleanupVolumeOpen(&Volume, &Reader);
    HOST_CHECK(Irp->IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(Irp->IoStatus.Information == sizeof(USN) + Payload);
    HOST_CHECK(Output[2].Next == Next && Output[2].Records[Payload] == 0x5a);
    if (Payload)
        HOST_CHECK(((PUSN_RECORD_V2)Output[2].Records)->Usn == Start);
    FreeRead(Irp);
}

static VOID CheckCancellation(VOID)
{
    ULONG Completed = HostCompletedIrps;
    PIRP Waiting;

    CancelOnInsert = TRUE;
    Waiting = ReadChanges(&Object, 0, STATUS_PENDING);
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    HOST_CHECK(IsListEmpty(&Volume.UsnWaiters));
    FinishRead(Waiting, STATUS_CANCELLED);
    Waiting = ReadChanges(&Object, 0, STATUS_PENDING);
    HOST_CHECK(IoCancelIrp(Waiting));
    HOST_CHECK(HostCompletedIrps == Completed + 2);
    HOST_CHECK(IsListEmpty(&Volume.UsnWaiters));
    FinishRead(Waiting, STATUS_CANCELLED);
}

static VOID CheckTrim(VOID)
{
    PNTFS_USN_JOURNAL Journal = Volume.UsnJournal;
    NTFS_USN_IDENTITY Identity = {0};
    FILE_OBJECT Reader = {0};
    LIST_ENTRY Completed;
    PIRP Waiting, Retry, FromFirst, Ready;
    USN Start, Added;
    ULONG Previous = HostCompletedIrps;

    RtlInitUnicodeString(&Identity.Name, L"x");
    Reader.FsContext2 = &File;
    InitializeListHead(&Completed);
    FromFirst = ReadFrom(&Object, 1, 0, Journal->MaximumSize + NtfsUsnRecordLength(2, Identity.Name.Length),
                         STATUS_PENDING);
    ExAcquireFastMutex(&Volume.UsnMutex);
    Added = NtfsUsnAppendLocked(&Volume, Journal, &Identity, USN_REASON_FILE_CREATE);
    Start = Journal->NextUsn;
    ExReleaseFastMutex(&Volume.UsnMutex);
    HOST_CHECK(Added == 0 && Start > 0);
    Ready = ReadFrom(&Reader, 2, 0, Journal->MaximumSize, STATUS_SUCCESS);
    if (Ready->Tail.Overlay.DriverContext[0])
        NtfsUsnCleanupVolumeOpen(&Volume, &Reader);
    HOST_CHECK(Output[2].Next == Start && ((PUSN_RECORD_V2)Output[2].Records)->Usn == 0);
    HOST_CHECK(Ready->IoStatus.Information == sizeof(USN) + Start);
    FinishRead(Ready, STATUS_SUCCESS);
    CheckReadSize(0, sizeof(USN), 65536, MAXULONG, 0, 0);
    CheckReadSize(0, sizeof(USN) + (ULONG)Start - 1, 0, MAXULONG, 0, 0);
    CheckReadSize(0, sizeof(USN) + (ULONG)Start, 65536, MAXULONG, Start, (ULONG)Start);
    CheckReadSize(0, sizeof(Output[2]), 0, USN_REASON_HARD_LINK_CHANGE, Start, 0);
    HOST_CHECK(HostCompletedIrps == Previous + 5);
    Previous = HostCompletedIrps;
    RtlFillMemory(&Output[0], sizeof(Output[0]), 0x51);
    Waiting = ReadFrom(&Object, 0, Start, Journal->MaximumSize, STATUS_PENDING);
    HOST_CHECK(HostCompletedIrps == Previous);
    ExAcquireFastMutex(&Volume.UsnMutex);
    while ((ULONGLONG)(Journal->NextUsn - Start) < Journal->MaximumSize)
    {
        Identity.FileReference++;
        Added = NtfsUsnAppendLocked(&Volume, Journal, &Identity, USN_REASON_FILE_CREATE);
        if (Added < 0)
            break;
        NtfsUsnCollectWaiters(&Volume, Journal, &Completed);
    }
    ExReleaseFastMutex(&Volume.UsnMutex);
    HOST_CHECK(Added >= 0 && Journal->FirstUsn > Start);
    HOST_CHECK(HostCompletedIrps == Previous);
    NtfsUsnCompleteWaiters(&Completed);
    HOST_CHECK(HostCompletedIrps == Previous + 2);
    HOST_CHECK(IsListEmpty(&Volume.UsnWaiters));
    HOST_CHECK(Output[0].Next == Journal->FirstUsn && Output[0].Records[0] == 0x51);
    FinishRead(Waiting, STATUS_JOURNAL_ENTRY_DELETED);
    HOST_CHECK(((PUSN_RECORD_V2)Output[1].Records)->Usn == Journal->FirstUsn);
    HOST_CHECK(Output[1].Next > Journal->FirstUsn && Output[1].Next <= Journal->NextUsn);
    FinishRead(FromFirst, STATUS_SUCCESS);
    RtlFillMemory(&Output[0], sizeof(Output[0]), 0x52);
    Retry = ReadFrom(&Object, 0, Start, 0, STATUS_JOURNAL_ENTRY_DELETED);
    HOST_CHECK(Output[0].Next == Journal->FirstUsn && Output[0].Records[0] == 0x52);
    FinishRead(Retry, STATUS_JOURNAL_ENTRY_DELETED);
}

static VOID CheckFilteredWait(VOID)
{
    PNTFS_USN_JOURNAL Journal = Volume.UsnJournal;
    NTFS_USN_IDENTITY Identity = {0};
    LIST_ENTRY Completed;
    PIRP Waiting;
    USN Start = Journal->NextUsn, Match;
    ULONG Previous = HostCompletedIrps;

    RtlInitUnicodeString(&Identity.Name, L"y");
    InitializeListHead(&Completed);
    RtlFillMemory(&Output[0], sizeof(Output[0]), 0x55);
    Waiting = ReadFiltered(&Object, 0, Start, 1, USN_REASON_FILE_DELETE, STATUS_PENDING);
    ExAcquireFastMutex(&Volume.UsnMutex);
    HOST_CHECK(NtfsUsnAppendLocked(&Volume, Journal, &Identity, USN_REASON_FILE_CREATE) >= Start);
    NtfsUsnCollectWaiters(&Volume, Journal, &Completed);
    ExReleaseFastMutex(&Volume.UsnMutex);
    NtfsUsnCompleteWaiters(&Completed);
    HOST_CHECK(HostCompletedIrps == Previous && !IsListEmpty(&Volume.UsnWaiters));
    HOST_CHECK(Output[0].Next == 0x5555555555555555LL);
    ExAcquireFastMutex(&Volume.UsnMutex);
    Match = NtfsUsnAppendLocked(&Volume, Journal, &Identity, USN_REASON_FILE_DELETE);
    NtfsUsnCollectWaiters(&Volume, Journal, &Completed);
    ExReleaseFastMutex(&Volume.UsnMutex);
    NtfsUsnCompleteWaiters(&Completed);
    HOST_CHECK(HostCompletedIrps == Previous + 1 && IsListEmpty(&Volume.UsnWaiters));
    HOST_CHECK(Output[0].Next == Journal->NextUsn);
    HOST_CHECK(((PUSN_RECORD_V2)Output[0].Records)->Usn == Match);
    HOST_CHECK(((PUSN_RECORD_V2)Output[0].Records)->Reason == USN_REASON_FILE_DELETE);
    FinishRead(Waiting, STATUS_SUCCESS);
    CheckReadSize(Match, sizeof(USN), 65536, MAXULONG, Match, 0);
    CheckReadSize(Match, sizeof(Output[2]), 65536, MAXULONG, Journal->NextUsn, (ULONG)(Journal->NextUsn - Match));
    CheckReadSize(Journal->NextUsn, sizeof(Output[2]), 0, MAXULONG, Journal->NextUsn, 0);
    Waiting = ReadFiltered(&Object, 0, Start, 1, USN_REASON_HARD_LINK_CHANGE, STATUS_PENDING);
    NtfsUsnCleanupVolumeOpen(&Volume, &Object);
    FinishRead(Waiting, STATUS_CANCELLED);
}

static VOID StartVolume(VOID)
{
    static int Disk;
    NTSTATUS Status;

    RtlZeroMemory(&Volume, sizeof(Volume));
    Volume.DiskVolume = (PNtfsVolume)&Disk;
    Device.DeviceExtension = &Volume;
    Device.Vpb = &Vpb;
    Vpb.RealDevice = &Storage;
    Vpb.Flags = VPB_MOUNTED;
    Volume.OpenHandleCount = 1;
    Object.FsContext2 = &File;
    File.IsVolumeOpen = TRUE;
    LinkName = L"report.txt";
    ExInitializeResourceLite(&Volume.MetadataResource);
    ExInitializeFastMutex(&Volume.OpenLinkMutex);
    ExInitializeFastMutex(&Volume.VolumeStateMutex);
    NtfsUsnInitializeVolume(&Volume);
    Status = CreateJournal();
    HOST_CHECK(Status == STATUS_SUCCESS);
    LateQueries = 0;
}

typedef enum
{
    DismountWhileWaiting,
    LockWhileWaiting,
    LockBeforePublish,
    UnlockWhileWaiting
} VOLUME_CHANGE;

static VOID CheckVolumeRequest(ULONG Code, VOLUME_CHANGE Change, ULONGLONG Wait)
{
    static FileContextBlock Open;
    FILE_OBJECT Reader = {0};
    CREATE_USN_JOURNAL_DATA Create = {0};
    READ_USN_JOURNAL_DATA_V0 Read = {0};
    DELETE_USN_JOURNAL_DATA Delete = {0};
    MFT_ENUM_DATA_V0 Enum = {0};
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    ULONG Completed;
    NTSTATUS Status, Expected = STATUS_VOLUME_DISMOUNTED;
    PIRP Irp;

    StartVolume();
    RtlZeroMemory(&Open, sizeof(Open));
    Reader.FsContext2 = &Open;
    Open.IsVolumeOpen = Code != FSCTL_READ_FILE_USN_DATA && Code != FSCTL_WRITE_USN_CLOSE_RECORD;
    if (!Open.IsVolumeOpen)
        Open.FileRec = (PNtfsFileRecord)&Open;
    Read.UsnJournalID = Delete.UsnJournalID = Volume.UsnJournal->JournalId;
    Delete.DeleteFlags = USN_DELETE_FLAG_DELETE;
    Read.BytesToWaitFor = Wait;
    if (Change == LockWhileWaiting || Change == LockBeforePublish)
    {
        if (Code == FSCTL_READ_USN_JOURNAL)
            Expected = STATUS_JOURNAL_NOT_ACTIVE;
        if (Code == FSCTL_CREATE_USN_JOURNAL)
            Expected = STATUS_VOLUME_NOT_UPGRADED;
    }
    Read.ReasonMask = MAXULONG;
    Enum.HighUsn = MAXLONGLONG;
    if (Code == FSCTL_DELETE_USN_JOURNAL)
        Irp = Request(Code, &Delete, sizeof(Delete));
    else if (Code == FSCTL_READ_USN_JOURNAL)
        Irp = Request(Code, &Read, sizeof(Read));
    else if (Code == FSCTL_ENUM_USN_DATA)
        Irp = Request(Code, &Enum, sizeof(Enum));
    else if (Code == FSCTL_CREATE_USN_JOURNAL)
        Irp = Request(Code, &Create, sizeof(Create));
    else
        Irp = Request(Code, NULL, 0);
    if (Code == FSCTL_QUERY_USN_JOURNAL)
        Irp->AssociatedIrp.SystemBuffer = &Output[5];
    Irp->UserBuffer = &Output[5];
    IoGetCurrentIrpStackLocation(Irp)->FileObject = &Reader;
    IoGetCurrentIrpStackLocation(Irp)->Parameters.FileSystemControl.OutputBufferLength = sizeof(Output[5]);
    Output[5].Next = 12345;
    Completed = HostCompletedIrps;
    UnlockOnChange = Change == UnlockWhileWaiting;
    NewLockOwner = Change == DismountWhileWaiting ? NULL : &Reader;
    ChangeOnMetadata = !Open.IsVolumeOpen || Code == FSCTL_ENUM_USN_DATA ||
                       (Code == FSCTL_CREATE_USN_JOURNAL && Change != LockBeforePublish);
    ChangeOnJournalLock = !ChangeOnMetadata;
    Status = NtfsUsnFileSystemControl(&Device, Irp);
    HOST_CHECK(!ChangeOnMetadata && !ChangeOnJournalLock);
    if (NewLockOwner)
    {
        HOST_CHECK(!Volume.Dismounted && Volume.VolumeLockOwner == (UnlockOnChange ? NULL : NewLockOwner));
        HOST_CHECK(Volume.UsnJournal && Volume.UsnJournal->JournalId == Delete.UsnJournalID);
        NewLockOwner = NULL;
    }
    else
    {
        HOST_CHECK(Volume.Dismounted && !Volume.UsnJournal);
    }
    HOST_CHECK_MSG(Status == Expected && Irp->IoStatus.Status == Status,
                   "FSCTL %x returned %08x instead of %08x", (unsigned)Code, (unsigned)Status, (unsigned)Expected);
    HOST_CHECK_MSG(Irp->IoStatus.Information == 0 && Output[5].Next == 12345,
                   "FSCTL %x returned data", (unsigned)Code);
    HOST_CHECK(HostCompletedIrps == Completed + 1 && IsListEmpty(&Volume.UsnWaiters));
    HOST_CHECK_MSG(!LateQueries, "FSCTL %x accessed unavailable metadata", (unsigned)Code);
    HOST_CHECK(!Volume.UsnMutex.Owner && !Volume.OpenLinkMutex.Owner && !Volume.VolumeStateMutex.Owner);
    if (Status == STATUS_PENDING)
        NtfsUsnCleanupVolumeOpen(&Volume, &Reader);
    if (Change != DismountWhileWaiting)
    {
        Volume.VolumeLockOwner = NULL;
        NtfsUsnDismountVolume(&Volume);
    }
    if (Irp->MdlAddress)
        FreeRead(Irp);
    else
        IoFreeIrp(Irp);
    ExDeleteResourceLite(&Volume.MetadataResource);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
}

static VOID CheckVolumeChange(ULONG Code, VOLUME_CHANGE Change)
{
    CheckVolumeRequest(Code, Change, 0);
    if (Code == FSCTL_READ_USN_JOURNAL)
        CheckVolumeRequest(Code, Change, 1);
}

static VOID CheckDismountBeforeChange(BOOLEAN Close)
{
    static FileContextBlock Open;
    static StreamContextBlock Stream;
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    PVOID Captured;

    StartVolume();
    Open.FileRec = (PNtfsFileRecord)&Open;
    Open.StreamCB = &Stream;
    ChangeOnMetadata = TRUE;
    if (Close)
    {
        Captured = NtfsUsnCaptureClose(&Volume, &Open);
        HOST_CHECK(!Captured);
        if (Captured)
            ExFreePoolWithTag(Captured, TAG_NTFS_USN);
    }
    else
    {
        NtfsUsnPostChange(&Volume, &Open, USN_REASON_BASIC_INFO_CHANGE, NULL);
    }
    HOST_CHECK(!ChangeOnMetadata && Volume.Dismounted);
    HOST_CHECK(!Volume.UsnJournal && !LateQueries);
    HOST_CHECK(!Volume.UsnMutex.Owner && !Volume.OpenLinkMutex.Owner);
    ExDeleteResourceLite(&Volume.MetadataResource);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
}

static USN ForceClose(PFILE_OBJECT Reader, LONG FailAfter, NTSTATUS Expected)
{
    PIRP Irp = Request(FSCTL_WRITE_USN_CLOSE_RECORD, NULL, 0);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;
    USN Result = -1;

    Stack->FileObject = Reader;
    Stack->Parameters.FileSystemControl.OutputBufferLength = sizeof(Result);
    Irp->UserBuffer = &Result;
    HostPoolFailAfter = FailAfter;
    Status = NtfsUsnFileSystemControl(&Device, Irp);
    HostPoolFailAfter = -1;
    HOST_CHECK(Status == Expected && Irp->IoStatus.Status == Status);
    HOST_CHECK(Irp->IoStatus.Information == (NT_SUCCESS(Expected) ? sizeof(Result) : 0));
    HOST_CHECK(Irp->MdlAddress != NULL);
    FreeRead(Irp);
    return Result;
}

static VOID CheckMountedJournal(VOID)
{
    static FileContextBlock Open;
    FILE_OBJECT Reader = {0};
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    USN_JOURNAL_DATA_V0 Data;
    MFT_ENUM_DATA_V0 Enum = {0};
    PUSN_RECORD_V2 Record;
    PIRP Irp;
    NTSTATUS Status;
    ULONGLONG Id;
    USN Written;

    StartVolume();
    Id = Volume.UsnJournal->JournalId;
    Status = CreateJournal();
    HOST_CHECK(Status == STATUS_SUCCESS && Volume.UsnJournal->JournalId == Id);
    Open.FileRec = (PNtfsFileRecord)&Open;
    Reader.FsContext2 = &Open;
    NtfsUsnPostChange(&Volume, &Open, USN_REASON_BASIC_INFO_CHANGE, NULL);
    Written = ForceClose(&Reader, -1, STATUS_SUCCESS);
    HOST_CHECK(Written > 0);

    Irp = Request(FSCTL_QUERY_USN_JOURNAL, NULL, 0);
    Irp->AssociatedIrp.SystemBuffer = &Data;
    IoGetCurrentIrpStackLocation(Irp)->Parameters.FileSystemControl.OutputBufferLength = sizeof(Data);
    Status = NtfsUsnFileSystemControl(&Device, Irp);
    HOST_CHECK(Status == STATUS_SUCCESS && Irp->IoStatus.Information == sizeof(Data));
    HOST_CHECK(Data.UsnJournalID == Id && Data.NextUsn == Volume.UsnJournal->NextUsn);
    HOST_CHECK(Data.FirstUsn == 0 && Data.NextUsn > Written);
    IoFreeIrp(Irp);

    Irp = Request(FSCTL_READ_FILE_USN_DATA, NULL, 0);
    IoGetCurrentIrpStackLocation(Irp)->FileObject = &Reader;
    IoGetCurrentIrpStackLocation(Irp)->Parameters.FileSystemControl.OutputBufferLength = sizeof(Output[5]);
    Irp->UserBuffer = &Output[5];
    Status = NtfsUsnFileSystemControl(&Device, Irp);
    Record = (PUSN_RECORD_V2)&Output[5];
    HOST_CHECK(Status == STATUS_SUCCESS && Irp->IoStatus.Information == Record->RecordLength);
    HOST_CHECK(Record->Usn == Written && Record->Reason == 0);
    HOST_CHECK(Record->FileReferenceNumber == 44 && Record->ParentFileReferenceNumber == 5);
    HOST_CHECK(Record->FileNameLength == sizeof(L"report.txt") - sizeof(WCHAR) &&
               RtlCompareMemory(Record->FileName, L"report.txt", Record->FileNameLength) == Record->FileNameLength);
    FinishRead(Irp, STATUS_SUCCESS);

    Enum.HighUsn = MAXLONGLONG;
    Irp = Request(FSCTL_ENUM_USN_DATA, &Enum, sizeof(Enum));
    IoGetCurrentIrpStackLocation(Irp)->Parameters.FileSystemControl.OutputBufferLength = sizeof(Output[5]);
    Irp->UserBuffer = &Output[5];
    Status = NtfsUsnFileSystemControl(&Device, Irp);
    HOST_CHECK(Status == STATUS_END_OF_FILE);
    FinishRead(Irp, STATUS_END_OF_FILE);
    NtfsUsnDismountVolume(&Volume);
    ExDeleteResourceLite(&Volume.MetadataResource);
    HOST_CHECK(!LateQueries && HostPoolAllocations - HostPoolFrees == Outstanding);
}

static VOID CheckFailedClose(BOOLEAN Changed)
{
    static FileContextBlock Open;
    FILE_OBJECT Reader = {0};
    NTFS_USN_IDENTITY Identity = {0};
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    ULONG BeforeFailure, Length, Completed;
    PNTFS_USN_JOURNAL Journal;
    PUSN_RECORD_V2 Record;
    PIRP Waiting;
    USN Before, Written;

    StartVolume();
    Journal = Volume.UsnJournal;
    Open.FileRec = (PNtfsFileRecord)&Open;
    Reader.FsContext2 = &Open;
    RtlInitUnicodeString(&Identity.Name, L"report.txt");
    Length = NtfsUsnRecordLength(2, Identity.Name.Length);
    if (Changed)
    {
        Identity.FileReference = 99;
        ExAcquireFastMutex(&Volume.UsnMutex);
        while (Journal->NextUsn + 2LL * Length <= USN_PAGE_SIZE)
        {
            if (NtfsUsnAppendLocked(&Volume, Journal, &Identity, USN_REASON_FILE_CREATE) < 0)
                break;
        }
        ExReleaseFastMutex(&Volume.UsnMutex);
        NtfsUsnPostChange(&Volume, &Open, USN_REASON_DATA_EXTEND, NULL);
        HOST_CHECK(Journal->NextUsn <= USN_PAGE_SIZE && Journal->NextUsn + Length > USN_PAGE_SIZE);
    }
    Before = Journal->NextUsn;
    Waiting = ReadFrom(&Object, 0, Before, 1, STATUS_PENDING);
    Completed = HostCompletedIrps;
    BeforeFailure = HostPoolAllocations - HostPoolFrees;
    Written = ForceClose(&Reader, Changed ? 1 : 2, STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Written == -1 && Journal->NextUsn == Before);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == BeforeFailure);
    HOST_CHECK(HostCompletedIrps == Completed + 1 && !IsListEmpty(&Volume.UsnWaiters));
    Written = ForceClose(&Reader, -1, STATUS_SUCCESS);
    HOST_CHECK(Written == (Changed ? USN_PAGE_SIZE : 0));
    HOST_CHECK(Journal->NextUsn == Written + Length && Output[0].Next == Journal->NextUsn);
    HOST_CHECK(HostCompletedIrps == Completed + 3 && IsListEmpty(&Volume.UsnWaiters));
    Record = (PUSN_RECORD_V2)Output[0].Records;
    HOST_CHECK(Record->Usn == Written && Record->FileReferenceNumber == 44);
    HOST_CHECK(Record->Reason == (USN_REASON_CLOSE | (Changed ? USN_REASON_DATA_EXTEND : 0)));
    FinishRead(Waiting, STATUS_SUCCESS);
    Written = ForceClose(&Reader, -1, STATUS_SUCCESS);
    Waiting = ReadFrom(&Object, 0, Written, 0, STATUS_SUCCESS);
    HOST_CHECK(Record->Usn == Written && Record->Reason == USN_REASON_CLOSE);
    FinishRead(Waiting, STATUS_SUCCESS);
    NtfsUsnDismountVolume(&Volume);
    ExDeleteResourceLite(&Volume.MetadataResource);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
}

static VOID CheckRecreatedJournalClose(VOID)
{
    static StreamContextBlock Stream;
    static FileContextBlock Open;
    DELETE_USN_JOURNAL_DATA Delete = {0};
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    PVOID Old, Current;
    PUSN_RECORD_V2 Record;
    PIRP Irp;
    NTSTATUS Status;
    USN Before;

    StartVolume();
    Open.FileRec = (PNtfsFileRecord)&Open;
    Open.StreamCB = &Stream;
    Stream.FileReference = 44;
    ExInitializeFastMutex(NtfsStreamBucketLock(&Volume, Stream.FileReference));
    InitializeListHead(NtfsStreamHashBucket(&Volume, Stream.FileReference));
    InsertTailList(NtfsStreamHashBucket(&Volume, Stream.FileReference), &Stream.HashEntry);
    NtfsUsnPostChange(&Volume, &Open, USN_REASON_DATA_OVERWRITE, NULL);
    Old = NtfsUsnCaptureClose(&Volume, &Open);
    HOST_CHECK(Old != NULL);
    Delete.UsnJournalID = Volume.UsnJournal->JournalId;
    Delete.DeleteFlags = USN_DELETE_FLAG_DELETE;
    Irp = Request(FSCTL_DELETE_USN_JOURNAL, &Delete, sizeof(Delete));
    Status = NtfsUsnFileSystemControl(&Device, Irp);
    HOST_CHECK(Status == STATUS_SUCCESS && !Volume.UsnJournal);
    IoFreeIrp(Irp);
    Status = CreateJournal();
    HOST_CHECK(Status == STATUS_SUCCESS && Volume.UsnJournal->JournalId != Delete.UsnJournalID);
    LinkName = L"updated.txt";
    NtfsUsnPostChange(&Volume, &Open, USN_REASON_DATA_EXTEND, NULL);
    Current = NtfsUsnCaptureClose(&Volume, &Open);
    HOST_CHECK(Current != NULL);
    Before = Volume.UsnJournal->NextUsn;
    NtfsUsnFinishClose(&Volume, &Open, Old);
    HOST_CHECK(Volume.UsnJournal->NextUsn == Before);
    NtfsUsnFinishClose(&Volume, &Open, Current);
    HOST_CHECK(Volume.UsnJournal->NextUsn > Before);
    Irp = ReadFrom(&Object, 0, Before, 0, STATUS_SUCCESS);
    Record = (PUSN_RECORD_V2)Output[0].Records;
    HOST_CHECK(Record->Usn == Before && Record->FileReferenceNumber == Stream.FileReference);
    HOST_CHECK(Record->Reason == (USN_REASON_CLOSE | USN_REASON_DATA_EXTEND));
    HOST_CHECK(Record->FileNameLength == sizeof(L"updated.txt") - sizeof(WCHAR) &&
               RtlCompareMemory(Record->FileName, L"updated.txt", Record->FileNameLength) == Record->FileNameLength);
    HOST_CHECK(Output[0].Next == Before + Record->RecordLength);
    FinishRead(Irp, STATUS_SUCCESS);
    RemoveEntryList(&Stream.HashEntry);
    NtfsUsnDismountVolume(&Volume);
    ExDeleteResourceLite(&Volume.MetadataResource);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
}

static USN AppendChange(ULONG Reason)
{
    NTFS_USN_IDENTITY Identity = {0};
    LIST_ENTRY Completed;
    USN Start;

    RtlInitUnicodeString(&Identity.Name, L"journal.tmp");
    InitializeListHead(&Completed);
    ExAcquireFastMutex(&Volume.UsnMutex);
    Start = NtfsUsnAppendLocked(&Volume, Volume.UsnJournal, &Identity, Reason);
    NtfsUsnCollectWaiters(&Volume, Volume.UsnJournal, &Completed);
    ExReleaseFastMutex(&Volume.UsnMutex);
    NtfsUsnCompleteWaiters(&Completed);
    return Start;
}

static PIRP TimedRead(PFILE_OBJECT Reader, ULONG Index, ULONGLONG Bytes, ULONGLONG Seconds, NTSTATUS Expected)
{
    return ReadSized(Reader, Index, Volume.UsnJournal->NextUsn, Bytes, Seconds,
                     USN_REASON_FILE_CREATE, sizeof(Output[Index]), Expected);
}

static VOID CheckReadGrowth(VOID)
{
    static const ULONGLONG Timeouts[] = {1, 3, 10000000, 30000000, MAXULONGLONG};
    const ULONGLONG Threshold = 1024ULL * 1024;
    FILE_OBJECT Reader = {0};
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    LONG References = HostObjectReferences;
    PIRP Sync, Async;
    ULONG Completed, Index;
    USN Match;

    StartVolume();
    Reader.FsContext2 = &File;
    Reader.Flags = FO_SYNCHRONOUS_IO;
    Sync = TimedRead(&Reader, 0, 0, 1, STATUS_SUCCESS);
    HOST_CHECK(Sync->IoStatus.Information == sizeof(USN));
    FreeRead(Sync);

    Sync = TimedRead(&Reader, 0, Threshold, 0, STATUS_PENDING);
    Completed = HostCompletedIrps;
    HOST_CHECK(AppendChange(USN_REASON_FILE_CREATE) == 0);
    HOST_CHECK(HostCompletedIrps == Completed && IoCancelIrp(Sync));
    FinishRead(Sync, STATUS_CANCELLED);

    for (Index = 0; Index < RTL_NUMBER_OF(Timeouts); Index++)
    {
        Completed = HostCompletedIrps;
        Async = TimedRead(&Object, 1, Threshold, Timeouts[Index], STATUS_PENDING);
        Sync = TimedRead(&Reader, 0, Threshold, Timeouts[Index], STATUS_PENDING);
        AppendChange(USN_REASON_FILE_DELETE);
        HOST_CHECK(HostCompletedIrps == Completed);
        Match = AppendChange(USN_REASON_FILE_CREATE);
        HOST_CHECK_MSG(HostCompletedIrps == Completed + 1 && !Sync->Tail.Overlay.DriverContext[0],
                       "matching change did not wake synchronous read");
        if (Sync->Tail.Overlay.DriverContext[0])
        {
            HOST_CHECK(IoCancelIrp(Sync));
            FinishRead(Sync, STATUS_CANCELLED);
        }
        else
        {
            HOST_CHECK(Output[0].Next == Volume.UsnJournal->NextUsn);
            HOST_CHECK(((PUSN_RECORD_V2)Output[0].Records)->Usn == Match);
            HOST_CHECK(((PUSN_RECORD_V2)Output[0].Records)->Reason == USN_REASON_FILE_CREATE);
            FinishRead(Sync, STATUS_SUCCESS);
        }
        HOST_CHECK(IoCancelIrp(Async));
        FinishRead(Async, STATUS_CANCELLED);
        HOST_CHECK(IsListEmpty(&Volume.UsnWaiters));
    }

    CancelOnInsert = TRUE;
    Sync = TimedRead(&Reader, 0, 1, 3, STATUS_PENDING);
    HOST_CHECK(IsListEmpty(&Volume.UsnWaiters));
    FinishRead(Sync, STATUS_CANCELLED);

    Sync = TimedRead(&Reader, 0, 1, 3, STATUS_PENDING);
    WriteBooleanRelease(&File.CleanupComplete, TRUE);
    AppendChange(USN_REASON_FILE_CREATE);
    FinishRead(Sync, STATUS_CANCELLED);
    WriteBooleanRelease(&File.CleanupComplete, FALSE);

    Sync = TimedRead(&Reader, 0, 1, 3, STATUS_PENDING);
    WriteBooleanRelease(&Volume.Dismounted, TRUE);
    AppendChange(USN_REASON_FILE_CREATE);
    FinishRead(Sync, STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(IsListEmpty(&Volume.UsnWaiters));
    NtfsUsnDismountVolume(&Volume);
    ExDeleteResourceLite(&Volume.MetadataResource);
    HOST_CHECK(HostObjectReferences == References && HostPoolAllocations - HostPoolFrees == Outstanding);
}

static VOID CheckWaitAcrossLock(BOOLEAN Timed)
{
    FILE_OBJECT Reader = {0};
    FileContextBlock Open = {0};
    IO_STACK_LOCATION Stack = {0};
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    LONG References = HostObjectReferences;
    ULONG Completed;
    ULONGLONG Id;
    PIRP Irp;

    StartVolume();
    Reader.FsContext2 = &Open;
    Open.IsVolumeOpen = TRUE;
    Stack.FileObject = &Reader;
    if (Timed)
        Reader.Flags = FO_SYNCHRONOUS_IO;
    Id = Volume.UsnJournal->JournalId;
    Completed = HostCompletedIrps;
    Irp = TimedRead(&Reader, 1, 1, 1, STATUS_PENDING);
    HOST_CHECK(!IsListEmpty(&Volume.UsnWaiters));
    LockFlushStatus = STATUS_IO_DEVICE_ERROR;
    HOST_CHECK(NtfsLockOrUnlockVolume(&Device, &Stack, TRUE) == STATUS_IO_DEVICE_ERROR);
    HOST_CHECK(!Volume.VolumeLockOwner && !IsListEmpty(&Volume.UsnWaiters));
    HOST_CHECK(HostCompletedIrps == Completed);
    LockFlushStatus = STATUS_SUCCESS;
    HOST_CHECK(NtfsLockOrUnlockVolume(&Device, &Stack, TRUE) == STATUS_SUCCESS);
    HOST_CHECK(Volume.VolumeLockOwner == &Reader && !Volume.UsnMutex.Owner && !Volume.VolumeStateMutex.Owner);
    HOST_CHECK_MSG(HostCompletedIrps == Completed + 1 && IsListEmpty(&Volume.UsnWaiters),
                   "lock left the journal read pending");
    HOST_CHECK(NtfsLockOrUnlockVolume(&Device, &Stack, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Volume.UsnJournal && Volume.UsnJournal->JournalId == Id);
    HOST_CHECK(AppendChange(USN_REASON_FILE_CREATE) == 0);
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    if (!IsListEmpty(&Volume.UsnWaiters))
        NtfsUsnCleanupVolumeOpen(&Volume, &Reader);
    FinishRead(Irp, STATUS_VOLUME_DISMOUNTED);
    NtfsUsnDismountVolume(&Volume);
    ExDeleteResourceLite(&Volume.MetadataResource);
    HOST_CHECK(HostObjectReferences == References && HostPoolAllocations - HostPoolFrees == Outstanding);
}

int main(void)
{
    DELETE_USN_JOURNAL_DATA Delete = {0};
    PIRP First, Second, Last, Irp, Closing, Late;
    NTSTATUS Status;
    PIO_STACK_LOCATION Stack;
    ULONG Completed;

    CheckReadGrowth();
    CheckWaitAcrossLock(FALSE);
    CheckWaitAcrossLock(TRUE);
    CheckVolumeChange(FSCTL_DELETE_USN_JOURNAL, LockWhileWaiting);
    CheckVolumeChange(FSCTL_QUERY_USN_JOURNAL, LockWhileWaiting);
    CheckVolumeChange(FSCTL_CREATE_USN_JOURNAL, LockWhileWaiting);
    CheckVolumeChange(FSCTL_CREATE_USN_JOURNAL, LockBeforePublish);
    CheckVolumeChange(FSCTL_READ_USN_JOURNAL, LockWhileWaiting);
    CheckVolumeChange(FSCTL_DELETE_USN_JOURNAL, UnlockWhileWaiting);
    CheckVolumeChange(FSCTL_QUERY_USN_JOURNAL, UnlockWhileWaiting);
    CheckVolumeChange(FSCTL_CREATE_USN_JOURNAL, UnlockWhileWaiting);
    CheckVolumeChange(FSCTL_READ_USN_JOURNAL, UnlockWhileWaiting);
    CheckVolumeChange(FSCTL_ENUM_USN_DATA, UnlockWhileWaiting);
    CheckVolumeChange(FSCTL_ENUM_USN_DATA, LockWhileWaiting);
    CheckVolumeChange(FSCTL_QUERY_USN_JOURNAL, DismountWhileWaiting);
    CheckVolumeChange(FSCTL_CREATE_USN_JOURNAL, DismountWhileWaiting);
    CheckVolumeChange(FSCTL_READ_USN_JOURNAL, DismountWhileWaiting);
    CheckVolumeChange(FSCTL_DELETE_USN_JOURNAL, DismountWhileWaiting);
    CheckVolumeChange(FSCTL_ENUM_USN_DATA, DismountWhileWaiting);
    CheckVolumeChange(FSCTL_READ_FILE_USN_DATA, DismountWhileWaiting);
    CheckVolumeChange(FSCTL_WRITE_USN_CLOSE_RECORD, DismountWhileWaiting);
    CheckDismountBeforeChange(FALSE);
    CheckDismountBeforeChange(TRUE);
    CheckMountedJournal();
    CheckFailedClose(FALSE);
    CheckFailedClose(TRUE);
    CheckRecreatedJournalClose();
    StartVolume();
    Delete.UsnJournalID = Volume.UsnJournal->JournalId;
    Delete.DeleteFlags = USN_DELETE_FLAG_DELETE;
    First = ReadChanges(&Object, 0, STATUS_PENDING);
    Second = ReadChanges(&Object, 1, STATUS_PENDING);
    Stack = IoGetCurrentIrpStackLocation(First);
    Stack->Control |= SL_INVOKE_ON_ERROR;
    Stack->CompletionRoutine = Recreate;
    Completed = HostCompletedIrps;
    Irp = Request(FSCTL_DELETE_USN_JOURNAL, &Delete, sizeof(Delete));
    Status = NtfsUsnFileSystemControl(&Device, Irp);
    HOST_CHECK(Status == STATUS_SUCCESS);
    IoFreeIrp(Irp);
    HOST_CHECK(Volume.UsnJournal->JournalId != Delete.UsnJournalID);
    HOST_CHECK(HostCompletedIrps == Completed + 4);
    HOST_CHECK(!IsListEmpty(&Volume.UsnWaiters));
    FinishRead(First, STATUS_JOURNAL_DELETE_IN_PROGRESS);
    FinishRead(Second, STATUS_JOURNAL_DELETE_IN_PROGRESS);
    ClosingObject.FsContext2 = &ClosingFile;
    ClosingFile.IsVolumeOpen = TRUE;
    Closing = ReadChanges(&ClosingObject, 4, STATUS_PENDING);
    Completed = HostCompletedIrps;
    CleanupOnProbe = TRUE;
    Late = ReadChanges(&ClosingObject, 5, STATUS_CANCELLED);
    HOST_CHECK(!CleanupOnProbe);
    HOST_CHECK(HostCompletedIrps == Completed + 2);
    HOST_CHECK(!Late->Tail.Overlay.DriverContext[0]);
    HOST_CHECK(!IsListEmpty(&Volume.UsnWaiters));
    if (Late->Tail.Overlay.DriverContext[0])
        NtfsUsnCleanupVolumeOpen(&Volume, &ClosingObject);
    FinishRead(Closing, STATUS_CANCELLED);
    FinishRead(Late, STATUS_CANCELLED);
    NtfsUsnCleanupVolumeOpen(&Volume, &Object);
    FinishRead(NewRead, STATUS_CANCELLED);
    HOST_CHECK(IsListEmpty(&Volume.UsnWaiters));

    CheckCancellation();
    CheckTrim();
    CheckFilteredWait();
    Last = ReadFrom(&Object, 3, Volume.UsnJournal->NextUsn, 1, STATUS_PENDING);
    DismountOnRelease = TRUE;
    Status = CreateJournal();
    HOST_CHECK(Status == STATUS_VOLUME_DISMOUNTED);
    FinishRead(Last, STATUS_VOLUME_DISMOUNTED);
    HOST_CHECK(IsListEmpty(&Volume.UsnWaiters));
    HOST_CHECK(Volume.Dismounted);
    HOST_CHECK(!Volume.UsnJournal);
    HOST_CHECK(!Volume.UsnMutex.Owner);
    return HOST_CHECK_DONE();
}
