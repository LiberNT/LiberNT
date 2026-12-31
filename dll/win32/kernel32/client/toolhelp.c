/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            dll/win32/kernel32/client/toolhelp.c
 * PURPOSE:         Toolhelp functions
 * PROGRAMMER:      Thomas Weidenmueller <w3seek@reactos.com>
 *                  Robert Dickenson (robd@mok.lvcm.com)
 *
 * NOTES:           Do NOT use the heap functions in here because they
 *                  adulterate the heap statistics!
 *
 * UPDATE HISTORY:
 *                  10/30/2004 Implemented some parts (w3)
 *                             Inspired by the book "Windows NT Native API"
 *                  Created 05 January 2003 (robd)
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <k32.h>
#include <strsafe.h>
#include <tlhelp32.h>

#define NDEBUG
#include <debug.h>

#define SNAPSHOT_ACCESS (STANDARD_RIGHTS_REQUIRED | SECTION_QUERY | SECTION_MAP_READ | SECTION_MAP_WRITE)
#define MAXIMUM_MODULES 0x10000
#define MAXIMUM_HEAPS   0x10000

typedef enum _SNAPSHOT_LIST_TYPE
{
    SnapshotHeaps,
    SnapshotProcesses,
    SnapshotThreads,
    SnapshotModules,
    SnapshotListCount
} SNAPSHOT_LIST_TYPE;

/* The section behind a snapshot handle: this header, then the lists, whose entries have their public layout */
typedef struct _SNAPSHOT_HEADER
{
    struct
    {
        ULONG Offset;
        ULONG Count;
        ULONG Current;
    } Lists[SnapshotListCount];
} SNAPSHOT_HEADER, *PSNAPSHOT_HEADER;

static const ULONG BasepSnapshotEntrySizes[SnapshotListCount] =
{
    sizeof(HEAPLIST32), sizeof(PROCESSENTRY32W), sizeof(THREADENTRY32), sizeof(MODULEENTRY32W)
};

typedef struct _SNAPSHOT_LIST
{
    PVOID Entries;
    ULONG Count;
    ULONG Allocated;
} SNAPSHOT_LIST, *PSNAPSHOT_LIST;

typedef struct _TARGET_PROCESS
{
    HANDLE Handle;
    DWORD Id;
    BOOLEAN Current;
} TARGET_PROCESS, *PTARGET_PROCESS;

/* What a loader entry of either width says about its module */
typedef struct _TARGET_MODULE
{
    ULONG_PTR Next;
    ULONG_PTR Base;
    ULONG_PTR FullName;
    ULONG_PTR BaseName;
    ULONG_PTR LoadCount;
    ULONG Size;
    USHORT FullLength;
    USHORT BaseLength;
} TARGET_MODULE, *PTARGET_MODULE;

typedef struct _TH32_PEB32
{
    BOOLEAN InheritedAddressSpace;
    BOOLEAN ReadImageFileExecOptions;
    BOOLEAN BeingDebugged;
    BOOLEAN BitField;
    ULONG Mutant;
    ULONG ImageBaseAddress;
    ULONG Ldr;
} TH32_PEB32, *PTH32_PEB32;

typedef struct _TH32_PEB_LDR_DATA32
{
    ULONG Length;
    BOOLEAN Initialized;
    ULONG SsHandle;
    LIST_ENTRY32 InLoadOrderModuleList;
} TH32_PEB_LDR_DATA32, *PTH32_PEB_LDR_DATA32;

typedef struct _TH32_LDR_DATA_TABLE_ENTRY32
{
    LIST_ENTRY32 InLoadOrderLinks;
    LIST_ENTRY32 InMemoryOrderLinks;
    LIST_ENTRY32 InInitializationOrderLinks;
    ULONG DllBase;
    ULONG EntryPoint;
    ULONG SizeOfImage;
    UNICODE_STRING32 FullDllName;
    UNICODE_STRING32 BaseDllName;
    ULONG Flags;
    USHORT ObsoleteLoadCount;
    USHORT TlsIndex;
    LIST_ENTRY32 HashLinks;
    ULONG TimeDateStamp;
    ULONG EntryPointActivationContext;
    ULONG Lock;
    ULONG DdagNode;
} TH32_LDR_DATA_TABLE_ENTRY32, *PTH32_LDR_DATA_TABLE_ENTRY32;

typedef struct _TH32_DDAG_NODE32
{
    LIST_ENTRY32 Modules;
    ULONG ServiceTagList;
    ULONG LoadCount;
} TH32_DDAG_NODE32;

C_ASSERT(FIELD_OFFSET(TH32_PEB32, Ldr) == 0x0C);
C_ASSERT(FIELD_OFFSET(TH32_PEB_LDR_DATA32, InLoadOrderModuleList) == 0x0C);
C_ASSERT(FIELD_OFFSET(TH32_LDR_DATA_TABLE_ENTRY32, DllBase) == 0x18);
C_ASSERT(FIELD_OFFSET(TH32_LDR_DATA_TABLE_ENTRY32, FullDllName) == 0x24);
C_ASSERT(FIELD_OFFSET(TH32_LDR_DATA_TABLE_ENTRY32, DdagNode) == 0x50);
C_ASSERT(FIELD_OFFSET(TH32_DDAG_NODE32, LoadCount) == 0x0C);

static NTSTATUS
BasepOpenTarget(
    _In_ DWORD ProcessId,
    _Out_ PTARGET_PROCESS Target)
{
    CLIENT_ID ClientId = { UlongToHandle(ProcessId), NULL };
    OBJECT_ATTRIBUTES Attributes;

    Target->Current = !ProcessId || UlongToHandle(ProcessId) == NtCurrentTeb()->ClientId.UniqueProcess;
    Target->Id = Target->Current ? HandleToUlong(NtCurrentTeb()->ClientId.UniqueProcess) : ProcessId;
    Target->Handle = NtCurrentProcess();
    if (Target->Current)
        return STATUS_SUCCESS;

    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, NULL);
    return NtOpenProcess(&Target->Handle, PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, &Attributes, &ClientId);
}

static VOID
BasepCloseTarget(
    _In_ PTARGET_PROCESS Target)
{
    if (!Target->Current)
        NtClose(Target->Handle);
}

static NTSTATUS
BasepReadTarget(
    _In_ PTARGET_PROCESS Target,
    _In_ ULONG_PTR Address,
    _Out_writes_bytes_(Size) PVOID Buffer,
    _In_ SIZE_T Size)
{
    return NtReadVirtualMemory(Target->Handle, (PVOID)Address, Buffer, Size, NULL);
}

static PVOID
BasepAppendEntry(
    _Inout_ PSNAPSHOT_LIST List,
    _In_ ULONG EntrySize)
{
    ULONG Allocated;
    PVOID Entries;

    ASSERT(List->Count <= List->Allocated);
    if (List->Count == List->Allocated)
    {
        Allocated = List->Allocated ? List->Allocated * 2 : 32;
        if (List->Entries)
            Entries = RtlReAllocateHeap(RtlGetProcessHeap(), 0, List->Entries, (SIZE_T)Allocated * EntrySize);
        else
            Entries = RtlAllocateHeap(RtlGetProcessHeap(), 0, (SIZE_T)Allocated * EntrySize);
        if (!Entries)
            return NULL;
        List->Entries = Entries;
        List->Allocated = Allocated;
    }

    Entries = (PUCHAR)List->Entries + (SIZE_T)List->Count++ * EntrySize;
    RtlZeroMemory(Entries, EntrySize);
    return Entries;
}

static NTSTATUS
BasepQueryTargetPeb(
    _In_ PTARGET_PROCESS Target,
    _Out_ PPEB *Peb)
{
    PROCESS_BASIC_INFORMATION Basic;
    NTSTATUS Status;

    Status = NtQueryInformationProcess(Target->Handle, ProcessBasicInformation, &Basic, sizeof(Basic), NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    *Peb = Basic.PebBaseAddress;
    return Basic.PebBaseAddress ? STATUS_SUCCESS : STATUS_PARTIAL_COPY;
}

static NTSTATUS
BasepAppendHeap(
    _In_ PTARGET_PROCESS Target,
    _In_ PVOID Heap,
    _In_ PVOID DefaultHeap,
    _Inout_ PSNAPSHOT_LIST List)
{
    LPHEAPLIST32 Entry = BasepAppendEntry(List, sizeof(*Entry));

    if (!Entry)
        return STATUS_NO_MEMORY;
    Entry->dwSize = sizeof(*Entry);
    Entry->th32ProcessID = Target->Id;
    Entry->th32HeapID = (ULONG_PTR)Heap;
    Entry->dwFlags = Heap == DefaultHeap ? HF32_DEFAULT : 0;
    return STATUS_SUCCESS;
}

static NTSTATUS
BasepSnapCurrentHeaps(
    _In_ PTARGET_PROCESS Target,
    _Inout_ PSNAPSHOT_LIST List)
{
    ULONG Count, Room = 0, i;
    PVOID *Heaps = NULL;
    NTSTATUS Status = STATUS_SUCCESS;

    /* Another thread may create a heap between the two calls */
    while ((Count = RtlGetProcessHeaps(Room, Heaps)) > Room)
    {
        if (Heaps)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Heaps);
        Room = Count + 8;
        Heaps = RtlAllocateHeap(RtlGetProcessHeap(), 0, Room * sizeof(*Heaps));
        if (!Heaps)
            return STATUS_NO_MEMORY;
    }
    for (i = 0; i < Count && NT_SUCCESS(Status); i++)
        Status = BasepAppendHeap(Target, Heaps[i], RtlGetProcessHeap(), List);
    if (Heaps)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Heaps);
    return Status;
}

static NTSTATUS
BasepSnapHeaps(
    _In_ PTARGET_PROCESS Target,
    _Inout_ PSNAPSHOT_LIST List)
{
    PVOID DefaultHeap, *Heaps, Heap;
    ULONG Count, i;
    NTSTATUS Status;
    PPEB Peb;

    if (Target->Current)
        return BasepSnapCurrentHeaps(Target, List);
    if (Target->Id % sizeof(ULONG))
        return STATUS_INVALID_CID;

    Status = BasepQueryTargetPeb(Target, &Peb);
    if (NT_SUCCESS(Status))
        Status = BasepReadTarget(Target, (ULONG_PTR)&Peb->ProcessHeap, &DefaultHeap, sizeof(DefaultHeap));
    if (NT_SUCCESS(Status))
        Status = BasepReadTarget(Target, (ULONG_PTR)&Peb->NumberOfHeaps, &Count, sizeof(Count));
    if (NT_SUCCESS(Status))
        Status = BasepReadTarget(Target, (ULONG_PTR)&Peb->ProcessHeaps, &Heaps, sizeof(Heaps));
    if (!NT_SUCCESS(Status))
        return Status;

    /* The list does not exist before the process has initialized itself */
    if (!Heaps)
        Count = 0;
    for (i = 0; i < min(Count, MAXIMUM_HEAPS) && NT_SUCCESS(Status); i++)
    {
        Status = BasepReadTarget(Target, (ULONG_PTR)&Heaps[i], &Heap, sizeof(Heap));
        if (NT_SUCCESS(Status))
            Status = BasepAppendHeap(Target, Heap, DefaultHeap, List);
    }
    return Status;
}

static NTSTATUS
BasepReadModule(
    _In_ PTARGET_PROCESS Target,
    _In_ BOOLEAN Wow64,
    _In_ ULONG_PTR Address,
    _Out_ PTARGET_MODULE Module)
{
    TH32_LDR_DATA_TABLE_ENTRY32 Entry32;
    LDR_DATA_TABLE_ENTRY Entry;
    NTSTATUS Status;

    if (Wow64)
    {
        Status = BasepReadTarget(Target, Address, &Entry32, sizeof(Entry32));
        if (!NT_SUCCESS(Status))
            return Status;
        Module->Next = Entry32.InLoadOrderLinks.Flink;
        Module->Base = Entry32.DllBase;
        Module->Size = Entry32.SizeOfImage;
        Module->FullName = Entry32.FullDllName.Buffer;
        Module->FullLength = Entry32.FullDllName.Length;
        Module->BaseName = Entry32.BaseDllName.Buffer;
        Module->BaseLength = Entry32.BaseDllName.Length;
        Module->LoadCount = Entry32.DdagNode ? Entry32.DdagNode + FIELD_OFFSET(TH32_DDAG_NODE32, LoadCount) : 0;
        return STATUS_SUCCESS;
    }

    Status = BasepReadTarget(Target, Address, &Entry, sizeof(Entry));
    if (!NT_SUCCESS(Status))
        return Status;
    Module->Next = (ULONG_PTR)Entry.InLoadOrderLinks.Flink;
    Module->Base = (ULONG_PTR)Entry.DllBase;
    Module->Size = Entry.SizeOfImage;
    Module->FullName = (ULONG_PTR)Entry.FullDllName.Buffer;
    Module->FullLength = Entry.FullDllName.Length;
    Module->BaseName = (ULONG_PTR)Entry.BaseDllName.Buffer;
    Module->BaseLength = Entry.BaseDllName.Length;
    Module->LoadCount = Entry.DdagNode ? (ULONG_PTR)&Entry.DdagNode->LoadCount : 0;
    return STATUS_SUCCESS;
}

static NTSTATUS
BasepReadTargetName(
    _In_ PTARGET_PROCESS Target,
    _In_ ULONG_PTR Address,
    _In_ USHORT Length,
    _Out_writes_z_(Size) PWSTR Buffer,
    _In_ ULONG Size)
{
    ULONG Characters = min(Length / sizeof(WCHAR), Size - 1);
    NTSTATUS Status = STATUS_SUCCESS;

    if (Characters)
        Status = BasepReadTarget(Target, Address, Buffer, Characters * sizeof(WCHAR));
    Buffer[NT_SUCCESS(Status) ? Characters : 0] = UNICODE_NULL;
    return Status;
}

/* A 32-bit process names the system directory it sees, which is another one for everybody else */
static VOID
BasepTranslateWow64Path(
    _Inout_updates_z_(MAX_PATH) PWSTR Path)
{
    ULONG System = BaseWindowsSystemDirectory.Length / sizeof(WCHAR);
    WCHAR Native[MAX_PATH], Directory[MAX_PATH];
    UNICODE_STRING String;
    UINT Length;

    RtlInitUnicodeString(&String, Path);
    if (!RtlPrefixUnicodeString(&BaseWindowsSystemDirectory, &String, TRUE) ||
        (Path[System] && Path[System] != L'\\'))
    {
        return;
    }
    Length = GetSystemWow64DirectoryW(Directory, RTL_NUMBER_OF(Directory));
    if (!Length || Length >= RTL_NUMBER_OF(Directory))
        return;
    RtlStringCchCopyW(Native, RTL_NUMBER_OF(Native), Path + System);
    RtlStringCchPrintfW(Path, MAX_PATH, L"%s%s", Directory, Native);
}

static NTSTATUS
BasepSnapModuleList(
    _In_ PTARGET_PROCESS Target,
    _In_ BOOLEAN Wow64,
    _In_ ULONG_PTR Head,
    _Inout_ PSNAPSHOT_LIST List)
{
    LPMODULEENTRY32W Entry;
    TARGET_MODULE Module;
    ULONG_PTR Current = 0;
    ULONG LoadCount, Seen;
    ULONG Head32;
    NTSTATUS Status;

    if (Wow64)
    {
        Status = BasepReadTarget(Target, Head, &Head32, sizeof(Head32));
        if (NT_SUCCESS(Status))
            Current = Head32;
    }
    else
    {
        Status = BasepReadTarget(Target, Head, &Current, sizeof(Current));
    }

    /* The process may still be starting, with no list yet, or change the list during the walk */
    for (Seen = 0; NT_SUCCESS(Status) && Current && Current != Head && Seen < MAXIMUM_MODULES; Seen++)
    {
        Status = BasepReadModule(Target, Wow64, Current, &Module);
        if (!NT_SUCCESS(Status))
            break;
        Current = Module.Next;

        Entry = BasepAppendEntry(List, sizeof(*Entry));
        if (!Entry)
            return STATUS_NO_MEMORY;
        LoadCount = 0;
        if (!NT_SUCCESS(BasepReadTargetName(Target, Module.BaseName, Module.BaseLength,
                                            Entry->szModule, RTL_NUMBER_OF(Entry->szModule))) ||
            !NT_SUCCESS(BasepReadTargetName(Target, Module.FullName, Module.FullLength,
                                            Entry->szExePath, RTL_NUMBER_OF(Entry->szExePath))) ||
            !Module.LoadCount ||
            !NT_SUCCESS(BasepReadTarget(Target, Module.LoadCount, &LoadCount, sizeof(LoadCount))))
        {
            List->Count--;
            continue;
        }
        if (Wow64)
            BasepTranslateWow64Path(Entry->szExePath);

        Entry->dwSize = sizeof(*Entry);
        Entry->th32ModuleID = 1;
        Entry->th32ProcessID = Target->Id;
        Entry->GlblcntUsage = min(LoadCount, MAXUSHORT);
        Entry->ProccntUsage = Entry->GlblcntUsage;
        Entry->modBaseAddr = (PBYTE)Module.Base;
        Entry->modBaseSize = Module.Size;
        Entry->hModule = (HMODULE)Module.Base;
    }
    return Status;
}

static NTSTATUS
BasepSnapNativeModules(
    _In_ PTARGET_PROCESS Target,
    _Inout_ PSNAPSHOT_LIST List)
{
    PPEB_LDR_DATA Ldr;
    ULONG_PTR Cookie;
    NTSTATUS Status;
    PPEB Peb;

    if (Target->Current)
    {
        Status = LdrLockLoaderLock(0, NULL, &Cookie);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = BasepSnapModuleList(Target, FALSE, (ULONG_PTR)&NtCurrentPeb()->Ldr->InLoadOrderModuleList, List);
        LdrUnlockLoaderLock(0, Cookie);
        return Status;
    }

    Status = BasepQueryTargetPeb(Target, &Peb);
    if (NT_SUCCESS(Status))
        Status = BasepReadTarget(Target, (ULONG_PTR)&Peb->Ldr, &Ldr, sizeof(Ldr));
    if (!NT_SUCCESS(Status) || !Ldr)
        return Status;
    return BasepSnapModuleList(Target, FALSE, (ULONG_PTR)&Ldr->InLoadOrderModuleList, List);
}

static NTSTATUS
BasepSnapWow64Modules(
    _In_ PTARGET_PROCESS Target,
    _Inout_ PSNAPSHOT_LIST List)
{
    ULONG_PTR Peb32 = 0;
    ULONG Ldr = 0;
    NTSTATUS Status;

    /* The lists of a 32-bit process are the native ones to a 32-bit caller */
    if (sizeof(PVOID) == sizeof(ULONG))
        return STATUS_SUCCESS;

    Status = NtQueryInformationProcess(Target->Handle, ProcessWow64Information, &Peb32, sizeof(Peb32), NULL);
    if (NT_SUCCESS(Status) && Peb32)
        Status = BasepReadTarget(Target, Peb32 + FIELD_OFFSET(TH32_PEB32, Ldr), &Ldr, sizeof(Ldr));
    if (!NT_SUCCESS(Status) || !Ldr)
        return Status;
    return BasepSnapModuleList(Target, TRUE, Ldr + FIELD_OFFSET(TH32_PEB_LDR_DATA32, InLoadOrderModuleList), List);
}

static NTSTATUS
BasepQuerySystemProcesses(
    _Outptr_ PSYSTEM_PROCESS_INFORMATION *Processes)
{
    ULONG Size = 0x10000, Needed;
    NTSTATUS Status;

    for (;;)
    {
        *Processes = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
        if (!*Processes)
            return STATUS_NO_MEMORY;
        Status = NtQuerySystemInformation(SystemProcessInformation, *Processes, Size, &Needed);
        if (NT_SUCCESS(Status))
            return Status;
        RtlFreeHeap(RtlGetProcessHeap(), 0, *Processes);
        if (Status != STATUS_INFO_LENGTH_MISMATCH)
            return Status;

        /* The new size leaves room for processes started before the next call */
        Size = max(Needed, Size) + 0x4000;
    }
}

static NTSTATUS
BasepSnapThreads(
    _In_ PSYSTEM_PROCESS_INFORMATION Process,
    _Inout_ PSNAPSHOT_LIST Threads)
{
    PSYSTEM_THREAD_INFORMATION Information = (PVOID)(Process + 1);
    LPTHREADENTRY32 Thread;
    ULONG i;

    for (i = 0; i < Process->NumberOfThreads; i++)
    {
        Thread = BasepAppendEntry(Threads, sizeof(*Thread));
        if (!Thread)
            return STATUS_NO_MEMORY;
        Thread->dwSize = sizeof(*Thread);
        Thread->th32ThreadID = HandleToUlong(Information[i].ClientId.UniqueThread);
        Thread->th32OwnerProcessID = HandleToUlong(Information[i].ClientId.UniqueProcess);
        Thread->tpBasePri = Information[i].BasePriority;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
BasepSnapProcesses(
    _Inout_ PSNAPSHOT_LIST Processes,
    _Inout_ PSNAPSHOT_LIST Threads)
{
    static const UNICODE_STRING IdleName = RTL_CONSTANT_STRING(L"[System Process]");
    PSYSTEM_PROCESS_INFORMATION First, Process;
    const UNICODE_STRING *Name;
    LPPROCESSENTRY32W Entry;
    NTSTATUS Status;

    Status = BasepQuerySystemProcesses(&First);
    if (!NT_SUCCESS(Status))
        return Status;

    for (Process = First; ; Process = (PVOID)((PUCHAR)Process + Process->NextEntryOffset))
    {
        Entry = BasepAppendEntry(Processes, sizeof(*Entry));
        if (!Entry)
        {
            Status = STATUS_NO_MEMORY;
            break;
        }
        Entry->dwSize = sizeof(*Entry);
        Entry->cntThreads = Process->NumberOfThreads;
        Entry->th32ProcessID = HandleToUlong(Process->UniqueProcessId);
        Entry->th32ParentProcessID = HandleToUlong(Process->InheritedFromUniqueProcessId);
        Entry->pcPriClassBase = Process->BasePriority;
        Name = Process->UniqueProcessId ? &Process->ImageName : &IdleName;
        if (Name->Buffer)
            RtlStringCchCopyNW(Entry->szExeFile, RTL_NUMBER_OF(Entry->szExeFile), Name->Buffer, Name->Length / sizeof(WCHAR));

        Status = BasepSnapThreads(Process, Threads);
        if (!NT_SUCCESS(Status) || !Process->NextEntryOffset)
            break;
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, First);
    return Status;
}

static NTSTATUS
BasepCreateSnapshotSection(
    _In_ DWORD Flags,
    _In_reads_(SnapshotListCount) const SNAPSHOT_LIST *Lists,
    _Out_ PHANDLE Section)
{
    PSNAPSHOT_HEADER Header = NULL;
    OBJECT_ATTRIBUTES Attributes;
    LARGE_INTEGER SectionSize;
    SIZE_T ViewSize = 0, Bytes;
    ULONG Offset = sizeof(*Header), i;
    NTSTATUS Status;

    SectionSize.QuadPart = sizeof(*Header);
    for (i = 0; i < SnapshotListCount; i++)
        SectionSize.QuadPart += ALIGN_UP_BY((ULONGLONG)Lists[i].Count * BasepSnapshotEntrySizes[i], sizeof(ULONGLONG));
    if (SectionSize.HighPart)
        return STATUS_NO_MEMORY;

    InitializeObjectAttributes(&Attributes, NULL, Flags & TH32CS_INHERIT ? OBJ_INHERIT : 0, NULL, NULL);
    Status = NtCreateSection(Section, SNAPSHOT_ACCESS, &Attributes, &SectionSize, PAGE_READWRITE, SEC_COMMIT, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtMapViewOfSection(*Section, NtCurrentProcess(), (PVOID *)&Header, 0, 0, NULL, &ViewSize, ViewUnmap, 0, PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
    {
        NtClose(*Section);
        return Status;
    }

    for (i = 0; i < SnapshotListCount; i++)
    {
        Bytes = (SIZE_T)Lists[i].Count * BasepSnapshotEntrySizes[i];
        ASSERT(Offset + Bytes <= ViewSize);
        Header->Lists[i].Offset = Offset;
        Header->Lists[i].Count = Lists[i].Count;
        Header->Lists[i].Current = 0;
        if (Bytes)
            RtlCopyMemory((PUCHAR)Header + Offset, Lists[i].Entries, Bytes);
        Offset += (ULONG)ALIGN_UP_BY(Bytes, sizeof(ULONGLONG));
    }
    NtUnmapViewOfSection(NtCurrentProcess(), Header);
    return STATUS_SUCCESS;
}

HANDLE
WINAPI
CreateToolhelp32Snapshot(DWORD dwFlags, DWORD th32ProcessID)
{
    SNAPSHOT_LIST Lists[SnapshotListCount] = { 0 };
    TARGET_PROCESS Target;
    HANDLE Section = INVALID_HANDLE_VALUE;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG i;

    if (dwFlags & (TH32CS_SNAPHEAPLIST | TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32))
    {
        Status = BasepOpenTarget(th32ProcessID, &Target);
        if (NT_SUCCESS(Status))
        {
            if (dwFlags & TH32CS_SNAPHEAPLIST)
                Status = BasepSnapHeaps(&Target, &Lists[SnapshotHeaps]);
            if (NT_SUCCESS(Status) && (dwFlags & TH32CS_SNAPMODULE))
                Status = BasepSnapNativeModules(&Target, &Lists[SnapshotModules]);
            if (NT_SUCCESS(Status) && (dwFlags & TH32CS_SNAPMODULE32))
                Status = BasepSnapWow64Modules(&Target, &Lists[SnapshotModules]);
            BasepCloseTarget(&Target);
        }
    }

    /* Processes and threads come together */
    if (NT_SUCCESS(Status) && (dwFlags & (TH32CS_SNAPPROCESS | TH32CS_SNAPTHREAD)))
        Status = BasepSnapProcesses(&Lists[SnapshotProcesses], &Lists[SnapshotThreads]);
    if (NT_SUCCESS(Status))
        Status = BasepCreateSnapshotSection(dwFlags, Lists, &Section);

    for (i = 0; i < SnapshotListCount; i++)
    {
        if (Lists[i].Entries)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Lists[i].Entries);
    }
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return INVALID_HANDLE_VALUE;
    }
    return Section;
}

static BOOL
BasepReadSnapshot(
    _In_ HANDLE Snapshot,
    _In_ SNAPSHOT_LIST_TYPE Type,
    _In_ BOOLEAN First,
    _Out_ PVOID Entry)
{
    ULONG EntrySize = BasepSnapshotEntrySizes[Type], Index;
    PSNAPSHOT_HEADER Header = NULL;
    SIZE_T ViewSize = 0;
    NTSTATUS Status;
    BOOL Found;

    Status = NtMapViewOfSection(Snapshot, NtCurrentProcess(), (PVOID *)&Header, 0, 0, NULL, &ViewSize, ViewUnmap, 0, PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    if (First)
        Header->Lists[Type].Current = 0;
    Index = Header->Lists[Type].Current;
    Found = Index < Header->Lists[Type].Count;
    if (Found)
    {
        RtlCopyMemory(Entry, (PUCHAR)Header + Header->Lists[Type].Offset + (SIZE_T)Index * EntrySize, EntrySize);
        Header->Lists[Type].Current++;
    }
    NtUnmapViewOfSection(NtCurrentProcess(), Header);

    if (!Found)
    {
        /* The first entry of an empty list is cleared, a list that ended leaves the last one */
        if (First)
        {
            RtlZeroMemory(Entry, EntrySize);
            *(PULONG)Entry = EntrySize;
        }
        SetLastError(ERROR_NO_MORE_FILES);
    }
    return Found;
}

static BOOL
BasepReadSizedEntry(
    _In_ HANDLE Snapshot,
    _In_ SNAPSHOT_LIST_TYPE Type,
    _In_ BOOLEAN First,
    _In_ SIZE_T Size,
    _Out_ PVOID Entry)
{
    if (Size != BasepSnapshotEntrySizes[Type])
    {
        SetLastError(ERROR_BAD_LENGTH);
        return FALSE;
    }
    return BasepReadSnapshot(Snapshot, Type, First, Entry);
}

static VOID
BasepCopyAnsiName(
    _In_ PCWSTR Name,
    _Out_writes_z_(Size) PSTR Buffer,
    _In_ ULONG Size)
{
    ULONG Written = 0;

    RtlUnicodeToMultiByteN(Buffer, Size - 1, &Written, Name, (ULONG)wcslen(Name) * sizeof(WCHAR));
    Buffer[Written] = ANSI_NULL;
}

static BOOL
BasepReadProcessA(
    _In_ HANDLE Snapshot,
    _In_ BOOLEAN First,
    _Inout_ LPPROCESSENTRY32 Entry)
{
    PROCESSENTRY32W Wide = { 0 };
    BOOL Result;

    if (Entry->dwSize < sizeof(*Entry))
    {
        SetLastError(ERROR_BAD_LENGTH);
        return FALSE;
    }
    Result = BasepReadSnapshot(Snapshot, SnapshotProcesses, First, &Wide);
    if (!Result && (!First || GetLastError() != ERROR_NO_MORE_FILES))
        return FALSE;
    Entry->cntUsage = Wide.cntUsage;
    Entry->th32ProcessID = Wide.th32ProcessID;
    Entry->th32DefaultHeapID = Wide.th32DefaultHeapID;
    Entry->th32ModuleID = Wide.th32ModuleID;
    Entry->cntThreads = Wide.cntThreads;
    Entry->th32ParentProcessID = Wide.th32ParentProcessID;
    Entry->pcPriClassBase = Wide.pcPriClassBase;
    Entry->dwFlags = Wide.dwFlags;
    BasepCopyAnsiName(Wide.szExeFile, Entry->szExeFile, RTL_NUMBER_OF(Entry->szExeFile));
    return Result;
}

static BOOL
BasepReadModuleA(
    _In_ HANDLE Snapshot,
    _In_ BOOLEAN First,
    _Inout_ LPMODULEENTRY32 Entry)
{
    MODULEENTRY32W Wide = { 0 };
    BOOL Result;

    if (Entry->dwSize < sizeof(*Entry))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Result = BasepReadSnapshot(Snapshot, SnapshotModules, First, &Wide);
    if (!Result && (!First || GetLastError() != ERROR_NO_MORE_FILES))
        return FALSE;
    Entry->th32ModuleID = Wide.th32ModuleID;
    Entry->th32ProcessID = Wide.th32ProcessID;
    Entry->GlblcntUsage = Wide.GlblcntUsage;
    Entry->ProccntUsage = Wide.ProccntUsage;
    Entry->modBaseAddr = Wide.modBaseAddr;
    Entry->modBaseSize = Wide.modBaseSize;
    Entry->hModule = Wide.hModule;
    BasepCopyAnsiName(Wide.szModule, Entry->szModule, RTL_NUMBER_OF(Entry->szModule));
    BasepCopyAnsiName(Wide.szExePath, Entry->szExePath, RTL_NUMBER_OF(Entry->szExePath));
    return Result;
}

BOOL
WINAPI
Heap32ListFirst(HANDLE hSnapshot, LPHEAPLIST32 lphl)
{
    return BasepReadSizedEntry(hSnapshot, SnapshotHeaps, TRUE, lphl->dwSize, lphl);
}

BOOL
WINAPI
Heap32ListNext(HANDLE hSnapshot, LPHEAPLIST32 lphl)
{
    return BasepReadSizedEntry(hSnapshot, SnapshotHeaps, FALSE, lphl->dwSize, lphl);
}

BOOL
WINAPI
Process32FirstW(HANDLE hSnapshot, LPPROCESSENTRY32W lppe)
{
    return BasepReadSizedEntry(hSnapshot, SnapshotProcesses, TRUE, lppe->dwSize, lppe);
}

BOOL
WINAPI
Process32NextW(HANDLE hSnapshot, LPPROCESSENTRY32W lppe)
{
    return BasepReadSizedEntry(hSnapshot, SnapshotProcesses, FALSE, lppe->dwSize, lppe);
}

BOOL
WINAPI
Process32First(HANDLE hSnapshot, LPPROCESSENTRY32 lppe)
{
    return BasepReadProcessA(hSnapshot, TRUE, lppe);
}

BOOL
WINAPI
Process32Next(HANDLE hSnapshot, LPPROCESSENTRY32 lppe)
{
    return BasepReadProcessA(hSnapshot, FALSE, lppe);
}

BOOL
WINAPI
Thread32First(HANDLE hSnapshot, LPTHREADENTRY32 lpte)
{
    return BasepReadSizedEntry(hSnapshot, SnapshotThreads, TRUE, lpte->dwSize, lpte);
}

BOOL
WINAPI
Thread32Next(HANDLE hSnapshot, LPTHREADENTRY32 lpte)
{
    return BasepReadSizedEntry(hSnapshot, SnapshotThreads, FALSE, lpte->dwSize, lpte);
}

BOOL
WINAPI
Module32FirstW(HANDLE hSnapshot, LPMODULEENTRY32W lpme)
{
    return BasepReadSizedEntry(hSnapshot, SnapshotModules, TRUE, lpme->dwSize, lpme);
}

BOOL
WINAPI
Module32NextW(HANDLE hSnapshot, LPMODULEENTRY32W lpme)
{
    return BasepReadSizedEntry(hSnapshot, SnapshotModules, FALSE, lpme->dwSize, lpme);
}

BOOL
WINAPI
Module32First(HANDLE hSnapshot, LPMODULEENTRY32 lpme)
{
    return BasepReadModuleA(hSnapshot, TRUE, lpme);
}

BOOL
WINAPI
Module32Next(HANDLE hSnapshot, LPMODULEENTRY32 lpme)
{
    return BasepReadModuleA(hSnapshot, FALSE, lpme);
}

static BOOLEAN
BasepIsProcessHeap(
    _In_ PTARGET_PROCESS Target,
    _In_ ULONG_PTR Heap)
{
    SNAPSHOT_LIST List = { 0 };
    BOOLEAN Found = FALSE;
    ULONG i;

    if (NT_SUCCESS(BasepSnapHeaps(Target, &List)))
    {
        for (i = 0; i < List.Count && !Found; i++)
            Found = ((LPHEAPLIST32)List.Entries)[i].th32HeapID == Heap;
    }
    if (List.Entries)
        RtlFreeHeap(RtlGetProcessHeap(), 0, List.Entries);
    return Found;
}

/* Only blocks in use are listed, each with its header and rounded as the heap rounds it */
static BOOL
BasepReadHeapBlock(
    _Inout_ LPHEAPENTRY32 Entry,
    _In_ DWORD ProcessId,
    _In_ ULONG_PTR Heap,
    _In_ DWORD Index)
{
    RTL_HEAP_WALK_ENTRY Walk = { 0 };
    TARGET_PROCESS Target;
    BOOL Found = FALSE;
    NTSTATUS Status;

    if (Entry->dwSize != sizeof(*Entry))
    {
        SetLastError(ERROR_BAD_LENGTH);
        return FALSE;
    }
    if (!ProcessId)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    Status = BasepOpenTarget(ProcessId, &Target);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    /* TODO: the blocks of another process need a walk that runs inside it */
    if (Target.Current && BasepIsProcessHeap(&Target, Heap) && RtlLockHeap((PVOID)Heap))
    {
        DWORD Seen = 0;

        while (!Found && NT_SUCCESS(RtlWalkHeap((PVOID)Heap, &Walk)))
            Found = (Walk.Flags & RTL_HEAP_ENTRY_BUSY) && !(Walk.Flags & RTL_HEAP_ENTRY_REGION) && Seen++ == Index;
        RtlUnlockHeap((PVOID)Heap);
        if (!Found && Seen)
            SetLastError(ERROR_NO_MORE_FILES);
    }
    BasepCloseTarget(&Target);
    if (!Found)
        return FALSE;

    Entry->hHandle = (HANDLE)Heap;
    Entry->dwAddress = (ULONG_PTR)Walk.DataAddress;
    Entry->dwBlockSize = Walk.DataSize + Walk.OverheadBytes;
    Entry->dwFlags = LF32_FIXED;
    Entry->dwLockCount = 0;
    Entry->dwResvd = Index;
    Entry->th32ProcessID = ProcessId;
    Entry->th32HeapID = Heap;
    return TRUE;
}

BOOL
WINAPI
Heap32First(LPHEAPENTRY32 lphe, DWORD th32ProcessID, ULONG_PTR th32HeapID)
{
    return BasepReadHeapBlock(lphe, th32ProcessID, th32HeapID, 0);
}

BOOL
WINAPI
Heap32Next(LPHEAPENTRY32 lphe)
{
    return BasepReadHeapBlock(lphe, lphe->th32ProcessID, lphe->th32HeapID, lphe->dwResvd + 1);
}

BOOL
WINAPI
Toolhelp32ReadProcessMemory(DWORD th32ProcessID, LPCVOID lpBaseAddress, LPVOID lpBuffer, SIZE_T cbRead,
                            SIZE_T *lpNumberOfBytesRead)
{
    HANDLE Process = OpenProcess(PROCESS_VM_READ, FALSE, th32ProcessID);
    BOOL Result;

    if (!Process)
        return FALSE;
    Result = ReadProcessMemory(Process, lpBaseAddress, lpBuffer, cbRead, lpNumberOfBytesRead);
    NtClose(Process);
    return Result;
}
