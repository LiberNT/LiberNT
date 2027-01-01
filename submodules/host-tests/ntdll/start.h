/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Threads, tokens, a registry and named objects around the code that starts a process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define HOST_REAL_START
#include "submodules/host-tests/ntdll/library.h"

#include <stdarg.h>

#define MAX_THREADS 6
#define MAX_VALUES 12
#define THREAD_HANDLES 0x5000
#define KEY_HANDLES 0x6000
#define ROOT_KEY ((HANDLE)KEY_HANDLES)
#define IMAGE_KEY ((HANDLE)(KEY_HANDLES + 4))
#define POLICY_KEY ((HANDLE)(KEY_HANDLES + 8))
#define TOKEN_HANDLE ((HANDLE)0x7000)
#define DIRECTORY_HANDLE KNOWN_DLLS
#define LINK_HANDLE ((HANDLE)0x3004)
#define OPTIONS_PATH L"\\Registry\\Machine\\Software\\Microsoft\\Windows NT\\CurrentVersion\\Image File Execution Options"
#define TLS_RVA 0x2100

typedef struct _FAKE_THREAD
{
    TEB Teb;
    NTSTATUS ExitStatus, OpenStatus;
    BOOLEAN TebIsGone;
} FAKE_THREAD;

typedef struct _FAKE_VALUE
{
    HANDLE Key;
    PCWSTR Name;
    ULONG Type, Length;
    const void *Data;
} FAKE_VALUE;

static struct
{
    CHAR Log[2048];
    FAKE_THREAD Threads[MAX_THREADS];
    ULONG ThreadCount, OpenThreads, OpenKeys, OpenObjects;
    BOOLEAN Impersonating;
    FAKE_VALUE Values[MAX_VALUES];
    ULONG ValueCount, KeysOpened;
    BOOLEAN NoRootKey, NoImageKey;
    WCHAR KeyName[64];
    ACCESS_MASK KeyAccess;
    /* A value that grows after this many queries */
    ULONG GrowAfter;
    ULONG Delays;
    LONGLONG LastDelay;
    void (*OnDelay)(void);
    NTSTATUS Terminated, Raised;
    ULONG ActivationStacks;
    NTSTATUS ProtectStatus;
    BOOLEAN ProtectReally;
    ULONG Protects;
    LARGE_INTEGER Counter;
} System;

static void Note(PCSTR Format, ...)
{
    ULONG Used = strlen(System.Log);
    va_list Arguments;

    va_start(Arguments, Format);
    vsnprintf(System.Log + Used, sizeof(System.Log) - Used, Format, Arguments);
    va_end(Arguments);
}
#define CHECK_LOG(Expected) \
    do { HOST_CHECK_MSG(!strcmp(System.Log, Expected), "log is \"%s\", not \"%s\"", System.Log, Expected); System.Log[0] = 0; } while (0)
#define CHECK_VALUE(Value, Expected) \
    HOST_CHECK_MSG((ULONG64)(Value) == (ULONG64)(Expected), #Value " is %#llx, not %#llx", (unsigned long long)(ULONG64)(Value), \
                   (unsigned long long)(ULONG64)(Expected))

/* THREADS *******************************************************************/

static BOOLEAN CloseOther(HANDLE Handle)
{
    ULONG_PTR Value = (ULONG_PTR)Handle;

    if (Value >= THREAD_HANDLES && Value < THREAD_HANDLES + 4 * MAX_THREADS)
        System.OpenThreads--;
    else if (Value >= KEY_HANDLES && Value < KEY_HANDLES + 0x100)
        System.OpenKeys--;
    else if (Handle == TOKEN_HANDLE || Handle == DIRECTORY_HANDLE || Handle == LINK_HANDLE)
        System.OpenObjects--;
    else
        return FALSE;
    return TRUE;
}
static PTEB StartThread(void)
{
    FAKE_THREAD *Thread = &System.Threads[System.ThreadCount++];

    HOST_CHECK(System.ThreadCount <= MAX_THREADS);
    memset(Thread, 0, sizeof(*Thread));
    Thread->ExitStatus = STATUS_PENDING;
    Thread->Teb.NtTib.Self = &Thread->Teb.NtTib;
    Thread->Teb.ProcessEnvironmentBlock = &World.Peb;
    Thread->Teb.ClientId.UniqueProcess = World.Teb.ClientId.UniqueProcess;
    Thread->Teb.ClientId.UniqueThread = (HANDLE)(ULONG_PTR)(0x100 + 4 * System.ThreadCount);
    Thread->Teb.RealClientId = Thread->Teb.ClientId;
    return &Thread->Teb;
}
/* Index 0 is the first thread */
static NTSTATUS OpenFakeThread(ULONG Index, PHANDLE Handle)
{
    if (Index && !NT_SUCCESS(System.Threads[Index - 1].OpenStatus))
        return System.Threads[Index - 1].OpenStatus;
    /* A thread of the process is not open to the one that is impersonated */
    if (System.Impersonating)
        return STATUS_ACCESS_DENIED;
    System.OpenThreads++;
    *Handle = HANDLE_OF(THREAD_HANDLES, Index);
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtGetNextThread(HANDLE Process, HANDLE Thread, ACCESS_MASK Access, ULONG Attributes, ULONG Flags, PHANDLE Next)
{
    ULONG Index = Thread ? INDEX_OF(THREAD_HANDLES, Thread) + 1 : 0;
    NTSTATUS Status = STATUS_NO_MORE_ENTRIES;

    HOST_CHECK(Process == NtCurrentProcess() && Access == THREAD_QUERY_INFORMATION && !Attributes && !Flags);
    for (; Index <= System.ThreadCount; Index++)
    {
        Status = OpenFakeThread(Index, Next);
        if (Status != STATUS_ACCESS_DENIED)
            break;
        Status = STATUS_NO_MORE_ENTRIES;
    }
    return Status;
}
NTSTATUS NTAPI NtQueryInformationThread(HANDLE Thread, THREADINFOCLASS Class, PVOID Buffer, ULONG Size, PULONG Length)
{
    PTHREAD_BASIC_INFORMATION Basic = Buffer;
    ULONG Index;

    if (Class == ThreadHideFromDebugger)
    {
        *(PBOOLEAN)Buffer = FALSE;
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Class == ThreadBasicInformation && Size == sizeof(*Basic));
    Index = INDEX_OF(THREAD_HANDLES, Thread);
    memset(Basic, 0, sizeof(*Basic));
    Basic->ExitStatus = Index ? System.Threads[Index - 1].ExitStatus : STATUS_PENDING;
    Basic->TebBaseAddress = !Index ? (PVOID)&World.Teb : System.Threads[Index - 1].TebIsGone ? BAD : (PVOID)&System.Threads[Index - 1].Teb;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtOpenThreadToken(HANDLE Thread, ACCESS_MASK Access, BOOLEAN OpenAsSelf, PHANDLE Token)
{
    if (!System.Impersonating)
        return STATUS_NO_TOKEN;
    System.OpenObjects++;
    *Token = TOKEN_HANDLE;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtSetInformationThread(HANDLE Thread, THREADINFOCLASS Class, PVOID Buffer, ULONG Size)
{
    HOST_CHECK(Class == ThreadImpersonationToken && Size == sizeof(HANDLE));
    HOST_CHECK(*(PHANDLE)Buffer == NULL || *(PHANDLE)Buffer == TOKEN_HANDLE);
    System.Impersonating = *(PHANDLE)Buffer != NULL;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtDelayExecution(BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    System.Delays++;
    System.LastDelay = Interval->QuadPart;
    if (System.OnDelay)
        System.OnDelay();
    HOST_CHECK(System.Delays < 100);
    if (System.Delays >= 100)
        _exit(9);
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtTerminateProcess(HANDLE Process, NTSTATUS Status)
{
    System.Terminated = Status;
    Note("terminate ");
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtQueryPerformanceCounter(PLARGE_INTEGER Counter, PLARGE_INTEGER Frequency)
{
    *Counter = System.Counter;
    return STATUS_SUCCESS;
}

/* MEMORY PROTECTION *********************************************************/

NTSTATUS NTAPI NtProtectVirtualMemory(HANDLE Process, PVOID *Base, PSIZE_T Size, ULONG Protection, PULONG Old)
{
    ULONG_PTR First = (ULONG_PTR)*Base & ~(ULONG_PTR)0xFFF, End = ((ULONG_PTR)*Base + *Size + 0xFFF) & ~(ULONG_PTR)0xFFF;

    if (!NT_SUCCESS(System.ProtectStatus))
        return System.ProtectStatus;
    *Old = Protection == PAGE_READWRITE ? PAGE_READONLY : PAGE_READWRITE;
    if (Protection == PAGE_READONLY && !System.ProtectReally)
        return STATUS_SUCCESS;
    HOST_CHECK(mprotect((PVOID)First, End - First, Protection == PAGE_READONLY ? PROT_READ : PROT_READ | PROT_WRITE) == 0);
    *Base = (PVOID)First;
    *Size = End - First;
    System.Protects++;
    return STATUS_SUCCESS;
}
PIMAGE_SECTION_HEADER NTAPI RtlImageRvaToSection(PIMAGE_NT_HEADERS Headers, PVOID Base, ULONG Rva)
{
    PIMAGE Image = Base;
    ULONG i;

    for (i = 0; i < Headers->FileHeader.NumberOfSections; i++)
    {
        if (Rva - Image->Sections[i].VirtualAddress < Image->Sections[i].SizeOfRawData)
            return (PIMAGE_SECTION_HEADER)&Image->Sections[i];
    }
    return NULL;
}

/* FLS AND ACTIVATION CONTEXTS ***********************************************/

PTEB_FLS_DATA NTAPI RtlpAllocateFlsData(VOID)
{
    Note("fls+ ");
    return (PVOID)(ULONG_PTR)0xF15;
}
VOID NTAPI RtlProcessFlsData(PVOID Data, ULONG Flags)
{
    if (Flags == 2)
        HOST_CHECK(CurrentTeb == NULL || CurrentTeb->ThreadLocalStoragePointer == NULL);
    Note("fls%u%s ", Flags, Data ? "" : "(null)");
}
NTSTATUS NTAPI RtlAllocateActivationContextStack(PACTIVATION_CONTEXT_STACK *Stack)
{
    if (World.NoMemory)
        return STATUS_NO_MEMORY;
    System.ActivationStacks++;
    *Stack = (PVOID)0xACC;
    return STATUS_SUCCESS;
}
VOID NTAPI RtlFreeThreadActivationContextStack(VOID)
{
    System.ActivationStacks -= NtCurrentTeb()->ActivationContextStackPointer != NULL;
    NtCurrentTeb()->ActivationContextStackPointer = NULL;
    Note("actctx- ");
}
VOID NTAPI RtlpFreeThreadPreferredUILanguages(VOID) { Note("languages- "); }
VOID LdrpArchDetachThread(VOID) { Note("arch- "); }

/* REGISTRY ******************************************************************/

static NTSTATUS OpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    HANDLE Found = POLICY_KEY;
    ULONG i;

    if (Attributes->RootDirectory)
    {
        HOST_CHECK(Attributes->RootDirectory == ROOT_KEY);
        for (i = 0; i < Attributes->ObjectName->Length / sizeof(WCHAR) && i < RTL_NUMBER_OF(System.KeyName) - 1; i++)
            System.KeyName[i] = Attributes->ObjectName->Buffer[i];
        System.KeyName[i] = 0;
        System.KeyAccess = Access;
        if (System.NoImageKey)
            return STATUS_OBJECT_NAME_NOT_FOUND;
        Found = IMAGE_KEY;
    }
    else if (IsText(Attributes->ObjectName, OPTIONS_PATH))
    {
        if (System.NoRootKey)
            return STATUS_OBJECT_NAME_NOT_FOUND;
        Found = ROOT_KEY;
    }
    else
    {
        for (i = 0; i < System.ValueCount && System.Values[i].Key != POLICY_KEY; i++);
        if (i == System.ValueCount)
            return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    System.KeysOpened++;
    System.OpenKeys++;
    *Key = Found;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes) { return OpenKey(Key, Access, Attributes); }
static NTSTATUS QueryValue(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Buffer, ULONG Size, PULONG Needed)
{
    PKEY_VALUE_PARTIAL_INFORMATION Information = Buffer;
    ULONG i, Length;

    HOST_CHECK(Class == KeyValuePartialInformation);
    for (i = 0; i < System.ValueCount && (System.Values[i].Key != Key || !IsText(Name, System.Values[i].Name)); i++);
    if (i == System.ValueCount)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    Length = System.Values[i].Length;
    if (System.GrowAfter && --System.GrowAfter)
        Length -= 0x80;
    *Needed = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + Length;
    if (Size < FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data))
        return STATUS_BUFFER_TOO_SMALL;
    Information->TitleIndex = 0;
    Information->Type = System.Values[i].Type;
    Information->DataLength = Length;
    memcpy(Information->Data, System.Values[i].Data, min(Length, Size - FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data)));
    return Size < *Needed ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}
NTSTATUS NTAPI NtQueryValueKey(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Buffer, ULONG Size, PULONG Needed)
{
    return QueryValue(Key, Name, Class, Buffer, Size, Needed);
}
static void AddValue(HANDLE Key, PCWSTR Name, ULONG Type, const void *Data, ULONG Length)
{
    HOST_CHECK(System.ValueCount < MAX_VALUES);
    System.Values[System.ValueCount++] = (FAKE_VALUE){ Key, Name, Type, Length, Data };
}

/* MODULES *******************************************************************/

typedef struct _FAKE_MODULE
{
    PLDR_DATA_TABLE_ENTRY Entry;
    PIMAGE Image;
    CHAR Letter;
    BOOLEAN Refuses, Raises;
    void (*OnCall)(ULONG Reason);
} FAKE_MODULE, *PFAKE_MODULE;

static FAKE_MODULE Modules[24];
static ULONG ModuleCount;

static PFAKE_MODULE ModuleOf(PVOID Base)
{
    ULONG i;

    for (i = 0; i < ModuleCount && Modules[i].Image != Base; i++);
    HOST_CHECK(i < ModuleCount);
    return &Modules[i];
}
/* An entry point is an upper-case letter, a TLS callback a lower-case one, each with the reason */
static BOOLEAN NTAPI ModuleEntry(PVOID Base, ULONG Reason, PVOID Context)
{
    PFAKE_MODULE Module = ModuleOf(Base);

    HOST_CHECK(World.ActiveContext == Module->Entry->EntryPointActivationContext);
    HOST_CHECK(LdrpInLdrInit || LdrpOwnsLoaderLock());
    Note("%c%u%s ", Module->Letter, Reason, Context == (PVOID)1 ? "!" : Context ? "*" : "");
    if (Module->OnCall)
        Module->OnCall(Reason);
    if (Module->Raises)
        *(volatile ULONG *)BAD = 0;
    return !Module->Refuses;
}
static VOID NTAPI ModuleCallback(PVOID Base, ULONG Reason, PVOID Context)
{
    PFAKE_MODULE Module = ModuleOf(Base);

    HOST_CHECK(World.ActiveContext == Module->Entry->EntryPointActivationContext && Context == NULL);
    HOST_CHECK(NtCurrentTeb()->ThreadLocalStoragePointer != NULL);
    Note("%c%u ", Module->Letter + 'a' - 'A', Reason);
}

static PIMAGE_TLS_DIRECTORY64 TlsOf(PFAKE_MODULE Module) { return (PVOID)((PUCHAR)Module->Image + TLS_RVA); }
static PULONG IndexOf(PFAKE_MODULE Module) { return (PULONG)((PUCHAR)Module->Image + TLS_RVA + 0x100); }

static PFAKE_MODULE AddModule(CHAR Letter)
{
    PFAKE_MODULE Module = &Modules[ModuleCount++];
    PIMAGE Template = NewImage(Letter);
    WCHAR Path[] = L"C:\\App\\?.dll";
    UNICODE_STRING Text;

    memset(Module, 0, sizeof(*Module));
    Path[7] = Letter;
    Module->Letter = Letter;
    Module->Image = mmap(NULL, IMAGE_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    memcpy(Module->Image, Template, IMAGE_SIZE);
    free(Template);
    Module->Entry = LdrpAllocateDataTableEntry(Module->Image);
    Module->Entry->Flags = LDRP_IMAGE_DLL;
    Module->Entry->EntryPoint = ModuleEntry;
    Module->Entry->EntryPointActivationContext = (PVOID)(ULONG_PTR)(0xA000 + Letter);
    RtlInitUnicodeString(&Text, Path);
    Module->Entry->FullDllName.Buffer = RtlAllocateHeap(LdrpHeap, 0, Text.MaximumLength);
    Module->Entry->FullDllName.Length = Text.Length;
    Module->Entry->FullDllName.MaximumLength = Text.MaximumLength;
    memcpy(Module->Entry->FullDllName.Buffer, Path, Text.MaximumLength);
    Module->Entry->BaseDllName.Buffer = Module->Entry->FullDllName.Buffer + 7;
    Module->Entry->BaseDllName.Length = 5 * sizeof(WCHAR);
    Module->Entry->BaseDllName.MaximumLength = 6 * sizeof(WCHAR);
    LdrpInsertMemoryTableEntry(Module->Entry);
    InsertTailList(&World.Peb.Ldr->InInitializationOrderModuleList, &Module->Entry->InInitializationOrderLinks);
    return Module;
}
/* RawSize bytes that hold the letter, then ZeroSize bytes of 0 */
static void AddTls(PFAKE_MODULE Module, ULONG RawSize, ULONG ZeroSize, ULONG AlignmentCode)
{
    PIMAGE_TLS_DIRECTORY64 Tls = TlsOf(Module);
    PUCHAR Base = (PUCHAR)Module->Image;

    Module->Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS] = (IMAGE_DATA_DIRECTORY){ TLS_RVA, sizeof(*Tls) };
    Tls->StartAddressOfRawData = (ULONG_PTR)Base + 0x2400;
    Tls->EndAddressOfRawData = Tls->StartAddressOfRawData + RawSize;
    Tls->AddressOfIndex = (ULONG_PTR)IndexOf(Module);
    Tls->AddressOfCallBacks = (ULONG_PTR)Base + TLS_RVA + 0x200;
    Tls->SizeOfZeroFill = ZeroSize;
    Tls->Characteristics = AlignmentCode << 20;
    *(PVOID *)(ULONG_PTR)Tls->AddressOfCallBacks = ModuleCallback;
    memset(Base + 0x2400, Module->Letter, RawSize);
    *IndexOf(Module) = 0x7777;
}
static PFAKE_MODULE AddProgram(void)
{
    PFAKE_MODULE Program = AddModule('P');

    RemoveEntryList(&Program->Entry->InInitializationOrderLinks);
    Program->Entry->InInitializationOrderLinks.Flink = Program->Entry->InInitializationOrderLinks.Blink = NULL;
    Program->Entry->EntryPoint = NULL;
    World.Peb.ImageBaseAddress = Program->Image;
    LdrpImageEntry = Program->Entry;
    LdrpMarkInitializationScheduled(Program->Entry);
    return Program;
}
/* As if its process attach had run */
static void SetReady(PFAKE_MODULE Module)
{
    LdrpMarkInitializationScheduled(Module->Entry);
    Module->Entry->Flags |= LDRP_PROCESS_ATTACH_CALLED;
    Module->Entry->DdagNode->State = LdrModulesReadyToRun;
}
static void FreeModules(void)
{
    PLDR_DATA_TABLE_ENTRY Entry;
    ULONG i;

    for (i = 0; i < ModuleCount; i++)
    {
        Entry = Modules[i].Entry;
        munmap(Modules[i].Image, IMAGE_SIZE);
        RtlFreeHeap(LdrpHeap, 0, Entry->FullDllName.Buffer);
        RtlFreeHeap(LdrpHeap, 0, Entry->DdagNode);
        RtlFreeHeap(LdrpHeap, 0, Entry);
    }
    ModuleCount = 0;
}

static void ResetStart(void)
{
    Reset();
    memset(&System, 0, sizeof(System));
    CurrentTeb = NULL;
    ModuleCount = 0;
    World.Teb.ClientId.UniqueProcess = (HANDLE)0x40;
    World.Teb.RealClientId = World.Teb.ClientId;
    LdrpImageEntry = NULL;
    System.Counter.QuadPart = 0x123456789ABCDEF;
}
