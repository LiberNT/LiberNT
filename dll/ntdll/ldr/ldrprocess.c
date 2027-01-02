/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Everything the first thread sets up before the image runs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <ldrname.h>
#include <ldrstart.h>

#define NDEBUG
#include <debug.h>

/* Heap flags an image must not choose for the process heap */
#define LDRP_PRIVATE_HEAP_FLAGS 0x0000F000
#define LDRP_PEB_LOCK_TLS_INDEX 16
/* A longer wait for a critical section, here one hour, is taken as endless */
#define LDRP_LONGEST_TIMEOUT Int32x32To64(3600, -10000000)

#define LDRP_CONFIG_HAS(Config, Field) \
    ((Config) != NULL && (Config)->Size >= RTL_SIZEOF_THROUGH_FIELD(IMAGE_LOAD_CONFIG_DIRECTORY, Field))

typedef struct _LDRP_PROCESS_START
{
    PPEB Peb;
    PIMAGE_NT_HEADERS NtHeaders;
    PIMAGE_LOAD_CONFIG_DIRECTORY LoadConfig;
    PRTL_USER_PROCESS_PARAMETERS Parameters;
    PVOID ShimData;
    HANDLE OptionsKey;
    BOOLEAN IsWow64;
    BOOLEAN IsCorImage;
    BOOLEAN IsILOnly;
} LDRP_PROCESS_START, *PLDRP_PROCESS_START;

/* The parts of the run-time library that start with the process */
VOID NTAPI RtlInitializeHeapManager(VOID);
VOID NTAPI RtlpSetNlsTables(_In_ PUSHORT AnsiTableBase, _In_ PUSHORT OemTableBase, _In_ PUSHORT CaseTableBase);
NTSTATUS NTAPI RtlpInitializeActCtx(_Out_ PVOID *ShimData);

extern LARGE_INTEGER RtlpTimeout;
extern BOOLEAN RtlpTimeoutDisable;

PVOID NtDllBase;
PVOID LdrpHeap;
BOOLEAN ShowSnaps;
BOOLEAN LdrpLdrDatabaseIsSetup;
ULONG LdrpNumberOfProcessors;
ULONG LdrpActiveUnloadCount;
LIST_ENTRY LdrpHashTable[LDR_HASH_TABLE_ENTRIES];
PLDR_DATA_TABLE_ENTRY LdrpImageEntry;
PLDR_DATA_TABLE_ENTRY LdrpNtDllDataTableEntry;
PUNICODE_STRING LdrpTopLevelDllBeingLoaded;
HANDLE LdrpKnownDllObjectDirectory;
UNICODE_STRING LdrpKnownDllPath;
RTL_CRITICAL_SECTION FastPebLock;

static PEB_LDR_DATA LdrpModuleLists;
static RTL_BITMAP LdrpTlsBitmap, LdrpTlsExpansionBitmap;

VOID
NTAPI
LdrpValidateImageForMp(
    IN PLDR_DATA_TABLE_ENTRY LdrDataTableEntry)
{
    /* TODO: the lock prefix table of images for one processor */
    UNREFERENCED_PARAMETER(LdrDataTableEntry);
}

static
VOID
LdrpInitializeModuleLists(
    _Inout_ PPEB Peb)
{
    ULONG i;

    for (i = 0; i < LDR_HASH_TABLE_ENTRIES; i++)
        InitializeListHead(&LdrpHashTable[i]);
    InitializeListHead(&LdrpModuleLists.InLoadOrderModuleList);
    InitializeListHead(&LdrpModuleLists.InMemoryOrderModuleList);
    InitializeListHead(&LdrpModuleLists.InInitializationOrderModuleList);
    LdrpModuleLists.Length = sizeof(LdrpModuleLists);
    LdrpModuleLists.Initialized = TRUE;
    Peb->Ldr = &LdrpModuleLists;
}

/* The load configuration, unless a part of it lies outside the image */
static
PIMAGE_LOAD_CONFIG_DIRECTORY
LdrpFindImageLoadConfig(
    _In_ PVOID ImageBase,
    _In_ PIMAGE_NT_HEADERS NtHeaders)
{
    PIMAGE_LOAD_CONFIG_DIRECTORY Config;
    ULONG_PTR Offset;
    ULONG Size;

    Config = RtlImageDirectoryEntryToData(ImageBase, TRUE, IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG, &Size);
    if (Config == NULL)
        return NULL;
    Offset = (ULONG_PTR)Config - (ULONG_PTR)ImageBase;
    if (Offset > NtHeaders->OptionalHeader.SizeOfImage ||
        NtHeaders->OptionalHeader.SizeOfImage - Offset < sizeof(Config->Size) ||
        NtHeaders->OptionalHeader.SizeOfImage - Offset < Config->Size)
    {
        return NULL;
    }
    return Config;
}

/* The headers decide what kind of process this is, and a managed image gets the ones this code can read */
static
NTSTATUS
LdrpExamineImage(
    _Inout_ PLDRP_PROCESS_START Start)
{
    PVOID ImageBase = Start->Peb->ImageBaseAddress;
    PIMAGE_NT_HEADERS NtHeaders = RtlImageNtHeader(ImageBase);
    BOOLEAN Converted = FALSE;
    NTSTATUS Status;

    if (NtHeaders == NULL)
        return STATUS_INVALID_IMAGE_FORMAT;
#ifdef _WIN64
    if (NtHeaders->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC)
    {
#ifdef _M_ALPHA64
        if (NtHeaders->FileHeader.Machine == IMAGE_FILE_MACHINE_ALPHA)
        {
            Start->IsWow64 = TRUE;
        }
        else
#endif
        if (NtCurrentTeb()->WowTebOffset != 0)
        {
            Start->IsWow64 = NtHeaders->FileHeader.Machine == IMAGE_FILE_MACHINE_I386;
        }
        else
        {
            Status = LdrpConvertCorImageHeader(ImageBase);
            if (!NT_SUCCESS(Status))
                return Status;
            Converted = TRUE;
        }
    }
#endif
    Start->NtHeaders = NtHeaders;
    Start->IsCorImage = LdrpIsCorImage(ImageBase, &Start->IsILOnly);
    if (!Start->IsWow64 && !Converted)
        Start->LoadConfig = LdrpFindImageLoadConfig(ImageBase, NtHeaders);
    /* The block of a 32-bit process is still to be filled */
    Status = Start->IsWow64 ? STATUS_SUCCESS : LdrpProtectSystemDllInitBlock();
    return Status;
}

static
NTSTATUS
LdrpReadImageOptions(
    _Inout_ PLDRP_PROCESS_START Start)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters = Start->Peb->ProcessParameters;
    UNICODE_STRING ImagePathName = Parameters->ImagePathName;
    PIMAGE_LOAD_CONFIG_DIRECTORY Config = Start->LoadConfig;
    PPEB Peb = Start->Peb;
    NTSTATUS Status;

    if (!(Parameters->Flags & RTL_USER_PROCESS_PARAMETERS_NORMALIZED))
        ImagePathName.Buffer = (PWSTR)((PUCHAR)Parameters + (ULONG_PTR)ImagePathName.Buffer);
    Status = LdrpInitializeExecutionOptions(&ImagePathName, Peb, &Start->OptionsKey);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlpTimeout = Peb->CriticalSectionTimeout;
    if (LDRP_CONFIG_HAS(Config, GlobalFlagsClear))
        Peb->NtGlobalFlag &= ~Config->GlobalFlagsClear;
    if (LDRP_CONFIG_HAS(Config, GlobalFlagsSet))
        Peb->NtGlobalFlag |= Config->GlobalFlagsSet;
    if (LDRP_CONFIG_HAS(Config, CriticalSectionDefaultTimeout) && Config->CriticalSectionDefaultTimeout != 0)
        RtlpTimeout.QuadPart = Config->CriticalSectionDefaultTimeout * -10000LL;
    if (RtlpTimeout.QuadPart < LDRP_LONGEST_TIMEOUT)
        RtlpTimeoutDisable = TRUE;
    ShowSnaps = (Peb->NtGlobalFlag & FLG_SHOW_LDR_SNAPS) != 0;
    return STATUS_SUCCESS;
}

static
NTSTATUS
LdrpInitializeLocksAndSlots(
    _In_ const LDRP_PROCESS_START *Start)
{
    PPEB Peb = Start->Peb;
    NTSTATUS Status;

    /* Setting an event does not wait for a thread that takes it: a waiting thread can be terminated */
    RtlInitializeCriticalSection(&LdrpLoaderLock);
    Status = NtCreateEvent(&LdrpLoaderLock.LockSemaphore, EVENT_ALL_ACCESS, NULL, SynchronizationEvent, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlInitializeCriticalSection(&FastPebLock);
    Peb->FastPebLock = &FastPebLock;
    /* TODO: the stack trace database of FLG_USER_STACK_TRACE_DB */

    /* Slot 0 is nobody's, and the 64-bit side of a 32-bit process has fixed uses for the first ones */
    RtlInitializeBitMap(&LdrpTlsBitmap, Peb->TlsBitmapBits, TLS_MINIMUM_AVAILABLE);
    RtlSetBits(&LdrpTlsBitmap, 0, Start->IsWow64 ? WOW64_TLS_MAX_NUMBER : 1);
    RtlSetBit(&LdrpTlsBitmap, LDRP_PEB_LOCK_TLS_INDEX);
    RtlInitializeBitMap(&LdrpTlsExpansionBitmap, Peb->TlsExpansionBitmapBits, TLS_EXPANSION_SLOTS);
    Peb->TlsBitmap = &LdrpTlsBitmap;
    Peb->TlsExpansionBitmap = &LdrpTlsExpansionBitmap;
    return STATUS_SUCCESS;
}

static
PVOID
LdrpCreateProcessHeap(
    _In_ const LDRP_PROCESS_START *Start)
{
    const IMAGE_OPTIONAL_HEADER *Header = &Start->NtHeaders->OptionalHeader;
    PIMAGE_LOAD_CONFIG_DIRECTORY Config = Start->LoadConfig;
    SIZE_T Reserve = 0, Commit = 0;
    RTL_HEAP_PARAMETERS Limits;
    ULONG Flags = HEAP_GROWABLE;

    RtlZeroMemory(&Limits, sizeof(Limits));
    Limits.Length = sizeof(Limits);
    if (LDRP_CONFIG_HAS(Config, DeCommitFreeBlockThreshold))
        Limits.DeCommitFreeBlockThreshold = Config->DeCommitFreeBlockThreshold;
    if (LDRP_CONFIG_HAS(Config, DeCommitTotalFreeThreshold))
        Limits.DeCommitTotalFreeThreshold = Config->DeCommitTotalFreeThreshold;
    if (LDRP_CONFIG_HAS(Config, MaximumAllocationSize))
        Limits.MaximumAllocationSize = Config->MaximumAllocationSize;
    if (LDRP_CONFIG_HAS(Config, VirtualMemoryThreshold))
        Limits.VirtualMemoryThreshold = Config->VirtualMemoryThreshold;
    if (LDRP_CONFIG_HAS(Config, ProcessHeapFlags) && (Config->ProcessHeapFlags & ~LDRP_PRIVATE_HEAP_FLAGS))
        Flags = Config->ProcessHeapFlags & ~LDRP_PRIVATE_HEAP_FLAGS;

    /* The sizes in the headers of a 32-bit image are for its own heap */
    if (!Start->IsWow64)
    {
        Reserve = Header->SizeOfHeapReserve;
        Commit = Header->SizeOfHeapCommit;
        if (Header->MajorSubsystemVersion <= 3 && Header->MinorSubsystemVersion < 51)
            Flags |= HEAP_CREATE_ALIGN_16;
    }
    return RtlCreateHeap(Flags, NULL, Reserve, Commit, NULL, &Limits);
}

static
NTSTATUS
LdrpInitializeProcessHeap(
    _In_ const LDRP_PROCESS_START *Start)
{
    ULONG ProcessHeapOnly = 0;

    RtlInitializeHeapManager();
    Start->Peb->ProcessHeap = LdrpCreateProcessHeap(Start);
    if (Start->Peb->ProcessHeap == NULL)
        return STATUS_NO_MEMORY;

    LdrpHeap = Start->Peb->ProcessHeap;

    if (Start->OptionsKey != NULL && RtlpPageHeapEnabled &&
        NT_SUCCESS(LdrQueryImageFileKeyOption(Start->OptionsKey, L"DebugProcessHeapOnly", REG_DWORD, &ProcessHeapOnly,
                                              sizeof(ProcessHeapOnly), NULL)) && ProcessHeapOnly != 0)
    {
        RtlpDphGlobalFlags &= ~DPH_FLAG_DLL_NOTIFY;
        RtlpPageHeapEnabled = FALSE;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
LdrpInitializeParameters(
    _Inout_ PLDRP_PROCESS_START Start)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters = RtlNormalizeProcessParams(Start->Peb->ProcessParameters);
    PTEB Teb = NtCurrentTeb();

    if (Parameters->ProcessGroupId == 0)
        Parameters->ProcessGroupId = HandleToUlong(Teb->ClientId.UniqueProcess);
    Start->Parameters = LdrpCopyProcessParameters(Start->Peb, Parameters);
    if (Start->Parameters == NULL)
        return STATUS_NO_MEMORY;
    if (ShowSnaps)
        DPRINT1("LDR: Process %p starts: %wZ\n", Teb->ClientId.UniqueProcess, &Start->Parameters->CommandLine);

    return RtlAllocateActivationContextStack(&Teb->ActivationContextStackPointer);
}

/* The string has a buffer of its own on the loader heap */
static
NTSTATUS
LdrpCreateSystemPath(
    _In_z_ PCWSTR Name,
    _Out_ PUNICODE_STRING Path)
{
    PCWSTR Root = SharedUserData->NtSystemRoot;
    SIZE_T RootLength = wcslen(Root) * sizeof(WCHAR), NameLength = wcslen(Name) * sizeof(WCHAR);

    Path->Length = (USHORT)(RootLength + NameLength);
    Path->MaximumLength = Path->Length + sizeof(UNICODE_NULL);
    Path->Buffer = RtlAllocateHeap(LdrpHeap, HEAP_ZERO_MEMORY, Path->MaximumLength);
    if (Path->Buffer == NULL)
        return STATUS_NO_MEMORY;
    RtlCopyMemory(Path->Buffer, Root, RootLength);
    RtlCopyMemory((PUCHAR)Path->Buffer + RootLength, Name, NameLength);
    return STATUS_SUCCESS;
}

static
NTSTATUS
LdrpReadLinkTarget(
    _In_ HANDLE Link,
    _Out_ PUNICODE_STRING Target)
{
    ULONG Length = 128 * sizeof(WCHAR);
    NTSTATUS Status;

    do
    {
        Length = min(Length, UNICODE_STRING_MAX_BYTES);
        Target->Length = 0;
        Target->MaximumLength = (USHORT)Length;
        Target->Buffer = RtlAllocateHeap(LdrpHeap, 0, Length);
        if (Target->Buffer == NULL)
            return STATUS_NO_MEMORY;
        Status = NtQuerySymbolicLinkObject(Link, Target, &Length);
        if (!NT_SUCCESS(Status))
            RtlFreeHeap(LdrpHeap, 0, Target->Buffer);
    } while (Status == STATUS_BUFFER_TOO_SMALL && Length > Target->MaximumLength && Length <= UNICODE_STRING_MAX_BYTES);
    return Status;
}

/* The first processes run before the session manager has made the directory, and take the DLLs from the files */
static
NTSTATUS
LdrpOpenKnownDlls(VOID)
{
    UNICODE_STRING DirectoryName = RTL_CONSTANT_STRING(L"\\KnownDlls"), LinkName = RTL_CONSTANT_STRING(L"KnownDllPath");
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Directory, Link;
    NTSTATUS Status;

#if defined(_M_IX86)
    if (NtCurrentTeb()->WowTebOffset != 0)
        RtlInitUnicodeString(&DirectoryName, L"\\KnownDlls32");
#endif
    InitializeObjectAttributes(&ObjectAttributes, &DirectoryName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(NtOpenDirectoryObject(&Directory, DIRECTORY_QUERY | DIRECTORY_TRAVERSE, &ObjectAttributes)))
        return LdrpCreateSystemPath(L"\\System32", &LdrpKnownDllPath);

    InitializeObjectAttributes(&ObjectAttributes, &LinkName, OBJ_CASE_INSENSITIVE, Directory, NULL);
    if (!NT_SUCCESS(NtOpenSymbolicLinkObject(&Link, SYMBOLIC_LINK_QUERY, &ObjectAttributes)))
    {
        NtClose(Directory);
        return LdrpCreateSystemPath(L"\\System32", &LdrpKnownDllPath);
    }
    Status = LdrpReadLinkTarget(Link, &LdrpKnownDllPath);
    NtClose(Link);
    if (NT_SUCCESS(Status))
        LdrpKnownDllObjectDirectory = Directory;
    else
        NtClose(Directory);
    return Status;
}

static
UNICODE_STRING
LdrpFileNameOfPath(
    _In_ PCUNICODE_STRING Path)
{
    USHORT Start = Path->Length / sizeof(WCHAR);
    UNICODE_STRING Name = *Path;

    while (Start > 0 && Path->Buffer[Start - 1] != L'\\')
        Start--;
    Name.Buffer += Start;
    Name.Length -= Start * sizeof(WCHAR);
    Name.MaximumLength -= Start * sizeof(WCHAR);
    return Name;
}

/* The image and ntdll are never unloaded */
static
PLDR_DATA_TABLE_ENTRY
LdrpAddFirstModule(
    _In_ PVOID DllBase,
    _In_ PCUNICODE_STRING FullName)
{
    PLDR_DATA_TABLE_ENTRY LdrEntry = LdrpAllocateDataTableEntry(DllBase);

    if (LdrEntry == NULL)
        return NULL;
    LdrEntry->Flags = LDRP_IMAGE_DLL;
    LdrEntry->EntryPoint = LdrpFetchAddressOfEntryPoint(DllBase);
    LdrEntry->FullDllName = *FullName;
    LdrEntry->BaseDllName = LdrpFileNameOfPath(FullName);
    LdrpReferenceModule(LdrEntry, TRUE);
    return LdrEntry;
}

/* An image that is not at the address in its headers has to be moved before anything reads a pointer in it */
static
NTSTATUS
LdrpRelocateProgram(
    _In_ const LDRP_PROCESS_START *Start)
{
    PVOID ImageBase = Start->Peb->ImageBaseAddress;
    NTSTATUS Status;

    if (Start->IsWow64 || Start->IsILOnly || (ULONG_PTR)ImageBase == Start->NtHeaders->OptionalHeader.ImageBase)
        return STATUS_SUCCESS;
    Status = LdrpSetProtection(ImageBase, FALSE);
    if (NT_SUCCESS(Status))
    {
        Status = LdrRelocateImageWithBias(ImageBase, 0, NULL, STATUS_SUCCESS, STATUS_CONFLICTING_ADDRESSES,
                                          STATUS_INVALID_IMAGE_FORMAT);
    }
    if (NT_SUCCESS(Status))
        Status = LdrpSetProtection(ImageBase, TRUE);
    if (!NT_SUCCESS(Status))
        DPRINT1("LDR: The image cannot be moved to %p, status 0x%08lx\n", ImageBase, Status);
    return Status;
}

static
NTSTATUS
LdrpAddFirstModules(
    _In_ const LDRP_PROCESS_START *Start,
    _In_ PVOID NtdllBase)
{
    UNICODE_STRING NtdllPath;
    NTSTATUS Status;

    LdrpImageEntry = LdrpAddFirstModule(Start->Peb->ImageBaseAddress, &Start->Parameters->ImagePathName);
    if (LdrpImageEntry == NULL)
        return STATUS_NO_MEMORY;
    LdrpImageEntry->LoadReason = LoadReasonDynamicLoad;
    LdrpImageEntry->CorImage = Start->IsCorImage;
    LdrpImageEntry->CorILOnly = Start->IsILOnly;
    LdrpInsertMemoryTableEntry(LdrpImageEntry);
    Status = LdrpRelocateProgram(Start);
    if (!NT_SUCCESS(Status))
        return Status;
    LdrpInitSecurityCookie(LdrpImageEntry);
    LdrpMarkInitializationScheduled(LdrpImageEntry);

    Status = LdrpCreateSystemPath(L"\\System32\\ntdll.dll", &NtdllPath);
    if (!NT_SUCCESS(Status))
        return Status;
    LdrpNtDllDataTableEntry = LdrpAddFirstModule(NtdllBase, &NtdllPath);
    if (LdrpNtDllDataTableEntry == NULL)
    {
        RtlFreeHeap(LdrpHeap, 0, NtdllPath.Buffer);
        return STATUS_NO_MEMORY;
    }
    LdrpInsertMemoryTableEntry(LdrpNtDllDataTableEntry);
    LdrpMarkInitializationScheduled(LdrpNtDllDataTableEntry);
    LdrpNtDllDataTableEntry->DdagNode->State = LdrModulesReadyToRun;

    Status = LdrpProcessLoadConfig(LdrpImageEntry);
    if (NT_SUCCESS(Status))
        Status = LdrpProcessLoadConfig(LdrpNtDllDataTableEntry);
    if (NT_SUCCESS(Status))
        InsertHeadList(&LdrpModuleLists.InInitializationOrderModuleList, &LdrpNtDllDataTableEntry->InInitializationOrderLinks);
    return Status;
}

static
NTSTATUS
LdrpInitializePaths(
    _In_ const LDRP_PROCESS_START *Start)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters = Start->Parameters;
    PWSTR DefaultPath, ReservedPath;
    UNICODE_STRING SystemRoot;
    NTSTATUS Status;

    if (Parameters->DllPath.Length == 0)
    {
        Status = LdrGetDllPath(NULL, 0, &DefaultPath, &ReservedPath);
        if (!NT_SUCCESS(Status))
            return Status;
        RtlInitUnicodeString(&LdrpDefaultPath, DefaultPath);
    }
    else
    {
        LdrpInitializeDefaultPath(&Parameters->DllPath);
    }

    RtlInitUnicodeString(&SystemRoot, SharedUserData->NtSystemRoot);
    LdrpInitializeCurrentDirectory(Start->IsWow64 ? &SystemRoot : &Parameters->CurrentDirectory.DosPath);
    if (ShowSnaps)
        DPRINT1("LDR: Image %wZ, search path %wZ\n", &Parameters->ImagePathName, &LdrpDefaultPath);
    return STATUS_SUCCESS;
}

/* A debugger gets control when the modules are there and none of them has run */
static
VOID
LdrpBreakIntoDebugger(
    _In_ PPEB Peb)
{
    BOOLEAN Hidden = FALSE;

    if (!Peb->BeingDebugged ||
        (NT_SUCCESS(NtQueryInformationThread(NtCurrentThread(), ThreadHideFromDebugger, &Hidden, sizeof(Hidden), NULL)) &&
         Hidden))
    {
        return;
    }
    _SEH2_TRY
    {
        __debugbreak();
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        DPRINT("LDR: Nobody handled the breakpoint\n");
    }
    _SEH2_END;
    ShowSnaps = (Peb->NtGlobalFlag & FLG_SHOW_LDR_SNAPS) != 0;
}

#ifdef _WIN64
static
NTSTATUS
LdrpInitializeWow64Process(
    _Inout_ PLDRP_PROCESS_START Start)
{
    NTSTATUS Status;

    RtlpInitializeThreadPooling();
    Status = LdrpInitializeTls();
    if (!NT_SUCCESS(Status))
        return Status;
    LdrpLdrDatabaseIsSetup = TRUE;
    Status = LdrpInitializeWow64();
    if (Start->OptionsKey != NULL)
        NtClose(Start->OptionsKey);
    if (NT_SUCCESS(Status))
        LdrpBreakIntoDebugger(Start->Peb);
    return Status;
}
#endif

static
NTSTATUS
LdrpLoadKernel32(VOID)
{
    UNICODE_STRING Kernel32 = RTL_CONSTANT_STRING(L"kernel32.dll");
    ANSI_STRING PostImport = RTL_CONSTANT_STRING("BaseProcessInitPostImport");
    ANSI_STRING ThreadThunk = RTL_CONSTANT_STRING("BaseThreadInitThunk");
    PVOID Module, Routine;
#if defined(_M_ARM64)
    ULONG_PTR NativeRoutine;
#endif
    NTSTATUS Status;

    Status = LdrLoadDll(NULL, NULL, &Kernel32, &Module);
    if (NT_SUCCESS(Status))
        Status = LdrAddRefDll(LDR_ADDREF_DLL_PIN, Module);
    if (NT_SUCCESS(Status))
        Status = LdrGetProcedureAddress(Module, &PostImport, 0, &Routine);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("LDR: kernel32.dll is not usable, status 0x%08lx\n", Status);
        return Status;
    }
#if defined(_M_ARM64)
    if (ChpeGetImageMachine(Module) == IMAGE_FILE_MACHINE_ARM64EC)
    {
        if (!ChpeGetArm64EcNativeFunction(Module, (ULONG_PTR)Routine, &NativeRoutine))
            return STATUS_INVALID_IMAGE_FORMAT;
        Routine = (PVOID)NativeRoutine;
    }
#endif
    Kernel32ProcessInitPostImportFunction = Routine;
    if (NT_SUCCESS(LdrGetProcedureAddress(Module, &ThreadThunk, 0, &Routine)))
        Kernel32ThreadInitThunkFunction = Routine;
    return STATUS_SUCCESS;
}

static
NTSTATUS
LdrpLoadImports(
    _In_ const LDRP_PROCESS_START *Start)
{
    PLIST_ENTRY Head = &LdrpModuleLists.InLoadOrderModuleList, Link;
    USHORT Subsystem = Start->NtHeaders->OptionalHeader.Subsystem;
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Subsystem == IMAGE_SUBSYSTEM_WINDOWS_GUI || Subsystem == IMAGE_SUBSYSTEM_WINDOWS_CUI)
        Status = LdrpLoadKernel32();
    if (NT_SUCCESS(Status))
        Status = LdrpArchLoadEmulation();
    if (NT_SUCCESS(Status))
    {
        Status = Start->IsILOnly ? LdrpLoadCorRuntime(Start->NtHeaders) :
                                   LdrpWalkImportDescriptor(LdrpDefaultPath.Buffer, LdrpImageEntry);
    }
    if (!NT_SUCCESS(Status))
        return Status;

    /* What the image needs stays loaded as long as the process runs */
    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        LdrEntry = CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
        if (LdrEntry->DdagNode->LoadCount != MAXULONG)
            InterlockedIncrement((PLONG)&LdrEntry->ReferenceCount);
    }
    LdrpLdrDatabaseIsSetup = TRUE;
    return STATUS_SUCCESS;
}

static
VOID
LdrpSetExecuteOptions(VOID)
{
    ULONG Current = 0, Options = 0;
    NTSTATUS Status;

    if (SharedUserData->NXSupportPolicy == NX_SUPPORT_POLICY_ALWAYSON)
        Options = MEM_EXECUTE_OPTION_DISABLE | MEM_EXECUTE_OPTION_DISABLE_THUNK_EMULATION | MEM_EXECUTE_OPTION_PERMANENT;
    else if (SharedUserData->NXSupportPolicy == NX_SUPPORT_POLICY_ALWAYSOFF)
        Options = MEM_EXECUTE_OPTION_ENABLE | MEM_EXECUTE_OPTION_PERMANENT;

    if (NT_SUCCESS(NtQueryInformationProcess(NtCurrentProcess(), ProcessExecuteFlags, &Current, sizeof(Current), NULL)) &&
        (Current & MEM_EXECUTE_OPTION_PERMANENT))
    {
        return;
    }
    Status = NtSetInformationProcess(NtCurrentProcess(), ProcessExecuteFlags, &Options, sizeof(Options));
    if (!NT_SUCCESS(Status))
        DPRINT1("LDR: The execute options 0x%lx are not set, status 0x%08lx\n", Options, Status);
}

/* RtlGetVersion returns this name of the service pack */
static
VOID
LdrpSetServicePackName(
    _Inout_ PPEB Peb)
{
    ULONG ServicePack = Peb->OSCSDVersion >> 8;
    WCHAR Text[32];

    RtlInitEmptyUnicodeString(&Peb->CSDVersion, NULL, 0);
    if (ServicePack == 0 || _snwprintf(Text, RTL_NUMBER_OF(Text), L"Service Pack %lu", ServicePack) < 0)
        return;
    if (!RtlCreateUnicodeString(&Peb->CSDVersion, Text))
        RtlInitEmptyUnicodeString(&Peb->CSDVersion, NULL, 0);
}

static
VOID
LdrpStartShimEngine(
    _In_ const LDRP_PROCESS_START *Start)
{
    UNICODE_STRING Engine;

    if (Start->ShimData == NULL || !LdrpShimDataNeedsEngine(Start->ShimData) ||
        !NT_SUCCESS(LdrpCreateSystemPath(L"\\System32\\apphelp.dll", &Engine)))
    {
        return;
    }
    Start->Peb->AppCompatInfo = NULL;
    LdrpLoadShimEngine(Engine.Buffer, &Start->Parameters->ImagePathName, Start->ShimData);
    RtlFreeHeap(LdrpHeap, 0, Engine.Buffer);
}

static
NTSTATUS
LdrpPrepareModules(
    _Inout_ PLDRP_PROCESS_START Start)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (Start->Peb->NtGlobalFlag & FLG_APPLICATION_VERIFIER)
        Status = AVrfInitializeVerifier();
    if (NT_SUCCESS(Status))
        Status = LdrpLoadImports(Start);
    if (!NT_SUCCESS(Status))
        return Status;

#if defined(_M_ARM64)
    if (!ChpeIsChpeProcess())
#endif
        RtlpInitializeThreadPooling();
    Status = LdrpInitializeTls();
    if (!NT_SUCCESS(Status))
        return Status;
    NtCurrentTeb()->FlsData = RtlpAllocateFlsData();
    return LdrpArchStartEmulation();
}

static
NTSTATUS
LdrpRunModules(
    _In_ const LDRP_PROCESS_START *Start,
    _In_ PCONTEXT Context)
{
    VOID (NTAPI *InstallAfterInit)(PUNICODE_STRING, PVOID);
    NTSTATUS Status;

    LdrpBreakIntoDebugger(Start->Peb);
    if (LdrpNumberOfProcessors > 1)
        LdrpValidateImageForMp(LdrpImageEntry);
    LdrpSetExecuteOptions();
    LdrpSetServicePackName(Start->Peb);
    LdrpStartShimEngine(Start);

    Status = LdrpRunInitializeRoutines(Context);
    if (!NT_SUCCESS(Status))
        return Status;
    if (g_ShimsEnabled)
    {
        InstallAfterInit = RtlDecodeSystemPointer(g_pfnSE_InstallAfterInit);
        InstallAfterInit(&Start->Parameters->ImagePathName, Start->ShimData);
    }
    if (Start->Peb->PostProcessInitRoutine != NULL)
        Start->Peb->PostProcessInitRoutine();
    if (Start->OptionsKey != NULL)
        NtClose(Start->OptionsKey);
    return STATUS_SUCCESS;
}

/* A process whose start fails ends, so nothing is undone after a failure */
NTSTATUS
NTAPI
LdrpInitializeProcess(
    IN PCONTEXT Context,
    IN PVOID SystemArgument1)
{
    LDRP_PROCESS_START Start = { NtCurrentPeb() };
    NTSTATUS Status;

    if (Start.Peb->ProcessParameters == NULL)
        return STATUS_INVALID_PARAMETER;

    RtlSetUnhandledExceptionFilter(NULL);
    NtDllBase = SystemArgument1;
    LdrpNumberOfProcessors = Start.Peb->NumberOfProcessors;
    Start.ShimData = Start.Peb->pShimData;
    LdrpInitializeModuleLists(Start.Peb);
    RtlpSetNlsTables(Start.Peb->AnsiCodePageData, Start.Peb->OemCodePageData, Start.Peb->UnicodeCaseTableData);

    Status = LdrpExamineImage(&Start);
    if (NT_SUCCESS(Status))
        Status = LdrpReadImageOptions(&Start);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = LdrpInitializeLocksAndSlots(&Start);
    if (NT_SUCCESS(Status))
        Status = LdrpInitializeProcessHeap(&Start);
    if (NT_SUCCESS(Status))
        Status = LdrpInitializeParameters(&Start);
    if (NT_SUCCESS(Status))
        Status = LdrpOpenKnownDlls();
    if (NT_SUCCESS(Status))
        Status = LdrpAddFirstModules(&Start, SystemArgument1);
    if (NT_SUCCESS(Status))
        Status = LdrpInitializePaths(&Start);
#if defined(_M_ARM64)
    if (NT_SUCCESS(Status) && ChpeIsChpeProcess())
    {
        RtlpInitializeThreadPooling();
        Status = ChpeInitializeProcess();
    }
#endif
    if (!NT_SUCCESS(Status))
        return Status;

    RtlpInitializeActCtx(&Start.ShimData);
#ifdef _WIN64
    if (Start.IsWow64)
        return LdrpInitializeWow64Process(&Start);
#endif
    Status = LdrpPrepareModules(&Start);
    return NT_SUCCESS(Status) ? LdrpRunModules(&Start, Context) : Status;
}
