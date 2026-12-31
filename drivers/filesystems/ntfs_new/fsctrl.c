/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the filesystem controls
 * COPYRIGHT:   Copyright 2024 Carl J. Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

 #include "ntfspch.h"
#include "expandcore.h"

#ifndef FSCTL_GET_EXTERNAL_BACKING
#define FSCTL_GET_EXTERNAL_BACKING \
    CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 196, METHOD_BUFFERED, FILE_ANY_ACCESS)
#endif
#ifndef FSCTL_DELETE_EXTERNAL_BACKING
#define FSCTL_DELETE_EXTERNAL_BACKING \
    CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 197, METHOD_BUFFERED, FILE_SPECIAL_ACCESS)
#endif

typedef struct _NTFS_FILE_EXTERNAL_BACKING
{
    WOF_EXTERNAL_INFO Wof;
    FILE_PROVIDER_EXTERNAL_INFO_V1 File;
} NTFS_FILE_EXTERNAL_BACKING, *PNTFS_FILE_EXTERNAL_BACKING;

C_ASSERT(sizeof(NTFS_FILE_EXTERNAL_BACKING) == 20);

 static
 BOOLEAN
 NtfsIsIrpTopLevel (_In_ PIRP Irp)
 {
     PAGED_CODE();

     if (!IoGetTopLevelIrp())
     {
         IoSetTopLevelIrp(Irp);
         return TRUE;
     }

     return FALSE;
 }

/* GLOBALS *****************************************************************/

/* FUNCTIONS ****************************************************************/

static
NTSTATUS
NtfsRefreshControlRecord(_In_ PVolumeContextBlock VolCB,
                         _In_ PFileContextBlock FileCB)
{
    if (NtfsVolumeDismountStarted(VolCB))
        return STATUS_VOLUME_DISMOUNTED;
    return NtfsRefreshDirectoryRecord(VolCB, FileCB);
}

static
NTSTATUS
NtfsGetReparsePoint(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                    _Inout_ PIRP Irp,
                    _In_ PIO_STACK_LOCATION IrpSp)
{
    PFileContextBlock FileCB;
    PVolumeContextBlock VolCB;
    ULONG BufferLength;
    NTSTATUS Status;

    Irp->IoStatus.Information = 0;
    if (!IrpSp->FileObject ||
        !IrpSp->FileObject->FsContext)
    {
        return STATUS_INVALID_PARAMETER;
    }

    FileCB = NtfsGetFileContext(IrpSp->FileObject);
    VolCB = (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    if (!FileCB || !FileCB->FileRec || !VolCB || !VolCB->DiskVolume)
        return STATUS_INVALID_PARAMETER;

    BufferLength =
        IrpSp->Parameters.FileSystemControl.OutputBufferLength;
    if (!BufferLength || !Irp->AssociatedIrp.SystemBuffer)
        return STATUS_INVALID_USER_BUFFER;

    KeEnterCriticalRegion();
    ExAcquireResourceSharedLite(NtfsGetMainResource(FileCB), TRUE);
    NtfsAcquireMetadata(VolCB);
    Status = NtfsRefreshControlRecord(VolCB, FileCB);
    if (NT_SUCCESS(Status))
    {
        Status = NtfsFileRecordIsWofBacked(FileCB->FileRec)
            ? STATUS_NOT_A_REPARSE_POINT
            : NtfsFileRecordReadReparsePoint(
                FileCB->FileRec,
                (PUCHAR)Irp->AssociatedIrp.SystemBuffer,
                &BufferLength);
    }
    NtfsReleaseMetadata(VolCB);
    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    KeLeaveCriticalRegion();
    if (NT_SUCCESS(Status))
    {
        ((PReparsePointEx)Irp->AssociatedIrp.SystemBuffer)->Padding = 0;
        Irp->IoStatus.Information = BufferLength;
    }
    return Status;
}

static
NTSTATUS
NtfsGetExternalBacking(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                       _Inout_ PIRP Irp,
                       _In_ PIO_STACK_LOCATION IrpSp)
{
    UCHAR Reparse[128];
    PREPARSE_DATA_BUFFER ReparseHeader = (PREPARSE_DATA_BUFFER)Reparse;
    PWOF_EXTERNAL_INFO Wof;
    PFILE_PROVIDER_EXTERNAL_INFO_V0 FileInfo;
    PNTFS_FILE_EXTERNAL_BACKING Output;
    PFileContextBlock FileCB;
    PVolumeContextBlock VolCB;
    ULONG ReparseLength = sizeof(Reparse);
    ULONG DataOffset = FIELD_OFFSET(REPARSE_DATA_BUFFER, GenericReparseBuffer);
    NTSTATUS Status;

    PAGED_CODE();

    Irp->IoStatus.Information = 0;
    if (!IrpSp->FileObject ||
        !IrpSp->FileObject->FsContext)
    {
        return STATUS_INVALID_PARAMETER;
    }

    FileCB = NtfsGetFileContext(IrpSp->FileObject);
    VolCB = (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    if (!FileCB || !FileCB->FileRec || !VolCB || !VolCB->DiskVolume)
        return STATUS_INVALID_PARAMETER;

    KeEnterCriticalRegion();
    ExAcquireResourceSharedLite(NtfsGetMainResource(FileCB), TRUE);
    NtfsAcquireMetadata(VolCB);
    Status = NtfsRefreshControlRecord(VolCB, FileCB);
    if (NT_SUCCESS(Status))
    {
        Status = NtfsFileRecordIsWofBacked(FileCB->FileRec)
            ? NtfsFileRecordReadReparsePoint(FileCB->FileRec,
                                             Reparse,
                                             &ReparseLength)
            : STATUS_OBJECT_NOT_EXTERNALLY_BACKED;
    }
    NtfsReleaseMetadata(VolCB);
    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    KeLeaveCriticalRegion();
    if (!NT_SUCCESS(Status))
        return Status;

    ASSERT(ReparseLength <= sizeof(Reparse));
    ASSERT(ReparseLength >= DataOffset);
    ASSERT(ReparseHeader->ReparseTag == IO_REPARSE_TAG_WOF);
    if (ReparseLength < DataOffset + sizeof(*Wof))
        return STATUS_IO_REPARSE_DATA_INVALID;

    Wof = (PWOF_EXTERNAL_INFO)(Reparse + DataOffset);
    if (Wof->Provider != WOF_PROVIDER_FILE)
    {
        /* TODO: return WIM_PROVIDER_EXTERNAL_INFO for files the WIM provider backs */
        return STATUS_INVALID_DEVICE_REQUEST;
    }
    if (ReparseLength != DataOffset + sizeof(*Wof) + sizeof(*FileInfo))
        return STATUS_IO_REPARSE_DATA_INVALID;

    if (IrpSp->Parameters.FileSystemControl.OutputBufferLength < sizeof(*Output) ||
        !Irp->AssociatedIrp.SystemBuffer)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    FileInfo = (PFILE_PROVIDER_EXTERNAL_INFO_V0)(Wof + 1);
    Output = (PNTFS_FILE_EXTERNAL_BACKING)Irp->AssociatedIrp.SystemBuffer;
    Output->Wof = *Wof;
    Output->File.Version = FileInfo->Version;
    Output->File.Algorithm = FileInfo->Algorithm;
    Output->File.Flags = 0;
    Irp->IoStatus.Information = sizeof(*Output);
    return STATUS_SUCCESS;
}

static
BOOLEAN
NtfsIsDeveloperModeEnabled(VOID)
{
    static const UNICODE_STRING PolicyKeyPath =
        RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SOFTWARE\\Policies\\Microsoft\\Windows\\Appx");
    static const UNICODE_STRING UnlockKeyPath =
        RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AppModelUnlock");
    static const UNICODE_STRING ValueName =
        RTL_CONSTANT_STRING(L"AllowDevelopmentWithoutDevLicense");
    const UNICODE_STRING *Paths[2] = { &PolicyKeyPath, &UnlockKeyPath };
    ULONG Index;

    PAGED_CODE();

    for (Index = 0; Index < RTL_NUMBER_OF(Paths); Index++)
    {
        OBJECT_ATTRIBUTES ObjectAttributes;
        HANDLE KeyHandle;
        UCHAR Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)];
        PKEY_VALUE_PARTIAL_INFORMATION Info = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
        ULONG ResultLength;
        NTSTATUS Status;

        InitializeObjectAttributes(&ObjectAttributes,
                                   (PUNICODE_STRING)Paths[Index],
                                   OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                                   NULL,
                                   NULL);
        Status = ZwOpenKey(&KeyHandle, KEY_QUERY_VALUE, &ObjectAttributes);
        if (!NT_SUCCESS(Status))
            continue;

        Status = ZwQueryValueKey(KeyHandle,
                                 (PUNICODE_STRING)&ValueName,
                                 KeyValuePartialInformation,
                                 Info,
                                 sizeof(Buffer),
                                 &ResultLength);
        ZwClose(KeyHandle);
        if (NT_SUCCESS(Status) && Info->Type == REG_DWORD && Info->DataLength == sizeof(ULONG))
        {
            ULONG Value;
            RtlCopyMemory(&Value, Info->Data, sizeof(Value));
            if (Index == 0 && Value <= 1)
                return Value == 1;
            if (Index == 1)
                return Value == 1;
        }
    }

    return FALSE;
}

static
NTSTATUS
NtfsUpdateReparsePoint(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpSp,
    _In_ BOOLEAN Delete)
{
    PFileContextBlock FileCB;
    PFILE_OBJECT FileObject;
    PVolumeContextBlock VolCB;
    PUCHAR Input;
    ULONG InputLength;
    ULONG ReparseTag = 0;
    BOOLEAN ResourceAcquired = FALSE;
    NTSTATUS Status;

    FileObject = IrpSp->FileObject;
    FileCB = NtfsGetFileContext(FileObject);
    VolCB = VolumeDeviceObject
        ? (PVolumeContextBlock)
            VolumeDeviceObject->DeviceExtension
        : NULL;
    if (!FileObject || !FileCB || !FileCB->FileRec ||
        !VolCB || !VolCB->DiskVolume)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (FileCB->RequestedType != TypeData ||
        FileCB->RequestedStream)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (Irp->RequestorMode == UserMode &&
        !(FileCB->DesiredAccess &
          (FILE_WRITE_DATA | FILE_WRITE_ATTRIBUTES)))
    {
        return STATUS_ACCESS_DENIED;
    }
    if (NtfsVolumeIsReadOnly(VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;
    if (IrpSp->Parameters.FileSystemControl.OutputBufferLength != 0)
        return STATUS_INVALID_PARAMETER;

    InputLength =
        IrpSp->Parameters.FileSystemControl.InputBufferLength;
    Input = (PUCHAR)Irp->AssociatedIrp.SystemBuffer;
    if (!Input && InputLength != 0)
        return STATUS_INVALID_USER_BUFFER;

    if (!Delete && Input &&
        InputLength >= sizeof(ReparseTag))
    {
        RtlCopyMemory(&ReparseTag,
                      Input,
                      sizeof(ReparseTag));
        if (ReparseTag ==
                NTFS_IO_REPARSE_TAG_SYMLINK &&
            Irp->RequestorMode == UserMode &&
            !SeSinglePrivilegeCheck(
                RtlConvertLongToLuid(
                    SE_CREATE_SYMBOLIC_LINK_PRIVILEGE),
                UserMode) &&
            !NtfsIsDeveloperModeEnabled())
        {
            return STATUS_PRIVILEGE_NOT_HELD;
        }
    }

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
    ResourceAcquired = TRUE;
    ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(FileCB), TRUE);
    NtfsAcquireMetadata(VolCB);
    Status = NtfsRefreshControlRecord(VolCB, FileCB);
    if (NT_SUCCESS(Status))
    {
        Status = Delete
            ? NtfsFileRecordDeleteReparsePoint(
                FileCB->FileRec,
                Input,
                InputLength)
            : NtfsFileRecordSetReparsePoint(
                FileCB->FileRec,
                Input,
                InputLength);
        if (NT_SUCCESS(Status))
            InterlockedIncrement(&VolCB->DirGeneration);
    }
    NtfsReleaseMetadata(VolCB);
    ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB));
    if (NT_SUCCESS(Status))
        InterlockedOr((volatile LONG *)&FileObject->Flags, FO_FILE_MODIFIED);

    if (ResourceAcquired)
    {
        ExReleaseResourceLite(NtfsGetMainResource(FileCB));
        KeLeaveCriticalRegion();
    }
    return Status;
}

static
NTSTATUS
NtfsDeleteExternalBacking(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpSp)
{
    PFILE_OBJECT FileObject;
    PFileContextBlock FileCB;
    PVolumeContextBlock VolCB;
    NTSTATUS Status;

    FileObject = IrpSp->FileObject;
    FileCB = NtfsGetFileContext(FileObject);
    VolCB = VolumeDeviceObject
        ? (PVolumeContextBlock)
            VolumeDeviceObject->DeviceExtension
        : NULL;
    if (!FileObject || !FileCB || !FileCB->FileRec ||
        !VolCB || !VolCB->DiskVolume)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (FileCB->RequestedType != TypeData ||
        FileCB->RequestedStream)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (IrpSp->Parameters.FileSystemControl.InputBufferLength != 0 ||
        IrpSp->Parameters.FileSystemControl.OutputBufferLength != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (Irp->RequestorMode == UserMode &&
        !(FileCB->DesiredAccess &
          (FILE_WRITE_DATA | FILE_WRITE_ATTRIBUTES)))
    {
        return STATUS_ACCESS_DENIED;
    }
    if (NtfsVolumeIsReadOnly(VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
    NtfsAcquireMetadata(VolCB);
    Status = NtfsRefreshControlRecord(VolCB, FileCB);
    if (NT_SUCCESS(Status))
    {
        Status = NtfsFileRecordDeleteExternalBacking(
            FileCB->FileRec);
        if (NT_SUCCESS(Status))
            InterlockedIncrement(&VolCB->DirGeneration);
    }
    NtfsReleaseMetadata(VolCB);
    if (NT_SUCCESS(Status))
    {
        NtfsRefreshFileSizes(VolCB,
                             FileCB,
                             FileObject);
        InterlockedOr((volatile LONG *)&FileObject->Flags, FO_FILE_MODIFIED | FO_FILE_SIZE_CHANGED);
    }
    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    KeLeaveCriticalRegion();
    return Status;
}

C_ASSERT(sizeof(FILE_OBJECTID_BUFFER) == sizeof(ObjectIdEx));

static
NTSTATUS
NtfsReferenceObjectIdFile(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                          _In_ PIO_STACK_LOCATION IrpSp,
                          _Out_ PFileContextBlock* FileCB,
                          _Out_ PVolumeContextBlock* VolCB)
{
    NTSTATUS Status;

    *FileCB = IrpSp->FileObject ? NtfsGetFileContext(IrpSp->FileObject) : NULL;
    *VolCB = (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    if (!*FileCB || !(*FileCB)->FileRec || (*FileCB)->IsVolumeOpen || !*VolCB || !(*VolCB)->DiskVolume)
        return STATUS_INVALID_PARAMETER;

    KeEnterCriticalRegion();
    NtfsAcquireMetadata(*VolCB);
    Status = NtfsVolumeDismountStarted(*VolCB) ? STATUS_VOLUME_DISMOUNTED :
             NtfsVolumeCheckObjectIdSupport((*VolCB)->DiskVolume);
    NtfsReleaseMetadata(*VolCB);
    KeLeaveCriticalRegion();
    return Status;
}

static
NTSTATUS
NtfsCreateObjectId(_In_ PVolumeContextBlock VolCB,
                   _In_ PFileContextBlock FileCB,
                   _Inout_ PObjectIdEx ObjectId)
{
    ObjectIdEx VolumeObjectId;
    GUID Empty = { 0 };
    ULONG Attempt;
    NTSTATUS Status;

    if (!NT_SUCCESS(NtfsVolumeReadObjectId(VolCB->DiskVolume, &VolumeObjectId)))
        VolumeObjectId.ObjectId = Empty;

    for (Attempt = 0; Attempt < 16; Attempt++)
    {
        RtlZeroMemory(ObjectId, sizeof(*ObjectId));
        Status = ExUuidCreate(&ObjectId->ObjectId);
        if (!NT_SUCCESS(Status))
            return Status;
        ObjectId->BirthVolId = VolumeObjectId.ObjectId;
        ObjectId->BirthObjId = ObjectId->ObjectId;
        Status = NtfsFileRecordSetObjectId(FileCB->FileRec, ObjectId);
        if (Status != STATUS_DUPLICATE_NAME)
            break;
    }
    return Status;
}

static
NTSTATUS
NtfsGetObjectId(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                _Inout_ PIRP Irp,
                _In_ PIO_STACK_LOCATION IrpSp,
                _In_ BOOLEAN Create)
{
    PFileContextBlock FileCB;
    PVolumeContextBlock VolCB;
    ObjectIdEx ObjectId;
    ObjectIdEx VolumeObjectId;
    GUID Empty = { 0 };
    NTSTATUS Status;
    BOOLEAN Changed = FALSE;

    Status = NtfsReferenceObjectIdFile(VolumeDeviceObject, IrpSp, &FileCB, &VolCB);
    if (!NT_SUCCESS(Status))
        return Status;
    if (IrpSp->Parameters.FileSystemControl.OutputBufferLength < sizeof(FILE_OBJECTID_BUFFER))
        return STATUS_INVALID_PARAMETER;
    if (!Irp->AssociatedIrp.SystemBuffer)
        return STATUS_INVALID_USER_BUFFER;

    KeEnterCriticalRegion();
    if (Create)
        ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
    else
        ExAcquireResourceSharedLite(NtfsGetMainResource(FileCB), TRUE);
    NtfsAcquireMetadata(VolCB);
    Status = NtfsRefreshControlRecord(VolCB, FileCB);
    if (NT_SUCCESS(Status))
        Status = NtfsFileRecordReadObjectId(FileCB->FileRec, &ObjectId);
    if (Create && Status == STATUS_OBJECTID_NOT_FOUND)
    {
        Status = NtfsVolumeIsReadOnly(VolCB->DiskVolume)
            ? STATUS_MEDIA_WRITE_PROTECTED
            : NtfsCreateObjectId(VolCB, FileCB, &ObjectId);
        Changed = NT_SUCCESS(Status);
    }
    else if (Create && NT_SUCCESS(Status) &&
             RtlEqualMemory(&ObjectId.BirthVolId, &Empty, sizeof(Empty)) &&
             RtlEqualMemory(&ObjectId.BirthObjId, &Empty, sizeof(Empty)))
    {
        if (NtfsVolumeIsReadOnly(VolCB->DiskVolume))
        {
            Status = STATUS_MEDIA_WRITE_PROTECTED;
        }
        else
        {
            if (!NT_SUCCESS(NtfsVolumeReadObjectId(VolCB->DiskVolume, &VolumeObjectId)))
                VolumeObjectId.ObjectId = Empty;
            ObjectId.BirthVolId = VolumeObjectId.ObjectId;
            ObjectId.BirthObjId = ObjectId.ObjectId;
            ObjectId.DomainId = Empty;
            Status = NtfsFileRecordSetObjectIdExtended(FileCB->FileRec, (const UCHAR*)&ObjectId.BirthVolId);
            Changed = NT_SUCCESS(Status);
        }
    }
    NtfsReleaseMetadata(VolCB);
    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    KeLeaveCriticalRegion();
    if (!NT_SUCCESS(Status))
        return Status;
    if (Changed)
        NtfsUsnPostChange(VolCB, FileCB, USN_REASON_OBJECT_ID_CHANGE, NULL);

    /* TODO: no \$Extend\$ObjId change notification is posted for a new object identifier */
    RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, &ObjectId, sizeof(FILE_OBJECTID_BUFFER));
    Irp->IoStatus.Information = sizeof(FILE_OBJECTID_BUFFER);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsUpdateObjectId(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                   _Inout_ PIRP Irp,
                   _In_ PIO_STACK_LOCATION IrpSp,
                   _In_ ULONG FsControlCode)
{
    PFileContextBlock FileCB;
    PVolumeContextBlock VolCB;
    ULONG InputLength = IrpSp->Parameters.FileSystemControl.InputBufferLength;
    PUCHAR Input = Irp->AssociatedIrp.SystemBuffer;
    NTSTATUS Status;

    if (FsControlCode == FSCTL_SET_OBJECT_ID && InputLength != sizeof(FILE_OBJECTID_BUFFER))
        return STATUS_INVALID_PARAMETER;
    if (FsControlCode == FSCTL_SET_OBJECT_ID_EXTENDED &&
        InputLength != RTL_FIELD_SIZE(FILE_OBJECTID_BUFFER, ExtendedInfo))
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (FsControlCode != FSCTL_DELETE_OBJECT_ID && !Input)
        return STATUS_INVALID_USER_BUFFER;

    FileCB = IrpSp->FileObject ? NtfsGetFileContext(IrpSp->FileObject) : NULL;
    VolCB = (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    if (FileCB && FileCB->FileRec && VolCB && VolCB->DiskVolume && NtfsVolumeIsReadOnly(VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;
    Status = NtfsReferenceObjectIdFile(VolumeDeviceObject, IrpSp, &FileCB, &VolCB);
    if (!NT_SUCCESS(Status))
        return Status;
    if (FsControlCode == FSCTL_SET_OBJECT_ID && !FileCB->RestoreAccess)
        return STATUS_ACCESS_DENIED;
    if (FsControlCode == FSCTL_SET_OBJECT_ID_EXTENDED && Irp->RequestorMode == UserMode &&
        !(FileCB->DesiredAccess & (FILE_WRITE_DATA | FILE_WRITE_ATTRIBUTES)))
    {
        return STATUS_ACCESS_DENIED;
    }

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
    NtfsAcquireMetadata(VolCB);
    Status = NtfsRefreshControlRecord(VolCB, FileCB);
    if (NT_SUCCESS(Status))
    {
        if (FsControlCode == FSCTL_SET_OBJECT_ID)
            Status = NtfsFileRecordSetObjectId(FileCB->FileRec, (const ObjectIdEx*)Input);
        else if (FsControlCode == FSCTL_SET_OBJECT_ID_EXTENDED)
            Status = NtfsFileRecordSetObjectIdExtended(FileCB->FileRec, Input);
        else
            Status = NtfsFileRecordDeleteObjectId(FileCB->FileRec);
    }
    NtfsReleaseMetadata(VolCB);
    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    KeLeaveCriticalRegion();
    return Status;
}

static
VOID
NtfsReleaseFileUpdate(_In_ PVolumeContextBlock VolCB,
                      _In_ PFileContextBlock FileCB)
{
    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    KeLeaveCriticalRegion();
    ExReleaseRundownProtection(&VolCB->FileWrites);
}

static
BOOLEAN
NtfsAcquireFileUpdate(_In_ PVolumeContextBlock VolCB,
                      _In_ PFileContextBlock FileCB)
{
    if (!ExAcquireRundownProtection(&VolCB->FileWrites))
        return FALSE;

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
    if (NtfsVolumeDismountStarted(VolCB))
    {
        NtfsReleaseFileUpdate(VolCB, FileCB);
        return FALSE;
    }
    return TRUE;
}

static
NTSTATUS
NtfsSetSparse(_In_ PDEVICE_OBJECT VolumeDeviceObject,
              _Inout_ PIRP Irp,
              _In_ PIO_STACK_LOCATION IrpSp)
{
    PFILE_OBJECT FileObject;
    PFileContextBlock FileCB;
    PVolumeContextBlock VolCB;
    ULONG InputLength;
    BOOLEAN SetSparse = TRUE;
    NTSTATUS Status;

    FileObject = IrpSp->FileObject;
    FileCB = NtfsGetFileContext(FileObject);
    VolCB = VolumeDeviceObject
        ? (PVolumeContextBlock)
            VolumeDeviceObject->DeviceExtension
        : NULL;
    if (!FileObject || !FileCB || !FileCB->FileRec ||
        !VolCB || !VolCB->DiskVolume)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (NtfsVolumeDismountStarted(VolCB))
        return STATUS_VOLUME_DISMOUNTED;
    if (FileCB->RequestedType != TypeData ||
        (NtfsFileRecordGetHeader(FileCB->FileRec)->
             Flags & FR_IS_DIRECTORY))
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (!(FileCB->DesiredAccess &
          (FILE_WRITE_DATA | FILE_WRITE_ATTRIBUTES)))
    {
        return STATUS_ACCESS_DENIED;
    }
    if (NtfsVolumeIsReadOnly(VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;

    InputLength =
        IrpSp->Parameters.FileSystemControl.
            InputBufferLength;
    if (InputLength != 0)
    {
        if (InputLength <
                sizeof(FILE_SET_SPARSE_BUFFER) ||
            !Irp->AssociatedIrp.SystemBuffer)
        {
            return STATUS_INVALID_PARAMETER;
        }
        SetSparse =
            ((PFILE_SET_SPARSE_BUFFER)
                Irp->AssociatedIrp.SystemBuffer)->
                    SetSparse != FALSE;
    }

    if (!NtfsAcquireFileUpdate(VolCB, FileCB))
        return STATUS_VOLUME_DISMOUNTED;
    ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(FileCB), TRUE);
    NtfsAcquireMetadata(VolCB);
    if (NtfsVolumeDismountStarted(VolCB))
        Status = STATUS_VOLUME_DISMOUNTED;
    else
        Status = NtfsFileRecordSetSparse(
            FileCB->FileRec,
            FileCB->RequestedType,
            FileCB->RequestedStream,
            SetSparse);
    if (NT_SUCCESS(Status))
        InterlockedIncrement(&VolCB->DirGeneration);
    NtfsReleaseMetadata(VolCB);
    ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB));
    if (NT_SUCCESS(Status))
    {
        NtfsRefreshFileSizes(VolCB,
                             FileCB,
                             FileObject);
        InterlockedOr((volatile LONG *)&FileObject->Flags, FO_FILE_MODIFIED);
    }
    NtfsReleaseFileUpdate(VolCB, FileCB);
    return Status;
}

static
NTSTATUS
NtfsGetCompression(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                   _Inout_ PIRP Irp,
                   _In_ PIO_STACK_LOCATION IrpSp)
{
    PFILE_OBJECT FileObject;
    PFileContextBlock FileCB;
    PVolumeContextBlock VolCB;
    BOOLEAN Compressed = FALSE;
    NTSTATUS Status;

    FileObject = IrpSp->FileObject;
    FileCB = NtfsGetFileContext(FileObject);
    VolCB = VolumeDeviceObject
        ? (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension
        : NULL;
    if (!FileObject || !FileCB || !FileCB->FileRec ||
        !VolCB || !VolCB->DiskVolume)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (IrpSp->Parameters.FileSystemControl.OutputBufferLength < sizeof(USHORT) ||
        !Irp->AssociatedIrp.SystemBuffer)
    {
        return STATUS_INVALID_PARAMETER;
    }

    KeEnterCriticalRegion();
    ExAcquireResourceSharedLite(NtfsGetMainResource(FileCB), TRUE);
    NtfsAcquireMetadata(VolCB);
    if (NtfsVolumeDismountStarted(VolCB))
        Status = STATUS_VOLUME_DISMOUNTED;
    else
        Status = NtfsFileRecordGetCompression(FileCB->FileRec, FileCB->RequestedStream, &Compressed);
    NtfsReleaseMetadata(VolCB);
    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    KeLeaveCriticalRegion();
    if (NT_SUCCESS(Status))
    {
        *(PUSHORT)Irp->AssociatedIrp.SystemBuffer =
            Compressed ? COMPRESSION_FORMAT_LZNT1 : COMPRESSION_FORMAT_NONE;
        Irp->IoStatus.Information = sizeof(USHORT);
    }
    return Status;
}

static
NTSTATUS
NtfsSetCompression(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                   _Inout_ PIRP Irp,
                   _In_ PIO_STACK_LOCATION IrpSp)
{
    PFILE_OBJECT FileObject;
    PFileContextBlock FileCB;
    PVolumeContextBlock VolCB;
    IO_STATUS_BLOCK CacheStatus;
    USHORT Format;
    BOOLEAN IsDirectory;
    BOOLEAN RequestedCompression;
    BOOLEAN ForwardReconciled = FALSE;
    BOOLEAN Compressed = FALSE;
    NTSTATUS Status;

    FileObject = IrpSp->FileObject;
    FileCB = NtfsGetFileContext(FileObject);
    VolCB = VolumeDeviceObject
        ? (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension
        : NULL;
    if (!FileObject || !FileCB || !FileCB->FileRec ||
        !VolCB || !VolCB->DiskVolume)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (NtfsVolumeDismountStarted(VolCB))
        return STATUS_VOLUME_DISMOUNTED;
    if (IrpSp->Parameters.FileSystemControl.InputBufferLength < sizeof(USHORT) ||
        !Irp->AssociatedIrp.SystemBuffer)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Format = *(PUSHORT)Irp->AssociatedIrp.SystemBuffer;
    if (Format != COMPRESSION_FORMAT_NONE &&
        Format != COMPRESSION_FORMAT_DEFAULT &&
        Format != COMPRESSION_FORMAT_LZNT1)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if ((FileCB->DesiredAccess & (FILE_READ_DATA | FILE_WRITE_DATA)) !=
        (FILE_READ_DATA | FILE_WRITE_DATA))
    {
        return STATUS_ACCESS_DENIED;
    }
    if (NtfsVolumeIsReadOnly(VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;
    IsDirectory = !!(NtfsFileRecordGetHeader(FileCB->FileRec)->Flags &
                     FR_IS_DIRECTORY);
    if (!IsDirectory && FileCB->RequestedType != TypeData)
        return STATUS_INVALID_PARAMETER;

    if (!NtfsAcquireFileUpdate(VolCB, FileCB))
        return STATUS_VOLUME_DISMOUNTED;
    if (!IsDirectory)
    {
        if (CcIsFileCached(FileObject))
        {
            CcFlushCache(FileObject->SectionObjectPointer,
                         NULL,
                         0,
                         &CacheStatus);
            if (!NT_SUCCESS(CacheStatus.Status))
            {
                Status = CacheStatus.Status;
                goto Done;
            }
        }
        Status = NtfsPersistPendingSize(VolCB, FileCB, FALSE);
        if (!NT_SUCCESS(Status))
            goto Done;
    }
    ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(FileCB), TRUE);
    NtfsAcquireMetadata(VolCB);
    if (NtfsVolumeDismountStarted(VolCB))
    {
        Status = STATUS_VOLUME_DISMOUNTED;
    }
    else
    {
        RequestedCompression = Format != COMPRESSION_FORMAT_NONE;
        Status = NtfsFileRecordSetCompression(
            FileCB->FileRec,
            IsDirectory ? NULL : FileCB->RequestedStream,
            RequestedCompression);
        if (!NT_SUCCESS(Status) &&
            NT_SUCCESS(NtfsFileRecordGetCompression(
                FileCB->FileRec,
                IsDirectory ? NULL : FileCB->RequestedStream,
                &Compressed)) &&
            Compressed == RequestedCompression)
        {
            ForwardReconciled = TRUE;
        }
        if (NT_SUCCESS(Status) || ForwardReconciled)
            InterlockedIncrement(&VolCB->DirGeneration);
    }
    NtfsReleaseMetadata(VolCB);
    ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB));
    if (NT_SUCCESS(Status) || ForwardReconciled)
    {
        if (!IsDirectory)
            NtfsRefreshFileSizes(VolCB, FileCB, FileObject);
        InterlockedOr((volatile LONG *)&FileObject->Flags, FO_FILE_MODIFIED);
    }

Done:
    NtfsReleaseFileUpdate(VolCB, FileCB);
    return Status;
}

static
NTSTATUS
NtfsSetZeroData(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                _Inout_ PIRP Irp,
                _In_ PIO_STACK_LOCATION IrpSp)
{
    PFILE_ZERO_DATA_INFORMATION Input;
    PFILE_OBJECT FileObject;
    PFileContextBlock FileCB;
    PVolumeContextBlock VolCB;
    IO_STATUS_BLOCK CacheStatus;
    NTSTATUS Status;

    FileObject = IrpSp->FileObject;
    FileCB = NtfsGetFileContext(FileObject);
    VolCB = VolumeDeviceObject
        ? (PVolumeContextBlock)
            VolumeDeviceObject->DeviceExtension
        : NULL;
    if (!FileObject || !FileCB || !FileCB->FileRec ||
        !VolCB || !VolCB->DiskVolume)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (NtfsVolumeDismountStarted(VolCB))
        return STATUS_VOLUME_DISMOUNTED;
    if (FileCB->RequestedType != TypeData ||
        (NtfsFileRecordGetHeader(FileCB->FileRec)->
             Flags & FR_IS_DIRECTORY))
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (!(FileCB->DesiredAccess &
          (FILE_WRITE_DATA | FILE_WRITE_ATTRIBUTES)))
    {
        return STATUS_ACCESS_DENIED;
    }
    if (NtfsVolumeIsReadOnly(VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;
    if (IrpSp->Parameters.FileSystemControl.
            InputBufferLength <
            sizeof(FILE_ZERO_DATA_INFORMATION) ||
        !Irp->AssociatedIrp.SystemBuffer)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Input = (PFILE_ZERO_DATA_INFORMATION)
        Irp->AssociatedIrp.SystemBuffer;
    if (Input->FileOffset.QuadPart < 0 ||
        Input->BeyondFinalZero.QuadPart < 0 ||
        Input->FileOffset.QuadPart >
            Input->BeyondFinalZero.QuadPart)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (!NtfsAcquireFileUpdate(VolCB, FileCB))
        return STATUS_VOLUME_DISMOUNTED;

    /*
     * The shared core writes the volume directly. Drain and invalidate any
     * cached pages first so a later lazy write cannot restore old data.
     */
    if (CcIsFileCached(FileObject))
    {
        CcFlushCache(FileObject->SectionObjectPointer,
                     NULL,
                     0,
                     &CacheStatus);
        if (!NT_SUCCESS(CacheStatus.Status))
        {
            Status = CacheStatus.Status;
            goto Done;
        }
        if (!CcPurgeCacheSection(
                FileObject->SectionObjectPointer,
                NULL,
                0,
                FALSE))
        {
            Status = STATUS_USER_MAPPED_FILE;
            goto Done;
        }
    }

    Status = NtfsPersistPendingSize(VolCB, FileCB, FALSE);
    if (!NT_SUCCESS(Status))
        goto Done;
    ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(FileCB), TRUE);
    NtfsAcquireMetadata(VolCB);
    if (NtfsVolumeDismountStarted(VolCB))
        Status = STATUS_VOLUME_DISMOUNTED;
    else
        Status = NtfsFileRecordSetZeroData(
            FileCB->FileRec,
            FileCB->RequestedType,
            FileCB->RequestedStream,
            (ULONGLONG)Input->FileOffset.QuadPart,
            (ULONGLONG)Input->
                BeyondFinalZero.QuadPart);
    if (NT_SUCCESS(Status))
        InterlockedIncrement(&VolCB->DirGeneration);
    NtfsReleaseMetadata(VolCB);
    ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB));
    if (NT_SUCCESS(Status))
    {
        NtfsRefreshFileSizes(VolCB,
                             FileCB,
                             FileObject);
        InterlockedOr((volatile LONG *)&FileObject->Flags, FO_FILE_MODIFIED);
    }

Done:
    NtfsReleaseFileUpdate(VolCB, FileCB);
    return Status;
}

static
NTSTATUS
NtfsQueryAllocatedRanges(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpSp)
{
    FILE_ALLOCATED_RANGE_BUFFER Query;
    PFILE_ALLOCATED_RANGE_BUFFER Output;
    PNtfsAllocatedRange Ranges = NULL;
    PFILE_OBJECT FileObject;
    PFileContextBlock FileCB;
    PVolumeContextBlock VolCB;
    ULONG InputLength;
    ULONG OutputLength;
    ULONG Capacity;
    ULONG Count;
    BOOLEAN ReadOnly;
    NTSTATUS Status = STATUS_SUCCESS;

    Irp->IoStatus.Information = 0;
    FileObject = IrpSp->FileObject;
    FileCB = NtfsGetFileContext(FileObject);
    VolCB = (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    if (!FileObject || !FileCB || !FileCB->FileRec || !VolCB || !VolCB->DiskVolume)
        return STATUS_INVALID_PARAMETER;
    if (NtfsVolumeDismountStarted(VolCB))
        return STATUS_VOLUME_DISMOUNTED;
    if (FileCB->RequestedType != TypeData ||
        (NtfsFileRecordGetHeader(FileCB->FileRec)->
             Flags & FR_IS_DIRECTORY))
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (!(FileCB->DesiredAccess & FILE_READ_DATA))
        return STATUS_ACCESS_DENIED;

    InputLength =
        IrpSp->Parameters.FileSystemControl.
            InputBufferLength;
    OutputLength =
        IrpSp->Parameters.FileSystemControl.
            OutputBufferLength;
    Output = (PFILE_ALLOCATED_RANGE_BUFFER)
        GetUserBuffer(Irp);
    if (InputLength <
            sizeof(FILE_ALLOCATED_RANGE_BUFFER) ||
        !IrpSp->Parameters.FileSystemControl.
            Type3InputBuffer)
    {
        return STATUS_INVALID_PARAMETER;
    }

    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
        {
            ProbeForRead(
                IrpSp->Parameters.FileSystemControl.
                    Type3InputBuffer,
                sizeof(FILE_ALLOCATED_RANGE_BUFFER),
                sizeof(UCHAR));
            if (OutputLength != 0)
            {
                ProbeForWrite(Output,
                              OutputLength,
                              sizeof(UCHAR));
            }
        }
        else if (OutputLength != 0 && !Output)
        {
            Status = STATUS_INVALID_PARAMETER;
        }

        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(
                &Query,
                IrpSp->Parameters.FileSystemControl.
                    Type3InputBuffer,
                sizeof(Query));
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;

    if (Query.FileOffset.QuadPart < 0 ||
        Query.Length.QuadPart < 0 ||
        Query.Length.QuadPart >
            MAXLONGLONG -
                Query.FileOffset.QuadPart)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (Query.Length.QuadPart != 0 &&
        OutputLength <
            sizeof(FILE_ALLOCATED_RANGE_BUFFER))
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    Capacity =
        OutputLength /
        sizeof(FILE_ALLOCATED_RANGE_BUFFER);
    if (Capacity != 0)
    {
        Ranges = (PNtfsAllocatedRange)
            ExAllocatePoolWithTag(
                PagedPool,
                Capacity * sizeof(*Ranges),
                TAG_NTFS);
        if (!Ranges)
            return STATUS_INSUFFICIENT_RESOURCES;
    }
    Count = Capacity;

    KeEnterCriticalRegion();
    ReadOnly = NtfsVolumeIsReadOnly(VolCB->DiskVolume);
    if (ReadOnly)
        ExAcquireResourceSharedLite(NtfsGetMainResource(FileCB), TRUE);
    else
        ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);

    if (NtfsVolumeDismountStarted(VolCB))
        Status = STATUS_VOLUME_DISMOUNTED;
    else if (!ReadOnly)
    {
        IO_STATUS_BLOCK CacheStatus;

        if (CcIsFileCached(FileObject))
        {
            CcFlushCache(FileObject->SectionObjectPointer,
                         NULL,
                         0,
                         &CacheStatus);
            if (!NT_SUCCESS(CacheStatus.Status))
                Status = CacheStatus.Status;
        }
        if (NT_SUCCESS(Status))
            Status = NtfsPersistPendingSize(VolCB, FileCB, FALSE);
    }
    if (NT_SUCCESS(Status))
    {
        NtfsAcquireMetadata(VolCB);
        if (NtfsVolumeDismountStarted(VolCB))
            Status = STATUS_VOLUME_DISMOUNTED;
        else
            Status = NtfsFileRecordQueryAllocatedRanges(
                FileCB->FileRec,
                FileCB->RequestedType,
                FileCB->RequestedStream,
                (ULONGLONG)Query.FileOffset.QuadPart,
                (ULONGLONG)Query.Length.QuadPart,
                Ranges,
                &Count);
        NtfsReleaseMetadata(VolCB);
    }
    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    KeLeaveCriticalRegion();

    if (NT_SUCCESS(Status) ||
        Status == STATUS_BUFFER_OVERFLOW)
    {
        _SEH2_TRY
        {
            ULONG Index;

            for (Index = 0; Index < Count; Index++)
            {
                Output[Index].FileOffset.QuadPart =
                    (LONGLONG)Ranges[Index].FileOffset;
                Output[Index].Length.QuadPart =
                    (LONGLONG)Ranges[Index].Length;
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
            Count = 0;
        }
        _SEH2_END;
    }

    if (NT_SUCCESS(Status) ||
        Status == STATUS_BUFFER_OVERFLOW)
    {
        Irp->IoStatus.Information =
            Count * sizeof(FILE_ALLOCATED_RANGE_BUFFER);
    }
    if (Ranges)
        ExFreePoolWithTag(Ranges, TAG_NTFS);
    return Status;
}

static
NTSTATUS
NtfsGetRetrievalPointerBase(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpSp)
{
    PFileContextBlock FileCB = NtfsGetFileContext(IrpSp->FileObject);
    PVolumeContextBlock VolCB = VolumeDeviceObject->DeviceExtension;
    PRETRIEVAL_POINTER_BASE Output = Irp->AssociatedIrp.SystemBuffer;

    if (!FileCB || !FileCB->IsVolumeOpen || !VolCB || !VolCB->DiskVolume)
        return STATUS_INVALID_PARAMETER;
    if (!FileCB->ManageVolumeAccess)
        return STATUS_ACCESS_DENIED;
    if (VolCB->Dismounted)
        return STATUS_VOLUME_DISMOUNTED;
    if (IrpSp->Parameters.FileSystemControl.OutputBufferLength < sizeof(*Output))
        return STATUS_BUFFER_TOO_SMALL;
    if (!Output)
        return STATUS_INVALID_USER_BUFFER;

    Output->FileAreaOffset.QuadPart = 0;
    Irp->IoStatus.Information = sizeof(*Output);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsGetRetrievalPointers(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpSp)
{
    STARTING_VCN_INPUT_BUFFER Input = {0};
    PRETRIEVAL_POINTERS_BUFFER Output;
    PNtfsRetrievalExtent Extents = NULL;
    PFILE_OBJECT FileObject;
    PFileContextBlock FileCB;
    PVolumeContextBlock VolCB;
    AttributeType RequestedType;
    PWSTR RequestedStream;
    ULONGLONG ReturnedStartingVcn;
    ULONG InputLength;
    ULONG OutputLength;
    ULONG HeaderLength;
    ULONG Capacity;
    ULONG Count;
    NTSTATUS Status = STATUS_SUCCESS;

    Irp->IoStatus.Information = 0;
    FileObject = IrpSp->FileObject;
    FileCB = NtfsGetFileContext(FileObject);
    VolCB = (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    if (!FileObject || !FileCB || !FileCB->FileRec || !VolCB || !VolCB->DiskVolume)
        return STATUS_INVALID_PARAMETER;

    InputLength =
        IrpSp->Parameters.FileSystemControl.
            InputBufferLength;
    OutputLength =
        IrpSp->Parameters.FileSystemControl.
            OutputBufferLength;
    Output = (PRETRIEVAL_POINTERS_BUFFER)
        GetUserBuffer(Irp);
    if (InputLength <
            sizeof(STARTING_VCN_INPUT_BUFFER) ||
        !IrpSp->Parameters.FileSystemControl.
            Type3InputBuffer)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (OutputLength <
        sizeof(RETRIEVAL_POINTERS_BUFFER))
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
        {
            ProbeForRead(
                IrpSp->Parameters.FileSystemControl.
                    Type3InputBuffer,
                sizeof(STARTING_VCN_INPUT_BUFFER),
                sizeof(UCHAR));
            ProbeForWrite(Output,
                          OutputLength,
                          sizeof(UCHAR));
        }
        else if (!Output)
        {
            Status = STATUS_INVALID_PARAMETER;
        }

        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(
                &Input,
                IrpSp->Parameters.FileSystemControl.
                    Type3InputBuffer,
                sizeof(Input));
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    if (Input.StartingVcn.QuadPart < 0)
        return STATUS_INVALID_PARAMETER;

    HeaderLength = FIELD_OFFSET(
        RETRIEVAL_POINTERS_BUFFER,
        Extents);
    Capacity =
        (OutputLength - HeaderLength) /
        sizeof(Output->Extents[0]);
    Extents = (PNtfsRetrievalExtent)
        ExAllocatePoolWithTag(
            PagedPool,
            Capacity * sizeof(*Extents),
            TAG_NTFS);
    if (!Extents)
        return STATUS_INSUFFICIENT_RESOURCES;

    Count = Capacity;
    KeEnterCriticalRegion();
    ExAcquireResourceSharedLite(NtfsGetMainResource(FileCB), TRUE);
    NtfsAcquireMetadata(VolCB);
    Status = NtfsRefreshControlRecord(VolCB, FileCB);
    if (NT_SUCCESS(Status))
    {
        RequestedType = FileCB->RequestedType;
        RequestedStream = FileCB->RequestedStream;
        if ((NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY) && !RequestedStream)
        {
            RequestedType = TypeIndexAllocation;
            RequestedStream = L"$I30";
        }
        Status = NtfsFileRecordQueryRetrievalPointers(
            FileCB->FileRec,
            RequestedType,
            RequestedStream,
            (ULONGLONG)Input.StartingVcn.QuadPart,
            &ReturnedStartingVcn,
            Extents,
            &Count);
        if (Status == STATUS_NOT_FOUND && RequestedType == TypeIndexAllocation)
            Status = STATUS_END_OF_FILE;
    }
    NtfsReleaseMetadata(VolCB);
    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    KeLeaveCriticalRegion();

    if (NT_SUCCESS(Status) ||
        Status == STATUS_BUFFER_OVERFLOW)
    {
        ULONG Index;

        if (ReturnedStartingVcn > MAXLONGLONG)
        {
            Status = STATUS_FILE_TOO_LARGE;
            Count = 0;
            goto Done;
        }
        for (Index = 0; Index < Count; Index++)
        {
            if (Extents[Index].NextVcn >
                MAXLONGLONG)
            {
                Status = STATUS_FILE_TOO_LARGE;
                Count = 0;
                goto Done;
            }
        }

        _SEH2_TRY
        {
            Output->ExtentCount = Count;
            Output->StartingVcn.QuadPart =
                (LONGLONG)ReturnedStartingVcn;
            for (Index = 0; Index < Count; Index++)
            {
                Output->Extents[Index].
                    NextVcn.QuadPart =
                    (LONGLONG)
                        Extents[Index].NextVcn;
                Output->Extents[Index].
                    Lcn.QuadPart =
                    Extents[Index].Lcn;
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
            Count = 0;
        }
        _SEH2_END;
    }

Done:
    if (NT_SUCCESS(Status) ||
        Status == STATUS_BUFFER_OVERFLOW)
    {
        Irp->IoStatus.Information =
            HeaderLength +
            Count * sizeof(Output->Extents[0]);
    }
    ExFreePoolWithTag(Extents, TAG_NTFS);
    return Status;
}

static
NTSTATUS
NtfsGetVolumeBitmap(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpSp)
{
    STARTING_LCN_INPUT_BUFFER Input = {0};
    PVOLUME_BITMAP_BUFFER Output;
    PVolumeContextBlock VolCB;
    PUCHAR Bitmap = NULL;
    ULONGLONG ReturnedStartingLcn;
    ULONGLONG BitmapSize;
    ULONG InputLength;
    ULONG OutputLength;
    ULONG HeaderLength;
    ULONG Capacity;
    ULONG Length;
    NTSTATUS Status = STATUS_SUCCESS;

    Irp->IoStatus.Information = 0;
    VolCB = VolumeDeviceObject
        ? (PVolumeContextBlock)
            VolumeDeviceObject->DeviceExtension
        : NULL;
    if (!VolCB || !VolCB->DiskVolume ||
        !IrpSp->FileObject ||
        IrpSp->FileObject->FileName.Length != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    InputLength =
        IrpSp->Parameters.FileSystemControl.
            InputBufferLength;
    OutputLength =
        IrpSp->Parameters.FileSystemControl.
            OutputBufferLength;
    Output = (PVOLUME_BITMAP_BUFFER)
        GetUserBuffer(Irp);
    if (InputLength <
            sizeof(STARTING_LCN_INPUT_BUFFER) ||
        !IrpSp->Parameters.FileSystemControl.
            Type3InputBuffer)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (OutputLength < sizeof(VOLUME_BITMAP_BUFFER))
        return STATUS_BUFFER_TOO_SMALL;

    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
        {
            ProbeForRead(
                IrpSp->Parameters.FileSystemControl.
                    Type3InputBuffer,
                sizeof(STARTING_LCN_INPUT_BUFFER),
                sizeof(UCHAR));
            ProbeForWrite(Output,
                          OutputLength,
                          sizeof(UCHAR));
        }
        else if (!Output)
        {
            Status = STATUS_INVALID_PARAMETER;
        }

        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(
                &Input,
                IrpSp->Parameters.FileSystemControl.
                    Type3InputBuffer,
                sizeof(Input));
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    if (Input.StartingLcn.QuadPart < 0)
        return STATUS_INVALID_PARAMETER;

    HeaderLength = FIELD_OFFSET(
        VOLUME_BITMAP_BUFFER,
        Buffer);
    Capacity = OutputLength - HeaderLength;
    Bitmap = (PUCHAR)ExAllocatePoolWithTag(
        PagedPool,
        Capacity,
        TAG_NTFS);
    if (!Bitmap)
        return STATUS_INSUFFICIENT_RESOURCES;

    Length = Capacity;
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Status = NtfsIsVolumeMounted(VolumeDeviceObject, IrpSp);
    if (NT_SUCCESS(Status))
    {
        Status = NtfsVolumeReadBitmap(
            VolCB->DiskVolume,
            (ULONGLONG)Input.StartingLcn.QuadPart,
            &ReturnedStartingLcn,
            &BitmapSize,
            Bitmap,
            &Length);
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    if (NT_SUCCESS(Status) ||
        Status == STATUS_BUFFER_OVERFLOW)
    {
        _SEH2_TRY
        {
            Output->StartingLcn.QuadPart =
                (LONGLONG)ReturnedStartingLcn;
            Output->BitmapSize.QuadPart =
                (LONGLONG)BitmapSize;
            RtlCopyMemory(Output->Buffer,
                          Bitmap,
                          Length);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
            Length = 0;
        }
        _SEH2_END;
    }

    if (NT_SUCCESS(Status) ||
        Status == STATUS_BUFFER_OVERFLOW)
    {
        Irp->IoStatus.Information =
            HeaderLength + Length;
    }
    ExFreePoolWithTag(Bitmap, TAG_NTFS);
    return Status;
}

static
NTSTATUS
NtfsGetNtfsVolumeData(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpSp)
{
    PVolumeContextBlock VolCB;
    PNTFS_VOLUME_DATA_BUFFER Output;
    PNTFS_EXTENDED_VOLUME_DATA Extended;
    NtfsVolumeInformation Information;
    ULONG OutputLength;
    NTSTATUS Status;

    Irp->IoStatus.Information = 0;
    VolCB = VolumeDeviceObject
        ? (PVolumeContextBlock)
            VolumeDeviceObject->DeviceExtension
        : NULL;
    if (!VolCB || !VolCB->DiskVolume ||
        !IrpSp->FileObject)
    {
        return STATUS_INVALID_PARAMETER;
    }

    OutputLength =
        IrpSp->Parameters.FileSystemControl.
            OutputBufferLength;
    if (OutputLength <
        sizeof(NTFS_VOLUME_DATA_BUFFER))
    {
        return STATUS_BUFFER_TOO_SMALL;
    }
    Output = (PNTFS_VOLUME_DATA_BUFFER)
        Irp->AssociatedIrp.SystemBuffer;
    if (!Output)
        return STATUS_INVALID_USER_BUFFER;

    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Status = NtfsIsVolumeMounted(VolumeDeviceObject, IrpSp);
    if (NT_SUCCESS(Status))
        Status = NtfsVolumeQueryInformation(VolCB->DiskVolume, &Information);
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    if (!NT_SUCCESS(Status))
        return Status;
    if (Information.NumberSectors > MAXLONGLONG ||
        Information.TotalClusters > MAXLONGLONG ||
        Information.FreeClusters > MAXLONGLONG ||
        Information.TotalReserved > MAXLONGLONG ||
        Information.MftValidDataLength > MAXLONGLONG ||
        Information.MftStartLcn > MAXLONGLONG ||
        Information.Mft2StartLcn > MAXLONGLONG ||
        Information.MftZoneStart > MAXLONGLONG ||
        Information.MftZoneEnd > MAXLONGLONG)
    {
        return STATUS_FILE_TOO_LARGE;
    }

    RtlZeroMemory(Output, sizeof(*Output));
    Output->VolumeSerialNumber.QuadPart =
        (LONGLONG)Information.VolumeSerialNumber;
    Output->NumberSectors.QuadPart =
        (LONGLONG)Information.NumberSectors;
    Output->TotalClusters.QuadPart =
        (LONGLONG)Information.TotalClusters;
    Output->FreeClusters.QuadPart =
        (LONGLONG)Information.FreeClusters;
    Output->TotalReserved.QuadPart =
        (LONGLONG)Information.TotalReserved;
    Output->BytesPerSector =
        Information.BytesPerSector;
    Output->BytesPerCluster =
        Information.BytesPerCluster;
    Output->BytesPerFileRecordSegment =
        Information.BytesPerFileRecordSegment;
    Output->ClustersPerFileRecordSegment =
        Information.ClustersPerFileRecordSegment;
    Output->MftValidDataLength.QuadPart =
        (LONGLONG)Information.MftValidDataLength;
    Output->MftStartLcn.QuadPart =
        (LONGLONG)Information.MftStartLcn;
    Output->Mft2StartLcn.QuadPart =
        (LONGLONG)Information.Mft2StartLcn;
    Output->MftZoneStart.QuadPart =
        (LONGLONG)Information.MftZoneStart;
    Output->MftZoneEnd.QuadPart =
        (LONGLONG)Information.MftZoneEnd;
    Irp->IoStatus.Information = sizeof(*Output);

    if (OutputLength >=
        sizeof(*Output) + sizeof(*Extended))
    {
        Extended = (PNTFS_EXTENDED_VOLUME_DATA)
            ((PUCHAR)Output + sizeof(*Output));
        RtlZeroMemory(Extended, sizeof(*Extended));
        Extended->ByteCount = sizeof(*Extended);
        Extended->MajorVersion =
            Information.MajorVersion;
        Extended->MinorVersion =
            Information.MinorVersion;
        /* TODO: BytesPerPhysicalSector, the LFS version and the trim limits are not reported; they stay zero */
        Irp->IoStatus.Information +=
            sizeof(*Extended);
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsGetNtfsFileRecord(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpSp)
{
    NTFS_FILE_RECORD_INPUT_BUFFER Input;
    PNTFS_FILE_RECORD_OUTPUT_BUFFER Output;
    PVolumeContextBlock VolCB;
    PNtfsMasterFileTable Mft;
    ULONGLONG ReturnedFileReference;
    ULONG InputLength;
    ULONG OutputLength;
    ULONG HeaderLength;
    ULONG RecordLength;
    NTSTATUS Status;

    Irp->IoStatus.Information = 0;
    VolCB = VolumeDeviceObject
        ? (PVolumeContextBlock)
            VolumeDeviceObject->DeviceExtension
        : NULL;
    if (!VolCB || !VolCB->DiskVolume ||
        !IrpSp->FileObject ||
        IrpSp->FileObject->FileName.Length != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    InputLength =
        IrpSp->Parameters.FileSystemControl.
            InputBufferLength;
    OutputLength =
        IrpSp->Parameters.FileSystemControl.
            OutputBufferLength;
    Output = (PNTFS_FILE_RECORD_OUTPUT_BUFFER)
        Irp->AssociatedIrp.SystemBuffer;
    if (InputLength < sizeof(Input))
        return STATUS_INVALID_PARAMETER;
    if (!Output)
        return STATUS_INVALID_USER_BUFFER;

    RtlCopyMemory(&Input, Output, sizeof(Input));
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Status = NtfsIsVolumeMounted(VolumeDeviceObject, IrpSp);
    if (!NT_SUCCESS(Status))
        goto Done;
    Mft = NtfsVolumeGetMft(VolCB->DiskVolume);
    if (!Mft)
    {
        Status = STATUS_INVALID_DEVICE_STATE;
        goto Done;
    }

    RecordLength = 0;
    Status = NtfsMasterFileTableReadFileRecord(
        Mft,
        (ULONGLONG)Input.FileReferenceNumber.QuadPart,
        &ReturnedFileReference,
        NULL,
        &RecordLength);
    if (Status != STATUS_BUFFER_TOO_SMALL)
        goto Done;

    HeaderLength = FIELD_OFFSET(
        NTFS_FILE_RECORD_OUTPUT_BUFFER,
        FileRecordBuffer);
    if (OutputLength < HeaderLength ||
        RecordLength > OutputLength - HeaderLength)
    {
        goto Done;
    }

    Status = NtfsMasterFileTableReadFileRecord(
        Mft,
        (ULONGLONG)Input.FileReferenceNumber.QuadPart,
        &ReturnedFileReference,
        Output->FileRecordBuffer,
        &RecordLength);
    if (!NT_SUCCESS(Status))
        goto Done;

    Output->FileReferenceNumber.QuadPart =
        (LONGLONG)ReturnedFileReference;
    Output->FileRecordLength = RecordLength;
    Irp->IoStatus.Information =
        HeaderLength + RecordLength;

Done:
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    return Status;
}

/*
 * A stream grown through the cache keeps its size in memory until cleanup.
 * One of its open files carries the record the size goes to; the reference
 * on that file object keeps the file context alive without the link lock.
 */
static
NTSTATUS
NtfsPersistStreamSize(
    _In_ PVolumeContextBlock VolCB,
    _In_ PStreamContextBlock StreamCB)
{
    PFILE_OBJECT FileObject = NULL;
    PFileContextBlock FileCB;
    PLIST_ENTRY Entry;
    BOOLEAN Acquired;
    BOOLEAN Locked;
    BOOLEAN OnlyDeleting;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&StreamCB->MainResource, TRUE);
    Acquired = NtfsAcquireMetadataSharedUnlessHeld(VolCB);
    Locked = NtfsLockOpenLinks(VolCB);
    OnlyDeleting = !IsListEmpty(&StreamCB->NativeScb.CcbList);
    for (Entry = StreamCB->NativeScb.CcbList.Flink;
         Entry != &StreamCB->NativeScb.CcbList;
         Entry = Entry->Flink)
    {
        PNTFS_NATIVE_CCB Ccb = CONTAINING_RECORD(Entry, NTFS_NATIVE_CCB, StreamEntry);
        PFileContextBlock Candidate = CONTAINING_RECORD(Ccb, FileContextBlock, NativeCcb);

        if (Candidate->DeletePending || (Candidate->CreateOptions & FILE_DELETE_ON_CLOSE))
            continue;
        OnlyDeleting = FALSE;
        if (!Ccb->FileObject || !(ReadULongAcquire(&Ccb->FileObject->Flags) & FO_HANDLE_CREATED))
            continue;
        if (ObReferenceObjectSafeWithTag(Ccb->FileObject, TAG_NTFS))
        {
            FileObject = Ccb->FileObject;
            break;
        }
    }
    NtfsUnlockOpenLinks(VolCB, Locked);
    if (Acquired)
        NtfsReleaseMetadataShared(VolCB);

    /* TODO: a stream whose size stayed pending after its last cleanup failed to persist it has no open file to carry it */
    if (FileObject)
    {
        FileCB = FileObject->FsContext2;
        ASSERT(FileCB != NULL);
        ASSERT(FileCB->StreamCB == StreamCB);
        if (!StreamCB->Deleted)
            Status = NtfsPersistPendingSize(VolCB, FileCB, FALSE);
    }
    else if (StreamCB->SizePending && !StreamCB->Deleted && !StreamCB->DeletePending && !OnlyDeleting)
    {
        Status = STATUS_DEVICE_BUSY;
    }
    ExReleaseResourceLite(&StreamCB->MainResource);
    KeLeaveCriticalRegion();
    if (FileObject)
        ObDereferenceObjectWithTag(FileObject, TAG_NTFS);
    return Status;
}

NTSTATUS
NtfsFlushVolume(
    _In_ PVolumeContextBlock VolCB,
    _In_ BOOLEAN Purge)
{
    PStreamContextBlock *Streams = NULL;
    PLIST_ENTRY Entry;
    ULONG Bucket;
    SIZE_T Capacity = 0;
    SIZE_T StreamCount;
    SIZE_T Index;
    NTSTATUS Status = STATUS_SUCCESS;
    NTSTATUS DiskStatus;

    if (ReadBooleanAcquire(&VolCB->DeviceRemoved))
        return STATUS_VOLUME_DISMOUNTED;

    for (;;)
    {
        StreamCount = 0;
        NtfsLockAllStreamBuckets(VolCB);
        for (Bucket = 0; Bucket < NTFS_STREAM_HASH_BUCKETS; Bucket++)
        {
            for (Entry = VolCB->StreamHash[Bucket].Flink;
                 Entry != &VolCB->StreamHash[Bucket];
                 Entry = Entry->Flink)
            {
                if (StreamCount < Capacity)
                    Streams[StreamCount] = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);
                StreamCount++;
            }
        }
        if (StreamCount <= Capacity)
        {
            for (Index = 0; Index < StreamCount; Index++)
            {
                ASSERT(Streams[Index]->ReferenceCount > 0);
                Streams[Index]->ReferenceCount++;
            }
            NtfsUnlockAllStreamBuckets(VolCB);
            break;
        }
        NtfsUnlockAllStreamBuckets(VolCB);
        if (Streams)
            ExFreePoolWithTag(Streams, TAG_NTFS);
        Capacity = max(StreamCount, Capacity * 2);
        if (Capacity > MAXSIZE_T / sizeof(*Streams))
            return STATUS_INSUFFICIENT_RESOURCES;
        Streams = ExAllocatePoolWithTag(PagedPool, Capacity * sizeof(*Streams), TAG_NTFS);
        if (!Streams)
            return STATUS_INSUFFICIENT_RESOURCES;
    }

    for (Index = 0; Index < StreamCount; Index++)
    {
        PStreamContextBlock Stream = Streams[Index];
        IO_STATUS_BLOCK IoStatus;
        NTSTATUS StreamStatus = STATUS_SUCCESS;

        if (ReadBooleanAcquire(&VolCB->DeviceRemoved))
            break;

        /* The size goes first: data flushed past a size still in memory is written beyond the recorded file */
        if (ReadBooleanAcquire(&Stream->SizePending))
            StreamStatus = NtfsPersistStreamSize(VolCB, Stream);

        if (Purge)
        {
            KeEnterCriticalRegion();
            ExAcquireResourceExclusiveLite(&Stream->MainResource, TRUE);
        }

        if (!ReadBooleanAcquire(&VolCB->DeviceRemoved))
        {
            CcFlushCache(&Stream->SectionObjectPointers, NULL, 0, &IoStatus);
            if (NT_SUCCESS(StreamStatus))
                StreamStatus = IoStatus.Status;
            if (Purge && NT_SUCCESS(StreamStatus) && !ReadBooleanAcquire(&VolCB->DeviceRemoved))
            {
                ASSERT(ExIsResourceAcquiredExclusiveLite(&Stream->MainResource));
                if (!CcPurgeCacheSection(&Stream->SectionObjectPointers, NULL, 0, UNINITIALIZE_CACHE_MAPS))
                    StreamStatus = STATUS_USER_MAPPED_FILE;
            }
        }

        if (Purge)
        {
            ExReleaseResourceLite(&Stream->MainResource);
            KeLeaveCriticalRegion();
        }
        if (!NT_SUCCESS(StreamStatus) && NT_SUCCESS(Status))
            Status = StreamStatus;
        NtfsDereferenceStreamContext(VolCB, Stream);
    }

    for (; Index < StreamCount; Index++)
        NtfsDereferenceStreamContext(VolCB, Streams[Index]);
    if (Streams)
        ExFreePoolWithTag(Streams, TAG_NTFS);

    if (ReadBooleanAcquire(&VolCB->DeviceRemoved))
        return NT_SUCCESS(Status) ? STATUS_VOLUME_DISMOUNTED : Status;
    DiskStatus = NtfsDiskFlushVolumeKm(VolCB->StorageDevice);
    if (!NT_SUCCESS(DiskStatus) && NT_SUCCESS(Status))
        Status = DiskStatus;
    return Status;
}

static
NTSTATUS
NtfsDismountVolume(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _In_ PIO_STACK_LOCATION IrpSp)
{
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PFileContextBlock FileCB = NtfsGetFileContext(FileObject);
    PVolumeContextBlock VolCB =
        (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    PVPB NewVpb = NULL;
    KIRQL OldIrql;
    NTSTATUS Status;

    if (!FileCB || !FileCB->IsVolumeOpen)
        return STATUS_INVALID_PARAMETER;

    ExAcquireFastMutex(&VolCB->VolumeStateMutex);
    if (VolCB->Dismounted || FileCB->VolumeUnlocked)
        Status = STATUS_VOLUME_DISMOUNTED;
    else if (VolCB->Dismounting)
        Status = STATUS_DEVICE_BUSY;
    else
    {
        ASSERT(!VolCB->DismountVpb);
        NewVpb = ExAllocatePoolZero(NonPagedPoolNx, sizeof(VPB), TAG_NTFS);
        if (!NewVpb)
            Status = STATUS_INSUFFICIENT_RESOURCES;
        else
        {
            WriteBooleanRelease(&VolCB->Dismounting, TRUE);
            Status = STATUS_SUCCESS;
        }
    }
    ExReleaseFastMutex(&VolCB->VolumeStateMutex);
    if (!NT_SUCCESS(Status))
        return Status;

    ExWaitForRundownProtectionRelease(&VolCB->FileWrites);
    FsRtlNotifyVolumeEvent(FileObject,
                           FSRTL_VOLUME_DISMOUNT);

    /*
     * Drain metadata operations that crossed the state check before the
     * dismount flag was published. Cached paging writes remain able to run
     * while CcFlushCache below commits them.
     */
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();

    Status = NtfsFlushVolume(VolCB, TRUE);

    if (NT_SUCCESS(Status))
    {
        ExWaitForRundownProtectionRelease(&VolCB->PagingWrites);
        Status = ReadBooleanAcquire(&VolCB->DeviceRemoved)
                     ? STATUS_VOLUME_DISMOUNTED
                     : NtfsDiskFlushVolumeKm(VolCB->StorageDevice);
        if (NT_SUCCESS(Status))
        {
            ASSERT(VolCB->StorageDevice != NULL);
            Status = ReadBooleanAcquire(&VolCB->DeviceRemoved)
                         ? STATUS_VOLUME_DISMOUNTED
                         : NtfsDiskFlushMediaKm(VolCB->StorageDevice);
            if (Status == STATUS_INVALID_DEVICE_REQUEST)
                Status = STATUS_SUCCESS;
        }
        if (!NT_SUCCESS(Status))
            ExReInitializeRundownProtection(&VolCB->PagingWrites);
    }
    if (!NT_SUCCESS(Status))
        ExReInitializeRundownProtection(&VolCB->FileWrites);

    ExAcquireFastMutex(&VolCB->VolumeStateMutex);
    if (NT_SUCCESS(Status) && VolCB->DeviceRemoved)
        Status = STATUS_VOLUME_DISMOUNTED;
    if (NT_SUCCESS(Status))
    {
        ASSERT(NewVpb != NULL);
        if (!FileCB->CleanupComplete && !FileCB->VolumeUnlocked)
        {
            VolCB->DismountVpb = NewVpb;
            NewVpb = NULL;
            FileCB->DismountedVolume = TRUE;
            IoAcquireVpbSpinLock(&OldIrql);
            VolumeDeviceObject->Vpb->Flags |= VPB_DIRECT_WRITES_ALLOWED;
            IoReleaseVpbSpinLock(OldIrql);
        }
        WriteBooleanRelease(&VolCB->Dismounted, TRUE);
    }
    WriteBooleanRelease(&VolCB->Dismounting, FALSE);
    ExReleaseFastMutex(&VolCB->VolumeStateMutex);

    if (NT_SUCCESS(Status))
    {
        NtfsUsnDismountVolume(VolCB);
        if (NewVpb)
        {
            NtfsCompleteDismount(VolumeDeviceObject, NewVpb);
            NtfsReleaseDismountedVolume(VolumeDeviceObject);
        }
    }
    else
    {
        ExFreePoolWithTag(NewVpb, TAG_NTFS);
        FsRtlNotifyVolumeEvent(
            FileObject,
            FSRTL_VOLUME_DISMOUNT_FAILED);
    }
    return Status;
}

typedef struct _NTFS_EXTEND_IO
{
    PDEVICE_OBJECT StorageDevice;
    ULONG SectorBytes;
    NTSTATUS Status;
} NTFS_EXTEND_IO, *PNTFS_EXTEND_IO;

static
int
NtfsExtendRead(void* Context, uint64_t Offset, uint32_t Length, void* Buffer)
{
    PNTFS_EXTEND_IO Io = (PNTFS_EXTEND_IO)Context;

    Io->Status = NtfsDiskReadKm(Io->StorageDevice,
                                Io->SectorBytes,
                                Offset,
                                Length,
                                Buffer);
    return NT_SUCCESS(Io->Status);
}

static
int
NtfsExtendWrite(void* Context, uint64_t Offset, uint32_t Length, const void* Buffer)
{
    PNTFS_EXTEND_IO Io = (PNTFS_EXTEND_IO)Context;

    Io->Status = NtfsDiskWriteKm(Io->StorageDevice,
                                 Io->SectorBytes,
                                 Offset,
                                 Length,
                                 Buffer);
    return NT_SUCCESS(Io->Status);
}

static
NTSTATUS
NtfsExtendVolume(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpSp)
{
    PFileContextBlock FileCB = NtfsGetFileContext(IrpSp->FileObject);
    PVolumeContextBlock VolCB =
        (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    GET_LENGTH_INFORMATION PartitionLength;
    NTFS_EXTEND_IO Io;
    EXPAND_DEVICE Device;
    ULONGLONG PartitionSectors;
    LONGLONG NewSectors;
    PVOID Workspace;
    ULONG Size;
    NTSTATUS Status;

    if (!FileCB || !FileCB->IsVolumeOpen || !VolCB || !VolCB->DiskVolume)
        return STATUS_INVALID_PARAMETER;
    if (IrpSp->Parameters.FileSystemControl.InputBufferLength < sizeof(NewSectors) ||
        !Irp->AssociatedIrp.SystemBuffer)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (VolCB->Dismounted)
        return STATUS_VOLUME_DISMOUNTED;
    if (NtfsVolumeIsReadOnly(VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;

    RtlCopyMemory(&NewSectors, Irp->AssociatedIrp.SystemBuffer, sizeof(NewSectors));

    Size = sizeof(PartitionLength);
    Status = DeviceIoControl(VolCB->StorageDevice,
                             IOCTL_DISK_GET_LENGTH_INFO,
                             NULL,
                             0,
                             &PartitionLength,
                             &Size,
                             TRUE);
    if (!NT_SUCCESS(Status))
        return Status;

    Io.StorageDevice = VolCB->StorageDevice;
    Io.SectorBytes = NtfsVolumeGetBytesPerSector(VolCB->DiskVolume);
    Io.Status = STATUS_SUCCESS;

    PartitionSectors = (ULONGLONG)PartitionLength.Length.QuadPart / Io.SectorBytes;
    if (NewSectors <= 0 || (ULONGLONG)NewSectors > PartitionSectors)
        return STATUS_INVALID_PARAMETER;
    NewSectors--;

    Workspace = ExAllocatePoolWithTag(NonPagedPoolNx, EXPAND_WORKSPACE_BYTES, TAG_NTFS);
    if (!Workspace)
        return STATUS_INSUFFICIENT_RESOURCES;

    Device.Context = &Io;
    Device.Read = NtfsExtendRead;
    Device.Write = NtfsExtendWrite;
    Device.Log = NULL;
    Device.DiskSize = (uint64_t)PartitionLength.Length.QuadPart;
    Device.SectorSize = Io.SectorBytes;

    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    switch (ExpandGrowVolume(&Device, 0, (uint64_t)NewSectors, Workspace))
    {
        case EXPAND_OK:
            Status = NtfsVolumeReloadSize(VolCB->DiskVolume);
            break;

        case EXPAND_IO_ERROR:
            Status = Io.Status;
            break;

        case EXPAND_NOTHING_TO_DO:
            Status = STATUS_SUCCESS;
            break;

        case EXPAND_BAD_PARAMETER:
            Status = STATUS_INVALID_PARAMETER;
            break;

        case EXPAND_NO_ROOM:
            Status = STATUS_DISK_FULL;
            break;

        default:
            Status = STATUS_FILE_CORRUPT_ERROR;
            break;
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();

    ExFreePoolWithTag(Workspace, TAG_NTFS);

    if (NT_SUCCESS(Status))
        Status = NtfsDiskFlushVolumeKm(VolCB->StorageDevice);
    return Status;
}

static
NTSTATUS
NtfsIsVolumeDirty(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpSp)
{
    PFileContextBlock FileCB = NtfsGetFileContext(IrpSp->FileObject);
    PVolumeContextBlock VolCB =
        (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    USHORT Flags = 0;
    ULONG Result = 0;
    NTSTATUS Status;

    Irp->IoStatus.Information = 0;
    if (!FileCB || !FileCB->IsVolumeOpen || !VolCB || !VolCB->DiskVolume)
        return STATUS_INVALID_PARAMETER;
    if (IrpSp->Parameters.FileSystemControl.OutputBufferLength < sizeof(ULONG) ||
        !Irp->AssociatedIrp.SystemBuffer)
    {
        return STATUS_INVALID_USER_BUFFER;
    }
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Status = NtfsIsVolumeMounted(VolumeDeviceObject, IrpSp);
    if (NT_SUCCESS(Status))
        Status = NtfsVolumeQueryFlags(VolCB->DiskVolume, &Flags);
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    if (!NT_SUCCESS(Status))
        return Status;

    if (Flags & VOL_DIRTY)
        Result |= VOLUME_IS_DIRTY;
    if (Flags & VOL_UPGRADE_ON_MNT)
        Result |= VOLUME_UPGRADE_SCHEDULED;
    *(PULONG)Irp->AssociatedIrp.SystemBuffer = Result;
    Irp->IoStatus.Information = sizeof(ULONG);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsMarkVolumeDirty(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _In_ PIO_STACK_LOCATION IrpSp)
{
    PFileContextBlock FileCB = NtfsGetFileContext(IrpSp->FileObject);
    PVolumeContextBlock VolCB =
        (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    NTSTATUS Status;

    if (!FileCB || !FileCB->IsVolumeOpen || !VolCB || !VolCB->DiskVolume)
        return STATUS_INVALID_PARAMETER;

    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Status = NtfsVolumeChangeStatus(VolCB, IrpSp->FileObject);
    if (NT_SUCCESS(Status))
        Status = NtfsVolumeSetFlags(VolCB->DiskVolume, VOL_DIRTY | VOL_FULL_CHKDSK, 0);
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    return Status;
}

static
NTSTATUS
NtfsShrinkVolume(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpSp)
{
    PFileContextBlock FileCB = NtfsGetFileContext(IrpSp->FileObject);
    PVolumeContextBlock VolCB =
        (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    SHRINK_VOLUME_INFORMATION Request;
    GET_LENGTH_INFORMATION PartitionLength;
    NTFS_EXTEND_IO Io;
    EXPAND_DEVICE Device;
    ULONGLONG Clusters;
    ULONGLONG NewClusters;
    ULONG SectorsPerCluster;
    BOOLEAN Free;
    PVOID Workspace;
    ULONG Size;
    NTSTATUS Status;

    if (!FileCB || !FileCB->IsVolumeOpen || !VolCB || !VolCB->DiskVolume)
        return STATUS_INVALID_PARAMETER;
    if (IrpSp->Parameters.FileSystemControl.InputBufferLength < sizeof(Request) ||
        !Irp->AssociatedIrp.SystemBuffer)
    {
        return STATUS_INVALID_PARAMETER;
    }
    RtlCopyMemory(&Request, Irp->AssociatedIrp.SystemBuffer, sizeof(Request));
    if (Request.Flags != 0)
        return STATUS_INVALID_PARAMETER;

    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Status = NtfsVolumeChangeStatus(VolCB, IrpSp->FileObject);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (NtfsVolumeIsReadOnly(VolCB->DiskVolume))
    {
        Status = STATUS_MEDIA_WRITE_PROTECTED;
        goto Done;
    }

    SectorsPerCluster = NtfsVolumeGetSectorsPerCluster(VolCB->DiskVolume);
    if (SectorsPerCluster == 0)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    Clusters = NtfsVolumeGetClustersInVolume(VolCB->DiskVolume);
    switch (Request.ShrinkRequestType)
    {
        case ShrinkPrepare:
            if (VolCB->ShrinkOwner && VolCB->ShrinkOwner != IrpSp->FileObject)
            {
                Status = STATUS_DEVICE_BUSY;
                break;
            }
            if (Request.NewNumberOfSectors <= 0)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            NewClusters = ((ULONGLONG)Request.NewNumberOfSectors - 1) / SectorsPerCluster;
            if (NewClusters == 0 || NewClusters >= Clusters)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            VolCB->ShrinkOwner = IrpSp->FileObject;
            VolCB->ShrinkVolumeSectors = (ULONGLONG)Request.NewNumberOfSectors - 1;
            NtfsVolumeSetAllocationLimit(VolCB->DiskVolume, NewClusters);
            Status = STATUS_SUCCESS;
            break;

        case ShrinkCommit:
            if (!VolCB->ShrinkOwner || VolCB->ShrinkOwner != IrpSp->FileObject)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            NewClusters = VolCB->ShrinkVolumeSectors / SectorsPerCluster;
            Status = NtfsVolumeAreClustersFree(VolCB->DiskVolume,
                                               NewClusters,
                                               Clusters,
                                               &Free);
            if (!NT_SUCCESS(Status))
                break;
            if (!Free)
            {
                Status = STATUS_ALREADY_COMMITTED;
                break;
            }

            Size = sizeof(PartitionLength);
            Status = DeviceIoControl(VolCB->StorageDevice,
                                     IOCTL_DISK_GET_LENGTH_INFO,
                                     NULL,
                                     0,
                                     &PartitionLength,
                                     &Size,
                                     TRUE);
            if (!NT_SUCCESS(Status))
                break;

            Workspace = ExAllocatePoolWithTag(NonPagedPoolNx, EXPAND_WORKSPACE_BYTES, TAG_NTFS);
            if (!Workspace)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                break;
            }

            Io.StorageDevice = VolCB->StorageDevice;
            Io.SectorBytes = NtfsVolumeGetBytesPerSector(VolCB->DiskVolume);
            Io.Status = STATUS_SUCCESS;
            Device.Context = &Io;
            Device.Read = NtfsExtendRead;
            Device.Write = NtfsExtendWrite;
            Device.Log = NULL;
            Device.DiskSize = (uint64_t)PartitionLength.Length.QuadPart;
            Device.SectorSize = Io.SectorBytes;

            switch (ExpandShrinkVolume(&Device, 0, VolCB->ShrinkVolumeSectors, Workspace))
            {
                case EXPAND_OK:
                    Status = NtfsVolumeReloadSize(VolCB->DiskVolume);
                    break;

                case EXPAND_IO_ERROR:
                    Status = Io.Status;
                    break;

                case EXPAND_BAD_PARAMETER:
                    Status = STATUS_INVALID_PARAMETER;
                    break;

                case EXPAND_NO_ROOM:
                    Status = STATUS_ALREADY_COMMITTED;
                    break;

                default:
                    Status = STATUS_FILE_CORRUPT_ERROR;
                    break;
            }
            ExFreePoolWithTag(Workspace, TAG_NTFS);
            if (NT_SUCCESS(Status))
            {
                VolCB->ShrinkOwner = NULL;
                VolCB->ShrinkVolumeSectors = 0;
                NtfsVolumeSetAllocationLimit(VolCB->DiskVolume, 0);
            }
            break;

        case ShrinkAbort:
            if (!VolCB->ShrinkOwner || VolCB->ShrinkOwner != IrpSp->FileObject)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            VolCB->ShrinkOwner = NULL;
            VolCB->ShrinkVolumeSectors = 0;
            NtfsVolumeSetAllocationLimit(VolCB->DiskVolume, 0);
            Status = STATUS_SUCCESS;
            break;

        default:
            Status = STATUS_INVALID_PARAMETER;
            break;
    }

Done:
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();

    if (NT_SUCCESS(Status) && Request.ShrinkRequestType == ShrinkCommit)
        Status = NtfsDiskFlushVolumeKm(VolCB->StorageDevice);
    return Status;
}

VOID
NtfsCancelShrink(
    _In_ PVolumeContextBlock VolCB,
    _In_ PFILE_OBJECT FileObject)
{
    if (!VolCB || !FileObject)
        return;

    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    if (VolCB->ShrinkOwner == FileObject)
    {
        VolCB->ShrinkOwner = NULL;
        VolCB->ShrinkVolumeSectors = 0;
        if (VolCB->DiskVolume)
            NtfsVolumeSetAllocationLimit(VolCB->DiskVolume, 0);
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
}

static
BOOLEAN
NtfsIs32bitCaller(
    _In_ PIRP Irp)
{
#if defined(_WIN64)
    return IoIs32bitProcess(Irp);
#else
    UNREFERENCED_PARAMETER(Irp);
    return FALSE;
#endif
}

static
NTSTATUS
NtfsMoveFile(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpSp)
{
    PFileContextBlock VolumeCB = NtfsGetFileContext(IrpSp->FileObject);
    PVolumeContextBlock VolCB =
        (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    PFILE_OBJECT TargetObject = NULL;
    PFileContextBlock FileCB;
    AttributeType RequestedType;
    PWSTR RequestedStream;
    MOVE_FILE_DATA Input;
    HANDLE FileHandle;
    LARGE_INTEGER StartingVcn;
    LARGE_INTEGER StartingLcn;
    ULONG ClusterCount;
    ULONG InputLength;
    BOOLEAN IsDirectory;
    NTSTATUS Status;

    if (!VolumeCB || !VolCB || !VolCB->DiskVolume || !Irp->AssociatedIrp.SystemBuffer)
        return STATUS_INVALID_PARAMETER;
    if (!VolumeCB->IsVolumeOpen)
        return STATUS_ACCESS_DENIED;

    InputLength = IrpSp->Parameters.FileSystemControl.InputBufferLength;
    if (InputLength < sizeof(Input))
        return STATUS_BUFFER_TOO_SMALL;

    RtlCopyMemory(&Input, Irp->AssociatedIrp.SystemBuffer, sizeof(Input));
    FileHandle = Input.FileHandle;
    if (NtfsIs32bitCaller(Irp))
        FileHandle = (HANDLE)(LONG_PTR)(LONG)(ULONG_PTR)FileHandle;
    StartingVcn = Input.StartingVcn;
    StartingLcn = Input.StartingLcn;
    ClusterCount = Input.ClusterCount;

    if (VolCB->Dismounted)
        return STATUS_VOLUME_DISMOUNTED;
    if (NtfsVolumeIsReadOnly(VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;
    if (StartingVcn.QuadPart < 0 ||
        StartingLcn.QuadPart < 0 ||
        (ULONGLONG)StartingLcn.QuadPart >=
            NtfsVolumeGetClustersInVolume(VolCB->DiskVolume))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = ObReferenceObjectByHandle(FileHandle,
                                       0,
                                       *IoFileObjectType,
                                       Irp->RequestorMode,
                                       (PVOID*)&TargetObject,
                                       NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    FileCB = NtfsGetFileContext(TargetObject);
    if (!VolumeDeviceObject->Vpb ||
        (TargetObject->Vpb
             ? TargetObject->Vpb
             : (TargetObject->DeviceObject
                    ? TargetObject->DeviceObject->Vpb
                    : NULL)) != VolumeDeviceObject->Vpb ||
        !FileCB || FileCB->IsVolumeOpen || !FileCB->FileRec)
    {
        ObDereferenceObject(TargetObject);
        return STATUS_INVALID_PARAMETER;
    }

    IsDirectory = !!(NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY);
    RequestedType = FileCB->RequestedType;
    RequestedStream = FileCB->RequestedStream;
    if (IsDirectory && !RequestedStream)
    {
        RequestedType = TypeIndexAllocation;
        RequestedStream = L"$I30";
    }

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
    ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(FileCB), TRUE);
    NtfsAcquireMetadata(VolCB);
    Status = NtfsRefreshDirectoryRecord(VolCB, FileCB);
    if (NT_SUCCESS(Status))
    {
        if (IsDirectory || NtfsFileRecordGetNumber(FileCB->FileRec) <= NTFS_LAST_RESERVED_FILE_RECORD)
            ++VolCB->MetadataMoveGeneration;
        Status = NtfsFileRecordMoveClusters(FileCB->FileRec,
                                            RequestedType,
                                            RequestedStream,
                                            (ULONGLONG)StartingVcn.QuadPart,
                                            (ULONGLONG)StartingLcn.QuadPart,
                                            ClusterCount);
    }
    if (NT_SUCCESS(Status) && IsDirectory)
        InterlockedIncrement(&VolCB->DirGeneration);
    NtfsReleaseMetadata(VolCB);
    ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB));
    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    KeLeaveCriticalRegion();

    ObDereferenceObject(TargetObject);
    if (NT_SUCCESS(Status))
        Status = NtfsDiskFlushVolumeKm(VolCB->StorageDevice);
    return Status;
}

static
NTSTATUS
NtfsOplockRequest(
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpSp)
{
    ULONG FsControlCode = IrpSp->Parameters.FileSystemControl.FsControlCode;
    PFileContextBlock FileCB = NtfsGetFileContext(IrpSp->FileObject);
    PStreamContextBlock StreamCB;
    BOOLEAN Request;
    ULONG OpenCount = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (!FileCB || FileCB->IsVolumeOpen || !FileCB->StreamCB || !FileCB->FileRec ||
        IrpSp->FileObject->FsContext != FileCB->StreamCB ||
        FileCB->RequestedType != TypeData ||
        (NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY))
    {
        /* TODO: grant read and read-handle oplocks on directories */
        Status = STATUS_INVALID_PARAMETER;
    }
    else if (FsControlCode == FSCTL_REQUEST_OPLOCK &&
             (IrpSp->Parameters.FileSystemControl.InputBufferLength < sizeof(REQUEST_OPLOCK_INPUT_BUFFER) ||
              IrpSp->Parameters.FileSystemControl.OutputBufferLength < sizeof(REQUEST_OPLOCK_OUTPUT_BUFFER)))
    {
        Status = STATUS_BUFFER_TOO_SMALL;
    }
    else
    {
        StreamCB = FileCB->StreamCB;
        Request = FsControlCode == FSCTL_REQUEST_OPLOCK_LEVEL_1 ||
                  FsControlCode == FSCTL_REQUEST_BATCH_OPLOCK ||
                  FsControlCode == FSCTL_REQUEST_FILTER_OPLOCK ||
                  FsControlCode == FSCTL_REQUEST_OPLOCK_LEVEL_2 ||
                  (FsControlCode == FSCTL_REQUEST_OPLOCK &&
                   (((PREQUEST_OPLOCK_INPUT_BUFFER)Irp->AssociatedIrp.SystemBuffer)->Flags &
                    REQUEST_OPLOCK_INPUT_FLAG_REQUEST));

        KeEnterCriticalRegion();
        if (Request)
            ExAcquireResourceExclusiveLite(&StreamCB->MainResource, TRUE);
        else
            ExAcquireResourceSharedLite(&StreamCB->MainResource, TRUE);

        if (Request)
        {
            if (FsRtlOplockIsSharedRequest(Irp))
                OpenCount = !FsRtlCheckLockForOplockRequest(&StreamCB->FileLock,
                                                            &StreamCB->CommonFCBHeader.AllocationSize);
            else
                OpenCount = (ULONG)ReadAcquire(&StreamCB->UncleanCount);
        }

        if (Request && (StreamCB->DeletePending || FileCB->DeletePending))
        {
            Status = STATUS_DELETE_PENDING;
        }
        else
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
VOID
NtfsPostFsctlUsnChange(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                       _In_ PIO_STACK_LOCATION IrpSp)
{
    PFileContextBlock FileCB = NtfsGetFileContext(IrpSp->FileObject);
    ULONG Reason;

    switch (IrpSp->Parameters.FileSystemControl.FsControlCode)
    {
        case FSCTL_SET_REPARSE_POINT:
        case FSCTL_DELETE_REPARSE_POINT:
            Reason = USN_REASON_REPARSE_POINT_CHANGE;
            break;
        case FSCTL_SET_OBJECT_ID:
        case FSCTL_SET_OBJECT_ID_EXTENDED:
        case FSCTL_DELETE_OBJECT_ID:
            Reason = USN_REASON_OBJECT_ID_CHANGE;
            break;
        case FSCTL_SET_COMPRESSION:
            Reason = USN_REASON_COMPRESSION_CHANGE;
            break;
        case FSCTL_SET_SPARSE:
            Reason = USN_REASON_BASIC_INFO_CHANGE;
            break;
        default:
            return;
    }
    if (VolumeDeviceObject != NtfsDiskFileSystemDeviceObject && FileCB)
        NtfsUsnPostChange((PVolumeContextBlock)VolumeDeviceObject->DeviceExtension, FileCB, Reason, NULL);
}

/* INCOMPLETE */
_Function_class_(IRP_MJ_FILE_SYSTEM_CONTROL)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdFileSystemControl(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                         _Inout_ PIRP Irp)
{
    /* Overview:
     * Handles FSCTL requests.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-file-system-control
     */
    NTSTATUS Status;
    BOOLEAN TopLevel;

    PAGED_CODE();
    FsRtlEnterFileSystem();
    TopLevel = NtfsIsIrpTopLevel(Irp);
    /* SEH TRY? */
    PIO_STACK_LOCATION IrpSp;

    UNREFERENCED_PARAMETER(VolumeDeviceObject);
    IrpSp = IoGetCurrentIrpStackLocation(Irp);
    Irp->IoStatus.Information = 0;

    if ((IrpSp->MajorFunction == IRP_MJ_FILE_SYSTEM_CONTROL) &&
        (IrpSp->MinorFunction == IRP_MN_USER_FS_REQUEST) &&
        (IrpSp->Parameters.FileSystemControl.FsControlCode == FSCTL_INVALIDATE_VOLUMES))
    {
        Irp->IoStatus.Status = STATUS_UNRECOGNIZED_VOLUME;
        Status = STATUS_UNRECOGNIZED_VOLUME;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }
    else
    {
        Irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
        Status = STATUS_UNRECOGNIZED_VOLUME;

        switch (IrpSp->MinorFunction)
        {
            case IRP_MN_USER_FS_REQUEST:
                switch (IrpSp->Parameters.FileSystemControl.FsControlCode)
                {
                    case FSCTL_LOCK_VOLUME:
                        Irp->IoStatus.Status =
                            NtfsLockOrUnlockVolume(
                                VolumeDeviceObject,
                                IrpSp,
                                TRUE);
                        break;

                    case FSCTL_UNLOCK_VOLUME:
                        Irp->IoStatus.Status =
                            NtfsLockOrUnlockVolume(
                                VolumeDeviceObject,
                                IrpSp,
                                FALSE);
                        break;

                    case FSCTL_DISMOUNT_VOLUME:
                        Irp->IoStatus.Status =
                            NtfsDismountVolume(
                                VolumeDeviceObject,
                                IrpSp);
                        break;

                    case FSCTL_GET_REPARSE_POINT:
                        Irp->IoStatus.Status =
                            NtfsGetReparsePoint(VolumeDeviceObject, Irp, IrpSp);
                        break;

                    case FSCTL_SET_REPARSE_POINT:
                        Irp->IoStatus.Status =
                            NtfsUpdateReparsePoint(
                                VolumeDeviceObject,
                                Irp,
                                IrpSp,
                                FALSE);
                        break;

                    case FSCTL_DELETE_REPARSE_POINT:
                        Irp->IoStatus.Status =
                            NtfsUpdateReparsePoint(
                                VolumeDeviceObject,
                                Irp,
                                IrpSp,
                                TRUE);
                        break;

                    case FSCTL_GET_OBJECT_ID:
                        Irp->IoStatus.Status =
                            NtfsGetObjectId(VolumeDeviceObject, Irp, IrpSp, FALSE);
                        break;

                    case FSCTL_CREATE_OR_GET_OBJECT_ID:
                        Irp->IoStatus.Status =
                            NtfsGetObjectId(VolumeDeviceObject, Irp, IrpSp, TRUE);
                        break;

                    case FSCTL_SET_OBJECT_ID:
                    case FSCTL_SET_OBJECT_ID_EXTENDED:
                    case FSCTL_DELETE_OBJECT_ID:
                        Irp->IoStatus.Status =
                            NtfsUpdateObjectId(VolumeDeviceObject, Irp, IrpSp,
                                               IrpSp->Parameters.FileSystemControl.FsControlCode);
                        break;

                    case FSCTL_GET_EXTERNAL_BACKING:
                        Irp->IoStatus.Status =
                            NtfsGetExternalBacking(
                                VolumeDeviceObject,
                                Irp,
                                IrpSp);
                        break;

                    case FSCTL_DELETE_EXTERNAL_BACKING:
                        Irp->IoStatus.Status =
                            NtfsDeleteExternalBacking(
                                VolumeDeviceObject,
                                Irp,
                                IrpSp);
                        break;

                    case FSCTL_GET_COMPRESSION:
                        Irp->IoStatus.Status =
                            NtfsGetCompression(
                                VolumeDeviceObject,
                                Irp,
                                IrpSp);
                        break;

                    case FSCTL_SET_COMPRESSION:
                        Irp->IoStatus.Status =
                            NtfsSetCompression(
                                VolumeDeviceObject,
                                Irp,
                                IrpSp);
                        break;

                    case FSCTL_SET_SPARSE:
                        Irp->IoStatus.Status =
                            NtfsSetSparse(
                                VolumeDeviceObject,
                                Irp,
                                IrpSp);
                        break;

                    case FSCTL_SET_ZERO_DATA:
                        Irp->IoStatus.Status =
                            NtfsSetZeroData(
                                VolumeDeviceObject,
                                Irp,
                                IrpSp);
                        break;

                    case FSCTL_QUERY_ALLOCATED_RANGES:
                        Irp->IoStatus.Status =
                            NtfsQueryAllocatedRanges(
                                VolumeDeviceObject,
                                Irp,
                                IrpSp);
                        break;

                    case FSCTL_GET_RETRIEVAL_POINTER_BASE:
                        Irp->IoStatus.Status =
                            NtfsGetRetrievalPointerBase(
                                VolumeDeviceObject,
                                Irp,
                                IrpSp);
                        break;

                    case FSCTL_GET_RETRIEVAL_POINTERS:
                        Irp->IoStatus.Status =
                            NtfsGetRetrievalPointers(
                                VolumeDeviceObject,
                                Irp,
                                IrpSp);
                        break;

                    case FSCTL_GET_VOLUME_BITMAP:
                        Irp->IoStatus.Status =
                            NtfsGetVolumeBitmap(
                                VolumeDeviceObject,
                                Irp,
                                IrpSp);
                        break;

                    case FSCTL_GET_NTFS_VOLUME_DATA:
                        Irp->IoStatus.Status =
                            NtfsGetNtfsVolumeData(
                                VolumeDeviceObject,
                                Irp,
                                IrpSp);
                        break;

                    case FSCTL_GET_NTFS_FILE_RECORD:
                        Irp->IoStatus.Status =
                            NtfsGetNtfsFileRecord(
                                VolumeDeviceObject,
                                Irp,
                                IrpSp);
                        break;

                    case FSCTL_EXTEND_VOLUME:
                        Irp->IoStatus.Status =
                            NtfsExtendVolume(
                                VolumeDeviceObject,
                                Irp,
                                IrpSp);
                        break;

                    case FSCTL_IS_VOLUME_MOUNTED:
                        Irp->IoStatus.Status =
                            NtfsIsVolumeMounted(
                                VolumeDeviceObject,
                                IrpSp);
                        break;

                    case FSCTL_IS_VOLUME_DIRTY:
                        Irp->IoStatus.Status =
                            NtfsIsVolumeDirty(
                                VolumeDeviceObject,
                                Irp,
                                IrpSp);
                        break;

                    case FSCTL_MARK_VOLUME_DIRTY:
                        Irp->IoStatus.Status =
                            NtfsMarkVolumeDirty(
                                VolumeDeviceObject,
                                IrpSp);
                        break;

                    case FSCTL_SHRINK_VOLUME:
                        Irp->IoStatus.Status =
                            NtfsShrinkVolume(
                                VolumeDeviceObject,
                                Irp,
                                IrpSp);
                        break;

                    case FSCTL_MOVE_FILE:
                        Irp->IoStatus.Status =
                            NtfsMoveFile(
                                VolumeDeviceObject,
                                Irp,
                                IrpSp);
                        break;

                    case FSCTL_QUERY_USN_JOURNAL:
                    case FSCTL_CREATE_USN_JOURNAL:
                    case FSCTL_DELETE_USN_JOURNAL:
                    case FSCTL_READ_USN_JOURNAL:
                    case FSCTL_ENUM_USN_DATA:
                    case FSCTL_READ_FILE_USN_DATA:
                    case FSCTL_WRITE_USN_CLOSE_RECORD:
                        Status = NtfsUsnFileSystemControl(VolumeDeviceObject, Irp);
                        if (TopLevel) { IoSetTopLevelIrp(NULL); }
                        FsRtlExitFileSystem();
                        return Status;

                    case FSCTL_REQUEST_OPLOCK_LEVEL_1:
                    case FSCTL_REQUEST_OPLOCK_LEVEL_2:
                    case FSCTL_REQUEST_BATCH_OPLOCK:
                    case FSCTL_REQUEST_FILTER_OPLOCK:
                    case FSCTL_REQUEST_OPLOCK:
                    case FSCTL_OPLOCK_BREAK_ACKNOWLEDGE:
                    case FSCTL_OPBATCH_ACK_CLOSE_PENDING:
                    case FSCTL_OPLOCK_BREAK_NOTIFY:
                    case FSCTL_OPLOCK_BREAK_ACK_NO_2:
                        Status = NtfsOplockRequest(Irp, IrpSp);
                        if (TopLevel) { IoSetTopLevelIrp(NULL); }
                        FsRtlExitFileSystem();
                        return Status;

                    default:
                        Irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
                        break;
                }
                Status = Irp->IoStatus.Status;
                if (NT_SUCCESS(Status))
                    NtfsPostFsctlUsnChange(VolumeDeviceObject, IrpSp);
                break;

            case IRP_MN_MOUNT_VOLUME:
                Irp->IoStatus.Status = NtfsMountVolume(IrpSp->Parameters.MountVolume.DeviceObject,
                                                       IrpSp->Parameters.MountVolume.Vpb,
                                                       IrpSp->DeviceObject);
                Status = Irp->IoStatus.Status;
                if (NT_SUCCESS(Status))
                    ObDereferenceObject(IrpSp->Parameters.MountVolume.DeviceObject);
                break;
            case IRP_MN_VERIFY_VOLUME:
                Irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
                break;
            default:
                Irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
                break;
        }
        Status = Irp->IoStatus.Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }
    if (TopLevel) { IoSetTopLevelIrp(NULL); }
    FsRtlExitFileSystem();

    return Status;
}
