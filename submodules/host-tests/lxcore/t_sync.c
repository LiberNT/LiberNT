/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Count Linux name and ID opens and check synchronous I/O errors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/linux/lxcore/vfs.c"
#include "subsystems/linux/lxcore/drvfs.c"
#include "subsystems/linux/lxcore/fs.c"
#include "subsystems/linux/lxcore/process.c"
#include <hostrt.h>

#define TOKEN ((PACCESS_TOKEN)&Process)

static LX_FILE File;
static LX_PROCESS Process;
static LX_MOUNT Mount;
static LX_INSTANCE Instance;
static LX_NS Space, Users;
static LX_CRED Cred;
static ULONG Names, Ids, Queries, Closes, Drops, Flushes, Options;
static NTSTATUS FlushStatus, IdStatus, NameStatus, ImpersonationStatus;
static LX_THREAD CurrentThread;
static PACCESS_TOKEN Active;
static ULONG Restores, Attempts, FailAttempt;
static BOOLEAN Missing;
static NTSTATUS CaptureStatus, SetStatus, QueryStatus, UnlinkStatus;
static ULONG Unlinks, Sets, Attributes;
static ACCESS_MASK LastAccess;

PLX_CRED LxProcessCred(PLX_PROCESS P) { return &Cred; }
PLX_NS LxCredUserNs(PLX_PROCESS P) { return &Users; }
BOOLEAN LxCapable(PLX_PROCESS P, ULONG Capability) { return TRUE; }
PLX_FILE LxFdGet(PLX_PROCESS P, LONG Descriptor) { return Descriptor ? &File : NULL; }
VOID LxFileDereference(PLX_FILE Item) { HOST_CHECK(Item == &File); Drops++; }
VOID LxInotifyEvent(PLX_PROCESS P, PCSTR Path, ULONG Mask, BOOLEAN Removed) { }

TOKEN_TYPE NTAPI SeTokenType(PACCESS_TOKEN Token) { return TokenImpersonation; }

NTSTATUS NTAPI ZwSetEaFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length)
{
    HOST_CHECK(Handle == &Names);
    Attributes++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryFullAttributesFile(POBJECT_ATTRIBUTES Attr, PFILE_NETWORK_OPEN_INFORMATION Info)
{
    HOST_CHECK(Active == TOKEN);
    HOST_CHECK(Attr->Attributes == (OBJ_KERNEL_HANDLE | OBJ_FORCE_ACCESS_CHECK | OBJ_CASE_INSENSITIVE));
    return NameStatus;
}

PLX_THREAD LxCurrentThread(VOID)
{
    return Missing ? NULL : &CurrentThread;
}

NTSTATUS NTAPI SeCreateClientSecurity(PETHREAD Current, PSECURITY_QUALITY_OF_SERVICE Qos, BOOLEAN Remote,
                                      PSECURITY_CLIENT_CONTEXT Context)
{
    HOST_CHECK(Current == PsGetCurrentThread() && !Remote);
    HOST_CHECK(Qos->ContextTrackingMode == SECURITY_STATIC_TRACKING);
    HOST_CHECK(Qos->ImpersonationLevel == SecurityImpersonation && Qos->EffectiveOnly);
    if (NT_SUCCESS(CaptureStatus))
        Context->ClientToken = TOKEN;
    return CaptureStatus;
}

BOOLEAN NTAPI PsDisableImpersonation(PETHREAD Current, PSE_IMPERSONATION_STATE State)
{
    HOST_CHECK(Current == PsGetCurrentThread());
    State->Token = Active;
    Active = NULL;
    return State->Token != NULL;
}

VOID NTAPI PsRestoreImpersonation(PETHREAD Current, PSE_IMPERSONATION_STATE State)
{
    HOST_CHECK(Current == PsGetCurrentThread());
    Active = State->Token;
    Restores++;
}

NTSTATUS NTAPI SeImpersonateClientEx(PSECURITY_CLIENT_CONTEXT Context, PETHREAD Current)
{
    HOST_CHECK(Current == PsGetCurrentThread());
    HOST_CHECK(!Active && Context->ClientToken == TOKEN);
    Attempts++;
    if (Attempts == FailAttempt)
        return STATUS_ACCESS_DENIED;
    if (NT_SUCCESS(ImpersonationStatus))
        Active = Context->ClientToken;
    return ImpersonationStatus;
}

VOID NTAPI PsRevertToSelf(VOID)
{
    Active = NULL;
    Restores++;
}

PLX_FILE LxFileFromNtHandleOfType(HANDLE Handle, ULONG Flags, BOOLEAN Directory)
{
    File.Handle = Handle;
    File.Flags = Flags;
    File.Directory = Directory;
    return &File;
}

PLX_FILE LxFileFromNtHandle(HANDLE Handle, ULONG Flags)
{
    return LxFileFromNtHandleOfType(Handle, Flags, FALSE);
}

NTSTATUS NTAPI ZwCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attr, PIO_STATUS_BLOCK Iosb,
                            PLARGE_INTEGER Size, ULONG Attributes, ULONG Share, ULONG Disposition, ULONG Opt,
                            PVOID Ea, ULONG Length)
{
    HOST_CHECK(Active == TOKEN);
    LastAccess = Access;
    HOST_CHECK(Attr->Attributes & OBJ_KERNEL_HANDLE);
    HOST_CHECK(Attr->Attributes & OBJ_FORCE_ACCESS_CHECK);
    HOST_CHECK(!(Opt & FILE_OPEN_FOR_BACKUP_INTENT));
    HOST_CHECK(Opt & FILE_OPEN_REPARSE_POINT);
    HOST_CHECK(!!(Attr->Attributes & OBJ_CASE_INSENSITIVE) == !(Opt & FILE_OPEN_BY_FILE_ID));
    HOST_CHECK(!!(Opt & FILE_WRITE_THROUGH) == !!(Options & LX_O_SYNC));
    HOST_CHECK(Opt & FILE_SYNCHRONOUS_IO_NONALERT);
    if (Opt & FILE_OPEN_BY_FILE_ID)
    {
        Ids++;
        HOST_CHECK(Disposition == FILE_OPEN && Attr->ObjectName->Length == sizeof(ULONG64));
        HOST_CHECK(Attr->ObjectName->Buffer && *(ULONG64 *)Attr->ObjectName->Buffer == 42);
        if (!NT_SUCCESS(IdStatus))
            return IdStatus;
        *Handle = &Ids;
    }
    else
    {
        Names++;
        if (!NT_SUCCESS(NameStatus))
            return NameStatus;
        *Handle = &Names;
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    HOST_CHECK(Handle == &Names);
    Closes++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Info, ULONG Size,
                                      FILE_INFORMATION_CLASS Class)
{
    HOST_CHECK(Handle == &Names && Class == FileInternalInformation);
    ((PFILE_INTERNAL_INFORMATION)Info)->IndexNumber.QuadPart = 42;
    Queries++;
    return QueryStatus;
}

NTSTATUS NTAPI ZwFlushBuffersFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb)
{
    HOST_CHECK(Handle == File.Handle);
    Flushes++;
    return Iosb->Status = FlushStatus;
}

NTSTATUS NTAPI ZwSetInformationFile(HANDLE Source, PIO_STATUS_BLOCK Iosb, PVOID Info, ULONG Size,
                                    FILE_INFORMATION_CLASS Class)
{
    PFILE_RENAME_INFORMATION Rename = Info;

    if (Class == FileDispositionInformationEx)
    {
        HOST_CHECK(Source == &Names && LastAccess == (DELETE | SYNCHRONIZE));
        Unlinks++;
        return UnlinkStatus;
    }
    HOST_CHECK(Active == TOKEN);
    HOST_CHECK(Source == &File && Rename->RootDirectory == &Names);
    HOST_CHECK(!Rename->ReplaceIfExists && Rename->FileNameLength == sizeof(WCHAR));
    HOST_CHECK(Rename->FileName[0] == L'x');
    Sets++;
    return SetStatus;
}

static ULONG64 Cached(PCSTR Path) { return LxVcacheGetFileId(&Process, Path); }

static VOID Remember(PCSTR Path, ULONG64 Id)
{
    LxVcacheInvalidate();
    if (Id)
        LxVcachePutFileId(&Process, Path, LxVcacheGeneration, Id);
    HOST_CHECK(Cached(Path) == Id);
}

static VOID Open(BOOLEAN Exists, BOOLEAN Warm, ULONG Flags, NTSTATUS Reopen)
{
    LX_NODE Node = {0};
    PLX_FILE Result;
    BOOLEAN Hit = Warm && NT_SUCCESS(Reopen);

    Node.Mount = &Mount;
    Node.Path = "/file";
    RtlInitUnicodeString(&Node.NtPath, L"\\file");
    Node.Type = LX_S_IFREG;
    Node.Exists = Exists;
    Mount.Kind = LxFsNt;
    Remember(Node.Path, Warm ? 42 : 0);
    Attributes = 0;
    IdStatus = Reopen;
    Names = Ids = Queries = Closes = 0;
    Options = Flags;
    HOST_CHECK(LxVfsOpenNode(&Process, &Node, Flags | LX_O_RDWR | LX_O_CREAT, 0600, &Result) == 0);
    HOST_CHECK(Result == &File && File.Handle == (NT_SUCCESS(Reopen) ? &Ids : &Names));
    HOST_CHECK(Names == !Hit && Ids == Warm + !Hit && Queries == !Hit);
    HOST_CHECK(Closes == (!Hit && NT_SUCCESS(Reopen)));
    HOST_CHECK((File.Flags & LX_O_SYNC) == Flags);
    HOST_CHECK(Attributes == !Exists && Cached(Node.Path) == (Exists ? 42 : 0));
    HOST_CHECK(!Active && Restores == Attempts);
    LxFree(File.Path);
}

static VOID Capture(VOID)
{
    PLX_CLIENT Result = (PLX_CLIENT)&File;
    ULONG Frees = HostPoolFrees;
    LONG References = HostObjectReferences;

    HostPoolFailAfter = 0;
    HOST_CHECK(LxClientCapture(&Result) == STATUS_INSUFFICIENT_RESOURCES && !Result);
    CaptureStatus = STATUS_BAD_IMPERSONATION_LEVEL;
    HOST_CHECK(LxClientCapture(&Result) == STATUS_BAD_IMPERSONATION_LEVEL && !Result);
    HOST_CHECK(HostPoolFrees == Frees + 1 && HostObjectReferences == References);
    CaptureStatus = STATUS_SUCCESS;
    HOST_CHECK(LxClientCapture(&Result) == STATUS_SUCCESS && Result);
    LxClientReference(Result);
    LxClientRelease(Result);
    HOST_CHECK(HostPoolFrees == Frees + 1 && HostObjectReferences == References);
    Process.Client = Result;
}

static VOID Denials(BOOLEAN Nested)
{
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\file");
    PACCESS_TOKEN Previous = Nested ? (PACCESS_TOKEN)&File : NULL;
    FILE_NETWORK_OPEN_INFORMATION Info;
    HANDLE Handle = &Names;
    ULONG Before;

    Active = Previous;
    Options = 0;
    NameStatus = IdStatus = STATUS_ACCESS_DENIED;
    HOST_CHECK(LxNtQueryAttributes(&Path, &Info) == STATUS_ACCESS_DENIED && Active == Previous);
    HOST_CHECK(LxNtReopenFile(&Names, FILE_WRITE_ATTRIBUTES, LX_NT_SHARE, &Handle) == -LX_EACCES);
    HOST_CHECK(!Handle && Active == Previous);
    HOST_CHECK(LxNtOpenHandle(&Path, FILE_READ_DATA, FILE_OPEN, 0, 0, &Handle) == -LX_EACCES);
    HOST_CHECK(!Handle && Active == Previous);
    HOST_CHECK(LxNtCreateById(&Mount, 42, FILE_READ_DATA, 0, &Handle) == STATUS_ACCESS_DENIED);
    HOST_CHECK(Active == Previous);
    NameStatus = IdStatus = STATUS_SUCCESS;
    Before = Names + Ids;
    ImpersonationStatus = STATUS_ACCESS_DENIED;
    HOST_CHECK(LxNtQueryAttributes(&Path, &Info) == STATUS_ACCESS_DENIED && Active == Previous);
    HOST_CHECK(LxNtOpenHandle(&Path, FILE_WRITE_DATA, FILE_CREATE, 0, 0, &Handle) == -LX_EACCES);
    HOST_CHECK(!Handle && Active == Previous);
    HOST_CHECK(LxNtCreateById(&Mount, 42, FILE_READ_DATA, 0, &Handle) == STATUS_ACCESS_DENIED);
    HOST_CHECK(Active == Previous);
    ImpersonationStatus = STATUS_SUCCESS;
    Missing = TRUE;
    HOST_CHECK(LxNtQueryAttributes(&Path, &Info) == STATUS_ACCESS_DENIED && Active == Previous);
    HOST_CHECK(LxNtOpenHandle(&Path, FILE_LIST_DIRECTORY, FILE_OPEN, 0, 0, &Handle) == -LX_EACCES);
    HOST_CHECK(!Handle && Active == Previous);
    Missing = FALSE;
    HOST_CHECK(LxNtQueryAttributes(&Path, &Info) == STATUS_SUCCESS && Active == Previous);
    HOST_CHECK(Names + Ids == Before);
    HOST_CHECK(!LxNtOpenHandle(&Path, FILE_READ_DATA, FILE_OPEN, FILE_OPEN_FOR_BACKUP_INTENT, 0, &Handle));
    HOST_CHECK(Handle == &Names && Active == Previous);
    Active = NULL;
}

static VOID DriveOpen(VOID)
{
    LX_NODE Node = {0};
    PLX_FILE Result;

    Node.Mount = &Mount;
    Node.Path = "/drive/file";
    RtlInitUnicodeString(&Node.NtPath, L"\\file");
    Node.Type = LX_S_IFREG;
    Node.Exists = TRUE;
    Mount.Kind = LxFsNt;
    Mount.Drive = TRUE;
    Remember(Node.Path, 43);
    Options = Names = Ids = Queries = Closes = 0;
    NameStatus = STATUS_ACCESS_DENIED;
    HOST_CHECK(LxVfsOpenNode(&Process, &Node, LX_O_WRONLY, 0, &Result) == -LX_EACCES);
    HOST_CHECK(!Result && !Active && Names == 1 && !Ids && !Queries && !Closes);
    HOST_CHECK((LastAccess & FILE_GENERIC_WRITE) == FILE_GENERIC_WRITE);
    NameStatus = STATUS_SUCCESS;
    IdStatus = STATUS_ACCESS_DENIED;
    HOST_CHECK(!LxVfsOpenNode(&Process, &Node, LX_O_RDONLY, 0, &Result));
    HOST_CHECK(Result == &File && File.Handle == &Names && Names == 2 && Ids == 1 && !Closes);
    HOST_CHECK(LastAccess == (FILE_GENERIC_READ | SYNCHRONIZE) && Cached(Node.Path) == 43 && !Active);
    HOST_CHECK(LxNtCheckExecute(&File) == -LX_EACCES && LastAccess == (FILE_EXECUTE | SYNCHRONIZE));
    HOST_CHECK(!Active && Ids == 2 && !Closes);
    IdStatus = STATUS_SUCCESS;
    QueryStatus = STATUS_ACCESS_DENIED;
    HOST_CHECK(LxNtCheckExecute(&File) == -LX_EACCES && !Active && Ids == 2);
    QueryStatus = STATUS_SUCCESS;
    Mount.Drive = FALSE;
    LxFree(File.Path);
}

static VOID NamesAndLinks(BOOLEAN Nested)
{
    PACCESS_TOKEN Previous = Nested ? (PACCESS_TOKEN)&File : NULL;
    LX_NODE Node = {0};

    Active = Previous;
    Mount.Kind = LxFsNt;
    Mount.Drive = TRUE;
    Node.Mount = &Mount;
    Node.Path = "/dir/x";
    Node.Relative = "dir/x";
    Node.Type = LX_S_IFDIR;
    RtlInitUnicodeString(&Node.NtPath, L"\\dir\\x");
    Node.Exists = TRUE;
    Unlinks = Sets = Closes = Options = 0;
    NameStatus = STATUS_ACCESS_DENIED;
    HOST_CHECK(LxNtSetName(&Process, &File, &Node, FALSE, FileRenameInformation) == -LX_EACCES);
    HOST_CHECK(Active == Previous && !Unlinks && !Sets && !Closes);
    NameStatus = STATUS_SUCCESS;
    HostPoolFailAfter = 0;
    HOST_CHECK(LxNtSetName(&Process, &File, &Node, FALSE, FileRenameInformation) == -LX_ENOMEM);
    HOST_CHECK(Active == Previous && !Unlinks && !Sets && Closes == 1);
    FailAttempt = Attempts + 2;
    HOST_CHECK(LxNtSetName(&Process, &File, &Node, FALSE, FileRenameInformation) == -LX_EACCES);
    HOST_CHECK(Active == Previous && !Unlinks && !Sets && Closes == 2);
    FailAttempt = 0;
    UnlinkStatus = STATUS_ACCESS_DENIED;
    HOST_CHECK(LxNtSetName(&Process, &File, &Node, TRUE, FileRenameInformation) == -LX_EACCES);
    HOST_CHECK(Active == Previous && Unlinks == 1 && !Sets && Closes == 4);
    UnlinkStatus = STATUS_SUCCESS;
    Node.Exists = FALSE;
    SetStatus = STATUS_ACCESS_DENIED;
    HOST_CHECK(LxNtSetName(&Process, &File, &Node, FALSE, FileLinkInformation) == -LX_EACCES);
    HOST_CHECK(Active == Previous && Unlinks == 1 && Sets == 1 && Closes == 5);
    SetStatus = STATUS_SUCCESS;
    HOST_CHECK(LxNtSetName(&Process, &File, &Node, FALSE, FileRenameInformation) == 0);
    HOST_CHECK(Active == Previous && Unlinks == 1 && Sets == 2 && Closes == 6);
    Mount.Drive = FALSE;
    Active = NULL;
}

int main(void)
{
    LX_CALL Call = {0};
    ULONG Index, Frees;
    LONG References;
    ULONG Flags[] = {0, LX_O_DSYNC, LX_O_SYNC};

    ExInitializeFastMutex(&Instance.Lock);
    InitializeListHead(&Space.Mnt.Mounts);
    Space.Instance = Process.Instance = &Instance;
    Process.Ns[LxNsMnt] = &Space;
    Mount.NtRootHandle = &Mount;
    LxVcacheInitialize();
    CurrentThread.Process = &Process;
    Capture();
    Denials(FALSE);
    Denials(TRUE);
    NamesAndLinks(FALSE);
    NamesAndLinks(TRUE);
    DriveOpen();
    Restores = Attempts = 0;
    for (Index = 0; Index < RTL_NUMBER_OF(Flags); Index++)
    {
        Open(FALSE, FALSE, Flags[Index], STATUS_SUCCESS);
        Open(TRUE, FALSE, Flags[Index], STATUS_SUCCESS);
        Open(TRUE, TRUE, Flags[Index], STATUS_SUCCESS);
        Open(TRUE, TRUE, Flags[Index], STATUS_NOT_SUPPORTED);
    }
    HOST_CHECK(LxSysFsync(&Call) == -LX_EBADF && !Drops);
    Call.Args[0] = 3;
    HOST_CHECK(LxSysFsync(&Call) == 0 && Flushes == 1 && Drops == 1);
    FlushStatus = STATUS_IO_DEVICE_ERROR;
    HOST_CHECK(LxSysFsync(&Call) == -LX_EIO && Flushes == 2 && Drops == 2);
    FlushStatus = STATUS_DISK_FULL;
    HOST_CHECK(LxSysFsync(&Call) == -LX_ENOSPC && Flushes == 3 && Drops == 3);
    File.Type = LX_S_IFIFO;
    HOST_CHECK(LxSysFsync(&Call) == -LX_EINVAL && Flushes == 3 && Drops == 4);
    Frees = HostPoolFrees;
    References = HostObjectReferences;
    LxClientRelease(Process.Client);
    HOST_CHECK(HostObjectReferences == References - 1 && HostPoolFrees == Frees + 1);
    return HOST_CHECK_DONE();
}
