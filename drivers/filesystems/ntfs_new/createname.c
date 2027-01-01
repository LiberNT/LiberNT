/*
 * PROJECT:     LiberNT NTFS file system driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Turn the name of a create request into a full path of the volume
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/create.h"

#define NTFS_MAX_PATH_CHARACTERS ((MAXUSHORT - sizeof(WCHAR)) / sizeof(WCHAR))

BOOLEAN
NtfsSplitParentName(
    _In_ PUNICODE_STRING Name,
    _Out_ PUSHORT ParentLength,
    _Out_ PWCHAR* LeafName,
    _Out_ PUSHORT LeafLength)
{
    USHORT Length;
    USHORT Leaf;

    if (!Name || !Name->Buffer)
        return FALSE;
    Length = Name->Length / sizeof(WCHAR);
    for (Leaf = Length; Leaf != 0 && Name->Buffer[Leaf - 1] != L'\\'; Leaf--)
        ;
    if (Leaf == 0 || Leaf == Length)
        return FALSE;
    *ParentLength = Leaf == 1 ? 1 : Leaf - 1;
    *LeafName = &Name->Buffer[Leaf];
    *LeafLength = Length - Leaf;
    return TRUE;
}

static
VOID
NtfsReplaceObjectName(
    _Inout_ PFILE_OBJECT FileObject,
    _In_ PWCHAR Buffer,
    _In_ ULONG Length)
{
    ASSERT(Length <= NTFS_MAX_PATH_CHARACTERS);
    if (FileObject->FileName.Buffer)
        ExFreePoolWithTag(FileObject->FileName.Buffer, 0);
    FileObject->FileName.Buffer = Buffer;
    FileObject->FileName.Length = (USHORT)(Length * sizeof(WCHAR));
    FileObject->FileName.MaximumLength = (USHORT)((Length + 1) * sizeof(WCHAR));
}

/* A name is relative to a directory, ":stream" to any file, and no name at all opens the related file again */
static
NTSTATUS
NtfsCompleteRelatedName(
    _Inout_ PFILE_OBJECT FileObject)
{
    PFileContextBlock Related = NtfsGetFileContext(FileObject->RelatedFileObject);
    PUNICODE_STRING Name = &FileObject->FileName;
    UNICODE_STRING Base;
    PWCHAR Buffer;
    ULONG BaseLength;
    ULONG Length;
    BOOLEAN Separator = FALSE;

    if (!Related)
        return STATUS_INVALID_PARAMETER;
    if (Related->IsVolumeOpen)
        return Name->Length == 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;

    Base = Related->FileName;
    if (Name->Length != 0)
    {
        if (Name->Buffer[0] == L'\\')
            return STATUS_INVALID_PARAMETER;
        if (!Related->FileRec)
            return STATUS_OBJECT_PATH_NOT_FOUND;
        if (Name->Buffer[0] == L':' && !(Related->RequestedStream && Related->RequestedStream[0]))
            Base.Length = NtfsFindStreamPart(&Base) * sizeof(WCHAR);
        else if (NtfsIsDirectoryRecord(Related->FileRec))
            Separator = Base.Length != 0 && !NtfsEndsWithSeparator(&Base);
        else
            return STATUS_OBJECT_PATH_NOT_FOUND;
    }

    BaseLength = Base.Length / sizeof(WCHAR);
    Length = BaseLength + (Separator ? 1 : 0) + Name->Length / sizeof(WCHAR);
    if (Length > NTFS_MAX_PATH_CHARACTERS)
        return STATUS_OBJECT_NAME_INVALID;
    Buffer = ExAllocatePoolWithTag(PagedPool, (Length + 1) * sizeof(WCHAR), TAG_NTFS);
    if (!Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Buffer, Base.Buffer, BaseLength * sizeof(WCHAR));
    if (Separator)
        Buffer[BaseLength++] = L'\\';
    RtlCopyMemory(Buffer + BaseLength, Name->Buffer, (Length - BaseLength) * sizeof(WCHAR));
    Buffer[Length] = UNICODE_NULL;
    NtfsReplaceObjectName(FileObject, Buffer, Length);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsQueryReferencePath(
    _In_ PVolumeContextBlock VolCB,
    _In_ ULONGLONG Reference,
    _In_ ULONG Capacity,
    _Outptr_ PWCHAR *Path,
    _Out_ PULONG Length)
{
    NTSTATUS Status;

    *Length = 0;
    *Path = ExAllocatePoolWithTag(PagedPool, Capacity * sizeof(WCHAR), TAG_NTFS);
    if (!*Path)
        return STATUS_INSUFFICIENT_RESOURCES;
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Status = NtfsMasterFileTableGetPathFromFileReference(NtfsVolumeGetMft(VolCB->DiskVolume), Reference, *Path,
                                                         Capacity, Length);
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(*Path, TAG_NTFS);
        *Path = NULL;
    }
    return Status;
}

/* The name is a file reference, as a 64-bit or as a 128-bit number */
static
NTSTATUS
NtfsCompleteFileIdName(
    _In_ PVolumeContextBlock VolCB,
    _Inout_ PFILE_OBJECT FileObject)
{
    ULONGLONG Reference[2] = {0, 0};
    PWCHAR Buffer;
    PWCHAR Path;
    USHORT CachedLength;
    ULONG Length;
    NTSTATUS Status;

    /* TODO: open by object ID, and by an ID that follows the volume name and a separator */
    if (!FileObject->FileName.Buffer ||
        (FileObject->FileName.Length != sizeof(Reference[0]) && FileObject->FileName.Length != sizeof(Reference)))
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (!VolCB->DiskVolume)
        return STATUS_VOLUME_DISMOUNTED;
    RtlCopyMemory(Reference, FileObject->FileName.Buffer, FileObject->FileName.Length);
    if (Reference[1] != 0 || (Reference[0] >> 48) == 0)
        return STATUS_INVALID_PARAMETER;

    Buffer = NtfsCopyCachedRecordName(VolCB, Reference[0], &CachedLength);
    if (Buffer)
    {
        NtfsReplaceObjectName(FileObject, Buffer, CachedLength);
        return STATUS_SUCCESS;
    }

    Status = NtfsQueryReferencePath(VolCB, Reference[0], 1024, &Path, &Length);
    if (Status == STATUS_BUFFER_TOO_SMALL)
    {
        Status = NtfsQueryReferencePath(VolCB, Reference[0], NTFS_MAX_PATH_CHARACTERS, &Path, &Length);
        if (Status == STATUS_BUFFER_TOO_SMALL)
            return STATUS_NAME_TOO_LONG;
    }
    if (!NT_SUCCESS(Status))
        return Status;

    Buffer = ExAllocatePoolWithTag(PagedPool, (Length + 1) * sizeof(WCHAR), TAG_NTFS);
    if (Buffer)
    {
        RtlCopyMemory(Buffer, Path, Length * sizeof(WCHAR));
        Buffer[Length] = UNICODE_NULL;
        NtfsReplaceObjectName(FileObject, Buffer, Length);
    }
    ExFreePoolWithTag(Path, TAG_NTFS);
    return Buffer ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS
NtfsCompleteCreateName(
    _Inout_ PNTFS_CREATE Create)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    PFILE_OBJECT FileObject = Create->FileObject;
    PFileContextBlock Related;
    USHORT OwnLength = FileObject->FileName.Length;
    NTSTATUS Status;

    if (Create->Options & FILE_OPEN_BY_FILE_ID)
        return NtfsCompleteFileIdName(VolCB, FileObject);
    if (!FileObject->RelatedFileObject)
        return STATUS_SUCCESS;

    KeEnterCriticalRegion();
    NtfsAcquireCreateMetadata(VolCB, !ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource));
    Status = NtfsCompleteRelatedName(FileObject);
    if (NT_SUCCESS(Status))
    {
        Related = NtfsGetFileContext(FileObject->RelatedFileObject);
        if (!Related->IsVolumeOpen && Related->FileRec)
        {
            Create->RelatedReference = NtfsFileRecordGetReference(Related->FileRec);
            Create->RelatedLength = (FileObject->FileName.Length - OwnLength) / sizeof(WCHAR);
        }
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    return Status;
}

NTSTATUS
NtfsSplitTargetName(
    _Inout_ PNTFS_CREATE Create)
{
    PUNICODE_STRING Name = &Create->FileObject->FileName;
    PWCHAR LeafName;
    USHORT LeafLength;

    if (Name->Length > sizeof(WCHAR) && NtfsEndsWithSeparator(Name))
        Name->Length -= sizeof(WCHAR);
    return NtfsSplitParentName(Name, &Create->TargetParentLength, &LeafName, &LeafLength) ? STATUS_SUCCESS
                                                                                          : STATUS_OBJECT_NAME_INVALID;
}
