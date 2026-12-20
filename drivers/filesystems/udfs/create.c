/*
 * PROJECT:     LiberNT UDF file system driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Opening files, directories and the volume
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "udfsp.h"

#define UDFS_WRITE_ACCESS (FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES | \
                           DELETE | WRITE_DAC | WRITE_OWNER | FILE_DELETE_CHILD)
#define UDFS_READ_ACCESS  (FILE_GENERIC_READ | FILE_GENERIC_EXECUTE)

static
PUDFS_CCB
UdfsAllocateCcb(
    _In_ PCUNICODE_STRING Prefix,
    _In_ PCUNICODE_STRING Name)
{
    PUDFS_CCB Ccb;
    USHORT Length;
    BOOLEAN Separator;

    Separator = Prefix->Length != 0 && Name->Length != 0 &&
                Prefix->Buffer[Prefix->Length / sizeof(WCHAR) - 1] != L'\\' && Name->Buffer[0] != L'\\';
    if ((ULONG)Prefix->Length + Name->Length + sizeof(WCHAR) * 2 > MAXUSHORT) return NULL;
    Length = Prefix->Length + Name->Length + (Separator ? sizeof(WCHAR) : 0);

    Ccb = ExAllocatePoolZero(PagedPool, sizeof(UDFS_CCB) + Length + sizeof(WCHAR), TAG_UDFS);
    if (Ccb == NULL) return NULL;

    Ccb->Signature = UDFS_CCB_SIGNATURE;
    Ccb->FullName.Buffer = (PWCHAR)(Ccb + 1);
    Ccb->FullName.MaximumLength = Length + sizeof(WCHAR);
    RtlAppendUnicodeStringToString(&Ccb->FullName, Prefix);
    if (Separator) RtlAppendUnicodeToString(&Ccb->FullName, L"\\");
    RtlAppendUnicodeStringToString(&Ccb->FullName, Name);
    if (Ccb->FullName.Length == 0) RtlAppendUnicodeToString(&Ccb->FullName, L"\\");
    Ccb->Cursor = UDFS_CURSOR_DOT;
    return Ccb;
}

static
NTSTATUS
UdfsOpenVolume(
    _In_ PUDFS_VCB Vcb,
    _In_ PIO_STACK_LOCATION Stack,
    _In_ PFILE_OBJECT FileObject,
    _Out_ PULONG_PTR Information)
{
    UNICODE_STRING Empty = RTL_CONSTANT_STRING(L"");
    ULONG Disposition = Stack->Parameters.Create.Options >> 24;
    ACCESS_MASK Access = Stack->Parameters.Create.SecurityContext->DesiredAccess;
    PUDFS_FCB Fcb;
    PUDFS_CCB Ccb;
    NTSTATUS Status;

    if (Disposition != FILE_OPEN && Disposition != FILE_OPEN_IF) return STATUS_ACCESS_DENIED;
    if (Stack->Parameters.Create.Options & FILE_DIRECTORY_FILE) return STATUS_NOT_A_DIRECTORY;

    if (Vcb->VolumeFcb == NULL)
    {
        Vcb->VolumeFcb = UdfsCreateVolumeFcb(Vcb);
        if (Vcb->VolumeFcb == NULL) return STATUS_INSUFFICIENT_RESOURCES;
        UdfsReferenceVcb(Vcb);
    }
    else
    {
        UdfsReferenceFcb(Vcb->VolumeFcb);
    }
    Fcb = Vcb->VolumeFcb;

    if (Fcb->OpenHandles != 0)
    {
        Status = IoCheckShareAccess(Access, Stack->Parameters.Create.ShareAccess, FileObject, &Fcb->ShareAccess, TRUE);
        if (!NT_SUCCESS(Status))
        {
            ExReleaseResourceLite(&Vcb->Resource);
            UdfsDereferenceFcb(Fcb);
            ExAcquireResourceExclusiveLite(&Vcb->Resource, TRUE);
            return Status;
        }
    }
    else
    {
        IoSetShareAccess(Access, Stack->Parameters.Create.ShareAccess, FileObject, &Fcb->ShareAccess);
    }

    Ccb = UdfsAllocateCcb(&Empty, &Empty);
    if (Ccb == NULL)
    {
        IoRemoveShareAccess(FileObject, &Fcb->ShareAccess);
        ExReleaseResourceLite(&Vcb->Resource);
        UdfsDereferenceFcb(Fcb);
        ExAcquireResourceExclusiveLite(&Vcb->Resource, TRUE);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    FileObject->FsContext = Fcb;
    FileObject->FsContext2 = Ccb;
    FileObject->SectionObjectPointer = &Fcb->SectionObjectPointers;
    FileObject->Vpb = Vcb->Vpb;
    FileObject->Flags |= FO_NO_INTERMEDIATE_BUFFERING;

    Fcb->OpenHandles++;
    Vcb->OpenHandles++;
    *Information = FILE_OPENED;
    return STATUS_SUCCESS;
}

static
NTSTATUS
UdfsCreateWorker(
    _In_ PUDFS_VCB Vcb,
    _In_ PIRP Irp,
    _Out_ PULONG_PTR Information)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = Stack->FileObject;
    PFILE_OBJECT Related = FileObject->RelatedFileObject;
    PACCESS_STATE AccessState = Stack->Parameters.Create.SecurityContext->AccessState;
    ACCESS_MASK Access = Stack->Parameters.Create.SecurityContext->DesiredAccess;
    ULONG Options = Stack->Parameters.Create.Options & FILE_VALID_OPTION_FLAGS;
    ULONG Disposition = Stack->Parameters.Create.Options >> 24;
    BOOLEAN TargetDirectory = BooleanFlagOn(Stack->Flags, SL_OPEN_TARGET_DIRECTORY);
    UNICODE_STRING Remaining = FileObject->FileName;
    UNICODE_STRING Prefix = RTL_CONSTANT_STRING(L"");
    UNICODE_STRING Component, OpenedName = FileObject->FileName;
    BOOLEAN TrailingSlash = FALSE;
    UDF_LB_ADDR Location, Parent;
    UCHAR Characteristics = 0;
    PUDFS_FCB Fcb = NULL, Directory;
    PUDFS_CCB Ccb;
    UDFS_DIRENT Entry;
    NTSTATUS Status;

    *Information = 0;

    if (Stack->Flags & SL_OPEN_PAGING_FILE) return STATUS_ACCESS_DENIED;
    if (Options & FILE_OPEN_BY_FILE_ID)
    {
        ULONGLONG FileId;

        if (Remaining.Length != sizeof(FileId)) return STATUS_INVALID_PARAMETER;
        RtlCopyMemory(&FileId, Remaining.Buffer, sizeof(FileId));
        if ((FileId >> 32) > MAXUSHORT) return STATUS_INVALID_PARAMETER;
        Location.Block = (ULONG)FileId;
        Location.Partition = (USHORT)(FileId >> 32);
        Status = UdfsGetFcb(Vcb, &Location, &Vcb->Root, 0, &Fcb);
        if (!NT_SUCCESS(Status)) return (Status == STATUS_FILE_CORRUPT_ERROR) ? STATUS_INVALID_PARAMETER : Status;
        RtlInitEmptyUnicodeString(&OpenedName, NULL, 0);
        goto Opened;
    }

    if (Related != NULL && Related->FsContext != NULL &&
        ((PUDFS_FCB)Related->FsContext)->Volume && Remaining.Length == 0)
    {
        return UdfsOpenVolume(Vcb, Stack, FileObject, Information);
    }
    if (Related == NULL && Remaining.Length == 0) return UdfsOpenVolume(Vcb, Stack, FileObject, Information);

    if (Related != NULL)
    {
        PUDFS_FCB RelatedFcb = Related->FsContext;
        PUDFS_CCB RelatedCcb = Related->FsContext2;

        if (RelatedFcb == NULL || RelatedFcb->Signature != UDFS_FCB_SIGNATURE || RelatedCcb == NULL) return STATUS_INVALID_PARAMETER;
        if (RelatedFcb->Volume) return STATUS_INVALID_PARAMETER;
        if (Remaining.Length != 0 && Remaining.Buffer[0] == L'\\') return STATUS_OBJECT_NAME_INVALID;
        if (Remaining.Length != 0 && !RelatedFcb->Directory) return STATUS_OBJECT_PATH_NOT_FOUND;
        Location = RelatedFcb->Icb.Location;
        Parent = RelatedFcb->Parent;
        Prefix = RelatedCcb->FullName;
    }
    else
    {
        if (Remaining.Buffer[0] != L'\\') return STATUS_OBJECT_NAME_INVALID;
        Location = Vcb->Root;
        Parent = Vcb->Root;
    }

    while (Remaining.Length != 0 && Remaining.Buffer[0] == L'\\')
    {
        Remaining.Buffer++;
        Remaining.Length -= sizeof(WCHAR);
        if (Related != NULL) break;
    }
    if (Remaining.Length >= sizeof(WCHAR) && Remaining.Buffer[Remaining.Length / sizeof(WCHAR) - 1] == L'\\')
    {
        TrailingSlash = TRUE;
        Remaining.Length -= sizeof(WCHAR);
        if (Remaining.Length != 0 && Remaining.Buffer[Remaining.Length / sizeof(WCHAR) - 1] == L'\\')
            return STATUS_OBJECT_NAME_INVALID;
    }
    if (TargetDirectory || Disposition == FILE_CREATE) return STATUS_ACCESS_DENIED;

    Status = UdfsGetFcb(Vcb, &Location, &Parent, 0, &Directory);
    if (!NT_SUCCESS(Status)) return Status;

    while (Remaining.Length != 0)
    {
        BOOLEAN Last;
        USHORT Index;

        for (Index = 0; Index < Remaining.Length / sizeof(WCHAR) && Remaining.Buffer[Index] != L'\\'; Index++);
        Component.Buffer = Remaining.Buffer;
        Component.Length = Component.MaximumLength = Index * sizeof(WCHAR);
        Last = (Component.Length == Remaining.Length);
        Remaining.Buffer += Index + (Last ? 0 : 1);
        Remaining.Length -= Component.Length + (Last ? 0 : sizeof(WCHAR));

        if (Component.Length == 0 || Component.Length > UDFS_MAX_NAME * sizeof(WCHAR))
        {
            Status = STATUS_OBJECT_NAME_INVALID;
            break;
        }
        if (!Directory->Directory)
        {
            Status = STATUS_OBJECT_PATH_NOT_FOUND;
            break;
        }

        Status = UdfsLookup(Vcb, Directory, &Component, &Entry);
        if (Status == STATUS_OBJECT_NAME_NOT_FOUND)
        {
            if (!Last)
                Status = STATUS_OBJECT_PATH_NOT_FOUND;
            else if (Disposition != FILE_OPEN && Disposition != FILE_OVERWRITE)
                Status = STATUS_ACCESS_DENIED;
            break;
        }
        if (!NT_SUCCESS(Status)) break;

        Parent = Directory->Icb.Location;
        Characteristics = Entry.Characteristics;
        ExReleaseResourceLite(&Vcb->Resource);
        UdfsDereferenceFcb(Directory);
        ExAcquireResourceExclusiveLite(&Vcb->Resource, TRUE);
        Directory = NULL;

        Status = UdfsGetFcb(Vcb, &Entry.Icb, &Parent, Characteristics, &Directory);
        if (!NT_SUCCESS(Status))
        {
            if (!Last && Status != STATUS_INSUFFICIENT_RESOURCES) Status = STATUS_OBJECT_PATH_NOT_FOUND;
            break;
        }
    }

    if (!NT_SUCCESS(Status))
    {
        if (Directory != NULL)
        {
            ExReleaseResourceLite(&Vcb->Resource);
            UdfsDereferenceFcb(Directory);
            ExAcquireResourceExclusiveLite(&Vcb->Resource, TRUE);
        }
        return Status;
    }
    Fcb = Directory;

Opened:
#define UDFS_FAIL(s) do { Status = (s); goto Fail; } while (0)

    if ((Options & FILE_DIRECTORY_FILE) && !Fcb->Directory) UDFS_FAIL(STATUS_NOT_A_DIRECTORY);
    if ((Options & FILE_NON_DIRECTORY_FILE) && Fcb->Directory) UDFS_FAIL(STATUS_FILE_IS_A_DIRECTORY);
    if (TrailingSlash && !Fcb->Directory) UDFS_FAIL(STATUS_OBJECT_NAME_INVALID);
    if (Disposition == FILE_CREATE) UDFS_FAIL(STATUS_OBJECT_NAME_COLLISION);
    if (Disposition == FILE_OVERWRITE || Disposition == FILE_OVERWRITE_IF || Disposition == FILE_SUPERSEDE)
        UDFS_FAIL(STATUS_ACCESS_DENIED);
    if (Options & FILE_DELETE_ON_CLOSE) UDFS_FAIL(STATUS_ACCESS_DENIED);
    if (Access & UDFS_WRITE_ACCESS) UDFS_FAIL(STATUS_ACCESS_DENIED);

    if (Access & MAXIMUM_ALLOWED)
    {
        Access = (Access & ~MAXIMUM_ALLOWED) | UDFS_READ_ACCESS;
        if (AccessState != NULL)
        {
            AccessState->PreviouslyGrantedAccess |= UDFS_READ_ACCESS;
            AccessState->RemainingDesiredAccess &= ~(MAXIMUM_ALLOWED | UDFS_READ_ACCESS);
        }
    }

    if (Fcb->OpenHandles != 0)
    {
        Status = IoCheckShareAccess(Access, Stack->Parameters.Create.ShareAccess, FileObject, &Fcb->ShareAccess, FALSE);
        if (!NT_SUCCESS(Status)) goto Fail;
    }

    Ccb = UdfsAllocateCcb(&Prefix, &OpenedName);
    if (Ccb == NULL) UDFS_FAIL(STATUS_INSUFFICIENT_RESOURCES);

#undef UDFS_FAIL

    if (Fcb->OpenHandles != 0)
        IoUpdateShareAccess(FileObject, &Fcb->ShareAccess);
    else
        IoSetShareAccess(Access, Stack->Parameters.Create.ShareAccess, FileObject, &Fcb->ShareAccess);

    FileObject->FsContext = Fcb;
    FileObject->FsContext2 = Ccb;
    FileObject->SectionObjectPointer = &Fcb->SectionObjectPointers;
    FileObject->Vpb = Vcb->Vpb;
    if (!Fcb->Directory && !(Options & FILE_NO_INTERMEDIATE_BUFFERING)) FileObject->Flags |= FO_CACHE_SUPPORTED;

    Fcb->OpenHandles++;
    Vcb->OpenHandles++;
    *Information = FILE_OPENED;
    return STATUS_SUCCESS;

Fail:
    ExReleaseResourceLite(&Vcb->Resource);
    UdfsDereferenceFcb(Fcb);
    ExAcquireResourceExclusiveLite(&Vcb->Resource, TRUE);
    return Status;
}

NTSTATUS
NTAPI
UdfsDispatchCreate(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PUDFS_VCB Vcb;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (UdfsIsFsDevice(DeviceObject)) return UdfsCompleteRequest(Irp, STATUS_SUCCESS, FILE_OPENED);

    Vcb = UdfsDeviceVcb(DeviceObject);
    if (Vcb == NULL) return UdfsCompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&Vcb->Resource, TRUE);

    if (Vcb->Dismounted)
        Status = STATUS_VOLUME_DISMOUNTED;
    else if (Vcb->Locked)
        Status = STATUS_ACCESS_DENIED;
    else
        Status = UdfsCreateWorker(Vcb, Irp, &Information);

    ExReleaseResourceLite(&Vcb->Resource);
    KeLeaveCriticalRegion();

    return UdfsCompleteRequest(Irp, Status, NT_SUCCESS(Status) ? Information : 0);
}
