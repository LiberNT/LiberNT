/*
 * PROJECT:     LiberNT NTFS file system driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Create the file or directory of a create request
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/create.h"

static
NTSTATUS
NtfsReadParentSecurity(
    _In_ PNtfsMasterFileTable Mft,
    _In_ PUNICODE_STRING Name,
    _Outptr_ PSECURITY_DESCRIPTOR *Descriptor)
{
    PNtfsFileRecord Parent = NULL;
    PWCHAR LeafName;
    USHORT ParentLength;
    USHORT LeafLength;
    ULONG RemainingLength = 0;
    NTSTATUS Status;

    if (!NtfsSplitParentName(Name, &ParentLength, &LeafName, &LeafLength))
        return STATUS_OBJECT_PATH_INVALID;
    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(Mft, Name->Buffer, ParentLength, TRUE, &RemainingLength,
                                                         &Parent);
    if (NT_SUCCESS(Status))
    {
        Status = Parent && RemainingLength == 0 ? NtfsReadRecordSecurityDescriptor(Parent, Descriptor)
                                                : STATUS_OBJECT_PATH_NOT_FOUND;
    }
    if (Parent)
        NtfsFileRecordDestroy(Parent);
    return Status;
}

/* The right to add a file to the directory, and the descriptor that the new file gets */
static
NTSTATUS
NtfsAssignCreateSecurity(
    _In_ PNTFS_CREATE Create,
    _In_opt_ PNtfsFileRecord Parent,
    _In_ PUNICODE_STRING Name,
    _In_ BOOLEAN Directory,
    _Outptr_result_maybenull_ PSECURITY_DESCRIPTOR *NewDescriptor)
{
    PACCESS_STATE AccessState = Create->Security->AccessState;
    PSECURITY_DESCRIPTOR ParentDescriptor;
    SECURITY_DESCRIPTOR_CONTROL Control = 0;
    SECURITY_DESCRIPTOR_CONTROL ParentControl;
    ULONG AutoInheritFlags = 0;
    ACCESS_MASK GrantedAccess;
    NTSTATUS Status;

    *NewDescriptor = NULL;
    if (!AccessState)
        return STATUS_SUCCESS;
    Status = Parent ? NtfsReadRecordSecurityDescriptor(Parent, &ParentDescriptor)
                    : NtfsReadParentSecurity(Create->Mft, Name, &ParentDescriptor);
    if (!NT_SUCCESS(Status))
        return Status;

    if (!(AccessState->Flags & TOKEN_HAS_RESTORE_PRIVILEGE) &&
        !SeAccessCheck(ParentDescriptor, &AccessState->SubjectSecurityContext, FALSE,
                       Directory ? FILE_ADD_SUBDIRECTORY : FILE_ADD_FILE, 0, NULL, IoGetFileObjectGenericMapping(),
                       Create->AccessMode, &GrantedAccess, &Status))
    {
        ExFreePoolWithTag(ParentDescriptor, TAG_NTFS);
        return Status;
    }

    ParentControl = ((PISECURITY_DESCRIPTOR_RELATIVE)ParentDescriptor)->Control;
    if (AccessState->SecurityDescriptor)
        Control = ((PISECURITY_DESCRIPTOR_RELATIVE)AccessState->SecurityDescriptor)->Control;
    if (!(Control & SE_DACL_PRESENT) && (ParentControl & SE_DACL_AUTO_INHERITED))
        AutoInheritFlags |= SEF_DACL_AUTO_INHERIT;
    if (!(Control & SE_SACL_PRESENT) && (ParentControl & SE_SACL_AUTO_INHERITED))
        AutoInheritFlags |= SEF_SACL_AUTO_INHERIT;
    Status = SeAssignSecurityEx(ParentDescriptor, AccessState->SecurityDescriptor, NewDescriptor, NULL, Directory,
                                AutoInheritFlags, &AccessState->SubjectSecurityContext,
                                IoGetFileObjectGenericMapping(), PagedPool);
    ExFreePoolWithTag(ParentDescriptor, TAG_NTFS);
    return Status;
}

/* The same question for a name that a transaction records without making the file yet */
NTSTATUS
NtfsCheckTransactedCreate(_In_ PVolumeContextBlock VolCB,
                          _In_ PIRP Irp,
                          _In_ PUNICODE_STRING Name)
{
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PSECURITY_DESCRIPTOR NewDescriptor = NULL;
    NTFS_CREATE Create;
    NTSTATUS Status;

    RtlZeroMemory(&Create, sizeof(Create));
    Create.Security = IrpSp->Parameters.Create.SecurityContext;
    Create.AccessMode = (IrpSp->Flags & SL_FORCE_ACCESS_CHECK) ? UserMode : Irp->RequestorMode;
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Status = NtfsQueryVolumeOpenState(VolCB);
    if (NT_SUCCESS(Status))
    {
        Create.Mft = NtfsVolumeGetMft(VolCB->DiskVolume);
        Status = NtfsAssignCreateSecurity(&Create, NULL, Name,
                                          !!(IrpSp->Parameters.Create.Options & FILE_DIRECTORY_FILE), &NewDescriptor);
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    if (NewDescriptor)
        SeDeassignSecurity(&NewDescriptor);
    return Status;
}

/* The file is made without the stream part of the name; a stream with a name follows when the file is open */
static
NTSTATUS
NtfsCutStreamPart(
    _Inout_ PNTFS_CREATE Create)
{
    PUNICODE_STRING Name = &Create->FileObject->FileName;
    USHORT StreamPart = NtfsFindStreamPart(Name);
    BOOLEAN Directory = !!(Create->Options & FILE_DIRECTORY_FILE);
    BOOLEAN Named;
    AttributeType Type;
    PWSTR Stream = NULL;
    NTSTATUS Status;

    if (StreamPart == Name->Length / sizeof(WCHAR))
        return STATUS_SUCCESS;
    Status = NtfsVolumeGetADSPreference(Create->VolCB->DiskVolume, Name, &Type, &Stream);
    Named = NT_SUCCESS(Status) && Type == TypeData && Stream && Stream[0];
    if (Stream)
        ExFreePool(Stream);
    if (!NT_SUCCESS(Status) || Type != TypeData)
        return STATUS_SUCCESS;
    if (Directory)
        return Named ? STATUS_NOT_A_DIRECTORY : STATUS_SUCCESS;
    Name->Length = StreamPart * sizeof(WCHAR);
    Create->NamedStream = Named;
    Create->StreamFound = FALSE;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsAddFile(
    _Inout_ PNTFS_CREATE Create,
    _In_opt_ PNtfsFileRecord Parent,
    _In_opt_ PSECURITY_DESCRIPTOR Descriptor,
    _In_reads_opt_(EaCount) const NtfsExtendedAttributeUpdate* Eas,
    _In_ ULONG EaCount,
    _Out_ PNTFS_TUNNEL_NAME Tunnel)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    PUNICODE_STRING Name = &Create->FileObject->FileName;
    BOOLEAN Directory = !!(Create->Options & FILE_DIRECTORY_FILE);
    ULONG DescriptorLength = Descriptor ? RtlLengthSecurityDescriptor(Descriptor) : 0;
    PStreamContextBlock ParentStream;
    UNICODE_STRING LeafName = {0};
    USHORT ParentLength;
    USHORT LeafLength;

    RtlZeroMemory(Tunnel, sizeof(*Tunnel));
    if (Parent)
    {
        if (!NtfsSplitParentName(Name, &ParentLength, &LeafName.Buffer, &LeafLength))
            return STATUS_OBJECT_PATH_INVALID;
        LeafName.Length = LeafName.MaximumLength = LeafLength * sizeof(WCHAR);
        NtfsFindTunnelName(VolCB, NtfsFileRecordGetReference(Parent), &LeafName, Directory, Tunnel);
        return NtfsMasterFileTableCreateFileInDirectoryExWithEas(Create->Mft, Parent, LeafName.Buffer, LeafLength,
                                                                  Directory, Create->FileAttributes, TRUE,
                                                                  Tunnel->Valid ? Tunnel->ShortBuffer : NULL,
                                                                  Tunnel->ShortName.Length / sizeof(WCHAR), Descriptor,
                                                                  DescriptorLength, Eas, EaCount, &Create->File);
    }
    if (!Create->TxfOpen->Staged && !Directory &&
        NT_SUCCESS(NtfsReferenceNameParent(VolCB, Name, &ParentStream, &LeafName)))
    {
        NtfsFindTunnelName(VolCB, ParentStream->FileReference, &LeafName, FALSE, Tunnel);
        NtfsDereferenceStreamContext(VolCB, ParentStream);
    }
    return NtfsMasterFileTableCreateFileExWithEas(Create->Mft, Name->Buffer, Name->Length / sizeof(WCHAR), Directory,
                                                  Create->FileAttributes, Tunnel->Valid ? Tunnel->ShortBuffer : NULL,
                                                  Tunnel->ShortName.Length / sizeof(WCHAR), Descriptor, DescriptorLength,
                                                  Eas, EaCount, &Create->File);
}

static
NTSTATUS
NtfsMakeFile(
    _Inout_ PNTFS_CREATE Create,
    _In_reads_opt_(EaCount) const NtfsExtendedAttributeUpdate* Eas,
    _In_ ULONG EaCount)
{
    PVolumeContextBlock VolCB = Create->VolCB;
    PUNICODE_STRING Name = &Create->FileObject->FileName;
    PNtfsFileRecord Parent = NULL;
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    NTFS_TUNNEL_NAME Tunnel;
    PWCHAR LeafName;
    USHORT ParentLength;
    USHORT LeafLength;
    LONG Generation;
    NTSTATUS Status;

    if (NtfsSplitParentName(Name, &ParentLength, &LeafName, &LeafLength))
    {
        NtfsRememberLookupParent(VolCB, Create->Mft, Name);
        if (!Create->TxfOpen->Staged && NtfsIsLookupParent(VolCB, Name->Buffer, ParentLength))
            Parent = VolCB->CachedLookupParent;
    }
    Status = NtfsAssignCreateSecurity(Create, Parent, Create->TxfOpen->Staged ? &Create->TxfOpen->LogicalName : Name,
                                      !!(Create->Options & FILE_DIRECTORY_FILE), &Descriptor);
    if (NT_SUCCESS(Status))
        Status = NtfsAddFile(Create, Parent, Descriptor, Eas, EaCount, &Tunnel);
    if (Descriptor)
        SeDeassignSecurity(&Descriptor);
    if (!NT_SUCCESS(Status))
    {
        if (Parent)
            NtfsDropLookupParent(VolCB);
        return Status;
    }

    /* The record of the parent went through this change itself and stays good */
    Generation = InterlockedIncrement(&VolCB->DirGeneration);
    if (Parent)
        VolCB->CachedLookupParentGeneration = Generation;
    NtfsApplyTunnelTime(Create->File, &Tunnel);
    NtfsForgetMissingName(VolCB, Name->Buffer, Name->Length / sizeof(WCHAR));
    return STATUS_SUCCESS;
}

NTSTATUS
NtfsCreateNewFile(
    _Inout_ PNTFS_CREATE Create)
{
    PUNICODE_STRING Name = &Create->FileObject->FileName;
    const USHORT FullLength = Name->Length;
    NtfsExtendedAttributeUpdate* Eas = NULL;
    ULONG EaCount = 0;
    ULONG EaErrorOffset = 0;
    BOOLEAN StreamCut;
    NTSTATUS Status;

    /* TODO: apply the allocation size of the request */
    ASSERT(!Create->TargetDirectory);
    Status = NtfsCutStreamPart(Create);
    if (!NT_SUCCESS(Status))
        return Status;
    StreamCut = Name->Length != FullLength;
    if (!(Create->Options & FILE_DIRECTORY_FILE) && NtfsEndsWithSeparator(Name))
        return (Create->Options & FILE_NON_DIRECTORY_FILE) ? STATUS_OBJECT_NAME_INVALID : STATUS_NOT_A_DIRECTORY;
    NtfsTrimSeparators(Name);

    if (Create->IrpSp->Parameters.Create.EaLength)
    {
        Status = NtfsPrepareEaUpdates(Create->Irp->AssociatedIrp.SystemBuffer,
                                      Create->IrpSp->Parameters.Create.EaLength,
                                      FALSE, &Eas, &EaCount, &EaErrorOffset);
        if (!NT_SUCCESS(Status))
        {
            Create->Information = EaErrorOffset;
            return Status;
        }
    }

    Status = NtfsMakeFile(Create, Eas, EaCount);
    if (Eas)
        ExFreePoolWithTag(Eas, TAG_NTFS);
    if (!NT_SUCCESS(Status))
    {
        Create->Information = FILE_DOES_NOT_EXIST;
        return Status;
    }
    if (StreamCut)
        Name->Length = FullLength;
    Create->Directory = !Create->NamedStream && NtfsIsDirectoryRecord(Create->File);
    return STATUS_SUCCESS;
}
