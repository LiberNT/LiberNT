/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the filesystem controls
 * COPYRIGHT:   Copyright 2024 Carl J. Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/fsctrl.h"

static
NTSTATUS
NtfsLockVolume(_Inout_ PNTFS_CONTROL Control)
{
    if (!Control->FileCB->IsVolumeOpen)
        return STATUS_ACCESS_DENIED;
    return NtfsLockOrUnlockVolume(Control->VolumeDevice, IoGetCurrentIrpStackLocation(Control->Irp), TRUE);
}

static
NTSTATUS
NtfsUnlockVolume(_Inout_ PNTFS_CONTROL Control)
{
    if (!Control->FileCB->IsVolumeOpen)
        return STATUS_ACCESS_DENIED;
    return NtfsLockOrUnlockVolume(Control->VolumeDevice, IoGetCurrentIrpStackLocation(Control->Irp), FALSE);
}

static
NTSTATUS
NtfsDismount(_Inout_ PNTFS_CONTROL Control)
{
    if (!Control->FileCB->IsVolumeOpen)
        return STATUS_ACCESS_DENIED;
    return NtfsDismountVolume(Control->VolumeDevice, Control->FileObject);
}

static
NTSTATUS
NtfsQueryMounted(_Inout_ PNTFS_CONTROL Control)
{
    return NtfsIsVolumeMounted(Control->VolumeDevice, IoGetCurrentIrpStackLocation(Control->Irp));
}

static const struct
{
    ULONG Code;
    NTFS_CONTROL_ROUTINE *Routine;
} NtfsControls[] =
{
    { FSCTL_LOCK_VOLUME, NtfsLockVolume },
    { FSCTL_UNLOCK_VOLUME, NtfsUnlockVolume },
    { FSCTL_DISMOUNT_VOLUME, NtfsDismount },
    { FSCTL_IS_VOLUME_MOUNTED, NtfsQueryMounted },
    { FSCTL_MARK_VOLUME_DIRTY, NtfsMarkVolumeDirty },
    { FSCTL_IS_VOLUME_DIRTY, NtfsIsVolumeDirty },
    { FSCTL_GET_NTFS_VOLUME_DATA, NtfsGetVolumeData },
    { FSCTL_GET_NTFS_FILE_RECORD, NtfsGetFileRecord },
    { FSCTL_GET_VOLUME_BITMAP, NtfsGetVolumeBitmap },
    { FSCTL_EXTEND_VOLUME, NtfsExtendVolume },
    { FSCTL_SHRINK_VOLUME, NtfsShrinkVolume },
    { FSCTL_GET_REPARSE_POINT, NtfsGetReparsePoint },
    { FSCTL_SET_REPARSE_POINT, NtfsSetReparsePoint },
    { FSCTL_DELETE_REPARSE_POINT, NtfsDeleteReparsePoint },
    { FSCTL_GET_EXTERNAL_BACKING, NtfsGetExternalBacking },
    { FSCTL_DELETE_EXTERNAL_BACKING, NtfsDeleteExternalBacking },
    { FSCTL_GET_OBJECT_ID, NtfsGetObjectId },
    { FSCTL_CREATE_OR_GET_OBJECT_ID, NtfsCreateOrGetObjectId },
    { FSCTL_SET_OBJECT_ID, NtfsSetObjectId },
    { FSCTL_SET_OBJECT_ID_EXTENDED, NtfsSetObjectIdExtended },
    { FSCTL_DELETE_OBJECT_ID, NtfsDeleteObjectId },
    { FSCTL_GET_COMPRESSION, NtfsGetCompression },
    { FSCTL_SET_COMPRESSION, NtfsSetCompression },
    { FSCTL_SET_SPARSE, NtfsSetSparse },
    { FSCTL_SET_ZERO_DATA, NtfsSetZeroData },
    { FSCTL_QUERY_ALLOCATED_RANGES, NtfsQueryAllocatedRanges },
    { FSCTL_GET_RETRIEVAL_POINTERS, NtfsGetRetrievalPointers },
    { FSCTL_MOVE_FILE, NtfsMoveFile },
};

NTSTATUS
NtfsBeginControl(_In_ PNTFS_CONTROL Control,
                 _In_ NTFS_CONTROL_LOCK Lock)
{
    PERESOURCE Main = NtfsGetMainResource(Control->FileCB);
    NTSTATUS Status = STATUS_VOLUME_DISMOUNTED;

    KeEnterCriticalRegion();
    if (Lock == NtfsControlQueries)
        ExAcquireResourceSharedLite(Main, TRUE);
    else
        ExAcquireResourceExclusiveLite(Main, TRUE);
    if (Lock == NtfsControlChangesData)
        ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(Control->FileCB), TRUE);
    NtfsAcquireMetadata(Control->VolCB);
    if (!NtfsVolumeDismountStarted(Control->VolCB))
        Status = NtfsRefreshDirectoryRecord(Control->VolCB, Control->FileCB);
    if (!NT_SUCCESS(Status))
        NtfsEndControl(Control, Lock);
    return Status;
}

VOID
NtfsEndControl(_In_ PNTFS_CONTROL Control,
               _In_ NTFS_CONTROL_LOCK Lock)
{
    NtfsReleaseMetadata(Control->VolCB);
    if (Lock == NtfsControlChangesData)
        ExReleaseResourceLite(NtfsGetPagingIoResource(Control->FileCB));
    ExReleaseResourceLite(NtfsGetMainResource(Control->FileCB));
    KeLeaveCriticalRegion();
}

/* The record is changed next to the cache, so what the cache holds has to reach it first */
NTSTATUS
NtfsCommitCachedData(_In_ PNTFS_CONTROL Control,
                     _In_ BOOLEAN Purge)
{
    PSECTION_OBJECT_POINTERS Section = Control->FileObject->SectionObjectPointer;
    IO_STATUS_BLOCK Flush;

    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(Control->FileCB)));
    if (CcIsFileCached(Control->FileObject))
    {
        CcFlushCache(Section, NULL, 0, &Flush);
        if (!NT_SUCCESS(Flush.Status))
            return Flush.Status;
        if (Purge && !CcPurgeCacheSection(Section, NULL, 0, FALSE))
            return STATUS_USER_MAPPED_FILE;
    }
    return NtfsPersistPendingSize(Control->VolCB, Control->FileCB, FALSE);
}

static
VOID
NtfsReleaseDataChange(_In_ PNTFS_CONTROL Control)
{
    ExReleaseResourceLite(NtfsGetMainResource(Control->FileCB));
    KeLeaveCriticalRegion();
    ExReleaseRundownProtection(&Control->VolCB->FileWrites);
}

/* A dismount waits for the data changes that began before it */
NTSTATUS
NtfsBeginDataChange(_In_ PNTFS_CONTROL Control,
                    _In_ NTFS_CONTROL_CACHE Cache)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (!ExAcquireRundownProtection(&Control->VolCB->FileWrites))
        return STATUS_VOLUME_DISMOUNTED;
    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(NtfsGetMainResource(Control->FileCB), TRUE);
    if (NtfsVolumeDismountStarted(Control->VolCB))
        Status = STATUS_VOLUME_DISMOUNTED;
    else if (Cache != NtfsKeepCache && !NtfsControlHasDirectory(Control))
        Status = NtfsCommitCachedData(Control, Cache == NtfsPurgeCache);
    if (NT_SUCCESS(Status))
        Status = NtfsBeginControl(Control, NtfsControlChangesData);
    if (!NT_SUCCESS(Status))
        NtfsReleaseDataChange(Control);
    return Status;
}

VOID
NtfsEndDataChange(_In_ PNTFS_CONTROL Control,
                  _In_ BOOLEAN Changed)
{
    if (Changed)
        InterlockedIncrement(&Control->VolCB->DirGeneration);
    NtfsEndControl(Control, NtfsControlChangesData);
    if (Changed)
    {
        if (!NtfsControlHasDirectory(Control))
            NtfsRefreshFileSizes(Control->VolCB, Control->FileCB, Control->FileObject);
        InterlockedOr((volatile LONG *)&Control->FileObject->Flags, FO_FILE_MODIFIED);
    }
    NtfsReleaseDataChange(Control);
}

/* For METHOD_NEITHER: checks both buffers of the caller and copies the input */
NTSTATUS
NtfsCaptureControlInput(_In_ PNTFS_CONTROL Control,
                        _Out_writes_bytes_(Length) PVOID Input,
                        _In_ ULONG Length,
                        _In_ ULONG Alignment)
{
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(Control->InputLength >= Length);
    if (!Control->Input || (Control->OutputLength && !Control->Output))
        return STATUS_INVALID_USER_BUFFER;

    _SEH2_TRY
    {
        if (Control->Irp->RequestorMode != KernelMode)
        {
            ProbeForRead(Control->Input, Length, Alignment);
            if (Control->OutputLength && !Control->Irp->MdlAddress)
                ProbeForWrite(Control->Output, Control->OutputLength, Alignment);
        }
        RtlCopyMemory(Input, Control->Input, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = STATUS_INVALID_USER_BUFFER;
    }
    _SEH2_END;
    return Status;
}

NTSTATUS
NtfsReturnControlOutput(_Inout_ PNTFS_CONTROL Control,
                        _In_reads_bytes_(HeaderLength) const VOID *Header,
                        _In_ ULONG HeaderLength,
                        _In_reads_bytes_(DataLength) const VOID *Data,
                        _In_ ULONG DataLength)
{
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(HeaderLength + DataLength <= Control->OutputLength);
    _SEH2_TRY
    {
        RtlCopyMemory(Control->Output, Header, HeaderLength);
        RtlCopyMemory((PUCHAR)Control->Output + HeaderLength, Data, DataLength);
        Control->Information = HeaderLength + DataLength;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = STATUS_INVALID_USER_BUFFER;
    }
    _SEH2_END;
    return Status;
}

/* FsRtl completes the request, unless it is refused here */
static
NTSTATUS
NtfsOplockRequest(_Inout_ PIRP Irp,
                  _In_ PIO_STACK_LOCATION IrpSp)
{
    ULONG Code = IrpSp->Parameters.FileSystemControl.FsControlCode;
    PREQUEST_OPLOCK_INPUT_BUFFER Input = Irp->AssociatedIrp.SystemBuffer;
    PFileContextBlock FileCB = NtfsGetFileContext(IrpSp->FileObject);
    PStreamContextBlock StreamCB = FileCB ? FileCB->StreamCB : NULL;
    BOOLEAN Grants = Code == FSCTL_REQUEST_OPLOCK_LEVEL_1 || Code == FSCTL_REQUEST_OPLOCK_LEVEL_2 ||
                     Code == FSCTL_REQUEST_BATCH_OPLOCK || Code == FSCTL_REQUEST_FILTER_OPLOCK;
    ULONG OpenCount = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    /* TODO: grant read and read-handle oplocks on directories */
    if (!StreamCB || !FileCB->FileRec || FileCB->IsVolumeOpen || FileCB->RequestedType != TypeData ||
        IrpSp->FileObject->FsContext != StreamCB ||
        (NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY))
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    else if (Code == FSCTL_REQUEST_OPLOCK)
    {
        if (IrpSp->Parameters.FileSystemControl.InputBufferLength < sizeof(*Input) ||
            IrpSp->Parameters.FileSystemControl.OutputBufferLength < sizeof(REQUEST_OPLOCK_OUTPUT_BUFFER))
        {
            Status = STATUS_BUFFER_TOO_SMALL;
        }
        else
        {
            Grants = !!(Input->Flags & REQUEST_OPLOCK_INPUT_FLAG_REQUEST);
        }
    }

    if (NT_SUCCESS(Status))
    {
        KeEnterCriticalRegion();
        if (Grants)
        {
            ExAcquireResourceExclusiveLite(&StreamCB->MainResource, TRUE);
            if (StreamCB->DeletePending || FileCB->DeletePending)
                Status = STATUS_DELETE_PENDING;
            else if (FsRtlOplockIsSharedRequest(Irp))
                OpenCount = !FsRtlCheckLockForOplockRequest(&StreamCB->FileLock,
                                                            &StreamCB->CommonFCBHeader.AllocationSize);
            else
                OpenCount = (ULONG)ReadAcquire(&StreamCB->UncleanCount);
        }
        else
        {
            ExAcquireResourceSharedLite(&StreamCB->MainResource, TRUE);
        }
        if (NT_SUCCESS(Status))
        {
            Status = FsRtlOplockFsctrl(&StreamCB->Oplock, Irp, OpenCount);
            Irp = NULL;
        }
        ExReleaseResourceLite(&StreamCB->MainResource);
        KeLeaveCriticalRegion();
    }

    if (Irp)
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }
    return Status;
}

static
NTSTATUS
NtfsRunControl(_In_ PDEVICE_OBJECT VolumeDevice,
               _Inout_ PIRP Irp,
               _In_ PIO_STACK_LOCATION IrpSp)
{
    ULONG Code = IrpSp->Parameters.FileSystemControl.FsControlCode;
    NTFS_CONTROL Control;
    ULONG Index;
    NTSTATUS Status;

    for (Index = 0; Index < RTL_NUMBER_OF(NtfsControls) && NtfsControls[Index].Code != Code; Index++)
        ;
    if (Index == RTL_NUMBER_OF(NtfsControls))
        return STATUS_INVALID_DEVICE_REQUEST;

    RtlZeroMemory(&Control, sizeof(Control));
    Control.VolumeDevice = VolumeDevice;
    Control.VolCB = VolumeDevice->DeviceExtension;
    Control.FileObject = IrpSp->FileObject;
    Control.FileCB = NtfsGetFileContext(IrpSp->FileObject);
    Control.Irp = Irp;
    Control.InputLength = IrpSp->Parameters.FileSystemControl.InputBufferLength;
    Control.OutputLength = IrpSp->Parameters.FileSystemControl.OutputBufferLength;
    if (METHOD_FROM_CTL_CODE(Code) == METHOD_NEITHER)
    {
        Control.Input = IrpSp->Parameters.FileSystemControl.Type3InputBuffer;
        Control.Output = Irp->MdlAddress ? MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority)
                                         : Irp->UserBuffer;
    }
    else
    {
        Control.Input = Control.Output = Irp->AssociatedIrp.SystemBuffer;
    }
    if (!Control.FileCB || !Control.VolCB || !Control.VolCB->DiskVolume)
        return STATUS_INVALID_PARAMETER;

    Status = NtfsControls[Index].Routine(&Control);
    if (NT_SUCCESS(Status) && Control.JournalReason)
        NtfsUsnPostChange(Control.VolCB, Control.FileCB, Control.JournalReason, NULL);
    if (!NT_ERROR(Status))
        Irp->IoStatus.Information = Control.Information;
    return Status;
}

static
BOOLEAN
NtfsIsVolumeControlAllowed(
    _In_ PIO_STACK_LOCATION IrpSp)
{
    PFileContextBlock FileCB = IrpSp->FileObject ? NtfsGetFileContext(IrpSp->FileObject) : NULL;

    if (!FileCB || !FileCB->IsVolumeOpen || FileCB->ManageVolumeAccess)
        return TRUE;

    switch (IrpSp->Parameters.FileSystemControl.FsControlCode)
    {
        case FSCTL_LOCK_VOLUME:
        case FSCTL_DISMOUNT_VOLUME:
        case FSCTL_GET_VOLUME_BITMAP:
        case FSCTL_GET_NTFS_FILE_RECORD:
        case FSCTL_EXTEND_VOLUME:
        case FSCTL_SHRINK_VOLUME:
        case FSCTL_MARK_VOLUME_DIRTY:
        case FSCTL_MOVE_FILE:
        case FSCTL_CREATE_USN_JOURNAL:
        case FSCTL_DELETE_USN_JOURNAL:
        case FSCTL_READ_USN_JOURNAL:
        case FSCTL_ENUM_USN_DATA:
            return FALSE;
        default:
            return TRUE;
    }
}

_Function_class_(IRP_MJ_FILE_SYSTEM_CONTROL)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdFileSystemControl(
    _In_ PDEVICE_OBJECT VolumeDevice,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    BOOLEAN TopLevel = IoGetTopLevelIrp() == NULL;
    BOOLEAN Completed = FALSE;
    NTSTATUS Status = STATUS_INVALID_DEVICE_REQUEST;

    PAGED_CODE();
    KeEnterCriticalRegion();
    if (TopLevel)
        IoSetTopLevelIrp(Irp);
    Irp->IoStatus.Information = 0;

    if (IrpSp->MinorFunction == IRP_MN_MOUNT_VOLUME)
    {
        PDEVICE_OBJECT StorageDevice = IrpSp->Parameters.MountVolume.DeviceObject;

        Status = NtfsMountVolume(StorageDevice, IrpSp->Parameters.MountVolume.Vpb, IrpSp->DeviceObject);
        if (NT_SUCCESS(Status))
            ObDereferenceObject(StorageDevice);
    }
    else if (IrpSp->MinorFunction == IRP_MN_USER_FS_REQUEST)
    {
        ULONG Code = IrpSp->Parameters.FileSystemControl.FsControlCode;

        if (!NtfsIsVolumeControlAllowed(IrpSp))
            Status = STATUS_ACCESS_DENIED;
        else switch (Code)
        {
            case FSCTL_REQUEST_OPLOCK:
            case FSCTL_REQUEST_OPLOCK_LEVEL_1:
            case FSCTL_REQUEST_OPLOCK_LEVEL_2:
            case FSCTL_REQUEST_BATCH_OPLOCK:
            case FSCTL_REQUEST_FILTER_OPLOCK:
            case FSCTL_OPLOCK_BREAK_ACKNOWLEDGE:
            case FSCTL_OPLOCK_BREAK_ACK_NO_2:
            case FSCTL_OPLOCK_BREAK_NOTIFY:
            case FSCTL_OPBATCH_ACK_CLOSE_PENDING:
                Status = NtfsOplockRequest(Irp, IrpSp);
                Completed = TRUE;
                break;

            case FSCTL_CREATE_USN_JOURNAL:
            case FSCTL_DELETE_USN_JOURNAL:
            case FSCTL_QUERY_USN_JOURNAL:
            case FSCTL_READ_USN_JOURNAL:
            case FSCTL_ENUM_USN_DATA:
            case FSCTL_READ_FILE_USN_DATA:
            case FSCTL_WRITE_USN_CLOSE_RECORD:
                Status = NtfsUsnFileSystemControl(VolumeDevice, Irp);
                Completed = TRUE;
                break;

            default:
                Status = NtfsRunControl(VolumeDevice, Irp, IrpSp);
                break;
        }
    }

    if (!Completed)
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }
    if (TopLevel)
        IoSetTopLevelIrp(NULL);
    KeLeaveCriticalRegion();
    return Status;
}
