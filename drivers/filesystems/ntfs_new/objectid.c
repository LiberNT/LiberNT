/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Controls for the object identifiers of files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/fsctrl.h"

#define NTFS_OBJECT_ID_ATTEMPTS 16
#define NTFS_OBJECT_ID_CHANGE_ACCESS (FILE_WRITE_DATA | FILE_WRITE_ATTRIBUTES)

C_ASSERT(sizeof(FILE_OBJECTID_BUFFER) == sizeof(ObjectIdEx));

static
NTSTATUS
NtfsBeginObjectIdControl(_In_ PNTFS_CONTROL Control,
                         _In_ NTFS_CONTROL_LOCK Lock)
{
    NTSTATUS Status = NtfsBeginControl(Control, Lock);

    if (NT_SUCCESS(Status))
    {
        Status = NtfsVolumeCheckObjectIdSupport(Control->VolCB->DiskVolume);
        if (!NT_SUCCESS(Status))
            NtfsEndControl(Control, Lock);
    }
    return Status;
}

static
GUID
NtfsVolumeObjectId(_In_ PVolumeContextBlock VolCB)
{
    ObjectIdEx Volume;

    if (!NT_SUCCESS(NtfsVolumeReadObjectId(VolCB->DiskVolume, &Volume)))
        RtlZeroMemory(&Volume, sizeof(Volume));
    return Volume.ObjectId;
}

static
NTSTATUS
NtfsCreateObjectId(_In_ PNTFS_CONTROL Control,
                   _Out_ PObjectIdEx ObjectId)
{
    ULONG Attempt;
    NTSTATUS Status = STATUS_DUPLICATE_NAME;

    RtlZeroMemory(ObjectId, sizeof(*ObjectId));
    ObjectId->BirthVolId = NtfsVolumeObjectId(Control->VolCB);
    for (Attempt = 0; Status == STATUS_DUPLICATE_NAME && Attempt < NTFS_OBJECT_ID_ATTEMPTS; Attempt++)
    {
        Status = ExUuidCreate(&ObjectId->ObjectId);
        if (!NT_SUCCESS(Status))
            break;
        ObjectId->BirthObjId = ObjectId->ObjectId;
        Status = NtfsFileRecordSetObjectId(Control->FileCB->FileRec, ObjectId);
    }
    return Status;
}

static
BOOLEAN
NtfsHasBirthIds(_In_ const ObjectIdEx *ObjectId)
{
    static const GUID Empty[2];

    return !RtlEqualMemory(&ObjectId->BirthVolId, &Empty[0], sizeof(GUID)) ||
           !RtlEqualMemory(&ObjectId->BirthObjId, &Empty[1], sizeof(GUID));
}

static
NTSTATUS
NtfsReturnObjectId(_Inout_ PNTFS_CONTROL Control,
                   _In_ BOOLEAN Create)
{
    NTFS_CONTROL_LOCK Lock = Create ? NtfsControlChangesRecord : NtfsControlQueries;
    PNtfsFileRecord File = Control->FileCB->FileRec;
    BOOLEAN Missing;
    ObjectIdEx ObjectId;
    NTSTATUS Status;

    if (!NtfsControlHasFile(Control))
        return STATUS_INVALID_PARAMETER;
    if (!Control->Output)
        return STATUS_INVALID_USER_BUFFER;
    if (Control->OutputLength < sizeof(ObjectId))
        return STATUS_INVALID_PARAMETER;
    Status = NtfsBeginObjectIdControl(Control, Lock);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = NtfsFileRecordReadObjectId(File, &ObjectId);
    Missing = Status == STATUS_OBJECTID_NOT_FOUND;
    if (Create && (Missing || (NT_SUCCESS(Status) && !NtfsHasBirthIds(&ObjectId))))
    {
        if (NtfsVolumeIsReadOnly(Control->VolCB->DiskVolume))
        {
            Status = STATUS_MEDIA_WRITE_PROTECTED;
        }
        else if (Missing)
        {
            Status = NtfsCreateObjectId(Control, &ObjectId);
        }
        else
        {
            ObjectId.BirthVolId = NtfsVolumeObjectId(Control->VolCB);
            ObjectId.BirthObjId = ObjectId.ObjectId;
            RtlZeroMemory(&ObjectId.DomainId, sizeof(ObjectId.DomainId));
            Status = NtfsFileRecordSetObjectIdExtended(File, (const UCHAR *)&ObjectId.BirthVolId);
        }
        Control->JournalReason = USN_REASON_OBJECT_ID_CHANGE;
    }
    NtfsEndControl(Control, Lock);

    /* TODO: no \$Extend\$ObjId change notification is posted for a new object identifier */
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Control->Output, &ObjectId, sizeof(ObjectId));
        Control->Information = sizeof(ObjectId);
    }
    return Status;
}

NTSTATUS
NtfsGetObjectId(_Inout_ PNTFS_CONTROL Control)
{
    return NtfsReturnObjectId(Control, FALSE);
}

NTSTATUS
NtfsCreateOrGetObjectId(_Inout_ PNTFS_CONTROL Control)
{
    return NtfsReturnObjectId(Control, TRUE);
}

static
NTSTATUS
NtfsCheckObjectIdChange(_In_ PNTFS_CONTROL Control,
                        _In_ BOOLEAN Allowed)
{
    if (!NtfsControlHasFile(Control))
        return STATUS_INVALID_PARAMETER;
    if (NtfsVolumeDismountStarted(Control->VolCB))
        return STATUS_VOLUME_DISMOUNTED;
    if (NtfsVolumeIsReadOnly(Control->VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;
    return Allowed ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;
}

static
BOOLEAN
NtfsMayChangeObjectId(_In_ PNTFS_CONTROL Control)
{
    return Control->Irp->RequestorMode == KernelMode ||
           (Control->FileCB->DesiredAccess & NTFS_OBJECT_ID_CHANGE_ACCESS);
}

NTSTATUS
NtfsSetObjectId(_Inout_ PNTFS_CONTROL Control)
{
    NTSTATUS Status = STATUS_INVALID_PARAMETER;

    if (Control->InputLength == sizeof(FILE_OBJECTID_BUFFER))
        Status = NtfsCheckObjectIdChange(Control, Control->FileCB->RestoreAccess);
    if (NT_SUCCESS(Status))
        Status = NtfsBeginObjectIdControl(Control, NtfsControlChangesRecord);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsFileRecordSetObjectId(Control->FileCB->FileRec, Control->Input);
    NtfsEndControl(Control, NtfsControlChangesRecord);
    Control->JournalReason = USN_REASON_OBJECT_ID_CHANGE;
    return Status;
}

NTSTATUS
NtfsSetObjectIdExtended(_Inout_ PNTFS_CONTROL Control)
{
    NTSTATUS Status = STATUS_INVALID_PARAMETER;

    if (Control->InputLength == RTL_FIELD_SIZE(FILE_OBJECTID_BUFFER, ExtendedInfo))
        Status = NtfsCheckObjectIdChange(Control, NtfsMayChangeObjectId(Control));
    if (NT_SUCCESS(Status))
        Status = NtfsBeginObjectIdControl(Control, NtfsControlChangesRecord);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsFileRecordSetObjectIdExtended(Control->FileCB->FileRec, Control->Input);
    NtfsEndControl(Control, NtfsControlChangesRecord);
    Control->JournalReason = USN_REASON_OBJECT_ID_CHANGE;
    return Status;
}

NTSTATUS
NtfsDeleteObjectId(_Inout_ PNTFS_CONTROL Control)
{
    ObjectIdEx ObjectId;
    NTSTATUS Status = NtfsCheckObjectIdChange(Control, NtfsMayChangeObjectId(Control));

    if (NT_SUCCESS(Status))
        Status = NtfsBeginObjectIdControl(Control, NtfsControlChangesRecord);
    if (!NT_SUCCESS(Status))
        return Status;
    if (NtfsFileRecordReadObjectId(Control->FileCB->FileRec, &ObjectId) != STATUS_OBJECTID_NOT_FOUND)
        Control->JournalReason = USN_REASON_OBJECT_ID_CHANGE;
    Status = NtfsFileRecordDeleteObjectId(Control->FileCB->FileRec);
    NtfsEndControl(Control, NtfsControlChangesRecord);
    return Status;
}
