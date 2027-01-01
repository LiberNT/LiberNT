/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Preserve a transaction log and its staging files until recovery succeeds
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/txf.c"
#include <hostrt.h>

#define DEVICE L"\\Device\\Disk"
#define STAGING NTFS_TXF_STAGING_ROOT
#define LOG STAGING L"\\1.log"
#define FAILURE STATUS_IO_DEVICE_ERROR

/* One name of a file, or a directory */
typedef struct
{
    BOOLEAN Used, Directory;
    WCHAR Path[48];
    ULONGLONG Id;
    ULONG Size;
    UCHAR Data[2048];
} NODE;

typedef struct
{
    NODE *Node;
    ULONG Cursor;
    BOOLEAN Delete;
} OPEN;

static NODE Nodes[16];
static OPEN Opens[8];
static VolumeContextBlock Volume;
static int Disk;
static VPB Vpb = { .RealDevice = (PVOID)&Disk };
static DEVICE_OBJECT Device = { .Vpb = &Vpb };
static SE_EXPORTS Exports;
PSE_EXPORTS SeExports = &Exports;
static ULONG Calls, FailCall;
static BOOLEAN Locked, Unwritten, StartTransaction, PoolFailed;
/* The changes the log has, and what is wrong with the names of one of them */
static ULONG LoggedKinds = 0x3F;
static PCWSTR WrongName, WrongSource;

static BOOLEAN Fails(VOID)
{
    HOST_CHECK(Locked && Volume.TxfRecoveryThread == PsGetCurrentThread());
    return ++Calls == FailCall;
}

static NODE *Find(PCUNICODE_STRING Path)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Nodes); Index++)
    {
        UNICODE_STRING Name;

        RtlInitUnicodeString(&Name, Nodes[Index].Path);
        if (Nodes[Index].Used && RtlEqualUnicodeString(Path, &Name, TRUE))
            return &Nodes[Index];
    }
    return NULL;
}

static NODE *Lookup(PCWSTR Path)
{
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, Path);
    return Find(&Name);
}

static NODE *Add(PCUNICODE_STRING Path, ULONGLONG Id, BOOLEAN Directory)
{
    NODE *Node = Nodes;

    while (Node->Used)
        HOST_CHECK(++Node < Nodes + ARRAYSIZE(Nodes));
    RtlZeroMemory(Node, sizeof(*Node));
    HOST_CHECK(Path->Length < sizeof(Node->Path));
    RtlCopyMemory(Node->Path, Path->Buffer, Path->Length);
    Node->Used = TRUE;
    Node->Directory = Directory;
    Node->Id = Id;
    return Node;
}

static NODE *AddFile(PCWSTR Path, ULONGLONG Id, UCHAR Data)
{
    UNICODE_STRING Name;
    NODE *Node;

    RtlInitUnicodeString(&Name, Path);
    Node = Add(&Name, Id, Data == 0);
    Node->Size = Data != 0;
    Node->Data[0] = Data;
    return Node;
}

static NTSTATUS OpenNode(NODE *Node, ULONG Options, PHANDLE Handle)
{
    OPEN *Open = Opens;

    if (!Node)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if ((Options & FILE_DIRECTORY_FILE) && !Node->Directory)
        return STATUS_NOT_A_DIRECTORY;
    if ((Options & FILE_NON_DIRECTORY_FILE) && Node->Directory)
        return STATUS_FILE_IS_A_DIRECTORY;
    while (Open->Node)
        HOST_CHECK(++Open < Opens + ARRAYSIZE(Opens));
    RtlZeroMemory(Open, sizeof(*Open));
    Open->Node = Node;
    *Handle = Open;
    return STATUS_SUCCESS;
}

VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock)
{
    if (Lock == &Volume.MetadataGate)
        return;
    HOST_CHECK(Lock == &Volume.TxfStagingLock && !Locked);
    Locked = TRUE;
    if (StartTransaction)
        Volume.TxfActiveCount = 1;
}

VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock)
{
    if (Lock == &Volume.MetadataGate)
        return;
    HOST_CHECK(Lock == &Volume.TxfStagingLock && Locked);
    Locked = FALSE;
}

/* The driver writes and checks the log with the same routine, so any sum over all bytes does */
ULONG NTAPI RtlComputeCrc32(ULONG Sum, const UCHAR *Data, ULONG Length)
{
    while (Length--)
        Sum = Sum * 31 + *Data++;
    return Sum;
}

BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume Vol) { return FALSE; }
PNtfsMasterFileTable NtfsVolumeGetMft(PNtfsVolume Vol) { return NULL; }
VOID NtfsFileRecordDestroy(PNtfsFileRecord Record) { }

NTSTATUS NtfsMasterFileTableGetFileRecordFromQueryEx(PNtfsMasterFileTable Mft, PWCHAR Path, ULONG Length,
                                                     BOOLEAN Reparse, PULONG Remaining, PNtfsFileRecord *Record)
{
    UNICODE_STRING Name = { Length * sizeof(WCHAR), Length * sizeof(WCHAR), Path };

    *Record = (PVOID)Find(&Name);
    return *Record ? STATUS_SUCCESS : STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NtfsFlushVolume(PVolumeContextBlock VolCB, BOOLEAN Purge)
{
    HOST_CHECK(!Purge);
    if (Fails())
        return FAILURE;
    Unwritten = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObQueryNameString(PVOID Object, POBJECT_NAME_INFORMATION Name, ULONG Length, PULONG ReturnLength)
{
    HOST_CHECK(Object == &Disk);
    if (Fails())
        return FAILURE;
    RtlInitUnicodeString(&Name->Name, DEVICE);
    return STATUS_SUCCESS;
}

ULONG NTAPI RtlLengthSid(PSID Sid) { return 12; }
NTSTATUS NTAPI RtlCreateSecurityDescriptor(PSECURITY_DESCRIPTOR Descriptor, ULONG Revision) { return STATUS_SUCCESS; }
NTSTATUS NTAPI RtlCreateAcl(PACL Acl, ULONG Length, ULONG Revision) { return STATUS_SUCCESS; }
NTSTATUS NTAPI RtlAddAccessAllowedAceEx(PACL Acl, ULONG Revision, ULONG Flags, ACCESS_MASK Access, PSID Sid) { return STATUS_SUCCESS; }
NTSTATUS NTAPI RtlSetDaclSecurityDescriptor(PSECURITY_DESCRIPTOR Descriptor, BOOLEAN Present, PACL Dacl, BOOLEAN Defaulted) { return STATUS_SUCCESS; }
NTSTATUS NTAPI RtlSetOwnerSecurityDescriptor(PSECURITY_DESCRIPTOR Descriptor, PSID Owner, BOOLEAN Defaulted) { return STATUS_SUCCESS; }
NTSTATUS NTAPI RtlSetControlSecurityDescriptor(PSECURITY_DESCRIPTOR Descriptor, SECURITY_DESCRIPTOR_CONTROL Mask, SECURITY_DESCRIPTOR_CONTROL Bits) { return STATUS_SUCCESS; }
NTSTATUS NtfsSetInternalFileSecurity(PVolumeContextBlock VolCB, HANDLE Handle, SECURITY_INFORMATION Information, PSECURITY_DESCRIPTOR Descriptor) { return Fails() ? FAILURE : STATUS_SUCCESS; }

NTSTATUS NTAPI IoCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Object, PIO_STATUS_BLOCK Io,
                            PLARGE_INTEGER Allocation, ULONG Attributes, ULONG Share, ULONG Disposition, ULONG Options,
                            PVOID Ea, ULONG EaLength, CREATE_FILE_TYPE Type, PVOID Extra, ULONG IoOptions)
{
    static const UNICODE_STRING Prefix = RTL_CONSTANT_STRING(DEVICE);
    UNICODE_STRING Path = *Object->ObjectName;

    HOST_CHECK(RtlPrefixUnicodeString(&Prefix, &Path, TRUE) && Disposition == FILE_OPEN);
    if (Fails())
        return FAILURE;
    /* The open comes back to the driver on this thread */
    HOST_CHECK(NtfsTxfRecoverIfPending(&Volume, &Device) == STATUS_SUCCESS);
    Path.Buffer += Prefix.Length / sizeof(WCHAR);
    Path.Length -= Prefix.Length;
    return OpenNode(Find(&Path), Options, Handle);
}

NTSTATUS NTAPI ZwCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Object, PIO_STATUS_BLOCK Io,
                            PLARGE_INTEGER Allocation, ULONG Attributes, ULONG Share, ULONG Disposition, ULONG Options,
                            PVOID Ea, ULONG EaLength)
{
    ULONG Index;

    HOST_CHECK((Options & FILE_OPEN_BY_FILE_ID) && Object->ObjectName->Length == sizeof(ULONGLONG));
    if (Fails())
        return FAILURE;
    for (Index = 0; Index < ARRAYSIZE(Nodes); Index++)
    {
        if (Nodes[Index].Used && Nodes[Index].Id == *(PULONGLONG)Object->ObjectName->Buffer)
            return OpenNode(&Nodes[Index], Options, Handle);
    }
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    OPEN *Open = Handle;

    HOST_CHECK(Open->Node && Open->Node->Used);
    if (Open->Delete)
        Open->Node->Used = FALSE;
    Open->Node = NULL;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Io, PVOID Data, ULONG Length,
                                      FILE_INFORMATION_CLASS Class)
{
    NODE *Node = ((OPEN *)Handle)->Node;

    if (Fails())
        return FAILURE;
    RtlZeroMemory(Data, min(Length, sizeof(FILE_BASIC_INFORMATION)));
    Io->Information = Length;
    switch (Class)
    {
        case FileStandardInformation:
            ((PFILE_STANDARD_INFORMATION)Data)->EndOfFile.QuadPart = Node->Size;
            ((PFILE_STANDARD_INFORMATION)Data)->Directory = Node->Directory;
            break;
        case FileInternalInformation:
            ((PFILE_INTERNAL_INFORMATION)Data)->IndexNumber.QuadPart = Node->Id;
            break;
        case FileBasicInformation:
            break;
        case FileStreamInformation:
            Io->Information = 0;
            break;
        case FileNameInformation:
            ((PFILE_NAME_INFORMATION)Data)->FileNameLength = wcslen(Node->Path) * sizeof(WCHAR);
            RtlCopyMemory(((PFILE_NAME_INFORMATION)Data)->FileName, Node->Path, wcslen(Node->Path) * sizeof(WCHAR));
            break;
        default:
            HostFail("queried class %u", Class);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS SetName(NODE *Node, PFILE_RENAME_INFORMATION Rename, BOOLEAN Link)
{
    PCWSTR Parent = ((OPEN *)Rename->RootDirectory)->Node->Path;
    WCHAR Buffer[ARRAYSIZE(Node->Path)] = { 0 };
    UNICODE_STRING Path = { 0, sizeof(Buffer), Buffer };
    UNICODE_STRING Leaf = { (USHORT)Rename->FileNameLength, (USHORT)Rename->FileNameLength, Rename->FileName };

    HOST_CHECK(!Rename->ReplaceIfExists);
    RtlAppendUnicodeToString(&Path, Parent);
    if (Parent[1])
        RtlAppendUnicodeToString(&Path, L"\\");
    RtlAppendUnicodeStringToString(&Path, &Leaf);
    if (Find(&Path))
        return STATUS_OBJECT_NAME_COLLISION;
    if (Link)
        Add(&Path, Node->Id, FALSE);
    else
        RtlCopyMemory(Node->Path, Buffer, sizeof(Buffer));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Io, PVOID Data, ULONG Length,
                                    FILE_INFORMATION_CLASS Class)
{
    OPEN *Open = Handle;

    if (Fails())
        return FAILURE;
    if (Class == FileDispositionInformation && Open->Node == Lookup(LOG))
        HOST_CHECK_MSG(!Unwritten, "the log goes before the disk has what it describes");
    Unwritten = TRUE;
    switch (Class)
    {
        case FileDispositionInformation:
            Open->Delete = ((PFILE_DISPOSITION_INFORMATION)Data)->DeleteFile;
            return STATUS_SUCCESS;
        case FileRenameInformation:
        case FileLinkInformation:
            return SetName(Open->Node, Data, Class == FileLinkInformation);
        case FileEndOfFileInformation:
            Open->Node->Size = ((PFILE_END_OF_FILE_INFORMATION)Data)->EndOfFile.LowPart;
            return STATUS_SUCCESS;
        case FileBasicInformation:
            return STATUS_SUCCESS;
        default:
            HostFail("set class %u", Class);
    }
}

NTSTATUS NTAPI ZwReadFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Callback, PVOID Context, PIO_STATUS_BLOCK Io,
                          PVOID Data, ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    NODE *Node = ((OPEN *)Handle)->Node;

    if (Fails())
        return FAILURE;
    if (Offset->QuadPart >= Node->Size)
        return STATUS_END_OF_FILE;
    Io->Information = min(Length, Node->Size - Offset->LowPart);
    RtlCopyMemory(Data, Node->Data + Offset->LowPart, Io->Information);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwWriteFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Callback, PVOID Context, PIO_STATUS_BLOCK Io,
                           PVOID Data, ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    NODE *Node = ((OPEN *)Handle)->Node;

    if (Fails())
        return FAILURE;
    HOST_CHECK(Offset->QuadPart + Length <= sizeof(Node->Data));
    RtlCopyMemory(Node->Data + Offset->LowPart, Data, Length);
    Node->Size = max(Node->Size, Offset->LowPart + Length);
    Io->Information = Length;
    Unwritten = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwFlushBuffersFile(HANDLE Handle, PIO_STATUS_BLOCK Io) { return Fails() ? FAILURE : STATUS_SUCCESS; }

NTSTATUS NTAPI ZwQueryDirectoryFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Callback, PVOID Context,
                                    PIO_STATUS_BLOCK Io, PVOID Data, ULONG Size, FILE_INFORMATION_CLASS Class,
                                    BOOLEAN Single, PUNICODE_STRING Pattern, BOOLEAN Restart)
{
    PFILE_DIRECTORY_INFORMATION Entry = Data;
    OPEN *Open = Handle;
    ULONG Parent = wcslen(Open->Node->Path);
    PCWSTR Name = NULL;

    HOST_CHECK(Class == FileDirectoryInformation && Single && !Pattern && Open->Node->Directory);
    if (Fails())
        return FAILURE;
    if (Restart)
        Open->Cursor = 0;
    RtlZeroMemory(Entry, sizeof(*Entry));
    while (!Name && Open->Cursor < ARRAYSIZE(Nodes) + 2)
    {
        NODE *Node = &Nodes[Open->Cursor - 2];

        if (Open->Cursor < 2)
            Name = Open->Cursor ? L".." : L".";
        else if (Node->Used && !_wcsnicmp(Node->Path, Open->Node->Path, Parent) && Node->Path[Parent] == L'\\' &&
                 !wcschr(Node->Path + Parent + 1, L'\\'))
            Name = Node->Path + Parent + 1;
        if (Name)
            Entry->FileAttributes = Open->Cursor < 2 || Node->Directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
        Open->Cursor++;
    }
    if (!Name)
        return STATUS_NO_MORE_FILES;
    Entry->FileNameLength = wcslen(Name) * sizeof(WCHAR);
    RtlCopyMemory(Entry->FileName, Name, Entry->FileNameLength);
    return STATUS_SUCCESS;
}

static VOID Change(PNTFS_TXF_TRANSACTION Txf, PNTFS_TXF_CHANGE Entry, NTFS_TXF_KIND Kind, ULONGLONG Id, PCWSTR Name,
                   PCWSTR From, PCWSTR Physical)
{
    if (!(LoggedKinds & (1u << Kind)))
        return;
    RtlZeroMemory(Entry, sizeof(*Entry));
    Entry->Kind = Kind;
    if (WrongName)
        Name = WrongName;
    if (WrongSource)
        From = *WrongSource ? WrongSource : NULL;
    Entry->Identity = Id;
    RtlInitUnicodeString(&Entry->Name, Name);
    RtlInitUnicodeString(&Entry->Source, From);
    RtlInitUnicodeString(&Entry->Physical, Physical);
    InsertTailList(&Txf->Changes, &Entry->Link);
}

/* The volume as a crash leaves it: a log of one change of each kind and the staged files it names */
static PNTFS_TXF_LOG_HEADER Crash(ULONG State)
{
    NTFS_TXF_TRANSACTION Txf = { .VolCB = &Volume };
    NTFS_TXF_CHANGE Changes[6];
    NODE *Log;

    RtlZeroMemory(Nodes, sizeof(Nodes));
    AddFile(L"\\", 5, 0);
    AddFile(STAGING, 6, 0);
    AddFile(STAGING L"\\1.tmp", 11, 'c');
    AddFile(STAGING L"\\2.tmp", 21, 'n');
    AddFile(STAGING L"\\3.tmp", 31, 'x');
    AddFile(L"\\shadow", 12, 'o');
    AddFile(L"\\gone", 13, 'd');
    AddFile(L"\\old", 14, 'r');
    AddFile(L"\\file", 15, 'l');

    NtfsTxfFreeString(&Volume.TxfDeviceName);
    NtfsTxfInitializeVolume(&Volume);
    HOST_CHECK(Volume.TxfRecoveryPending);
    InitializeListHead(&Txf.Changes);
    Change(&Txf, &Changes[0], NtfsTxfCreated, 0, L"\\new", NULL, STAGING L"\\1.tmp");
    Change(&Txf, &Changes[1], NtfsTxfShadow, 12, L"\\shadow", NULL, STAGING L"\\2.tmp");
    Change(&Txf, &Changes[2], NtfsTxfDeleted, 13, L"\\gone", NULL, NULL);
    Change(&Txf, &Changes[3], NtfsTxfRenamed, 14, L"\\renamed", L"\\old", NULL);
    Change(&Txf, &Changes[4], NtfsTxfLinked, 15, L"\\link", L"\\file", NULL);
    Change(&Txf, &Changes[5], NtfsTxfLocked, 15, L"\\file", NULL, NULL);
    HOST_CHECK(NtfsTxfBuildLog(&Txf) == STATUS_SUCCESS && Txf.Log->Count == (ULONG)__builtin_popcount(LoggedKinds & ~(1u << NtfsTxfLocked)));
    Log = AddFile(LOG, 41, 'g');
    HOST_CHECK(Txf.LogSize <= sizeof(Log->Data));
    RtlCopyMemory(Log->Data, Txf.Log, Txf.LogSize);
    Log->Size = Txf.LogSize;
    ExFreePoolWithTag(Txf.Log, TAG_NTFS_TXF);
    ((PNTFS_TXF_LOG_HEADER)Log->Data)->State = State;
    FailCall = 0;
    Unwritten = StartTransaction = FALSE;
    return (PNTFS_TXF_LOG_HEADER)Log->Data;
}

static NTSTATUS Recover(VOID)
{
    LONG Allocated = HostPoolAllocations - HostPoolFrees - (Volume.TxfDeviceName.Buffer != NULL);
    NTSTATUS Status;
    ULONG Index;

    Calls = 0;
    Status = NtfsTxfRecoverIfPending(&Volume, &Device);
    FailCall = 0;
    PoolFailed = HostPoolFailAfter == -1;
    HostPoolFailAfter = -1;
    HOST_CHECK(!Locked && !Volume.TxfRecoveryThread && !KeAreApcsDisabled());
    HOST_CHECK(HostPoolAllocations - HostPoolFrees - (Volume.TxfDeviceName.Buffer != NULL) == Allocated);
    for (Index = 0; Index < ARRAYSIZE(Opens); Index++)
        HOST_CHECK(!Opens[Index].Node);
    HOST_CHECK_MSG(!NT_SUCCESS(Status) || !Unwritten, "recovery succeeds before the disk has its result");
    return Status;
}

static BOOLEAN Is(PCWSTR Path, ULONGLONG Id)
{
    NODE *Node = Lookup(Path);

    return Id ? Node && Node->Id == Id : !Node;
}

static BOOLEAN Before(VOID)
{
    return Is(L"\\new", 0) && Lookup(L"\\shadow")->Data[0] == 'o' && Is(L"\\gone", 13) && Is(L"\\old", 14) &&
           Is(L"\\renamed", 0) && Is(L"\\link", 0) && Is(L"\\file", 15);
}

static BOOLEAN After(VOID)
{
    return Is(L"\\new", 11) && Lookup(L"\\shadow")->Data[0] == 'n' && Is(L"\\shadow", 12) && Is(L"\\gone", 0) &&
           Is(L"\\old", 0) && Is(L"\\renamed", 14) && Is(L"\\link", 15) && Is(L"\\file", 15) &&
           Lookup(L"\\shadow")->Size == 1;
}

static BOOLEAN StagingIsEmpty(VOID)
{
    return Is(LOG, 0) && Is(STAGING L"\\1.tmp", 0) && Is(STAGING L"\\2.tmp", 0) && Is(STAGING L"\\3.tmp", 0) &&
           Is(STAGING, 6);
}

/* Every call and every allocation fails once. Until the log is gone, the next try has to finish the work */
static ULONG CheckFailures(BOOLEAN Pool)
{
    ULONG Step, Retries = 0;

    for (Step = 0;; Step++)
    {
        NTSTATUS Status;
        BOOLEAN Hit;

        HOST_CHECK(Step < 200);
        Crash(NTFS_TXF_LOG_COMMITTED);
        if (Pool)
            HostPoolFailAfter = Step;
        else
            FailCall = Step + 1;
        Status = Recover();
        Hit = Pool ? PoolFailed : Calls > Step;
        HOST_CHECK_MSG(NT_SUCCESS(Status) == !Volume.TxfRecoveryPending, "step %u: 0x%08x", Step, Status);
        if (Volume.TxfRecoveryPending)
        {
            Retries++;
            HOST_CHECK_MSG(!Is(LOG, 0) || After(), "step %u: the log is gone too early", Step);
            HOST_CHECK(Recover() == STATUS_SUCCESS && !Volume.TxfRecoveryPending);
        }
        HOST_CHECK_MSG(After() && Is(LOG, 0), "step %u: not everything was applied", Step);
        if (!Hit)
        {
            HOST_CHECK(StagingIsEmpty() && Step > 10);
            return Retries;
        }
    }
}

static VOID CheckCorrupt(PCSTR Name)
{
    HOST_CHECK_MSG(Recover() == STATUS_FILE_CORRUPT_ERROR, "%s", Name);
    HOST_CHECK_MSG(Volume.TxfRecoveryPending && Before() && Is(LOG, 41) && Is(STAGING L"\\1.tmp", 11), "%s", Name);
}

/* A step whose flush failed is skipped by the next try, which still has to flush before it deletes the log */
static VOID CheckOneKind(NTFS_TXF_KIND Kind)
{
    ULONG Step;
    BOOLEAN Hit;

    LoggedKinds = 1u << Kind;
    for (Step = 1, Hit = TRUE; Hit; Step++)
    {
        Crash(NTFS_TXF_LOG_COMMITTED);
        FailCall = Step;
        Recover();
        Hit = Calls >= Step;
        HOST_CHECK_MSG(Recover() == STATUS_SUCCESS && !Volume.TxfRecoveryPending && Is(LOG, 0), "kind %u, step %u", Kind, Step);
    }
    LoggedKinds = 0x3F;
}

static VOID CheckWrongName(NTFS_TXF_KIND Kind, PCWSTR Name, PCWSTR Source)
{
    LoggedKinds = 1u << Kind;
    WrongName = Name;
    WrongSource = Source;
    Crash(NTFS_TXF_LOG_COMMITTED);
    WrongName = WrongSource = NULL;
    CheckCorrupt("name");
    LoggedKinds = 0x3F;
}

static VOID Checksum(PNTFS_TXF_LOG_HEADER Log)
{
    Log->Checksum = RtlComputeCrc32(0, (PUCHAR)Log + NTFS_TXF_LOG_HEADER_SIZE, Log->RecordBytes);
}

int main(void)
{
    PNTFS_TXF_LOG_HEADER Log;
    PNTFS_TXF_LOG_RECORD Record;
    static NODE Second;
    ULONG Kind;

    ExInitializeResourceLite(&Volume.MetadataResource);

    Crash(NTFS_TXF_LOG_COMMITTED);
    HOST_CHECK(Recover() == STATUS_SUCCESS && !Volume.TxfRecoveryPending && After() && StagingIsEmpty());
    HOST_CHECK(Calls != 0 && Recover() == STATUS_SUCCESS && Calls == 0);
    HOST_CHECK(CheckFailures(FALSE) > 10 && CheckFailures(TRUE) > 5);

    /* Nothing of a transaction that did not commit is applied */
    Crash(NTFS_TXF_LOG_PREPARED);
    HOST_CHECK(Recover() == STATUS_SUCCESS && !Volume.TxfRecoveryPending && Before() && StagingIsEmpty());

    /* A file that took the name of one of the log later is another file */
    Crash(NTFS_TXF_LOG_COMMITTED);
    Lookup(L"\\gone")->Id = Lookup(L"\\old")->Id = Lookup(L"\\file")->Id = 99;
    HOST_CHECK(Recover() == STATUS_SUCCESS && !Volume.TxfRecoveryPending && StagingIsEmpty());
    HOST_CHECK(Is(L"\\gone", 99) && Is(L"\\old", 99) && Is(L"\\renamed", 0) && Is(L"\\link", 0) && Is(L"\\new", 11));

    /* The files are gone altogether */
    Crash(NTFS_TXF_LOG_COMMITTED);
    Lookup(L"\\gone")->Used = Lookup(L"\\old")->Used = Lookup(L"\\file")->Used = Lookup(L"\\shadow")->Used = FALSE;
    HOST_CHECK(Recover() == STATUS_SUCCESS && !Volume.TxfRecoveryPending && StagingIsEmpty() && Is(L"\\new", 11));

    Log = Crash(NTFS_TXF_LOG_COMMITTED);
    Log->Signature++;
    CheckCorrupt("signature");
    Log = Crash(NTFS_TXF_LOG_COMMITTED);
    Log->Version++;
    CheckCorrupt("version");
    Crash(0);
    CheckCorrupt("state");
    Log = Crash(NTFS_TXF_LOG_COMMITTED);
    Log->Checksum++;
    CheckCorrupt("checksum");
    Log = Crash(NTFS_TXF_LOG_COMMITTED);
    Log->RecordBytes += 8;
    CheckCorrupt("size of the records");
    Crash(NTFS_TXF_LOG_COMMITTED);
    Lookup(LOG)->Size = NTFS_TXF_LOG_HEADER_SIZE - 1;
    CheckCorrupt("size of the file");
    Log = Crash(NTFS_TXF_LOG_COMMITTED);
    Record = (PNTFS_TXF_LOG_RECORD)((PUCHAR)Log + NTFS_TXF_LOG_HEADER_SIZE);
    Record->NameLength++;
    Checksum(Log);
    CheckCorrupt("odd name");
    Log = Crash(NTFS_TXF_LOG_COMMITTED);
    Record = (PNTFS_TXF_LOG_RECORD)((PUCHAR)Log + NTFS_TXF_LOG_HEADER_SIZE);
    Record->Kind = NtfsTxfLocked + 1;
    Checksum(Log);
    CheckCorrupt("kind");
    Log = Crash(NTFS_TXF_LOG_COMMITTED);
    Record = (PNTFS_TXF_LOG_RECORD)((PUCHAR)Log + NTFS_TXF_LOG_HEADER_SIZE);
    /* The staged file of a create has to be in the staging directory */
    ((PWCHAR)((PUCHAR)(Record + 1) + Record->NameLength + Record->SourceLength))[1] = L'#';
    Checksum(Log);
    CheckCorrupt("staged file elsewhere");

    CheckWrongName(NtfsTxfCreated, L"new", NULL);
    CheckWrongName(NtfsTxfCreated, STAGING L"\\9.tmp", NULL);
    CheckWrongName(NtfsTxfRenamed, NULL, L"old");
    CheckWrongName(NtfsTxfRenamed, NULL, STAGING L"\\3.tmp");
    CheckWrongName(NtfsTxfRenamed, NULL, L"");
    CheckWrongName(NtfsTxfLinked, NULL, L"");
    LoggedKinds = 1u << NtfsTxfDeleted;
    Log = Crash(NTFS_TXF_LOG_COMMITTED);
    ((PNTFS_TXF_LOG_RECORD)((PUCHAR)Log + NTFS_TXF_LOG_HEADER_SIZE))->NameLength++;
    Checksum(Log);
    CheckCorrupt("odd name of the only change");
    LoggedKinds = 0x3F;

    for (Kind = NtfsTxfCreated; Kind < NtfsTxfLocked; Kind++)
        CheckOneKind(Kind);

    /* A record behind those the checksum covers is not one of the log */
    LoggedKinds = 1u << NtfsTxfDeleted;
    Log = Crash(NTFS_TXF_LOG_COMMITTED);
    RtlCopyMemory((PUCHAR)Log + Lookup(LOG)->Size, (PUCHAR)Log + NTFS_TXF_LOG_HEADER_SIZE, Log->RecordBytes);
    Lookup(LOG)->Size += Log->RecordBytes;
    Log->Count++;
    HOST_CHECK(Recover() == STATUS_FILE_CORRUPT_ERROR && Volume.TxfRecoveryPending && Is(LOG, 41));

    /* Every committed log is applied, not only the first */
    LoggedKinds = 1u << NtfsTxfDeleted;
    Second = *Lookup((Crash(NTFS_TXF_LOG_COMMITTED), LOG));
    LoggedKinds = 0x3F & ~(1u << NtfsTxfDeleted);
    Crash(NTFS_TXF_LOG_COMMITTED);
    *AddFile(STAGING L"\\2.log", 42, 'g') = Second;
    wcscpy(Lookup(LOG)->Path, STAGING L"\\2.log");
    HOST_CHECK(Recover() == STATUS_SUCCESS && !Volume.TxfRecoveryPending && After() && StagingIsEmpty());
    LoggedKinds = 0x3F;

    /* Recovery waits for running transactions, also for one that starts before it has the lock */
    Crash(NTFS_TXF_LOG_COMMITTED);
    Volume.TxfActiveCount = 1;
    HOST_CHECK(Recover() == STATUS_SUCCESS && !Calls && Volume.TxfRecoveryPending && Before());
    Volume.TxfActiveCount = 0;
    StartTransaction = TRUE;
    HOST_CHECK(Recover() == STATUS_SUCCESS && !Calls && Volume.TxfRecoveryPending && Before());
    Volume.TxfActiveCount = 0;
    StartTransaction = FALSE;
    HOST_CHECK(Recover() == STATUS_SUCCESS && !Volume.TxfRecoveryPending && After());

    Crash(NTFS_TXF_LOG_COMMITTED);
    Lookup(LOG)->Used = FALSE;
    HOST_CHECK(Recover() == STATUS_SUCCESS && !Volume.TxfRecoveryPending && Before() && StagingIsEmpty());
    Crash(NTFS_TXF_LOG_COMMITTED);
    Lookup(STAGING)->Used = FALSE;
    HOST_CHECK(Recover() == STATUS_SUCCESS && !Volume.TxfRecoveryPending && Before());
    return HOST_CHECK_DONE();
}
