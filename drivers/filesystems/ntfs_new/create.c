/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the ntfs_new file creation APIs
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/create.h"

#ifdef ALLOC_PRAGMA
#pragma alloc_text(PAGE, NtfsFsdCreate)
#endif

static
VOID
NtfsReadCreateRequest(
    _Out_ PNTFS_CREATE Create,
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _In_ PIRP Irp,
    _In_ PNTFS_TXF_OPEN TxfOpen)
{
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    ULONG Attributes = IrpSp->Parameters.Create.FileAttributes & FILE_ATTRIBUTE_VALID_SET_FLAGS;

    Create->VolumeDevice = VolumeDeviceObject;
    Create->VolCB = VolumeDeviceObject->DeviceExtension;
    Create->Irp = Irp;
    Create->IrpSp = IrpSp;
    Create->FileObject = IrpSp->FileObject;
    Create->Security = IrpSp->Parameters.Create.SecurityContext;
    Create->TxfOpen = TxfOpen;
    Create->Options = IrpSp->Parameters.Create.Options;
    Create->Disposition = GetDisposition(IrpSp->Parameters.Create.Options);
    Create->AccessMode = (IrpSp->Flags & SL_FORCE_ACCESS_CHECK) ? UserMode : Irp->RequestorMode;
    Create->TargetDirectory = BooleanFlagOn(IrpSp->Flags, SL_OPEN_TARGET_DIRECTORY);
    Create->Replaces = Create->Disposition == FILE_SUPERSEDE || Create->Disposition == FILE_OVERWRITE ||
                       Create->Disposition == FILE_OVERWRITE_IF;
    if (!(Create->Options & FILE_DIRECTORY_FILE))
        Attributes |= FILE_ATTRIBUTE_ARCHIVE;
    if (Attributes & ~FILE_ATTRIBUTE_NORMAL)
        Attributes &= ~FILE_ATTRIBUTE_NORMAL;
    Create->FileAttributes = Attributes;
}

static
BOOLEAN
NtfsNamesVolume(
    _In_ PNTFS_CREATE Create)
{
    PFILE_OBJECT Related = Create->FileObject->RelatedFileObject;

    return Create->FileObject->FileName.Length == 0 && (!Related || NtfsGetFileContext(Related)->IsVolumeOpen);
}

static
NTSTATUS
NtfsPrepareFileOpen(
    _Inout_ PNTFS_CREATE Create)
{
    PUNICODE_STRING Name = &Create->FileObject->FileName;
    NTSTATUS Status;

    Status = NtfsValidateCreateName(Name, !Create->TargetDirectory);
    if (NT_SUCCESS(Status))
        Status = NtfsTxfPrepareCreate(Create->VolumeDevice, Create->Irp, Create->TxfOpen);
    if (NT_SUCCESS(Status))
        Status = NtfsQueryVolumeOpenState(Create->VolCB);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Name->Length & (sizeof(WCHAR) - 1))
        return STATUS_OBJECT_NAME_INVALID;
    Create->Mft = NtfsVolumeGetMft(Create->VolCB->DiskVolume);
    Create->SharedMetadata = NtfsCanOpenShared(Create);
    return Create->TargetDirectory ? NtfsSplitTargetName(Create) : STATUS_SUCCESS;
}

/* The volume stays locked from the lookup of the name until the open is known to its file */
static
NTSTATUS
NtfsResolveFile(
    _Inout_ PNTFS_CREATE Create)
{
    NTSTATUS Status;

    KeEnterCriticalRegion();
    NtfsAcquireCreateMetadata(Create->VolCB, Create->SharedMetadata);
    Status = NtfsLocateFile(Create);
    if (Status == STATUS_SUCCESS)
        Status = NtfsCreateFileContext(Create);
    if (Status == STATUS_SUCCESS)
        Status = NtfsAuthorizeOpen(Create);
    if (Status == STATUS_SUCCESS)
        Status = NtfsRemoveExternalBacking(Create);
    if (Status == STATUS_SUCCESS)
        Status = NtfsAttachStream(Create);
    NtfsReleaseMetadata(Create->VolCB);
    KeLeaveCriticalRegion();
    return Status;
}

static
VOID
NtfsReportCreate(
    _Inout_ PNTFS_CREATE Create)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    PFileContextBlock FileCB = Create->FileCB;
    const BOOLEAN New = !Create->Found;
    ULONG Reason = 0;

    if (Create->BackingRemoved)
        InterlockedOr((volatile LONG *)&Create->FileObject->Flags, FO_FILE_MODIFIED | FO_FILE_SIZE_CHANGED);
    Create->Information = FILE_OPENED;
    if (Create->TargetDirectory)
        return;
    if (New || Create->StreamCreated)
        Create->Information = FILE_CREATED;
    else if (Create->Overwritten)
        Create->Information = Create->Disposition == FILE_SUPERSEDE ? FILE_SUPERSEDED : FILE_OVERWRITTEN;

    if (New)
    {
        NtfsReportFileChange(VolCB, FileCB,
                             NtfsIsDirectoryRecord(Create->File) ? FILE_NOTIFY_CHANGE_DIR_NAME
                                                                 : FILE_NOTIFY_CHANGE_FILE_NAME,
                             FILE_ACTION_ADDED);
    }
    else if (Create->Overwritten)
    {
        FileCB->NotifyFilter |= FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE;
    }
    if (!NtfsUsnActive(VolCB))
        return;
    if (New)
        Reason |= USN_REASON_FILE_CREATE;
    if (Create->StreamCreated || Create->StreamsDeleted)
        Reason |= USN_REASON_STREAM_CHANGE;
    if (Create->Overwritten)
        Reason |= Create->NamedStream ? USN_REASON_NAMED_DATA_TRUNCATION : USN_REASON_DATA_TRUNCATION;
    NtfsUsnPostChange(VolCB, FileCB, Reason, NULL);
}

static
NTSTATUS
NtfsOpenFile(
    _Inout_ PNTFS_CREATE Create)
{
    NTSTATUS Status;

    Status = NtfsPrepareFileOpen(Create);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsResolveFile(Create);
    if (Status == STATUS_SUCCESS)
        Status = NtfsAdmitOpen(Create);
    if (Status == STATUS_SUCCESS)
        Status = NtfsLoadOpenDirectory(Create);
    if (Status == STATUS_SUCCESS)
        Status = NtfsPublishHandle(Create);
    if (Status == STATUS_SUCCESS && Create->NamedStream)
        Status = NtfsOpenNamedDataStream(Create);
    if (Status == STATUS_SUCCESS && NtfsReplacesFile(Create))
        Status = NtfsOverwriteFile(Create);
    if (Status != STATUS_SUCCESS)
    {
        NtfsUndoCreate(Create);
        return Status;
    }
    NtfsReportCreate(Create);
    return Create->OplockStatus == STATUS_OPLOCK_BREAK_IN_PROGRESS ? STATUS_OPLOCK_BREAK_IN_PROGRESS : STATUS_SUCCESS;
}

static
NTSTATUS
NtfsCommonCreate(
    _Inout_ PNTFS_CREATE Create)
{
    const ULONG BothKinds = FILE_DIRECTORY_FILE | FILE_NON_DIRECTORY_FILE;
    NTSTATUS Status;

    if ((Create->Options & BothKinds) == BothKinds)
        return STATUS_INVALID_PARAMETER;
    Status = NtfsCompleteCreateName(Create);
    if (!NT_SUCCESS(Status))
        return Status;
    return NtfsNamesVolume(Create) ? NtfsOpenVolume(Create) : NtfsOpenFile(Create);
}

NTSTATUS
NTAPI
NtfsFsdCreate(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp)
{
    NTFS_CREATE Create;
    NTFS_TXF_OPEN TxfOpen;
    NTSTATUS Status = STATUS_SUCCESS;

    RtlZeroMemory(&Create, sizeof(Create));
    RtlZeroMemory(&TxfOpen, sizeof(TxfOpen));
    if (VolumeDeviceObject == NtfsDiskFileSystemDeviceObject)
    {
        Create.Information = FILE_OPENED;
    }
    else
    {
        NtfsReadCreateRequest(&Create, VolumeDeviceObject, Irp, &TxfOpen);
        Status = NtfsCommonCreate(&Create);
    }
    Irp->IoStatus.Information = Create.Information;
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    /* The state is of this call, and the context of a mounted volume stays: its device is never deleted */
    NtfsTxfReleaseOpen((PVolumeContextBlock)VolumeDeviceObject->DeviceExtension, &TxfOpen,
                       NT_SUCCESS(Status) && Status != STATUS_REPARSE);
    return Status;
}
