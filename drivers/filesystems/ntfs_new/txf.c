/*
 * PROJECT:     LiberNT NTFS file system driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Transactional NTFS: transacted namespace, data isolation and KTM enlistment
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntfspch.h"
#include <ndk/rtlfuncs.h>

#define NTFS_TXF_STAGING_ROOT L"\\$Extend\\$TxfStaging"
#define NTFS_TXF_COPY_CHUNK (64 * 1024)
#define NTFS_TXF_WRITE_ACCESS (FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_ATTRIBUTES | \
                               FILE_WRITE_EA | WRITE_DAC | WRITE_OWNER | MAXIMUM_ALLOWED)
#define NTFS_TXF_MODIFY_ACCESS (NTFS_TXF_WRITE_ACCESS | DELETE)
#define TAG_NTFS_TXF 'fxTN'
#define NTFS_TXF_LOG_SIGNATURE 0x474F4C54
#define NTFS_TXF_LOG_VERSION 1
#define NTFS_TXF_LOG_PREPARED 1
#define NTFS_TXF_LOG_COMMITTED 2
#define NTFS_TXF_LOG_HEADER_SIZE 512
#define NTFS_TXF_LOG_MAX_SIZE (64 * 1024 * 1024)

typedef enum _NTFS_TXF_KIND
{
    NtfsTxfCreated,
    NtfsTxfShadow,
    NtfsTxfDeleted,
    NtfsTxfRenamed,
    NtfsTxfLinked,
    NtfsTxfLocked
} NTFS_TXF_KIND;

typedef enum _NTFS_TXF_VIEW
{
    NtfsTxfViewCommitted,
    NtfsTxfViewMapped,
    NtfsTxfViewHidden,
    NtfsTxfViewHiddenParent
} NTFS_TXF_VIEW;

typedef struct _NTFS_TXF_CHANGE
{
    LIST_ENTRY Link;
    NTFS_TXF_KIND Kind;
    BOOLEAN Directory;
    ULONG Users;
    ULONGLONG FileReference;
    ULONGLONG Identity;
    UNICODE_STRING Name;
    UNICODE_STRING Source;
    UNICODE_STRING Physical;
} NTFS_TXF_CHANGE, *PNTFS_TXF_CHANGE;

typedef struct _NTFS_TXF_LOG_HEADER
{
    ULONG Signature;
    ULONG Version;
    ULONG State;
    ULONG Count;
    ULONG RecordBytes;
    ULONG Checksum;
} NTFS_TXF_LOG_HEADER, *PNTFS_TXF_LOG_HEADER;

typedef struct _NTFS_TXF_LOG_RECORD
{
    ULONG Kind;
    ULONG Directory;
    ULONGLONG Identity;
    USHORT NameLength;
    USHORT SourceLength;
    USHORT PhysicalLength;
    USHORT Reserved;
} NTFS_TXF_LOG_RECORD, *PNTFS_TXF_LOG_RECORD;

typedef struct _NTFS_TXF_READER
{
    LIST_ENTRY Link;
    ULONGLONG FileReference;
    ULONG Count;
} NTFS_TXF_READER, *PNTFS_TXF_READER;

typedef struct _NTFS_TXF_TRANSACTION
{
    LIST_ENTRY Link;
    LONG References;
    PVolumeContextBlock VolCB;
    PKTRANSACTION Transaction;
    HANDLE EnlistmentHandle;
    ULONG Id;
    LONG NextStage;
    LIST_ENTRY Changes;
    LIST_ENTRY Readers;
    PETHREAD ActiveThread;
    PNTFS_TXF_LOG_HEADER Log;
    ULONG LogSize;
    HANDLE LogHandle;
    BOOLEAN Prepared;
    BOOLEAN Ending;
} NTFS_TXF_TRANSACTION, *PNTFS_TXF_TRANSACTION;

typedef struct _NTFS_TXF_STAGING_WORK
{
    WORK_QUEUE_ITEM Item;
    KEVENT Done;
    PVolumeContextBlock VolCB;
    NTSTATUS Status;
} NTFS_TXF_STAGING_WORK, *PNTFS_TXF_STAGING_WORK;

typedef struct _NTFS_TXF_INFO
{
    BOOLEAN Directory;
    ULONGLONG FileReference;
} NTFS_TXF_INFO, *PNTFS_TXF_INFO;

static PKRESOURCEMANAGER NtfsTxfResourceManager;

static const UNICODE_STRING NtfsTxfStagingRoot = RTL_CONSTANT_STRING(NTFS_TXF_STAGING_ROOT);

/* STRINGS ********************************************************************/

static
VOID
NtfsTxfFreeString(_Inout_ PUNICODE_STRING String)
{
    if (String->Buffer)
        ExFreePoolWithTag(String->Buffer, TAG_NTFS_TXF);
    String->Buffer = NULL;
    String->Length = String->MaximumLength = 0;
}

static
NTSTATUS
NtfsTxfJoin(_Out_ PUNICODE_STRING Result,
            _In_ PCUNICODE_STRING First,
            _In_opt_ PCWSTR Separator,
            _In_reads_bytes_opt_(SecondLength) PCWSTR Second,
            _In_ USHORT SecondLength)
{
    ULONG Length = (ULONG)First->Length + (Separator ? sizeof(WCHAR) : 0) + SecondLength;

    Result->Buffer = NULL;
    Result->Length = Result->MaximumLength = 0;
    if (Length > MAXUSHORT)
        return STATUS_NAME_TOO_LONG;
    Result->Buffer = ExAllocatePoolWithTag(PagedPool, max(Length, sizeof(WCHAR)), TAG_NTFS_TXF);
    if (!Result->Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Result->Buffer, First->Buffer, First->Length);
    Result->Length = First->Length;
    if (Separator)
    {
        Result->Buffer[Result->Length / sizeof(WCHAR)] = *Separator;
        Result->Length += sizeof(WCHAR);
    }
    if (SecondLength)
        RtlCopyMemory((PUCHAR)Result->Buffer + Result->Length, Second, SecondLength);
    Result->Length += SecondLength;
    Result->MaximumLength = (USHORT)max(Length, sizeof(WCHAR));
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsTxfCopy(_Out_ PUNICODE_STRING Result,
            _In_ PCUNICODE_STRING Source)
{
    return NtfsTxfJoin(Result, Source, NULL, NULL, 0);
}

static
NTSTATUS
NtfsTxfChild(_Out_ PUNICODE_STRING Result,
             _In_ PCUNICODE_STRING Parent,
             _In_reads_bytes_(LeafLength) PCWSTR Leaf,
             _In_ USHORT LeafLength)
{
    static const WCHAR Backslash = L'\\';

    if (Parent->Length == sizeof(WCHAR) && Parent->Buffer[0] == L'\\')
        return NtfsTxfJoin(Result, Parent, NULL, Leaf, LeafLength);
    return NtfsTxfJoin(Result, Parent, &Backslash, Leaf, LeafLength);
}

static
BOOLEAN
NtfsTxfEqual(_In_ PCUNICODE_STRING Left,
             _In_ PCUNICODE_STRING Right)
{
    return RtlEqualUnicodeString(Left, Right, TRUE);
}

static
BOOLEAN
NtfsTxfUnder(_In_ PCUNICODE_STRING Directory,
             _In_ PCUNICODE_STRING Path)
{
    if (Directory->Length == sizeof(WCHAR) && Directory->Buffer[0] == L'\\')
        return Path->Length > sizeof(WCHAR) && Path->Buffer[0] == L'\\';
    return Path->Length > Directory->Length &&
           Path->Buffer[Directory->Length / sizeof(WCHAR)] == L'\\' &&
           RtlPrefixUnicodeString(Directory, Path, TRUE);
}

static
VOID
NtfsTxfSplit(_In_ PCUNICODE_STRING Path,
             _Out_ PUNICODE_STRING Parent,
             _Out_ PUNICODE_STRING Leaf)
{
    USHORT Index = Path->Length / sizeof(WCHAR);

    while (Index != 0 && Path->Buffer[Index - 1] != L'\\')
        Index--;
    Leaf->Buffer = Path->Buffer + Index;
    Leaf->Length = Leaf->MaximumLength = Path->Length - Index * sizeof(WCHAR);
    Parent->Buffer = Path->Buffer;
    Parent->Length = Parent->MaximumLength = (Index > 1) ? (Index - 1) * sizeof(WCHAR) : sizeof(WCHAR);
}

static
VOID
NtfsTxfSplitStream(_In_ PCUNICODE_STRING Path,
                   _Out_ PUNICODE_STRING Name,
                   _Out_ PUNICODE_STRING Stream)
{
    USHORT Index;

    for (Index = 0; Index < Path->Length / sizeof(WCHAR); Index++)
    {
        if (Path->Buffer[Index] == L':')
            break;
    }
    Name->Buffer = Path->Buffer;
    Name->Length = Name->MaximumLength = Index * sizeof(WCHAR);
    Stream->Buffer = Path->Buffer + Index;
    Stream->Length = Stream->MaximumLength = Path->Length - Index * sizeof(WCHAR);
}

static
BOOLEAN
NtfsTxfIsStaging(_In_ PCUNICODE_STRING Path)
{
    return NtfsTxfEqual(&NtfsTxfStagingRoot, Path) || NtfsTxfUnder(&NtfsTxfStagingRoot, Path);
}

/* TRANSACTION STATE **********************************************************/

static
VOID
NtfsTxfFreeChange(_In_ PNTFS_TXF_CHANGE Change)
{
    NtfsTxfFreeString(&Change->Name);
    NtfsTxfFreeString(&Change->Source);
    NtfsTxfFreeString(&Change->Physical);
    ExFreePoolWithTag(Change, TAG_NTFS_TXF);
}

static
VOID
NtfsTxfDereference(_In_ PNTFS_TXF_TRANSACTION Txf)
{
    if (InterlockedDecrement(&Txf->References) != 0)
        return;

    while (!IsListEmpty(&Txf->Changes))
        NtfsTxfFreeChange(CONTAINING_RECORD(RemoveHeadList(&Txf->Changes), NTFS_TXF_CHANGE, Link));
    while (!IsListEmpty(&Txf->Readers))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&Txf->Readers), NTFS_TXF_READER, Link), TAG_NTFS_TXF);
    if (Txf->LogHandle)
        ZwClose(Txf->LogHandle);
    if (Txf->Log)
        ExFreePoolWithTag(Txf->Log, TAG_NTFS_TXF);
    ObDereferenceObject(Txf->Transaction);
    ExFreePoolWithTag(Txf, TAG_NTFS_TXF);
}

static
BOOLEAN
NtfsTxfSkip(_In_ PNTFS_TXF_TRANSACTION Txf,
            _In_opt_ PNTFS_TXF_TRANSACTION Exclude)
{
    return Txf == Exclude || Txf->ActiveThread == PsGetCurrentThread();
}

static
NTFS_TXF_VIEW
NtfsTxfResolveLocked(_In_ PNTFS_TXF_TRANSACTION Txf,
                     _In_ PCUNICODE_STRING Name,
                     _Out_ PNTFS_TXF_CHANGE* Match)
{
    PLIST_ENTRY Entry;

    *Match = NULL;

    ASSERT(Txf != NULL);
    for (Entry = Txf->Changes.Blink; Entry != &Txf->Changes; Entry = Entry->Blink)
    {
        PNTFS_TXF_CHANGE Change = CONTAINING_RECORD(Entry, NTFS_TXF_CHANGE, Link);

        switch (Change->Kind)
        {
            case NtfsTxfCreated:
            case NtfsTxfShadow:
            case NtfsTxfRenamed:
            case NtfsTxfLinked:
                if (NtfsTxfEqual(&Change->Name, Name) ||
                    (Change->Directory && NtfsTxfUnder(&Change->Name, Name)))
                {
                    *Match = Change;
                    return NtfsTxfViewMapped;
                }
                if (Change->Kind == NtfsTxfRenamed)
                {
                    if (NtfsTxfEqual(&Change->Source, Name))
                        return NtfsTxfViewHidden;
                    if (Change->Directory && NtfsTxfUnder(&Change->Source, Name))
                        return NtfsTxfViewHiddenParent;
                }
                break;

            case NtfsTxfDeleted:
                if (NtfsTxfEqual(&Change->Name, Name))
                    return NtfsTxfViewHidden;
                if (Change->Directory && NtfsTxfUnder(&Change->Name, Name))
                    return NtfsTxfViewHiddenParent;
                break;

            case NtfsTxfLocked:
                break;
        }
    }
    return NtfsTxfViewCommitted;
}

static
NTSTATUS
NtfsTxfMapped(_In_ PNTFS_TXF_CHANGE Change,
              _In_ PCUNICODE_STRING Name,
              _Out_ PUNICODE_STRING Physical)
{
    return NtfsTxfJoin(Physical,
                       &Change->Physical,
                       NULL,
                       Name->Buffer + Change->Name.Length / sizeof(WCHAR),
                       Name->Length - Change->Name.Length);
}

static
VOID
NtfsTxfReference(_In_ PNTFS_TXF_TRANSACTION Txf)
{
    InterlockedIncrement(&Txf->References);
}

static
VOID
NtfsTxfJoinLocked(_In_ PNTFS_TXF_TRANSACTION Txf,
                  _Inout_opt_ PNTFS_TXF_OPEN Open,
                  _Inout_ PNTFS_TXF_CHANGE Change)
{
    if (!Change->Users || (Open && Open->Change == Change))
        return;
    if (!Open || Open->Change)
    {
        Change->Users = 0;
        return;
    }
    Change->Users++;
    NtfsTxfReference(Txf);
    Open->Change = Change;
    Open->ChangeOwner = Txf;
}

static
NTSTATUS
NtfsTxfResolve(_In_ PNTFS_TXF_TRANSACTION Txf,
               _In_ PCUNICODE_STRING Name,
               _Inout_opt_ PNTFS_TXF_OPEN Open,
               _Out_ NTFS_TXF_VIEW* View,
               _Out_ PUNICODE_STRING Physical)
{
    PNTFS_TXF_CHANGE Match;
    NTSTATUS Status = STATUS_SUCCESS;

    Physical->Buffer = NULL;
    Physical->Length = Physical->MaximumLength = 0;
    ExAcquireFastMutex(&Txf->VolCB->TxfMutex);
    *View = NtfsTxfResolveLocked(Txf, Name, &Match);
    if (*View == NtfsTxfViewMapped)
    {
        NtfsTxfJoinLocked(Txf, Open, Match);
        Status = NtfsTxfMapped(Match, Name, Physical);
    }
    else if (*View == NtfsTxfViewCommitted)
        Status = NtfsTxfCopy(Physical, Name);
    ExReleaseFastMutex(&Txf->VolCB->TxfMutex);
    return Status;
}

static
BOOLEAN
NtfsTxfIsReservedLocked(_In_ PVolumeContextBlock VolCB,
                        _In_opt_ PNTFS_TXF_TRANSACTION Exclude,
                        _In_ PCUNICODE_STRING Name)
{

    ASSERT(KeGetCurrentIrql() == APC_LEVEL);
    PLIST_ENTRY TxEntry, Entry;

    for (TxEntry = VolCB->TxfTransactions.Flink; TxEntry != &VolCB->TxfTransactions; TxEntry = TxEntry->Flink)
    {
        PNTFS_TXF_TRANSACTION Txf = CONTAINING_RECORD(TxEntry, NTFS_TXF_TRANSACTION, Link);

        if (NtfsTxfSkip(Txf, Exclude))
            continue;
        for (Entry = Txf->Changes.Flink; Entry != &Txf->Changes; Entry = Entry->Flink)
        {
            PNTFS_TXF_CHANGE Change = CONTAINING_RECORD(Entry, NTFS_TXF_CHANGE, Link);

            switch (Change->Kind)
            {
                case NtfsTxfCreated:
                case NtfsTxfRenamed:
                case NtfsTxfLinked:
                    if (NtfsTxfEqual(&Change->Name, Name))
                        return TRUE;
                    break;
                case NtfsTxfDeleted:
                    if (Change->Directory && NtfsTxfUnder(&Change->Name, Name))
                        return TRUE;
                    break;
                default:
                    break;
            }
        }
    }
    return FALSE;
}

static
BOOLEAN
NtfsTxfIsLockedLocked(_In_ PVolumeContextBlock VolCB,
                      _In_opt_ PNTFS_TXF_TRANSACTION Exclude,
                      _In_ ULONGLONG FileReference,
                      _In_ BOOLEAN Readers)
{

    ASSERT(KeGetCurrentIrql() == APC_LEVEL);
    PLIST_ENTRY TxEntry, Entry;

    ASSERT((FileReference >> 48) != 0);
    for (TxEntry = VolCB->TxfTransactions.Flink; TxEntry != &VolCB->TxfTransactions; TxEntry = TxEntry->Flink)
    {
        PNTFS_TXF_TRANSACTION Txf = CONTAINING_RECORD(TxEntry, NTFS_TXF_TRANSACTION, Link);

        if (NtfsTxfSkip(Txf, Exclude))
            continue;
        for (Entry = Txf->Changes.Flink; Entry != &Txf->Changes; Entry = Entry->Flink)
        {
            PNTFS_TXF_CHANGE Change = CONTAINING_RECORD(Entry, NTFS_TXF_CHANGE, Link);

            if (Change->FileReference && Change->FileReference == FileReference)
                return TRUE;
        }
        if (!Readers)
            continue;
        for (Entry = Txf->Readers.Flink; Entry != &Txf->Readers; Entry = Entry->Flink)
        {
            PNTFS_TXF_READER Reader = CONTAINING_RECORD(Entry, NTFS_TXF_READER, Link);

            if (Reader->FileReference == FileReference)
                return TRUE;
        }
    }
    return FALSE;
}

static
BOOLEAN
NtfsTxfShareLockLocked(_In_ PNTFS_TXF_TRANSACTION Txf,
                       _In_ ULONGLONG FileReference,
                       _Inout_ PNTFS_TXF_OPEN Open)
{
    PNTFS_TXF_CHANGE Pending = NULL;
    PLIST_ENTRY Entry;


    ASSERT(Txf != NULL);
    ASSERT((FileReference >> 48) != 0);
    for (Entry = Txf->Changes.Flink; Entry != &Txf->Changes; Entry = Entry->Flink)
    {
        PNTFS_TXF_CHANGE Change = CONTAINING_RECORD(Entry, NTFS_TXF_CHANGE, Link);

        if (Change->FileReference &&
            Change->FileReference == FileReference)
        {
            if (!Change->Users)
                return TRUE;
            Pending = Change;
        }
    }
    if (!Pending)
        return FALSE;
    NtfsTxfJoinLocked(Txf, Open, Pending);
    return TRUE;
}

static
PNTFS_TXF_CHANGE
NtfsTxfFindPhysicalLocked(_In_ PNTFS_TXF_TRANSACTION Txf,
                          _In_ NTFS_TXF_KIND Kind,
                          _In_ PCUNICODE_STRING Physical)
{
    PLIST_ENTRY Entry;


    ASSERT(KeGetCurrentIrql() == APC_LEVEL);
    for (Entry = Txf->Changes.Flink; Entry != &Txf->Changes; Entry = Entry->Flink)
    {
        PNTFS_TXF_CHANGE Change = CONTAINING_RECORD(Entry, NTFS_TXF_CHANGE, Link);

        if (Change->Kind == Kind && NtfsTxfEqual(&Change->Physical, Physical))
            return Change;
    }
    return NULL;
}

static
NTSTATUS
NtfsTxfNewChange(_In_ NTFS_TXF_KIND Kind,
                 _In_ PCUNICODE_STRING Name,
                 _In_opt_ PCUNICODE_STRING Source,
                 _In_opt_ PCUNICODE_STRING Physical,
                 _In_ ULONGLONG FileReference,
                 _In_ ULONGLONG Identity,
                 _In_ BOOLEAN Directory,
                 _Out_ PNTFS_TXF_CHANGE* Result)
{
    PNTFS_TXF_CHANGE Change;
    NTSTATUS Status;

    ASSERT(FileReference == 0 || (FileReference >> 48) != 0);
    ASSERT(Identity == 0 || (Identity >> 48) != 0);
    *Result = NULL;
    Change = ExAllocatePoolZero(PagedPool, sizeof(*Change), TAG_NTFS_TXF);
    if (!Change)
        return STATUS_INSUFFICIENT_RESOURCES;
    Change->Kind = Kind;
    Change->Directory = Directory;
    Change->FileReference = FileReference;
    Change->Identity = Identity;
    Status = NtfsTxfCopy(&Change->Name, Name);
    if (NT_SUCCESS(Status) && Source)
        Status = NtfsTxfCopy(&Change->Source, Source);
    if (NT_SUCCESS(Status) && Physical)
        Status = NtfsTxfCopy(&Change->Physical, Physical);
    if (!NT_SUCCESS(Status))
    {
        NtfsTxfFreeChange(Change);
        return Status;
    }
    *Result = Change;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsTxfRecord(_In_ PNTFS_TXF_TRANSACTION Txf,
              _In_ NTFS_TXF_KIND Kind,
              _In_ PCUNICODE_STRING Name,
              _In_opt_ PCUNICODE_STRING Source,
              _In_opt_ PCUNICODE_STRING Physical,
              _In_ ULONGLONG FileReference,
              _In_ ULONGLONG Identity,
              _In_ BOOLEAN Directory,
              _Out_opt_ PNTFS_TXF_CHANGE* Result)
{
    PNTFS_TXF_CHANGE Change;
    NTSTATUS Status;

    if (Result)
        *Result = NULL;
    Status = NtfsTxfNewChange(Kind, Name, Source, Physical, FileReference, Identity, Directory, &Change);
    if (!NT_SUCCESS(Status))
        return Status;

    ExAcquireFastMutex(&Txf->VolCB->TxfMutex);
    if (Txf->Ending)
        Status = STATUS_TRANSACTION_NOT_ACTIVE;
    else
        InsertTailList(&Txf->Changes, &Change->Link);
    ExReleaseFastMutex(&Txf->VolCB->TxfMutex);
    if (!NT_SUCCESS(Status))
    {
        NtfsTxfFreeChange(Change);
        return Status;
    }
    if (Result)
        *Result = Change;
    return STATUS_SUCCESS;
}

/* INTERNAL FILE OPERATIONS ***************************************************/

static
NTSTATUS
NtfsTxfEnsureDeviceName(_In_ PVolumeContextBlock VolCB,
                        _In_ PDEVICE_OBJECT VolumeDeviceObject)
{
    POBJECT_NAME_INFORMATION NameInfo;
    UNICODE_STRING Name;
    ULONG ReturnLength = 0;
    NTSTATUS Status;

    if (VolCB->TxfDeviceName.Buffer)
        return STATUS_SUCCESS;
    if (!VolumeDeviceObject->Vpb || !VolumeDeviceObject->Vpb->RealDevice)
        return STATUS_RM_NOT_ACTIVE;

    NameInfo = ExAllocatePoolWithTag(PagedPool, 1024, TAG_NTFS_TXF);
    if (!NameInfo)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = ObQueryNameString(VolumeDeviceObject->Vpb->RealDevice, NameInfo, 1024, &ReturnLength);
    if (NT_SUCCESS(Status) && NameInfo->Name.Length == 0)
        Status = STATUS_RM_NOT_ACTIVE;
    if (NT_SUCCESS(Status))
        Status = NtfsTxfCopy(&Name, &NameInfo->Name);
    ExFreePoolWithTag(NameInfo, TAG_NTFS_TXF);
    if (!NT_SUCCESS(Status))
        return Status;

    ExAcquireFastMutex(&VolCB->TxfMutex);
    if (!VolCB->TxfDeviceName.Buffer)
    {
        VolCB->TxfDeviceName = Name;
        Name.Buffer = NULL;
    }
    ExReleaseFastMutex(&VolCB->TxfMutex);
    NtfsTxfFreeString(&Name);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsTxfFullName(_In_ PVolumeContextBlock VolCB,
                _In_ PCUNICODE_STRING Path,
                _Out_ PUNICODE_STRING FullName)
{
    return NtfsTxfJoin(FullName, &VolCB->TxfDeviceName, NULL, Path->Buffer, Path->Length);
}

static
NTSTATUS
NtfsTxfCreateFile(_Out_ PHANDLE Handle,
                  _In_ ACCESS_MASK Access,
                  _In_ POBJECT_ATTRIBUTES ObjectAttributes,
                  _In_ ULONG Attributes,
                  _In_ ULONG Disposition,
                  _In_ ULONG Options,
                  _Out_opt_ PULONG_PTR Information)
{
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    ASSERT(ObjectAttributes->Attributes & OBJ_KERNEL_HANDLE);
    IoStatus.Status = STATUS_SUCCESS;
    IoStatus.Information = 0;
    Status = IoCreateFile(Handle,
                          Access,
                          ObjectAttributes,
                          &IoStatus,
                          NULL,
                          Attributes,
                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          Disposition,
                          Options | FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_FOR_BACKUP_INTENT,
                          NULL,
                          0,
                          CreateFileTypeNone,
                          NULL,
                          IO_NO_PARAMETER_CHECKING | IO_STOP_ON_SYMLINK);
    if (Status == STATUS_STOPPED_ON_SYMLINK)
    {
        if (IoStatus.Information)
            ExFreePool((PVOID)IoStatus.Information);
        IoStatus.Information = 0;
        *Handle = NULL;
    }
    if (Information)
        *Information = IoStatus.Information;
    return Status;
}

static
NTSTATUS
NtfsTxfOpen(_In_ PVolumeContextBlock VolCB,
            _In_ PCUNICODE_STRING Path,
            _In_ ACCESS_MASK Access,
            _In_ ULONG Attributes,
            _In_ ULONG Disposition,
            _In_ ULONG Options,
            _Out_ PHANDLE Handle)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING FullName;
    NTSTATUS Status;

    *Handle = NULL;
    Status = NtfsTxfFullName(VolCB, Path, &FullName);
    if (!NT_SUCCESS(Status))
        return Status;
    InitializeObjectAttributes(&ObjectAttributes, &FullName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = NtfsTxfCreateFile(Handle, Access | SYNCHRONIZE, &ObjectAttributes, Attributes, Disposition, Options, NULL);
    NtfsTxfFreeString(&FullName);
    return Status;
}

static
NTSTATUS
NtfsTxfOpenById(_In_ PVolumeContextBlock VolCB,
                _In_ ULONGLONG FileId,
                _In_ ACCESS_MASK Access,
                _In_ ULONG Options,
                _Out_ PHANDLE Handle)
{
    static const UNICODE_STRING Root = RTL_CONSTANT_STRING(L"\\");
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Name;
    HANDLE RootHandle;
    NTSTATUS Status;

    *Handle = NULL;
    Status = NtfsTxfOpen(VolCB, &Root, FILE_READ_ATTRIBUTES, 0, FILE_OPEN, FILE_DIRECTORY_FILE, &RootHandle);
    if (!NT_SUCCESS(Status))
        return Status;
    Name.Buffer = (PWCH)&FileId;
    Name.Length = Name.MaximumLength = sizeof(FileId);
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_KERNEL_HANDLE, RootHandle, NULL);
    Status = ZwCreateFile(Handle,
                          Access | SYNCHRONIZE,
                          &ObjectAttributes,
                          &IoStatus,
                          NULL,
                          0,
                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          FILE_OPEN,
                          Options | FILE_OPEN_BY_FILE_ID | FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_FOR_BACKUP_INTENT,
                          NULL,
                          0);
    ZwClose(RootHandle);
    return Status;
}

static
NTSTATUS
NtfsTxfOpenTarget(_In_ PVolumeContextBlock VolCB,
                  _In_opt_ PCUNICODE_STRING Target,
                  _In_ ULONGLONG TargetId,
                  _In_ ACCESS_MASK Access,
                  _Out_ PHANDLE Handle)
{
    if (TargetId)
        return NtfsTxfOpenById(VolCB, TargetId, Access, FILE_NON_DIRECTORY_FILE, Handle);
    return NtfsTxfOpen(VolCB, Target, Access, 0, FILE_OPEN, FILE_NON_DIRECTORY_FILE, Handle);
}

static
NTSTATUS
NtfsTxfQuery(_In_ PVolumeContextBlock VolCB,
             _In_ PCUNICODE_STRING Path,
             _Out_ PNTFS_TXF_INFO Info)
{
    FILE_STANDARD_INFORMATION Standard;
    FILE_INTERNAL_INFORMATION Internal;
    IO_STATUS_BLOCK IoStatus;
    HANDLE Handle;
    NTSTATUS Status;

    RtlZeroMemory(Info, sizeof(*Info));
    Status = NtfsTxfOpen(VolCB, Path, FILE_READ_ATTRIBUTES, 0, FILE_OPEN, FILE_OPEN_REPARSE_POINT, &Handle);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ZwQueryInformationFile(Handle, &IoStatus, &Standard, sizeof(Standard), FileStandardInformation);
    if (NT_SUCCESS(Status))
        Status = ZwQueryInformationFile(Handle, &IoStatus, &Internal, sizeof(Internal), FileInternalInformation);
    if (NT_SUCCESS(Status))
    {
        Info->Directory = Standard.Directory;
        Info->FileReference = (ULONGLONG)Internal.IndexNumber.QuadPart;
    }
    ZwClose(Handle);
    return Status;
}

static
BOOLEAN
NtfsTxfExists(_In_ PVolumeContextBlock VolCB,
              _In_ PCUNICODE_STRING Path)
{
    NTFS_TXF_INFO Info;

    return NT_SUCCESS(NtfsTxfQuery(VolCB, Path, &Info));
}

static
NTSTATUS
NtfsTxfSetName(_In_ PVolumeContextBlock VolCB,
               _In_ PCUNICODE_STRING Existing,
               _In_ PCUNICODE_STRING NewName,
               _In_ BOOLEAN Link)
{
    PFILE_RENAME_INFORMATION Rename;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Parent, Leaf;
    HANDLE Handle, ParentHandle;
    ULONG Size;
    USHORT Index;
    NTSTATUS Status;

    Index = NewName->Length / sizeof(WCHAR);
    while (Index > 0 && NewName->Buffer[Index - 1] != L'\\')
        Index--;
    if (Index == 0 || Index == NewName->Length / sizeof(WCHAR))
        return STATUS_OBJECT_NAME_INVALID;
    Parent.Buffer = NewName->Buffer;
    Parent.Length = Parent.MaximumLength = (USHORT)((Index > 1 ? Index - 1 : 1) * sizeof(WCHAR));
    Leaf.Buffer = NewName->Buffer + Index;
    Leaf.Length = Leaf.MaximumLength = NewName->Length - Index * sizeof(WCHAR);

    Size = FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) + Leaf.Length;
    Rename = ExAllocatePoolZero(PagedPool, Size, TAG_NTFS_TXF);
    if (!Rename)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = NtfsTxfOpen(VolCB, &Parent, FILE_TRAVERSE, 0, FILE_OPEN, FILE_DIRECTORY_FILE, &ParentHandle);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Rename, TAG_NTFS_TXF);
        return Status;
    }
    Rename->ReplaceIfExists = FALSE;
    Rename->RootDirectory = ParentHandle;
    Rename->FileNameLength = Leaf.Length;
    RtlCopyMemory(Rename->FileName, Leaf.Buffer, Leaf.Length);

    Status = NtfsTxfOpen(VolCB, Existing, Link ? FILE_WRITE_ATTRIBUTES : DELETE, 0, FILE_OPEN,
                         FILE_OPEN_REPARSE_POINT, &Handle);
    if (NT_SUCCESS(Status))
    {
        Status = ZwSetInformationFile(Handle, &IoStatus, Rename, Size,
                                      Link ? FileLinkInformation : FileRenameInformation);
        ZwClose(Handle);
    }
    ZwClose(ParentHandle);
    ExFreePoolWithTag(Rename, TAG_NTFS_TXF);
    return Status;
}

static
NTSTATUS
NtfsTxfDeleteOne(_In_ PVolumeContextBlock VolCB,
                 _In_ PCUNICODE_STRING Path)
{
    FILE_DISPOSITION_INFORMATION Disposition;
    IO_STATUS_BLOCK IoStatus;
    HANDLE Handle;
    NTSTATUS Status;

    Status = NtfsTxfOpen(VolCB, Path, DELETE | FILE_WRITE_ATTRIBUTES, 0, FILE_OPEN, FILE_OPEN_REPARSE_POINT, &Handle);
    if (!NT_SUCCESS(Status))
        return Status;
    Disposition.DeleteFile = TRUE;
    Status = ZwSetInformationFile(Handle, &IoStatus, &Disposition, sizeof(Disposition), FileDispositionInformation);
    if (Status == STATUS_CANNOT_DELETE)
    {
        FILE_BASIC_INFORMATION Basic;

        RtlZeroMemory(&Basic, sizeof(Basic));
        Basic.FileAttributes = FILE_ATTRIBUTE_NORMAL;
        if (NT_SUCCESS(ZwSetInformationFile(Handle, &IoStatus, &Basic, sizeof(Basic), FileBasicInformation)))
            Status = ZwSetInformationFile(Handle, &IoStatus, &Disposition, sizeof(Disposition), FileDispositionInformation);
    }
    ZwClose(Handle);
    return Status;
}

static
NTSTATUS
NtfsTxfDeleteTree(_In_ PVolumeContextBlock VolCB,
                  _In_ PCUNICODE_STRING Path,
                  _In_ BOOLEAN ChildrenOnly)
{
    PFILE_DIRECTORY_INFORMATION Entry;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Current;
    HANDLE Handle;
    PUCHAR Buffer;
    PWCHAR PathBuffer;
    ULONG Capacity = MAXUSHORT / sizeof(WCHAR);
    ULONG Length, ChildLength, RootLength, Index;
    NTSTATUS Status, ScanStatus, Result = STATUS_SUCCESS;
    BOOLEAN Restart, Descend;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Path->Length != 0 && (Path->Length & (sizeof(WCHAR) - 1)) == 0);

    /* Every ancestor of a path is its prefix, so one flat buffer is the whole descent state. */
    PathBuffer = ExAllocatePoolWithTag(PagedPool, Capacity * sizeof(WCHAR), TAG_NTFS_TXF);
    if (!PathBuffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    Buffer = ExAllocatePoolWithTag(PagedPool, PAGE_SIZE, TAG_NTFS_TXF);
    if (!Buffer)
    {
        ExFreePoolWithTag(PathBuffer, TAG_NTFS_TXF);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlCopyMemory(PathBuffer, Path->Buffer, Path->Length);
    Length = Path->Length / sizeof(WCHAR);
    RootLength = Length;
    Current.Buffer = PathBuffer;
    Current.MaximumLength = (USHORT)(Capacity * sizeof(WCHAR));

    Current.Length = Path->Length;
    Status = NtfsTxfOpen(VolCB, &Current, FILE_LIST_DIRECTORY, 0, FILE_OPEN,
                         FILE_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT, &Handle);
    if (Status == STATUS_NOT_A_DIRECTORY)
    {
        Result = ChildrenOnly ? STATUS_SUCCESS : NtfsTxfDeleteOne(VolCB, &Current);
        goto Quit;
    }
    if (!NT_SUCCESS(Status))
    {
        Result = Status;
        goto Quit;
    }

    for (;;)
    {
        /* A failed entry is never retried inside the scan, so the teardown cannot spin. */
        Restart = TRUE;
        ChildLength = 0;
        Descend = FALSE;
        ScanStatus = STATUS_NO_MORE_FILES;
        for (;;)
        {
            Status = ZwQueryDirectoryFile(Handle, NULL, NULL, NULL, &IoStatus, Buffer, PAGE_SIZE,
                                          FileDirectoryInformation, TRUE, NULL, Restart);
            if (!NT_SUCCESS(Status))
            {
                ScanStatus = Status;
                break;
            }
            Restart = FALSE;
            Entry = (PFILE_DIRECTORY_INFORMATION)Buffer;
            if ((Entry->FileNameLength == sizeof(WCHAR) && Entry->FileName[0] == L'.') ||
                (Entry->FileNameLength == 2 * sizeof(WCHAR) && Entry->FileName[0] == L'.' && Entry->FileName[1] == L'.'))
            {
                continue;
            }
            if (Length + 1 + Entry->FileNameLength / sizeof(WCHAR) > Capacity)
            {
                ScanStatus = STATUS_NAME_TOO_LONG;
                break;
            }
            PathBuffer[Length] = L'\\';
            RtlCopyMemory(PathBuffer + Length + 1, Entry->FileName, Entry->FileNameLength);
            ChildLength = Length + 1 + Entry->FileNameLength / sizeof(WCHAR);
            if (BooleanFlagOn(Entry->FileAttributes, FILE_ATTRIBUTE_DIRECTORY))
            {
                Descend = TRUE;
                break;
            }
            Current.Length = (USHORT)(ChildLength * sizeof(WCHAR));
            ScanStatus = NtfsTxfDeleteOne(VolCB, &Current);
            if (!NT_SUCCESS(ScanStatus))
                break;
            Restart = TRUE;
        }

        if (Descend)
        {
            ZwClose(Handle);
            Length = ChildLength;
            Current.Length = (USHORT)(Length * sizeof(WCHAR));
            Status = NtfsTxfOpen(VolCB, &Current, FILE_LIST_DIRECTORY, 0, FILE_OPEN,
                                 FILE_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT, &Handle);
            if (!NT_SUCCESS(Status))
            {
                Result = Status;
                break;
            }
            continue;
        }

        ZwClose(Handle);
        if (ScanStatus != STATUS_NO_MORE_FILES)
        {
            Result = ScanStatus;
            break;
        }

        if (Length == RootLength && ChildrenOnly)
            break;
        Current.Length = (USHORT)(Length * sizeof(WCHAR));
        Status = NtfsTxfDeleteOne(VolCB, &Current);
        if (!NT_SUCCESS(Status))
        {
            Result = Status;
            break;
        }
        if (Length == RootLength)
            break;

        ASSERT(Length > RootLength);
        Index = Length;
        while (Index != 0 && PathBuffer[Index - 1] != L'\\')
            Index--;
        ASSERT(Index != 0);
        Length = (Index > 1) ? Index - 1 : 1;
        ASSERT(Length >= RootLength);
        Current.Length = (USHORT)(Length * sizeof(WCHAR));
        Status = NtfsTxfOpen(VolCB, &Current, FILE_LIST_DIRECTORY, 0, FILE_OPEN,
                             FILE_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT, &Handle);
        if (!NT_SUCCESS(Status))
        {
            Result = Status;
            break;
        }
    }

Quit:
    ExFreePoolWithTag(Buffer, TAG_NTFS_TXF);
    ExFreePoolWithTag(PathBuffer, TAG_NTFS_TXF);
    return Result;
}

static
NTSTATUS
NtfsTxfCopySecurity(_In_ PVolumeContextBlock VolCB,
                    _In_ HANDLE Source,
                    _In_ HANDLE Target)
{
    SECURITY_INFORMATION Information = OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
                                       DACL_SECURITY_INFORMATION;
    PSECURITY_DESCRIPTOR Descriptor;
    ULONG Needed = 0;
    NTSTATUS Status;

    Status = ZwQuerySecurityObject(Source, Information, NULL, 0, &Needed);
    if (Status != STATUS_BUFFER_TOO_SMALL || Needed == 0)
        return NT_SUCCESS(Status) ? STATUS_SUCCESS : Status;
    Descriptor = ExAllocatePoolWithTag(PagedPool, Needed, TAG_NTFS_TXF);
    if (!Descriptor)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = ZwQuerySecurityObject(Source, Information, Descriptor, Needed, &Needed);
    if (NT_SUCCESS(Status))
        Status = NtfsSetInternalFileSecurity(VolCB, Target, Information, Descriptor);
    ExFreePoolWithTag(Descriptor, TAG_NTFS_TXF);
    return Status;
}

static
NTSTATUS
NtfsTxfWriteAll(_In_ HANDLE Target,
                _In_reads_bytes_(Length) PVOID Buffer,
                _In_ ULONG Length,
                _Inout_ PLARGE_INTEGER Offset)
{
    PUCHAR Cursor = Buffer;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    while (Length)
    {
        Status = ZwWriteFile(Target, NULL, NULL, NULL, &IoStatus, Cursor, Length, Offset, NULL);
        if (!NT_SUCCESS(Status))
            return Status;
        if (!IoStatus.Information || IoStatus.Information > Length)
            return STATUS_IO_DEVICE_ERROR;
        Cursor += IoStatus.Information;
        Length -= (ULONG)IoStatus.Information;
        Offset->QuadPart += (ULONG)IoStatus.Information;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsTxfCopyBytes(_In_ HANDLE Source,
                 _In_ HANDLE Target,
                 _Inout_updates_bytes_(NTFS_TXF_COPY_CHUNK) PVOID Buffer)
{
    FILE_END_OF_FILE_INFORMATION EndOfFile;
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Offset;
    NTSTATUS Status;

    EndOfFile.EndOfFile.QuadPart = 0;
    Status = ZwSetInformationFile(Target, &IoStatus, &EndOfFile, sizeof(EndOfFile), FileEndOfFileInformation);
    Offset.QuadPart = 0;
    while (NT_SUCCESS(Status))
    {
        Status = ZwReadFile(Source, NULL, NULL, NULL, &IoStatus, Buffer, NTFS_TXF_COPY_CHUNK, &Offset, NULL);
        if (Status == STATUS_END_OF_FILE)
        {
            Status = STATUS_SUCCESS;
            break;
        }
        if (!NT_SUCCESS(Status) || IoStatus.Information == 0)
            break;
        Status = NtfsTxfWriteAll(Target, Buffer, (ULONG)IoStatus.Information, &Offset);
    }
    if (NT_SUCCESS(Status))
    {
        EndOfFile.EndOfFile = Offset;
        Status = ZwSetInformationFile(Target, &IoStatus, &EndOfFile, sizeof(EndOfFile), FileEndOfFileInformation);
    }
    return Status;
}

static
NTSTATUS
NtfsTxfQueryStreams(_In_ HANDLE File,
                    _Out_ PFILE_STREAM_INFORMATION* Streams)
{
    IO_STATUS_BLOCK IoStatus;
    PVOID Buffer;
    ULONG Size;
    NTSTATUS Status = STATUS_BUFFER_OVERFLOW;

    *Streams = NULL;
    for (Size = PAGE_SIZE; Size <= 16 * PAGE_SIZE; Size *= 2)
    {
        Buffer = ExAllocatePoolZero(PagedPool, Size, TAG_NTFS_TXF);
        if (!Buffer)
            return STATUS_INSUFFICIENT_RESOURCES;
        Status = ZwQueryInformationFile(File, &IoStatus, Buffer, Size, FileStreamInformation);
        if (NT_SUCCESS(Status) && IoStatus.Information == 0)
            Status = STATUS_END_OF_FILE;
        if (NT_SUCCESS(Status))
        {
            *Streams = Buffer;
            return STATUS_SUCCESS;
        }
        ExFreePoolWithTag(Buffer, TAG_NTFS_TXF);
        if (Status == STATUS_END_OF_FILE)
            return STATUS_SUCCESS;
        if (Status != STATUS_BUFFER_OVERFLOW && Status != STATUS_BUFFER_TOO_SMALL)
            break;
    }
    return Status;
}

static
BOOLEAN
NtfsTxfNamedStream(_In_ PFILE_STREAM_INFORMATION Entry,
                   _Out_ PUNICODE_STRING Name)
{
    static const UNICODE_STRING Data = RTL_CONSTANT_STRING(L":$DATA");
    UNICODE_STRING Tail;

    Name->Buffer = Entry->StreamName;
    Name->Length = Name->MaximumLength = (USHORT)min(Entry->StreamNameLength, MAXUSHORT);
    if (Name->Length <= Data.Length + sizeof(WCHAR) || Name->Buffer[0] != L':')
        return FALSE;
    Tail.Buffer = (PWCH)((PUCHAR)Name->Buffer + Name->Length - Data.Length);
    Tail.Length = Tail.MaximumLength = Data.Length;
    if (!RtlEqualUnicodeString(&Tail, &Data, TRUE))
        return FALSE;
    Name->Length -= Data.Length;
    return TRUE;
}

static
BOOLEAN
NtfsTxfHasStream(_In_opt_ PFILE_STREAM_INFORMATION Streams,
                 _In_ PCUNICODE_STRING Name)
{
    PFILE_STREAM_INFORMATION Entry = Streams;
    UNICODE_STRING Other;

    while (Entry)
    {
        if (NtfsTxfNamedStream(Entry, &Other) && NtfsTxfEqual(&Other, Name))
            return TRUE;
        if (!Entry->NextEntryOffset)
            break;
        Entry = (PFILE_STREAM_INFORMATION)((PUCHAR)Entry + Entry->NextEntryOffset);
    }
    return FALSE;
}

static
NTSTATUS
NtfsTxfCopyStreams(_In_ PVolumeContextBlock VolCB,
                   _In_ HANDLE SourceFile,
                   _In_ PCUNICODE_STRING Source,
                   _In_ HANDLE TargetFile,
                   _In_ PCUNICODE_STRING Target,
                   _In_ BOOLEAN Sync,
                   _Inout_updates_bytes_(NTFS_TXF_COPY_CHUNK) PVOID Buffer)
{
    PFILE_STREAM_INFORMATION Streams, Existing = NULL, Entry;
    UNICODE_STRING Name, SourceStream, TargetStream;
    HANDLE SourceHandle, TargetHandle;
    FILE_INTERNAL_INFORMATION Internal, Opened;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    Status = ZwQueryInformationFile(SourceFile, &IoStatus, &Internal, sizeof(Internal), FileInternalInformation);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsTxfQueryStreams(SourceFile, &Streams);
    for (Entry = Streams; NT_SUCCESS(Status) && Entry;
         Entry = Entry->NextEntryOffset ? (PFILE_STREAM_INFORMATION)((PUCHAR)Entry + Entry->NextEntryOffset) : NULL)
    {
        if (!NtfsTxfNamedStream(Entry, &Name))
            continue;
        Status = NtfsTxfJoin(&SourceStream, Source, NULL, Name.Buffer, Name.Length);
        if (!NT_SUCCESS(Status))
            break;
        Status = NtfsTxfJoin(&TargetStream, Target, NULL, Name.Buffer, Name.Length);
        if (NT_SUCCESS(Status))
        {
            Status = NtfsTxfOpen(VolCB, &SourceStream, FILE_READ_DATA, 0, FILE_OPEN,
                                 FILE_NON_DIRECTORY_FILE | FILE_SEQUENTIAL_ONLY, &SourceHandle);
            if (NT_SUCCESS(Status))
            {
                Status = ZwQueryInformationFile(SourceHandle, &IoStatus, &Opened, sizeof(Opened),
                                                FileInternalInformation);
                if (NT_SUCCESS(Status) && Opened.IndexNumber.QuadPart != Internal.IndexNumber.QuadPart)
                    Status = STATUS_TRANSACTIONAL_CONFLICT;
                if (NT_SUCCESS(Status))
                {
                    Status = NtfsTxfOpen(VolCB, &TargetStream, FILE_WRITE_DATA, 0, FILE_OVERWRITE_IF,
                                         FILE_NON_DIRECTORY_FILE, &TargetHandle);
                }
                if (NT_SUCCESS(Status))
                {
                    Status = NtfsTxfCopyBytes(SourceHandle, TargetHandle, Buffer);
                    ZwClose(TargetHandle);
                }
                ZwClose(SourceHandle);
            }
            NtfsTxfFreeString(&TargetStream);
        }
        NtfsTxfFreeString(&SourceStream);
    }

    if (NT_SUCCESS(Status) && Sync)
        Status = NtfsTxfQueryStreams(TargetFile, &Existing);
    for (Entry = Existing; NT_SUCCESS(Status) && Entry;
         Entry = Entry->NextEntryOffset ? (PFILE_STREAM_INFORMATION)((PUCHAR)Entry + Entry->NextEntryOffset) : NULL)
    {
        if (!NtfsTxfNamedStream(Entry, &Name) || NtfsTxfHasStream(Streams, &Name))
            continue;
        Status = NtfsTxfJoin(&TargetStream, Target, NULL, Name.Buffer, Name.Length);
        if (NT_SUCCESS(Status))
        {
            Status = NtfsTxfDeleteOne(VolCB, &TargetStream);
            NtfsTxfFreeString(&TargetStream);
        }
    }

    if (Existing)
        ExFreePoolWithTag(Existing, TAG_NTFS_TXF);
    if (Streams)
        ExFreePoolWithTag(Streams, TAG_NTFS_TXF);
    return Status;
}

static
NTSTATUS
NtfsTxfQueryPath(_In_ HANDLE File,
                 _Out_ PUNICODE_STRING Path)
{
    PFILE_NAME_INFORMATION Info;
    IO_STATUS_BLOCK IoStatus;
    ULONG Size = FIELD_OFFSET(FILE_NAME_INFORMATION, FileName) + MAXUSHORT;
    NTSTATUS Status;

    Path->Buffer = NULL;
    Path->Length = Path->MaximumLength = 0;
    Info = ExAllocatePoolWithTag(PagedPool, Size, TAG_NTFS_TXF);
    if (!Info)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = ZwQueryInformationFile(File, &IoStatus, Info, Size, FileNameInformation);
    if (NT_SUCCESS(Status) && (Info->FileNameLength == 0 || Info->FileNameLength > MAXUSHORT - sizeof(WCHAR)))
        Status = STATUS_OBJECT_NAME_INVALID;
    if (NT_SUCCESS(Status))
    {
        UNICODE_STRING Name;

        Name.Buffer = Info->FileName;
        Name.Length = Name.MaximumLength = (USHORT)Info->FileNameLength;
        Status = NtfsTxfCopy(Path, &Name);
    }
    ExFreePoolWithTag(Info, TAG_NTFS_TXF);
    return Status;
}

static
VOID
NtfsTxfRestoreAttributes(_In_ HANDLE File,
                         _In_ PFILE_BASIC_INFORMATION Previous)
{
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    Status = ZwSetInformationFile(File, &IoStatus, Previous, sizeof(*Previous), FileBasicInformation);
    if (!NT_SUCCESS(Status))
        DPRINT1("TxF: restoring the attributes of a file failed with 0x%08lx\n", Status);
}

static
NTSTATUS
NtfsTxfCopyData(_In_ PVolumeContextBlock VolCB,
                _In_ PCUNICODE_STRING Source,
                _In_opt_ PCUNICODE_STRING Target,
                _In_ ULONGLONG FileId,
                _In_ BOOLEAN IntoExisting)
{
    FILE_BASIC_INFORMATION Basic;
    FILE_BASIC_INFORMATION Plain;
    FILE_BASIC_INFORMATION Previous;
    FILE_INTERNAL_INFORMATION Internal;
    IO_STATUS_BLOCK IoStatus;
    BOOLEAN Restore = IntoExisting;
    UNICODE_STRING TargetPath;
    HANDLE SourceHandle, TargetHandle;
    PVOID Buffer;
    NTSTATUS Status;

    Status = NtfsTxfOpen(VolCB, Source, FILE_READ_DATA | FILE_READ_ATTRIBUTES | READ_CONTROL, 0, FILE_OPEN,
                         FILE_NON_DIRECTORY_FILE | FILE_SEQUENTIAL_ONLY, &SourceHandle);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ZwQueryInformationFile(SourceHandle, &IoStatus, &Basic, sizeof(Basic), FileBasicInformation);
    if (NT_SUCCESS(Status) && !IntoExisting && FileId)
    {
        Status = ZwQueryInformationFile(SourceHandle, &IoStatus, &Internal, sizeof(Internal), FileInternalInformation);
        if (NT_SUCCESS(Status) && (ULONGLONG)Internal.IndexNumber.QuadPart != FileId)
            Status = STATUS_TRANSACTIONAL_CONFLICT;
    }
    if (!NT_SUCCESS(Status))
    {
        ZwClose(SourceHandle);
        return Status;
    }

    RtlZeroMemory(&Plain, sizeof(Plain));
    Plain.FileAttributes = FILE_ATTRIBUTE_NORMAL;
    if (IntoExisting)
    {
        HANDLE AttributesHandle;

        Status = NtfsTxfOpenTarget(VolCB, Target, FileId, FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES,
                                   &AttributesHandle);
        if (NT_SUCCESS(Status))
        {
            Status = ZwQueryInformationFile(AttributesHandle, &IoStatus, &Previous, sizeof(Previous), FileBasicInformation);
            if (NT_SUCCESS(Status))
                Status = ZwSetInformationFile(AttributesHandle, &IoStatus, &Plain, sizeof(Plain), FileBasicInformation);
            if (NT_SUCCESS(Status))
            {
                Status = NtfsTxfOpenTarget(VolCB, Target, FileId, FILE_WRITE_DATA | FILE_WRITE_ATTRIBUTES,
                                           &TargetHandle);
                if (!NT_SUCCESS(Status))
                    NtfsTxfRestoreAttributes(AttributesHandle, &Previous);
            }
            ZwClose(AttributesHandle);
        }
    }
    else
    {
        Status = NtfsTxfOpen(VolCB, Target, FILE_WRITE_DATA | FILE_WRITE_ATTRIBUTES | WRITE_DAC | WRITE_OWNER,
                             FILE_ATTRIBUTE_NORMAL, FILE_CREATE, FILE_NON_DIRECTORY_FILE, &TargetHandle);
        if (NT_SUCCESS(Status))
        {
            Status = NtfsTxfCopySecurity(VolCB, SourceHandle, TargetHandle);
            if (!NT_SUCCESS(Status))
                ZwClose(TargetHandle);
        }
    }
    if (!NT_SUCCESS(Status))
    {
        ZwClose(SourceHandle);
        return Status;
    }

    TargetPath.Buffer = NULL;
    Buffer = ExAllocatePoolWithTag(PagedPool, NTFS_TXF_COPY_CHUNK, TAG_NTFS_TXF);
    if (!Buffer)
        Status = STATUS_INSUFFICIENT_RESOURCES;
    if (NT_SUCCESS(Status))
        Status = NtfsTxfCopyBytes(SourceHandle, TargetHandle, Buffer);
    if (NT_SUCCESS(Status))
        Status = Target ? NtfsTxfCopy(&TargetPath, Target) : NtfsTxfQueryPath(TargetHandle, &TargetPath);
    if (NT_SUCCESS(Status))
        Status = NtfsTxfCopyStreams(VolCB, SourceHandle, Source, TargetHandle, &TargetPath, IntoExisting, Buffer);
    if (NT_SUCCESS(Status))
    {
        Status = ZwSetInformationFile(TargetHandle, &IoStatus, &Basic, sizeof(Basic), FileBasicInformation);
        if (NT_SUCCESS(Status))
            Restore = FALSE;
    }
    if (NT_SUCCESS(Status) && IntoExisting)
        Status = ZwFlushBuffersFile(TargetHandle, &IoStatus);
    if (Restore)
        NtfsTxfRestoreAttributes(TargetHandle, &Previous);
    NtfsTxfFreeString(&TargetPath);
    if (Buffer)
        ExFreePoolWithTag(Buffer, TAG_NTFS_TXF);
    ZwClose(TargetHandle);
    ZwClose(SourceHandle);
    return Status;
}

static
NTSTATUS
NtfsTxfStagingSecurity(_Out_ PSECURITY_DESCRIPTOR* Descriptor)
{
    PSECURITY_DESCRIPTOR Absolute;
    PACL Dacl;
    ULONG DaclSize;
    NTSTATUS Status;

    *Descriptor = NULL;
    DaclSize = sizeof(ACL) + 2 * FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) +
               RtlLengthSid(SeExports->SeLocalSystemSid) + RtlLengthSid(SeExports->SeAliasAdminsSid);
    Absolute = ExAllocatePoolWithTag(PagedPool, SECURITY_DESCRIPTOR_MIN_LENGTH + DaclSize, TAG_NTFS_TXF);
    if (!Absolute)
        return STATUS_INSUFFICIENT_RESOURCES;
    Dacl = (PACL)((PUCHAR)Absolute + SECURITY_DESCRIPTOR_MIN_LENGTH);
    Status = RtlCreateSecurityDescriptor(Absolute, SECURITY_DESCRIPTOR_REVISION);
    if (NT_SUCCESS(Status))
        Status = RtlCreateAcl(Dacl, DaclSize, ACL_REVISION);
    if (NT_SUCCESS(Status))
    {
        Status = RtlAddAccessAllowedAceEx(Dacl, ACL_REVISION, OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE,
                                          FILE_ALL_ACCESS, SeExports->SeLocalSystemSid);
    }
    if (NT_SUCCESS(Status))
    {
        Status = RtlAddAccessAllowedAceEx(Dacl, ACL_REVISION, OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE,
                                          FILE_ALL_ACCESS, SeExports->SeAliasAdminsSid);
    }
    if (NT_SUCCESS(Status))
        Status = RtlSetDaclSecurityDescriptor(Absolute, TRUE, Dacl, FALSE);
    if (NT_SUCCESS(Status))
        Status = RtlSetOwnerSecurityDescriptor(Absolute, SeExports->SeLocalSystemSid, FALSE);
    if (NT_SUCCESS(Status))
        Status = RtlSetControlSecurityDescriptor(Absolute, SE_DACL_PROTECTED, SE_DACL_PROTECTED);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Absolute, TAG_NTFS_TXF);
        return Status;
    }
    *Descriptor = Absolute;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsTxfOpenStaging(_In_ PVolumeContextBlock VolCB,
                   _In_ BOOLEAN Create,
                   _Out_ PHANDLE Handle)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    PSECURITY_DESCRIPTOR Descriptor;
    UNICODE_STRING FullName;
    ULONG_PTR Information;
    NTSTATUS Status;

    *Handle = NULL;
    Status = NtfsTxfStagingSecurity(&Descriptor);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsTxfFullName(VolCB, &NtfsTxfStagingRoot, &FullName);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Descriptor, TAG_NTFS_TXF);
        return Status;
    }
    InitializeObjectAttributes(&ObjectAttributes, &FullName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, Descriptor);
    Status = NtfsTxfCreateFile(Handle,
                               FILE_LIST_DIRECTORY | WRITE_DAC | WRITE_OWNER | SYNCHRONIZE,
                               &ObjectAttributes,
                               FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM,
                               Create ? FILE_OPEN_IF : FILE_OPEN,
                               FILE_DIRECTORY_FILE,
                               &Information);
    if (NT_SUCCESS(Status) && Information != FILE_CREATED)
    {
        Status = NtfsSetInternalFileSecurity(VolCB, *Handle, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                             Descriptor);
        if (!NT_SUCCESS(Status))
        {
            ZwClose(*Handle);
            *Handle = NULL;
        }
    }
    NtfsTxfFreeString(&FullName);
    ExFreePoolWithTag(Descriptor, TAG_NTFS_TXF);
    return Status;
}

static
VOID
NTAPI
NtfsTxfStagingWorker(_In_ PVOID Context)
{
    PNTFS_TXF_STAGING_WORK Work = Context;
    HANDLE Handle;

    Work->Status = NtfsTxfOpenStaging(Work->VolCB, TRUE, &Handle);
    if (NT_SUCCESS(Work->Status))
        ZwClose(Handle);
    KeSetEvent(&Work->Done, IO_NO_INCREMENT, FALSE);
}

static
NTSTATUS
NtfsTxfEnsureStaging(_In_ PVolumeContextBlock VolCB)
{
    NTFS_TXF_STAGING_WORK Work;
    NTSTATUS Status = STATUS_SUCCESS;

    if (ReadBooleanAcquire(&VolCB->TxfStagingReady))
        return STATUS_SUCCESS;

    KeEnterCriticalRegion();
    ExfAcquirePushLockExclusive(&VolCB->TxfStagingLock);
    if (!VolCB->TxfStagingReady)
    {
        Work.VolCB = VolCB;
        Work.Status = STATUS_UNSUCCESSFUL;
        KeInitializeEvent(&Work.Done, NotificationEvent, FALSE);
        ExInitializeWorkItem(&Work.Item, NtfsTxfStagingWorker, &Work);
        ExQueueWorkItem(&Work.Item, DelayedWorkQueue);
        KeWaitForSingleObject(&Work.Done, Executive, KernelMode, FALSE, NULL);
        Status = Work.Status;
        if (NT_SUCCESS(Status))
        {
            /* Published after the staging work, so the unlocked fast path above cannot see it early */
            WriteBooleanRelease(&VolCB->TxfStagingReady, TRUE);
        }
    }
    ExfReleasePushLockExclusive(&VolCB->TxfStagingLock);
    KeLeaveCriticalRegion();
    return NT_SUCCESS(Status) ? STATUS_SUCCESS : STATUS_RM_NOT_ACTIVE;
}

static
NTSTATUS
NtfsTxfStagePath(_In_ PNTFS_TXF_TRANSACTION Txf,
                 _Out_ PUNICODE_STRING Path)
{
    WCHAR Leaf[32];
    size_t Remaining;
    NTSTATUS Status;

    Status = RtlStringCchPrintfExW(Leaf, RTL_NUMBER_OF(Leaf), NULL, &Remaining, 0, L"%lu-%ld",
                                   Txf->Id, InterlockedIncrement(&Txf->NextStage));
    if (!NT_SUCCESS(Status))
        return Status;
    return NtfsTxfChild(Path, &NtfsTxfStagingRoot, Leaf,
                        (USHORT)((RTL_NUMBER_OF(Leaf) - Remaining) * sizeof(WCHAR)));
}

/* COMMIT LOG *****************************************************************/

static
NTSTATUS
NtfsTxfLogPath(_In_ ULONG Id,
               _Out_ PUNICODE_STRING Path)
{
    WCHAR Leaf[24];
    size_t Remaining;
    NTSTATUS Status;

    Status = RtlStringCchPrintfExW(Leaf, RTL_NUMBER_OF(Leaf), NULL, &Remaining, 0, L"%lu.log", Id);
    if (!NT_SUCCESS(Status))
        return Status;
    return NtfsTxfChild(Path, &NtfsTxfStagingRoot, Leaf,
                        (USHORT)((RTL_NUMBER_OF(Leaf) - Remaining) * sizeof(WCHAR)));
}

static
BOOLEAN
NtfsTxfIsLogName(_In_reads_bytes_(Length) PCWSTR Name,
                 _In_ ULONG Length)
{
    static const UNICODE_STRING Suffix = RTL_CONSTANT_STRING(L".log");
    UNICODE_STRING Tail;

    if (Length <= Suffix.Length)
        return FALSE;
    Tail.Buffer = (PWCH)((PUCHAR)Name + Length - Suffix.Length);
    Tail.Length = Tail.MaximumLength = Suffix.Length;
    return RtlEqualUnicodeString(&Tail, &Suffix, TRUE);
}

static
ULONG
NtfsTxfLogRecordSize(_In_ USHORT NameLength,
                     _In_ USHORT SourceLength,
                     _In_ USHORT PhysicalLength)
{
    return ALIGN_UP_BY(sizeof(NTFS_TXF_LOG_RECORD) + (ULONG)NameLength + SourceLength + PhysicalLength,
                       sizeof(ULONGLONG));
}

static
BOOLEAN
NtfsTxfSameFile(_In_ ULONGLONG Actual,
                _In_ ULONGLONG Identity)
{
    return Identity != 0 && Actual == Identity;
}

static
NTSTATUS
NtfsTxfBuildLog(_In_ PNTFS_TXF_TRANSACTION Txf)
{
    PNTFS_TXF_LOG_HEADER Header = NULL;
    PNTFS_TXF_LOG_RECORD Record;
    PLIST_ENTRY Entry;
    ULONG Size = NTFS_TXF_LOG_HEADER_SIZE;
    ULONG Count = 0;
    PUCHAR Cursor;
    NTSTATUS Status = STATUS_SUCCESS;

    ExAcquireFastMutex(&Txf->VolCB->TxfMutex);
    for (Entry = Txf->Changes.Flink; Entry != &Txf->Changes; Entry = Entry->Flink)
    {
        PNTFS_TXF_CHANGE Change = CONTAINING_RECORD(Entry, NTFS_TXF_CHANGE, Link);

        if (Change->Kind == NtfsTxfLocked)
            continue;
        Size += NtfsTxfLogRecordSize(Change->Name.Length, Change->Source.Length, Change->Physical.Length);
        Count++;
        if (Size > NTFS_TXF_LOG_MAX_SIZE)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }
    }
    if (NT_SUCCESS(Status) && Count)
    {
        Header = ExAllocatePoolZero(PagedPool, Size, TAG_NTFS_TXF);
        if (!Header)
            Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    if (Header)
    {
        Cursor = (PUCHAR)Header + NTFS_TXF_LOG_HEADER_SIZE;
        for (Entry = Txf->Changes.Flink; Entry != &Txf->Changes; Entry = Entry->Flink)
        {
            PNTFS_TXF_CHANGE Change = CONTAINING_RECORD(Entry, NTFS_TXF_CHANGE, Link);
            PUCHAR Strings;

            if (Change->Kind == NtfsTxfLocked)
                continue;
            Record = (PNTFS_TXF_LOG_RECORD)Cursor;
            Record->Kind = Change->Kind;
            Record->Directory = Change->Directory;
            Record->Identity = Change->Identity;
            Record->NameLength = Change->Name.Length;
            Record->SourceLength = Change->Source.Length;
            Record->PhysicalLength = Change->Physical.Length;
            Strings = (PUCHAR)(Record + 1);
            RtlCopyMemory(Strings, Change->Name.Buffer, Change->Name.Length);
            Strings += Change->Name.Length;
            if (Change->Source.Length)
                RtlCopyMemory(Strings, Change->Source.Buffer, Change->Source.Length);
            Strings += Change->Source.Length;
            if (Change->Physical.Length)
                RtlCopyMemory(Strings, Change->Physical.Buffer, Change->Physical.Length);
            Cursor += NtfsTxfLogRecordSize(Change->Name.Length, Change->Source.Length, Change->Physical.Length);
        }
        Header->Signature = NTFS_TXF_LOG_SIGNATURE;
        Header->Version = NTFS_TXF_LOG_VERSION;
        Header->State = NTFS_TXF_LOG_PREPARED;
        Header->Count = Count;
        Header->RecordBytes = Size - NTFS_TXF_LOG_HEADER_SIZE;
        Header->Checksum = RtlComputeCrc32(0, (PUCHAR)Header + NTFS_TXF_LOG_HEADER_SIZE, Header->RecordBytes);
        Txf->Log = Header;
        Txf->LogSize = Size;
    }
    ExReleaseFastMutex(&Txf->VolCB->TxfMutex);
    return Status;
}

static
NTSTATUS
NtfsTxfReadLogRecord(_In_ PNTFS_TXF_LOG_HEADER Header,
                     _Inout_ PULONG Offset,
                     _Out_ PNTFS_TXF_LOG_RECORD* Record,
                     _Out_ PUNICODE_STRING Name,
                     _Out_ PUNICODE_STRING Source,
                     _Out_ PUNICODE_STRING Physical)
{
    PNTFS_TXF_LOG_RECORD Current;
    ULONG End = NTFS_TXF_LOG_HEADER_SIZE + Header->RecordBytes;
    ULONG Size;
    PWCHAR Strings;

    if (*Offset > End || End - *Offset < sizeof(NTFS_TXF_LOG_RECORD))
        return STATUS_FILE_CORRUPT_ERROR;
    Current = (PNTFS_TXF_LOG_RECORD)((PUCHAR)Header + *Offset);
    Size = NtfsTxfLogRecordSize(Current->NameLength, Current->SourceLength, Current->PhysicalLength);
    if (Size > End - *Offset || Current->Kind > NtfsTxfLocked || Current->NameLength == 0 ||
        (Current->NameLength | Current->SourceLength | Current->PhysicalLength) & (sizeof(WCHAR) - 1))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    Strings = (PWCHAR)(Current + 1);
    Name->Buffer = Strings;
    Name->Length = Name->MaximumLength = Current->NameLength;
    Source->Buffer = (PWCHAR)((PUCHAR)Strings + Current->NameLength);
    Source->Length = Source->MaximumLength = Current->SourceLength;
    Physical->Buffer = (PWCHAR)((PUCHAR)Source->Buffer + Current->SourceLength);
    Physical->Length = Physical->MaximumLength = Current->PhysicalLength;
    *Record = Current;
    *Offset += Size;
    return STATUS_SUCCESS;
}

static
BOOLEAN
NtfsTxfValidLog(_In_reads_bytes_(Size) PNTFS_TXF_LOG_HEADER Header,
                _In_ ULONG Size)
{
    return Size >= NTFS_TXF_LOG_HEADER_SIZE &&
           Header->Signature == NTFS_TXF_LOG_SIGNATURE &&
           Header->Version == NTFS_TXF_LOG_VERSION &&
           Header->RecordBytes <= Size - NTFS_TXF_LOG_HEADER_SIZE &&
           Header->Checksum == RtlComputeCrc32(0, (PUCHAR)Header + NTFS_TXF_LOG_HEADER_SIZE, Header->RecordBytes);
}

static
NTSTATUS
NtfsTxfWriteLog(_In_ PNTFS_TXF_TRANSACTION Txf,
                _In_ ULONG Length)
{
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Offset;
    NTSTATUS Status;

    Offset.QuadPart = 0;
    Status = NtfsTxfWriteAll(Txf->LogHandle, Txf->Log, Length, &Offset);
    if (NT_SUCCESS(Status))
        Status = ZwFlushBuffersFile(Txf->LogHandle, &IoStatus);
    return Status;
}

static
VOID
NtfsTxfDeleteLog(_In_ PNTFS_TXF_TRANSACTION Txf)
{
    UNICODE_STRING Path;

    if (Txf->LogHandle)
        ZwClose(Txf->LogHandle);
    Txf->LogHandle = NULL;
    if (Txf->Log && NT_SUCCESS(NtfsTxfLogPath(Txf->Id, &Path)))
    {
        NtfsTxfDeleteOne(Txf->VolCB, &Path);
        NtfsTxfFreeString(&Path);
    }
}

static
BOOLEAN
NtfsTxfNotFound(_In_ NTSTATUS Status)
{
    return Status == STATUS_OBJECT_NAME_NOT_FOUND || Status == STATUS_OBJECT_PATH_NOT_FOUND ||
           Status == STATUS_NO_SUCH_FILE || Status == STATUS_FILE_DELETED;
}

static
NTSTATUS
NtfsTxfApplyStep(_In_ PVolumeContextBlock VolCB,
                 _In_ NTFS_TXF_KIND Kind,
                 _In_ ULONGLONG Identity,
                 _In_ PCUNICODE_STRING Name,
                 _In_ PCUNICODE_STRING Source,
                 _In_ PCUNICODE_STRING Physical)
{
    NTFS_TXF_INFO Info;
    NTSTATUS Status;

    switch (Kind)
    {
        case NtfsTxfCreated:
        case NtfsTxfShadow:
            if (Kind == NtfsTxfShadow && !Identity)
                return STATUS_SUCCESS;
            Status = NtfsTxfQuery(VolCB, Physical, &Info);
            if (!NT_SUCCESS(Status))
                return NtfsTxfNotFound(Status) ? STATUS_SUCCESS : Status;
            if (Kind == NtfsTxfCreated)
                Status = NtfsTxfSetName(VolCB, Physical, Name, FALSE);
            else
            {
                Status = NtfsTxfCopyData(VolCB, Physical, NULL, Identity, TRUE);
                if (Status == STATUS_INVALID_PARAMETER || NtfsTxfNotFound(Status))
                    Status = STATUS_SUCCESS;
            }
            break;

        case NtfsTxfDeleted:
        case NtfsTxfRenamed:
        case NtfsTxfLinked:
            if (Kind == NtfsTxfLinked)
            {
                Status = NtfsTxfQuery(VolCB, Name, &Info);
                if (!NT_SUCCESS(Status) && !NtfsTxfNotFound(Status))
                    return Status;
                if (NT_SUCCESS(Status) && NtfsTxfSameFile(Info.FileReference, Identity))
                    return STATUS_SUCCESS;
            }
            Status = NtfsTxfQuery(VolCB, Kind == NtfsTxfDeleted ? Name : Source, &Info);
            if (!NT_SUCCESS(Status))
                return NtfsTxfNotFound(Status) ? STATUS_SUCCESS : Status;
            if (!NtfsTxfSameFile(Info.FileReference, Identity))
                return STATUS_SUCCESS;
            if (Kind == NtfsTxfDeleted)
                Status = NtfsTxfDeleteOne(VolCB, Name);
            else
                Status = NtfsTxfSetName(VolCB, Source, Name, Kind == NtfsTxfLinked);
            break;

        case NtfsTxfLocked:
            return STATUS_SUCCESS;

        default:
            return STATUS_INVALID_PARAMETER;
    }
    if (NT_SUCCESS(Status))
        Status = NtfsFlushVolume(VolCB, FALSE);
    return Status;
}

static
NTSTATUS
NtfsTxfReplayLog(_In_ PVolumeContextBlock VolCB,
                 _In_ PNTFS_TXF_LOG_HEADER Header)
{
    PNTFS_TXF_LOG_RECORD Record;
    UNICODE_STRING Name, Source, Physical;
    ULONG Offset = NTFS_TXF_LOG_HEADER_SIZE;
    ULONG Index;
    NTSTATUS Status;

    for (Index = 0; Index < Header->Count; Index++)
    {
        Status = NtfsTxfReadLogRecord(Header, &Offset, &Record, &Name, &Source, &Physical);
        if (!NT_SUCCESS(Status))
            return Status;
        if (Name.Buffer[0] != L'\\' || NtfsTxfIsStaging(&Name) ||
            (Source.Length && (Source.Buffer[0] != L'\\' || NtfsTxfIsStaging(&Source))) ||
            ((Record->Kind == NtfsTxfRenamed || Record->Kind == NtfsTxfLinked) && Source.Length == 0) ||
            ((Record->Kind == NtfsTxfCreated || Record->Kind == NtfsTxfShadow) &&
             !NtfsTxfUnder(&NtfsTxfStagingRoot, &Physical)))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        Status = NtfsTxfApplyStep(VolCB, Record->Kind, Record->Identity, &Name, &Source, &Physical);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("TxF: replay of %wZ failed with 0x%08lx\n", &Name, Status);
            return Status;
        }
    }
    return NtfsFlushVolume(VolCB, FALSE);
}

static
VOID
NtfsTxfDiscardLogged(_In_ PVolumeContextBlock VolCB,
                     _In_ PNTFS_TXF_LOG_HEADER Header)
{
    PNTFS_TXF_LOG_RECORD Record;
    UNICODE_STRING Name, Source, Physical;
    ULONG Offset = NTFS_TXF_LOG_HEADER_SIZE;
    ULONG Index;

    for (Index = 0; Index < Header->Count; Index++)
    {
        if (!NT_SUCCESS(NtfsTxfReadLogRecord(Header, &Offset, &Record, &Name, &Source, &Physical)))
            return;
        if ((Record->Kind == NtfsTxfCreated || Record->Kind == NtfsTxfShadow) &&
            NtfsTxfUnder(&NtfsTxfStagingRoot, &Physical) && NtfsTxfExists(VolCB, &Physical))
        {
            NtfsTxfDeleteTree(VolCB, &Physical, FALSE);
        }
    }
}

static
NTSTATUS
NtfsTxfReadLog(_In_ PVolumeContextBlock VolCB,
               _In_ PCUNICODE_STRING Path,
               _Out_ PNTFS_TXF_LOG_HEADER* Log,
               _Out_ PULONG LogSize)
{
    FILE_STANDARD_INFORMATION Standard;
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Offset;
    PVOID Buffer;
    HANDLE Handle;
    NTSTATUS Status;

    *Log = NULL;
    *LogSize = 0;
    Status = NtfsTxfOpen(VolCB, Path, FILE_READ_DATA, 0, FILE_OPEN, FILE_NON_DIRECTORY_FILE, &Handle);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ZwQueryInformationFile(Handle, &IoStatus, &Standard, sizeof(Standard), FileStandardInformation);
    if (NT_SUCCESS(Status) &&
        (Standard.EndOfFile.QuadPart < NTFS_TXF_LOG_HEADER_SIZE || Standard.EndOfFile.QuadPart > NTFS_TXF_LOG_MAX_SIZE))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
    }
    if (!NT_SUCCESS(Status))
    {
        ZwClose(Handle);
        return Status;
    }
    Buffer = ExAllocatePoolZero(PagedPool, (SIZE_T)Standard.EndOfFile.QuadPart, TAG_NTFS_TXF);
    if (!Buffer)
    {
        ZwClose(Handle);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Offset.QuadPart = 0;
    Status = ZwReadFile(Handle, NULL, NULL, NULL, &IoStatus, Buffer, (ULONG)Standard.EndOfFile.QuadPart, &Offset, NULL);
    ZwClose(Handle);
    if (NT_SUCCESS(Status) && IoStatus.Information != (ULONG_PTR)Standard.EndOfFile.QuadPart)
        Status = STATUS_FILE_CORRUPT_ERROR;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, TAG_NTFS_TXF);
        return Status;
    }
    *Log = Buffer;
    *LogSize = (ULONG)Standard.EndOfFile.QuadPart;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsTxfRecoverOneLog(_In_ PVolumeContextBlock VolCB,
                     _In_ HANDLE Staging,
                     _Inout_ PUCHAR Buffer,
                     _Out_ PBOOLEAN Found)
{
    PFILE_DIRECTORY_INFORMATION Entry = (PFILE_DIRECTORY_INFORMATION)Buffer;
    PNTFS_TXF_LOG_HEADER Log;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Path;
    ULONG LogSize;
    NTSTATUS Status;
    BOOLEAN Restart = TRUE;

    *Found = FALSE;
    for (;;)
    {
        Status = ZwQueryDirectoryFile(Staging, NULL, NULL, NULL, &IoStatus, Buffer, PAGE_SIZE,
                                      FileDirectoryInformation, TRUE, NULL, Restart);
        Restart = FALSE;
        if (Status == STATUS_NO_MORE_FILES || Status == STATUS_NO_SUCH_FILE)
            return STATUS_SUCCESS;
        if (!NT_SUCCESS(Status))
            return Status;
        if (!(Entry->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
            NtfsTxfIsLogName(Entry->FileName, Entry->FileNameLength))
        {
            break;
        }
    }

    *Found = TRUE;
    Status = NtfsTxfChild(&Path, &NtfsTxfStagingRoot, Entry->FileName, (USHORT)Entry->FileNameLength);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsTxfReadLog(VolCB, &Path, &Log, &LogSize);
    if (NT_SUCCESS(Status))
    {
        if (!NtfsTxfValidLog(Log, LogSize) ||
            (Log->State != NTFS_TXF_LOG_PREPARED && Log->State != NTFS_TXF_LOG_COMMITTED))
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
        }
        else if (Log->State == NTFS_TXF_LOG_COMMITTED)
        {
            Status = NtfsTxfReplayLog(VolCB, Log);
            DPRINT1("TxF: replayed the committed log %wZ (%lu steps): 0x%08lx\n", &Path, Log->Count, Status);
        }
        if (NT_SUCCESS(Status))
            Status = NtfsTxfDeleteOne(VolCB, &Path);
        if (NT_SUCCESS(Status))
            NtfsTxfDiscardLogged(VolCB, Log);
    }
    if (Log)
        ExFreePoolWithTag(Log, TAG_NTFS_TXF);
    NtfsTxfFreeString(&Path);
    return Status;
}

static
NTSTATUS
NtfsTxfRecoverStaging(_In_ PVolumeContextBlock VolCB)
{
    HANDLE Staging;
    PUCHAR Buffer;
    BOOLEAN Found;
    NTSTATUS Status;

    ASSERT(!ReadAcquire(&VolCB->TxfActiveCount));
    Status = NtfsTxfOpenStaging(VolCB, FALSE, &Staging);
    if (!NT_SUCCESS(Status))
        return NtfsTxfNotFound(Status) ? STATUS_SUCCESS : Status;
    Buffer = ExAllocatePoolWithTag(PagedPool, PAGE_SIZE, TAG_NTFS_TXF);
    if (!Buffer)
    {
        ZwClose(Staging);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    do
    {
        Status = NtfsTxfRecoverOneLog(VolCB, Staging, Buffer, &Found);
    } while (NT_SUCCESS(Status) && Found);
    ExFreePoolWithTag(Buffer, TAG_NTFS_TXF);
    ZwClose(Staging);

    if (NT_SUCCESS(Status))
        Status = NtfsTxfDeleteTree(VolCB, &NtfsTxfStagingRoot, TRUE);
    if (NT_SUCCESS(Status))
        Status = NtfsFlushVolume(VolCB, FALSE);
    return Status;
}

static
NTSTATUS
NtfsTxfRecoverIfPending(_In_ PVolumeContextBlock VolCB,
                        _In_ PDEVICE_OBJECT VolumeDeviceObject)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (!ReadAcquire(&VolCB->TxfRecoveryPending) ||
        VolCB->TxfRecoveryThread == PsGetCurrentThread() ||
        ReadAcquire(&VolCB->TxfActiveCount))
    {
        return STATUS_SUCCESS;
    }

    KeEnterCriticalRegion();
    ExfAcquirePushLockExclusive(&VolCB->TxfStagingLock);
    if (ReadAcquire(&VolCB->TxfRecoveryPending) && !ReadAcquire(&VolCB->TxfActiveCount))
    {
        VolCB->TxfRecoveryThread = PsGetCurrentThread();
        Status = NtfsTxfEnsureDeviceName(VolCB, VolumeDeviceObject);
        if (NT_SUCCESS(Status))
            Status = NtfsTxfRecoverStaging(VolCB);
        if (NT_SUCCESS(Status))
            WriteRelease(&VolCB->TxfRecoveryPending, FALSE);
        VolCB->TxfRecoveryThread = NULL;
    }
    ExfReleasePushLockExclusive(&VolCB->TxfStagingLock);
    KeLeaveCriticalRegion();
    return Status;
}

/* KTM ************************************************************************/

static
VOID
NtfsTxfSetActive(_In_ PNTFS_TXF_TRANSACTION Txf,
                 _In_ BOOLEAN Active)
{
    ExAcquireFastMutex(&Txf->VolCB->TxfMutex);
    Txf->Ending = TRUE;
    Txf->ActiveThread = Active ? PsGetCurrentThread() : NULL;
    ExReleaseFastMutex(&Txf->VolCB->TxfMutex);
}

static
NTSTATUS
NtfsTxfPrepare(_In_ PNTFS_TXF_TRANSACTION Txf)
{
    PVolumeContextBlock VolCB = Txf->VolCB;
    UNICODE_STRING Path;
    PLIST_ENTRY Entry;
    NTFS_TXF_INFO Info;
    NTSTATUS Status;

    NtfsTxfSetActive(Txf, TRUE);
    Txf->Prepared = TRUE;
    for (Entry = Txf->Changes.Flink; Entry != &Txf->Changes; Entry = Entry->Flink)
    {
        PNTFS_TXF_CHANGE Change = CONTAINING_RECORD(Entry, NTFS_TXF_CHANGE, Link);

        if (Change->Kind == NtfsTxfCreated && NT_SUCCESS(NtfsTxfQuery(VolCB, &Change->Physical, &Info)))
            Change->Identity = Info.FileReference;
    }

    Status = NtfsTxfBuildLog(Txf);
    if (NT_SUCCESS(Status) && Txf->Log)
        Status = NtfsFlushVolume(VolCB, FALSE);
    if (NT_SUCCESS(Status) && Txf->Log)
        Status = NtfsTxfLogPath(Txf->Id, &Path);
    if (NT_SUCCESS(Status) && Txf->Log)
    {
        Status = NtfsTxfOpen(VolCB, &Path, FILE_WRITE_DATA, FILE_ATTRIBUTE_NORMAL, FILE_SUPERSEDE,
                             FILE_NON_DIRECTORY_FILE, &Txf->LogHandle);
        NtfsTxfFreeString(&Path);
        if (NT_SUCCESS(Status))
            Status = NtfsTxfWriteLog(Txf, Txf->LogSize);
        if (!NT_SUCCESS(Status))
            DPRINT1("TxF: writing the commit log of transaction %lu failed with 0x%08lx\n", Txf->Id, Status);
    }
    NtfsTxfSetActive(Txf, FALSE);
    return Status;
}

static
BOOLEAN
NtfsTxfApply(_In_ PNTFS_TXF_TRANSACTION Txf)
{
    PVolumeContextBlock VolCB = Txf->VolCB;
    PLIST_ENTRY Entry;
    NTSTATUS Status;

    if (!Txf->Prepared && !NT_SUCCESS(NtfsTxfPrepare(Txf)))
        DPRINT1("TxF: transaction %lu commits without a durable log\n", Txf->Id);
    NtfsTxfSetActive(Txf, TRUE);
    if (Txf->LogHandle)
    {
        Txf->Log->State = NTFS_TXF_LOG_COMMITTED;
        Status = NtfsTxfWriteLog(Txf, NTFS_TXF_LOG_HEADER_SIZE);
        if (!NT_SUCCESS(Status))
            DPRINT1("TxF: marking transaction %lu committed failed with 0x%08lx\n", Txf->Id, Status);
    }

    for (Entry = Txf->Changes.Flink; Entry != &Txf->Changes; Entry = Entry->Flink)
    {
        PNTFS_TXF_CHANGE Change = CONTAINING_RECORD(Entry, NTFS_TXF_CHANGE, Link);

        Status = NtfsTxfApplyStep(VolCB, Change->Kind, Change->Identity, &Change->Name, &Change->Source,
                                  &Change->Physical);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("TxF: commit of %wZ failed with 0x%08lx, left to recovery\n", &Change->Name, Status);
            return FALSE;
        }
    }
    return TRUE;
}

static
BOOLEAN
NtfsTxfDiscard(_In_ PNTFS_TXF_TRANSACTION Txf)
{
    PLIST_ENTRY Entry;
    BOOLEAN Complete = TRUE;

    for (Entry = Txf->Changes.Flink; Entry != &Txf->Changes; Entry = Entry->Flink)
    {
        PNTFS_TXF_CHANGE Change = CONTAINING_RECORD(Entry, NTFS_TXF_CHANGE, Link);

        if ((Change->Kind == NtfsTxfCreated || Change->Kind == NtfsTxfShadow) &&
            Change->Physical.Buffer && NtfsTxfExists(Txf->VolCB, &Change->Physical) &&
            !NT_SUCCESS(NtfsTxfDeleteTree(Txf->VolCB, &Change->Physical, FALSE)))
        {
            DPRINT1("TxF: discard of %wZ left residue, left to recovery\n", &Change->Physical);
            Complete = FALSE;
        }
    }
    return Complete;
}

static
VOID
NtfsTxfEnd(_In_ PNTFS_TXF_TRANSACTION Txf,
           _In_ BOOLEAN Commit)
{
    PVolumeContextBlock VolCB = Txf->VolCB;
    BOOLEAN Complete = TRUE;

    if (Commit)
        Complete = NtfsTxfApply(Txf);
    NtfsTxfSetActive(Txf, TRUE);
    if (Complete)
    {
        NtfsTxfDeleteLog(Txf);
        Complete = NtfsTxfDiscard(Txf);
    }
    else if (Txf->LogHandle)
    {
        ZwClose(Txf->LogHandle);
        Txf->LogHandle = NULL;
    }

    ExAcquireFastMutex(&VolCB->TxfMutex);
    RemoveEntryList(&Txf->Link);
    InitializeListHead(&Txf->Link);
    InterlockedDecrement(&VolCB->TxfActiveCount);
    Txf->ActiveThread = NULL;
    if (!Complete)
        WriteRelease(&VolCB->TxfRecoveryPending, TRUE);
    ExReleaseFastMutex(&VolCB->TxfMutex);
}

static
NTSTATUS
NTAPI
NtfsTxfNotification(_In_ PKENLISTMENT EnlistmentObject,
                    _In_ PVOID RMContext,
                    _In_ PVOID TransactionContext,
                    _In_ ULONG TransactionNotification,
                    _Inout_ PLARGE_INTEGER TmVirtualClock,
                    _In_ ULONG ArgumentLength,
                    _In_ PVOID Argument)
{
    PNTFS_TXF_TRANSACTION Txf = TransactionContext;
    HANDLE Enlistment;

    UNREFERENCED_PARAMETER(RMContext);
    UNREFERENCED_PARAMETER(ArgumentLength);
    UNREFERENCED_PARAMETER(Argument);

    switch (TransactionNotification)
    {
        case TRANSACTION_NOTIFY_PREPREPARE:
            TmPrePrepareComplete(EnlistmentObject, TmVirtualClock);
            break;

        case TRANSACTION_NOTIFY_PREPARE:
            if (NT_SUCCESS(NtfsTxfPrepare(Txf)))
                TmPrepareComplete(EnlistmentObject, TmVirtualClock);
            else
                TmRollbackEnlistment(EnlistmentObject, TmVirtualClock);
            break;

        case TRANSACTION_NOTIFY_COMMIT:
        case TRANSACTION_NOTIFY_ROLLBACK:
            NtfsTxfEnd(Txf, TransactionNotification == TRANSACTION_NOTIFY_COMMIT);
            Enlistment = Txf->EnlistmentHandle;
            Txf->EnlistmentHandle = NULL;
            if (TransactionNotification == TRANSACTION_NOTIFY_COMMIT)
                TmCommitComplete(EnlistmentObject, TmVirtualClock);
            else
                TmRollbackComplete(EnlistmentObject, TmVirtualClock);
            if (Enlistment)
                ZwClose(Enlistment);
            NtfsTxfDereference(Txf);
            break;

        default:
            break;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsTxfEnsureResourceManager(VOID)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    PKRESOURCEMANAGER ResourceManager;
    HANDLE TmHandle, RmHandle;
    NTSTATUS Status;
    GUID Guid;

    if (NtfsTxfResourceManager)
        return STATUS_SUCCESS;

    InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateTransactionManager(&TmHandle, TRANSACTIONMANAGER_ALL_ACCESS, &ObjectAttributes,
                                        NULL, TRANSACTION_MANAGER_VOLATILE, 0);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ExUuidCreate(&Guid);
    if (NT_SUCCESS(Status))
    {
        Status = ZwCreateResourceManager(&RmHandle, RESOURCEMANAGER_ALL_ACCESS, TmHandle, &Guid,
                                         &ObjectAttributes, RESOURCE_MANAGER_VOLATILE, NULL);
    }
    if (!NT_SUCCESS(Status))
    {
        ZwClose(TmHandle);
        return Status;
    }
    Status = ObReferenceObjectByHandle(RmHandle, 0, *TmResourceManagerObjectType, KernelMode,
                                       (PVOID*)&ResourceManager, NULL);
    if (NT_SUCCESS(Status))
    {
        Status = TmEnableCallbacks(ResourceManager, NtfsTxfNotification, NULL);
        if (NT_SUCCESS(Status) &&
            InterlockedCompareExchangePointer((PVOID*)&NtfsTxfResourceManager, ResourceManager, NULL) == NULL)
        {
            return STATUS_SUCCESS;
        }
        ObDereferenceObject(ResourceManager);
    }
    ZwClose(RmHandle);
    ZwClose(TmHandle);
    return NT_SUCCESS(Status) ? STATUS_SUCCESS : Status;
}

static
NTSTATUS
NtfsTxfFindTransaction(_In_ PVolumeContextBlock VolCB,
                       _In_ PKTRANSACTION Transaction,
                       _Out_ PNTFS_TXF_TRANSACTION* Result)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    PNTFS_TXF_TRANSACTION Txf = NULL;
    PLIST_ENTRY Entry;
    NTSTATUS Status = STATUS_SUCCESS;

    *Result = NULL;
    if (!TmIsTransactionActive(Transaction))
        return STATUS_TRANSACTION_NOT_ACTIVE;
    Status = NtfsTxfEnsureResourceManager();
    if (!NT_SUCCESS(Status))
        return STATUS_RM_NOT_ACTIVE;

    KeEnterCriticalRegion();
    ExfAcquirePushLockExclusive(&VolCB->TxfStagingLock);
    ExAcquireFastMutex(&VolCB->TxfMutex);
    for (Entry = VolCB->TxfTransactions.Flink; Entry != &VolCB->TxfTransactions; Entry = Entry->Flink)
    {
        PNTFS_TXF_TRANSACTION Candidate = CONTAINING_RECORD(Entry, NTFS_TXF_TRANSACTION, Link);

        if (Candidate->Transaction == Transaction)
        {
            Txf = Candidate;
            break;
        }
    }
    if (Txf)
    {
        if (Txf->Ending)
            Status = STATUS_TRANSACTION_NOT_ACTIVE;
        else
            NtfsTxfReference(Txf);
    }
    ExReleaseFastMutex(&VolCB->TxfMutex);

    if (!Txf)
    {
        Txf = ExAllocatePoolZero(NonPagedPool, sizeof(*Txf), TAG_NTFS_TXF);
        if (!Txf)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        else
        {
            Txf->References = 2;
            Txf->VolCB = VolCB;
            Txf->Transaction = Transaction;
            ObReferenceObject(Transaction);
            InitializeListHead(&Txf->Changes);
            InitializeListHead(&Txf->Readers);
            ExAcquireFastMutex(&VolCB->TxfMutex);
            Txf->Id = ++VolCB->TxfNextId;
            InsertTailList(&VolCB->TxfTransactions, &Txf->Link);
            InterlockedIncrement(&VolCB->TxfActiveCount);
            ExReleaseFastMutex(&VolCB->TxfMutex);

            InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
            Status = TmCreateEnlistment(&Txf->EnlistmentHandle,
                                        KernelMode,
                                        ENLISTMENT_ALL_ACCESS,
                                        &ObjectAttributes,
                                        NtfsTxfResourceManager,
                                        Transaction,
                                        0,
                                        TRANSACTION_NOTIFY_PREPREPARE | TRANSACTION_NOTIFY_PREPARE |
                                            TRANSACTION_NOTIFY_COMMIT | TRANSACTION_NOTIFY_ROLLBACK,
                                        Txf);
            if (!NT_SUCCESS(Status))
            {
                ExAcquireFastMutex(&VolCB->TxfMutex);
                Txf->Ending = TRUE;
                RemoveEntryList(&Txf->Link);
                InitializeListHead(&Txf->Link);
                InterlockedDecrement(&VolCB->TxfActiveCount);
                ExReleaseFastMutex(&VolCB->TxfMutex);
                NtfsTxfDereference(Txf);
                NtfsTxfDereference(Txf);
                Txf = NULL;
            }
        }
    }
    ExfReleasePushLockExclusive(&VolCB->TxfStagingLock);
    KeLeaveCriticalRegion();

    if (!NT_SUCCESS(Status))
        return Status;
    *Result = Txf;
    return STATUS_SUCCESS;
}

/* STREAMS ********************************************************************/

static
BOOLEAN
NtfsTxfStreamHasWriters(_In_ PVolumeContextBlock VolCB,
                        _In_ ULONGLONG FileReference)
{
    PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, FileReference);
    PLIST_ENTRY Entry;
    BOOLEAN Writers = FALSE;

    NtfsLockStreamBucket(VolCB, FileReference);
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PStreamContextBlock StreamCB = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

        if (StreamCB->FileReference == FileReference &&
            StreamCB->ShareAccess.Writers != 0)
        {
            Writers = TRUE;
            break;
        }
    }
    NtfsUnlockStreamBucket(VolCB, FileReference);
    return Writers;
}

static
PStreamContextBlock
NtfsTxfReferenceDataStream(_In_ PVolumeContextBlock VolCB,
                           _In_ ULONGLONG FileReference)
{
    PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, FileReference);
    PStreamContextBlock DataStream = NULL;
    PLIST_ENTRY Entry;

    NtfsLockStreamBucket(VolCB, FileReference);
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PStreamContextBlock StreamCB = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

        if (StreamCB->FileReference == FileReference &&
            StreamCB->RequestedType == TypeData && !StreamCB->RequestedStream.Length)
        {
            DataStream = StreamCB;
            DataStream->ReferenceCount++;
            break;
        }
    }
    NtfsUnlockStreamBucket(VolCB, FileReference);
    return DataStream;
}

/* A file mapped as an image, or as data by a user, cannot be deleted; a transaction learns it when it asks, not at commit */
static
BOOLEAN
NtfsTxfSectionKeepsFile(_In_ PVolumeContextBlock VolCB,
                        _In_ ULONGLONG FileReference)
{
    PStreamContextBlock DataStream = NtfsTxfReferenceDataStream(VolCB, FileReference);
    BOOLEAN Kept;

    if (!DataStream)
        return FALSE;

    Kept = !MmFlushImageSection(&DataStream->SectionObjectPointers, MmFlushForDelete) ||
           !MmCanFileBeTruncated(&DataStream->SectionObjectPointers, NULL);
    NtfsDereferenceStreamContext(VolCB, DataStream);
    return Kept;
}

static
PStreamContextBlock
NtfsTxfNextDataStream(_In_ PVolumeContextBlock VolCB,
                      _In_ ULONGLONG FileReference,
                      _In_opt_ PStreamContextBlock Previous)
{
    PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, FileReference);
    PStreamContextBlock DataStream = NULL;
    PLIST_ENTRY Entry;

    NtfsLockStreamBucket(VolCB, FileReference);
    for (Entry = Previous ? Previous->HashEntry.Flink : Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PStreamContextBlock StreamCB = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

        if (StreamCB->FileReference == FileReference && StreamCB->RequestedType == TypeData)
        {
            DataStream = StreamCB;
            DataStream->ReferenceCount++;
            break;
        }
    }
    NtfsUnlockStreamBucket(VolCB, FileReference);
    if (Previous)
        NtfsDereferenceStreamContext(VolCB, Previous);
    return DataStream;
}

static
NTSTATUS
NtfsTxfCheckWriters(_In_ PVolumeContextBlock VolCB,
                    _In_ ULONGLONG FileReference)
{
    PStreamContextBlock DataStream;
    NTSTATUS Status = STATUS_SUCCESS;

    if (NtfsTxfStreamHasWriters(VolCB, FileReference))
        return STATUS_TRANSACTIONAL_CONFLICT;
    for (DataStream = NtfsTxfNextDataStream(VolCB, FileReference, NULL);
         DataStream;
         DataStream = NtfsTxfNextDataStream(VolCB, FileReference, DataStream))
    {
        if (!MmFlushImageSection(&DataStream->SectionObjectPointers, MmFlushForWrite))
            Status = STATUS_SHARING_VIOLATION;
        else if (MmDoesFileHaveUserWritableReferences(&DataStream->SectionObjectPointers))
            Status = STATUS_TRANSACTIONAL_CONFLICT;
        if (!NT_SUCCESS(Status))
        {
            NtfsDereferenceStreamContext(VolCB, DataStream);
            break;
        }
    }
    return Status;
}

/* CREATE *********************************************************************/

VOID
NtfsTxfInitializeVolume(_Inout_ PVolumeContextBlock VolCB)
{
    PNtfsFileRecord Record = NULL;
    ULONG Remaining = 0;
    NTSTATUS Status;

    ExInitializeFastMutex(&VolCB->TxfMutex);
    InitializeListHead(&VolCB->TxfTransactions);
    VolCB->TxfActiveCount = 0;
    VolCB->TxfNextId = 0;
    ExInitializePushLock(&VolCB->TxfStagingLock.Value);
    VolCB->TxfStagingReady = FALSE;
    RtlInitEmptyUnicodeString(&VolCB->TxfDeviceName, NULL, 0);
    VolCB->TxfRecoveryThread = NULL;
    VolCB->TxfRecoveryPending = FALSE;
    if (!NtfsTxfVolumeSupported(VolCB))
        return;

    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(NtfsVolumeGetMft(VolCB->DiskVolume), NtfsTxfStagingRoot.Buffer,
                                                         NtfsTxfStagingRoot.Length / sizeof(WCHAR), TRUE, &Remaining,
                                                         &Record);
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    if (Record)
        NtfsFileRecordDestroy(Record);
    WriteRelease(&VolCB->TxfRecoveryPending, NT_SUCCESS(Status) && Remaining == 0 && Record);
}

BOOLEAN
NtfsTxfVolumeSupported(_In_ PVolumeContextBlock VolCB)
{
    return !NtfsVolumeIsReadOnly(VolCB->DiskVolume);
}

static
BOOLEAN
NtfsTxfIsDefaultStream(_In_ PCUNICODE_STRING Stream)
{
    static const UNICODE_STRING Default = RTL_CONSTANT_STRING(L"::$DATA");

    return Stream->Length == 0 || RtlEqualUnicodeString(Stream, &Default, TRUE);
}

static
BOOLEAN
NtfsTxfNamedStreamHandle(_In_ PFileContextBlock FileCB)
{
    return FileCB->RequestedStream && FileCB->RequestedStream[0];
}

static
BOOLEAN
NtfsTxfWriteIntent(_In_ ACCESS_MASK Access,
                   _In_ ULONG Disposition)
{
    return (Access & NTFS_TXF_WRITE_ACCESS) ||
           Disposition == FILE_SUPERSEDE ||
           Disposition == FILE_OVERWRITE ||
           Disposition == FILE_OVERWRITE_IF;
}

static
NTSTATUS
NtfsTxfReplaceName(_Inout_ PFILE_OBJECT FileObject,
                   _In_ PCUNICODE_STRING Physical,
                   _In_ PCUNICODE_STRING Stream)
{
    UNICODE_STRING Name;
    PWCHAR Buffer;
    NTSTATUS Status;

    Status = NtfsTxfJoin(&Name, Physical, NULL, Stream->Buffer, Stream->Length);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Name.Length <= FileObject->FileName.MaximumLength)
    {
        RtlCopyMemory(FileObject->FileName.Buffer, Name.Buffer, Name.Length);
        FileObject->FileName.Length = Name.Length;
        NtfsTxfFreeString(&Name);
        return STATUS_SUCCESS;
    }
    Buffer = ExAllocatePoolWithTag(PagedPool, Name.Length, TAG_NTFS);
    if (!Buffer)
    {
        NtfsTxfFreeString(&Name);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlCopyMemory(Buffer, Name.Buffer, Name.Length);
    if (FileObject->FileName.Buffer)
        ExFreePool(FileObject->FileName.Buffer);
    FileObject->FileName.Buffer = Buffer;
    FileObject->FileName.Length = FileObject->FileName.MaximumLength = Name.Length;
    NtfsTxfFreeString(&Name);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsTxfRecordOpen(_In_ PNTFS_TXF_TRANSACTION Txf,
                  _Inout_ PNTFS_TXF_OPEN Open,
                  _In_ NTFS_TXF_KIND Kind,
                  _In_ PCUNICODE_STRING Name,
                  _In_opt_ PCUNICODE_STRING Physical,
                  _In_ ULONGLONG FileReference,
                  _In_ ULONGLONG Identity,
                  _In_ BOOLEAN Directory)
{
    PVolumeContextBlock VolCB = Txf->VolCB;
    PNTFS_TXF_CHANGE Change;
    NTSTATUS Status;

    ASSERT(!Open->Recorded);
    if (Open->Change)
    {
        ExAcquireFastMutex(&VolCB->TxfMutex);
        Open->Change->Users = 0;
        ExReleaseFastMutex(&VolCB->TxfMutex);
        NtfsTxfDereference(Open->ChangeOwner);
        Open->Change = NULL;
        Open->ChangeOwner = NULL;
    }
    Status = NtfsTxfNewChange(Kind, Name, NULL, Physical, FileReference, Identity, Directory, &Change);
    if (!NT_SUCCESS(Status))
        return Status;
    Change->Users = 1;

    ExAcquireFastMutex(&VolCB->TxfMutex);
    if (Txf->Ending)
        Status = STATUS_TRANSACTION_NOT_ACTIVE;
    else if (Kind == NtfsTxfCreated && NtfsTxfIsReservedLocked(VolCB, Txf, Name))
        Status = STATUS_TRANSACTIONAL_CONFLICT;
    else if (FileReference && NtfsTxfIsLockedLocked(VolCB, Txf, FileReference, FALSE))
        Status = STATUS_SHARING_VIOLATION;
    else
        InsertTailList(&Txf->Changes, &Change->Link);
    ExReleaseFastMutex(&VolCB->TxfMutex);
    if (!NT_SUCCESS(Status))
    {
        NtfsTxfFreeChange(Change);
        return Status;
    }
    NtfsTxfReference(Txf);
    Open->Change = Change;
    Open->ChangeOwner = Txf;
    Open->Recorded = TRUE;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsTxfPrepareExisting(_In_ PVolumeContextBlock VolCB,
                       _In_ PNTFS_TXF_TRANSACTION Txf,
                       _In_ PCUNICODE_STRING Name,
                       _In_ PCUNICODE_STRING Stream,
                       _In_ PNTFS_TXF_INFO Info,
                       _In_ PIRP Irp,
                       _In_ ULONG Disposition,
                       _Inout_ PUNICODE_STRING Physical,
                       _Inout_ PNTFS_TXF_OPEN Open)
{
    UNICODE_STRING Shadow;
    ACCESS_MASK Access;
    NTSTATUS Status;
    BOOLEAN Named = !NtfsTxfIsDefaultStream(Stream);
    BOOLEAN Modify, StreamExisted;
    BOOLEAN Locked, Owned, Ending;
    NTFS_TXF_INFO Current;

    if (NtfsTxfIsStaging(Physical))
        return STATUS_SUCCESS;

    Status = NtfsCheckTransactedOpen(VolCB, Irp, Physical, Info->FileReference, &Access, &StreamExisted);
    if (!NT_SUCCESS(Status))
        return Status;
    Modify = NtfsTxfWriteIntent(Access, Disposition) || (Named && ((Access & DELETE) || !StreamExisted));

    if (Info->Directory && Named && Modify)
    {
        /* TODO: change a named stream of a directory inside a transaction */
        return STATUS_OPERATION_NOT_SUPPORTED_IN_TRANSACTION;
    }
    if (!Info->Directory && Modify)
    {
        ExAcquireFastMutex(&VolCB->TxfMutex);
        Locked = NtfsTxfIsLockedLocked(VolCB, Txf, Info->FileReference, FALSE);
        ExReleaseFastMutex(&VolCB->TxfMutex);
        if (Locked)
            return STATUS_SHARING_VIOLATION;

        Status = NtfsTxfStagePath(Txf, &Shadow);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = NtfsTxfRecordOpen(Txf, Open, NtfsTxfLocked, Name, &Shadow, Info->FileReference, Info->FileReference,
                                   FALSE);
        if (NT_SUCCESS(Status))
            Status = NtfsTxfCheckWriters(VolCB, Info->FileReference);
        if (NT_SUCCESS(Status))
            Status = NtfsTxfCopyData(VolCB, Physical, &Shadow, Info->FileReference, FALSE);
        if (NT_SUCCESS(Status))
            Status = NtfsTxfQuery(VolCB, Physical, &Current);
        if (NT_SUCCESS(Status) && Current.FileReference != Info->FileReference)
            Status = STATUS_TRANSACTIONAL_CONFLICT;
        if (NT_SUCCESS(Status))
        {
            ExAcquireFastMutex(&VolCB->TxfMutex);
            Ending = Txf->Ending;
            if (!Ending)
                Open->Change->Kind = NtfsTxfShadow;
            ExReleaseFastMutex(&VolCB->TxfMutex);
            if (Ending)
                Status = STATUS_TRANSACTION_NOT_ACTIVE;
        }
        if (!NT_SUCCESS(Status))
        {
            NtfsTxfFreeString(&Shadow);
            return Status;
        }
        NtfsTxfFreeString(Physical);
        *Physical = Shadow;
        return STATUS_SUCCESS;
    }

    if (Access & DELETE)
    {
        ExAcquireFastMutex(&VolCB->TxfMutex);
        Locked = NtfsTxfIsLockedLocked(VolCB, Txf, Info->FileReference, FALSE);
        Owned = !Locked && NtfsTxfShareLockLocked(Txf, Info->FileReference, Open);
        ExReleaseFastMutex(&VolCB->TxfMutex);
        if (Locked)
            return STATUS_SHARING_VIOLATION;
        if (!Owned)
            Status = NtfsTxfRecordOpen(Txf, Open, NtfsTxfLocked, Name, NULL, Info->FileReference, 0, Info->Directory);
        if (NT_SUCCESS(Status) && !Info->Directory && NtfsTxfStreamHasWriters(VolCB, Info->FileReference))
            Status = STATUS_TRANSACTIONAL_CONFLICT;
        return Status;
    }

    Open->Reader = !Info->Directory;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsTxfPrepareNew(_In_ PVolumeContextBlock VolCB,
                  _In_ PNTFS_TXF_TRANSACTION Txf,
                  _In_ PIRP Irp,
                  _In_ PCUNICODE_STRING Name,
                  _In_ BOOLEAN Directory,
                  _Inout_ PUNICODE_STRING Physical,
                  _Inout_ PNTFS_TXF_OPEN Open)
{
    UNICODE_STRING Parent, Leaf, ParentPhysical, Staged, Target;
    NTFS_TXF_VIEW View;
    NTFS_TXF_INFO Info;
    NTSTATUS Status;
    BOOLEAN Reserved;

    NtfsTxfSplit(Name, &Parent, &Leaf);
    Status = NtfsTxfResolve(Txf, &Parent, Open, &View, &ParentPhysical);
    if (!NT_SUCCESS(Status))
        return Status;
    if (View == NtfsTxfViewHidden || View == NtfsTxfViewHiddenParent)
        return STATUS_OBJECT_PATH_NOT_FOUND;

    NtfsTxfFreeString(Physical);
    if (NtfsTxfIsStaging(&ParentPhysical))
    {
        Status = NtfsTxfChild(Physical, &ParentPhysical, Leaf.Buffer, Leaf.Length);
        NtfsTxfFreeString(&ParentPhysical);
        return Status;
    }

    Status = NtfsTxfQuery(VolCB, &ParentPhysical, &Info);
    if (!NT_SUCCESS(Status) || !Info.Directory)
    {
        NtfsTxfFreeString(&ParentPhysical);
        return STATUS_OBJECT_PATH_NOT_FOUND;
    }
    Status = NtfsTxfChild(&Target, &ParentPhysical, Leaf.Buffer, Leaf.Length);
    NtfsTxfFreeString(&ParentPhysical);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsCheckTransactedCreate(VolCB, Irp, &Target);
    NtfsTxfFreeString(&Target);
    if (!NT_SUCCESS(Status))
        return Status;

    ExAcquireFastMutex(&VolCB->TxfMutex);
    Reserved = NtfsTxfIsReservedLocked(VolCB, Txf, Name);
    ExReleaseFastMutex(&VolCB->TxfMutex);
    if (Reserved)
        return STATUS_TRANSACTIONAL_CONFLICT;

    Status = NtfsTxfStagePath(Txf, &Staged);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsTxfRecordOpen(Txf, Open, NtfsTxfCreated, Name, &Staged, 0, 0, Directory);
    if (!NT_SUCCESS(Status))
    {
        NtfsTxfFreeString(&Staged);
        return Status;
    }
    *Physical = Staged;
    Open->Staged = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS
NtfsTxfPrepareCreate(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                     _In_ PIRP Irp,
                     _Inout_ PNTFS_TXF_OPEN Open)
{
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    PVolumeContextBlock VolCB = (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    PTXN_PARAMETER_BLOCK TxnParameters = IoGetTransactionParameterBlock(FileObject);
    ULONG Disposition = (IrpSp->Parameters.Create.Options >> 24) & 0xFF;
    ULONG Options = IrpSp->Parameters.Create.Options & 0x00FFFFFF;
    BOOLEAN OpenTarget = BooleanFlagOn(IrpSp->Flags, SL_OPEN_TARGET_DIRECTORY);
    UNICODE_STRING Name, Stream, Tail, Physical, Parent, Leaf, Logical;
    PNTFS_TXF_TRANSACTION Txf;
    NTFS_TXF_VIEW View;
    NTFS_TXF_INFO Info;
    NTSTATUS Status;
    BOOLEAN Reserved, Exists;

    Status = NtfsTxfRecoverIfPending(VolCB, VolumeDeviceObject);
    if (!NT_SUCCESS(Status) && TxnParameters)
        return Status;
    NtfsTxfSplitStream(&FileObject->FileName, &Name, &Stream);
    while (Name.Length > sizeof(WCHAR) && Name.Buffer[Name.Length / sizeof(WCHAR) - 1] == L'\\')
        Name.Length -= sizeof(WCHAR);
    Tail.Buffer = Name.Buffer + Name.Length / sizeof(WCHAR);
    Tail.Length = Tail.MaximumLength = FileObject->FileName.Length - Name.Length;

    if (!TxnParameters)
    {
        if (VolCB->TxfActiveCount == 0 || OpenTarget || Disposition == FILE_OPEN ||
            Disposition == FILE_OVERWRITE || NtfsTxfIsStaging(&Name))
        {
            return STATUS_SUCCESS;
        }
        ExAcquireFastMutex(&VolCB->TxfMutex);
        Reserved = NtfsTxfIsReservedLocked(VolCB, NULL, &Name);
        ExReleaseFastMutex(&VolCB->TxfMutex);
        return Reserved ? STATUS_TRANSACTIONAL_CONFLICT : STATUS_SUCCESS;
    }

    if (Name.Length == 0 || NtfsTxfIsStaging(&Name))
        return STATUS_ACCESS_DENIED;
    if (!NtfsTxfVolumeSupported(VolCB))
        return STATUS_TRANSACTIONAL_OPEN_NOT_ALLOWED;

    Status = NtfsTxfEnsureDeviceName(VolCB, VolumeDeviceObject);
    if (NT_SUCCESS(Status))
        Status = NtfsTxfEnsureStaging(VolCB);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsTxfFindTransaction(VolCB, TxnParameters->TransactionObject, &Txf);
    if (!NT_SUCCESS(Status))
        return Status;
    Open->Txf = Txf;

    if (OpenTarget)
    {
        NtfsTxfSplit(&Name, &Parent, &Leaf);
        Status = NtfsTxfCopy(&Open->LogicalName, &Parent);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = NtfsTxfResolve(Txf, &Parent, Open, &View, &Physical);
        if (!NT_SUCCESS(Status))
            return Status;
        if (View == NtfsTxfViewHidden || View == NtfsTxfViewHiddenParent)
        {
            NtfsTxfFreeString(&Physical);
            return STATUS_OBJECT_PATH_NOT_FOUND;
        }
        Status = NtfsTxfChild(&Logical, &Physical, Leaf.Buffer, Leaf.Length);
        NtfsTxfFreeString(&Physical);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = NtfsTxfReplaceName(FileObject, &Logical, &Tail);
        NtfsTxfFreeString(&Logical);
        return Status;
    }

    Status = NtfsTxfJoin(&Open->LogicalName, &Name, NULL, Stream.Buffer, Stream.Length);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = NtfsTxfResolve(Txf, &Name, Open, &View, &Physical);
    if (!NT_SUCCESS(Status))
        return Status;
    if (View == NtfsTxfViewHiddenParent)
    {
        NtfsTxfFreeString(&Physical);
        return STATUS_OBJECT_PATH_NOT_FOUND;
    }

    Exists = FALSE;
    if (View != NtfsTxfViewHidden)
    {
        Status = NtfsTxfQuery(VolCB, &Physical, &Info);
        Exists = NT_SUCCESS(Status);
        if (!Exists && !NtfsTxfNotFound(Status) && Status != STATUS_STOPPED_ON_SYMLINK)
        {
            NtfsTxfFreeString(&Physical);
            return Status;
        }
        Status = STATUS_SUCCESS;
    }

    if (Exists)
    {
        if (Disposition == FILE_CREATE && NtfsTxfIsDefaultStream(&Stream))
            Status = STATUS_OBJECT_NAME_COLLISION;
        else
            Status = NtfsTxfPrepareExisting(VolCB, Txf, &Name, &Stream, &Info, Irp, Disposition, &Physical, Open);
    }
    else if (Disposition == FILE_OPEN || Disposition == FILE_OVERWRITE)
    {
        if (View == NtfsTxfViewHidden)
            Status = STATUS_OBJECT_NAME_NOT_FOUND;
        Open->Absent = TRUE;
    }
    else
    {
        Status = NtfsTxfPrepareNew(VolCB, Txf, Irp, &Name, BooleanFlagOn(Options, FILE_DIRECTORY_FILE), &Physical, Open);
    }

    if (NT_SUCCESS(Status))
        Status = NtfsTxfReplaceName(FileObject, &Physical, &Tail);
    NtfsTxfFreeString(&Physical);
    return Status;
}

NTSTATUS
NtfsTxfCheckOutsideOpen(_In_ PVolumeContextBlock VolCB,
                        _In_ PFileContextBlock FileCB,
                        _In_ PIO_STACK_LOCATION IrpSp)
{
    ULONG Disposition = (IrpSp->Parameters.Create.Options >> 24) & 0xFF;
    ACCESS_MASK Access = IrpSp->Parameters.Create.SecurityContext->DesiredAccess;
    BOOLEAN Locked;

    if (FileCB->Txf || VolCB->TxfActiveCount == 0 ||
        !((Access & NTFS_TXF_MODIFY_ACCESS) || NtfsTxfWriteIntent(0, Disposition)) ||
        NtfsTxfIsStaging(&FileCB->FileName))
    {
        return STATUS_SUCCESS;
    }
    ExAcquireFastMutex(&VolCB->TxfMutex);
    Locked = NtfsTxfIsLockedLocked(VolCB, NULL, FileCB->StreamCB->FileReference, TRUE);
    ExReleaseFastMutex(&VolCB->TxfMutex);
    return Locked ? STATUS_SHARING_VIOLATION : STATUS_SUCCESS;
}

NTSTATUS
NtfsTxfCheckOpen(_In_ PVolumeContextBlock VolCB,
                 _Inout_ PFileContextBlock FileCB,
                 _In_ PIO_STACK_LOCATION IrpSp,
                 _Inout_ PNTFS_TXF_OPEN Open)
{
    PNTFS_TXF_READER Reader;
    PLIST_ENTRY Entry;
    ULONGLONG FileReference;

    if (Open->Absent)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if (!FileCB->StreamCB)
        return STATUS_SUCCESS;
    FileReference = FileCB->StreamCB->FileReference;

    if (!Open->Txf)
        return NtfsTxfCheckOutsideOpen(VolCB, FileCB, IrpSp);

    FileCB->Txf = Open->Txf;
    Open->Txf = NULL;
    FileCB->TxfLogicalName = Open->LogicalName;
    RtlInitEmptyUnicodeString(&Open->LogicalName, NULL, 0);
    if (!Open->Reader)
        return STATUS_SUCCESS;

    if (NtfsTxfStreamHasWriters(VolCB, FileReference))
        return STATUS_TRANSACTIONAL_CONFLICT;

    Reader = ExAllocatePoolZero(PagedPool, sizeof(*Reader), TAG_NTFS_TXF);
    ExAcquireFastMutex(&VolCB->TxfMutex);
    for (Entry = FileCB->Txf->Readers.Flink; Entry != &FileCB->Txf->Readers; Entry = Entry->Flink)
    {
        PNTFS_TXF_READER Existing = CONTAINING_RECORD(Entry, NTFS_TXF_READER, Link);

        if (Existing->FileReference == FileReference)
        {
            Existing->Count++;
            FileCB->TxfReaderReference = FileReference;
            break;
        }
    }
    if (!FileCB->TxfReaderReference && Reader)
    {
        Reader->FileReference = FileReference;
        Reader->Count = 1;
        InsertTailList(&FileCB->Txf->Readers, &Reader->Link);
        FileCB->TxfReaderReference = FileReference;
        Reader = NULL;
    }
    ExReleaseFastMutex(&VolCB->TxfMutex);
    if (Reader)
        ExFreePoolWithTag(Reader, TAG_NTFS_TXF);
    return FileCB->TxfReaderReference ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

VOID
NtfsTxfReleaseOpen(_In_ PVolumeContextBlock VolCB,
                   _Inout_ PNTFS_TXF_OPEN Open,
                   _In_ BOOLEAN Opened)
{
    PNTFS_TXF_CHANGE Change = Open->Change;
    BOOLEAN Remove = FALSE, Abandoned;

    if (Change)
    {
        ASSERT(Open->ChangeOwner);
        Abandoned = !Opened && Open->Recorded && Change->Kind == NtfsTxfLocked;
        if (Abandoned && Change->Physical.Buffer)
            NtfsTxfDeleteTree(VolCB, &Change->Physical, FALSE);
        ExAcquireFastMutex(&VolCB->TxfMutex);
        if (Change->Users)
        {
            if (Opened)
                Change->Users = 0;
            else
                Remove = --Change->Users == 0 && !Open->ChangeOwner->Ending;
        }
        if (Remove)
            RemoveEntryList(&Change->Link);
        ExReleaseFastMutex(&VolCB->TxfMutex);
        if (Remove)
        {
            if (!Abandoned && Change->Physical.Buffer)
                NtfsTxfDeleteTree(VolCB, &Change->Physical, FALSE);
            NtfsTxfFreeChange(Change);
        }
        NtfsTxfDereference(Open->ChangeOwner);
        Open->Change = NULL;
        Open->ChangeOwner = NULL;
        Open->Recorded = FALSE;
    }
    NtfsTxfFreeString(&Open->LogicalName);
    if (Open->Txf)
        NtfsTxfDereference(Open->Txf);
    Open->Txf = NULL;
}

static
VOID
NtfsTxfDropReader(_In_ PVolumeContextBlock VolCB,
                  _Inout_ PFileContextBlock FileCB)
{
    PNTFS_TXF_READER Free = NULL;
    PLIST_ENTRY Entry;

    if (!FileCB->Txf || !FileCB->TxfReaderReference)
        return;
    ExAcquireFastMutex(&VolCB->TxfMutex);
    for (Entry = FileCB->Txf->Readers.Flink; Entry != &FileCB->Txf->Readers; Entry = Entry->Flink)
    {
        PNTFS_TXF_READER Reader = CONTAINING_RECORD(Entry, NTFS_TXF_READER, Link);

        if (Reader->FileReference == FileCB->TxfReaderReference)
        {
            if (--Reader->Count == 0)
            {
                RemoveEntryList(&Reader->Link);
                Free = Reader;
            }
            break;
        }
    }
    FileCB->TxfReaderReference = 0;
    ExReleaseFastMutex(&VolCB->TxfMutex);
    if (Free)
        ExFreePoolWithTag(Free, TAG_NTFS_TXF);
}

VOID
NtfsTxfReleaseFileContext(_In_ PVolumeContextBlock VolCB,
                          _Inout_ PFileContextBlock FileCB)
{
    NtfsTxfDropReader(VolCB, FileCB);
    NtfsTxfFreeString(&FileCB->TxfLogicalName);
    if (FileCB->Txf)
        NtfsTxfDereference(FileCB->Txf);
    FileCB->Txf = NULL;
    FileCB->TxfDeleteChange = NULL;
}

PCUNICODE_STRING
NtfsTxfDisplayName(_In_ PFileContextBlock FileCB)
{
    if (FileCB->Txf && FileCB->TxfLogicalName.Buffer)
        return &FileCB->TxfLogicalName;
    return &FileCB->FileName;
}

static
NTSTATUS
NtfsTxfPhysicalLeaf(_In_ PVolumeContextBlock VolCB,
                    _In_ PCUNICODE_STRING Physical,
                    _Out_writes_(Capacity) PWCHAR Leaf,
                    _In_ ULONG Capacity,
                    _Out_ PULONG LeafLength)
{
    PNtfsMasterFileTable Mft = NtfsVolumeGetMft(VolCB->DiskVolume);
    PNtfsFileRecord File = NULL, Parent = NULL;
    UNICODE_STRING ParentName, Given, LinkName;
    ULONG Remaining = 0;
    NTSTATUS Status;

    *LeafLength = 0;
    RtlInitEmptyUnicodeString(&LinkName, NULL, 0);
    NtfsTxfSplit(Physical, &ParentName, &Given);
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(Mft, Physical->Buffer, Physical->Length / sizeof(WCHAR), TRUE,
                                                         &Remaining, &File);
    if (NT_SUCCESS(Status) && (Remaining != 0 || !File))
        Status = STATUS_OBJECT_NAME_NOT_FOUND;
    if (NT_SUCCESS(Status))
    {
        Status = NtfsMasterFileTableGetFileRecordFromQueryEx(Mft, ParentName.Buffer, ParentName.Length / sizeof(WCHAR),
                                                             TRUE, &Remaining, &Parent);
        if (NT_SUCCESS(Status) && (Remaining != 0 || !Parent))
            Status = STATUS_OBJECT_PATH_NOT_FOUND;
    }
    if (NT_SUCCESS(Status))
        Status = NtfsMasterFileTableGetLinkName(Mft, File, NtfsFileRecordGetReference(Parent), &Given, &LinkName);
    if (NT_SUCCESS(Status) && LinkName.Length / sizeof(WCHAR) > Capacity)
        Status = STATUS_NAME_TOO_LONG;
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Leaf, LinkName.Buffer, LinkName.Length);
        *LeafLength = LinkName.Length / sizeof(WCHAR);
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    if (Parent)
        NtfsFileRecordDestroy(Parent);
    if (File)
        NtfsFileRecordDestroy(File);
    return Status;
}

static
NTSTATUS
NtfsTxfComponentLeaf(_In_ PVolumeContextBlock VolCB,
                     _In_ PNTFS_TXF_TRANSACTION Txf,
                     _In_ PCUNICODE_STRING Prefix,
                     _In_ PCUNICODE_STRING Component,
                     _Out_writes_(Capacity) PWCHAR Leaf,
                     _In_ ULONG Capacity,
                     _Out_ PULONG LeafLength)
{
    PNTFS_TXF_CHANGE Match;
    UNICODE_STRING Physical, Parent, Given;
    NTFS_TXF_VIEW View;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Named = FALSE;

    Physical.Buffer = NULL;
    ExAcquireFastMutex(&VolCB->TxfMutex);
    View = NtfsTxfResolveLocked(Txf, Prefix, &Match);
    if (View == NtfsTxfViewMapped && Match->Kind != NtfsTxfShadow && NtfsTxfEqual(&Match->Name, Prefix))
    {
        NtfsTxfSplit(&Match->Name, &Parent, &Given);
        if (Given.Length / sizeof(WCHAR) > Capacity)
        {
            Status = STATUS_NAME_TOO_LONG;
        }
        else
        {
            RtlCopyMemory(Leaf, Given.Buffer, Given.Length);
            *LeafLength = Given.Length / sizeof(WCHAR);
        }
        Named = TRUE;
    }
    else if (View == NtfsTxfViewMapped && Match->Kind != NtfsTxfShadow)
    {
        Status = NtfsTxfMapped(Match, Prefix, &Physical);
    }
    else if (View != NtfsTxfViewHidden && View != NtfsTxfViewHiddenParent)
    {
        Status = NtfsTxfCopy(&Physical, Prefix);
    }
    ExReleaseFastMutex(&VolCB->TxfMutex);
    if (Named || !NT_SUCCESS(Status))
        return Status;

    if (!Physical.Buffer || !NT_SUCCESS(NtfsTxfPhysicalLeaf(VolCB, &Physical, Leaf, Capacity, LeafLength)))
    {
        if (Component->Length / sizeof(WCHAR) > Capacity)
        {
            Status = STATUS_NAME_TOO_LONG;
        }
        else
        {
            RtlCopyMemory(Leaf, Component->Buffer, Component->Length);
            *LeafLength = Component->Length / sizeof(WCHAR);
        }
    }
    NtfsTxfFreeString(&Physical);
    return Status;
}

NTSTATUS
NtfsTxfNormalizedName(_In_ PVolumeContextBlock VolCB,
                      _In_ PFileContextBlock FileCB,
                      _Out_writes_(Capacity) PWCHAR Path,
                      _In_ ULONG Capacity,
                      _Out_ PULONG PathLength)
{
    UNICODE_STRING Logical, Stream, Prefix, Component;
    ULONG Length = 1, LeafLength;
    USHORT Index = 1, Count, Start;
    NTSTATUS Status;

    *PathLength = 0;
    NtfsTxfSplitStream(NtfsTxfDisplayName(FileCB), &Logical, &Stream);
    Count = Logical.Length / sizeof(WCHAR);
    if (Count == 0 || Logical.Buffer[0] != L'\\' || Capacity < 2)
        return STATUS_OBJECT_PATH_INVALID;
    Path[0] = L'\\';
    while (Index < Count)
    {
        Start = Index;
        while (Index < Count && Logical.Buffer[Index] != L'\\')
            Index++;
        Component.Buffer = Logical.Buffer + Start;
        Component.Length = Component.MaximumLength = (Index - Start) * sizeof(WCHAR);
        Prefix.Buffer = Logical.Buffer;
        Prefix.Length = Prefix.MaximumLength = Index * sizeof(WCHAR);
        if (Component.Length)
        {
            if (Length > 1)
            {
                if (Length >= Capacity)
                    return STATUS_NAME_TOO_LONG;
                Path[Length++] = L'\\';
            }
            Status = NtfsTxfComponentLeaf(VolCB, FileCB->Txf, &Prefix, &Component, Path + Length,
                                          Capacity - Length, &LeafLength);
            if (!NT_SUCCESS(Status))
                return Status;
            Length += LeafLength;
        }
        Index++;
    }
    *PathLength = Length;
    return STATUS_SUCCESS;
}

/* NAMESPACE CHANGES **********************************************************/

static
BOOLEAN
NtfsTxfIsPrivate(_In_ PFileContextBlock FileCB)
{
    UNICODE_STRING Name, Stream;
    BOOLEAN Private;

    NtfsTxfSplitStream(&FileCB->FileName, &Name, &Stream);
    if (!NtfsTxfIsStaging(&Name))
        return FALSE;
    ExAcquireFastMutex(&FileCB->Txf->VolCB->TxfMutex);
    Private = NtfsTxfFindPhysicalLocked(FileCB->Txf, NtfsTxfShadow, &Name) == NULL;
    ExReleaseFastMutex(&FileCB->Txf->VolCB->TxfMutex);
    return Private;
}

static
ULONGLONG
NtfsTxfCommittedReference(_In_ PFileContextBlock FileCB)
{
    PNTFS_TXF_CHANGE Shadow;
    UNICODE_STRING Name, Stream;
    ULONGLONG FileReference;

    NtfsTxfSplitStream(&FileCB->FileName, &Name, &Stream);
    if (!NtfsTxfIsStaging(&Name))
        return FileCB->StreamCB ? FileCB->StreamCB->FileReference : 0;
    ExAcquireFastMutex(&FileCB->Txf->VolCB->TxfMutex);
    Shadow = NtfsTxfFindPhysicalLocked(FileCB->Txf, NtfsTxfShadow, &Name);
    FileReference = Shadow ? Shadow->FileReference : 0;
    ExReleaseFastMutex(&FileCB->Txf->VolCB->TxfMutex);
    return FileReference;
}

static
ULONGLONG
NtfsTxfIdentity(_In_ PFileContextBlock FileCB)
{
    ULONGLONG FileReference = NtfsTxfCommittedReference(FileCB);

    if (!FileReference && FileCB->FileRec)
        FileReference = NtfsFileRecordGetReference(FileCB->FileRec);
    return FileReference;
}

static
BOOLEAN
NtfsTxfHasChildrenLocked(_In_ PNTFS_TXF_TRANSACTION Txf,
                         _In_ PCUNICODE_STRING Directory)
{
    PLIST_ENTRY Entry;


    ASSERT(KeGetCurrentIrql() == APC_LEVEL);
    for (Entry = Txf->Changes.Flink; Entry != &Txf->Changes; Entry = Entry->Flink)
    {
        PNTFS_TXF_CHANGE Change = CONTAINING_RECORD(Entry, NTFS_TXF_CHANGE, Link);
        PNTFS_TXF_CHANGE Match;
        UNICODE_STRING Parent, Leaf;

        if (Change->Kind != NtfsTxfCreated && Change->Kind != NtfsTxfShadow &&
            Change->Kind != NtfsTxfRenamed && Change->Kind != NtfsTxfLinked)
        {
            continue;
        }
        NtfsTxfSplit(&Change->Name, &Parent, &Leaf);
        if (NtfsTxfEqual(&Parent, Directory) &&
            NtfsTxfResolveLocked(Txf, &Change->Name, &Match) == NtfsTxfViewMapped && Match == Change)
        {
            return TRUE;
        }
    }
    return FALSE;
}

static
NTSTATUS
NtfsTxfCheckDirectoryEmpty(_In_ PVolumeContextBlock VolCB,
                           _In_ PFileContextBlock FileCB,
                           _In_ PCUNICODE_STRING Logical)
{
    PNtfsDirectoryEntry Entry;
    PNtfsDirectory Directory;
    PNtfsFileRecord Record = NULL;
    UNICODE_STRING Physical, Stream;
    ULONG Remaining = 0;
    NTSTATUS Status;
    BOOLEAN Children, Restart = TRUE;

    ExAcquireFastMutex(&VolCB->TxfMutex);
    Children = NtfsTxfHasChildrenLocked(FileCB->Txf, Logical);
    ExReleaseFastMutex(&VolCB->TxfMutex);
    if (Children)
        return STATUS_DIRECTORY_NOT_EMPTY;

    Entry = ExAllocatePoolWithTag(PagedPool, sizeof(*Entry), TAG_NTFS_TXF);
    if (!Entry)
        return STATUS_INSUFFICIENT_RESOURCES;
    Directory = NtfsDirectoryCreate(VolCB->DiskVolume);
    if (!Directory)
    {
        ExFreePoolWithTag(Entry, TAG_NTFS_TXF);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    NtfsTxfSplitStream(&FileCB->FileName, &Physical, &Stream);
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(NtfsVolumeGetMft(VolCB->DiskVolume), Physical.Buffer,
                                                         Physical.Length / sizeof(WCHAR), TRUE, &Remaining, &Record);
    if (NT_SUCCESS(Status) && (Remaining != 0 || !Record))
        Status = STATUS_OBJECT_NAME_NOT_FOUND;
    if (NT_SUCCESS(Status))
        Status = NtfsDirectoryLoadDirectory(Directory, Record);
    while (NT_SUCCESS(Status))
    {
        Status = NtfsDirectoryReadNext(Directory, Restart, Entry);
        Restart = FALSE;
        if (NT_SUCCESS(Status) && NtfsTxfKeepDirectoryEntry(VolCB, FileCB, Entry->Name, Entry->NameLength))
            Status = STATUS_DIRECTORY_NOT_EMPTY;
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();

    NtfsDirectoryDestroy(Directory);
    if (Record)
        NtfsFileRecordDestroy(Record);
    ExFreePoolWithTag(Entry, TAG_NTFS_TXF);
    return Status == STATUS_NO_MORE_FILES ? STATUS_SUCCESS : Status;
}

static
NTSTATUS
NtfsTxfRecordDelete(_In_ PVolumeContextBlock VolCB,
                    _Inout_ PFileContextBlock FileCB)
{
    PNTFS_TXF_CHANGE Change;
    UNICODE_STRING Name, Stream;
    NTSTATUS Status;
    BOOLEAN Directory = FileCB->FileRec && (NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY);

    if (FileCB->TxfDeleteChange)
        return STATUS_SUCCESS;
    NtfsTxfSplitStream(&FileCB->TxfLogicalName, &Name, &Stream);
    if (Directory)
    {
        Status = NtfsTxfCheckDirectoryEmpty(VolCB, FileCB, &Name);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    Status = NtfsTxfRecord(FileCB->Txf, NtfsTxfDeleted, &Name, NULL, NULL, NtfsTxfCommittedReference(FileCB),
                           NtfsTxfIdentity(FileCB), Directory, &Change);
    if (NT_SUCCESS(Status))
        FileCB->TxfDeleteChange = Change;
    return Status;
}

NTSTATUS
NtfsTxfSetDisposition(_In_ PVolumeContextBlock VolCB,
                      _Inout_ PFileContextBlock FileCB,
                      _In_ ULONG Flags,
                      _Out_ PBOOLEAN Handled)
{
    NtfsFileBasicInformation Basic;
    PNTFS_TXF_CHANGE Change;
    UNICODE_STRING Name, Stream;
    ULONGLONG Committed;
    NTSTATUS Status;
    BOOLEAN Ending;

    *Handled = FALSE;
    if (!FileCB->Txf || NtfsTxfIsPrivate(FileCB))
        return STATUS_SUCCESS;
    NtfsTxfSplitStream(&FileCB->FileName, &Name, &Stream);
    if (NtfsTxfNamedStreamHandle(FileCB) && NtfsTxfIsStaging(&Name))
        return STATUS_SUCCESS;
    *Handled = TRUE;
    if (FileCB->Txf->Ending)
        return STATUS_TRANSACTION_NOT_ACTIVE;
    if (!(FileCB->DesiredAccess & DELETE))
        return STATUS_ACCESS_DENIED;
    if (NtfsTxfNamedStreamHandle(FileCB))
        return STATUS_OPERATION_NOT_SUPPORTED_IN_TRANSACTION;

    if (Flags & FILE_DISPOSITION_ON_CLOSE)
    {
        if (Flags & FILE_DISPOSITION_DELETE)
            FileCB->CreateOptions |= FILE_DELETE_ON_CLOSE;
        else
            FileCB->CreateOptions &= ~FILE_DELETE_ON_CLOSE;
        return STATUS_SUCCESS;
    }

    if (!(Flags & FILE_DISPOSITION_DELETE))
    {
        Change = FileCB->TxfDeleteChange;
        if (!Change)
            return STATUS_SUCCESS;
        ExAcquireFastMutex(&VolCB->TxfMutex);
        Ending = FileCB->Txf->Ending;
        if (!Ending)
            RemoveEntryList(&Change->Link);
        ExReleaseFastMutex(&VolCB->TxfMutex);
        if (Ending)
            return STATUS_TRANSACTION_NOT_ACTIVE;
        FileCB->TxfDeleteChange = NULL;
        NtfsTxfFreeChange(Change);
        return STATUS_SUCCESS;
    }

    Status = NtfsFileRecordGetBasicInformation(FileCB->FileRec, &Basic);
    if (!NT_SUCCESS(Status))
        return Status;
    if ((Basic.FileAttributes & FILE_ATTRIBUTE_READONLY) && !(Flags & FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE))
        return STATUS_CANNOT_DELETE;
    Committed = NtfsTxfCommittedReference(FileCB);
    if (Committed && NtfsTxfSectionKeepsFile(VolCB, Committed))
        return STATUS_CANNOT_DELETE;
    return NtfsTxfRecordDelete(VolCB, FileCB);
}

VOID
NtfsTxfCleanup(_In_ PVolumeContextBlock VolCB,
               _Inout_ PFileContextBlock FileCB)
{
    if (!FileCB->Txf)
        return;
    NtfsTxfDropReader(VolCB, FileCB);
    if ((FileCB->CreateOptions & FILE_DELETE_ON_CLOSE) && !FileCB->Txf->Ending &&
        !NtfsTxfNamedStreamHandle(FileCB) && !NtfsTxfIsPrivate(FileCB))
    {
        NtfsTxfRecordDelete(VolCB, FileCB);
        FileCB->CreateOptions &= ~FILE_DELETE_ON_CLOSE;
    }
}

NTSTATUS
NtfsTxfResolveParent(_In_ PFileContextBlock FileCB,
                     _Out_ PUNICODE_STRING Physical)
{
    UNICODE_STRING Name, Stream, Parent, Leaf;
    NTFS_TXF_OPEN Dependency;
    NTFS_TXF_VIEW View;
    NTSTATUS Status;

    NtfsTxfSplitStream(&FileCB->TxfLogicalName, &Name, &Stream);
    NtfsTxfSplit(&Name, &Parent, &Leaf);
    RtlZeroMemory(&Dependency, sizeof(Dependency));
    Status = NtfsTxfResolve(FileCB->Txf, &Parent, &Dependency, &View, Physical);
    NtfsTxfReleaseOpen(FileCB->Txf->VolCB, &Dependency, FALSE);
    if (NT_SUCCESS(Status) && !Physical->Buffer)
        Status = STATUS_OBJECT_PATH_NOT_FOUND;
    return Status;
}

NTSTATUS
NtfsTxfRename(_In_ PVolumeContextBlock VolCB,
              _Inout_ PFileContextBlock FileCB,
              _In_opt_ PFileContextBlock TargetFileCB,
              _In_ PUNICODE_STRING ParentName,
              _In_ PCUNICODE_STRING LeafName,
              _In_ ULONG RenameFlags,
              _In_ KPROCESSOR_MODE AccessMode,
              _In_ BOOLEAN Link)
{
    UNICODE_STRING OldName, Stream, Parent, Leaf, NewName, Source, TargetPhysical, NewLogical;
    PNTFS_TXF_TRANSACTION Txf = FileCB->Txf;
    PNTFS_TXF_CHANGE Shadow, Replaced = NULL, Change = NULL;
    NTFS_TXF_VIEW View;
    NTFS_TXF_INFO Target;
    NTFS_TXF_OPEN Dependency;
    ULONGLONG TargetIdentity;
    NTSTATUS Status;
    BOOLEAN Directory = FileCB->FileRec && (NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY);
    BOOLEAN Exists, Reserved, Locked, Staged;

    if (Txf->Ending)
        return STATUS_TRANSACTION_NOT_ACTIVE;
    NtfsTxfSplitStream(&FileCB->TxfLogicalName, &OldName, &Stream);
    if (!NtfsTxfIsDefaultStream(&Stream))
        return STATUS_OPERATION_NOT_SUPPORTED_IN_TRANSACTION;
    if (TargetFileCB)
        Parent = *NtfsTxfDisplayName(TargetFileCB);
    else
        NtfsTxfSplit(&OldName, &Parent, &Leaf);
    Status = NtfsTxfChild(&NewName, &Parent, LeafName->Buffer, LeafName->Length);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!Link && RtlEqualUnicodeString(&NewName, &OldName, FALSE))
    {
        NtfsTxfFreeString(&NewName);
        return STATUS_SUCCESS;
    }

    ExAcquireFastMutex(&VolCB->TxfMutex);
    Reserved = NtfsTxfIsReservedLocked(VolCB, Txf, &NewName);
    ExReleaseFastMutex(&VolCB->TxfMutex);
    if (Reserved)
    {
        NtfsTxfFreeString(&NewName);
        return STATUS_TRANSACTIONAL_CONFLICT;
    }

    RtlZeroMemory(&Dependency, sizeof(Dependency));
    Status = NtfsTxfResolve(Txf, &NewName, &Dependency, &View, &TargetPhysical);
    Exists = FALSE;
    if (NT_SUCCESS(Status) && (View == NtfsTxfViewMapped || View == NtfsTxfViewCommitted))
    {
        Status = NtfsTxfQuery(VolCB, &TargetPhysical, &Target);
        Exists = NT_SUCCESS(Status);
        if (NtfsTxfNotFound(Status))
            Status = STATUS_SUCCESS;
    }
    if (NT_SUCCESS(Status) && View == NtfsTxfViewHiddenParent)
        Status = STATUS_OBJECT_PATH_NOT_FOUND;
    if (NT_SUCCESS(Status) && Exists && !(!Link && NtfsTxfEqual(&NewName, &OldName)))
    {
        if (!(RenameFlags & FILE_RENAME_REPLACE_IF_EXISTS))
            Status = STATUS_OBJECT_NAME_COLLISION;
        else if (Target.Directory)
            Status = STATUS_ACCESS_DENIED;
        else
            Status = NtfsCheckReplacedName(VolCB, FileCB, ParentName, &TargetPhysical, RenameFlags, Link, AccessMode);
        if (NT_SUCCESS(Status))
        {
            ExAcquireFastMutex(&VolCB->TxfMutex);
            Staged = NtfsTxfIsStaging(&TargetPhysical);
            Locked = !Staged && NtfsTxfIsLockedLocked(VolCB, Txf, Target.FileReference, TRUE);
            Shadow = Staged ? NtfsTxfFindPhysicalLocked(Txf, NtfsTxfShadow, &TargetPhysical) : NULL;
            TargetIdentity = Shadow ? Shadow->FileReference : Target.FileReference;
            ExReleaseFastMutex(&VolCB->TxfMutex);
            if (Locked)
                Status = STATUS_SHARING_VIOLATION;
            else if (TargetIdentity && NtfsTxfSectionKeepsFile(VolCB, TargetIdentity))
                Status = STATUS_ACCESS_DENIED;
            else
                Status = NtfsTxfNewChange(NtfsTxfDeleted, &NewName, NULL, NULL, Staged ? 0 : Target.FileReference,
                                          TargetIdentity, FALSE, &Replaced);
        }
    }
    NtfsTxfFreeString(&TargetPhysical);

    Source = FileCB->FileName;
    RtlInitEmptyUnicodeString(&NewLogical, NULL, 0);
    if (NT_SUCCESS(Status))
    {
        UNICODE_STRING SourceName, SourceStream;

        NtfsTxfSplitStream(&Source, &SourceName, &SourceStream);
        Status = NtfsTxfNewChange(Link ? NtfsTxfLinked : NtfsTxfRenamed, &NewName, &OldName, &SourceName,
                                  NtfsTxfCommittedReference(FileCB), NtfsTxfIdentity(FileCB), Directory, &Change);
    }
    if (NT_SUCCESS(Status) && !Link)
        Status = NtfsTxfCopy(&NewLogical, &NewName);
    if (NT_SUCCESS(Status))
    {
        ExAcquireFastMutex(&VolCB->TxfMutex);
        if (Txf->Ending)
            Status = STATUS_TRANSACTION_NOT_ACTIVE;
        else if (NtfsTxfIsReservedLocked(VolCB, Txf, &NewName))
            Status = STATUS_TRANSACTIONAL_CONFLICT;
        else if (Replaced && Replaced->FileReference &&
                 NtfsTxfIsLockedLocked(VolCB, Txf, Replaced->FileReference, TRUE))
            Status = STATUS_SHARING_VIOLATION;
        if (NT_SUCCESS(Status))
        {
            if (Replaced)
                InsertTailList(&Txf->Changes, &Replaced->Link);
            InsertTailList(&Txf->Changes, &Change->Link);
            Replaced = Change = NULL;
        }
        ExReleaseFastMutex(&VolCB->TxfMutex);
    }
    if (NT_SUCCESS(Status) && !Link)
    {
        NtfsTxfFreeString(&FileCB->TxfLogicalName);
        FileCB->TxfLogicalName = NewLogical;
        RtlInitEmptyUnicodeString(&NewLogical, NULL, 0);
    }
    if (Replaced)
        NtfsTxfFreeChange(Replaced);
    if (Change)
        NtfsTxfFreeChange(Change);
    NtfsTxfReleaseOpen(VolCB, &Dependency, NT_SUCCESS(Status));
    NtfsTxfFreeString(&NewLogical);
    NtfsTxfFreeString(&NewName);
    return Status;
}

NTSTATUS
NtfsTxfCheckNewName(_In_ PVolumeContextBlock VolCB,
                    _In_ PCUNICODE_STRING NewName)
{
    BOOLEAN Reserved;

    if (VolCB->TxfActiveCount == 0)
        return STATUS_SUCCESS;
    ExAcquireFastMutex(&VolCB->TxfMutex);
    Reserved = NtfsTxfIsReservedLocked(VolCB, NULL, NewName);
    ExReleaseFastMutex(&VolCB->TxfMutex);
    return Reserved ? STATUS_TRANSACTIONAL_CONFLICT : STATUS_SUCCESS;
}

/* DIRECTORY ENUMERATION ******************************************************/

BOOLEAN
NtfsTxfKeepDirectoryEntry(_In_ PVolumeContextBlock VolCB,
                          _In_ PFileContextBlock FileCB,
                          _In_reads_(NameLength) PCWSTR Name,
                          _In_ USHORT NameLength)
{
    UNICODE_STRING Logical, Physical, Mapped;
    PNTFS_TXF_CHANGE Match;
    NTFS_TXF_VIEW View;
    BOOLEAN Keep = TRUE;

    if (!FileCB->Txf)
        return TRUE;
    if (!NT_SUCCESS(NtfsTxfChild(&Logical, NtfsTxfDisplayName(FileCB), Name, NameLength * sizeof(WCHAR))))
        return TRUE;
    if (!NT_SUCCESS(NtfsTxfChild(&Physical, &FileCB->FileName, Name, NameLength * sizeof(WCHAR))))
    {
        NtfsTxfFreeString(&Logical);
        return TRUE;
    }

    ExAcquireFastMutex(&VolCB->TxfMutex);
    View = NtfsTxfResolveLocked(FileCB->Txf, &Logical, &Match);
    if (View == NtfsTxfViewHidden || View == NtfsTxfViewHiddenParent)
    {
        Keep = FALSE;
    }
    else if (View == NtfsTxfViewMapped)
    {
        if (NT_SUCCESS(NtfsTxfMapped(Match, &Logical, &Mapped)))
        {
            Keep = NtfsTxfEqual(&Mapped, &Physical);
            NtfsTxfFreeString(&Mapped);
        }
    }
    ExReleaseFastMutex(&VolCB->TxfMutex);

    NtfsTxfFreeString(&Physical);
    NtfsTxfFreeString(&Logical);
    return Keep;
}

static
BOOLEAN
NtfsTxfNameMatches(_In_opt_ PUNICODE_STRING Filter,
                   _In_ PCUNICODE_STRING Name)
{
    UNICODE_STRING Upcased;
    BOOLEAN Match;

    if (!Filter || Filter->Length == 0)
        return TRUE;
    if (!NT_SUCCESS(RtlUpcaseUnicodeString(&Upcased, Filter, TRUE)))
        return FALSE;
    Match = FsRtlIsNameInExpression(&Upcased, (PUNICODE_STRING)Name, TRUE, NULL);
    RtlFreeUnicodeString(&Upcased);
    return Match;
}

static
NTSTATUS
NtfsTxfFillEntry(_In_ PVolumeContextBlock VolCB,
                 _In_ PCUNICODE_STRING Physical,
                 _Out_ PFILE_ID_BOTH_DIR_INFORMATION Info)
{
    PNtfsMasterFileTable Mft = NtfsVolumeGetMft(VolCB->DiskVolume);
    NtfsFileBasicInformation Basic;
    PNtfsFileRecord Record = NULL;
    PAttribute Data;
    ULONG Remaining = 0;
    NTSTATUS Status;

    RtlZeroMemory(Info, sizeof(*Info));
    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(Mft, Physical->Buffer, Physical->Length / sizeof(WCHAR),
                                                         TRUE, &Remaining, &Record);
    if (NT_SUCCESS(Status) && (Remaining != 0 || !Record))
        Status = STATUS_OBJECT_NAME_NOT_FOUND;
    if (NT_SUCCESS(Status))
        Status = NtfsFileRecordGetBasicInformation(Record, &Basic);
    if (NT_SUCCESS(Status))
    {
        Info->CreationTime.QuadPart = Basic.CreationTime;
        Info->LastAccessTime.QuadPart = Basic.LastAccessTime;
        Info->LastWriteTime.QuadPart = Basic.LastWriteTime;
        Info->ChangeTime.QuadPart = Basic.ChangeTime;
        Info->FileAttributes = Basic.FileAttributes;
        if (NtfsFileRecordGetHeader(Record)->Flags & FR_IS_DIRECTORY)
        {
            Info->FileAttributes |= FILE_ATTRIBUTE_DIRECTORY;
        }
        else
        {
            Data = NtfsFileRecordGetAttribute(Record, TypeData, NULL);
            if (Data && Data->IsNonResident)
            {
                Info->EndOfFile.QuadPart = Data->NonResident.DataSize;
                Info->AllocationSize.QuadPart = NtfsAttributeGetPhysicalAllocationSize(Data);
            }
            else if (Data)
            {
                Info->EndOfFile.QuadPart = Data->Resident.DataLength;
                Info->AllocationSize.QuadPart = Data->Resident.DataLength;
            }
        }
        if (!Info->FileAttributes)
            Info->FileAttributes = FILE_ATTRIBUTE_NORMAL;
        Info->FileId.QuadPart = NtfsFileRecordGetReference(Record);
    }
    if (Record)
        NtfsFileRecordDestroy(Record);
    return Status;
}

NTSTATUS
NtfsTxfNextDirectoryEntry(_In_ PVolumeContextBlock VolCB,
                          _Inout_ PFileContextBlock FileCB,
                          _In_opt_ PUNICODE_STRING FileNameFilter,
                          _In_ FILE_INFORMATION_CLASS InformationClass,
                          _Out_writes_bytes_(*Length) PVOID Buffer,
                          _Inout_ PULONG Length,
                          _Out_ PULONG EntrySize)
{
    PCUNICODE_STRING Directory = NtfsTxfDisplayName(FileCB);
    FILE_ID_BOTH_DIR_INFORMATION Info;
    UNICODE_STRING Leaf, Physical;
    PLIST_ENTRY Entry;
    ULONG Index;
    NTSTATUS Status;

    if (!FileCB->Txf)
        return STATUS_NO_MORE_FILES;

    for (;;)
    {
        Leaf.Buffer = NULL;
        Physical.Buffer = NULL;
        Index = 0;
        Status = STATUS_NO_MORE_FILES;
        ExAcquireFastMutex(&VolCB->TxfMutex);
        for (Entry = FileCB->Txf->Changes.Flink; Entry != &FileCB->Txf->Changes; Entry = Entry->Flink)
        {
            PNTFS_TXF_CHANGE Change = CONTAINING_RECORD(Entry, NTFS_TXF_CHANGE, Link);
            PNTFS_TXF_CHANGE Match;
            UNICODE_STRING Parent, ChangeLeaf;

            if (Change->Kind == NtfsTxfDeleted || Change->Kind == NtfsTxfLocked)
                continue;
            NtfsTxfSplit(&Change->Name, &Parent, &ChangeLeaf);
            if (!NtfsTxfEqual(&Parent, Directory) ||
                NtfsTxfResolveLocked(FileCB->Txf, &Change->Name, &Match) != NtfsTxfViewMapped ||
                Match != Change)
            {
                continue;
            }
            if (Index++ < FileCB->TxfInjectIndex)
                continue;
            Status = NtfsTxfCopy(&Leaf, &ChangeLeaf);
            if (NT_SUCCESS(Status))
                Status = NtfsTxfCopy(&Physical, &Change->Physical);
            break;
        }
        ExReleaseFastMutex(&VolCB->TxfMutex);
        if (Status == STATUS_NO_MORE_FILES || !NT_SUCCESS(Status))
        {
            NtfsTxfFreeString(&Leaf);
            NtfsTxfFreeString(&Physical);
            return Status;
        }

        FileCB->TxfInjectIndex++;
        if (NtfsTxfNameMatches(FileNameFilter, &Leaf) &&
            NT_SUCCESS(NtfsTxfFillEntry(VolCB, &Physical, &Info)))
        {
            Status = NtfsDirectoryStoreInfo(InformationClass, &Info, Leaf.Buffer, Leaf.Length, Buffer, Length, EntrySize);
            if (!NT_SUCCESS(Status))
                FileCB->TxfInjectIndex--;
            NtfsTxfFreeString(&Leaf);
            NtfsTxfFreeString(&Physical);
            return Status;
        }
        NtfsTxfFreeString(&Leaf);
        NtfsTxfFreeString(&Physical);
    }
}
