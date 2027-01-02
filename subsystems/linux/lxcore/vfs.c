/*
 * PROJECT:     LiberNT Linux Subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Instances, mounts, path lookup and NT backed file system nodes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lxcore.h"
#include <ntstrsafe.h>
#include <stdarg.h>

#define NDEBUG
#include <debug.h>

#define LX_MAGIC_NTFS       0x5346544EULL
#define LX_MAGIC_EXT        0x0000EF53ULL
#define LX_MAGIC_BTRFS      0x9123683EULL
#define LX_MAGIC_PROC       0x00009FA0ULL
#define LX_MAGIC_SYSFS      0x62656572ULL
#define LX_MAGIC_TMPFS      0x01021994ULL
#define LX_MAGIC_CGROUP2    0x63677270ULL
#define LX_MAGIC_DEVPTS     0x00001CD1ULL
#define LX_MAGIC_MQUEUE     0x19800202ULL
#define LX_MAGIC_SQUASHFS   0x73717368ULL
#define LX_MAGIC_BPF        0xCAFE4A11ULL

LIST_ENTRY LxInstanceList;
FAST_MUTEX LxInstanceListLock;
KEVENT LxInstanceCreateLock;
static volatile LONG LxTrashCounter;
static volatile LONG LxInstanceCounter;
static volatile LONG LxVfsDirRenameGeneration;

PSTR
LxStrPrintf(
    _In_ PCSTR Format,
    ...)
{
    va_list Arguments;
    PSTR Buffer;
    SIZE_T Size = 256;

    for (;;)
    {
        NTSTATUS Status;

        Buffer = LxAlloc(Size);
        if (Buffer == NULL)
            return NULL;
        va_start(Arguments, Format);
        Status = RtlStringCbVPrintfA(Buffer, Size, Format, Arguments);
        va_end(Arguments);
        if (NT_SUCCESS(Status))
            return Buffer;
        LxFree(Buffer);
        if ((Status != STATUS_BUFFER_OVERFLOW) || (Size >= 65536))
            return NULL;
        Size *= 4;
    }
}

static
LONG
LxUnicodeAppend(
    _Inout_ PUNICODE_STRING Target,
    _In_ PCWSTR Data,
    _In_ ULONG Bytes)
{
    if ((ULONG)Target->Length + Bytes > Target->MaximumLength)
        return -LX_ENAMETOOLONG;
    RtlCopyMemory((PUCHAR)Target->Buffer + Target->Length, Data, Bytes);
    Target->Length += (USHORT)Bytes;
    return 0;
}

LONG
LxNtPath(
    _In_ PLX_MOUNT Mount,
    _In_ PCSTR Relative,
    _Out_ PUNICODE_STRING NtPath)
{
    ULONG Utf8Length = (ULONG)strlen(Relative);
    ULONG Needed = 0, Written = 0, Index;
    PWCHAR Tail;
    NTSTATUS Status;
    BOOLEAN DriveRoot;

    RtlZeroMemory(NtPath, sizeof(*NtPath));
    if (Utf8Length != 0)
    {
        Status = RtlUTF8ToUnicodeN(NULL, 0, &Needed, Relative, Utf8Length);
        if (!NT_SUCCESS(Status) && (Status != STATUS_SOME_NOT_MAPPED))
            return -LX_EINVAL;
    }

    if ((ULONG)Mount->NtRoot.Length + sizeof(WCHAR) + Needed + sizeof(WCHAR) > MAXUSHORT)
        return -LX_ENAMETOOLONG;

    NtPath->MaximumLength = (USHORT)(Mount->NtRoot.Length + sizeof(WCHAR) + Needed + sizeof(WCHAR));
    NtPath->Buffer = LxAllocPaged(NtPath->MaximumLength);
    if (NtPath->Buffer == NULL)
        return -LX_ENOMEM;

    LxUnicodeAppend(NtPath, Mount->NtRoot.Buffer, Mount->NtRoot.Length);
    DriveRoot = (Mount->NtRoot.Length >= sizeof(WCHAR)) &&
                (Mount->NtRoot.Buffer[Mount->NtRoot.Length / sizeof(WCHAR) - 1] == L':');
    if ((Utf8Length != 0) || DriveRoot)
        LxUnicodeAppend(NtPath, L"\\", sizeof(WCHAR));
    if (Utf8Length == 0)
        return 0;

    Tail = (PWCHAR)((PUCHAR)NtPath->Buffer + NtPath->Length);
    Status = RtlUTF8ToUnicodeN(Tail, Needed, &Written, Relative, Utf8Length);
    if (!NT_SUCCESS(Status) && (Status != STATUS_SOME_NOT_MAPPED))
    {
        LxFreePaged(NtPath->Buffer);
        RtlZeroMemory(NtPath, sizeof(*NtPath));
        return -LX_EINVAL;
    }
    for (Index = 0; Index < Written / sizeof(WCHAR); Index++)
    {
        WCHAR Character = Tail[Index];

        if (Character == L'/')
            Tail[Index] = L'\\';
        else if ((Character < 0x20) || (Character == L':') || (Character == L'*') || (Character == L'?') ||
                 (Character == L'"') || (Character == L'<') || (Character == L'>') || (Character == L'|') ||
                 (Character == L'\\'))
        {
            Tail[Index] = 0xF000 + Character;
        }
    }
    NtPath->Length += (USHORT)Written;
    return 0;
}

LONG
LxPathNormalize(
    _In_ PCSTR Input,
    _Out_writes_(LX_PATH_MAX) PSTR Output)
{
    SIZE_T Used = 0;
    PCSTR Cursor = Input;

    Output[0] = '\0';
    while (*Cursor != '\0')
    {
        PCSTR Start;
        SIZE_T Length;

        while (*Cursor == '/')
            Cursor++;
        if (*Cursor == '\0')
            break;

        Start = Cursor;
        while ((*Cursor != '\0') && (*Cursor != '/'))
            Cursor++;
        Length = Cursor - Start;

        if ((Length == 1) && (Start[0] == '.'))
            continue;

        if ((Length == 2) && (Start[0] == '.') && (Start[1] == '.'))
        {
            while ((Used > 0) && (Output[Used - 1] != '/'))
                Used--;
            if (Used > 0)
                Used--;
            Output[Used] = '\0';
            continue;
        }

        if (Used + 1 + Length >= LX_PATH_MAX)
            return -LX_ENAMETOOLONG;

        Output[Used++] = '/';
        RtlCopyMemory(Output + Used, Start, Length);
        Used += Length;
        Output[Used] = '\0';
    }

    if (Used == 0)
    {
        Output[0] = '/';
        Output[1] = '\0';
    }
    return 0;
}

static
PSTR
LxPathJoin(
    _In_ PCSTR Base,
    _In_ PCSTR Name)
{
    SIZE_T BaseLength = strlen(Base), NameLength = strlen(Name);
    PSTR Result;

    if (BaseLength + 1 + NameLength >= LX_PATH_MAX)
        return NULL;
    Result = LxAllocString(BaseLength + NameLength + 2);
    if (Result == NULL)
        return NULL;
    RtlCopyMemory(Result, Base, BaseLength);
    if ((BaseLength == 0) || (Base[BaseLength - 1] != '/'))
        Result[BaseLength++] = '/';
    RtlCopyMemory(Result + BaseLength, Name, NameLength + 1);
    return Result;
}

static
LONG
LxNtOpenAs(
    _In_opt_ PLX_CLIENT Client,
    _In_ PCUNICODE_STRING NtPath,
    _In_ ACCESS_MASK Access,
    _In_ ULONG Disposition,
    _In_ ULONG Options,
    _In_ ULONG Attributes,
    _Out_ PHANDLE Handle)
{
    NTSTATUS Status;

    Status = LxNtCreate(Client, NULL, NtPath, Access, Disposition, Options | FILE_SYNCHRONOUS_IO_NONALERT,
                        Attributes, LX_NT_SHARE, Handle);
    if (!NT_SUCCESS(Status))
    {
        *Handle = NULL;
        if (Status == STATUS_FILE_IS_A_DIRECTORY)
            return -LX_EISDIR;
        if (Status == STATUS_NOT_A_DIRECTORY)
            return -LX_ENOTDIR;
        if ((Status == STATUS_SHARING_VIOLATION) && (Access & (FILE_WRITE_DATA | FILE_APPEND_DATA)))
            return -LX_ETXTBSY;
        return -LxStatusToErrno(Status);
    }
    return 0;
}

LONG
LxNtOpenHandle(
    _In_ PCUNICODE_STRING NtPath,
    _In_ ACCESS_MASK Access,
    _In_ ULONG Disposition,
    _In_ ULONG Options,
    _In_ ULONG Attributes,
    _Out_ PHANDLE Handle)
{
    return LxNtOpenAs(LxCurrentClient(), NtPath, Access, Disposition, Options, Attributes, Handle);
}

static
NTSTATUS
LxNtCreateById(
    _In_ HANDLE Root,
    _In_ ULONG64 FileId,
    _In_ ACCESS_MASK Access,
    _In_ ULONG Options,
    _Out_ PHANDLE Handle)
{
    UNICODE_STRING Id;

    Id.Buffer = (PWCH)&FileId;
    Id.Length = Id.MaximumLength = sizeof(FileId);
    return LxNtCreate(LxCurrentClient(), Root, &Id, Access, FILE_OPEN,
                      Options | FILE_OPEN_BY_FILE_ID | FILE_SYNCHRONOUS_IO_NONALERT, 0, LX_NT_SHARE, Handle);
}

static
ULONG64
LxNtReopenById(
    _Inout_ PHANDLE Handle,
    _In_ ACCESS_MASK Access,
    _In_ ULONG Options)
{
    FILE_INTERNAL_INFORMATION Internal;
    IO_STATUS_BLOCK Iosb;
    HANDLE ById;

    if (!NT_SUCCESS(ZwQueryInformationFile(*Handle, &Iosb, &Internal, sizeof(Internal), FileInternalInformation)))
        return 0;
    if (!NT_SUCCESS(LxNtCreateById(*Handle, (ULONG64)Internal.IndexNumber.QuadPart, Access, Options, &ById)))
        return 0;
    ZwClose(*Handle);
    *Handle = ById;
    return (ULONG64)Internal.IndexNumber.QuadPart;
}

static
HANDLE
LxMountNtRootHandle(
    _In_ PLX_MOUNT Mount)
{
    UNICODE_STRING Root;
    HANDLE Handle;
    LONG Error;

    if (Mount->NtRootHandle != NULL)
        return Mount->NtRootHandle;
    if (LxNtPath(Mount, "", &Root) != 0)
        return NULL;
    Error = LxNtOpenHandle(&Root, FILE_READ_ATTRIBUTES, FILE_OPEN, FILE_DIRECTORY_FILE, 0, &Handle);
    LxFreePaged(Root.Buffer);
    if (Error != 0)
        return NULL;
    if (InterlockedCompareExchangePointer(&Mount->NtRootHandle, Handle, NULL) != NULL)
        ZwClose(Handle);
    return Mount->NtRootHandle;
}

LONG
LxNtReadLxAttributes(
    _In_ HANDLE Handle,
    _Out_ PULONG Mode,
    _Out_ PULONG Uid,
    _Out_ PULONG Gid,
    _Out_ PULONG64 Device)
{
    static const PCSTR Names[4] = { "$LXUID", "$LXGID", "$LXMOD", "$LXDEV" };
    UCHAR ListBuffer[96];
    UCHAR Output[256];
    PFILE_FULL_EA_INFORMATION Entry;
    IO_STATUS_BLOCK Iosb;
    ULONG Offset = 0, Index, ListLength = 0;
    NTSTATUS Status;

    *Mode = *Uid = *Gid = MAXULONG;
    *Device = MAXULONG64;

    RtlZeroMemory(ListBuffer, sizeof(ListBuffer));
    for (Index = 0; Index < 4; Index++)
    {
        PFILE_GET_EA_INFORMATION Get = (PFILE_GET_EA_INFORMATION)(ListBuffer + ListLength);
        ULONG NameLength = (ULONG)strlen(Names[Index]);
        ULONG Size = (ULONG)LX_ALIGN_UP(FIELD_OFFSET(FILE_GET_EA_INFORMATION, EaName) + NameLength + 1, 4);

        Get->EaNameLength = (UCHAR)NameLength;
        RtlCopyMemory(Get->EaName, Names[Index], NameLength);
        Get->NextEntryOffset = (Index < 3) ? Size : 0;
        ListLength += Size;
    }

    Status = ZwQueryEaFile(Handle, &Iosb, Output, sizeof(Output), FALSE, ListBuffer, ListLength, NULL, TRUE);
    if (!NT_SUCCESS(Status))
        return -LX_ENODATA;

    for (;;)
    {
        Entry = (PFILE_FULL_EA_INFORMATION)(Output + Offset);
        if (Entry->EaValueLength != 0)
        {
            PUCHAR Value = (PUCHAR)Entry->EaName + Entry->EaNameLength + 1;

            for (Index = 0; Index < 4; Index++)
            {
                if ((Entry->EaNameLength == strlen(Names[Index])) &&
                    (_strnicmp(Entry->EaName, Names[Index], Entry->EaNameLength) == 0))
                {
                    break;
                }
            }

            if ((Index < 3) && (Entry->EaValueLength >= sizeof(ULONG)))
            {
                ULONG Value32;

                RtlCopyMemory(&Value32, Value, sizeof(Value32));
                if (Index == 0)
                    *Uid = Value32;
                else if (Index == 1)
                    *Gid = Value32;
                else
                    *Mode = Value32;
            }
            else if ((Index == 3) && (Entry->EaValueLength >= 2 * sizeof(ULONG)))
            {
                ULONG Pair[2];

                RtlCopyMemory(Pair, Value, sizeof(Pair));
                *Device = ((ULONG64)Pair[0] << 32) | Pair[1];
            }
        }
        if (Entry->NextEntryOffset == 0)
            break;
        Offset += Entry->NextEntryOffset;
        if (Offset >= sizeof(Output))
            break;
    }
    return 0;
}

LONG
LxNtWriteLxAttributes(
    _In_ HANDLE Handle,
    _In_ ULONG Mode,
    _In_ ULONG Uid,
    _In_ ULONG Gid,
    _In_ ULONG64 Device,
    _In_ BOOLEAN WriteDevice)
{
    static const PCSTR Names[4] = { "$LXUID", "$LXGID", "$LXMOD", "$LXDEV" };
    UCHAR Buffer[160];
    ULONG Length = 0, Index, Count = WriteDevice ? 4 : 3;
    PFILE_FULL_EA_INFORMATION Previous = NULL;
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;

    RtlZeroMemory(Buffer, sizeof(Buffer));
    for (Index = 0; Index < Count; Index++)
    {
        PFILE_FULL_EA_INFORMATION Entry = (PFILE_FULL_EA_INFORMATION)(Buffer + Length);
        ULONG NameLength = (ULONG)strlen(Names[Index]);
        ULONG ValueLength = (Index == 3) ? 8 : 4;
        PUCHAR Value;

        Entry->Flags = 0;
        Entry->EaNameLength = (UCHAR)NameLength;
        Entry->EaValueLength = (USHORT)ValueLength;
        RtlCopyMemory(Entry->EaName, Names[Index], NameLength);
        Value = (PUCHAR)Entry->EaName + NameLength + 1;
        if (Index == 0)
            RtlCopyMemory(Value, &Uid, 4);
        else if (Index == 1)
            RtlCopyMemory(Value, &Gid, 4);
        else if (Index == 2)
            RtlCopyMemory(Value, &Mode, 4);
        else
        {
            ULONG Pair[2] = { (ULONG)(Device >> 32), (ULONG)Device };

            RtlCopyMemory(Value, Pair, 8);
        }

        if (Previous != NULL)
            Previous->NextEntryOffset = (ULONG)((PUCHAR)Entry - (PUCHAR)Previous);
        Previous = Entry;
        Length += (ULONG)LX_ALIGN_UP(FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName) + NameLength + 1 + ValueLength, 4);
    }

    Status = ZwSetEaFile(Handle, &Iosb, Buffer, Length);
    return NT_SUCCESS(Status) ? 0 : -LxStatusToErrno(Status);
}

static
LONG
LxNtSetSpecialAttribute(
    _In_ HANDLE Handle)
{
    FILE_BASIC_INFORMATION Basic;
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;

    RtlZeroMemory(&Basic, sizeof(Basic));
    Basic.FileAttributes = FILE_ATTRIBUTE_SYSTEM;
    Status = ZwSetInformationFile(Handle, &Iosb, &Basic, sizeof(Basic), FileBasicInformation);
    return NT_SUCCESS(Status) ? 0 : -LxStatusToErrno(Status);
}

static
LONG
LxNtCreateDirectory(
    _In_ PLX_CLIENT Client,
    _In_ PCUNICODE_STRING NtPath,
    _In_ ULONG Mode)
{
    HANDLE Handle;
    LONG Error;

    Error = LxNtOpenAs(Client, NtPath, FILE_LIST_DIRECTORY | FILE_WRITE_EA | FILE_READ_EA, FILE_OPEN_IF,
                           FILE_DIRECTORY_FILE, FILE_ATTRIBUTE_NORMAL, &Handle);
    if (Error != 0)
        return Error;
    LxNtWriteLxAttributes(Handle, LX_S_IFDIR | (Mode & 07777), 0, 0, 0, FALSE);
    ZwClose(Handle);
    return 0;
}

static
LONG
LxNtDeleteTreeHandle(
    _In_ PLX_CLIENT Client,
    _In_ HANDLE Directory)
{
    PUCHAR Buffer = LxAllocPaged(LX_IO_CHUNK);
    BOOLEAN Restart = TRUE;

    if (Buffer == NULL)
        return -LX_ENOMEM;

    for (;;)
    {
        IO_STATUS_BLOCK Iosb;
        PFILE_DIRECTORY_INFORMATION Entry;
        NTSTATUS Status;
        ULONG Offset = 0;

        Status = ZwQueryDirectoryFile(Directory, NULL, NULL, NULL, &Iosb, Buffer, LX_IO_CHUNK,
                                      FileDirectoryInformation, FALSE, NULL, Restart);
        Restart = FALSE;
        if (!NT_SUCCESS(Status))
            break;

        for (;;)
        {
            UNICODE_STRING Name;
            HANDLE Child;

            Entry = (PFILE_DIRECTORY_INFORMATION)(Buffer + Offset);
            Name.Buffer = Entry->FileName;
            Name.Length = Name.MaximumLength = (USHORT)Entry->FileNameLength;
            if (!((Name.Length == 2) && (Name.Buffer[0] == L'.')) &&
                !((Name.Length == 4) && (Name.Buffer[0] == L'.') && (Name.Buffer[1] == L'.')))
            {
                if (NT_SUCCESS(LxNtCreate(Client, Directory, &Name, DELETE | FILE_LIST_DIRECTORY | FILE_WRITE_ATTRIBUTES,
                                          FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT, 0, LX_NT_SHARE, &Child)))
                {
                    FILE_DISPOSITION_INFORMATION Disposition = { TRUE };
                    FILE_BASIC_INFORMATION Basic;

                    if ((Entry->FileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == FILE_ATTRIBUTE_DIRECTORY)
                        LxNtDeleteTreeHandle(Client, Child);
                    RtlZeroMemory(&Basic, sizeof(Basic));
                    Basic.FileAttributes = FILE_ATTRIBUTE_NORMAL;
                    ZwSetInformationFile(Child, &Iosb, &Basic, sizeof(Basic), FileBasicInformation);
                    ZwSetInformationFile(Child, &Iosb, &Disposition, sizeof(Disposition), FileDispositionInformation);
                    ZwClose(Child);
                }
            }
            if (Entry->NextEntryOffset == 0)
                break;
            Offset += Entry->NextEntryOffset;
        }
    }

    LxFreePaged(Buffer);
    return 0;
}

static
LONG
LxNtDeleteTree(
    _In_ PLX_CLIENT Client,
    _In_ PCUNICODE_STRING NtPath)
{
    FILE_DISPOSITION_INFORMATION Disposition = { TRUE };
    IO_STATUS_BLOCK Iosb;
    HANDLE Handle;
    LONG Error;

    Error = LxNtOpenAs(Client, NtPath, DELETE | FILE_LIST_DIRECTORY, FILE_OPEN, FILE_DIRECTORY_FILE, 0, &Handle);
    if (Error != 0)
        return Error;
    LxNtDeleteTreeHandle(Client, Handle);
    ZwSetInformationFile(Handle, &Iosb, &Disposition, sizeof(Disposition), FileDispositionInformation);
    ZwClose(Handle);
    return 0;
}

static
LONG
LxNtCreateNode(
    _In_ PCUNICODE_STRING NtPath,
    _In_ ULONG Mode,
    _In_ ULONG Uid,
    _In_ ULONG Gid,
    _In_ ULONG64 Device,
    _In_opt_ PCSTR LinkTarget)
{
    IO_STATUS_BLOCK Iosb;
    HANDLE Handle;
    LONG Error;

    Error = LxNtOpenHandle(NtPath, FILE_GENERIC_WRITE | FILE_READ_EA, FILE_CREATE, FILE_NON_DIRECTORY_FILE,
                           FILE_ATTRIBUTE_NORMAL, &Handle);
    if (Error != 0)
        return Error;

    Error = LxNtWriteLxAttributes(Handle, Mode, Uid, Gid, Device,
                                  ((Mode & LX_S_IFMT) == LX_S_IFCHR) || ((Mode & LX_S_IFMT) == 0060000));
    if ((Error == 0) && (LinkTarget != NULL))
    {
        NTSTATUS Status = ZwWriteFile(Handle, NULL, NULL, NULL, &Iosb, (PVOID)LinkTarget,
                                      (ULONG)strlen(LinkTarget), NULL, NULL);
        if (!NT_SUCCESS(Status))
            Error = -LxStatusToErrno(Status);
    }
    if ((Error == 0) && ((Mode & LX_S_IFMT) != LX_S_IFREG))
        Error = LxNtSetSpecialAttribute(Handle);
    if (Error != 0)
    {
        FILE_DISPOSITION_INFORMATION Disposition = { TRUE };

        ZwSetInformationFile(Handle, &Iosb, &Disposition, sizeof(Disposition), FileDispositionInformation);
    }
    ZwClose(Handle);
    return Error;
}

static
BOOLEAN
LxMountIsBelow(
    _In_ PLX_MOUNT Mount,
    _In_ PLX_MOUNT Ancestor);

static
VOID
LxMountPropagate(
    _In_ PLX_MOUNT Mount);

static
VOID
LxMountPropagateUnmountLocked(
    _In_ PLX_INSTANCE Instance,
    _In_ PLX_MOUNT Mount);

static
VOID
LxVfsNewOwner(
    _In_ PLX_PROCESS Process,
    _In_ PCSTR Path,
    _Inout_ PULONG Mode,
    _Out_ PULONG Uid,
    _Out_ PULONG Gid);

static
VOID
LxMountSweepTmpfs(
    _In_ PLX_INSTANCE Instance);

static
VOID
LxMountInsert(
    _In_ PLX_NS Ns,
    _Inout_ PLX_MOUNT Mount,
    _In_ BOOLEAN KeepDev)
{
    PLX_INSTANCE Instance = Ns->Instance;

    Mount->Instance = Instance;
    Mount->Ns = Ns;
    ExAcquireFastMutex(&Instance->Lock);
    Mount->Id = Instance->NextMountId++;
    Mount->Parent = LxMountFindLocked(Ns, Mount->Target, NULL);
    Mount->ParentId = (Mount->Parent != NULL) ? Mount->Parent->Id : 1;
    if (!KeepDev)
        Mount->Dev = (Mount->Id == 20) ? 0x820 : (0x10 + Mount->Id);
    InsertTailList(&Ns->Mnt.Mounts, &Mount->Link);
    InsertTailList(&Instance->AllMounts, &Mount->InstanceLink);
    ExReleaseFastMutex(&Instance->Lock);
    LxEventSourceSignal(&Ns->Mnt.Events);
    LxVcacheInvalidate();
}

typedef struct _LX_NT_WATCH
{
    LIST_ENTRY Link;
    PKTHREAD Thread;
    PLX_CLIENT Client;
    KEVENT Stop;
    UNICODE_STRING Root;
    ULONG Buffer[256];
} LX_NT_WATCH, *PLX_NT_WATCH;

static KSTART_ROUTINE LxNtWatchThread;

static
VOID
NTAPI
LxNtWatchThread(
    _In_ PVOID Context)
{
    PLX_NT_WATCH Watch = Context;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Iosb, CancelIosb;
    HANDLE Handle, EventHandle;
    PKEVENT Changed;
    PVOID Objects[2];
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Status = LxNtCreate(Watch->Client, NULL, &Watch->Root, FILE_LIST_DIRECTORY, FILE_OPEN, FILE_DIRECTORY_FILE, 0,
                        LX_NT_SHARE, &Handle);
    if (!NT_SUCCESS(Status))
        PsTerminateSystemThread(Status);
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateEvent(&EventHandle, EVENT_ALL_ACCESS, &Attributes, SynchronizationEvent, FALSE);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(Handle);
        PsTerminateSystemThread(Status);
    }
    Status = ObReferenceObjectByHandle(EventHandle, EVENT_ALL_ACCESS, *ExEventObjectType, KernelMode,
                                       (PVOID *)&Changed, NULL);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(EventHandle);
        ZwClose(Handle);
        PsTerminateSystemThread(Status);
    }

    Objects[0] = &Watch->Stop;
    Objects[1] = Changed;
    for (;;)
    {
        Status = ZwNotifyChangeDirectoryFile(Handle, EventHandle, NULL, NULL, &Iosb, Watch->Buffer, sizeof(Watch->Buffer),
                                             FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME, TRUE);
        if (!NT_SUCCESS(Status))
            break;
        Status = KeWaitForMultipleObjects(RTL_NUMBER_OF(Objects), Objects, WaitAny, Executive, KernelMode, FALSE, NULL, NULL);
        if (Status == STATUS_WAIT_0)
        {
            ZwCancelIoFile(Handle, &CancelIosb);
            KeWaitForSingleObject(Changed, Executive, KernelMode, FALSE, NULL);
            break;
        }
        ASSERT(Status == STATUS_WAIT_1);
        LxVcacheInvalidate();
        if (!NT_SUCCESS(Iosb.Status))
            break;
    }
    ObDereferenceObject(Changed);
    ZwClose(EventHandle);
    ZwClose(Handle);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
VOID
LxNtWatchStart(
    _In_ PLX_INSTANCE Instance,
    _In_ PCUNICODE_STRING Root)
{
    OBJECT_ATTRIBUTES Attributes;
    PLX_NT_WATCH Watch;
    HANDLE Thread;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Watch = LxAlloc(sizeof(*Watch));
    if (Watch == NULL)
        return;
    Watch->Client = Instance->Client;
    Watch->Root.Buffer = LxAlloc(Root->Length + sizeof(WCHAR));
    if (Watch->Root.Buffer == NULL)
    {
        LxFree(Watch);
        return;
    }
    RtlCopyMemory(Watch->Root.Buffer, Root->Buffer, Root->Length);
    Watch->Root.Length = Root->Length;
    Watch->Root.MaximumLength = Root->Length + sizeof(WCHAR);
    KeInitializeEvent(&Watch->Stop, NotificationEvent, FALSE);

    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = PsCreateSystemThread(&Thread, THREAD_ALL_ACCESS, &Attributes, NULL, NULL, LxNtWatchThread, Watch);
    if (NT_SUCCESS(Status))
    {
        Status = ObReferenceObjectByHandle(Thread, SYNCHRONIZE, *PsThreadType, KernelMode, (PVOID *)&Watch->Thread, NULL);
        if (!NT_SUCCESS(Status))
        {
            KeSetEvent(&Watch->Stop, IO_NO_INCREMENT, FALSE);
            ZwWaitForSingleObject(Thread, FALSE, NULL);
        }
        ZwClose(Thread);
    }
    if (!NT_SUCCESS(Status))
    {
        /* FIXME: without a watch, names changed outside the subsystem stay cached until the next local change */
        LxFree(Watch->Root.Buffer);
        LxFree(Watch);
        return;
    }

    ExAcquireFastMutex(&Instance->Lock);
    InsertTailList(&Instance->NtWatches, &Watch->Link);
    ExReleaseFastMutex(&Instance->Lock);
}

static
VOID
LxNtWatchStopAll(
    _In_ PLX_INSTANCE Instance)
{
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(Instance->RefCount == 0);
    while (!IsListEmpty(&Instance->NtWatches))
    {
        PLX_NT_WATCH Watch = CONTAINING_RECORD(RemoveHeadList(&Instance->NtWatches), LX_NT_WATCH, Link);

        ASSERT(Watch->Thread != NULL);
        KeSetEvent(&Watch->Stop, IO_NO_INCREMENT, FALSE);
        KeWaitForSingleObject(Watch->Thread, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(Watch->Thread);
        LxFree(Watch->Root.Buffer);
        LxFree(Watch);
    }
}

static
LONG
LxInstanceMountNt(
    _In_ PLX_NS Ns,
    _In_ PCSTR Target,
    _In_ PCSTR Source,
    _In_ PCSTR FsType,
    _In_ ULONG Flags,
    _In_ PCUNICODE_STRING NtRoot,
    _In_ BOOLEAN Drive,
    _In_ ULONG64 Magic,
    _Out_opt_ PLX_MOUNT *Out)
{
    PLX_MOUNT Mount = LxAlloc(sizeof(*Mount));

    if (Mount == NULL)
        return -LX_ENOMEM;

    Mount->Kind = LxFsNt;
    Mount->Drive = Drive;
    Mount->Target = LxStrDup(Target);
    Mount->Source = LxStrDup(Source);
    Mount->FsType = LxStrDup(FsType);
    Mount->Root = LxStrDup("/");
    Mount->Flags = Flags;
    Mount->Magic = Magic;
    Mount->NtRoot.MaximumLength = NtRoot->Length + sizeof(WCHAR);
    Mount->NtRoot.Buffer = LxAlloc(Mount->NtRoot.MaximumLength);
    if ((Mount->Target == NULL) || (Mount->Source == NULL) || (Mount->FsType == NULL) ||
        (Mount->Root == NULL) || (Mount->NtRoot.Buffer == NULL))
    {
        LxFree(Mount->Target);
        LxFree(Mount->Source);
        LxFree(Mount->FsType);
        LxFree(Mount->Root);
        LxFree(Mount->NtRoot.Buffer);
        LxFree(Mount);
        return -LX_ENOMEM;
    }
    RtlCopyMemory(Mount->NtRoot.Buffer, NtRoot->Buffer, NtRoot->Length);
    Mount->NtRoot.Length = NtRoot->Length;

    LxMountInsert(Ns, Mount, FALSE);
    if (!Drive)
        LxNtWatchStart(Ns->Instance, &Mount->NtRoot);
    if (Out != NULL)
        *Out = Mount;
    return 0;
}

static
PLX_MOUNT
LxMountAllocate(
    _In_ PCSTR Target,
    _In_ PCSTR Source,
    _In_ PCSTR FsType,
    _In_ ULONG Flags,
    _In_ LX_FS_KIND Kind,
    _In_ ULONG64 Magic)
{
    PLX_MOUNT Mount = LxAlloc(sizeof(*Mount));

    if (Mount == NULL)
        return NULL;

    Mount->Kind = Kind;
    Mount->Target = LxStrDup(Target);
    Mount->Source = LxStrDup(Source);
    Mount->FsType = LxStrDup(FsType);
    Mount->Root = LxStrDup("/");
    Mount->Flags = Flags;
    Mount->Magic = Magic;
    if ((Mount->Target == NULL) || (Mount->Source == NULL) || (Mount->FsType == NULL) || (Mount->Root == NULL))
    {
        LxFree(Mount->Target);
        LxFree(Mount->Source);
        LxFree(Mount->FsType);
        LxFree(Mount->Root);
        LxFree(Mount);
        return NULL;
    }
    return Mount;
}

static
LONG
LxInstanceMountSynthetic(
    _In_ PLX_NS Ns,
    _In_ PCSTR Target,
    _In_ PCSTR Source,
    _In_ PCSTR FsType,
    _In_ ULONG Flags,
    _In_ LX_FS_KIND Kind,
    _In_ ULONG64 Magic,
    _Out_opt_ PLX_MOUNT *Out)
{
    PLX_MOUNT Mount = LxMountAllocate(Target, Source, FsType, Flags, Kind, Magic);

    if (Mount == NULL)
        return -LX_ENOMEM;

    LxMountInsert(Ns, Mount, FALSE);
    if (Out != NULL)
        *Out = Mount;
    return 0;
}

static
LONG
LxInstanceMountDevpts(
    _In_opt_ PLX_PROCESS Process,
    _In_ PLX_NS Ns,
    _In_ PCSTR Target,
    _In_ PCSTR Source,
    _In_ ULONG Flags,
    _In_opt_ PCSTR Data,
    _Out_ PLX_MOUNT *Out)
{
    PLX_DEVPTS Devpts;
    LONG Error;

    *Out = NULL;
    Error = LxDevptsCreate(Process, Ns->Instance, Data, &Devpts);
    if (Error != 0)
        return Error;
    Error = LxInstanceMountSynthetic(Ns, Target, Source, "devpts", Flags, LxFsDevpts, LX_MAGIC_DEVPTS, Out);
    if (Error == 0)
        (*Out)->Devpts = Devpts;
    return Error;
}

static
LONG
LxInstanceTmpfs(
    _In_ PLX_NS Ns,
    _In_ PCSTR Target,
    _In_ PCSTR FsType,
    _In_ ULONG Flags,
    _In_ ULONG Mode,
    _Out_opt_ PLX_MOUNT *Out)
{
    ULONG64 Magic = (strcmp(FsType, "bpf") == 0) ? LX_MAGIC_BPF : LX_MAGIC_TMPFS;
    PLX_MOUNT Mount = LxMountAllocate(Target, FsType, FsType, Flags, LxFsTmpfs, Magic);

    if (Mount == NULL)
        return -LX_ENOMEM;
    Mount->Tmpfs = LxTmpfsCreate(Mode);
    if (Mount->Tmpfs == NULL)
    {
        LxFree(Mount->Target);
        LxFree(Mount->Source);
        LxFree(Mount->FsType);
        LxFree(Mount->Root);
        LxFree(Mount);
        return -LX_ENOMEM;
    }

    LxMountInsert(Ns, Mount, FALSE);
    if (Out != NULL)
        *Out = Mount;
    return 0;
}

static
LONG
LxInstanceSquashfs(
    _In_ PLX_PROCESS Process,
    _In_ PLX_NS Ns,
    _In_ PCSTR Target,
    _In_ PCSTR Source,
    _In_ ULONG Flags,
    _Out_ PLX_MOUNT *Out)
{
    PLX_SQUASHFS Squash;
    PLX_MOUNT Mount;
    LONG Error;

    *Out = NULL;
    Error = LxSquashfsOpen(Process, Source, &Squash);
    if (Error != 0)
        return Error;
    Mount = LxMountAllocate(Target, Source, "squashfs", Flags | LX_MS_RDONLY, LxFsTmpfs, LX_MAGIC_SQUASHFS);
    Error = (Mount != NULL) ? LxTmpfsCreateSquashfs(Squash, &Mount->Tmpfs) : -LX_ENOMEM;
    if (Error != 0)
    {
        LxSquashfsClose(Squash);
        if (Mount != NULL)
        {
            LxFree(Mount->Target);
            LxFree(Mount->Source);
            LxFree(Mount->FsType);
            LxFree(Mount->Root);
            LxFree(Mount);
        }
        return Error;
    }
    LxMountInsert(Ns, Mount, FALSE);
    *Out = Mount;
    return 0;
}

static
VOID
LxPopulateDev(
    _In_ PLX_MOUNT Dev)
{
    static const struct
    {
        PCSTR Name;
        ULONG Mode;
        ULONG Major;
        ULONG Minor;
        PCSTR Link;
    } Nodes[] =
    {
        { "null", LX_S_IFCHR | 0666, 1, 3, NULL },
        { "zero", LX_S_IFCHR | 0666, 1, 5, NULL },
        { "full", LX_S_IFCHR | 0666, 1, 7, NULL },
        { "random", LX_S_IFCHR | 0666, 1, 8, NULL },
        { "urandom", LX_S_IFCHR | 0666, 1, 9, NULL },
        { "kmsg", LX_S_IFCHR | 0644, 1, 11, NULL },
        { "tty", LX_S_IFCHR | 0666, 5, 0, NULL },
        { "console", LX_S_IFCHR | 0600, 5, 1, NULL },
        { "ptmx", LX_S_IFCHR | 0666, 5, 2, NULL },
        { "lxwin", LX_S_IFCHR | 0666, LX_WIN_DEVICE_MAJOR, LX_WIN_DEVICE_MINOR, NULL },
        { "loop-control", LX_S_IFCHR | 0600, 10, LX_LOOP_CONTROL_MINOR, NULL },
        { "loop0", LX_S_IFBLK | 0660, LX_LOOP_MAJOR, 0, NULL },
        { "loop1", LX_S_IFBLK | 0660, LX_LOOP_MAJOR, 1, NULL },
        { "loop2", LX_S_IFBLK | 0660, LX_LOOP_MAJOR, 2, NULL },
        { "loop3", LX_S_IFBLK | 0660, LX_LOOP_MAJOR, 3, NULL },
        { "loop4", LX_S_IFBLK | 0660, LX_LOOP_MAJOR, 4, NULL },
        { "loop5", LX_S_IFBLK | 0660, LX_LOOP_MAJOR, 5, NULL },
        { "loop6", LX_S_IFBLK | 0660, LX_LOOP_MAJOR, 6, NULL },
        { "loop7", LX_S_IFBLK | 0660, LX_LOOP_MAJOR, 7, NULL },
        { "fd", LX_S_IFLNK | 0777, 0, 0, "/proc/self/fd" },
        { "stdin", LX_S_IFLNK | 0777, 0, 0, "/proc/self/fd/0" },
        { "stdout", LX_S_IFLNK | 0777, 0, 0, "/proc/self/fd/1" },
        { "stderr", LX_S_IFLNK | 0777, 0, 0, "/proc/self/fd/2" },
        { "core", LX_S_IFLNK | 0777, 0, 0, "/proc/kcore" },
    };
    static const PCSTR Directories[] = { "pts", "shm", "mqueue", "hugepages" };
    ULONG Index, UsbNodes[256], UsbCount;

    for (Index = 0; Index < RTL_NUMBER_OF(Nodes); Index++)
    {
        LxTmpfsCreateNode(Dev, Nodes[Index].Name, Nodes[Index].Mode, 0, 0,
                          ((ULONG64)Nodes[Index].Major << 32) | Nodes[Index].Minor, Nodes[Index].Link, NULL);
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Directories); Index++)
        LxTmpfsCreateNode(Dev, Directories[Index], LX_S_IFDIR | ((Index == 1) ? 01777 : 0755), 0, 0, 0, NULL, NULL);
    LxTmpfsCreateNode(Dev, "dri", LX_S_IFDIR | 0755, 0, 0, 0, NULL, NULL);
    LxTmpfsCreateNode(Dev, "dri/card0", LX_S_IFCHR | 0666, 0, 0, (ULONG64)LX_DRM_MAJOR << 32, NULL, NULL);
    LxTmpfsCreateNode(Dev, "dri/renderD128", LX_S_IFCHR | 0666, 0, 0, ((ULONG64)LX_DRM_MAJOR << 32) | 128, NULL, NULL);

    UsbCount = LxSysDevUsbNodes(UsbNodes, RTL_NUMBER_OF(UsbNodes));
    for (Index = 0; Index < UsbCount; Index++)
    {
        ULONG Bus = UsbNodes[Index] >> 16, Devnum = UsbNodes[Index] & 0xFFFF;
        CHAR Name[24];

        if (Index == 0)
        {
            LxTmpfsCreateNode(Dev, "bus", LX_S_IFDIR | 0755, 0, 0, 0, NULL, NULL);
            LxTmpfsCreateNode(Dev, "bus/usb", LX_S_IFDIR | 0755, 0, 0, 0, NULL, NULL);
        }
        RtlStringCbPrintfA(Name, sizeof(Name), "bus/usb/%03lu", Bus);
        LxTmpfsCreateNode(Dev, Name, LX_S_IFDIR | 0755, 0, 0, 0, NULL, NULL);
        RtlStringCbPrintfA(Name, sizeof(Name), "bus/usb/%03lu/%03lu", Bus, Devnum);
        LxTmpfsCreateNode(Dev, Name, LX_S_IFCHR | 0664, 0, 0,
                          ((ULONG64)LX_USB_DEVICE_MAJOR << 32) | ((Bus - 1) * 128 + (Devnum - 1)), NULL, NULL);
    }
}

PLX_INSTANCE
LxInstanceCreate(
    _In_ PCUNICODE_STRING RootNt,
    _In_ BOOLEAN Boot,
    _In_ PLX_CLIENT Client)
{
    static const WCHAR TmpSuffix[] = L".lxtmp";
    PLX_INSTANCE Instance;
    PLX_MOUNT Dev, Pts;
    UCHAR Random[16];
    ULONG Index;
    PLX_NS Ns;

    Instance = LxAlloc(sizeof(*Instance));
    if (Instance == NULL)
        return NULL;

    Instance->RefCount = 1;
    ExInitializeFastMutex(&Instance->Lock);
    InitializeListHead(&Instance->AllMounts);
    InitializeListHead(&Instance->DevptsList);
    InitializeListHead(&Instance->Loops);
    InitializeListHead(&Instance->NtWatches);
    Instance->NextMountId = 20;
    Instance->NextPid = 1;
    Instance->Booted = Boot;
    Instance->BootTime = (LONG64)KeQueryInterruptTime();

    Instance->RootNt.MaximumLength = RootNt->Length + sizeof(WCHAR);
    Instance->RootNt.Buffer = LxAlloc(Instance->RootNt.MaximumLength);
    Instance->TmpNt.MaximumLength = RootNt->Length + sizeof(TmpSuffix) + 16 * sizeof(WCHAR);
    Instance->TmpNt.Buffer = LxAlloc(Instance->TmpNt.MaximumLength);
    Instance->RootCgroup = LxCgroupCreateRoot();
    LxDevptsCreate(NULL, Instance, NULL, &Instance->Devpts);
    KeInitializeEvent(&Instance->InitExited, NotificationEvent, FALSE);
    if (Instance->RootCgroup != NULL)
        Instance->RootCgroup->Instance = Instance;
    for (Index = 0; Index < LxNsCount; Index++)
        Instance->RootNs[Index] = LxNsCreate(Instance, (LX_NS_KIND)Index, NULL, NULL);
    for (Index = 0; Index < LxNsCount; Index++)
    {
        if (Instance->RootNs[Index] == NULL)
            break;
    }
    if ((Instance->RootNt.Buffer == NULL) || (Instance->TmpNt.Buffer == NULL) || (Instance->RootCgroup == NULL) ||
        (Instance->Devpts == NULL) || (Index != LxNsCount))
    {
        for (Index = 0; Index < LxNsCount; Index++)
        {
            if (Instance->RootNs[Index] != NULL)
                LxNsDereference(Instance->RootNs[Index]);
        }
        LxFree(Instance->RootNt.Buffer);
        LxFree(Instance->TmpNt.Buffer);
        if (Instance->RootCgroup != NULL)
            LxCgroupFreeTree(Instance->RootCgroup);
        LxDevptsFreeAll(Instance);
        LxFree(Instance);
        return NULL;
    }
    LxClientReference(Client);
    Instance->Client = Client;
    Instance->RootNs[LxNsCgroup]->Cgroup.Root = Instance->RootCgroup;
    LxUnicodeAppend(&Instance->RootNt, RootNt->Buffer, RootNt->Length);
    LxUnicodeAppend(&Instance->TmpNt, RootNt->Buffer, RootNt->Length);
    LxUnicodeAppend(&Instance->TmpNt, TmpSuffix, sizeof(TmpSuffix) - sizeof(WCHAR));

    if (NT_SUCCESS(LxFillRandom(Random, sizeof(Random))))
    {
        static const CHAR Hex[] = "0123456789abcdef";
        ULONG Out = 0;

        Random[6] = (Random[6] & 0x0F) | 0x40;
        Random[8] = (Random[8] & 0x3F) | 0x80;
        for (Index = 0; Index < 16; Index++)
        {
            if ((Index == 4) || (Index == 6) || (Index == 8) || (Index == 10))
                Instance->BootId[Out++] = '-';
            Instance->BootId[Out++] = Hex[Random[Index] >> 4];
            Instance->BootId[Out++] = Hex[Random[Index] & 15];
        }
        Instance->BootId[Out] = '\0';
    }

    {
        PLX_INSTANCE Other = LxInstanceFind(RootNt);
        WCHAR Id[16];

        if (Other != NULL)
            LxInstanceDereference(Other);
        else
            LxNtDeleteTree(Instance->Client, &Instance->TmpNt);
        LxNtCreateDirectory(Instance->Client, &Instance->TmpNt, 0755);
        RtlStringCbPrintfW(Id, sizeof(Id), L"\\%lu", (ULONG)InterlockedIncrement(&LxInstanceCounter));
        LxUnicodeAppend(&Instance->TmpNt, Id, (ULONG)(wcslen(Id) * sizeof(WCHAR)));
        LxNtCreateDirectory(Instance->Client, &Instance->TmpNt, 0755);
    }

    Ns = Instance->RootNs[LxNsMnt];
    LxInstanceMountNt(Ns, "/", "/dev/root", "lxfs", 0, &Instance->RootNt, FALSE, LX_MAGIC_NTFS, NULL);
    LxInstanceMountSynthetic(Ns, "/proc", "proc", "proc", LX_MS_NOSUID | LX_MS_NODEV | LX_MS_NOEXEC,
                             LxFsProc, LX_MAGIC_PROC, NULL);
    LxInstanceMountSynthetic(Ns, "/sys", "sysfs", "sysfs", LX_MS_NOSUID | LX_MS_NODEV | LX_MS_NOEXEC,
                             LxFsSys, LX_MAGIC_SYSFS, NULL);
    LxInstanceMountSynthetic(Ns, "/sys/fs/cgroup", "cgroup2", "cgroup2",
                             LX_MS_NOSUID | LX_MS_NODEV | LX_MS_NOEXEC, LxFsCgroup, LX_MAGIC_CGROUP2, NULL);
    if (LxInstanceTmpfs(Ns, "/dev", "devtmpfs", LX_MS_NOSUID, 0755, &Dev) == 0)
        LxPopulateDev(Dev);
    Instance->Devpts->Mode = 0620;
    Instance->Devpts->Gid = 5;
    Instance->Devpts->GidSet = TRUE;
    if (LxInstanceMountSynthetic(Ns, "/dev/pts", "devpts", "devpts", LX_MS_NOSUID | LX_MS_NOEXEC,
                                 LxFsDevpts, LX_MAGIC_DEVPTS, &Pts) == 0)
    {
        Pts->Devpts = Instance->Devpts;
    }
    LxInstanceTmpfs(Ns, "/dev/shm", "tmpfs", LX_MS_NOSUID | LX_MS_NODEV, 01777, NULL);
    LxInstanceTmpfs(Ns, "/run", "tmpfs", LX_MS_NOSUID | LX_MS_NODEV, 0755, NULL);

    ExAcquireFastMutex(&LxInstanceListLock);
    InsertTailList(&LxInstanceList, &Instance->Link);
    ExReleaseFastMutex(&LxInstanceListLock);
    return Instance;
}

PLX_INSTANCE
LxInstanceFind(
    _In_ PCUNICODE_STRING RootNt)
{
    PLIST_ENTRY Entry;
    PLX_INSTANCE Found = NULL;

    ExAcquireFastMutex(&LxInstanceListLock);
    for (Entry = LxInstanceList.Flink; Entry != &LxInstanceList; Entry = Entry->Flink)
    {
        PLX_INSTANCE Instance = CONTAINING_RECORD(Entry, LX_INSTANCE, Link);

        if (RtlEqualUnicodeString(&Instance->RootNt, RootNt, TRUE))
        {
            LxInstanceReference(Instance);
            Found = Instance;
            break;
        }
    }
    ExReleaseFastMutex(&LxInstanceListLock);
    return Found;
}

VOID
LxInstanceReference(
    _In_ PLX_INSTANCE Instance)
{
    InterlockedIncrement(&Instance->RefCount);
}

VOID
LxInstanceDereference(
    _In_ PLX_INSTANCE Instance)
{
    if (InterlockedDecrement(&Instance->RefCount) != 0)
        return;

    ExAcquireFastMutex(&LxInstanceListLock);
    RemoveEntryList(&Instance->Link);
    ExReleaseFastMutex(&LxInstanceListLock);

    LxNtWatchStopAll(Instance);
    while (!IsListEmpty(&Instance->AllMounts))
    {
        PLX_MOUNT Mount = CONTAINING_RECORD(RemoveHeadList(&Instance->AllMounts), LX_MOUNT, InstanceLink);

        if (!IsListEmpty(&Mount->Link))
            RemoveEntryList(&Mount->Link);
        if (Mount->PidNs != NULL)
            LxNsDereference(Mount->PidNs);
        if (Mount->NsFile != NULL)
        {
            if (Mount->Kind == LxFsMqueue)
                InterlockedDecrement(&Mount->NsFile->PassiveRefs);
            LxNsDereference(Mount->NsFile);
        }
        if (Mount->Tmpfs != NULL)
            LxTmpfsMountDereference(Mount->Tmpfs);
        if (Mount->NtRootHandle != NULL)
            ZwClose(Mount->NtRootHandle);
        LxFree(Mount->Target);
        LxFree(Mount->Source);
        LxFree(Mount->FsType);
        LxFree(Mount->Root);
        LxFree(Mount->Alias);
        LxFree(Mount->NtRoot.Buffer);
        LxFree(Mount);
    }
    LxLoopFreeAll(Instance);
    LxNsInstanceShutdown(Instance);
    LxVcachePurgeInstance(Instance);
    if (Instance->Console != NULL)
        LxTtyDereference(Instance->Console);
    LxDevptsFreeAll(Instance);
    LxCgroupFreeTree(Instance->RootCgroup);
    LxNtDeleteTree(Instance->Client, &Instance->TmpNt);
    LxClientRelease(Instance->Client);
    LxFree(Instance->RootNt.Buffer);
    LxFree(Instance->TmpNt.Buffer);
    LxFree(Instance);
}

BOOLEAN
LxInstancePidInUse(
    _In_ PLX_INSTANCE Instance,
    _In_ ULONG Pid)
{
    PLX_PROCESS Existing = LxProcessLookup(Instance, Pid);
    PLX_PROCESS Owner = NULL;

    if (Existing != NULL)
    {
        LxProcessDereference(Existing);
        return TRUE;
    }
    LxThreadLookupReferenced(Instance, Pid, &Owner);
    if (Owner != NULL)
    {
        LxProcessDereference(Owner);
        return TRUE;
    }
    return FALSE;
}

ULONG
LxInstanceAllocatePid(
    _In_ PLX_INSTANCE Instance)
{
    ULONG Pid;

    for (;;)
    {
        PLX_PROCESS Existing;
        PLX_PROCESS Owner = NULL;
        PLX_THREAD Thread;

        ExAcquireFastMutex(&Instance->Lock);
        Pid = Instance->NextPid++;
        if (Instance->NextPid > 4194304)
            Instance->NextPid = 300;
        ExReleaseFastMutex(&Instance->Lock);

        Existing = LxProcessLookup(Instance, Pid);
        if (Existing != NULL)
        {
            LxProcessDereference(Existing);
            continue;
        }
        Thread = LxThreadLookupReferenced(Instance, Pid, &Owner);
        if (Owner != NULL)
        {
            LxProcessDereference(Owner);
            continue;
        }
        UNREFERENCED_PARAMETER(Thread);
        return Pid;
    }
}

static
SIZE_T
LxMountTargetLength(
    _In_ PLX_MOUNT Mount)
{
    return (strcmp(Mount->Target, "/") == 0) ? 0 : strlen(Mount->Target);
}

/* Whether Path names Prefix or something below it; one pass over the common part, with the prefix's length */
static
BOOLEAN
LxPathBelow(
    _In_ PCSTR Path,
    _In_ PCSTR Prefix,
    _Out_ PSIZE_T Length)
{
    SIZE_T Index = 0;

    *Length = 0;
    while (Prefix[Index] != '\0')
    {
        if (Path[Index] != Prefix[Index])
            return FALSE;
        Index++;
    }
    *Length = Index;
    return (Path[Index] == '\0') || (Path[Index] == '/');
}

static
BOOLEAN
LxMountCovered(
    _In_ PLX_NS Ns,
    _In_ PLX_MOUNT Mount)
{
    PLX_MOUNT Parent = Mount->Parent;
    SIZE_T Length, ParentLength;
    PLIST_ENTRY Entry;

    if (Parent == NULL)
        return FALSE;
    Length = LxMountTargetLength(Mount);
    ParentLength = LxMountTargetLength(Parent);
    for (Entry = Ns->Mnt.Mounts.Flink; Entry != &Ns->Mnt.Mounts; Entry = Entry->Flink)
    {
        PLX_MOUNT Other = CONTAINING_RECORD(Entry, LX_MOUNT, Link);
        SIZE_T OtherLength = 0;

        if ((Other == Mount) || Other->Detached)
            continue;
        if (((Other->Target[0] != '/') || (Other->Target[1] != '\0')) &&
            !LxPathBelow(Mount->Target, Other->Target, &OtherLength))
        {
            continue;
        }
        if ((OtherLength < ParentLength) || (OtherLength > Length))
            continue;
        if (LxMountIsBelow(Other, Parent) && !LxMountIsBelow(Mount, Other))
            return TRUE;
    }
    return FALSE;
}

#define LX_MOUNT_NESTING 16

/* LxMountCovered for a mount whose target leads to a path, given every mount whose target does: only those can
   cover it, because a covering mount's target leads to the covered one's */
static
BOOLEAN
LxMountCoveredAmong(
    _In_ PLX_MOUNT Mount,
    _In_ SIZE_T Length,
    _In_reads_(Count) PLX_MOUNT *Leading,
    _In_reads_(Count) const SIZE_T *LeadingLength,
    _In_ ULONG Count)
{
    PLX_MOUNT Parent = Mount->Parent;
    SIZE_T ParentLength;
    ULONG Index;

    if (Parent == NULL)
        return FALSE;
    ParentLength = LxMountTargetLength(Parent);
    for (Index = 0; Index < Count; Index++)
    {
        PLX_MOUNT Other = Leading[Index];

        if ((Other == Mount) || Other->Detached || (LeadingLength[Index] < ParentLength) || (LeadingLength[Index] > Length))
            continue;
        if (LxMountIsBelow(Other, Parent) && !LxMountIsBelow(Mount, Other))
            return TRUE;
    }
    return FALSE;
}

PLX_MOUNT
LxMountFindLocked(
    _In_ PLX_NS Ns,
    _In_ PCSTR Path,
    _Out_opt_ PCSTR *Relative)
{
    PLX_MOUNT Leading[LX_MOUNT_NESTING], Aliased[LX_MOUNT_NESTING];
    SIZE_T LeadingLength[LX_MOUNT_NESTING];
    ULONG Count = 0, AliasCount = 0;
    BOOLEAN Complete = TRUE;
    PLIST_ENTRY Entry;
    PLX_MOUNT Best = NULL;
    SIZE_T BestLength = 0;

    ASSERT(Ns->Instance->Lock.Owner == KeGetCurrentThread());
    /* One pass picks out the few mounts the path can belong to; most differ from it within two characters */
    for (Entry = Ns->Mnt.Mounts.Flink; Complete && (Entry != &Ns->Mnt.Mounts); Entry = Entry->Flink)
    {
        PLX_MOUNT Mount = CONTAINING_RECORD(Entry, LX_MOUNT, Link);
        BOOLEAN IsRoot = (Mount->Target[0] == '/') && (Mount->Target[1] == '\0');
        SIZE_T Length = 0;

        if (IsRoot ||
            (((Mount->Target[0] == '\0') ||
              ((Mount->Target[0] == Path[0]) && ((Mount->Target[1] == '\0') || (Mount->Target[1] == Path[1])))) &&
             LxPathBelow(Path, Mount->Target, &Length)))
        {
            if (Count == LX_MOUNT_NESTING)
            {
                Complete = FALSE;
            }
            else
            {
                Leading[Count] = Mount;
                LeadingLength[Count] = Length;
                Count++;
            }
        }
        else if (Mount->Alias != NULL)
        {
            if (AliasCount == LX_MOUNT_NESTING)
                Complete = FALSE;
            else
                Aliased[AliasCount++] = Mount;
        }
    }

    if (Complete)
    {
        ULONG Lead = 0, Alias = 0;

        /* The choice follows the order of the mount list: a later mount wins a tie */
        for (Entry = Ns->Mnt.Mounts.Flink; (Lead < Count) || (Alias < AliasCount); Entry = Entry->Flink)
        {
            PLX_MOUNT Mount = CONTAINING_RECORD(Entry, LX_MOUNT, Link);
            BOOLEAN IsRoot = FALSE, Match = FALSE;
            SIZE_T Length = 0;

            ASSERT(Entry != &Ns->Mnt.Mounts);
            if ((Lead < Count) && (Leading[Lead] == Mount))
            {
                IsRoot = (Mount->Target[0] == '/') && (Mount->Target[1] == '\0');
                Length = IsRoot ? 1 : LeadingLength[Lead];
                Match = !((Length != 0) && (Length >= BestLength) &&
                          LxMountCoveredAmong(Mount, LeadingLength[Lead], Leading, LeadingLength, Count));
                Lead++;
                if (!Match && (Mount->Alias != NULL))
                    Match = LxPathBelow(Path, Mount->Alias, &Length);
            }
            else if ((Alias < AliasCount) && (Aliased[Alias] == Mount))
            {
                Match = LxPathBelow(Path, Mount->Alias, &Length);
                Alias++;
            }
            else
            {
                continue;
            }
            if (Match && ((Best == NULL) || (Length >= BestLength)))
            {
                Best = Mount;
                BestLength = IsRoot ? 0 : Length;
            }
        }
    }
    else
    {
        for (Entry = Ns->Mnt.Mounts.Flink; Entry != &Ns->Mnt.Mounts; Entry = Entry->Flink)
        {
            PLX_MOUNT Mount = CONTAINING_RECORD(Entry, LX_MOUNT, Link);
            BOOLEAN IsRoot = (Mount->Target[0] == '/') && (Mount->Target[1] == '\0');
            SIZE_T Length = 1;
            BOOLEAN Match;

            if (IsRoot)
                Match = TRUE;
            else
                Match = LxPathBelow(Path, Mount->Target, &Length);
            if (Match && (Length != 0) && (Length >= BestLength) && LxMountCovered(Ns, Mount))
                Match = FALSE;
            if (!Match && (Mount->Alias != NULL))
                Match = LxPathBelow(Path, Mount->Alias, &Length);

            if (Match && ((Best == NULL) || (Length >= BestLength)))
            {
                Best = Mount;
                BestLength = IsRoot ? 0 : Length;
            }
        }
    }

    if ((Best != NULL) && (Relative != NULL))
    {
        PCSTR Rest = Path + BestLength;

        while (*Rest == '/')
            Rest++;
        *Relative = Rest;
    }
    else if (Relative != NULL)
    {
        *Relative = NULL;
    }
    return Best;
}

PLX_MOUNT
LxMountFind(
    _In_ PLX_NS Ns,
    _In_ PCSTR Path,
    _Out_opt_ PCSTR *Relative)
{
    PLX_MOUNT Mount;

    ExAcquireFastMutex(&Ns->Instance->Lock);
    Mount = LxMountFindLocked(Ns, Path, Relative);
    ExReleaseFastMutex(&Ns->Instance->Lock);
    return Mount;
}

static
VOID
LxMountInheritNamespaces(
    _In_ PLX_PROCESS Process,
    _Inout_ PLX_MOUNT Mount)
{
    if (Mount->Kind == LxFsProc)
    {
        Mount->PidNs = Process->PidNs;
        LxNsReference(Mount->PidNs);
    }
    else if (Mount->Kind == LxFsCgroup)
    {
        Mount->CgroupRoot = Process->Ns[LxNsCgroup]->Cgroup.Root;
    }
    else if (Mount->Kind == LxFsMqueue)
    {
        Mount->NsFile = LxProcessNs(Process, LxNsIpc);
        LxNsReference(Mount->NsFile);
        InterlockedIncrement(&Mount->NsFile->PassiveRefs);
    }
}

/* Mounts a volume of the host by its drive: the source is "X:" or "X:\\directory", with either slash */
static
LONG
LxInstanceMountDrive(
    _In_ PLX_NS Ns,
    _In_ PCSTR Target,
    _In_ PCSTR Source,
    _In_ PCSTR FsType,
    _In_ ULONG Flags,
    _Out_ PLX_MOUNT *Mount)
{
    static const WCHAR Prefix[] = L"\\??\\";
    UCHAR Buffer[sizeof(FILE_FS_ATTRIBUTE_INFORMATION) + 32 * sizeof(WCHAR)];
    PFILE_FS_ATTRIBUTE_INFORMATION Attribute = (PFILE_FS_ATTRIBUTE_INFORMATION)Buffer;
    ULONG SourceLength = (ULONG)strlen(Source);
    ULONG64 Magic = LX_MAGIC_NTFS;
    UNICODE_STRING NtRoot, Open;
    IO_STATUS_BLOCK Iosb;
    ULONG Needed = 0, Written = 0, Index;
    HANDLE Handle;
    NTSTATUS Status;
    LONG Error;

    if ((SourceLength < 2) || (Source[1] != ':') ||
        !(((Source[0] >= 'A') && (Source[0] <= 'Z')) || ((Source[0] >= 'a') && (Source[0] <= 'z'))))
    {
        return -LX_ENODEV;
    }
    while ((SourceLength > 2) && ((Source[SourceLength - 1] == '/') || (Source[SourceLength - 1] == '\\')))
        SourceLength--;

    Status = RtlUTF8ToUnicodeN(NULL, 0, &Needed, Source, SourceLength);
    if (!NT_SUCCESS(Status) && (Status != STATUS_SOME_NOT_MAPPED))
        return -LX_EINVAL;
    if (sizeof(Prefix) + Needed > MAXUSHORT)
        return -LX_ENAMETOOLONG;

    NtRoot.MaximumLength = (USHORT)(sizeof(Prefix) + Needed);
    NtRoot.Buffer = LxAllocPaged(NtRoot.MaximumLength);
    if (NtRoot.Buffer == NULL)
        return -LX_ENOMEM;
    RtlCopyMemory(NtRoot.Buffer, Prefix, sizeof(Prefix) - sizeof(WCHAR));
    Status = RtlUTF8ToUnicodeN((PWCHAR)((PUCHAR)NtRoot.Buffer + sizeof(Prefix) - sizeof(WCHAR)), Needed, &Written, Source,
                               SourceLength);
    if (!NT_SUCCESS(Status) && (Status != STATUS_SOME_NOT_MAPPED))
    {
        LxFreePaged(NtRoot.Buffer);
        return -LX_EINVAL;
    }
    NtRoot.Length = (USHORT)(sizeof(Prefix) - sizeof(WCHAR) + Written);
    for (Index = 0; Index < NtRoot.Length / sizeof(WCHAR); Index++)
    {
        if (NtRoot.Buffer[Index] == L'/')
            NtRoot.Buffer[Index] = L'\\';
    }

    /* A bare drive names the device; its root directory takes a separator */
    Open = NtRoot;
    if (SourceLength == 2)
        Open.Length += sizeof(WCHAR);
    NtRoot.Buffer[NtRoot.Length / sizeof(WCHAR)] = L'\\';
    Error = LxNtOpenHandle(&Open, FILE_READ_ATTRIBUTES, FILE_OPEN, FILE_DIRECTORY_FILE, 0, &Handle);
    if (Error != 0)
    {
        LxFreePaged(NtRoot.Buffer);
        return (Error == -LX_ENOENT) ? -LX_ENODEV : Error;
    }

    Status = ZwQueryVolumeInformationFile(Handle, &Iosb, Attribute, sizeof(Buffer), FileFsAttributeInformation);
    ZwClose(Handle);
    if (NT_SUCCESS(Status) && (Attribute->FileSystemNameLength >= 3 * sizeof(WCHAR)))
    {
        if (_wcsnicmp(Attribute->FileSystemName, L"ext", 3) == 0)
            Magic = LX_MAGIC_EXT;
        else if ((Attribute->FileSystemNameLength >= 5 * sizeof(WCHAR)) && (_wcsnicmp(Attribute->FileSystemName, L"btrfs", 5) == 0))
            Magic = LX_MAGIC_BTRFS;
    }

    Error = LxInstanceMountNt(Ns, Target, Source, FsType, Flags, &NtRoot, TRUE, Magic, Mount);
    LxFreePaged(NtRoot.Buffer);
    return Error;
}

LONG
LxMountAdd(
    _In_ PLX_PROCESS Process,
    _In_ PCSTR Target,
    _In_ PCSTR Source,
    _In_ PCSTR FsType,
    _In_ ULONG Flags,
    _In_opt_ PCSTR Data)
{
    PLX_CRED Cred = LxProcessCred(Process);
    PLX_NS Ns = LxProcessNs(Process, LxNsMnt);
    PCSTR Relative;
    PLX_MOUNT Existing, Mount = NULL;
    LONG Error;

    if (!strcmp(FsType, "binfmt_misc") && !strcmp(Target, "/proc/sys/fs/binfmt_misc"))
        return 0;
    Existing = LxMountFind(Ns, Target, &Relative);
    if ((Existing != NULL) && (Relative[0] == '\0') && (strcmp(Existing->FsType, FsType) == 0) &&
        (Existing->Kind != LxFsProc) && (Existing->Kind != LxFsCgroup) && (Existing->Magic != LX_MAGIC_SQUASHFS) &&
        (Ns == Ns->Instance->RootNs[LxNsMnt]))
    {
        return 0;
    }

    if ((strcmp(FsType, "tmpfs") == 0) || (strcmp(FsType, "devtmpfs") == 0) ||
        (strcmp(FsType, "ramfs") == 0) || (strcmp(FsType, "hugetlbfs") == 0) || (strcmp(FsType, "configfs") == 0) ||
        (strcmp(FsType, "fusectl") == 0) || (strcmp(FsType, "tracefs") == 0) || (strcmp(FsType, "debugfs") == 0) ||
        (strcmp(FsType, "securityfs") == 0) || (strcmp(FsType, "pstore") == 0) || (strcmp(FsType, "bpf") == 0) ||
        (strcmp(FsType, "efivarfs") == 0) || (strcmp(FsType, "binfmt_misc") == 0) || (strcmp(FsType, "autofs") == 0))
    {
        LX_TMPFS_OPTIONS Options;
        BOOLEAN Tmpfs = (strcmp(FsType, "tmpfs") == 0);

        if (!Tmpfs && (strcmp(FsType, "ramfs") != 0) && (strcmp(FsType, "binfmt_misc") != 0) &&
            !LxCapable(Process, LX_CAP_SYS_ADMIN))
        {
            return -LX_EPERM;
        }

        RtlZeroMemory(&Options, sizeof(Options));
        Options.Mode = 01777;
        Options.Uid = Cred->Fsuid;
        Options.Gid = Cred->Fsgid;
        Error = Tmpfs ? LxTmpfsParseOptions(Process, Data, &Options) : 0;
        if (Error == 0)
            Error = LxInstanceTmpfs(Ns, Target, FsType, Flags, Options.Mode, &Mount);
        if (Error == 0)
        {
            if (Tmpfs)
                LxTmpfsApplyOptions(Mount->Tmpfs, &Options);
            LxMountPropagate(Mount);
        }
        return Error;
    }
    if (strcmp(FsType, "proc") == 0)
        Error = LxInstanceMountSynthetic(Ns, Target, Source, "proc", Flags, LxFsProc, LX_MAGIC_PROC, &Mount);
    else if (strcmp(FsType, "sysfs") == 0)
        Error = LxInstanceMountSynthetic(Ns, Target, Source, "sysfs", Flags, LxFsSys, LX_MAGIC_SYSFS, &Mount);
    else if (strcmp(FsType, "cgroup2") == 0)
        Error = LxInstanceMountSynthetic(Ns, Target, Source, "cgroup2", Flags, LxFsCgroup, LX_MAGIC_CGROUP2, &Mount);
    else if (strcmp(FsType, "devpts") == 0)
        Error = LxInstanceMountDevpts(Process, Ns, Target, Source, Flags, Data, &Mount);
    else if (strcmp(FsType, "mqueue") == 0)
        Error = LxInstanceMountSynthetic(Ns, Target, Source, "mqueue", Flags, LxFsMqueue, LX_MAGIC_MQUEUE, &Mount);
    else if ((strcmp(FsType, "squashfs") == 0) || (strcmp(FsType, "drvfs") == 0) || (strcmp(FsType, "ext4") == 0) ||
             (strcmp(FsType, "ext3") == 0) || (strcmp(FsType, "ext2") == 0) || (strcmp(FsType, "btrfs") == 0) ||
             (strcmp(FsType, "ntfs") == 0))
    {
        if (!LxCapable(Process, LX_CAP_SYS_ADMIN))
            return -LX_EPERM;
        Error = (FsType[0] == 's') ? LxInstanceSquashfs(Process, Ns, Target, Source, Flags, &Mount) :
                                     LxInstanceMountDrive(Ns, Target, Source, FsType, Flags, &Mount);
    }
    else
        return -LX_ENODEV;
    if (Error == 0)
    {
        LxMountInheritNamespaces(Process, Mount);
        LxMountPropagate(Mount);
    }
    return Error;
}

static
BOOLEAN
LxMountIsBelow(
    _In_ PLX_MOUNT Mount,
    _In_ PLX_MOUNT Ancestor)
{
    PLX_MOUNT Walk;
    ULONG Depth;

    for (Walk = Mount->Parent, Depth = 0; (Walk != NULL) && (Depth < 4096); Walk = Walk->Parent, Depth++)
    {
        if (Walk == Ancestor)
            return TRUE;
    }
    return FALSE;
}

LONG
LxMountUnmount(
    _In_ PLX_NS Ns,
    _In_ PLX_MOUNT Mount,
    _In_ ULONG Flags)
{
    PLX_INSTANCE Instance = Ns->Instance;
    PLIST_ENTRY Entry, Next;
    BOOLEAN Lower = FALSE, Busy = FALSE;

    ExAcquireFastMutex(&Instance->Lock);
    if ((Mount->Ns != Ns) || IsListEmpty(&Mount->Link))
    {
        ExReleaseFastMutex(&Instance->Lock);
        return -LX_EINVAL;
    }
    for (Entry = Ns->Mnt.Mounts.Flink; Entry != &Ns->Mnt.Mounts; Entry = Entry->Flink)
    {
        PLX_MOUNT Other = CONTAINING_RECORD(Entry, LX_MOUNT, Link);

        if (Other == Mount)
            continue;
        if ((strcmp(Other->Target, "/") == 0) && !LxMountIsBelow(Other, Mount))
            Lower = TRUE;
        if (LxMountIsBelow(Other, Mount))
            Busy = TRUE;
    }
    if ((strcmp(Mount->Target, "/") == 0) && !Lower)
    {
        ExReleaseFastMutex(&Instance->Lock);
        return -LX_EINVAL;
    }
    if (Busy && !(Flags & LX_MNT_DETACH))
    {
        ExReleaseFastMutex(&Instance->Lock);
        return -LX_EBUSY;
    }
    LxMountPropagateUnmountLocked(Instance, Mount);
    for (Entry = Ns->Mnt.Mounts.Flink; Entry != &Ns->Mnt.Mounts; Entry = Next)
    {
        PLX_MOUNT Other = CONTAINING_RECORD(Entry, LX_MOUNT, Link);

        Next = Entry->Flink;
        if ((Other != Mount) && LxMountIsBelow(Other, Mount))
        {
            RemoveEntryList(&Other->Link);
            InitializeListHead(&Other->Link);
        }
    }
    RemoveEntryList(&Mount->Link);
    InitializeListHead(&Mount->Link);
    ExReleaseFastMutex(&Instance->Lock);
    LxEventSourceSignal(&Ns->Mnt.Events);
    LxVcacheInvalidate();
    LxMountSweepTmpfs(Instance);
    return 0;
}

static
VOID
LxMountSweepTmpfs(
    _In_ PLX_INSTANCE Instance)
{
    PLX_TMPFS Dead[16];
    ULONG Count = 0, Index;
    PLIST_ENTRY Entry, Other;

    ExAcquireFastMutex(&Instance->Lock);
    for (Entry = Instance->AllMounts.Flink; (Entry != &Instance->AllMounts) && (Count < RTL_NUMBER_OF(Dead));
         Entry = Entry->Flink)
    {
        PLX_MOUNT Mount = CONTAINING_RECORD(Entry, LX_MOUNT, InstanceLink);
        BOOLEAN Live = FALSE, Seen = FALSE;

        if ((Mount->Tmpfs == NULL) || !IsListEmpty(&Mount->Link))
            continue;
        for (Index = 0; Index < Count; Index++)
        {
            if (Dead[Index] == Mount->Tmpfs)
                Seen = TRUE;
        }
        for (Other = Instance->AllMounts.Flink; !Seen && (Other != &Instance->AllMounts); Other = Other->Flink)
        {
            PLX_MOUNT Peer = CONTAINING_RECORD(Other, LX_MOUNT, InstanceLink);

            if ((Peer->Tmpfs == Mount->Tmpfs) && !IsListEmpty(&Peer->Link))
                Live = TRUE;
        }
        if (!Seen && !Live)
        {
            LxTmpfsReference(Mount->Tmpfs);
            Dead[Count++] = Mount->Tmpfs;
        }
    }
    ExReleaseFastMutex(&Instance->Lock);
    for (Index = 0; Index < Count; Index++)
    {
        LxTmpfsPurge(Dead[Index]);
        LxTmpfsDereference(Dead[Index]);
    }
}

static
PSTR
LxMountDetachedTarget(
    _In_ PLX_INSTANCE Instance)
{
    ULONG Id;

    ExAcquireFastMutex(&Instance->Lock);
    Id = ++Instance->NextDetachedId;
    ExReleaseFastMutex(&Instance->Lock);
    return LxStrPrintf("/.lxcore-detached/%lu", Id);
}

static
VOID
LxMountMarkDetached(
    _In_ PLX_INSTANCE Instance,
    _In_ PLX_MOUNT Mount)
{
    ExAcquireFastMutex(&Instance->Lock);
    Mount->Detached = TRUE;
    ExReleaseFastMutex(&Instance->Lock);
}

LONG
LxMountCreateDetached(
    _In_ PLX_PROCESS Process,
    _In_ PCSTR FsType,
    _In_ PCSTR Source,
    _In_ ULONG Flags,
    _In_ ULONG Mode,
    _Out_ PLX_MOUNT *Mount)
{
    PLX_NS Ns = LxProcessNs(Process, LxNsMnt);
    PSTR Target = LxMountDetachedTarget(Ns->Instance);
    LONG Error;

    *Mount = NULL;
    if (Target == NULL)
        return -LX_ENOMEM;
    if (((strcmp(FsType, "devtmpfs") == 0) || (strcmp(FsType, "squashfs") == 0)) &&
        !LxCapable(Process, LX_CAP_SYS_ADMIN))
    {
        LxFree(Target);
        return -LX_EPERM;
    }

    if ((strcmp(FsType, "proc") == 0))
        Error = LxInstanceMountSynthetic(Ns, Target, Source, "proc", Flags, LxFsProc, LX_MAGIC_PROC, Mount);
    else if (strcmp(FsType, "sysfs") == 0)
        Error = LxInstanceMountSynthetic(Ns, Target, Source, "sysfs", Flags, LxFsSys, LX_MAGIC_SYSFS, Mount);
    else if (strcmp(FsType, "cgroup2") == 0)
        Error = LxInstanceMountSynthetic(Ns, Target, Source, "cgroup2", Flags, LxFsCgroup, LX_MAGIC_CGROUP2, Mount);
    else if (strcmp(FsType, "devpts") == 0)
        Error = LxInstanceMountDevpts(Process, Ns, Target, Source, Flags, NULL, Mount);
    else if (strcmp(FsType, "mqueue") == 0)
        Error = LxInstanceMountSynthetic(Ns, Target, Source, "mqueue", Flags, LxFsMqueue, LX_MAGIC_MQUEUE, Mount);
    else if ((strcmp(FsType, "tmpfs") == 0) || (strcmp(FsType, "ramfs") == 0) || (strcmp(FsType, "devtmpfs") == 0))
        Error = LxInstanceTmpfs(Ns, Target, FsType, Flags, Mode, Mount);
    else if (strcmp(FsType, "squashfs") == 0)
        Error = LxInstanceSquashfs(Process, Ns, Target, Source, Flags, Mount);
    else
        Error = -LX_ENODEV;

    if (Error == 0)
    {
        LxMountInheritNamespaces(Process, *Mount);
        LxMountMarkDetached(Ns->Instance, *Mount);
    }
    LxFree(Target);
    return Error;
}

static
LONG
LxMountClone(
    _In_ PLX_NS Ns,
    _In_ PLX_MOUNT Source,
    _In_ PCSTR Target,
    _In_opt_ PCSTR Relative,
    _In_ ULONG Flags,
    _In_ BOOLEAN SetFlags,
    _Out_opt_ PLX_MOUNT *Out)
{
    PLX_MOUNT Mount = LxAlloc(sizeof(*Mount));
    PCSTR SourceRoot = (Source->Root != NULL) ? Source->Root : "/";

    if (Out != NULL)
        *Out = NULL;
    if (Mount == NULL)
        return -LX_ENOMEM;

    Mount->Kind = Source->Kind;
    Mount->Drive = Source->Drive;
    Mount->Target = LxStrDup(Target);
    Mount->Source = LxStrDup(Source->Source);
    Mount->FsType = LxStrDup(Source->FsType);
    if ((Relative == NULL) || (Relative[0] == '\0'))
        Mount->Root = LxStrDup(SourceRoot);
    else
        Mount->Root = LxStrPrintf("%s%s%s", SourceRoot, (strcmp(SourceRoot, "/") == 0) ? "" : "/", Relative);
    Mount->Flags = (SetFlags ? Flags : Source->Flags) | ((Source->Magic == LX_MAGIC_SQUASHFS) ? LX_MS_RDONLY : 0);
    Mount->Magic = Source->Magic;
    Mount->Dev = Source->Dev;
    Mount->CgroupRoot = Source->CgroupRoot;
    Mount->PidNs = Source->PidNs;
    Mount->NsFile = Source->NsFile;
    Mount->Tmpfs = Source->Tmpfs;
    Mount->Devpts = Source->Devpts;
    if (Source->Kind == LxFsNt)
    {
        UNICODE_STRING Root;

        if (LxNtPath(Source, (Relative != NULL) ? Relative : "", &Root) == 0)
        {
            Mount->NtRoot.Buffer = LxAlloc(Root.Length + sizeof(WCHAR));
            if (Mount->NtRoot.Buffer != NULL)
            {
                RtlCopyMemory(Mount->NtRoot.Buffer, Root.Buffer, Root.Length);
                Mount->NtRoot.Length = Root.Length;
                Mount->NtRoot.MaximumLength = Root.Length + sizeof(WCHAR);
                if ((Root.Length >= 2 * sizeof(WCHAR)) &&
                    (Mount->NtRoot.Buffer[Root.Length / sizeof(WCHAR) - 1] == L'\\') &&
                    (Mount->NtRoot.Buffer[Root.Length / sizeof(WCHAR) - 2] != L':'))
                {
                    Mount->NtRoot.Length -= sizeof(WCHAR);
                }
            }
            LxFreePaged(Root.Buffer);
        }
    }
    if ((Mount->Target == NULL) || (Mount->Source == NULL) || (Mount->FsType == NULL) || (Mount->Root == NULL) ||
        ((Source->Kind == LxFsNt) && (Mount->NtRoot.Buffer == NULL)))
    {
        LxFree(Mount->Target);
        LxFree(Mount->Source);
        LxFree(Mount->FsType);
        LxFree(Mount->Root);
        LxFree(Mount->NtRoot.Buffer);
        LxFree(Mount);
        return -LX_ENOMEM;
    }
    if (Mount->PidNs != NULL)
        LxNsReference(Mount->PidNs);
    if (Mount->NsFile != NULL)
    {
        LxNsReference(Mount->NsFile);
        if (Mount->Kind == LxFsMqueue)
            InterlockedIncrement(&Mount->NsFile->PassiveRefs);
    }
    if (Mount->Tmpfs != NULL)
        LxTmpfsMountReference(Mount->Tmpfs);
    Mount->PeerGroup = Source->PeerGroup;
    Mount->MasterGroup = Source->MasterGroup;
    LxMountInsert(Ns, Mount, TRUE);
    if (Out != NULL)
        *Out = Mount;
    return 0;
}

static
BOOLEAN
LxMountLive(
    _In_ PLX_MOUNT Mount)
{
    return !Mount->Detached && !IsListEmpty(&Mount->Link);
}

static
PSTR
LxMountPeerTarget(
    _In_ PLX_MOUNT Parent,
    _In_ PLX_MOUNT Receiver,
    _In_ PCSTR Target)
{
    PCSTR Relative = Target + ((strcmp(Parent->Target, "/") == 0) ? 0 : strlen(Parent->Target));
    PCSTR ParentRoot = (Parent->Root != NULL) ? Parent->Root : "/";
    PCSTR ReceiverRoot = (Receiver->Root != NULL) ? Receiver->Root : "/";
    PCSTR Rest;
    PSTR FsPath, Result;
    SIZE_T Length = 0;

    while (*Relative == '/')
        Relative++;
    if (strcmp(ParentRoot, "/") == 0)
        FsPath = LxStrPrintf("/%s", Relative);
    else if (Relative[0] != '\0')
        FsPath = LxStrPrintf("%s/%s", ParentRoot, Relative);
    else
        FsPath = LxStrDup(ParentRoot);
    if (FsPath == NULL)
        return NULL;
    if (strcmp(ReceiverRoot, "/") != 0)
    {
        Length = strlen(ReceiverRoot);
        if ((strncmp(FsPath, ReceiverRoot, Length) != 0) || ((FsPath[Length] != '\0') && (FsPath[Length] != '/')))
        {
            LxFree(FsPath);
            return NULL;
        }
    }
    Rest = FsPath + Length;
    if (strcmp(Rest, "/") == 0)
        Rest = "";
    if (strcmp(Receiver->Target, "/") == 0)
        Result = LxStrDup((Rest[0] != '\0') ? Rest : "/");
    else
        Result = LxStrPrintf("%s%s", Receiver->Target, Rest);
    LxFree(FsPath);
    return Result;
}

typedef struct _LX_MOUNT_RECEIVER
{
    PLX_MOUNT Mount;
    PSTR Target;
    ULONG PeerGroup;
    ULONG MasterGroup;
} LX_MOUNT_RECEIVER, *PLX_MOUNT_RECEIVER;

#define LX_MOUNT_PROPAGATION_STEPS 64

static
ULONG
LxMountReceiversLocked(
    _In_ PLX_INSTANCE Instance,
    _In_ PLX_MOUNT Parent,
    _In_ PCSTR Target,
    _In_ ULONG PeerGroup,
    _In_ ULONG MasterGroup,
    _Out_ PLX_MOUNT_RECEIVER *Result)
{
    ULONG Steps[LX_MOUNT_PROPAGATION_STEPS][3];
    ULONG StepCount = 1, Step, Capacity = 0, Count = 0, Index;
    PLX_MOUNT_RECEIVER Receivers;
    PLIST_ENTRY Entry;

    *Result = NULL;
    for (Entry = Instance->AllMounts.Flink; Entry != &Instance->AllMounts; Entry = Entry->Flink)
        Capacity++;
    Receivers = LxAlloc((Capacity + 1) * sizeof(*Receivers));
    if (Receivers == NULL)
        return 0;
    Steps[0][0] = Parent->PeerGroup;
    Steps[0][1] = PeerGroup;
    Steps[0][2] = MasterGroup;
    for (Step = 0; Step < StepCount; Step++)
    {
        for (Entry = Instance->AllMounts.Flink; Entry != &Instance->AllMounts; Entry = Entry->Flink)
        {
            PLX_MOUNT Other = CONTAINING_RECORD(Entry, LX_MOUNT, InstanceLink);

            if (!LxMountLive(Other) || (Other == Parent) || (Count >= Capacity))
                continue;
            if (Other->PeerGroup == Steps[Step][0])
            {
                Receivers[Count].Mount = Other;
                Receivers[Count].PeerGroup = Steps[Step][1];
                Receivers[Count].MasterGroup = Steps[Step][2];
                Count++;
            }
            else if ((Other->MasterGroup == Steps[Step][0]) && (Other->PeerGroup == 0))
            {
                Receivers[Count].Mount = Other;
                Receivers[Count].PeerGroup = 0;
                Receivers[Count].MasterGroup = Steps[Step][1];
                Count++;
            }
            else if ((Other->MasterGroup == Steps[Step][0]) && (StepCount < LX_MOUNT_PROPAGATION_STEPS))
            {
                for (Index = 0; (Index < StepCount) && (Steps[Index][0] != Other->PeerGroup); Index++)
                    ;
                if (Index == StepCount)
                {
                    Steps[StepCount][0] = Other->PeerGroup;
                    Steps[StepCount][1] = (PeerGroup != 0) ? ++Instance->NextPeerGroup : 0;
                    Steps[StepCount][2] = Steps[Step][1];
                    StepCount++;
                }
            }
        }
    }
    for (Index = 0; Index < Count; Index++)
        Receivers[Index].Target = LxMountPeerTarget(Parent, Receivers[Index].Mount, Target);
    *Result = Receivers;
    return Count;
}

static
VOID
LxMountPropagateVia(
    _In_ PLX_MOUNT Mount,
    _In_opt_ PLX_MOUNT Parent)
{
    PLX_INSTANCE Instance = Mount->Instance;
    PLX_MOUNT_RECEIVER Receivers = NULL;
    ULONG Count = 0, Index;

    ExAcquireFastMutex(&Instance->Lock);
    if ((Parent != NULL) && (Parent->PeerGroup != 0) && LxMountLive(Parent) && LxMountLive(Mount))
    {
        if (Mount->PeerGroup == 0)
            Mount->PeerGroup = ++Instance->NextPeerGroup;
        Mount->Unbindable = FALSE;
        Count = LxMountReceiversLocked(Instance, Parent, Mount->Target, Mount->PeerGroup, Mount->MasterGroup,
                                       &Receivers);
        for (Index = 0; Index < Count; Index++)
        {
            if ((Receivers[Index].Mount == Mount) || LxMountIsBelow(Receivers[Index].Mount, Mount))
            {
                LxFree(Receivers[Index].Target);
                Receivers[Index].Target = NULL;
            }
        }
    }
    ExReleaseFastMutex(&Instance->Lock);

    for (Index = 0; Index < Count; Index++)
    {
        PLX_MOUNT Copy;

        if ((Receivers[Index].Target != NULL) &&
            (LxMountClone(Receivers[Index].Mount->Ns, Mount, Receivers[Index].Target, NULL, Mount->Flags, TRUE,
                          &Copy) == 0))
        {
            ExAcquireFastMutex(&Instance->Lock);
            Copy->PeerGroup = Receivers[Index].PeerGroup;
            Copy->MasterGroup = Receivers[Index].MasterGroup;
            ExReleaseFastMutex(&Instance->Lock);
        }
        LxFree(Receivers[Index].Target);
    }
    LxFree(Receivers);
}

static
VOID
LxMountPropagate(
    _In_ PLX_MOUNT Mount)
{
    LxMountPropagateVia(Mount, Mount->Parent);
}

static
BOOLEAN
LxMountBindPrunedLocked(
    _In_ PLX_NS Ns,
    _In_ PCSTR SourcePath,
    _In_ SIZE_T SourceLength,
    _In_ PLX_MOUNT Mount)
{
    PLIST_ENTRY Entry;

    for (Entry = Ns->Mnt.Mounts.Flink; Entry != &Ns->Mnt.Mounts; Entry = Entry->Flink)
    {
        PLX_MOUNT Other = CONTAINING_RECORD(Entry, LX_MOUNT, Link);

        if (Other->Unbindable && !Other->Detached && (strncmp(Other->Target, SourcePath, SourceLength) == 0) &&
            ((Other == Mount) || LxMountIsBelow(Mount, Other)))
        {
            return TRUE;
        }
    }
    return FALSE;
}

static
VOID
LxMountPropagateUnmountLocked(
    _In_ PLX_INSTANCE Instance,
    _In_ PLX_MOUNT Mount)
{
    PLX_MOUNT_RECEIVER Receivers;
    PLX_MOUNT Parent = Mount->Parent;
    ULONG Count, Index;
    PLIST_ENTRY Entry;

    if ((Parent == NULL) || (Parent->PeerGroup == 0))
        return;
    Count = LxMountReceiversLocked(Instance, Parent, Mount->Target, 0, 0, &Receivers);
    for (Index = 0; Index < Count; Index++)
    {
        PLX_MOUNT Receiver = Receivers[Index].Mount, Top = NULL;
        BOOLEAN Busy = FALSE;

        if (Receivers[Index].Target == NULL)
            continue;
        for (Entry = Receiver->Ns->Mnt.Mounts.Flink; Entry != &Receiver->Ns->Mnt.Mounts; Entry = Entry->Flink)
        {
            PLX_MOUNT Other = CONTAINING_RECORD(Entry, LX_MOUNT, Link);

            if ((Other->Parent == Receiver) && (strcmp(Other->Target, Receivers[Index].Target) == 0))
                Top = Other;
        }
        if (Top != NULL)
        {
            for (Entry = Receiver->Ns->Mnt.Mounts.Flink; Entry != &Receiver->Ns->Mnt.Mounts; Entry = Entry->Flink)
            {
                if (CONTAINING_RECORD(Entry, LX_MOUNT, Link)->Parent == Top)
                    Busy = TRUE;
            }
        }
        if ((Top != NULL) && !Busy)
        {
            RemoveEntryList(&Top->Link);
            InitializeListHead(&Top->Link);
            LxEventSourceSignal(&Receiver->Ns->Mnt.Events);
        }
        LxFree(Receivers[Index].Target);
    }
    LxFree(Receivers);
}

LONG
LxMountSetPropagation(
    _In_ PLX_NS Ns,
    _In_ PLX_MOUNT Mount,
    _In_ ULONG Flags)
{
    PLX_INSTANCE Instance = Ns->Instance;
    ULONG Type = Flags & ~(LX_MS_REC | LX_MS_SILENT);
    PLIST_ENTRY Entry, Peer;

    if ((Type & ~(LX_MS_SHARED | LX_MS_PRIVATE | LX_MS_SLAVE | LX_MS_UNBINDABLE)) || (Type == 0) ||
        (Type & (Type - 1)))
    {
        return -LX_EINVAL;
    }
    ExAcquireFastMutex(&Instance->Lock);
    if ((Mount->Ns != Ns) || !LxMountLive(Mount))
    {
        ExReleaseFastMutex(&Instance->Lock);
        return -LX_EINVAL;
    }
    for (Entry = Ns->Mnt.Mounts.Flink; Entry != &Ns->Mnt.Mounts; Entry = Entry->Flink)
    {
        PLX_MOUNT Other = CONTAINING_RECORD(Entry, LX_MOUNT, Link);
        BOOLEAN HasPeers = FALSE;

        if ((Other != Mount) && (!(Flags & LX_MS_REC) || !LxMountIsBelow(Other, Mount)))
            continue;
        if (Type == LX_MS_SHARED)
        {
            if (Other->PeerGroup == 0)
                Other->PeerGroup = ++Instance->NextPeerGroup;
            Other->Unbindable = FALSE;
            continue;
        }
        if (Other->PeerGroup != 0)
        {
            for (Peer = Instance->AllMounts.Flink; Peer != &Instance->AllMounts; Peer = Peer->Flink)
            {
                PLX_MOUNT Candidate = CONTAINING_RECORD(Peer, LX_MOUNT, InstanceLink);

                if ((Candidate != Other) && LxMountLive(Candidate) && (Candidate->PeerGroup == Other->PeerGroup))
                    HasPeers = TRUE;
            }
            if ((Type == LX_MS_SLAVE) && HasPeers)
                Other->MasterGroup = Other->PeerGroup;
            Other->PeerGroup = 0;
        }
        if (Type != LX_MS_SLAVE)
        {
            Other->MasterGroup = 0;
            Other->Unbindable = (Type == LX_MS_UNBINDABLE);
        }
    }
    ExReleaseFastMutex(&Instance->Lock);
    LxEventSourceSignal(&Ns->Mnt.Events);
    return 0;
}

static
LONG
LxMountBindNode(
    _In_ PLX_PROCESS Process,
    _In_ PLX_NS Ns,
    _In_ PLX_NODE Source,
    _In_ PCSTR Target,
    _In_ ULONG Flags,
    _Out_opt_ PLX_MOUNT *Out)
{
    PLX_NS NsFile;

    if (Out != NULL)
        *Out = NULL;
    if (Source->Mount == NULL)
        return -LX_EINVAL;

    NsFile = LxNsFromNode(Process, Source);
    if (NsFile != NULL)
    {
        PLX_MOUNT Mount = LxAlloc(sizeof(*Mount));

        if (Mount == NULL)
        {
            LxNsDereference(NsFile);
            return -LX_ENOMEM;
        }
        Mount->Kind = LxFsNsfs;
        Mount->Target = LxStrDup(Target);
        Mount->Source = LxStrDup("nsfs");
        Mount->FsType = LxStrDup("nsfs");
        Mount->Root = LxStrPrintf("%s:[%llu]", LxNsName(NsFile->Kind), NsFile->Inum);
        Mount->Flags = Flags & LX_MS_RDONLY;
        Mount->Magic = LX_NSFS_MAGIC;
        Mount->NsFile = NsFile;
        if ((Mount->Target == NULL) || (Mount->Source == NULL) || (Mount->FsType == NULL) || (Mount->Root == NULL))
        {
            LxFree(Mount->Target);
            LxFree(Mount->Source);
            LxFree(Mount->FsType);
            LxFree(Mount->Root);
            LxFree(Mount);
            LxNsDereference(NsFile);
            return -LX_ENOMEM;
        }
        LxMountInsert(Ns, Mount, FALSE);
        Mount->Dev = 4;
        if (Out != NULL)
            *Out = Mount;
        return 0;
    }

    return LxMountClone(Ns, Source->Mount, Target, Source->Relative,
                        (Source->Mount->Flags & ~LX_MS_RDONLY) | (Flags & LX_MS_RDONLY), TRUE, Out);
}

LONG
LxMountBind(
    _In_ PLX_PROCESS Process,
    _In_ PLX_NODE Source,
    _In_ PCSTR Target,
    _In_ ULONG Flags)
{
    PLX_NS Ns = LxProcessNs(Process, LxNsMnt);
    PLX_INSTANCE Instance = Ns->Instance;
    PLX_MOUNT Top, *Below = NULL;
    PSTR *Targets = NULL;
    ULONG Count = 0, Index;
    SIZE_T SourceLength = strlen(Source->Path);
    PLIST_ENTRY Entry;
    LONG Error;

    if ((Source->Mount != NULL) && Source->Mount->Unbindable)
        return -LX_EINVAL;
    if ((Flags & LX_MS_REC) && (Source->Mount != NULL))
    {
        ExAcquireFastMutex(&Instance->Lock);
        for (Entry = Ns->Mnt.Mounts.Flink; Entry != &Ns->Mnt.Mounts; Entry = Entry->Flink)
        {
            PLX_MOUNT Mount = CONTAINING_RECORD(Entry, LX_MOUNT, Link);

            if (!Mount->Detached && (strncmp(Mount->Target, Source->Path, SourceLength) == 0) &&
                (Mount->Target[SourceLength] == '/' || (strcmp(Source->Path, "/") == 0)) &&
                (strcmp(Mount->Target, "/") != 0) && (strcmp(Mount->Target, Source->Path) != 0))
            {
                Count++;
            }
        }
        ExReleaseFastMutex(&Instance->Lock);
        if (Count != 0)
        {
            Below = LxAlloc(Count * sizeof(*Below));
            Targets = LxAlloc(Count * sizeof(*Targets));
            if ((Below == NULL) || (Targets == NULL))
            {
                LxFree(Below);
                LxFree(Targets);
                return -LX_ENOMEM;
            }
            Index = 0;
            ExAcquireFastMutex(&Instance->Lock);
            for (Entry = Ns->Mnt.Mounts.Flink; (Entry != &Ns->Mnt.Mounts) && (Index < Count); Entry = Entry->Flink)
            {
                PLX_MOUNT Mount = CONTAINING_RECORD(Entry, LX_MOUNT, Link);

                if (!Mount->Detached && (strncmp(Mount->Target, Source->Path, SourceLength) == 0) &&
                    (Mount->Target[SourceLength] == '/' || (strcmp(Source->Path, "/") == 0)) &&
                    (strcmp(Mount->Target, "/") != 0) && (strcmp(Mount->Target, Source->Path) != 0) &&
                    !LxMountBindPrunedLocked(Ns, Source->Path, SourceLength, Mount))
                {
                    PCSTR Rest = Mount->Target + ((strcmp(Source->Path, "/") == 0) ? 0 : SourceLength);

                    Below[Index] = Mount;
                    Targets[Index] = LxStrPrintf("%s%s", (strcmp(Target, "/") == 0) ? "" : Target, Rest);
                    Index++;
                }
            }
            ExReleaseFastMutex(&Instance->Lock);
            Count = Index;
        }
    }

    Error = LxMountBindNode(Process, Ns, Source, Target, Flags, &Top);
    if (Error == 0)
        LxMountPropagate(Top);
    for (Index = 0; Index < Count; Index++)
    {
        PLX_MOUNT Copy;

        if ((Error == 0) && (Targets[Index] != NULL) && (Below[Index]->Kind != LxFsNsfs) && !Below[Index]->Unbindable &&
            (LxMountClone(Ns, Below[Index], Targets[Index], NULL, Below[Index]->Flags, FALSE, &Copy) == 0))
        {
            LxMountPropagateVia(Copy, Top->Parent);
        }
        LxFree(Targets[Index]);
    }
    LxFree(Below);
    LxFree(Targets);
    return Error;
}

LONG
LxMountBindDetached(
    _In_ PLX_PROCESS Process,
    _In_ PLX_NODE Source,
    _Out_ PLX_MOUNT *Mount)
{
    PLX_NS Ns = LxProcessNs(Process, LxNsMnt);
    PSTR Target = LxMountDetachedTarget(Ns->Instance);
    LONG Error;

    *Mount = NULL;
    if (Target == NULL)
        return -LX_ENOMEM;
    if (Source->Mount == NULL)
    {
        LxFree(Target);
        return -LX_EINVAL;
    }
    Error = LxMountBindNode(Process, Ns, Source, Target, Source->Mount->Flags, Mount);
    if (Error == 0)
        LxMountMarkDetached(Ns->Instance, *Mount);
    LxFree(Target);
    return Error;
}

LONG
LxMountMove(
    _In_ PLX_NS Ns,
    _In_ PLX_MOUNT Mount,
    _In_ PCSTR Target,
    _In_ BOOLEAN Beneath)
{
    PLX_INSTANCE Instance = Ns->Instance;
    PSTR NewTarget = LxStrDup(Target), OldTarget;
    PLX_MOUNT Top = NULL;
    SIZE_T OldLength;
    PLIST_ENTRY Entry;

    if (NewTarget == NULL)
        return -LX_ENOMEM;
    if (strcmp(Mount->Target, "/") == 0)
    {
        LxFree(NewTarget);
        return -LX_EINVAL;
    }

    ExAcquireFastMutex(&Instance->Lock);
    if (Beneath)
    {
        PCSTR Relative;

        Top = LxMountFindLocked(Ns, NewTarget, &Relative);
        if ((Top == NULL) || (Relative[0] != '\0') || (Top->Parent == NULL) || (Top == Mount) ||
            LxMountIsBelow(Top, Mount))
        {
            ExReleaseFastMutex(&Instance->Lock);
            LxFree(NewTarget);
            return -LX_EINVAL;
        }
    }
    OldTarget = Mount->Target;
    OldLength = strlen(OldTarget);
    for (Entry = Ns->Mnt.Mounts.Flink; Entry != &Ns->Mnt.Mounts; Entry = Entry->Flink)
    {
        PLX_MOUNT Child = CONTAINING_RECORD(Entry, LX_MOUNT, Link);

        if ((Child != Mount) && LxMountIsBelow(Child, Mount) && (strncmp(Child->Target, OldTarget, OldLength) == 0))
        {
            PSTR Moved = LxStrPrintf("%s%s", NewTarget, Child->Target + OldLength);

            if (Moved != NULL)
            {
                LxFree(Child->Target);
                Child->Target = Moved;
            }
        }
    }
    Mount->Target = NewTarget;
    if (Mount->Detached && (Mount->Alias == NULL))
    {
        Mount->Alias = OldTarget;
        OldTarget = NULL;
    }
    Mount->Detached = FALSE;
    Mount->Ns = Ns;
    if (!IsListEmpty(&Mount->Link))
        RemoveEntryList(&Mount->Link);
    if (Top != NULL)
    {
        InsertTailList(&Top->Link, &Mount->Link);
        Mount->Parent = Top->Parent;
        Top->Parent = Mount;
        Top->ParentId = Mount->Id;
    }
    else
    {
        InsertTailList(&Ns->Mnt.Mounts, &Mount->Link);
        Mount->Parent = LxMountFindLocked(Ns, NewTarget, NULL);
        if (Mount->Parent == Mount)
            Mount->Parent = NULL;
    }
    Mount->ParentId = (Mount->Parent != NULL) ? Mount->Parent->Id : 1;
    ExReleaseFastMutex(&Instance->Lock);
    LxFree(OldTarget);
    LxEventSourceSignal(&Ns->Mnt.Events);
    LxVcacheInvalidate();
    return 0;
}

LONG
LxMountSetGroup(
    _In_ PLX_MOUNT From,
    _In_ PLX_MOUNT To)
{
    PLX_INSTANCE Instance = From->Instance;
    PCSTR FromRoot = (From->Root != NULL) ? From->Root : "/", ToRoot = (To->Root != NULL) ? To->Root : "/";
    SIZE_T Length = (strcmp(FromRoot, "/") == 0) ? 0 : strlen(FromRoot);
    LONG Error = 0;

    ExAcquireFastMutex(&Instance->Lock);
    if (!LxMountLive(From) || !LxMountLive(To) || (From->Kind != To->Kind) || (From->Dev != To->Dev))
        Error = -LX_EINVAL;
    else if ((Length != 0) &&
             ((strncmp(ToRoot, FromRoot, Length) != 0) || ((ToRoot[Length] != '\0') && (ToRoot[Length] != '/'))))
        Error = -LX_EINVAL;
    else if ((To->PeerGroup != 0) || (To->MasterGroup != 0))
        Error = -LX_EINVAL;
    else if ((From->PeerGroup == 0) && (From->MasterGroup == 0))
        Error = -LX_EINVAL;
    if (Error == 0)
    {
        To->MasterGroup = From->MasterGroup;
        To->PeerGroup = From->PeerGroup;
        To->Unbindable = FALSE;
    }
    ExReleaseFastMutex(&Instance->Lock);
    if ((Error == 0) && (To->Ns != NULL))
        LxEventSourceSignal(&To->Ns->Mnt.Events);
    return Error;
}

VOID
LxMountSetFlags(
    _In_ PLX_MOUNT Mount,
    _In_ ULONG Set,
    _In_ ULONG Clear)
{
    PLX_INSTANCE Instance = Mount->Instance;

    ExAcquireFastMutex(&Instance->Lock);
    Mount->Flags = (Mount->Flags & ~Clear) | Set | ((Mount->Magic == LX_MAGIC_SQUASHFS) ? LX_MS_RDONLY : 0);
    ExReleaseFastMutex(&Instance->Lock);
    if (Mount->Ns != NULL)
        LxEventSourceSignal(&Mount->Ns->Mnt.Events);
    LxVcacheInvalidate();
}

LONG
LxMountNsCopy(
    _In_ PLX_NS New,
    _In_ PLX_NS Old)
{
    PLX_INSTANCE Instance = Old->Instance;
    PLX_MOUNT *Sources, *Copies;
    ULONG Count = 0, Index, Other;
    PLIST_ENTRY Entry;

    ExAcquireFastMutex(&Instance->Lock);
    for (Entry = Old->Mnt.Mounts.Flink; Entry != &Old->Mnt.Mounts; Entry = Entry->Flink)
    {
        if (!CONTAINING_RECORD(Entry, LX_MOUNT, Link)->Detached)
            Count++;
    }
    ExReleaseFastMutex(&Instance->Lock);

    Sources = LxAlloc((Count + 1) * sizeof(*Sources));
    Copies = LxAlloc((Count + 1) * sizeof(*Copies));
    if ((Sources == NULL) || (Copies == NULL))
    {
        LxFree(Sources);
        LxFree(Copies);
        return -LX_ENOMEM;
    }
    Index = 0;
    ExAcquireFastMutex(&Instance->Lock);
    for (Entry = Old->Mnt.Mounts.Flink; (Entry != &Old->Mnt.Mounts) && (Index < Count); Entry = Entry->Flink)
    {
        PLX_MOUNT Mount = CONTAINING_RECORD(Entry, LX_MOUNT, Link);

        if (!Mount->Detached)
            Sources[Index++] = Mount;
    }
    ExReleaseFastMutex(&Instance->Lock);
    Count = Index;

    for (Index = 0; Index < Count; Index++)
    {
        PLX_MOUNT Source = Sources[Index], Copy = LxAlloc(sizeof(*Copy));

        Copies[Index] = Copy;
        if (Copy == NULL)
            continue;
        Copy->Kind = Source->Kind;
        Copy->Drive = Source->Drive;
        Copy->Target = LxStrDup(Source->Target);
        Copy->Source = LxStrDup(Source->Source);
        Copy->FsType = LxStrDup(Source->FsType);
        Copy->Root = LxStrDup(Source->Root);
        Copy->Alias = (Source->Alias != NULL) ? LxStrDup(Source->Alias) : NULL;
        Copy->Flags = Source->Flags;
        Copy->Magic = Source->Magic;
        Copy->Dev = Source->Dev;
        Copy->CgroupRoot = Source->CgroupRoot;
        Copy->PidNs = Source->PidNs;
        Copy->NsFile = Source->NsFile;
        Copy->Tmpfs = Source->Tmpfs;
        Copy->Devpts = Source->Devpts;
        Copy->Unbindable = Source->Unbindable;
        Copy->PeerGroup = Source->PeerGroup;
        Copy->MasterGroup = Source->MasterGroup;
        if ((Source->PeerGroup != 0) && (LxNsOwner(New) != LxNsOwner(Old)))
        {
            Copy->MasterGroup = Source->PeerGroup;
            Copy->PeerGroup = 0;
        }
        if (Source->NtRoot.Buffer != NULL)
        {
            Copy->NtRoot.Buffer = LxAlloc(Source->NtRoot.MaximumLength);
            if (Copy->NtRoot.Buffer != NULL)
            {
                RtlCopyMemory(Copy->NtRoot.Buffer, Source->NtRoot.Buffer, Source->NtRoot.Length);
                Copy->NtRoot.Length = Source->NtRoot.Length;
                Copy->NtRoot.MaximumLength = Source->NtRoot.MaximumLength;
            }
        }
        if ((Copy->Target == NULL) || (Copy->Source == NULL) || (Copy->FsType == NULL) || (Copy->Root == NULL) ||
            ((Source->NtRoot.Buffer != NULL) && (Copy->NtRoot.Buffer == NULL)))
        {
            LxFree(Copy->Target);
            LxFree(Copy->Source);
            LxFree(Copy->FsType);
            LxFree(Copy->Root);
            LxFree(Copy->Alias);
            LxFree(Copy->NtRoot.Buffer);
            LxFree(Copy);
            Copies[Index] = NULL;
            continue;
        }
        if (Copy->PidNs != NULL)
            LxNsReference(Copy->PidNs);
        if (Copy->NsFile != NULL)
        {
            LxNsReference(Copy->NsFile);
            if (Copy->Kind == LxFsMqueue)
                InterlockedIncrement(&Copy->NsFile->PassiveRefs);
        }
        if (Copy->Tmpfs != NULL)
            LxTmpfsMountReference(Copy->Tmpfs);
        Copy->Instance = Instance;
        Copy->Ns = New;
    }

    ExAcquireFastMutex(&Instance->Lock);
    for (Index = 0; Index < Count; Index++)
    {
        PLX_MOUNT Copy = Copies[Index];

        if (Copy == NULL)
            continue;
        Copy->Id = Instance->NextMountId++;
        Copy->Parent = NULL;
        for (Other = 0; Other < Count; Other++)
        {
            if ((Copies[Other] != NULL) && (Sources[Index]->Parent == Sources[Other]))
            {
                Copy->Parent = Copies[Other];
                break;
            }
        }
        InsertTailList(&New->Mnt.Mounts, &Copy->Link);
        InsertTailList(&Instance->AllMounts, &Copy->InstanceLink);
    }
    for (Index = 0; Index < Count; Index++)
    {
        if (Copies[Index] != NULL)
            Copies[Index]->ParentId = (Copies[Index]->Parent != NULL) ? Copies[Index]->Parent->Id : 1;
    }
    ExReleaseFastMutex(&Instance->Lock);
    LxFree(Sources);
    LxFree(Copies);
    LxVcacheInvalidate();
    return 0;
}

VOID
LxMountNsRelease(
    _In_ PLX_NS Ns)
{
    PLX_INSTANCE Instance = Ns->Instance;

    if (Instance == NULL)
        return;
    ExAcquireFastMutex(&Instance->Lock);
    while (!IsListEmpty(&Ns->Mnt.Mounts))
    {
        PLX_MOUNT Mount = CONTAINING_RECORD(RemoveHeadList(&Ns->Mnt.Mounts), LX_MOUNT, Link);

        InitializeListHead(&Mount->Link);
        Mount->Ns = NULL;
    }
    ExReleaseFastMutex(&Instance->Lock);
    LxVcachePurgeOwner(Ns);
    LxVcacheInvalidate();
    LxMountSweepTmpfs(Instance);
}

static
PSTR
LxPathRebaseOld(
    _In_ PCSTR Path,
    _In_ PCSTR Root,
    _In_ PCSTR PutOld)
{
    SIZE_T RootLength = (strcmp(Root, "/") == 0) ? 0 : strlen(Root);
    PCSTR Rest;

    if ((RootLength != 0) &&
        ((strncmp(Path, Root, RootLength) != 0) || ((Path[RootLength] != '\0') && (Path[RootLength] != '/'))))
    {
        return LxStrDup(Path);
    }
    Rest = Path + RootLength;
    if (strcmp(Rest, "/") == 0)
        Rest = "";
    if (strcmp(PutOld, "/") == 0)
        return (RootLength != 0) ? LxStrPrintf("%s%s", Root, Rest) : LxStrDup((Rest[0] != '\0') ? Rest : "/");
    return LxStrPrintf("%s%s%s", (RootLength != 0) ? Root : "", PutOld, Rest);
}

PSTR
LxPathRebase(
    _In_ PCSTR Path,
    _In_ PCSTR Root,
    _In_ PCSTR NewRoot,
    _In_ PCSTR PutOld)
{
    SIZE_T RootLength = (strcmp(Root, "/") == 0) ? 0 : strlen(Root), NewLength = strlen(NewRoot);
    PCSTR Rest;

    if (strcmp(NewRoot, Root) == 0)
        return LxStrDup(Path);
    if ((strncmp(Path, NewRoot, NewLength) == 0) && ((Path[NewLength] == '\0') || (Path[NewLength] == '/')))
    {
        Rest = Path + NewLength;
        if (RootLength == 0)
            return LxStrDup((Rest[0] != '\0') ? Rest : "/");
        return LxStrPrintf("%s%s", Root, Rest);
    }
    return LxPathRebaseOld(Path, Root, PutOld);
}

LONG
LxMountPivotRoot(
    _In_ PLX_PROCESS Process,
    _In_ PLX_NODE NewRoot,
    _In_ PLX_NODE PutOld)
{
    PLX_NS Ns = LxProcessNs(Process, LxNsMnt);
    PLX_INSTANCE Instance = Ns->Instance;
    PCSTR NewPath = NewRoot->Path, RootRelative = NULL;
    SIZE_T NewLength = strlen(NewPath);
    PSTR OldRel, Root;
    PLX_MOUNT RootMount, NewMount = NewRoot->Mount, OldMount = PutOld->Mount;
    PLIST_ENTRY Entry;
    LIST_ENTRY Moved;
    LONG Error = 0;

    if ((NewMount == NULL) || (OldMount == NULL))
        return -LX_EINVAL;
    OldMount = LxMountFind(Ns, PutOld->Path, NULL);
    if (OldMount == NULL)
        return -LX_EINVAL;
    Root = LxProcessRoot(Process);
    if (Root == NULL)
        return -LX_ENOMEM;
    RootMount = LxMountFind(Ns, Root, &RootRelative);
    if (RootMount == NULL)
        Error = -LX_EINVAL;
    else if ((OldMount->PeerGroup != 0) || ((NewMount->Parent != NULL) && (NewMount->Parent->PeerGroup != 0)) ||
             ((RootMount->Parent != NULL) && (RootMount->Parent->PeerGroup != 0)))
        Error = -LX_EINVAL;
    else if ((NewMount == RootMount) || (OldMount == RootMount))
        Error = -LX_EBUSY;
    else if ((RootRelative[0] != '\0') || (NewRoot->Relative[0] != '\0'))
        Error = -LX_EINVAL;
    else if ((strncmp(PutOld->Path, NewPath, NewLength) != 0) ||
             ((PutOld->Path[NewLength] != '\0') && (PutOld->Path[NewLength] != '/')))
        Error = -LX_EINVAL;
    if (Error != 0)
    {
        LxFree(Root);
        return Error;
    }
    OldRel = LxStrDup((PutOld->Path[NewLength] == '\0') ? "/" : PutOld->Path + NewLength);
    if (OldRel == NULL)
    {
        LxFree(Root);
        return -LX_ENOMEM;
    }

    InitializeListHead(&Moved);
    ExAcquireFastMutex(&Instance->Lock);
    for (Entry = Ns->Mnt.Mounts.Flink; Entry != &Ns->Mnt.Mounts; Entry = Entry->Flink)
    {
        PLX_MOUNT Mount = CONTAINING_RECORD(Entry, LX_MOUNT, Link);
        PSTR Rebased;

        if (Mount->Detached)
            continue;
        if ((Mount == NewMount) || LxMountIsBelow(Mount, NewMount))
            Rebased = LxPathRebase(Mount->Target, Root, NewPath, OldRel);
        else
            Rebased = LxPathRebaseOld(Mount->Target, Root, OldRel);
        if (Rebased != NULL)
        {
            LxFree(Mount->Target);
            Mount->Target = Rebased;
        }
    }
    NewMount->Parent = RootMount->Parent;
    NewMount->ParentId = (NewMount->Parent != NULL) ? NewMount->Parent->Id : 1;
    RootMount->Parent = OldMount;
    RootMount->ParentId = OldMount->Id;
    for (Entry = Ns->Mnt.Mounts.Flink; Entry != &Ns->Mnt.Mounts;)
    {
        PLX_MOUNT Mount = CONTAINING_RECORD(Entry, LX_MOUNT, Link);

        Entry = Entry->Flink;
        if ((Mount == RootMount) || LxMountIsBelow(Mount, RootMount))
        {
            RemoveEntryList(&Mount->Link);
            InsertTailList(&Moved, &Mount->Link);
        }
    }
    while (!IsListEmpty(&Moved))
        InsertTailList(&Ns->Mnt.Mounts, RemoveHeadList(&Moved));
    ExReleaseFastMutex(&Instance->Lock);

    LxNsRebaseProcesses(Ns, Root, NewPath, OldRel);
    LxFree(OldRel);
    LxFree(Root);
    LxEventSourceSignal(&Ns->Mnt.Events);
    LxVcachePurgeOwner(Ns);
    LxVcacheInvalidate();
    return 0;
}


static
VOID
LxMountOptions(
    _In_ PLX_MOUNT Mount,
    _Out_writes_(Size) PSTR Buffer,
    _In_ SIZE_T Size)
{
    RtlStringCbPrintfA(Buffer, Size, "%s%s%s%s%s",
                       (Mount->Flags & LX_MS_RDONLY) ? "ro" : "rw",
                       (Mount->Flags & LX_MS_NOSUID) ? ",nosuid" : "",
                       (Mount->Flags & LX_MS_NODEV) ? ",nodev" : "",
                       (Mount->Flags & LX_MS_NOEXEC) ? ",noexec" : "",
                       ",relatime");
}

PSTR
LxMountInfo(
    _In_ PLX_PROCESS Process,
    _In_ BOOLEAN Full,
    _Out_ PULONG Length)
{
    PSTR Root = LxProcessRoot(Process), Info;

    *Length = 0;
    if (Root == NULL)
        return NULL;
    Info = LxMountInfoNs(LxProcessNs(Process, LxNsMnt), Root, Full, Length);
    LxFree(Root);
    return Info;
}

PSTR
LxMountInfoNs(
    _In_ PLX_NS Ns,
    _In_ PCSTR Root,
    _In_ BOOLEAN Full,
    _Out_ PULONG Length)
{
    PLX_INSTANCE Instance = Ns->Instance;
    SIZE_T RootLength;
    SIZE_T Size = 16384, Used;
    PLIST_ENTRY Entry;
    PSTR Buffer;
    BOOLEAN Overflow;

    *Length = 0;
    RootLength = strlen(Root);
    for (;;)
    {
        Buffer = LxAlloc(Size);
        if (Buffer == NULL)
            return NULL;
        Used = 0;
        Overflow = FALSE;

        ExAcquireFastMutex(&Instance->Lock);
        for (Entry = Ns->Mnt.Mounts.Flink; Entry != &Ns->Mnt.Mounts; Entry = Entry->Flink)
        {
            PLX_MOUNT Mount = CONTAINING_RECORD(Entry, LX_MOUNT, Link);
            CHAR Options[64];
            size_t Remaining = Size - Used;
            PCSTR Target = Mount->Target;
            PSTR End;
            NTSTATUS Status;

            if (Mount->Detached)
                continue;
            if (RootLength > 1)
            {
                if ((strncmp(Target, Root, RootLength) != 0) || ((Target[RootLength] != '\0') && (Target[RootLength] != '/')))
                    continue;
                Target = (Target[RootLength] == '\0') ? "/" : Target + RootLength;
            }
            LxMountOptions(Mount, Options, sizeof(Options));
            if (Full)
            {
                CHAR Optional[48];

                Optional[0] = '\0';
                if (Mount->PeerGroup != 0)
                    RtlStringCbPrintfA(Optional, sizeof(Optional), " shared:%lu", Mount->PeerGroup);
                if (Mount->MasterGroup != 0)
                {
                    RtlStringCbPrintfA(Optional + strlen(Optional), sizeof(Optional) - strlen(Optional), " master:%lu",
                                       Mount->MasterGroup);
                }
                if (Mount->Unbindable)
                    RtlStringCbCatA(Optional, sizeof(Optional), " unbindable");
                Status = RtlStringCbPrintfExA(Buffer + Used, Remaining, &End, NULL, 0,
                                              "%lu %lu 0:%lu %s %s %s%s - %s %s %s\n",
                                              Mount->Id, Mount->ParentId, Mount->Dev & 0xFF,
                                              Mount->Root, Target, Options, Optional,
                                              Mount->FsType, Mount->Source,
                                              (Mount->Flags & LX_MS_RDONLY) ? "ro" : "rw");
            }
            else
            {
                Status = RtlStringCbPrintfExA(Buffer + Used, Remaining, &End, NULL, 0, "%s %s %s %s 0 0\n",
                                              Mount->Source, Target, Mount->FsType, Options);
            }
            if (!NT_SUCCESS(Status))
            {
                Overflow = TRUE;
                break;
            }
            Used = End - Buffer;
        }
        ExReleaseFastMutex(&Instance->Lock);
        if (!Overflow || (Size >= 1024 * 1024))
            break;
        LxFree(Buffer);
        Size *= 4;
    }

    *Length = (ULONG)Used;
    return Buffer;
}

LONG
LxMountStatfs(
    _In_ PLX_MOUNT Mount,
    _Out_writes_bytes_(120) PVOID Statfs)
{
    struct
    {
        ULONG64 Type;
        ULONG64 Bsize;
        ULONG64 Blocks;
        ULONG64 Bfree;
        ULONG64 Bavail;
        ULONG64 Files;
        ULONG64 Ffree;
        ULONG Fsid[2];
        ULONG64 Namelen;
        ULONG64 Frsize;
        ULONG64 Flags;
        ULONG64 Spare[4];
    } *Result = Statfs;

    C_ASSERT(sizeof(*Result) == 120);

    RtlZeroMemory(Result, sizeof(*Result));
    Result->Type = Mount->Magic;
    Result->Bsize = 4096;
    Result->Frsize = 4096;
    Result->Namelen = 255;
    Result->Fsid[0] = Mount->Dev;
    Result->Flags = 0x20 | ((Mount->Flags & LX_MS_RDONLY) ? 1 : 0) | ((Mount->Flags & LX_MS_NOSUID) ? 2 : 0) |
                    ((Mount->Flags & LX_MS_NODEV) ? 4 : 0) | ((Mount->Flags & LX_MS_NOEXEC) ? 8 : 0);
    Result->Files = 1000000;
    Result->Ffree = 900000;

    if (Mount->Tmpfs != NULL)
        LxTmpfsStatfs(Mount->Tmpfs, &Result->Blocks, &Result->Bfree, &Result->Files, &Result->Ffree);
    Result->Bavail = Result->Bfree;

    if (Mount->Kind == LxFsNt)
    {
        FILE_FS_FULL_SIZE_INFORMATION Size;
        IO_STATUS_BLOCK Iosb;
        UNICODE_STRING Root;
        HANDLE Handle;

        if ((LxNtPath(Mount, "", &Root) == 0) &&
            (LxNtOpenHandle(&Root, FILE_READ_ATTRIBUTES, FILE_OPEN, 0, 0, &Handle) == 0))
        {
            if (NT_SUCCESS(ZwQueryVolumeInformationFile(Handle, &Iosb, &Size, sizeof(Size), FileFsFullSizeInformation)))
            {
                ULONG64 Unit = (ULONG64)Size.SectorsPerAllocationUnit * Size.BytesPerSector;

                Result->Bsize = Result->Frsize = Unit;
                Result->Blocks = (ULONG64)Size.TotalAllocationUnits.QuadPart;
                Result->Bfree = (ULONG64)Size.ActualAvailableAllocationUnits.QuadPart;
                Result->Bavail = (ULONG64)Size.CallerAvailableAllocationUnits.QuadPart;
            }
            ZwClose(Handle);
        }
        LxFreePaged(Root.Buffer);
    }
    return 0;
}

VOID
LxNodeFree(
    _Inout_ PLX_NODE Node)
{
    LxFree(Node->Path);
    LxFreePaged(Node->NtPath.Buffer);
    LxFree(Node->LinkTarget);
    RtlZeroMemory(Node, sizeof(*Node));
}

static
LONG
LxNtReadLink(
    _In_ PCUNICODE_STRING NtPath,
    _Out_ PSTR *Target)
{
    IO_STATUS_BLOCK Iosb;
    HANDLE Handle;
    PSTR Buffer;
    NTSTATUS Status;
    LONG Error;

    *Target = NULL;
    Error = LxNtOpenHandle(NtPath, FILE_READ_DATA, FILE_OPEN, FILE_NON_DIRECTORY_FILE, 0, &Handle);
    if (Error != 0)
        return Error;

    Buffer = LxAlloc(LX_PATH_MAX);
    if (Buffer == NULL)
    {
        ZwClose(Handle);
        return -LX_ENOMEM;
    }
    Status = ZwReadFile(Handle, NULL, NULL, NULL, &Iosb, Buffer, LX_PATH_MAX - 1, NULL, NULL);
    ZwClose(Handle);
    if (!NT_SUCCESS(Status) && (Status != STATUS_END_OF_FILE))
    {
        LxFree(Buffer);
        return -LxStatusToErrno(Status);
    }
    Buffer[NT_SUCCESS(Status) ? Iosb.Information : 0] = '\0';
    *Target = Buffer;
    return 0;
}

static
LONG
LxNodeQuery(
    _In_ PLX_PROCESS Process,
    _In_ PCSTR Path,
    _Out_ PLX_MOUNT *MountOut,
    _Out_ PCSTR *RelativeOut,
    _Out_ PULONG Type,
    _Out_opt_ PSTR *LinkTarget,
    _Out_opt_ PBOOLEAN LeafMissing)
{
    FILE_NETWORK_OPEN_INFORMATION Information;
    UNICODE_STRING NtPath;
    PLX_MOUNT Mount;
    PCSTR Relative;
    NTSTATUS Status;
    LONG Error;

    if (LinkTarget != NULL)
        *LinkTarget = NULL;
    if (LeafMissing != NULL)
        *LeafMissing = FALSE;
    *Type = 0;

    Mount = LxMountFind(LxProcessNs(Process, LxNsMnt), Path, &Relative);
    *MountOut = Mount;
    *RelativeOut = Relative;
    if (Mount == NULL)
        return -LX_ENOENT;

    if (Mount->Kind == LxFsTmpfs)
        return LxTmpfsQuery(Mount, Relative, Type, LinkTarget);
    if (Mount->Kind != LxFsNt)
        return LxSynthQuery(Process, Mount, Relative, Type, LinkTarget);

    Error = LxNtPath(Mount, Relative, &NtPath);
    if (Error != 0)
        return Error;

    Status = LxNtQueryAttributes(&NtPath, &Information);
    if (!NT_SUCCESS(Status))
    {
        LxFreePaged(NtPath.Buffer);
        if (LeafMissing != NULL)
            *LeafMissing = (BOOLEAN)(Status == STATUS_OBJECT_NAME_NOT_FOUND);
        if (Status == STATUS_NOT_A_DIRECTORY)
            return -LX_ENOTDIR;
        Error = -LxStatusToErrno(Status);
        return (Error == -LX_ENOTDIR) ? -LX_ENOENT : Error;
    }

    if (Information.FileAttributes & FILE_ATTRIBUTE_DIRECTORY)
    {
        *Type = LX_S_IFDIR;
    }
    else if (Information.FileAttributes & FILE_ATTRIBUTE_SYSTEM)
    {
        HANDLE Handle;
        ULONG Mode, Uid, Gid;
        ULONG64 Device;

        *Type = LX_S_IFREG;
        if (LxNtOpenHandle(&NtPath, FILE_READ_EA, FILE_OPEN, 0, 0, &Handle) == 0)
        {
            if ((LxNtReadLxAttributes(Handle, &Mode, &Uid, &Gid, &Device) == 0) && (Mode != MAXULONG) &&
                ((Mode & LX_S_IFMT) != 0))
            {
                *Type = Mode & LX_S_IFMT;
            }
            ZwClose(Handle);
        }
        if ((*Type == LX_S_IFLNK) && (LinkTarget != NULL))
        {
            Error = LxNtReadLink(&NtPath, LinkTarget);
            if (Error != 0)
            {
                LxFreePaged(NtPath.Buffer);
                return Error;
            }
        }
    }
    else
    {
        *Type = LX_S_IFREG;
    }

    LxFreePaged(NtPath.Buffer);
    return 0;
}

LONG
LxDevptsForPtmx(
    _In_ PLX_PROCESS Process,
    _In_ PCSTR Path,
    _Out_ PLX_DEVPTS *Devpts)
{
    PCSTR Slash = strrchr(Path, '/'), Relative;
    PLX_MOUNT Mount;
    PSTR Pts;
    ULONG Type;
    LONG Error;

    *Devpts = NULL;
    if (Slash == NULL)
        return -LX_ENOENT;
    Pts = LxStrPrintf("%.*spts", (int)(Slash - Path + 1), Path);
    if (Pts == NULL)
        return -LX_ENOMEM;
    Error = LxNodeQuery(Process, Pts, &Mount, &Relative, &Type, NULL, NULL);
    if ((Error == 0) && ((Mount->Kind != LxFsDevpts) || (Relative[0] != '\0') || (Mount->Devpts == NULL)))
        Error = -LX_ENODEV;
    if (Error == 0)
        *Devpts = Mount->Devpts;
    LxFree(Pts);
    return Error;
}

static
LONG
LxLookupFinish(
    _In_ PLX_PROCESS Process,
    _Inout_ PLX_NODE Node,
    _In_ PSTR Path,
    _In_ BOOLEAN Exists,
    _In_ ULONG Type,
    _In_opt_ PSTR LinkTarget)
{
    PCSTR Relative;
    LONG Error;

    Node->Path = Path;
    Node->Exists = Exists;
    Node->Type = Type;
    Node->LinkTarget = LinkTarget;
    Node->Mount = LxMountFind(LxProcessNs(Process, LxNsMnt), Path, &Relative);
    Node->Relative = Relative;
    if ((Node->Mount != NULL) && (Node->Mount->Magic == LX_MAGIC_BPF) && (strchr(Relative, '.') != NULL))
    {
        LxNodeFree(Node);
        return -LX_EPERM;
    }
    if ((Node->Mount != NULL) && (Node->Mount->Kind == LxFsNt))
    {
        Error = LxNtPath(Node->Mount, Relative, &Node->NtPath);
        if (Error != 0)
        {
            LxNodeFree(Node);
            return Error;
        }
    }
    return 0;
}

static
PSTR
LxFileBasePath(
    _In_ PLX_FILE File)
{
    PSTR Path = NULL;

    if (File->PathGeneration != LxVfsDirRenameGeneration)
        Path = LxFileCurrentPath(File);
    return (Path != NULL) ? Path : LxStrDup(File->Path);
}

static
PSTR
LxFileLookupBase(
    _In_ PLX_PROCESS Process,
    _In_ PLX_FILE File,
    _Out_opt_ PBOOLEAN Foreign)
{
    PLX_NS Ns = LxProcessNs(Process, LxNsMnt);
    PLX_MOUNT Origin = File->Mount, Match = NULL;
    PSTR Path = LxFileBasePath(File), Rebased = NULL;
    PCSTR OriginRoot, Rest;
    PLIST_ENTRY Entry;
    BOOLEAN Found = FALSE;
    SIZE_T Length;

    if (Foreign != NULL)
        *Foreign = FALSE;
    if ((Path == NULL) || (Origin == NULL) || (Origin->Ns == NULL) || (Ns == NULL) || (Origin->Ns == Ns))
        return Path;
    Length = (strcmp(Origin->Target, "/") == 0) ? 0 : strlen(Origin->Target);
    if ((strncmp(Path, Origin->Target, Length) != 0) || ((Path[Length] != '\0') && (Path[Length] != '/')))
        return Path;
    Rest = Path + Length;
    OriginRoot = (Origin->Root != NULL) ? Origin->Root : "/";

    ExAcquireFastMutex(&Ns->Instance->Lock);
    for (Entry = Ns->Mnt.Mounts.Flink; Entry != &Ns->Mnt.Mounts; Entry = Entry->Flink)
    {
        PLX_MOUNT Mount = CONTAINING_RECORD(Entry, LX_MOUNT, Link);

        if ((Mount->Kind != Origin->Kind) || (Mount->Dev != Origin->Dev) || (Mount->Tmpfs != Origin->Tmpfs) ||
            (strcmp((Mount->Root != NULL) ? Mount->Root : "/", OriginRoot) != 0))
        {
            continue;
        }
        Found = TRUE;
        if (strcmp(Mount->Target, Origin->Target) == 0)
        {
            Match = NULL;
            break;
        }
        if (Match == NULL)
            Match = Mount;
    }
    if ((Foreign != NULL) && !Found)
        *Foreign = TRUE;
    if (Match != NULL)
    {
        if (strcmp(Match->Target, "/") == 0)
            Rebased = LxStrDup((Rest[0] != '\0') ? Rest : "/");
        else
            Rebased = LxStrPrintf("%s%s", Match->Target, Rest);
    }
    ExReleaseFastMutex(&Ns->Instance->Lock);

    if (Rebased == NULL)
        return Path;
    LxFree(Path);
    return Rebased;
}

static
LONG
LxLookupWalk(
    _In_ PLX_PROCESS Process,
    _In_ LONG DirFd,
    _In_ PCSTR Path,
    _In_ ULONG Flags,
    _Out_ PLX_NODE Node,
    _Out_ PBOOLEAN Synthetic)
{
    PSTR Current = NULL, Rest = NULL, Candidate = NULL, Normalized = NULL, Root = NULL, ProcRoot;
    SIZE_T PathLength = strlen(Path);
    ULONG Links = 0, Type = 0;
    PSTR LinkTarget = NULL;
    PLX_MOUNT Mount = NULL, StartMount = NULL;
    BOOLEAN LeafMissing;
    PCSTR Relative;
    LONG Error = 0;

    *Synthetic = FALSE;
    RtlZeroMemory(Node, sizeof(*Node));
    if (PathLength == 0)
        return -LX_ENOENT;
    if (PathLength >= LX_PATH_MAX)
        return -LX_ENAMETOOLONG;

    if ((PathLength > 1) && (Path[PathLength - 1] == '/'))
        Flags |= LX_LOOKUP_DIRECTORY | LX_LOOKUP_FOLLOW;

    if ((Path[0] == '/') && (Flags & LX_LOOKUP_BENEATH))
        return -LX_EXDEV;

    if (strncmp(Path, "/.lxcore-detached/", 18) == 0)
        ProcRoot = LxStrDup("/");
    else
        ProcRoot = LxProcessRoot(Process);
    if (ProcRoot == NULL)
        return -LX_ENOMEM;

    if ((Path[0] == '/') && !(Flags & LX_LOOKUP_IN_ROOT))
    {
        Current = LxStrDup(ProcRoot);
    }
    else if (DirFd == LX_AT_FDCWD)
    {
        Current = LxProcessCwd(Process);
    }
    else
    {
        PLX_FILE File = LxFdGet(Process, DirFd);

        if (File == NULL)
        {
            LxFree(ProcRoot);
            return -LX_EBADF;
        }
        if ((File->Type != LX_S_IFDIR) || (File->Path == NULL))
        {
            LxFileDereference(File);
            LxFree(ProcRoot);
            return -LX_ENOTDIR;
        }
        Current = LxFileLookupBase(Process, File, NULL);
        LxFileDereference(File);
    }
    if (Current == NULL)
    {
        LxFree(ProcRoot);
        return -LX_ENOMEM;
    }

    Normalized = LxAllocString(LX_PATH_MAX);
    if ((Normalized != NULL) && (Flags & (LX_LOOKUP_BENEATH | LX_LOOKUP_IN_ROOT)))
    {
        Root = LxStrDup(Current);
        if (Root == NULL)
        {
            LxFree(Normalized);
            Normalized = NULL;
        }
    }
    if (Normalized == NULL)
    {
        LxFree(Current);
        LxFree(ProcRoot);
        return -LX_ENOMEM;
    }
    if (Flags & LX_LOOKUP_NO_XDEV)
        StartMount = LxMountFind(LxProcessNs(Process, LxNsMnt), Current, &Relative);

    if ((strstr(Path, "..") == NULL) && !(Flags & LX_LOOKUP_RESOLVE))
    {
        PSTR Joined = (Path[0] != '/') ? LxPathJoin(Current, Path) :
                      (strcmp(ProcRoot, "/") == 0) ? LxStrDup(Path) : LxPathJoin(ProcRoot, Path + 1);

        if ((Joined != NULL) && (LxPathNormalize(Joined, Normalized) == 0))
        {
            Error = LxNodeQuery(Process, Normalized, &Mount, &Relative, &Type, &LinkTarget, &LeafMissing);
            if ((Mount != NULL) && ((Mount->Kind != LxFsNt) || Mount->Drive))
                *Synthetic = TRUE;
            if ((Error == -LX_ENOENT) && LeafMissing)
            {
                LxFree(Joined);
                LxFree(Current);
                LxFree(Root);
                LxFree(ProcRoot);
                if (!(Flags & LX_LOOKUP_CREATE))
                {
                    LxFree(Normalized);
                    return -LX_ENOENT;
                }
                return LxLookupFinish(Process, Node, Normalized, FALSE, 0, NULL);
            }
            if ((Error == 0) &&
                ((Type != LX_S_IFLNK) || !(Flags & LX_LOOKUP_FOLLOW) ||
                 ((LinkTarget == NULL) && LxMountIsSynthetic(Mount))))
            {
                LxFree(Joined);
                LxFree(Current);
                LxFree(Root);
                LxFree(ProcRoot);
                if ((Flags & LX_LOOKUP_DIRECTORY) && (Type != LX_S_IFDIR) && (Type != LX_S_IFLNK))
                {
                    LxFree(LinkTarget);
                    LxFree(Normalized);
                    return -LX_ENOTDIR;
                }
                return LxLookupFinish(Process, Node, Normalized, TRUE, Type, LinkTarget);
            }
            LxFree(LinkTarget);
            LinkTarget = NULL;
        }
        LxFree(Joined);
    }

    Rest = LxStrDup(Path);
    if (Rest == NULL)
    {
        LxFree(Current);
        LxFree(Normalized);
        LxFree(Root);
        LxFree(ProcRoot);
        return -LX_ENOMEM;
    }
    if (Rest[0] == '/')
    {
        LxFree(Current);
        Current = LxStrDup((Root != NULL) ? Root : ProcRoot);
        if (Current == NULL)
        {
            LxFree(Rest);
            LxFree(Normalized);
            LxFree(Root);
            LxFree(ProcRoot);
            return -LX_ENOMEM;
        }
    }

    for (;;)
    {
        PSTR Cursor = Rest, Component, NextRest;
        BOOLEAN Last;

        while (*Cursor == '/')
            Cursor++;
        if (*Cursor == '\0')
        {
            Error = LxNodeQuery(Process, Current, &Mount, &Relative, &Type, NULL, NULL);
            if ((Mount != NULL) && ((Mount->Kind != LxFsNt) || Mount->Drive))
                *Synthetic = TRUE;
            if (Error == 0)
            {
                if ((Flags & LX_LOOKUP_DIRECTORY) && (Type != LX_S_IFDIR))
                    Error = -LX_ENOTDIR;
                else
                {
                    LxFree(Rest);
                    LxFree(Normalized);
                    LxFree(Root);
                    LxFree(ProcRoot);
                    return LxLookupFinish(Process, Node, Current, TRUE, Type, NULL);
                }
            }
            break;
        }

        Component = Cursor;
        while ((*Cursor != '\0') && (*Cursor != '/'))
            Cursor++;
        NextRest = Cursor;
        if (*Cursor == '/')
            *Cursor++ = '\0';
        while (*Cursor == '/')
            Cursor++;
        Last = (*Cursor == '\0');
        NextRest = Cursor;

        if (strcmp(Component, ".") == 0)
        {
            RtlMoveMemory(Rest, NextRest, strlen(NextRest) + 1);
            continue;
        }
        if (strcmp(Component, "..") == 0)
        {
            PSTR Slash = strrchr(Current, '/');

            if (((Root != NULL) && (strcmp(Current, Root) == 0)) || (strcmp(Current, ProcRoot) == 0))
            {
                if ((Root != NULL) && (strcmp(Current, Root) == 0) && (Flags & LX_LOOKUP_BENEATH))
                {
                    Error = -LX_EXDEV;
                    break;
                }
                RtlMoveMemory(Rest, NextRest, strlen(NextRest) + 1);
                continue;
            }
            if ((Slash != NULL) && (Slash != Current))
                *Slash = '\0';
            else
                Current[1] = '\0';
            if ((StartMount != NULL) && (LxMountFind(LxProcessNs(Process, LxNsMnt), Current, &Relative) != StartMount))
            {
                Error = -LX_EXDEV;
                break;
            }
            RtlMoveMemory(Rest, NextRest, strlen(NextRest) + 1);
            continue;
        }
        if ((strlen(Component) > 255) || (strlen(Current) + 1 + strlen(Component) >= LX_PATH_MAX))
        {
            Error = -LX_ENAMETOOLONG;
            break;
        }

        Candidate = LxPathJoin(Current, Component);
        if (Candidate == NULL)
        {
            Error = -LX_ENOMEM;
            break;
        }

        Error = LxNodeQuery(Process, Candidate, &Mount, &Relative, &Type, &LinkTarget, NULL);
        if ((Mount != NULL) && ((Mount->Kind != LxFsNt) || Mount->Drive))
            *Synthetic = TRUE;
        if ((Mount != NULL) && (Mount->Magic == LX_MAGIC_BPF) && (strchr(Component, '.') != NULL))
        {
            Error = -LX_EPERM;
            break;
        }
        if (Error == -LX_ENOENT)
        {
            if (Last && (Flags & LX_LOOKUP_CREATE))
            {
                LxFree(Current);
                LxFree(Rest);
                LxFree(Normalized);
                LxFree(Root);
                LxFree(ProcRoot);
                return LxLookupFinish(Process, Node, Candidate, FALSE, 0, NULL);
            }
            break;
        }
        if (Error != 0)
            break;
        if ((StartMount != NULL) && (Mount != StartMount))
        {
            Error = -LX_EXDEV;
            break;
        }

        if ((Type == LX_S_IFLNK) && (LinkTarget == NULL) && LxMountIsSynthetic(Mount) &&
            (!Last || (Flags & LX_LOOKUP_FOLLOW)) &&
            !(Flags & (LX_LOOKUP_NO_MAGICLINKS | LX_LOOKUP_NO_SYMLINKS | LX_LOOKUP_BENEATH | LX_LOOKUP_IN_ROOT)))
        {
            LinkTarget = LxSynthFollowPath(Process, Mount, Relative);
        }

        if ((Type == LX_S_IFLNK) && (LinkTarget == NULL) && LxMountIsSynthetic(Mount))
        {
            if ((Flags & (LX_LOOKUP_NO_MAGICLINKS | LX_LOOKUP_NO_SYMLINKS | LX_LOOKUP_BENEATH | LX_LOOKUP_IN_ROOT)) &&
                (!Last || (Flags & LX_LOOKUP_FOLLOW)))
            {
                Error = -LX_ELOOP;
                break;
            }
            if (!Last)
            {
                Error = -LX_ENOTDIR;
                break;
            }
        }
        else if ((Type == LX_S_IFLNK) && (!Last || (Flags & LX_LOOKUP_FOLLOW)))
        {
            PSTR NewRest;
            SIZE_T TargetLength, RestLength;

            if (Flags & LX_LOOKUP_NO_SYMLINKS)
            {
                Error = -LX_ELOOP;
                break;
            }
            if ((++Links > LX_MAX_SYMLINKS) || (LinkTarget == NULL) || (LinkTarget[0] == '\0'))
            {
                Error = (Links > LX_MAX_SYMLINKS) ? -LX_ELOOP : -LX_ENOENT;
                break;
            }
            if ((LinkTarget[0] == '/') && (Flags & LX_LOOKUP_BENEATH))
            {
                Error = -LX_EXDEV;
                break;
            }

            TargetLength = strlen(LinkTarget);
            RestLength = strlen(NextRest);
            if (TargetLength + 1 + RestLength >= LX_PATH_MAX)
            {
                Error = -LX_ENAMETOOLONG;
                break;
            }
            NewRest = LxAlloc(TargetLength + RestLength + 2);
            if (NewRest == NULL)
            {
                Error = -LX_ENOMEM;
                break;
            }
            RtlCopyMemory(NewRest, LinkTarget, TargetLength);
            if (RestLength != 0)
            {
                NewRest[TargetLength] = '/';
                RtlCopyMemory(NewRest + TargetLength + 1, NextRest, RestLength + 1);
            }
            else
            {
                NewRest[TargetLength] = '\0';
            }

            LxFree(Rest);
            Rest = NewRest;
            if (LinkTarget[0] == '/')
            {
                LxFree(Current);
                if ((Root == NULL) && (strncmp(NewRest, "/.lxcore-detached/", 18) == 0))
                {
                    PSTR Inner = NewRest + 18;

                    while ((*Inner >= '0') && (*Inner <= '9'))
                        Inner++;
                    Current = LxAlloc((SIZE_T)(Inner - NewRest) + 1);
                    if (Current != NULL)
                    {
                        RtlCopyMemory(Current, NewRest, (SIZE_T)(Inner - NewRest));
                        Current[Inner - NewRest] = '\0';
                        Rest = LxStrDup(Inner);
                        LxFree(NewRest);
                        if (Rest == NULL)
                        {
                            LxFree(Current);
                            Current = NULL;
                        }
                    }
                }
                else
                {
                    Current = LxStrDup((Root != NULL) ? Root : ProcRoot);
                }
            }
            LxFree(LinkTarget);
            LinkTarget = NULL;
            LxFree(Candidate);
            Candidate = NULL;
            if (Current == NULL)
            {
                Error = -LX_ENOMEM;
                break;
            }
            continue;
        }

        if (Last)
        {
            LxFree(Current);
            LxFree(Rest);
            LxFree(Normalized);
            LxFree(Root);
            LxFree(ProcRoot);
            if ((Flags & LX_LOOKUP_DIRECTORY) && (Type != LX_S_IFDIR))
            {
                LxFree(LinkTarget);
                LxFree(Candidate);
                return -LX_ENOTDIR;
            }
            return LxLookupFinish(Process, Node, Candidate, TRUE, Type, LinkTarget);
        }

        if (Type != LX_S_IFDIR)
        {
            Error = -LX_ENOTDIR;
            break;
        }

        LxFree(LinkTarget);
        LinkTarget = NULL;
        LxFree(Current);
        Current = Candidate;
        Candidate = NULL;
        RtlMoveMemory(Rest, NextRest, strlen(NextRest) + 1);
    }

    LxFree(LinkTarget);
    LxFree(Candidate);
    LxFree(Current);
    LxFree(Rest);
    LxFree(Normalized);
    LxFree(Root);
    LxFree(ProcRoot);
    return (Error != 0) ? Error : -LX_ENOENT;
}

#define LX_VCACHE_BUCKETS   1024
#define LX_VCACHE_MAX       8192
#define LX_VCACHE_STAT_TTL  10000000LL
#define LX_VCACHE_LOOKUP    1
#define LX_VCACHE_STAT      2
#define LX_VCACHE_FILEID    3
#define LX_VCACHE_SEARCH    4
#define LX_VCACHE_SEARCH_FOLLOW 5

typedef struct _LX_VCACHE_ENTRY
{
    LIST_ENTRY Link;
    LIST_ENTRY Lru;
    PLX_INSTANCE Instance;
    PLX_NS Owner;
    ULONG Kind;
    ULONG Flags;
    ULONG Hash;
    LONG64 Generation;
    LONG64 ModeGeneration;
    LONG64 StatGeneration;
    LONG64 Time;
    LONG Error;
    BOOLEAN Exists;
    ULONG Type;
    PSTR Key;
    PSTR Resolved;
    PSTR LinkTarget;
    LX_STAT Stat;
    ULONG64 FileId;
} LX_VCACHE_ENTRY, *PLX_VCACHE_ENTRY;

static LIST_ENTRY LxVcacheBuckets[LX_VCACHE_BUCKETS];
static LIST_ENTRY LxVcacheLru;
static FAST_MUTEX LxVcacheLock;
static ULONG LxVcacheCount;
static volatile LONG64 LxVcacheGeneration = 1;
static volatile LONG64 LxVcacheModeGeneration = 1;
static volatile LONG64 LxVcacheStatGeneration = 1;

VOID
LxVcacheInitialize(VOID)
{
    ULONG Index;

    for (Index = 0; Index < LX_VCACHE_BUCKETS; Index++)
        InitializeListHead(&LxVcacheBuckets[Index]);
    InitializeListHead(&LxVcacheLru);
    ExInitializeFastMutex(&LxVcacheLock);
}

VOID
LxVcacheInvalidate(VOID)
{
    InterlockedIncrement64(&LxVcacheGeneration);
}

static
ULONG
LxVcacheHash(
    _In_ PLX_NS Owner,
    _In_ ULONG Kind,
    _In_ PCSTR Key)
{
    ULONG Hash = 2166136261UL ^ (ULONG)(ULONG_PTR)Owner ^ (Kind * 16777619UL);

    while (*Key != '\0')
    {
        Hash ^= (UCHAR)*Key++;
        Hash *= 16777619UL;
    }
    return Hash;
}

static
VOID
LxVcacheFreeEntry(
    _In_ PLX_VCACHE_ENTRY Entry)
{
    RemoveEntryList(&Entry->Link);
    RemoveEntryList(&Entry->Lru);
    LxVcacheCount--;
    LxFree(Entry->Key);
    LxFree(Entry->Resolved);
    LxFree(Entry->LinkTarget);
    LxFree(Entry);
}

static
PLX_VCACHE_ENTRY
LxVcacheFind(
    _In_ PLX_NS Owner,
    _In_ ULONG Kind,
    _In_ ULONG Flags,
    _In_ PCSTR Key,
    _In_ ULONG Hash)
{
    PLIST_ENTRY Bucket = &LxVcacheBuckets[Hash % LX_VCACHE_BUCKETS], Link;

    for (Link = Bucket->Flink; Link != Bucket; Link = Link->Flink)
    {
        PLX_VCACHE_ENTRY Entry = CONTAINING_RECORD(Link, LX_VCACHE_ENTRY, Link);

        if ((Entry->Hash == Hash) && (Entry->Owner == Owner) && (Entry->Kind == Kind) &&
            (Entry->Flags == Flags) && (strcmp(Entry->Key, Key) == 0))
        {
            return Entry;
        }
    }
    return NULL;
}

static
VOID
LxVcachePut(
    _In_ PLX_VCACHE_ENTRY New)
{
    PLX_VCACHE_ENTRY Old;

    ExAcquireFastMutex(&LxVcacheLock);
    Old = LxVcacheFind(New->Owner, New->Kind, New->Flags, New->Key, New->Hash);
    if (Old != NULL)
        LxVcacheFreeEntry(Old);
    while ((LxVcacheCount >= LX_VCACHE_MAX) && !IsListEmpty(&LxVcacheLru))
        LxVcacheFreeEntry(CONTAINING_RECORD(LxVcacheLru.Blink, LX_VCACHE_ENTRY, Lru));
    InsertHeadList(&LxVcacheBuckets[New->Hash % LX_VCACHE_BUCKETS], &New->Link);
    InsertHeadList(&LxVcacheLru, &New->Lru);
    LxVcacheCount++;
    ExReleaseFastMutex(&LxVcacheLock);
}

VOID
LxVcachePurgeInstance(
    _In_ PLX_INSTANCE Instance)
{
    PLIST_ENTRY Link, Next;

    ExAcquireFastMutex(&LxVcacheLock);
    for (Link = LxVcacheLru.Flink; Link != &LxVcacheLru; Link = Next)
    {
        PLX_VCACHE_ENTRY Entry = CONTAINING_RECORD(Link, LX_VCACHE_ENTRY, Lru);

        Next = Link->Flink;
        if (Entry->Instance == Instance)
            LxVcacheFreeEntry(Entry);
    }
    ExReleaseFastMutex(&LxVcacheLock);
}

VOID
LxVcachePurgeOwner(
    _In_ PLX_NS Owner)
{
    PLIST_ENTRY Link, Next;

    ExAcquireFastMutex(&LxVcacheLock);
    for (Link = LxVcacheLru.Flink; Link != &LxVcacheLru; Link = Next)
    {
        PLX_VCACHE_ENTRY Entry = CONTAINING_RECORD(Link, LX_VCACHE_ENTRY, Lru);

        Next = Link->Flink;
        if (Entry->Owner == Owner)
            LxVcacheFreeEntry(Entry);
    }
    ExReleaseFastMutex(&LxVcacheLock);
}

VOID
LxVcacheInvalidatePath(
    _In_opt_ PLX_NS Owner,
    _In_ PCSTR Path)
{
    ULONG Hash;
    PLX_VCACHE_ENTRY Entry;

    InterlockedIncrement64(&LxVcacheStatGeneration);
    if (Owner == NULL)
        return;
    Hash = LxVcacheHash(Owner, LX_VCACHE_STAT, Path);
    ExAcquireFastMutex(&LxVcacheLock);
    Entry = LxVcacheFind(Owner, LX_VCACHE_STAT, 0, Path, Hash);
    if (Entry != NULL)
        LxVcacheFreeEntry(Entry);
    ExReleaseFastMutex(&LxVcacheLock);
}

static
ULONG64
LxVcacheGetFileId(
    _In_ PLX_PROCESS Process,
    _In_ PCSTR Path)
{
    PLX_NS Owner = LxProcessNs(Process, LxNsMnt);
    ULONG Hash = LxVcacheHash(Owner, LX_VCACHE_FILEID, Path);
    LONG64 Generation = LxVcacheGeneration;
    PLX_VCACHE_ENTRY Entry;
    ULONG64 FileId = 0;

    ExAcquireFastMutex(&LxVcacheLock);
    Entry = LxVcacheFind(Owner, LX_VCACHE_FILEID, 0, Path, Hash);
    if ((Entry != NULL) && (Entry->Generation == Generation))
        FileId = Entry->FileId;
    ExReleaseFastMutex(&LxVcacheLock);
    return FileId;
}

static
VOID
LxVcachePutFileId(
    _In_ PLX_PROCESS Process,
    _In_ PCSTR Path,
    _In_ LONG64 Generation,
    _In_ ULONG64 FileId)
{
    PLX_VCACHE_ENTRY Entry = LxAlloc(sizeof(*Entry));

    if (Entry == NULL)
        return;
    Entry->Instance = Process->Instance;
    Entry->Owner = LxProcessNs(Process, LxNsMnt);
    Entry->Kind = LX_VCACHE_FILEID;
    Entry->Hash = LxVcacheHash(Entry->Owner, LX_VCACHE_FILEID, Path);
    Entry->Generation = Generation;
    Entry->FileId = FileId;
    Entry->Key = LxStrDup(Path);
    if (Entry->Key == NULL)
    {
        LxFree(Entry);
        return;
    }
    LxVcachePut(Entry);
}

static
PSTR
LxLookupCacheKey(
    _In_ PLX_PROCESS Process,
    _In_ LONG DirFd,
    _In_ PCSTR Path)
{
    PSTR Base, Joined, Key;

    if ((Path[0] == '\0') || (strstr(Path, "..") != NULL))
        return NULL;
    if (Path[0] == '/')
    {
        PSTR Root = (strncmp(Path, "/.lxcore-detached/", 18) == 0) ? LxStrDup("/") : LxProcessRoot(Process);

        if (Root == NULL)
            return NULL;
        Joined = (strcmp(Root, "/") == 0) ? LxStrDup(Path) : LxPathJoin(Root, Path + 1);
        LxFree(Root);
    }
    else
    {
        if (DirFd == LX_AT_FDCWD)
        {
            Base = LxProcessCwd(Process);
        }
        else
        {
            PLX_FILE File = LxFdGet(Process, DirFd);

            if (File == NULL)
                return NULL;
            Base = ((File->Type == LX_S_IFDIR) && (File->Path != NULL) && (File->Path[0] == '/')) ?
                   LxFileLookupBase(Process, File, NULL) : NULL;
            LxFileDereference(File);
        }
        if (Base == NULL)
            return NULL;
        Joined = LxPathJoin(Base, Path);
        LxFree(Base);
    }
    if (Joined == NULL)
        return NULL;
    Key = LxAllocString(LX_PATH_MAX);
    if ((Key != NULL) && (LxPathNormalize(Joined, Key) != 0))
    {
        LxFree(Key);
        Key = NULL;
    }
    LxFree(Joined);
    return Key;
}

static
PSTR
LxLookupSearchKey(
    _In_ PLX_PROCESS Process,
    _In_ PCSTR Dir,
    _In_ PCSTR Path,
    _In_ BOOLEAN WholePath)
{
    PLX_CRED Cred = LxProcessCred(Process);
    static const CHAR Digits[] = "0123456789abcdef";
    ULONG64 Values[7 + RTL_NUMBER_OF(Cred->Groups)];
    SIZE_T DirLength = strlen(Dir), PathLength = strlen(Path), Size, Used;
    ULONG Count = 0, Index;
    PSTR Key;

    while (!WholePath && (PathLength > 0) && (Path[PathLength - 1] == '/'))
        PathLength--;
    while (!WholePath && (PathLength > 0) && (Path[PathLength - 1] != '/'))
        PathLength--;
    Values[Count++] = DirLength;
    Values[Count++] = PathLength;
    Values[Count++] = Cred->Fsuid;
    Values[Count++] = Cred->Fsgid;
    Values[Count++] = Cred->CapEffective;
    Values[Count++] = (ULONG64)(ULONG_PTR)LxCredUserNs(Process);
    Values[Count++] = Cred->GroupCount;
    for (Index = 0; (Index < Cred->GroupCount) && (Index < RTL_NUMBER_OF(Cred->Groups)); Index++)
        Values[Count++] = Cred->Groups[Index];
    Size = (Count * 17) + DirLength + PathLength + 3;
    Key = LxAllocString(Size);
    if (Key == NULL)
        return NULL;
    Used = 0;
    for (Index = 0; Index < Count; Index++)
    {
        ULONG64 Value = Values[Index];
        LONG Shift;

        for (Shift = 60; Shift >= 0; Shift -= 4)
            Key[Used++] = Digits[(Value >> Shift) & 15];
        Key[Used++] = ',';
    }
    Key[Used++] = '\n';
    RtlCopyMemory(Key + Used, Dir, DirLength);
    Used += DirLength;
    Key[Used++] = '\n';
    RtlCopyMemory(Key + Used, Path, PathLength);
    Used += PathLength;
    Key[Used] = '\0';
    return Key;
}

static
LONG
LxLookupSearchNode(
    _In_ PLX_PROCESS Process,
    _In_ PCSTR Path,
    _In_ BOOLEAN Search,
    _Out_ PBOOLEAN Found,
    _Out_ PSTR *LinkTarget)
{
    PSTR Copy = LxStrDup(Path);
    LX_NODE Node;
    LX_STAT Stat;
    LONG Error = 0;

    *Found = FALSE;
    *LinkTarget = NULL;
    if (Copy == NULL)
        return -LX_ENOMEM;
    RtlZeroMemory(&Node, sizeof(Node));
    Error = LxLookupFinish(Process, &Node, Copy, TRUE, LX_S_IFDIR, NULL);
    if (Error != 0)
        return (Error == -LX_ENOMEM) ? Error : 0;
    if (Node.Mount != NULL)
        Error = LxVfsStatNode(Process, &Node, &Stat);
    if (Error != 0)
    {
        Error = (Error == -LX_ENOMEM) ? Error : 0;
    }
    else if (Node.Mount != NULL)
    {
        BOOLEAN Walkable = (Node.Mount->Kind == LxFsNt) || (Node.Mount->Kind == LxFsTmpfs);

        if ((Stat.Mode & LX_S_IFMT) == LX_S_IFDIR)
        {
            if (Search)
                Error = LxPermission(Process, Stat.Mode, Stat.Uid, Stat.Gid, LX_MAY_EXEC);
            *Found = Search && Walkable;
        }
        else if (Walkable && ((Stat.Mode & LX_S_IFMT) == LX_S_IFLNK))
        {
            LONG LinkError;

            Node.Type = LX_S_IFLNK;
            LinkError = LxVfsReadlink(Process, &Node, LinkTarget);
            if (LinkError == -LX_ENOMEM)
                Error = LinkError;
            *Found = (LinkError == 0) && (*LinkTarget)[0] != '\0';
            if (!*Found)
            {
                LxFree(*LinkTarget);
                *LinkTarget = NULL;
            }
        }
    }
    LxNodeFree(&Node);
    return Error;
}

static
LONG
LxLookupSearchJoin(
    _In_ PCSTR Base,
    _In_ PCSTR Name,
    _Out_ PSTR *Path)
{
    *Path = LxPathJoin(Base, Name);
    if ((*Path != NULL) || (strlen(Base) + 1 + strlen(Name) >= LX_PATH_MAX))
        return 0;
    return -LX_ENOMEM;
}

static
LONG
LxLookupMaySearch(
    _In_ PLX_PROCESS Process,
    _In_ LONG DirFd,
    _In_ PCSTR Path,
    _In_ ULONG Flags)
{
    PCSTR Cursor = Path;
    PSTR Dir, Root, Key = NULL, Start = NULL, Rest = NULL;
    BOOLEAN Checked = FALSE, Complete = TRUE;
    ULONG Links = 0;
    SIZE_T PathLength = strlen(Path);
    BOOLEAN Follow = (Flags & LX_LOOKUP_FOLLOW) || ((PathLength != 0) && (Path[PathLength - 1] == '/'));
    ULONG Kind = Follow ? LX_VCACHE_SEARCH_FOLLOW : LX_VCACHE_SEARCH;
    ULONG Fsuid = LxProcessCred(Process)->Fsuid;
    LONG64 Generation = LxVcacheGeneration, ModeGeneration = LxVcacheModeGeneration;
    PLX_NS Owner = LxProcessNs(Process, LxNsMnt);
    ULONG Hash = 0;
    LONG Error = 0;

    if ((LxCredUserNs(Process)->Parent == NULL) &&
        (LxCapable(Process, LX_CAP_DAC_OVERRIDE) || LxCapable(Process, LX_CAP_DAC_READ_SEARCH)))
    {
        return 0;
    }
    while (*Cursor == '/')
        Cursor++;
    if (*Cursor == '\0')
        return 0;
    Cursor = Path;
    Root = (strncmp(Path, "/.lxcore-detached/", 18) == 0) ? LxStrDup("/") : LxProcessRoot(Process);
    if (Root == NULL)
        return -LX_ENOMEM;
    if (Path[0] == '/')
    {
        Dir = LxStrDup(Root);
    }
    else if (DirFd == LX_AT_FDCWD)
    {
        Dir = LxProcessCwd(Process);
    }
    else
    {
        PLX_FILE File = LxFdGet(Process, DirFd);
        BOOLEAN IsDirectory = (File != NULL) && (File->Type == LX_S_IFDIR) && (File->Path != NULL);

        Dir = IsDirectory ? LxFileLookupBase(Process, File, NULL) : NULL;
        if (File != NULL)
            LxFileDereference(File);
        if (!IsDirectory)
        {
            LxFree(Root);
            return 0;
        }
    }
    if (Dir == NULL)
    {
        LxFree(Root);
        return -LX_ENOMEM;
    }
    if ((Owner != NULL) && (strstr(Path, "..") == NULL))
        Key = LxLookupSearchKey(Process, Dir, Path, Follow);
    if (Key != NULL)
    {
        LONG64 Now = (LONG64)KeQueryInterruptTime();
        PLX_VCACHE_ENTRY Entry;
        BOOLEAN Hit = FALSE;

        Hash = LxVcacheHash(Owner, Kind, Key);
        ExAcquireFastMutex(&LxVcacheLock);
        Entry = LxVcacheFind(Owner, Kind, Fsuid, Key, Hash);
        if ((Entry != NULL) && (Entry->Generation == Generation) && (Entry->ModeGeneration == ModeGeneration) &&
            (Now - Entry->Time < LX_VCACHE_STAT_TTL))
        {
            Hit = TRUE;
            RemoveEntryList(&Entry->Lru);
            InsertHeadList(&LxVcacheLru, &Entry->Lru);
        }
        ExReleaseFastMutex(&LxVcacheLock);
        if (Hit)
        {
            LxFree(Key);
            LxFree(Dir);
            LxFree(Root);
            return 0;
        }
        Start = LxStrDup(Dir);
        if (Start == NULL)
        {
            LxFree(Key);
            Key = NULL;
        }
    }

    for (;;)
    {
        CHAR Name[256];
        PCSTR Component;
        SIZE_T Length;
        BOOLEAN Found, Final;
        PSTR Next, Target = NULL;

        while (*Cursor == '/')
            Cursor++;
        if (*Cursor == '\0')
            break;
        Component = Cursor;
        while ((*Cursor != '\0') && (*Cursor != '/'))
            Cursor++;
        Length = (SIZE_T)(Cursor - Component);
        if (!Checked)
        {
            Error = LxLookupSearchNode(Process, Dir, TRUE, &Found, &Target);
            if (!Found)
                Complete = FALSE;
            if (Error != 0)
                break;
            Checked = TRUE;
        }
        while ((Target == NULL) && (*Cursor == '/'))
            Cursor++;
        Final = (Target == NULL) && (*Cursor == '\0');
        if (Final && Follow && (Length < sizeof(Name)) &&
            !((Length == 1) && (Component[0] == '.')) && !((Length == 2) && (Component[0] == '.') && (Component[1] == '.')))
        {
            RtlCopyMemory(Name, Component, Length);
            Name[Length] = '\0';
            Error = LxLookupSearchJoin(Dir, Name, &Next);
            if (Next != NULL)
            {
                Error = LxLookupSearchNode(Process, Next, FALSE, &Found, &Target);
                LxFree(Next);
            }
            else
            {
                Complete = FALSE;
            }
            if (Error != 0)
                break;
            if (Target != NULL)
                Component = Cursor;
        }
        if (Target != NULL)
        {
            Next = NULL;
            if (++Links <= LX_MAX_SYMLINKS)
            {
                if (*Component != '\0')
                {
                    Error = LxLookupSearchJoin(Target, Component, &Next);
                }
                else
                {
                    Next = LxStrDup(Target);
                    Error = (Next != NULL) ? 0 : -LX_ENOMEM;
                }
            }
            if (Next == NULL)
            {
                LxFree(Target);
                Complete = FALSE;
                break;
            }
            if (Target[0] == '/')
            {
                LxFree(Dir);
                Dir = LxStrDup(Root);
                Checked = FALSE;
            }
            else if (!Final)
            {
                PSTR Slash = strrchr(Dir, '/');

                if ((Slash != NULL) && (Slash != Dir))
                    *Slash = '\0';
                else
                    Dir[1] = '\0';
            }
            LxFree(Target);
            LxFree(Rest);
            Rest = Next;
            Cursor = Rest;
            if (Dir == NULL)
            {
                Error = -LX_ENOMEM;
                break;
            }
            continue;
        }
        if (Final)
            break;
        if (Length >= sizeof(Name))
        {
            Complete = FALSE;
            break;
        }
        if ((Length == 1) && (Component[0] == '.'))
            continue;
        if ((Length == 2) && (Component[0] == '.') && (Component[1] == '.'))
        {
            PSTR Slash = strrchr(Dir, '/');

            if (strcmp(Dir, Root) == 0)
                continue;
            if ((Slash != NULL) && (Slash != Dir))
                *Slash = '\0';
            else
                Dir[1] = '\0';
            Checked = FALSE;
            continue;
        }
        RtlCopyMemory(Name, Component, Length);
        Name[Length] = '\0';
        Error = LxLookupSearchJoin(Dir, Name, &Next);
        if (Next == NULL)
        {
            Complete = FALSE;
            break;
        }
        LxFree(Dir);
        Dir = Next;
        Checked = FALSE;
    }
    if ((Key != NULL) && (Error == 0) && Complete)
    {
        PSTR Check = LxLookupSearchKey(Process, Start, Path, Follow);
        PLX_VCACHE_ENTRY Entry = ((Check != NULL) && (strcmp(Check, Key) == 0)) ? LxAlloc(sizeof(*Entry)) : NULL;

        LxFree(Check);
        if (Entry != NULL)
        {
            Entry->Instance = Process->Instance;
            Entry->Owner = Owner;
            Entry->Kind = Kind;
            Entry->Flags = Fsuid;
            Entry->Hash = Hash;
            Entry->Generation = Generation;
            Entry->ModeGeneration = ModeGeneration;
            Entry->Time = (LONG64)KeQueryInterruptTime();
            Entry->Key = Key;
            Key = NULL;
            LxVcachePut(Entry);
        }
    }
    LxFree(Start);
    LxFree(Key);
    LxFree(Rest);
    LxFree(Dir);
    LxFree(Root);
    return Error;
}

static
LONG
LxLookupIn(
    _In_ PLX_PROCESS Process,
    _In_ LONG DirFd,
    _In_ PCSTR Path,
    _In_ ULONG Flags,
    _Out_ PLX_NODE Node)
{
    PLX_INSTANCE Instance = Process->Instance;
    PLX_NS Owner = LxProcessNs(Process, LxNsMnt);
    SIZE_T Length = strlen(Path);
    ULONG KeyFlags = Flags;
    LONG64 Generation = LxVcacheGeneration;
    PLX_VCACHE_ENTRY Entry;
    BOOLEAN Synthetic;
    PSTR Key;
    LONG Error;

    if ((Length > 1) && (Path[Length - 1] == '/'))
        KeyFlags |= 0x80000000;
    Error = LxLookupMaySearch(Process, DirFd, Path, Flags);
    if (Error != 0)
    {
        RtlZeroMemory(Node, sizeof(*Node));
        return Error;
    }
    Key = LxLookupCacheKey(Process, DirFd, Path);
    if (Key != NULL)
    {
        ULONG Hash = LxVcacheHash(Owner, LX_VCACHE_LOOKUP, Key);
        PSTR Resolved = NULL, LinkTarget = NULL;
        BOOLEAN Hit = FALSE, Exists = FALSE;
        ULONG Type = 0;

        ExAcquireFastMutex(&LxVcacheLock);
        Entry = LxVcacheFind(Owner, LX_VCACHE_LOOKUP, KeyFlags, Key, Hash);
        if ((Entry != NULL) && (Entry->Generation == Generation))
        {
            Hit = TRUE;
            Error = Entry->Error;
            Exists = Entry->Exists;
            Type = Entry->Type;
            if (Error == 0)
            {
                Resolved = LxStrDup(Entry->Resolved);
                LinkTarget = (Entry->LinkTarget != NULL) ? LxStrDup(Entry->LinkTarget) : NULL;
                if ((Resolved == NULL) || ((Entry->LinkTarget != NULL) && (LinkTarget == NULL)))
                    Hit = FALSE;
            }
            if (Hit)
            {
                RemoveEntryList(&Entry->Lru);
                InsertHeadList(&LxVcacheLru, &Entry->Lru);
            }
        }
        ExReleaseFastMutex(&LxVcacheLock);

        if (Hit)
        {
            LxFree(Key);
            RtlZeroMemory(Node, sizeof(*Node));
            if (Error != 0)
                return Error;
            return LxLookupFinish(Process, Node, Resolved, Exists, Type, LinkTarget);
        }
        LxFree(Resolved);
        LxFree(LinkTarget);

        Error = LxLookupWalk(Process, DirFd, Path, Flags, Node, &Synthetic);
        if (!Synthetic && ((Error == 0) || (Error == -LX_ENOENT) || (Error == -LX_ENOTDIR)) &&
            ((Error != 0) || ((Node->Mount != NULL) && (Node->Mount->Kind == LxFsNt))))
        {
            Entry = LxAlloc(sizeof(*Entry));
            if (Entry != NULL)
            {
                Entry->Instance = Instance;
                Entry->Owner = Owner;
                Entry->Kind = LX_VCACHE_LOOKUP;
                Entry->Flags = KeyFlags;
                Entry->Hash = Hash;
                Entry->Generation = Generation;
                Entry->Error = Error;
                Entry->Key = Key;
                Key = NULL;
                if (Error == 0)
                {
                    Entry->Exists = Node->Exists;
                    Entry->Type = Node->Type;
                    Entry->Resolved = LxStrDup(Node->Path);
                    Entry->LinkTarget = (Node->LinkTarget != NULL) ? LxStrDup(Node->LinkTarget) : NULL;
                }
                if ((Error == 0) && ((Entry->Resolved == NULL) || ((Node->LinkTarget != NULL) && (Entry->LinkTarget == NULL))))
                {
                    LxFree(Entry->Resolved);
                    LxFree(Entry->LinkTarget);
                    LxFree(Entry->Key);
                    LxFree(Entry);
                }
                else
                {
                    LxVcachePut(Entry);
                }
            }
        }
        LxFree(Key);
        return Error;
    }

    return LxLookupWalk(Process, DirFd, Path, Flags, Node, &Synthetic);
}

static
PLX_NS
LxLookupDirNamespace(
    _In_ PLX_PROCESS Process,
    _In_ LONG DirFd)
{
    PLX_FILE File = LxFdGet(Process, DirFd);
    PLX_NS Ns = NULL;
    BOOLEAN Foreign = FALSE;
    PSTR Base;

    if (File == NULL)
        return NULL;
    if ((File->Type == LX_S_IFDIR) && (File->Path != NULL) && (File->Path[0] == '/'))
    {
        Base = LxFileLookupBase(Process, File, &Foreign);
        LxFree(Base);
        if (Foreign)
        {
            Ns = File->Mount->Ns;
            LxNsReference(Ns);
        }
    }
    LxFileDereference(File);
    return Ns;
}

LONG
LxLookup(
    _In_ PLX_PROCESS Process,
    _In_ LONG DirFd,
    _In_ PCSTR Path,
    _In_ ULONG Flags,
    _Out_ PLX_NODE Node)
{
    PLX_THREAD Thread = LxCurrentThread();
    PLX_NS Detour = NULL, Saved;
    LONG Error;

    if ((Path[0] != '/') && (DirFd != LX_AT_FDCWD) && (Thread != NULL) && (Thread->Process == Process))
        Detour = LxLookupDirNamespace(Process, DirFd);
    if (Detour == NULL)
        return LxLookupIn(Process, DirFd, Path, Flags, Node);

    Saved = Thread->NsOverride[LxNsMnt];
    Thread->NsOverride[LxNsMnt] = Detour;
    Error = LxLookupIn(Process, DirFd, Path, Flags, Node);
    Thread->NsOverride[LxNsMnt] = Saved;
    LxNsDereference(Detour);
    return Error;
}

static
ULONG
LxOpenFileFlags(
    _In_ ULONG Flags)
{
    if (Flags & LX_O_PATH)
        return LX_O_PATH;
    return Flags & (LX_O_ACCMODE | LX_O_APPEND | LX_O_NONBLOCK | LX_O_SYNC);
}

static
LONG
LxVfsOpenTmpfs(
    _In_ PLX_PROCESS Process,
    _Inout_ PLX_NODE Node,
    _In_ ULONG Flags,
    _In_ ULONG Mode,
    _Out_ PLX_FILE *Result)
{
    LONG Generation = LxVfsDirRenameGeneration;
    PLX_TMPFS_INODE Inode = NULL;
    BOOLEAN Created = FALSE;
    ULONG Type = Node->Type;
    PLX_FILE File;
    LONG Error;

    if (Node->Exists)
    {
        if ((Flags & LX_O_CREAT) && (Flags & LX_O_EXCL))
            return -LX_EEXIST;
        Error = LxTmpfsLookup(Node->Mount, Node->Relative, &Inode);
        if (Error != 0)
            return Error;
    }
    else
    {
        ULONG NewMode = LX_S_IFREG | (Mode & ~Process->Umask & 07777), Uid, Gid;

        if (!(Flags & LX_O_CREAT))
            return -LX_ENOENT;
        if (Node->Mount->Flags & LX_MS_RDONLY)
            return -LX_EROFS;
        LxVfsNewOwner(Process, Node->Path, &NewMode, &Uid, &Gid);
        Error = LxTmpfsCreateNode(Node->Mount, Node->Relative, NewMode, Uid, Gid, 0, NULL, &Inode);
        if ((Error == -LX_EEXIST) && !(Flags & LX_O_EXCL))
            Error = LxTmpfsLookup(Node->Mount, Node->Relative, &Inode);
        else if (Error == 0)
            Created = TRUE;
        if (Error != 0)
            return Error;
        Type = LX_S_IFREG;
    }

    if (!(Flags & LX_O_PATH))
    {
        ULONG FileMode, Uid, Gid;
        ULONG64 Device;

        LxTmpfsInodeAttributes(Inode, &FileMode, &Uid, &Gid, &Device);
        Type = FileMode & LX_S_IFMT;
        switch (Type)
        {
            case LX_S_IFLNK:
                Error = -LX_ELOOP;
                break;

            case LX_S_IFDIR:
                if (!(Flags & LX_O_PATH) &&
                    (((Flags & LX_O_ACCMODE) != LX_O_RDONLY) || (Flags & LX_O_TRUNC) ||
                     ((Flags & (LX_O_CREAT | LX_O_DIRECTORY)) == LX_O_CREAT)))
                {
                    Error = -LX_EISDIR;
                }
                break;

            case LX_S_IFCHR:
            case LX_S_IFBLK:
            {
                ULONG Access = ((Flags & LX_O_ACCMODE) == LX_O_WRONLY) ? 4 :
                               ((Flags & LX_O_ACCMODE) == LX_O_RDWR) ? 6 : 2;

                if (Node->Mount->Flags & LX_MS_NODEV)
                {
                    Error = -LX_EACCES;
                    break;
                }
                Error = LxBpfDeviceCheck(Process, Type == LX_S_IFBLK, (ULONG)(Device >> 32), (ULONG)Device, Access);
                if (Error != 0)
                    break;
                Error = LxDeviceOpen(Process, Device, Flags, Node->Path, &File);
                if (Error != 0)
                    break;
                File->Mount = Node->Mount;
                File->Ino = LxTmpfsInodeId(Inode);
                LxTmpfsInodeDereference(Inode);
                *Result = File;
                return 0;
            }

            case LX_S_IFIFO:
                LxTmpfsInodeDereference(Inode);
                return LxFifoOpen(Process, Node, Flags, Result);

            case LX_S_IFSOCK:
                Error = -LX_ENXIO;
                break;

            default:
                if ((Flags & LX_O_DIRECTORY) && (Type != LX_S_IFDIR))
                    Error = -LX_ENOTDIR;
                break;
        }
        if ((Error == 0) && (Flags & LX_O_TRUNC) && (Type == LX_S_IFREG))
            Error = LxTmpfsInodeTruncate(Inode, 0);
    }
    else if ((Flags & LX_O_DIRECTORY) && (Type != LX_S_IFDIR))
    {
        Error = -LX_ENOTDIR;
    }
    if (Error == 0)
        Error = LxTmpfsOpenFile(Inode, LxOpenFileFlags(Flags), &File);
    LxTmpfsInodeDereference(Inode);
    if (Error != 0)
        return Error;

    File->Path = LxStrDup(Node->Path);
    File->Mount = Node->Mount;
    File->PathGeneration = Generation;
    if (File->Path == NULL)
    {
        LxFileDereference(File);
        return -LX_ENOMEM;
    }
    if (Created)
    {
        LxVcacheInvalidate();
        LxInotifyEvent(Process, Node->Path, 0x00000100, FALSE);
    }
    *Result = File;
    return 0;
}

LONG
LxVfsOpenNode(
    _In_ PLX_PROCESS Process,
    _Inout_ PLX_NODE Node,
    _In_ ULONG Flags,
    _In_ ULONG Mode,
    _Out_ PLX_FILE *Result)
{
    LONG Generation = LxVfsDirRenameGeneration;
    LONG64 CacheGeneration = LxVcacheGeneration;
    ULONG Disposition, Options = 0;
    ACCESS_MASK Access;
    HANDLE Handle, Root;
    NTSTATUS Status;
    ULONG64 FileId;
    PLX_FILE File;
    LONG Error;

    *Result = NULL;

    if (Node->Mount == NULL)
        return -LX_ENOENT;

    if (Node->Mount->Kind == LxFsTmpfs)
        return LxVfsOpenTmpfs(Process, Node, Flags, Mode, Result);
    if (Node->Mount->Kind != LxFsNt)
    {
        if (!Node->Exists && (Node->Mount->Kind == LxFsMqueue) && (Flags & LX_O_CREAT))
        {
            return LxMqOpenNamed(Process, Node->Mount->NsFile, (Node->Relative[0] == '/') ? Node->Relative + 1 : Node->Relative,
                                 Flags, Mode, NULL, Node->Path, Result);
        }
        if (!Node->Exists)
            return (Flags & LX_O_CREAT) ? -LX_EACCES : -LX_ENOENT;
        return LxSynthOpen(Process, Node, Flags, Result);
    }

    if (Node->Exists)
    {
        if ((Flags & LX_O_CREAT) && (Flags & LX_O_EXCL))
            return -LX_EEXIST;

        switch (Node->Type)
        {
            case LX_S_IFLNK:
                if (!(Flags & LX_O_PATH))
                    return -LX_ELOOP;
                break;

            case LX_S_IFDIR:
                if (!(Flags & LX_O_PATH) &&
                    (((Flags & LX_O_ACCMODE) != LX_O_RDONLY) || (Flags & LX_O_TRUNC) ||
                     ((Flags & (LX_O_CREAT | LX_O_DIRECTORY)) == LX_O_CREAT)))
                {
                    return -LX_EISDIR;
                }
                break;

            case LX_S_IFCHR:
            case 0060000:
                if (!(Flags & LX_O_PATH))
                {
                    FILE_INTERNAL_INFORMATION Internal;
                    IO_STATUS_BLOCK Iosb;
                    ULONG ModeValue, Uid, Gid;
                    ULONG64 Device = MAXULONG64;

                    Internal.IndexNumber.QuadPart = 0;
                    if (LxNtOpenHandle(&Node->NtPath, FILE_READ_EA | FILE_READ_ATTRIBUTES, FILE_OPEN, 0, 0, &Handle) == 0)
                    {
                        LxNtReadLxAttributes(Handle, &ModeValue, &Uid, &Gid, &Device);
                        if (!NT_SUCCESS(ZwQueryInformationFile(Handle, &Iosb, &Internal, sizeof(Internal),
                                                               FileInternalInformation)))
                        {
                            Internal.IndexNumber.QuadPart = 0;
                        }
                        ZwClose(Handle);
                    }
                    if (Device != MAXULONG64)
                    {
                        ULONG Access = ((Flags & LX_O_ACCMODE) == LX_O_WRONLY) ? 4 :
                                       ((Flags & LX_O_ACCMODE) == LX_O_RDWR) ? 6 : 2;

                        Error = LxBpfDeviceCheck(Process, Node->Type == 0060000, (ULONG)(Device >> 32), (ULONG)Device,
                                                 Access);
                        if (Error != 0)
                            return Error;
                    }
                    Error = LxDeviceOpen(Process, Device, Flags, Node->Path, &File);
                    if (Error != 0)
                        return Error;
                    File->Mount = Node->Mount;
                    if (Internal.IndexNumber.QuadPart != 0)
                        File->Ino = (ULONG64)Internal.IndexNumber.QuadPart;
                    *Result = File;
                    return 0;
                }
                break;

            case LX_S_IFIFO:
                if (!(Flags & LX_O_PATH))
                    return LxFifoOpen(Process, Node, Flags, Result);
                break;

            case 0140000:
                if (!(Flags & LX_O_PATH))
                    return -LX_ENXIO;
                break;

            default:
                break;
        }
    }
    else
    {
        if (!(Flags & LX_O_CREAT))
            return -LX_ENOENT;
        if (Node->Mount->Flags & LX_MS_RDONLY)
            return -LX_EROFS;
    }

    if (Flags & LX_O_PATH)
    {
        Access = FILE_READ_ATTRIBUTES | FILE_READ_EA;
    }
    else
    {
        switch (Flags & LX_O_ACCMODE)
        {
            case LX_O_WRONLY:
                Access = FILE_GENERIC_WRITE | FILE_READ_ATTRIBUTES | FILE_READ_EA;
                break;
            case LX_O_RDWR:
                Access = FILE_GENERIC_READ | FILE_GENERIC_WRITE;
                break;
            default:
                Access = FILE_GENERIC_READ;
                if (!Node->Exists || !Node->Mount->Drive)
                    Access |= FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES;
                break;
        }
    }

    if (!Node->Exists)
        Disposition = FILE_CREATE;
    else if ((Flags & LX_O_TRUNC) && (Node->Type == LX_S_IFREG))
    {
        Disposition = FILE_OVERWRITE;
        Access |= FILE_WRITE_DATA;
    }
    else
        Disposition = FILE_OPEN;

    if (!Node->Exists)
        Options |= FILE_NON_DIRECTORY_FILE;
    if (Flags & LX_O_DIRECTORY)
        Options |= FILE_DIRECTORY_FILE;

    if ((Flags & LX_O_SYNC) && !(Flags & LX_O_PATH) && (!Node->Exists || Node->Type == LX_S_IFREG))
        Options |= FILE_WRITE_THROUGH;

    FileId = ((Disposition == FILE_OPEN) && !Node->Mount->Drive) ? LxVcacheGetFileId(Process, Node->Path) : 0;
    Root = (FileId != 0) ? LxMountNtRootHandle(Node->Mount) : NULL;
    Status = STATUS_UNSUCCESSFUL;
    if (Root != NULL)
    {
        Status = LxNtCreateById(Root, FileId, Access, Options, &Handle);
        if ((Status == STATUS_ACCESS_DENIED) && !(Flags & LX_O_PATH))
            Status = LxNtCreateById(Root, FileId, Access & ~(FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES), Options, &Handle);
    }

    if (NT_SUCCESS(Status))
    {
        File = LxFileFromNtHandleOfType(Handle, LxOpenFileFlags(Flags),
                                        Node->Type == LX_S_IFDIR);
    }
    else
    {
        Error = LxNtOpenHandle(&Node->NtPath, Access, Disposition, Options, FILE_ATTRIBUTE_NORMAL, &Handle);
        if ((Error == -LX_EACCES) && !(Flags & LX_O_PATH) && Node->Exists && !Node->Mount->Drive)
        {
            Access &= ~(FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES);
            Error = LxNtOpenHandle(&Node->NtPath, Access, Disposition, Options, FILE_ATTRIBUTE_NORMAL, &Handle);
        }
        if (Error != 0)
            return Error;

        if (!Node->Exists)
        {
            ULONG NewMode = LX_S_IFREG | (Mode & ~Process->Umask & 07777), Uid, Gid;

            LxVfsNewOwner(Process, Node->Path, &NewMode, &Uid, &Gid);
            LxNtWriteLxAttributes(Handle, NewMode, Uid, Gid, 0, FALSE);
            LxVcacheInvalidate();
            LxInotifyEvent(Process, Node->Path, 0x00000100, FALSE);
        }
        FileId = LxNtReopenById(&Handle, Access, Options);
        if ((FileId != 0) && Node->Exists && !Node->Mount->Drive)
            LxVcachePutFileId(Process, Node->Path, CacheGeneration, FileId);

        File = LxFileFromNtHandle(Handle, LxOpenFileFlags(Flags));
    }
    if (File == NULL)
    {
        ZwClose(Handle);
        return -LX_ENOMEM;
    }
    File->Path = LxStrDup(Node->Path);
    File->Mount = Node->Mount;
    File->PathGeneration = Generation;
    if ((Node->Type == LX_S_IFLNK) || (Node->Type == LX_S_IFIFO) || (Node->Type == LX_S_IFCHR) ||
        (Node->Type == 0060000) || (Node->Type == 0140000))
    {
        File->Type = Node->Type;
    }

    if ((Flags & LX_O_DIRECTORY) && !File->Directory)
    {
        LxFileDereference(File);
        return -LX_ENOTDIR;
    }

    *Result = File;
    return 0;
}

LONG
LxVfsOpen(
    _In_ PLX_PROCESS Process,
    _In_ LONG DirFd,
    _In_ PCSTR Path,
    _In_ ULONG Flags,
    _In_ ULONG Mode,
    _Out_ PLX_FILE *File)
{
    return LxVfsOpenResolve(Process, DirFd, Path, Flags, Mode, 0, File);
}

LONG
LxVfsOpenResolve(
    _In_ PLX_PROCESS Process,
    _In_ LONG DirFd,
    _In_ PCSTR Path,
    _In_ ULONG Flags,
    _In_ ULONG Mode,
    _In_ ULONG Resolve,
    _Out_ PLX_FILE *File)
{
    LX_NODE Node;
    ULONG LookupFlags = Resolve & LX_LOOKUP_RESOLVE;
    SIZE_T Length = strlen(Path);
    LONG Error;

    if (!(Flags & LX_O_NOFOLLOW))
        LookupFlags |= LX_LOOKUP_FOLLOW;
    if (Flags & LX_O_CREAT)
        LookupFlags |= LX_LOOKUP_CREATE;
    if (Flags & LX_O_DIRECTORY)
        LookupFlags |= LX_LOOKUP_DIRECTORY;

    if ((Flags & LX_O_CREAT) && (Length > 1) && (Path[Length - 1] == '/'))
    {
        PSTR Parent = LxStrDup(Path);

        if (Parent == NULL)
            return -LX_ENOMEM;
        while ((Length > 1) && (Parent[Length - 1] == '/'))
            Parent[--Length] = '\0';
        Error = LxLookup(Process, DirFd, Parent, LookupFlags & ~(LX_LOOKUP_FOLLOW | LX_LOOKUP_DIRECTORY), &Node);
        LxFree(Parent);
        if (Error != 0)
            return Error;
        LxNodeFree(&Node);
        return -LX_EISDIR;
    }

    Error = LxLookup(Process, DirFd, Path, LookupFlags, &Node);
    if (Error != 0)
        return Error;

    if ((Resolve & LX_LOOKUP_ACCESS) && !(Flags & LX_O_PATH))
    {
        ULONG Mask = ((Flags & LX_O_ACCMODE) == LX_O_RDONLY) ? LX_MAY_READ :
                     ((Flags & LX_O_ACCMODE) == LX_O_WRONLY) ? LX_MAY_WRITE : (LX_MAY_READ | LX_MAY_WRITE);

        if (Flags & LX_O_TRUNC)
            Mask |= LX_MAY_WRITE;
        if (Node.Exists && (Node.Type != LX_S_IFLNK) && !((Node.Type == LX_S_IFDIR) && (Mask & LX_MAY_WRITE)))
            Error = LxVfsNodePermission(Process, &Node, Mask);
        else if (!Node.Exists && (Flags & LX_O_CREAT))
            Error = LxVfsParentPermission(Process, Node.Path, LX_MAY_WRITE | LX_MAY_EXEC, NULL);
        if (Error != 0)
        {
            LxNodeFree(&Node);
            return Error;
        }
    }

    Error = LxVfsOpenNode(Process, &Node, Flags, Mode, File);
    LxNodeFree(&Node);
    return Error;
}

static
LONG
LxVfsReopenMemfd(
    _In_ PLX_FILE Source,
    _In_ ULONG Flags,
    _Out_ PLX_FILE *File)
{
    ULONG Size = sizeof(OBJECT_NAME_INFORMATION) + LX_PATH_MAX * sizeof(WCHAR), Returned = 0;
    ULONG Access = Flags & LX_O_ACCMODE;
    POBJECT_NAME_INFORMATION Name;
    PLX_FILE Opened;
    HANDLE Handle;
    NTSTATUS Status;
    LONG Error;

    if ((Flags & LX_O_TRUNC) && (Access != LX_O_RDONLY))
    {
        Error = LxMemfdCheckSize(Source, 0);
        if (Error != 0)
            return Error;
    }
    Name = LxAllocPaged(Size);
    if (Name == NULL)
        return -LX_ENOMEM;
    Status = ZwQueryObject(Source->Handle, ObjectNameInformation, Name, Size, &Returned);
    if (!NT_SUCCESS(Status) || (Name->Name.Length == 0))
    {
        LxFreePaged(Name);
        return -LxStatusToErrno(Status);
    }
    Error = LxNtOpenHandle(&Name->Name,
                           (Access == LX_O_RDONLY) ? FILE_GENERIC_READ :
                           (Access == LX_O_WRONLY) ? FILE_GENERIC_WRITE : (FILE_GENERIC_READ | FILE_GENERIC_WRITE),
                           FILE_OPEN, FILE_NON_DIRECTORY_FILE, 0, &Handle);
    LxFreePaged(Name);
    if (Error != 0)
        return Error;
    Opened = LxFileFromNtHandle(Handle, Flags & (LX_O_ACCMODE | LX_O_APPEND | LX_O_NONBLOCK));
    if (Opened == NULL)
    {
        ZwClose(Handle);
        return -LX_ENOMEM;
    }
    Opened->Path = LxStrDup(Source->Path);
    Opened->Mode = Source->Mode;
    InterlockedIncrement(&Source->Memfd->RefCount);
    Opened->Memfd = Source->Memfd;
    if ((Flags & LX_O_TRUNC) && (Access != LX_O_RDONLY) && (Opened->Ops->Truncate != NULL))
    {
        Error = Opened->Ops->Truncate(Opened, 0);
        if (Error != 0)
        {
            LxFileDereference(Opened);
            return Error;
        }
    }
    *File = Opened;
    return 0;
}

LONG
LxVfsReopen(
    _In_ PLX_PROCESS Process,
    _In_ PLX_FILE Source,
    _In_ ULONG Flags,
    _In_ ULONG Mask,
    _Out_ PLX_FILE *File)
{
    ULONG Size = sizeof(OBJECT_NAME_INFORMATION) + LX_PATH_MAX * sizeof(WCHAR), Returned = 0;
    POBJECT_NAME_INFORMATION Name;
    LX_NODE Node;
    NTSTATUS Status;
    LONG Error;

    *File = NULL;
    if ((LxTmpfsFileInode(Source) == NULL) && ((Source->Memfd == NULL) || (Source->Handle == NULL)) &&
        ((Source->Mount == NULL) || (Source->Mount->Kind != LxFsNt) || (Source->Handle == NULL) || (Source->Path == NULL)))
    {
        return 1;
    }
    Error = LxVfsFilePermission(Process, Source, Mask);
    if (Error != 0)
        return Error;
    if (LxTmpfsFileInode(Source) != NULL)
    {
        PLX_TMPFS_INODE Inode = LxTmpfsFileInode(Source);
        ULONG Access = Flags & LX_O_ACCMODE;

        if ((Source->Memfd != NULL) && (Flags & LX_O_TRUNC) && (Access != LX_O_RDONLY))
        {
            Error = LxMemfdCheckSize(Source, 0);
            if (Error != 0)
                return Error;
        }
        Error = LxTmpfsOpenFile(Inode, LxOpenFileFlags(Flags), File);
        if (Error != 0)
            return Error;
        (*File)->Path = LxStrDup(Source->Path);
        (*File)->Mount = Source->Mount;
        (*File)->PathGeneration = Source->PathGeneration;
        if (Source->Memfd != NULL)
        {
            InterlockedIncrement(&Source->Memfd->RefCount);
            (*File)->Memfd = Source->Memfd;
            (*File)->Mode = Source->Mode;
        }
        if ((Flags & LX_O_TRUNC) && ((*File)->Type == LX_S_IFREG))
            Error = LxTmpfsInodeTruncate(Inode, 0);
        if (((*File)->Path == NULL) || (Error != 0))
        {
            LxFileDereference(*File);
            *File = NULL;
            return (Error != 0) ? Error : -LX_ENOMEM;
        }
        return 0;
    }
    if ((Source->Memfd != NULL) && (Source->Handle != NULL))
        return LxVfsReopenMemfd(Source, Flags, File);
    if ((Source->Mount == NULL) || (Source->Mount->Kind != LxFsNt) || (Source->Handle == NULL) || (Source->Path == NULL))
        return 1;

    Name = LxAllocPaged(Size);
    if (Name == NULL)
        return -LX_ENOMEM;
    Status = ZwQueryObject(Source->Handle, ObjectNameInformation, Name, Size, &Returned);
    if (!NT_SUCCESS(Status) || (Name->Name.Length == 0))
    {
        LxFreePaged(Name);
        return 1;
    }

    RtlZeroMemory(&Node, sizeof(Node));
    Node.Path = LxStrDup(Source->Path);
    Node.NtPath.Buffer = LxAllocPaged(Name->Name.Length + sizeof(WCHAR));
    if ((Node.Path == NULL) || (Node.NtPath.Buffer == NULL))
    {
        LxFreePaged(Name);
        LxNodeFree(&Node);
        return -LX_ENOMEM;
    }
    RtlCopyMemory(Node.NtPath.Buffer, Name->Name.Buffer, Name->Name.Length);
    Node.NtPath.Length = Name->Name.Length;
    Node.NtPath.MaximumLength = Name->Name.Length + sizeof(WCHAR);
    Node.NtPath.Buffer[Name->Name.Length / sizeof(WCHAR)] = L'\0';
    LxFreePaged(Name);
    Node.Mount = Source->Mount;
    Node.Relative = "";
    Node.Exists = TRUE;
    Node.Type = Source->Type;

    Error = LxVfsOpenNode(Process, &Node, Flags & ~(LX_O_CREAT | LX_O_EXCL | LX_O_NOFOLLOW), 0, File);
    LxNodeFree(&Node);
    if ((Error == 0) && (Source->Memfd != NULL))
    {
        InterlockedIncrement(&Source->Memfd->RefCount);
        (*File)->Memfd = Source->Memfd;
    }
    return Error;
}

static
LONG
LxNtStatNode(
    _In_ PLX_NODE Node,
    _Out_ PLX_STAT Stat)
{
    HANDLE Handle;
    LONG Error;

    Error = LxNtOpenHandle(&Node->NtPath, FILE_READ_ATTRIBUTES | FILE_READ_EA, FILE_OPEN, 0, 0, &Handle);
    if (Error != 0)
        return Error;
    Error = LxNtStatHandle(Handle, Node->Mount, Stat);
    ZwClose(Handle);
    return Error;
}

LONG
LxVfsStatNode(
    _In_ PLX_PROCESS Process,
    _In_ PLX_NODE Node,
    _Out_ PLX_STAT Stat)
{
    LONG Error;

    PLX_VCACHE_ENTRY Entry;
    LONG64 Generation = LxVcacheGeneration, StatGeneration = LxVcacheStatGeneration;
    LONG64 ModeGeneration = LxVcacheModeGeneration, Now = (LONG64)KeQueryInterruptTime();
    ULONG Hash;

    if (Node->Mount->Kind == LxFsTmpfs)
    {
        PLX_TMPFS_INODE Inode;

        Error = LxTmpfsLookup(Node->Mount, Node->Relative, &Inode);
        if (Error != 0)
            return Error;
        LxTmpfsInodeStat(Inode, Node->Mount, Stat);
        LxTmpfsInodeDereference(Inode);
        return 0;
    }
    if (Node->Mount->Kind != LxFsNt)
        return LxSynthStat(Process, Node, Stat);

    if (Node->Mount->Drive)
        return LxNtStatNode(Node, Stat);

    Hash = LxVcacheHash(LxProcessNs(Process, LxNsMnt), LX_VCACHE_STAT, Node->Path);
    ExAcquireFastMutex(&LxVcacheLock);
    Entry = LxVcacheFind(LxProcessNs(Process, LxNsMnt), LX_VCACHE_STAT, 0, Node->Path, Hash);
    if ((Entry != NULL) && (Entry->Generation == Generation) && (Entry->StatGeneration == StatGeneration) &&
        (Entry->ModeGeneration == ModeGeneration) && (Now - Entry->Time < LX_VCACHE_STAT_TTL))
    {
        *Stat = Entry->Stat;
        ExReleaseFastMutex(&LxVcacheLock);
        return 0;
    }
    ExReleaseFastMutex(&LxVcacheLock);

    Error = LxNtStatNode(Node, Stat);
    if (Error == 0)
    {
        Entry = LxAlloc(sizeof(*Entry));
        if (Entry != NULL)
        {
            Entry->Key = LxStrDup(Node->Path);
            if (Entry->Key == NULL)
            {
                LxFree(Entry);
            }
            else
            {
                Entry->Instance = Process->Instance;
                Entry->Owner = LxProcessNs(Process, LxNsMnt);
                Entry->Kind = LX_VCACHE_STAT;
                Entry->Hash = Hash;
                Entry->Generation = Generation;
                Entry->StatGeneration = StatGeneration;
                Entry->ModeGeneration = ModeGeneration;
                Entry->Time = Now;
                Entry->Stat = *Stat;
                LxVcachePut(Entry);
            }
        }
    }
    return Error;
}

static
BOOLEAN
LxVfsDacBypass(
    _In_ PLX_PROCESS Process)
{
    return (LxCredUserNs(Process)->Parent == NULL) && LxCapable(Process, LX_CAP_DAC_OVERRIDE);
}

LONG
LxVfsNodePermission(
    _In_ PLX_PROCESS Process,
    _In_ PLX_NODE Node,
    _In_ ULONG Mask)
{
    LX_STAT Stat;
    LONG Error;

    if ((Mask == 0) || (Node->Mount == NULL) || !Node->Exists)
        return 0;
    if ((!(Mask & LX_MAY_EXEC) || (Node->Type == LX_S_IFDIR)) && LxVfsDacBypass(Process))
        return 0;
    Error = LxVfsStatNode(Process, Node, &Stat);
    if (Error != 0)
        return Error;
    return LxPermission(Process, Stat.Mode, Stat.Uid, Stat.Gid, Mask);
}

LONG
LxVfsFilePermission(
    _In_ PLX_PROCESS Process,
    _In_ PLX_FILE File,
    _In_ ULONG Mask)
{
    LX_STAT Stat;
    LONG Error;

    if ((Mask == 0) || LxVfsDacBypass(Process))
        return 0;
    Error = LxFileStat(File, &Stat);
    if (Error != 0)
        return Error;
    return LxPermission(Process, Stat.Mode, Stat.Uid, Stat.Gid, Mask);
}

LONG
LxVfsParentPermission(
    _In_ PLX_PROCESS Process,
    _In_ PCSTR Path,
    _In_ ULONG Mask,
    _Out_opt_ PLX_STAT ParentStat)
{
    LX_NODE Parent;
    LX_STAT Stat;
    PSTR Copy, Slash;
    LONG Error;

    if ((ParentStat == NULL) && LxVfsDacBypass(Process))
        return 0;
    Copy = LxStrDup(Path);
    if (Copy == NULL)
        return -LX_ENOMEM;
    Slash = strrchr(Copy, '/');
    if ((Slash == NULL) || (Slash == Copy))
        Copy[1] = '\0';
    else
        *Slash = '\0';
    RtlZeroMemory(&Parent, sizeof(Parent));
    Error = LxLookupFinish(Process, &Parent, Copy, TRUE, LX_S_IFDIR, NULL);
    if (Error != 0)
        return Error;
    Error = (Parent.Mount != NULL) ? LxVfsStatNode(Process, &Parent, &Stat) : -LX_ENOENT;
    LxNodeFree(&Parent);
    if (Error != 0)
        return Error;
    if (ParentStat != NULL)
        *ParentStat = Stat;
    return LxPermission(Process, Stat.Mode, Stat.Uid, Stat.Gid, Mask);
}

LONG
LxVfsMayDelete(
    _In_ PLX_PROCESS Process,
    _In_ PLX_NODE Node)
{
    PLX_CRED Cred = LxProcessCred(Process);
    LX_STAT Parent, Stat;
    LONG Error;

    if (LxVfsDacBypass(Process) && LxCapable(Process, LX_CAP_FOWNER))
        return 0;
    Error = LxVfsParentPermission(Process, Node->Path, LX_MAY_WRITE | LX_MAY_EXEC, &Parent);
    if (Error != 0)
        return Error;
    Error = LxVfsStatNode(Process, Node, &Stat);
    if (Error != 0)
        return Error;
    if (!LxIdsMapped(Process, Stat.Uid, Stat.Gid))
        return -LX_EPERM;
    if ((Parent.Mode & LX_S_ISVTX) && (Stat.Uid != Cred->Fsuid) && (Parent.Uid != Cred->Fsuid) &&
        !LxCapableWrtIds(Process, Stat.Uid, Stat.Gid, LX_CAP_FOWNER))
    {
        return -LX_EPERM;
    }
    return 0;
}

static
VOID
LxVfsNewOwner(
    _In_ PLX_PROCESS Process,
    _In_ PCSTR Path,
    _Inout_ PULONG Mode,
    _Out_ PULONG Uid,
    _Out_ PULONG Gid)
{
    PLX_CRED Cred = LxProcessCred(Process);
    LX_STAT Parent;

    *Uid = Cred->Fsuid;
    *Gid = Cred->Fsgid;
    if ((LxVfsParentPermission(Process, Path, 0, &Parent) != 0) || !(Parent.Mode & LX_S_ISGID))
        return;
    *Gid = Parent.Gid;
    if ((*Mode & LX_S_IFMT) == LX_S_IFDIR)
    {
        *Mode |= LX_S_ISGID;
    }
    else if (((*Mode & (LX_S_ISGID | LX_S_IXGRP)) == (LX_S_ISGID | LX_S_IXGRP)) && !LxInGroup(Process, Parent.Gid) &&
             !LxCapableWrtIds(Process, Parent.Uid, Parent.Gid, LX_CAP_FSETID))
    {
        *Mode &= ~LX_S_ISGID;
    }
}

LONG
LxVfsMkdir(
    _In_ PLX_PROCESS Process,
    _In_ PLX_NODE Node,
    _In_ ULONG Mode)
{
    FILE_CASE_SENSITIVE_INFORMATION CaseSensitive;
    IO_STATUS_BLOCK Iosb;
    HANDLE Handle;
    ULONG Uid, Gid;
    LONG Error;

    if (Node->Exists)
        return -LX_EEXIST;
    Error = LxVfsParentPermission(Process, Node->Path, LX_MAY_WRITE | LX_MAY_EXEC, NULL);
    if (Error != 0)
        return Error;
    if (LxMountIsSynthetic(Node->Mount))
        return LxSynthMkdir(Process, Node);
    if (Node->Mount->Flags & LX_MS_RDONLY)
        return -LX_EROFS;

    Mode = LX_S_IFDIR | (Mode & ~Process->Umask & 07777);
    LxVfsNewOwner(Process, Node->Path, &Mode, &Uid, &Gid);
    if (Node->Mount->Kind == LxFsTmpfs)
    {
        Error = LxTmpfsCreateNode(Node->Mount, Node->Relative, Mode, Uid, Gid, 0, NULL, NULL);
        if (Error != 0)
            return Error;
        LxVcacheInvalidate();
        LxInotifyEvent(Process, Node->Path, 0x00000100 | 0x40000000, FALSE);
        return 0;
    }
    Error = LxNtOpenHandle(&Node->NtPath, FILE_LIST_DIRECTORY | FILE_WRITE_EA | FILE_READ_EA | FILE_WRITE_ATTRIBUTES,
                           FILE_CREATE, FILE_DIRECTORY_FILE, FILE_ATTRIBUTE_NORMAL, &Handle);
    if (Error != 0)
        return Error;
    LxNtWriteLxAttributes(Handle, Mode, Uid, Gid, 0, FALSE);
    CaseSensitive.Flags = FILE_CS_FLAG_CASE_SENSITIVE_DIR;
    ZwSetInformationFile(Handle, &Iosb, &CaseSensitive, sizeof(CaseSensitive), FileCaseSensitiveInformation);
    ZwClose(Handle);
    LxVcacheInvalidate();
    LxInotifyEvent(Process, Node->Path, 0x00000100 | 0x40000000, FALSE);
    return 0;
}

LONG
LxVfsMknod(
    _In_ PLX_PROCESS Process,
    _In_ PLX_NODE Node,
    _In_ ULONG Mode,
    _In_ ULONG64 Device)
{
    ULONG Type = Mode & LX_S_IFMT, Uid, Gid;
    LONG Error;

    if (Node->Exists)
        return -LX_EEXIST;
    Error = LxVfsParentPermission(Process, Node->Path, LX_MAY_WRITE | LX_MAY_EXEC, NULL);
    if (Error != 0)
        return Error;
    if (LxMountIsSynthetic(Node->Mount))
        return -LX_EPERM;
    if (Type == 0)
        Type = LX_S_IFREG;
    if ((Type == LX_S_IFCHR) || (Type == 0060000))
    {
        Error = LxBpfDeviceCheck(Process, Type == 0060000, (ULONG)(Device >> 32), (ULONG)Device, 1);
        if (Error != 0)
            return Error;
    }

    Mode = Type | (Mode & ~Process->Umask & 07777);
    LxVfsNewOwner(Process, Node->Path, &Mode, &Uid, &Gid);
    if (Node->Mount->Kind == LxFsTmpfs)
        Error = LxTmpfsCreateNode(Node->Mount, Node->Relative, Mode, Uid, Gid, Device, NULL, NULL);
    else
        Error = LxNtCreateNode(&Node->NtPath, Mode, Uid, Gid, Device, NULL);
    LxVcacheInvalidate();
    if (Error == 0)
        LxInotifyEvent(Process, Node->Path, 0x00000100, FALSE);
    return Error;
}

LONG
LxVfsSymlink(
    _In_ PLX_PROCESS Process,
    _In_ PLX_NODE Node,
    _In_ PCSTR Target)
{
    ULONG Mode = LX_S_IFLNK | 0777, Uid, Gid;
    LONG Error;

    if (Node->Exists)
        return -LX_EEXIST;
    Error = LxVfsParentPermission(Process, Node->Path, LX_MAY_WRITE | LX_MAY_EXEC, NULL);
    if (Error != 0)
        return Error;
    if (LxMountIsSynthetic(Node->Mount))
        return -LX_EPERM;

    LxVfsNewOwner(Process, Node->Path, &Mode, &Uid, &Gid);
    if (Node->Mount->Kind == LxFsTmpfs)
        Error = LxTmpfsCreateNode(Node->Mount, Node->Relative, LX_S_IFLNK | 0777, Uid, Gid, 0, Target, NULL);
    else
        Error = LxNtCreateNode(&Node->NtPath, LX_S_IFLNK | 0777, Uid, Gid, 0, Target);
    LxVcacheInvalidate();
    if (Error == 0)
        LxInotifyEvent(Process, Node->Path, 0x00000100, FALSE);
    return Error;
}

static
LONG
LxNtMoveToTrash(
    _In_ PLX_PROCESS Process,
    _In_ HANDLE Handle)
{
    PFILE_RENAME_INFORMATION Rename;
    IO_STATUS_BLOCK Iosb;
    WCHAR Name[48];
    ULONG Size, NameBytes;
    NTSTATUS Status;
    PCUNICODE_STRING Trash = &Process->Instance->TmpNt;

    RtlStringCbPrintfW(Name, sizeof(Name), L"\\.deleted.%lu", (ULONG)InterlockedIncrement(&LxTrashCounter));
    NameBytes = (ULONG)(wcslen(Name) * sizeof(WCHAR));
    Size = FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) + Trash->Length + NameBytes;
    Rename = LxAllocPaged(Size);
    if (Rename == NULL)
        return -LX_ENOMEM;

    Rename->ReplaceIfExists = TRUE;
    Rename->RootDirectory = NULL;
    Rename->FileNameLength = Trash->Length + NameBytes;
    RtlCopyMemory(Rename->FileName, Trash->Buffer, Trash->Length);
    RtlCopyMemory((PUCHAR)Rename->FileName + Trash->Length, Name, NameBytes);
    Status = ZwSetInformationFile(Handle, &Iosb, Rename, Size, FileRenameInformation);
    LxFreePaged(Rename);
    return NT_SUCCESS(Status) ? 0 : -LxStatusToErrno(Status);
}

static
BOOLEAN
LxNtDirectoryEmpty(
    _In_ HANDLE Handle)
{
    UCHAR Buffer[1024];
    IO_STATUS_BLOCK Iosb;
    BOOLEAN Restart = TRUE;

    for (;;)
    {
        PFILE_DIRECTORY_INFORMATION Entry;
        ULONG Offset = 0;
        NTSTATUS Status;

        Status = ZwQueryDirectoryFile(Handle, NULL, NULL, NULL, &Iosb, Buffer, sizeof(Buffer),
                                      FileDirectoryInformation, FALSE, NULL, Restart);
        Restart = FALSE;
        if (!NT_SUCCESS(Status))
            return TRUE;
        for (;;)
        {
            Entry = (PFILE_DIRECTORY_INFORMATION)(Buffer + Offset);
            if (!((Entry->FileNameLength == 2) && (Entry->FileName[0] == L'.')) &&
                !((Entry->FileNameLength == 4) && (Entry->FileName[0] == L'.') && (Entry->FileName[1] == L'.')))
            {
                return FALSE;
            }
            if (Entry->NextEntryOffset == 0)
                break;
            Offset += Entry->NextEntryOffset;
        }
    }
}

LONG
LxVfsUnlink(
    _In_ PLX_PROCESS Process,
    _In_ PLX_NODE Node,
    _In_ BOOLEAN Directory)
{
    FILE_DISPOSITION_INFORMATION Disposition = { TRUE };
    FILE_DISPOSITION_INFORMATION_EX PosixDisposition;
    FILE_BASIC_INFORMATION Basic;
    IO_STATUS_BLOCK Iosb;
    HANDLE Handle;
    NTSTATUS Status;
    BOOLEAN Moved;
    LONG Error;

    if (!Node->Exists)
        return -LX_ENOENT;
    if ((Node->Mount->Kind == LxFsMqueue) && !Directory)
        return LxMqUnlinkNamed(Process, Node->Mount->NsFile, (Node->Relative[0] == '/') ? Node->Relative + 1 : Node->Relative);
    Error = LxVfsMayDelete(Process, Node);
    if (Error != 0)
        return Error;
    if (LxMountIsSynthetic(Node->Mount))
        return Directory ? LxSynthRmdir(Process, Node) : -LX_EPERM;
    if (Node->Relative[0] == '\0')
        return -LX_EBUSY;
    if (Node->Mount->Kind == LxFsTmpfs)
    {
        Error = LxTmpfsUnlink(Node->Mount, Node->Relative, Directory);
        LxVcacheInvalidate();
        if (Error != 0)
            return Error;
        LxInotifyEvent(Process, Node->Path, 0x00000200 | (Directory ? 0x40000000 : 0), TRUE);
        return 0;
    }
    if (Directory && (Node->Type != LX_S_IFDIR))
        return -LX_ENOTDIR;
    if (!Directory && (Node->Type == LX_S_IFDIR))
        return -LX_EISDIR;

    Error = LxNtOpenHandle(&Node->NtPath, Node->Mount->Drive ? DELETE :
                           DELETE | FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES | FILE_LIST_DIRECTORY,
                           FILE_OPEN, Directory ? FILE_DIRECTORY_FILE : FILE_NON_DIRECTORY_FILE, 0, &Handle);
    if (Error != 0)
        return Error;

    if (!Node->Mount->Drive && Directory && !LxNtDirectoryEmpty(Handle))
    {
        ZwClose(Handle);
        return -LX_ENOTEMPTY;
    }

    PosixDisposition.Flags = FILE_DISPOSITION_DELETE | FILE_DISPOSITION_POSIX_SEMANTICS;
    if (!Node->Mount->Drive)
        PosixDisposition.Flags |= FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE;
    Status = ZwSetInformationFile(Handle, &Iosb, &PosixDisposition, sizeof(PosixDisposition),
                                  FileDispositionInformationEx);
    if ((Status == STATUS_INVALID_INFO_CLASS) || (Status == STATUS_INVALID_PARAMETER) ||
        (Status == STATUS_NOT_SUPPORTED) || (Status == STATUS_NOT_IMPLEMENTED) ||
        (Status == STATUS_CANNOT_DELETE))
    {
        Moved = FALSE;
        if (!Node->Mount->Drive)
        {
            RtlZeroMemory(&Basic, sizeof(Basic));
            if (NT_SUCCESS(ZwQueryInformationFile(Handle, &Iosb, &Basic, sizeof(Basic), FileBasicInformation)) &&
                (Basic.FileAttributes & FILE_ATTRIBUTE_READONLY))
            {
                Basic.FileAttributes &= ~FILE_ATTRIBUTE_READONLY;
                ZwSetInformationFile(Handle, &Iosb, &Basic, sizeof(Basic), FileBasicInformation);
            }

            Moved = (LxNtMoveToTrash(Process, Handle) == 0);
        }
        Status = ZwSetInformationFile(Handle, &Iosb, &Disposition, sizeof(Disposition), FileDispositionInformation);
        if (Moved && (Status == STATUS_CANNOT_DELETE))
            Status = STATUS_SUCCESS;
    }
    ZwClose(Handle);
    LxVcacheInvalidate();
    if (!NT_SUCCESS(Status))
        return -LxStatusToErrno(Status);
    LxInotifyEvent(Process, Node->Path, 0x00000200 | (Directory ? 0x40000000 : 0), TRUE);
    return 0;
}

LONG
LxVfsRename(
    _In_ PLX_PROCESS Process,
    _In_ PLX_NODE From,
    _In_ PLX_NODE To,
    _In_ ULONG Flags)
{
    PFILE_RENAME_INFORMATION Rename;
    IO_STATUS_BLOCK Iosb;
    HANDLE Handle;
    NTSTATUS Status;
    ULONG Size;
    LONG Error;

    if (!From->Exists)
        return -LX_ENOENT;
    if ((From->Mount->Kind == LxFsTmpfs) && (To->Mount->Kind == LxFsTmpfs))
    {
        if (From->Mount->Tmpfs != To->Mount->Tmpfs)
            return -LX_EXDEV;
    }
    else if ((From->Mount != To->Mount) || (From->Mount->Kind != LxFsNt))
    {
        return -LX_EXDEV;
    }
    if (Flags & ~1UL)
        return -LX_EINVAL;
    if (strcmp(From->Path, To->Path) == 0)
        return 0;
    Error = LxVfsMayDelete(Process, From);
    if (Error == 0)
    {
        if (To->Exists)
            Error = LxVfsMayDelete(Process, To);
        else
            Error = LxVfsParentPermission(Process, To->Path, LX_MAY_WRITE | LX_MAY_EXEC, NULL);
    }
    if ((Error == 0) && (From->Type == LX_S_IFDIR))
    {
        PCSTR FromSlash = strrchr(From->Path, '/'), ToSlash = strrchr(To->Path, '/');

        if ((FromSlash - From->Path != ToSlash - To->Path) ||
            (strncmp(From->Path, To->Path, (SIZE_T)(FromSlash - From->Path)) != 0))
        {
            Error = LxVfsNodePermission(Process, From, LX_MAY_WRITE);
        }
    }
    if (Error != 0)
        return Error;

    if (From->Mount->Kind == LxFsTmpfs)
    {
        Error = LxTmpfsRename(From->Mount, From->Relative, To->Mount, To->Relative, Flags);
        LxVcacheInvalidate();
        if (Error != 0)
            return Error;
        if (From->Type == LX_S_IFDIR)
            InterlockedIncrement(&LxVfsDirRenameGeneration);
        LxInotifyEvent(Process, From->Path, 0x00000040, TRUE);
        LxInotifyEvent(Process, To->Path, 0x00000080, FALSE);
        return 0;
    }

    if (To->Exists)
    {
        if (Flags & 1)
            return -LX_EEXIST;
        if ((From->Type == LX_S_IFDIR) && (To->Type != LX_S_IFDIR))
            return -LX_ENOTDIR;
        if ((From->Type != LX_S_IFDIR) && (To->Type == LX_S_IFDIR))
            return -LX_EISDIR;
        if (!To->Mount->Drive)
        {
            Error = LxVfsUnlink(Process, To, To->Type == LX_S_IFDIR);
            if (Error != 0)
                return Error;
        }
    }

    Error = LxNtOpenHandle(&From->NtPath, DELETE | FILE_READ_ATTRIBUTES, FILE_OPEN, 0, 0, &Handle);
    if (Error != 0)
        return Error;

    if (To->Mount->Drive)
    {
        Error = LxNtSetName(Process, Handle, To, From->Type == LX_S_IFDIR, FileRenameInformation);
    }
    else
    {
        Size = FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) + To->NtPath.Length;
        Rename = LxAllocPaged(Size);
        if (Rename == NULL)
        {
            ZwClose(Handle);
            return -LX_ENOMEM;
        }
        Rename->ReplaceIfExists = TRUE;
        Rename->RootDirectory = NULL;
        Rename->FileNameLength = To->NtPath.Length;
        RtlCopyMemory(Rename->FileName, To->NtPath.Buffer, To->NtPath.Length);
        Status = ZwSetInformationFile(Handle, &Iosb, Rename, Size, FileRenameInformation);
        LxFreePaged(Rename);
        Error = -LxStatusToErrno(Status);
    }
    ZwClose(Handle);
    LxVcacheInvalidate();
    if (Error != 0)
        return Error;

    if (From->Type == LX_S_IFDIR)
        InterlockedIncrement(&LxVfsDirRenameGeneration);
    LxInotifyEvent(Process, From->Path, 0x00000040, TRUE);
    LxInotifyEvent(Process, To->Path, 0x00000080, FALSE);
    return 0;
}

LONG
LxVfsLink(
    _In_ PLX_PROCESS Process,
    _In_ PLX_NODE From,
    _In_ PLX_NODE To)
{
    PFILE_LINK_INFORMATION Link;
    IO_STATUS_BLOCK Iosb;
    HANDLE Handle;
    NTSTATUS Status;
    ULONG Size;
    LONG Error;

    if (!From->Exists)
        return -LX_ENOENT;
    if (To->Exists)
        return -LX_EEXIST;
    if ((From->Mount->Kind == LxFsTmpfs) && (To->Mount->Kind == LxFsTmpfs))
    {
        if (From->Mount->Tmpfs != To->Mount->Tmpfs)
            return -LX_EXDEV;
    }
    else if ((From->Mount != To->Mount) || (From->Mount->Kind != LxFsNt))
    {
        return -LX_EXDEV;
    }
    if (!(LxVfsDacBypass(Process) && LxCapable(Process, LX_CAP_FOWNER)))
    {
        LX_STAT Stat;

        Error = LxVfsStatNode(Process, From, &Stat);
        if (Error != 0)
            return Error;
        if (!LxIdsMapped(Process, Stat.Uid, Stat.Gid))
            return -LX_EPERM;
        if (!LxOwnerOrCapable(Process, Stat.Uid, Stat.Gid) &&
            (((Stat.Mode & LX_S_IFMT) != LX_S_IFREG) || (Stat.Mode & LX_S_ISUID) ||
             ((Stat.Mode & (LX_S_ISGID | LX_S_IXGRP)) == (LX_S_ISGID | LX_S_IXGRP)) ||
             (LxPermission(Process, Stat.Mode, Stat.Uid, Stat.Gid, LX_MAY_READ | LX_MAY_WRITE) != 0)))
        {
            return -LX_EPERM;
        }
    }
    Error = LxVfsParentPermission(Process, To->Path, LX_MAY_WRITE | LX_MAY_EXEC, NULL);
    if (Error != 0)
        return Error;
    if (From->Type == LX_S_IFDIR)
        return -LX_EPERM;

    if (From->Mount->Kind == LxFsTmpfs)
    {
        Error = LxTmpfsLink(From->Mount, From->Relative, To->Mount, To->Relative);
        LxVcacheInvalidate();
        if (Error == 0)
            LxInotifyEvent(Process, To->Path, 0x00000100, FALSE);
        return Error;
    }

    Error = LxNtOpenHandle(&From->NtPath, FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES, FILE_OPEN, 0, 0, &Handle);
    if (Error != 0)
        return Error;

    if (To->Mount->Drive)
    {
        Error = LxNtSetName(Process, Handle, To, From->Type == LX_S_IFDIR, FileLinkInformation);
    }
    else
    {
        Size = FIELD_OFFSET(FILE_LINK_INFORMATION, FileName) + To->NtPath.Length;
        Link = LxAllocPaged(Size);
        if (Link == NULL)
        {
            ZwClose(Handle);
            return -LX_ENOMEM;
        }
        Link->ReplaceIfExists = FALSE;
        Link->RootDirectory = NULL;
        Link->FileNameLength = To->NtPath.Length;
        RtlCopyMemory(Link->FileName, To->NtPath.Buffer, To->NtPath.Length);
        Status = ZwSetInformationFile(Handle, &Iosb, Link, Size, FileLinkInformation);
        LxFreePaged(Link);
        Error = -LxStatusToErrno(Status);
    }
    ZwClose(Handle);
    LxVcacheInvalidate();
    if (Error != 0)
        return Error;
    LxInotifyEvent(Process, To->Path, 0x00000100, FALSE);
    return 0;
}

LONG
LxApplyAttributes(
    _In_ PLX_PROCESS Process,
    _In_ ULONG Mode,
    _In_ ULONG Uid,
    _In_ ULONG Gid,
    _Inout_ PULONG OldMode,
    _Inout_ PULONG OldUid,
    _Inout_ PULONG OldGid)
{
    PLX_CRED Cred = LxProcessCred(Process);
    if ((Uid != MAXULONG) && !((Cred->Fsuid == *OldUid) && (Uid == *OldUid)) &&
        !LxCapableWrtIds(Process, *OldUid, *OldGid, LX_CAP_CHOWN))
    {
        return -LX_EPERM;
    }
    if ((Gid != MAXULONG) && !((Cred->Fsuid == *OldUid) && ((Gid == *OldGid) || LxInGroup(Process, Gid))) &&
        !LxCapableWrtIds(Process, *OldUid, *OldGid, LX_CAP_CHOWN))
    {
        return -LX_EPERM;
    }
    if ((Mode != MAXULONG) && !LxOwnerOrCapable(Process, *OldUid, *OldGid))
        return -LX_EPERM;
    if ((Mode != MAXULONG) && !LxInGroup(Process, (Gid != MAXULONG) ? Gid : *OldGid) &&
        !LxCapableWrtIds(Process, *OldUid, *OldGid, LX_CAP_FSETID))
    {
        Mode &= ~LX_S_ISGID;
    }
    if ((Mode == MAXULONG) && ((*OldMode & LX_S_IFMT) != LX_S_IFDIR))
    {
        ULONG Kill = *OldMode & LX_S_ISUID;

        if ((*OldMode & LX_S_ISGID) &&
            ((*OldMode & LX_S_IXGRP) ||
             (!LxInGroup(Process, *OldGid) && !LxCapableWrtIds(Process, *OldUid, *OldGid, LX_CAP_FSETID))))
        {
            Kill |= LX_S_ISGID;
        }
        if ((Kill != 0) && !LxOwnerOrCapable(Process, *OldUid, *OldGid))
            return -LX_EPERM;
        *OldMode &= ~Kill;
    }
    if (Mode != MAXULONG)
        *OldMode = (*OldMode & LX_S_IFMT) | (Mode & 07777);
    if (Uid != MAXULONG)
        *OldUid = Uid;
    if (Gid != MAXULONG)
        *OldGid = Gid;
    return 0;
}

LONG
LxVfsSetAttributes(
    _In_ PLX_PROCESS Process,
    _In_ PLX_NODE Node,
    _In_opt_ PLX_FILE File,
    _In_ ULONG Mode,
    _In_ ULONG Uid,
    _In_ ULONG Gid)
{
    HANDLE Handle = NULL;
    PLX_TMPFS_INODE Inode = NULL;
    PLX_TTY Tty = NULL;
    ULONG OldMode, OldUid, OldGid;
    ULONG64 Device;
    LX_STAT Stat;
    PLX_MOUNT Mount = (File != NULL) ? File->Mount : ((Node != NULL) ? Node->Mount : NULL);
    BOOLEAN Close = FALSE;
    LONG Error;

    if ((Mount != NULL) && (Mount->Flags & LX_MS_RDONLY))
        return -LX_EROFS;
    if (LxTmpfsFileInode(File) != NULL)
    {
        Inode = LxTmpfsFileInode(File);
        LxTmpfsInodeReference(Inode);
    }
    else if ((File == NULL) && (Node != NULL) && (Node->Mount != NULL) && (Node->Mount->Kind == LxFsTmpfs))
    {
        Error = LxTmpfsLookup(Node->Mount, Node->Relative, &Inode);
        if (Error != 0)
            return Error;
    }
    else if ((File != NULL) && (File->Handle != NULL))
    {
        Error = LxXattrOpenFile(File, TRUE, &Handle, &Close);
        if (Error != 0)
            return Error;
    }
    else if ((File == NULL) && (Node != NULL) && (Node->Mount != NULL) && (Node->Mount->Kind == LxFsCgroup))
    {
        Error = LxCgroupSetAttributes(Process, Node, Mode, Uid, Gid);
        if (Error == 0)
            InterlockedIncrement64(&LxVcacheModeGeneration);
        return Error;
    }
    else if ((File != NULL) && (LxFileGetTty(File) != NULL))
    {
        Tty = LxFileGetTty(File);
        if ((File->Rdev != 0) && (File->Rdev != LxTtyDevice(Tty)))
            return 0;
        LxTtyReference(Tty);
    }
    else if ((File == NULL) && (Node != NULL) && (Node->Mount != NULL) && (Node->Mount->Kind == LxFsDevpts))
    {
        Tty = LxPtsNodeTty(Process, Node);
        if (Tty == NULL)
            return 0;
    }
    else if ((Node != NULL) && (Node->Mount != NULL) && (Node->Mount->Kind == LxFsNt))
    {
        Error = LxNtOpenHandle(&Node->NtPath, FILE_READ_EA | FILE_WRITE_EA | FILE_READ_ATTRIBUTES, FILE_OPEN, 0, 0, &Handle);
        if (Error != 0)
            return Error;
        Close = TRUE;
    }
    else if ((Node != NULL) && (Node->Mount != NULL))
    {
        return 0;
    }
    else
    {
        return 0;
    }

    if (Inode != NULL)
    {
        LxTmpfsInodeAttributes(Inode, &OldMode, &OldUid, &OldGid, &Device);
    }
    else if (Tty != NULL)
    {
        LxTtyGetAttributes(Tty, &OldMode, &OldUid, &OldGid);
    }
    else if ((LxNtReadLxAttributes(Handle, &OldMode, &OldUid, &OldGid, &Device) != 0) || (OldMode == MAXULONG))
    {
        PLX_FILE Temporary = LxFileFromNtHandle(Handle, LX_O_PATH);

        OldMode = 0;
        OldUid = OldGid = 0;
        if (Temporary != NULL)
        {
            Temporary->Handle = NULL;
            if (LxNtStatHandleType(Handle, &Stat) == 0)
                OldMode = Stat.Mode;
            LxFileDereference(Temporary);
        }
    }
    if (OldUid == MAXULONG)
        OldUid = 0;
    if (OldGid == MAXULONG)
        OldGid = 0;

    Error = LxApplyAttributes(Process, Mode, Uid, Gid, &OldMode, &OldUid, &OldGid);
    if (Error != 0)
    {
        if (Close)
            ZwClose(Handle);
        if (Inode != NULL)
            LxTmpfsInodeDereference(Inode);
        if (Tty != NULL)
            LxTtyDereference(Tty);
        return Error;
    }
    if ((Mode == MAXULONG) && ((OldMode & LX_S_IFMT) != LX_S_IFDIR) && ((Inode != NULL) || (Handle != NULL)))
    {
        Error = LxXattrRemoveName(Inode, Handle, "security.capability");
        if (Error != 0)
        {
            if (Close)
                ZwClose(Handle);
            if (Inode != NULL)
                LxTmpfsInodeDereference(Inode);
            return Error;
        }
    }

    if (Inode != NULL)
    {
        LxTmpfsInodeSetAttributes(Inode, OldMode, OldUid, OldGid);
        LxTmpfsInodeDereference(Inode);
        Error = 0;
    }
    else if (Tty != NULL)
    {
        LxTtySetAttributes(Tty, OldMode, OldUid, OldGid);
        LxTtyDereference(Tty);
        Error = 0;
    }
    else
    {
        Error = LxNtWriteLxAttributes(Handle, OldMode, OldUid, OldGid, Device,
                                      (Device != MAXULONG64) &&
                                      (((OldMode & LX_S_IFMT) == LX_S_IFCHR) || ((OldMode & LX_S_IFMT) == 0060000)));
    }
    if (Close)
        ZwClose(Handle);
    if ((Node != NULL) && (Node->Path != NULL))
        LxVcacheInvalidatePath(LxProcessNs(Process, LxNsMnt), Node->Path);
    if ((File != NULL) && (File->Path != NULL) && (File->Mount != NULL))
        LxVcacheInvalidatePath(File->Mount->Ns, File->Path);
    if (Error == 0)
        InterlockedIncrement64(&LxVcacheModeGeneration);
    if ((Error == 0) && (Node != NULL))
        LxInotifyEvent(Process, Node->Path, 0x00000004, FALSE);
    return Error;
}

LONG
LxNtStatHandleType(
    _In_ HANDLE Handle,
    _Out_ PLX_STAT Stat)
{
    FILE_STANDARD_INFORMATION Standard;
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;

    RtlZeroMemory(Stat, sizeof(*Stat));
    Status = ZwQueryInformationFile(Handle, &Iosb, &Standard, sizeof(Standard), FileStandardInformation);
    if (!NT_SUCCESS(Status))
        return -LxStatusToErrno(Status);
    Stat->Mode = Standard.Directory ? (LX_S_IFDIR | 0755) : (LX_S_IFREG | 0755);
    return 0;
}

LONG
LxVfsSetTimes(
    _In_opt_ PLX_NODE Node,
    _In_opt_ PLX_FILE File,
    _In_ PLX_TIMESPEC Times)
{
    FILE_BASIC_INFORMATION Basic;
    IO_STATUS_BLOCK Iosb;
    LARGE_INTEGER Now;
    HANDLE Handle = NULL;
    BOOLEAN Close = FALSE;
    NTSTATUS Status;
    ULONG Index;

    if ((LxTmpfsFileInode(File) != NULL) || ((File == NULL) && (Node != NULL) && (Node->Mount->Kind == LxFsTmpfs)))
    {
        PLX_TMPFS_INODE Inode = LxTmpfsFileInode(File);

        if (Inode != NULL)
            LxTmpfsInodeReference(Inode);
        else if (LxTmpfsLookup(Node->Mount, Node->Relative, &Inode) != 0)
            return -LX_ENOENT;
        LxTmpfsInodeSetTimes(Inode, Times);
        LxTmpfsInodeDereference(Inode);
        return 0;
    }
    if ((File != NULL) && (File->Handle != NULL))
    {
        if (File->Mount && File->Mount->Drive)
        {
            LONG Error = LxNtReopenFile(File->Handle, FILE_WRITE_ATTRIBUTES, LX_NT_SHARE, &Handle);

            if (Error != 0)
                return Error;
            Close = TRUE;
        }
        else
            Handle = File->Handle;
    }
    else if ((Node != NULL) && (Node->Mount->Kind == LxFsNt))
    {
        LONG Error = LxNtOpenHandle(&Node->NtPath, FILE_WRITE_ATTRIBUTES, FILE_OPEN, 0, 0, &Handle);

        if (Error != 0)
            return Error;
        Close = TRUE;
    }
    else
    {
        return 0;
    }

    RtlZeroMemory(&Basic, sizeof(Basic));
    KeQuerySystemTime(&Now);
    for (Index = 0; Index < 2; Index++)
    {
        PLARGE_INTEGER Target = (Index == 0) ? &Basic.LastAccessTime : &Basic.LastWriteTime;

        if (Times[Index].Nanoseconds == ((1LL << 30) - 2))
            continue;
        Target->QuadPart = (Times[Index].Nanoseconds == ((1LL << 30) - 1)) ? Now.QuadPart : LxTimespecToNtTime(&Times[Index]);
    }
    Basic.ChangeTime.QuadPart = Now.QuadPart;

    Status = ZwSetInformationFile(Handle, &Iosb, &Basic, sizeof(Basic), FileBasicInformation);
    if (Close)
        ZwClose(Handle);
    if ((Node != NULL) && (Node->Path != NULL) && (Node->Mount != NULL))
        LxVcacheInvalidatePath(Node->Mount->Ns, Node->Path);
    if ((File != NULL) && (File->Path != NULL) && (File->Mount != NULL))
        LxVcacheInvalidatePath(File->Mount->Ns, File->Path);
    return NT_SUCCESS(Status) ? 0 : -LxStatusToErrno(Status);
}

LONG
LxVfsTruncate(
    _In_ PLX_NODE Node,
    _In_ LONG64 Length)
{
    FILE_END_OF_FILE_INFORMATION EndOfFile;
    IO_STATUS_BLOCK Iosb;
    HANDLE Handle;
    NTSTATUS Status;
    LONG Error;

    if (Node->Mount->Kind == LxFsTmpfs)
    {
        PLX_TMPFS_INODE Inode;

        if (Node->Mount->Flags & LX_MS_RDONLY)
            return -LX_EROFS;
        Error = LxTmpfsLookup(Node->Mount, Node->Relative, &Inode);
        if (Error != 0)
            return Error;
        Error = LxTmpfsInodeTruncate(Inode, Length);
        LxTmpfsInodeDereference(Inode);
        return Error;
    }
    if (Node->Mount->Kind != LxFsNt)
        return -LX_EINVAL;
    if (Node->Type == LX_S_IFDIR)
        return -LX_EISDIR;

    Error = LxNtOpenHandle(&Node->NtPath, FILE_WRITE_DATA, FILE_OPEN, FILE_NON_DIRECTORY_FILE, 0, &Handle);
    if (Error != 0)
        return Error;
    EndOfFile.EndOfFile.QuadPart = Length;
    Status = ZwSetInformationFile(Handle, &Iosb, &EndOfFile, sizeof(EndOfFile), FileEndOfFileInformation);
    if ((Status == STATUS_USER_MAPPED_FILE) && (LxMmTruncateViews(Handle) != 0))
        Status = ZwSetInformationFile(Handle, &Iosb, &EndOfFile, sizeof(EndOfFile), FileEndOfFileInformation);
    ZwClose(Handle);
    LxVcacheInvalidatePath(Node->Mount->Ns, Node->Path);
    return NT_SUCCESS(Status) ? 0 : -LxStatusToErrno(Status);
}

LONG
LxVfsReadlink(
    _In_ PLX_PROCESS Process,
    _In_ PLX_NODE Node,
    _Out_ PSTR *Target)
{
    *Target = NULL;
    if (Node->Type != LX_S_IFLNK)
        return -LX_EINVAL;
    if (LxMountIsSynthetic(Node->Mount))
        return LxSynthReadlink(Process, Node, Target);
    if (Node->LinkTarget != NULL)
    {
        *Target = LxStrDup(Node->LinkTarget);
        return (*Target != NULL) ? 0 : -LX_ENOMEM;
    }
    if (Node->Mount->Kind == LxFsNt)
        return LxNtReadLink(&Node->NtPath, Target);
    if (Node->Mount->Kind == LxFsTmpfs)
    {
        PLX_TMPFS_INODE Inode;
        LONG Error = LxTmpfsLookup(Node->Mount, Node->Relative, &Inode);

        if (Error != 0)
            return Error;
        *Target = LxTmpfsInodeLinkTarget(Inode);
        LxTmpfsInodeDereference(Inode);
        return (*Target != NULL) ? 0 : -LX_ENOMEM;
    }
    return -LX_EINVAL;
}

#define LX_XATTR_EA_NAME "$LXXATTR"

LONG
LxXattrOpenNode(
    _In_ PLX_NODE Node,
    _In_ BOOLEAN Write,
    _Out_ PHANDLE Handle)
{
    *Handle = NULL;
    if (!Node->Exists)
        return -LX_ENOENT;
    if ((Node->Mount == NULL) || (Node->Mount->Kind != LxFsNt))
        return -LX_EOPNOTSUPP;
    return LxNtOpenHandle(&Node->NtPath, FILE_READ_EA | FILE_READ_ATTRIBUTES | (Write ? FILE_WRITE_EA : 0),
                          FILE_OPEN, 0, 0, Handle);
}

LONG
LxXattrRead(
    _In_ HANDLE Handle,
    _Out_writes_bytes_to_(Capacity, *Length) PUCHAR Buffer,
    _In_ ULONG Capacity,
    _Out_ PULONG Length)
{
    ULONG NameLength = sizeof(LX_XATTR_EA_NAME) - 1;
    ULONG ListLength = (ULONG)LX_ALIGN_UP(FIELD_OFFSET(FILE_GET_EA_INFORMATION, EaName) + NameLength + 1, 4);
    ULONG OutputLength = FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName) + NameLength + 1 + MAXUSHORT + 8;
    PFILE_GET_EA_INFORMATION Get;
    PFILE_FULL_EA_INFORMATION Entry;
    IO_STATUS_BLOCK Iosb;
    UCHAR List[32];
    NTSTATUS Status;

    *Length = 0;
    RtlZeroMemory(List, sizeof(List));
    Get = (PFILE_GET_EA_INFORMATION)List;
    Get->EaNameLength = (UCHAR)NameLength;
    RtlCopyMemory(Get->EaName, LX_XATTR_EA_NAME, NameLength);

    Entry = LxAlloc(OutputLength);
    if (Entry == NULL)
        return -LX_ENOMEM;
    Status = ZwQueryEaFile(Handle, &Iosb, Entry, OutputLength, TRUE, List, ListLength, NULL, TRUE);
    if (NT_SUCCESS(Status) && (Entry->EaValueLength != 0))
    {
        *Length = min((ULONG)Entry->EaValueLength, Capacity);
        RtlCopyMemory(Buffer, (PUCHAR)Entry->EaName + Entry->EaNameLength + 1, *Length);
    }
    else if (!NT_SUCCESS(Status) && (Status != STATUS_NO_EAS_ON_FILE) && (Status != STATUS_NONEXISTENT_EA_ENTRY) &&
             (Status != STATUS_EAS_NOT_SUPPORTED))
    {
        LxFree(Entry);
        return -LxStatusToErrno(Status);
    }
    LxFree(Entry);
    return 0;
}

LONG
LxXattrWrite(
    _In_ HANDLE Handle,
    _In_reads_bytes_(Length) PUCHAR Blob,
    _In_ ULONG Length)
{
    ULONG NameLength = sizeof(LX_XATTR_EA_NAME) - 1;
    ULONG Size = (ULONG)LX_ALIGN_UP(FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName) + NameLength + 1 + Length, 4);
    PFILE_FULL_EA_INFORMATION Entry;
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;

    if (Length > MAXUSHORT)
        return -LX_ENOSPC;
    Entry = LxAlloc(Size);
    if (Entry == NULL)
        return -LX_ENOMEM;
    Entry->EaNameLength = (UCHAR)NameLength;
    Entry->EaValueLength = (USHORT)Length;
    RtlCopyMemory(Entry->EaName, LX_XATTR_EA_NAME, NameLength);
    RtlCopyMemory((PUCHAR)Entry->EaName + NameLength + 1, Blob, Length);
    Status = ZwSetEaFile(Handle, &Iosb, Entry, Size);
    LxFree(Entry);
    if (Status == STATUS_EA_TOO_LARGE)
        return -LX_ENOSPC;
    if (Status == STATUS_EAS_NOT_SUPPORTED)
        return -LX_EOPNOTSUPP;
    return NT_SUCCESS(Status) ? 0 : -LxStatusToErrno(Status);
}

LONG
LxXattrOpenFile(
    _In_ PLX_FILE File,
    _In_ BOOLEAN Write,
    _Out_ PHANDLE Handle,
    _Out_ PBOOLEAN Close)
{
    LONG Error;

    *Handle = NULL;
    *Close = FALSE;
    if ((File->Handle == NULL) || (File->NtPipe) || (File->Mount == NULL) || (File->Mount->Kind != LxFsNt))
        return -LX_EOPNOTSUPP;
    if (!Write)
    {
        *Handle = File->Handle;
        return 0;
    }
    Error = LxNtReopenFile(File->Handle, FILE_READ_EA | FILE_WRITE_EA | FILE_READ_ATTRIBUTES, LX_NT_SHARE, Handle);
    *Close = Error == 0;
    return Error;
}
