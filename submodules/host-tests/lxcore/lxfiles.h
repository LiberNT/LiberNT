/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The path lookup of the Linux subsystem, on an NT file system that holds a table of files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "subsystems/linux/lxcore/vfs.c"
#include <hostrt.h>

#define NT_ROOT L"\\Root"

typedef struct _TEST_FILE
{
    PCSTR Path, Target;
    ULONG Mode;
    BOOLEAN AndBelow;
} TEST_FILE;

static const TEST_FILE *Files;
static ULONG FileCount;
static LONG OpenHandles;

static LX_INSTANCE Instance;
static LX_NS MountNs, UserNs;
static LX_MOUNT Mount;
static LX_CLIENT Client;
static LX_PROCESS Process;
static LX_THREAD Thread;

BOOLEAN NTAPI PsIsSystemThread(PETHREAD Current) { return FALSE; }
PVOID NTAPI PsPicoGetThreadContext(PETHREAD Current) { return &Thread; }
BOOLEAN NTAPI PsDisableImpersonation(PETHREAD Current, PSE_IMPERSONATION_STATE State) { return FALSE; }
NTSTATUS NTAPI SeImpersonateClientEx(PSECURITY_CLIENT_CONTEXT Context, PETHREAD Current) { return STATUS_SUCCESS; }
VOID NTAPI PsRevertToSelf(VOID) { }

NTSTATUS NTAPI
RtlUTF8ToUnicodeN(PWSTR Destination, ULONG Size, PULONG Written, PCSTR Source, ULONG Length)
{
    ULONG Index;

    *Written = Length * sizeof(WCHAR);
    if (Destination != NULL && Size < *Written)
        HostFail("%u bytes are too few for a name of %u characters", (unsigned)Size, (unsigned)Length);
    for (Index = 0; Destination != NULL && Index < Length; Index++)
        Destination[Index] = Source[Index];
    return STATUS_SUCCESS;
}

static const TEST_FILE *
FindPath(PCSTR Path, SIZE_T Length)
{
    ULONG Index;

    for (Index = 0; Index < FileCount; Index++)
    {
        SIZE_T Own = strlen(Files[Index].Path);

        if ((Own == Length || (Files[Index].AndBelow && Own < Length && Path[Own] == '/')) &&
            !memcmp(Files[Index].Path, Path, Own))
        {
            return &Files[Index];
        }
    }
    return NULL;
}

/* A name is missing in a directory that is there, or its path is: the lookup tells the two apart */
static NTSTATUS
FindFile(PCUNICODE_STRING Name, const TEST_FILE **File)
{
    static CHAR Path[LX_PATH_MAX + 1];
    ULONG Root = sizeof(NT_ROOT) / sizeof(WCHAR) - 1, Length = Name->Length / sizeof(WCHAR), Index;
    const TEST_FILE *Parent;
    PSTR Leaf;

    if (Length < Root || Length - Root >= sizeof(Path) || memcmp(Name->Buffer, NT_ROOT, Root * sizeof(WCHAR)))
        HostFail("a name outside the root is asked for");
    Path[0] = '/';
    Path[1] = '\0';
    for (Index = Root; Index < Length; Index++)
        Path[Index - Root] = Name->Buffer[Index] == L'\\' ? '/' : (CHAR)Name->Buffer[Index];
    if (Length > Root)
        Path[Length - Root] = '\0';
    *File = FindPath(Path, strlen(Path));
    if (*File != NULL)
        return STATUS_SUCCESS;
    Leaf = strrchr(Path, '/');
    Parent = FindPath(Path, Leaf == Path ? 1 : Leaf - Path);
    return Parent != NULL && (Parent->Mode & LX_S_IFMT) == LX_S_IFDIR ? STATUS_OBJECT_NAME_NOT_FOUND
                                                                      : STATUS_OBJECT_PATH_NOT_FOUND;
}

static const TEST_FILE *
OpenedFile(HANDLE Handle)
{
    ULONG Index = HandleToUlong(Handle) / 4 - 1;

    if (OpenHandles <= 0 || Index >= FileCount)
        HostFail("%p is no open file", Handle);
    return &Files[Index];
}

/* What does not say that it is a plain file or a directory is a system file whose kind is in its attributes */
static ULONG
FileAttributes(const TEST_FILE *File)
{
    if ((File->Mode & LX_S_IFMT) == LX_S_IFDIR)
        return FILE_ATTRIBUTE_DIRECTORY;
    return (File->Mode & LX_S_IFMT) == LX_S_IFREG ? FILE_ATTRIBUTE_NORMAL : FILE_ATTRIBUTE_SYSTEM;
}

NTSTATUS NTAPI
ZwQueryFullAttributesFile(POBJECT_ATTRIBUTES Attributes, PFILE_NETWORK_OPEN_INFORMATION Information)
{
    const TEST_FILE *File;
    NTSTATUS Status = FindFile(Attributes->ObjectName, &File);

    if (!NT_SUCCESS(Status))
        return Status;
    memset(Information, 0, sizeof(*Information));
    Information->FileAttributes = FileAttributes(File);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Iosb, PLARGE_INTEGER Size,
             ULONG FileAttributesWanted, ULONG Share, ULONG Disposition, ULONG Options, PVOID Ea, ULONG EaLength)
{
    const TEST_FILE *File;
    NTSTATUS Status = FindFile(Attributes->ObjectName, &File);

    if (Disposition != FILE_OPEN)
        HostFail("a lookup makes a file");
    if (!NT_SUCCESS(Status))
        return Status;
    OpenHandles++;
    *Handle = ULongToHandle(((ULONG)(File - Files) + 1) * 4);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwClose(HANDLE Handle)
{
    OpenedFile(Handle);
    OpenHandles--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwQueryInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length, FILE_INFORMATION_CLASS Class)
{
    const TEST_FILE *File = OpenedFile(Handle);
    PFILE_STAT_LX_INFORMATION Information = Buffer;

    if (Class != FileStatLxInformation || Length != sizeof(*Information))
        HostFail("information class %d is asked for", Class);
    memset(Information, 0, sizeof(*Information));
    Information->FileAttributes = FileAttributes(File);
    Information->NumberOfLinks = 1;
    Information->LxFlags = LX_FILE_METADATA_HAS_MODE;
    Information->LxMode = File->Mode;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwQueryEaFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length, BOOLEAN Single, PVOID List, ULONG ListLength,
              PULONG Index, BOOLEAN Restart)
{
    static const CHAR Name[] = "$LXMOD";
    PFILE_FULL_EA_INFORMATION Entry = Buffer;

    memset(Entry, 0, sizeof(*Entry));
    Entry->EaNameLength = sizeof(Name) - 1;
    Entry->EaValueLength = sizeof(ULONG);
    memcpy(Entry->EaName, Name, sizeof(Name));
    memcpy(Entry->EaName + sizeof(Name), &OpenedFile(Handle)->Mode, sizeof(ULONG));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwReadFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length,
           PLARGE_INTEGER Offset, PULONG Key)
{
    PCSTR Target = OpenedFile(Handle)->Target;

    if (Target == NULL || strlen(Target) > Length)
        HostFail("no link is read, or into too few bytes");
    Iosb->Information = strlen(Target);
    memcpy(Buffer, Target, Iosb->Information);
    return STATUS_SUCCESS;
}

/* One process without rights of its own, in one mount namespace whose root is the table */
static void
Boot(const TEST_FILE *Table, ULONG Count)
{
    Files = Table;
    FileCount = Count;
    ExInitializeFastMutex(&Instance.Lock);
    ExInitializeFastMutex(&Process.Lock);
    InitializeListHead(&MountNs.Mnt.Mounts);
    LxVcacheInitialize();

    Instance.RootNs[LxNsMnt] = &MountNs;
    Instance.RootNs[LxNsUser] = &UserNs;
    MountNs.Kind = LxNsMnt;
    UserNs.Kind = LxNsUser;
    MountNs.Instance = UserNs.Instance = &Instance;
    Mount.Kind = LxFsNt;
    Mount.Instance = &Instance;
    Mount.Ns = &MountNs;
    Mount.Target = "/";
    RtlInitUnicodeString(&Mount.NtRoot, NT_ROOT);
    InsertTailList(&MountNs.Mnt.Mounts, &Mount.Link);

    Client.Security.ClientToken = &Client;
    Process.Instance = &Instance;
    Process.Client = &Client;
    Process.Ns[LxNsMnt] = &MountNs;
    Process.Ns[LxNsUser] = &UserNs;
    Process.Cred.Fsuid = 1000;
    Thread.Process = &Process;
}

static LONG
Allocated(void)
{
    return (LONG)(HostPoolAllocations - HostPoolFrees);
}
