/*
 * PROJECT:     LiberNT NTFS file system driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Decide what a create request may do with an existing file
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/create.h"

NTSTATUS
NtfsCheckFileAccess(
    _In_ PNtfsFileRecord File,
    _Inout_ PACCESS_STATE AccessState,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ACCESS_MASK PreviouslyGrantedAccess,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_ BOOLEAN CachedOnly,
    _Out_ PACCESS_MASK GrantedAccess)
{
    PSECURITY_SUBJECT_CONTEXT Subject = &AccessState->SubjectSecurityContext;
    PPRIVILEGE_SET Privileges = NULL;
    NTSTATUS Status;

    if (CachedOnly)
    {
        Status = NtfsCheckCachedRecordAccess(File, Subject, DesiredAccess, PreviouslyGrantedAccess, AccessMode,
                                             GrantedAccess, &Privileges);
    }
    else
    {
        Status = NtfsCheckRecordAccess(File, Subject, DesiredAccess, PreviouslyGrantedAccess, AccessMode,
                                       GrantedAccess, &Privileges);
    }
    if (Privileges)
    {
        if (NT_SUCCESS(Status))
            Status = SeAppendPrivileges(AccessState, Privileges);
        SeFreePrivileges(Privileges);
    }
    return Status;
}

/* The path of the related file has to lead to that file still */
static
NTSTATUS
NtfsLookupRelatedFile(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PUNICODE_STRING Name,
    _In_ ULONG RelatedLength,
    _In_ ULONGLONG RelatedReference,
    _Outptr_result_maybenull_ PNtfsFileRecord *File)
{
    ULONG RemainingLength = 0;
    NTSTATUS Status;

    while (RelatedLength > 1 && Name->Buffer[RelatedLength - 1] == L'\\')
        --RelatedLength;
    *File = NULL;
    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(Mft, Name->Buffer, RelatedLength, TRUE, &RemainingLength, File);
    if (NT_SUCCESS(Status) &&
        (!*File || RemainingLength != 0 || NtfsFileRecordGetReference(*File) != RelatedReference))
    {
        Status = STATUS_OBJECT_NAME_NOT_FOUND;
    }
    return Status;
}

/* Checks each directory from *Directory down; a reparse point ends the walk, the rest of the path is not below it */
static
NTSTATUS
NtfsWalkDirectories(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PUNICODE_STRING Name,
    _In_ ULONG Index,
    _In_ BOOLEAN IncludeFinalDirectory,
    _Inout_ PACCESS_STATE AccessState,
    _In_ KPROCESSOR_MODE AccessMode,
    _Inout_ PNtfsFileRecord *Directory)
{
    const ULONG Length = Name->Length / sizeof(WCHAR);
    PNtfsFileRecord Next;
    ACCESS_MASK GrantedAccess;
    ULONG End;
    ULONG Following;
    NTSTATUS Status;

    for (;;)
    {
        if (!NtfsIsDirectoryRecord(*Directory))
            return STATUS_OBJECT_PATH_NOT_FOUND;
        if (NtfsFileRecordGetAttribute(*Directory, TypeReparsePoint, NULL))
            return STATUS_SUCCESS;
        Status = NtfsCheckFileAccess(*Directory, AccessState, FILE_TRAVERSE, 0, AccessMode, FALSE, &GrantedAccess);
        if (!NT_SUCCESS(Status) || Index == Length)
            return Status;

        for (End = Index; End < Length && Name->Buffer[End] != L'\\'; End++)
            ;
        for (Following = End; Following < Length && Name->Buffer[Following] == L'\\'; Following++)
            ;
        if (Following == Length && !IncludeFinalDirectory)
            return STATUS_SUCCESS;

        Next = NULL;
        Status = NtfsMasterFileTableGetFileRecordInDirectoryCanonical(Mft, *Directory, &Name->Buffer[Index],
                                                                      End - Index, &Next);
        if (!NT_SUCCESS(Status) || !Next)
        {
            return NT_SUCCESS(Status) || Status == STATUS_NOT_FOUND || Status == STATUS_OBJECT_NAME_NOT_FOUND
                       ? STATUS_OBJECT_PATH_NOT_FOUND
                       : Status;
        }
        NtfsFileRecordDestroy(*Directory);
        *Directory = Next;
        Index = Following;
    }
}

NTSTATUS
NtfsCheckTraverseAccess(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PUNICODE_STRING Name,
    _In_ ULONGLONG RelatedReference,
    _In_ USHORT RelatedLength,
    _In_ BOOLEAN IncludeFinalDirectory,
    _In_opt_ PACCESS_STATE AccessState,
    _In_ KPROCESSOR_MODE AccessMode)
{
    const ULONG Length = Name->Length / sizeof(WCHAR);
    PNtfsFileRecord Directory = NULL;
    ULONG Index = min(RelatedLength, Length);
    ULONG RemainingLength;
    NTSTATUS Status = STATUS_SUCCESS;

    if (RelatedReference)
        Status = NtfsLookupRelatedFile(Mft, Name, Index, RelatedReference, &Directory);
    while (Index < Length && Name->Buffer[Index] == L'\\')
        ++Index;
    if (NT_SUCCESS(Status) && AccessState && AccessMode != KernelMode &&
        !(AccessState->Flags & TOKEN_HAS_TRAVERSE_PRIVILEGE) && (Index < Length || IncludeFinalDirectory))
    {
        if (!Directory)
            Status = NtfsMasterFileTableGetFileRecordFromQueryEx(Mft, L"\\", 1, TRUE, &RemainingLength, &Directory);
        if (NT_SUCCESS(Status))
        {
            Status = NtfsWalkDirectories(Mft, Name, Index, IncludeFinalDirectory, AccessState, AccessMode,
                                         &Directory);
        }
    }
    if (Directory)
        NtfsFileRecordDestroy(Directory);
    return Status;
}

/* FILE_DELETE_CHILD on the directory stands in for DELETE, FILE_LIST_DIRECTORY for FILE_READ_ATTRIBUTES */
static
ACCESS_MASK
NtfsQueryAccessFromParent(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PUNICODE_STRING Name,
    _Inout_ PACCESS_STATE AccessState,
    _In_ ACCESS_MASK Wanted,
    _In_ KPROCESSOR_MODE AccessMode)
{
    PNtfsFileRecord Parent = NULL;
    ACCESS_MASK GrantedAccess;
    ACCESS_MASK Access = 0;
    ULONG RemainingLength = 0;
    PWCHAR LeafName;
    USHORT ParentLength;
    USHORT LeafLength;
    NTSTATUS Status;

    if (!NtfsSplitParentName(Name, &ParentLength, &LeafName, &LeafLength))
        return 0;
    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(Mft, Name->Buffer, ParentLength, TRUE, &RemainingLength,
                                                         &Parent);
    if (!Parent)
        return 0;
    if (NT_SUCCESS(Status) && RemainingLength == 0)
    {
        if ((Wanted & DELETE) && NT_SUCCESS(NtfsCheckFileAccess(Parent, AccessState, FILE_DELETE_CHILD, 0, AccessMode,
                                                                FALSE, &GrantedAccess)))
        {
            Access |= DELETE;
        }
        if ((Wanted & FILE_READ_ATTRIBUTES) &&
            NT_SUCCESS(NtfsCheckFileAccess(Parent, AccessState, FILE_LIST_DIRECTORY, 0, AccessMode, FALSE,
                                           &GrantedAccess)))
        {
            Access |= FILE_READ_ATTRIBUTES;
        }
    }
    NtfsFileRecordDestroy(Parent);
    return Access;
}

NTSTATUS
NtfsCheckOpenAccess(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PNtfsFileRecord File,
    _In_ PUNICODE_STRING Name,
    _Inout_ PIO_SECURITY_CONTEXT Security,
    _In_ ULONG Disposition,
    _In_ BOOLEAN CreateStream,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_ BOOLEAN CachedOnly)
{
    PACCESS_STATE AccessState = Security->AccessState;
    const BOOLEAN Maximum = !!(Security->DesiredAccess & MAXIMUM_ALLOWED);
    ACCESS_MASK Needed = Security->DesiredAccess;
    ACCESS_MASK FromParent;
    ACCESS_MASK Previous;
    ACCESS_MASK GrantedAccess = 0;
    NTSTATUS Status = STATUS_ACCESS_DENIED;

    if (!AccessState)
        return STATUS_SUCCESS;
    ASSERT(!CachedOnly || !Maximum);
    if (Disposition == FILE_SUPERSEDE)
        Needed |= DELETE;
    if (CreateStream || Disposition == FILE_OVERWRITE || Disposition == FILE_OVERWRITE_IF)
        Needed |= FILE_WRITE_DATA;
    Previous = AccessState->PreviouslyGrantedAccess;
    FromParent = (DELETE | FILE_READ_ATTRIBUTES) & (Maximum ? ~0U : Needed) & ~Previous;

    if (CachedOnly || !FromParent || !Maximum)
        Status = NtfsCheckFileAccess(File, AccessState, Needed & ~Previous, Previous, AccessMode, CachedOnly, &GrantedAccess);
    if (!NT_SUCCESS(Status) && !CachedOnly && FromParent)
    {
        if (AccessMode != KernelMode)
            Previous |= NtfsQueryAccessFromParent(Mft, Name, AccessState, FromParent, AccessMode);
        Status = NtfsCheckFileAccess(File, AccessState, Needed & ~Previous, Previous, AccessMode, FALSE, &GrantedAccess);
    }
    if (!NT_SUCCESS(Status))
        return Status;

    if (!Maximum)
        GrantedAccess &= Security->DesiredAccess | AccessState->PreviouslyGrantedAccess;
    Security->DesiredAccess = GrantedAccess;
    AccessState->PreviouslyGrantedAccess |= GrantedAccess;
    AccessState->RemainingDesiredAccess &= ~(GrantedAccess | MAXIMUM_ALLOWED);
    return STATUS_SUCCESS;
}

/* A plain open for reading changes nothing on the volume and can run beside others */
BOOLEAN
NtfsCanOpenShared(
    _In_ PNTFS_CREATE Create)
{
    const ACCESS_MASK ReadAccess = FILE_READ_DATA | FILE_READ_EA | FILE_EXECUTE | FILE_READ_ATTRIBUTES |
                                   READ_CONTROL | SYNCHRONIZE;
    PACCESS_STATE AccessState = Create->Security->AccessState;
    PUNICODE_STRING Name = &Create->FileObject->FileName;

    if (Create->Disposition != FILE_OPEN || Create->TargetDirectory || Create->TxfOpen->Txf ||
        (Create->Options & (FILE_OPEN_BY_FILE_ID | FILE_DELETE_ON_CLOSE | FILE_OPEN_REPARSE_POINT)) ||
        (Create->Security->DesiredAccess & ~ReadAccess) ||
        (AccessState && (AccessState->PreviouslyGrantedAccess & ~ReadAccess)) ||
        ExIsResourceAcquiredSharedLite(&Create->VolCB->MetadataResource))
    {
        return FALSE;
    }
    if (Create->AccessMode != KernelMode &&
        (!AccessState || !(AccessState->Flags & TOKEN_HAS_TRAVERSE_PRIVILEGE)))
    {
        return FALSE;
    }
    return NtfsFindStreamPart(Name) == Name->Length / sizeof(WCHAR);
}

static
VOID
NtfsRecordGrantedAccess(
    _Inout_ PNTFS_CREATE Create)
{
    PFileContextBlock FileCB = Create->FileCB;
    PACCESS_STATE AccessState = Create->Security->AccessState;
    PPRIVILEGE_SET Privileges = NULL;
    ACCESS_MASK MaximumAccess;

    FileCB->DesiredAccess = Create->Security->DesiredAccess;
    if (AccessState)
        FileCB->DesiredAccess |= AccessState->PreviouslyGrantedAccess;
    FileCB->MaximumAccess = FileCB->DesiredAccess;
    if (!AccessState)
        return;
    if (NT_SUCCESS(NtfsCheckRecordAccess(Create->File, &AccessState->SubjectSecurityContext, MAXIMUM_ALLOWED, 0,
                                         Create->AccessMode, &MaximumAccess, &Privileges)))
    {
        FileCB->MaximumAccess = MaximumAccess;
    }
    if (Privileges)
        SeFreePrivileges(Privileges);
}

/* The WIM that backs pointer files of this volume stays unchanged while the volume is mounted */
static
BOOLEAN
NtfsChangesWimDataSource(
    _In_ PNTFS_CREATE Create)
{
    const ACCESS_MASK DesiredAccess = Create->FileCB->DesiredAccess;

    if (!NtfsVolumeIsWimDataSource(Create->VolCB->DiskVolume, NtfsFileRecordGetNumber(Create->File)))
        return FALSE;
    return (DesiredAccess & DELETE) || (Create->Options & FILE_DELETE_ON_CLOSE) ||
           Create->Disposition == FILE_SUPERSEDE ||
           (!Create->NamedStream && (Create->Replaces || (DesiredAccess & (FILE_WRITE_DATA | FILE_APPEND_DATA))));
}

/* A read-only file takes no data, and an overwrite has to name the hidden and system attributes of the file again */
static
NTSTATUS
NtfsCheckFileAttributes(
    _In_ PNTFS_CREATE Create)
{
    NtfsFileBasicInformation Basic;
    ULONG Refused = 0;
    NTSTATUS Status;

    if (NtfsIsDirectoryRecord(Create->File))
        return STATUS_SUCCESS;
    if ((Create->FileCB->DesiredAccess & (FILE_WRITE_DATA | FILE_APPEND_DATA)) ||
        (Create->NamedStream && !Create->StreamFound) ||
        Create->Disposition == FILE_OVERWRITE || Create->Disposition == FILE_OVERWRITE_IF)
    {
        Refused = FILE_ATTRIBUTE_READONLY;
    }
    if (NtfsReplacesFile(Create))
    {
        Refused |= (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM) &
                   ~(ULONG)Create->IrpSp->Parameters.Create.FileAttributes;
    }
    if (!Refused)
        return STATUS_SUCCESS;
    Status = NtfsFileRecordGetBasicInformation(Create->File, &Basic);
    if (NT_SUCCESS(Status) && (Basic.FileAttributes & Refused))
        Status = STATUS_ACCESS_DENIED;
    return Status;
}

NTSTATUS
NtfsAuthorizeOpen(
    _Inout_ PNTFS_CREATE Create)
{
    const BOOLEAN NewStream = Create->NamedStream && !Create->StreamFound;
    ULONG Disposition = Create->Disposition;
    NTSTATUS Status;

    if (Create->TargetDirectory)
        Disposition = FILE_OPEN;
    else if (NewStream)
        Disposition = FILE_CREATE;
    if (Create->Found)
    {
        Status = NtfsCheckOpenAccess(Create->Mft, Create->File, &Create->FileObject->FileName, Create->Security,
                                     Disposition, NewStream, Create->AccessMode, FALSE);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    NtfsRecordGrantedAccess(Create);
    if (!Create->Found || Create->TargetDirectory)
        return STATUS_SUCCESS;
    return NtfsChangesWimDataSource(Create) ? STATUS_SHARING_VIOLATION : NtfsCheckFileAttributes(Create);
}

/* The check that an open inside a transaction passes before the file is locked or copied */
NTSTATUS
NtfsCheckTransactedOpen(_In_ PVolumeContextBlock VolCB,
                        _In_ PIRP Irp,
                        _In_ PCUNICODE_STRING Name,
                        _In_ ULONGLONG FileReference,
                        _Out_ PACCESS_MASK Access,
                        _Out_ PBOOLEAN StreamExisted)
{
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PIO_SECURITY_CONTEXT SecurityContext = IrpSp->Parameters.Create.SecurityContext;
    PACCESS_STATE AccessState = SecurityContext->AccessState;
    UCHAR Disposition = GetDisposition(IrpSp->Parameters.Create.Options);
    KPROCESSOR_MODE AccessMode = (IrpSp->Flags & SL_FORCE_ACCESS_CHECK) ? UserMode : Irp->RequestorMode;
    ACCESS_MASK DesiredAccess = SecurityContext->DesiredAccess;
    ACCESS_MASK PreviouslyGrantedAccess = AccessState ? AccessState->PreviouslyGrantedAccess : 0;
    ACCESS_MASK RemainingDesiredAccess = AccessState ? AccessState->RemainingDesiredAccess : 0;
    PNtfsMasterFileTable Mft;
    PNtfsFileRecord File = NULL;
    AttributeType RequestedType;
    PWSTR RequestedStream = NULL;
    ULONG RemainingNameLength = 0;
    BOOLEAN Named = FALSE;
    NTSTATUS Status;

    *Access = 0;
    *StreamExisted = TRUE;
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Status = NtfsQueryVolumeOpenState(VolCB);
    if (!NT_SUCCESS(Status))
        goto Done;
    Mft = NtfsVolumeGetMft(VolCB->DiskVolume);
    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(Mft, Name->Buffer, Name->Length / sizeof(WCHAR), TRUE,
                                                         &RemainingNameLength, &File);
    if (NT_SUCCESS(Status) && (RemainingNameLength != 0 || !File))
        Status = STATUS_OBJECT_NAME_NOT_FOUND;
    if (NT_SUCCESS(Status) && NtfsFileRecordGetReference(File) != FileReference)
        Status = STATUS_TRANSACTIONAL_CONFLICT;
    if (NT_SUCCESS(Status))
        Status = NtfsVolumeGetADSPreference(VolCB->DiskVolume, &IrpSp->FileObject->FileName, &RequestedType,
                                            &RequestedStream);
    if (NT_SUCCESS(Status))
    {
        Named = RequestedType == TypeData && RequestedStream && RequestedStream[0];
        if (Named)
            Status = NtfsCheckNamedStreamDisposition(File, RequestedStream, Disposition, StreamExisted);
    }
    if (!NT_SUCCESS(Status))
        goto Done;

    Status = NtfsCheckOpenAccess(Mft, File, (PUNICODE_STRING)Name, SecurityContext,
                                 *StreamExisted ? Disposition : FILE_CREATE, !*StreamExisted, AccessMode, FALSE);
    if (NT_SUCCESS(Status))
    {
        *Access = SecurityContext->DesiredAccess;
    }
    else if (NtfsFileRecordGetAttribute(File, TypeReparsePoint, NULL) &&
             !(IrpSp->Parameters.Create.Options & FILE_OPEN_REPARSE_POINT))
    {
        *StreamExisted = TRUE;
        Status = STATUS_SUCCESS;
    }
    SecurityContext->DesiredAccess = DesiredAccess;
    if (AccessState)
    {
        AccessState->PreviouslyGrantedAccess = PreviouslyGrantedAccess;
        AccessState->RemainingDesiredAccess = RemainingDesiredAccess;
    }

Done:
    if (RequestedStream)
        ExFreePool(RequestedStream);
    if (File)
        NtfsFileRecordDestroy(File);
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    return Status;
}
