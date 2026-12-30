/*
 * PROJECT:     LiberNT UDF file system driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Directory enumeration and change notification
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "udfsp.h"

typedef struct _UDFS_LISTED
{
    PCUNICODE_STRING Name;
    PCUNICODE_STRING OriginalName;
    ULONGLONG Cursor;
    ULONGLONG FileId;
    UDFS_ICB Icb;
    ULONG Attributes;
} UDFS_LISTED, *PUDFS_LISTED;

static
ULONG
UdfsEntryFixedSize(
    _In_ FILE_INFORMATION_CLASS Class)
{
    switch (Class)
    {
        case FileDirectoryInformation: return FIELD_OFFSET(FILE_DIRECTORY_INFORMATION, FileName);
        case FileFullDirectoryInformation: return FIELD_OFFSET(FILE_FULL_DIR_INFORMATION, FileName);
        case FileBothDirectoryInformation: return FIELD_OFFSET(FILE_BOTH_DIR_INFORMATION, FileName);
        case FileNamesInformation: return FIELD_OFFSET(FILE_NAMES_INFORMATION, FileName);
        case FileIdBothDirectoryInformation: return FIELD_OFFSET(FILE_ID_BOTH_DIR_INFORMATION, FileName);
        case FileIdFullDirectoryInformation: return FIELD_OFFSET(FILE_ID_FULL_DIR_INFORMATION, FileName);
        default: return 0;
    }
}

static
VOID
UdfsFillEntry(
    _In_ PUDFS_VCB Vcb,
    _In_ FILE_INFORMATION_CLASS Class,
    _In_ PUDFS_LISTED Listed,
    _Out_writes_bytes_(Fixed + Copied) PUCHAR Entry,
    _In_ ULONG Fixed,
    _In_ ULONG Copied)
{
    LARGE_INTEGER Creation, Access, Write, Change, EndOfFile, Allocation;
    BOOLEAN Directory = BooleanFlagOn(Listed->Attributes, FILE_ATTRIBUTE_DIRECTORY);

    RtlZeroMemory(Entry, Fixed);

    Creation = UdfsTime(Listed->Icb.HasCreationTime ? &Listed->Icb.CreationTime : &Listed->Icb.ModificationTime);
    Access = UdfsTime(&Listed->Icb.AccessTime);
    Write = UdfsTime(&Listed->Icb.ModificationTime);
    Change = UdfsTime(&Listed->Icb.AttributeTime);
    EndOfFile.QuadPart = Directory ? 0 : (LONGLONG)Listed->Icb.InformationLength;
    Allocation.QuadPart = Directory ? 0 :
        (LONGLONG)((Listed->Icb.InformationLength + Vcb->BlockSize - 1) & ~((ULONGLONG)Vcb->BlockSize - 1));

#define UDFS_FILL_COMMON(Info) \
    do { \
        (Info)->FileIndex = (ULONG)Listed->Cursor; \
        (Info)->CreationTime = Creation; \
        (Info)->LastAccessTime = Access; \
        (Info)->LastWriteTime = Write; \
        (Info)->ChangeTime = Change; \
        (Info)->EndOfFile = EndOfFile; \
        (Info)->AllocationSize = Allocation; \
        (Info)->FileAttributes = Listed->Attributes; \
        (Info)->FileNameLength = Listed->Name->Length; \
        RtlCopyMemory((Info)->FileName, Listed->Name->Buffer, Copied); \
    } while (0)

    switch (Class)
    {
        case FileDirectoryInformation:
            UDFS_FILL_COMMON((PFILE_DIRECTORY_INFORMATION)Entry);
            break;
        case FileFullDirectoryInformation:
            UDFS_FILL_COMMON((PFILE_FULL_DIR_INFORMATION)Entry);
            break;
        case FileBothDirectoryInformation:
            UDFS_FILL_COMMON((PFILE_BOTH_DIR_INFORMATION)Entry);
            if (Listed->Cursor >= UDFS_CURSOR_FIRST)
                UdfsShortName(Listed->OriginalName, ((PFILE_BOTH_DIR_INFORMATION)Entry)->ShortName,
                              &((PFILE_BOTH_DIR_INFORMATION)Entry)->ShortNameLength);
            break;
        case FileIdBothDirectoryInformation:
            UDFS_FILL_COMMON((PFILE_ID_BOTH_DIR_INFORMATION)Entry);
            if (Listed->Cursor >= UDFS_CURSOR_FIRST)
                UdfsShortName(Listed->OriginalName, ((PFILE_ID_BOTH_DIR_INFORMATION)Entry)->ShortName,
                              &((PFILE_ID_BOTH_DIR_INFORMATION)Entry)->ShortNameLength);
            ((PFILE_ID_BOTH_DIR_INFORMATION)Entry)->FileId.QuadPart = (LONGLONG)Listed->FileId;
            break;
        case FileIdFullDirectoryInformation:
            UDFS_FILL_COMMON((PFILE_ID_FULL_DIR_INFORMATION)Entry);
            ((PFILE_ID_FULL_DIR_INFORMATION)Entry)->FileId.QuadPart = (LONGLONG)Listed->FileId;
            break;
        case FileNamesInformation:
            ((PFILE_NAMES_INFORMATION)Entry)->FileIndex = (ULONG)Listed->Cursor;
            ((PFILE_NAMES_INFORMATION)Entry)->FileNameLength = Listed->Name->Length;
            RtlCopyMemory(((PFILE_NAMES_INFORMATION)Entry)->FileName, Listed->Name->Buffer, Copied);
            break;
        default:
            ASSERT(FALSE);
            break;
    }

#undef UDFS_FILL_COMMON
}

static
BOOLEAN
UdfsPatternMatches(
    _In_ PUDFS_CCB Ccb,
    _In_ PCUNICODE_STRING Name)
{
    if (Ccb->SearchPattern.Length == 0) return TRUE;
    if (Ccb->PatternHasWildcards) return FsRtlIsNameInExpression(&Ccb->SearchPattern, (PUNICODE_STRING)Name, TRUE, NULL);
    return RtlEqualUnicodeString(&Ccb->SearchPattern, Name, TRUE);
}

static
NTSTATUS
UdfsNextListed(
    _In_ PUDFS_FCB Fcb,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length,
    _In_ ULONGLONG Cursor,
    _Inout_ PUDFS_DIRENT Entry,
    _Out_ PUDFS_LISTED Listed)
{
    static const UNICODE_STRING Dot = RTL_CONSTANT_STRING(L".");
    static const UNICODE_STRING DotDot = RTL_CONSTANT_STRING(L"..");
    PUDFS_VCB Vcb = Fcb->Vcb;
    BOOLEAN IsRoot = (Fcb->Icb.Location.Block == Vcb->Root.Block && Fcb->Icb.Location.Partition == Vcb->Root.Partition);
    UDF_LB_ADDR Location;
    NTSTATUS Status;

    RtlZeroMemory(Listed, sizeof(*Listed));

    if (Cursor < UDFS_CURSOR_FIRST && !IsRoot)
    {
        Location = (Cursor == UDFS_CURSOR_DOT) ? Fcb->Icb.Location : Fcb->Parent;
        Status = UdfsLoadIcb(Vcb, &Location, &Listed->Icb);
        if (!NT_SUCCESS(Status)) return Status;
        Listed->Name = (Cursor == UDFS_CURSOR_DOT) ? &Dot : &DotDot;
        Listed->Cursor = Cursor;
        Listed->FileId = UdfsFileId(&Location);
        Listed->Attributes = UdfsAttributes(&Listed->Icb, 0);
        return STATUS_SUCCESS;
    }

    Cursor = max(Cursor, UDFS_CURSOR_FIRST) - UDFS_CURSOR_FIRST;
    for (;;)
    {
        Status = UdfsNextDirent(Data, Length, Cursor, Entry);
        if (!NT_SUCCESS(Status)) return Status;
        if (!(Entry->Characteristics & (UDF_FID_DELETED | UDF_FID_PARENT))) break;
        Cursor = Entry->Next;
    }

    Status = UdfsLoadIcb(Vcb, &Entry->Icb, &Listed->Icb);
    if (!NT_SUCCESS(Status)) return Status;
    Listed->Name = &Entry->Name;
    Listed->OriginalName = &Entry->OriginalName;
    Listed->Cursor = Cursor + UDFS_CURSOR_FIRST;
    Listed->FileId = UdfsFileId(&Entry->Icb);
    Listed->Attributes = UdfsAttributes(&Listed->Icb, Entry->Characteristics);
    return STATUS_SUCCESS;
}

static
NTSTATUS
UdfsQueryDirectory(
    _In_ PUDFS_FCB Fcb,
    _In_ PUDFS_CCB Ccb,
    _In_ PIRP Irp,
    _Out_ PULONG_PTR Information)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    FILE_INFORMATION_CLASS Class = Stack->Parameters.QueryDirectory.FileInformationClass;
    PUNICODE_STRING Pattern = Stack->Parameters.QueryDirectory.FileName;
    ULONG Length = Stack->Parameters.QueryDirectory.Length;
    BOOLEAN Restart = BooleanFlagOn(Stack->Flags, SL_RESTART_SCAN);
    BOOLEAN Single = BooleanFlagOn(Stack->Flags, SL_RETURN_SINGLE_ENTRY);
    ULONG Fixed = UdfsEntryFixedSize(Class);
    PUCHAR Buffer, Previous = NULL, Data = NULL;
    ULONG Used = 0, DataLength = 0;
    PUDFS_DIRENT Entry;
    NTSTATUS Status = STATUS_SUCCESS;

    *Information = 0;
    if (Fixed == 0) return STATUS_INVALID_INFO_CLASS;
    if (Length < Fixed) return STATUS_INFO_LENGTH_MISMATCH;

    Buffer = (Irp->MdlAddress != NULL) ? MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority) : Irp->UserBuffer;
    if (Buffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    if (!Ccb->SearchStarted || (Restart && Pattern != NULL && Pattern->Length != 0))
    {
        if (Ccb->SearchPattern.Buffer != NULL) ExFreePoolWithTag(Ccb->SearchPattern.Buffer, TAG_UDFS);
        RtlInitEmptyUnicodeString(&Ccb->SearchPattern, NULL, 0);
        Ccb->PatternHasWildcards = FALSE;

        if (Pattern != NULL && Pattern->Length != 0 &&
            !(Pattern->Length == sizeof(WCHAR) && Pattern->Buffer[0] == L'*'))
        {
            Ccb->SearchPattern.Buffer = ExAllocatePoolWithTag(PagedPool, Pattern->Length, TAG_UDFS);
            if (Ccb->SearchPattern.Buffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;
            Ccb->SearchPattern.MaximumLength = Pattern->Length;
            RtlUpcaseUnicodeString(&Ccb->SearchPattern, Pattern, FALSE);
            Ccb->PatternHasWildcards = FsRtlDoesNameContainWildCards(&Ccb->SearchPattern);
        }

        Ccb->SearchStarted = TRUE;
        Ccb->ReturnedAny = FALSE;
        Ccb->Cursor = UDFS_CURSOR_DOT;
    }
    else if (Restart)
    {
        Ccb->ReturnedAny = FALSE;
        Ccb->Cursor = UDFS_CURSOR_DOT;
    }

    Entry = ExAllocatePoolWithTag(PagedPool, sizeof(*Entry), TAG_UDFS);
    if (Entry == NULL) return STATUS_INSUFFICIENT_RESOURCES;
    Status = UdfsReadDirectory(Fcb->Vcb, &Fcb->Icb, &Data, &DataLength);

    while (NT_SUCCESS(Status))
    {
        UDFS_LISTED Listed;
        ULONG Aligned, Needed, Copied;

        Status = UdfsNextListed(Fcb, Data, DataLength, Ccb->Cursor, Entry, &Listed);
        if (!NT_SUCCESS(Status)) break;

        if (!UdfsPatternMatches(Ccb, Listed.Name))
        {
            Ccb->Cursor = (Listed.Cursor < UDFS_CURSOR_FIRST) ? Listed.Cursor + 1 : Entry->Next + UDFS_CURSOR_FIRST;
            UdfsFreeIcb(&Listed.Icb);
            continue;
        }

        Aligned = ALIGN_UP_BY(Used, sizeof(LONGLONG));
        Needed = Fixed + Listed.Name->Length;

        if (Used != 0 && (Aligned > Length || Needed > Length - Aligned))
        {
            UdfsFreeIcb(&Listed.Icb);
            break;
        }

        if (Used == 0 && Needed > Length)
        {
            Copied = Length - Fixed;
            UdfsFillEntry(Fcb->Vcb, Class, &Listed, Buffer, Fixed, Copied & ~(sizeof(WCHAR) - 1));
            UdfsFreeIcb(&Listed.Icb);
            *Information = Length;
            Status = STATUS_BUFFER_OVERFLOW;
            goto Done;
        }

        if (Previous != NULL) *(PULONG)Previous = Aligned - (ULONG)(Previous - Buffer);
        UdfsFillEntry(Fcb->Vcb, Class, &Listed, Buffer + Aligned, Fixed, Listed.Name->Length);
        Previous = Buffer + Aligned;
        Used = Aligned + Needed;

        Ccb->Cursor = (Listed.Cursor < UDFS_CURSOR_FIRST) ? Listed.Cursor + 1 : Entry->Next + UDFS_CURSOR_FIRST;
        Ccb->ReturnedAny = TRUE;
        UdfsFreeIcb(&Listed.Icb);

        if (Single) break;
    }

    if (Used != 0)
    {
        *Information = Used;
        Status = STATUS_SUCCESS;
    }
    else if (Status == STATUS_NO_MORE_ENTRIES)
    {
        Status = Ccb->ReturnedAny ? STATUS_NO_MORE_FILES : STATUS_NO_SUCH_FILE;
    }

Done:
    if (Data != NULL) ExFreePoolWithTag(Data, TAG_UDFS_IO);
    ExFreePoolWithTag(Entry, TAG_UDFS);
    return Status;
}

NTSTATUS
NTAPI
UdfsDispatchDirectoryControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = Stack->FileObject;
    PUDFS_FCB Fcb = FileObject ? FileObject->FsContext : NULL;
    PUDFS_CCB Ccb = FileObject ? FileObject->FsContext2 : NULL;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (UdfsIsFsDevice(DeviceObject) || Fcb == NULL || Ccb == NULL)
        return UdfsCompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    if (!Fcb->Directory) return UdfsCompleteRequest(Irp, STATUS_INVALID_PARAMETER, 0);
    if (Fcb->Vcb->Dismounted) return UdfsCompleteRequest(Irp, STATUS_VOLUME_DISMOUNTED, 0);

    switch (Stack->MinorFunction)
    {
        case IRP_MN_QUERY_DIRECTORY:
            KeEnterCriticalRegion();
            ExAcquireResourceExclusiveLite(&Fcb->MainResource, TRUE);
            Status = UdfsQueryDirectory(Fcb, Ccb, Irp, &Information);
            ExReleaseResourceLite(&Fcb->MainResource);
            KeLeaveCriticalRegion();
            return UdfsCompleteRequest(Irp, Status, Information);

        case IRP_MN_NOTIFY_CHANGE_DIRECTORY:
            FsRtlNotifyFullChangeDirectory(Fcb->Vcb->NotifySync,
                                           &Fcb->Vcb->DirNotifyList,
                                           Ccb,
                                           (PSTRING)&Ccb->FullName,
                                           BooleanFlagOn(Stack->Flags, SL_WATCH_TREE),
                                           FALSE,
                                           Stack->Parameters.NotifyDirectory.CompletionFilter,
                                           Irp,
                                           NULL,
                                           NULL);
            return STATUS_PENDING;

        default:
            return UdfsCompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
}
