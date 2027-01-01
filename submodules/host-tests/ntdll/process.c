/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the start of a process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include "submodules/host-tests/ntdll/start.h"

/* Once more, now for the values */
#undef COMPATGUID_UNDOC_H
#include <initguid.h>
#include <libernt/compatguid_undoc.h>

#define PROGRAM_PATH L"C:\\App\\P.exe"
#define PROCESS_HEAP 0x4EA0
#define ENVIRONMENT L"A=1\0Path=C:\\Bin\0"
#define NTDLL_NAME_HASHED L"ntdll.dll"

static struct
{
    /* The block the creator of the process wrote: the structure and the strings behind it */
    struct
    {
        RTL_USER_PROCESS_PARAMETERS Header;
        WCHAR Strings[1024];
    } Parameters;
    ULONG StringsUsed;
    WCHAR Environment[32];
    PIMAGE Program, Ntdll;
    CONTEXT Context;
    USHORT Tables[3];
    PUSHORT NlsTables[3];
    ULONG HeapCount;
    BOOLEAN NoHeap;
    struct { ULONG Flags; SIZE_T Reserve, Commit; RTL_HEAP_PARAMETERS Limits; } Heap;
    NTSTATUS DirectoryStatus, LinkStatus, LinkQueryStatus, EventStatus;
    WCHAR Link[300];
    ULONG LinkQueries;
    ULONG LoadPolicy, ExecuteFlags, NewExecuteFlags, ExecuteFlagsSet, AffinitySet;
    WCHAR Directory[300];
    NTSTATUS DirectorySet, PathStatus, EmulationStatus, EmulationStart, VerifierPackage, VerifierStart, PrepareStatus;
    BOOLEAN Redirected, Hidden;
    PVOID Freed, StackAllocation;
    NTSTATUS StackStatus;
    PVOID ShimData;
    jmp_buf End;
    NTSTATUS EndStatus;
    PCSTR MissingExport;
    PVOID Wow64Ntdll;
} Process;

/* THE REST OF NTDLL *********************************************************/

LARGE_INTEGER RtlpTimeout;
BOOLEAN RtlpTimeoutDisable, RtlpUse16ByteSLists, RtlpPageHeapEnabled;
ULONG RtlpDisableHeapLookaside, RtlpDphGlobalFlags;
PRTLP_UNHANDLED_EXCEPTION_FILTER RtlpUnhandledExceptionFilter;
PVOID LdrpWow64PrepareForException;

VOID NTAPI RtlSetUnhandledExceptionFilter(PRTLP_UNHANDLED_EXCEPTION_FILTER Filter) { }
PVOID NTAPI RtlDecodePointer(PVOID Pointer) { return Pointer; }
VOID NTAPI RtlpSetNlsTables(PUSHORT Ansi, PUSHORT Oem, PUSHORT Case)
{
    Process.NlsTables[0] = Ansi;
    Process.NlsTables[1] = Oem;
    Process.NlsTables[2] = Case;
}
VOID NTAPI RtlInitializeHeapManager(VOID) { }
NTSTATUS NTAPI LdrGetDllPath(PCWSTR Module, ULONG Flags, PWSTR *Path, PWSTR *Reserved)
{
    HOST_CHECK(!Module && !Flags && World.Peb.ProcessParameters != &Process.Parameters.Header);
    *Path = L"C:\\App;C:\\Computed";
    *Reserved = NULL;
    return Process.PathStatus;
}
VOID NTAPI RtlpInitializeThreadPooling(VOID) { Note("pool "); }
ULONG NTAPI RtlGetCurrentDirectory_U_RtlpMsysDecoy(ULONG Size, PWSTR Buffer) { return 0; }
NTSTATUS NTAPI NtTestAlert(VOID)
{
    Note("alert ");
    return STATUS_SUCCESS;
}
PVOID NTAPI RtlCreateHeap(ULONG Flags, PVOID Base, SIZE_T Reserve, SIZE_T Commit, PVOID Lock, PRTL_HEAP_PARAMETERS Limits)
{
    HOST_CHECK(!Process.HeapCount++ && !Base && !Lock && Limits->Length == sizeof(*Limits));
    if (Process.NoHeap)
        return NULL;
    Process.Heap.Flags = Flags;
    Process.Heap.Reserve = Reserve;
    Process.Heap.Commit = Commit;
    Process.Heap.Limits = *Limits;
    return (PVOID)PROCESS_HEAP;
}
PRTL_USER_PROCESS_PARAMETERS NTAPI RtlNormalizeProcessParams(PRTL_USER_PROCESS_PARAMETERS Parameters)
{
    PUNICODE_STRING Strings[] = { &Parameters->CurrentDirectory.DosPath, &Parameters->DllPath, &Parameters->ImagePathName,
                                  &Parameters->CommandLine };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Strings) && !(Parameters->Flags & RTL_USER_PROCESS_PARAMETERS_NORMALIZED); i++)
    {
        if (Strings[i]->Buffer)
            Strings[i]->Buffer = (PWSTR)((PUCHAR)Parameters + (ULONG_PTR)Strings[i]->Buffer);
    }
    Parameters->Flags |= RTL_USER_PROCESS_PARAMETERS_NORMALIZED;
    return Parameters;
}
NTSTATUS NTAPI RtlSetCurrentDirectory_U(PUNICODE_STRING Path)
{
    HOST_CHECK(Path->Length < sizeof(Process.Directory) && Path->Buffer[Path->Length / sizeof(WCHAR)] == 0);
    memset(Process.Directory, 0, sizeof(Process.Directory));
    memcpy(Process.Directory, Path->Buffer, Path->Length);
    return Process.DirectorySet;
}
#define LOCK_EVENT ((HANDLE)0x1E4)
NTSTATUS NTAPI NtCreateEvent(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, EVENT_TYPE Type, BOOLEAN State)
{
    HOST_CHECK(Handle == &LdrpLoaderLock.LockSemaphore && *Handle == NULL && Attributes == NULL);
    HOST_CHECK(Access == EVENT_ALL_ACCESS && Type == SynchronizationEvent && !State);
    if (NT_SUCCESS(Process.EventStatus))
        *Handle = LOCK_EVENT;
    return Process.EventStatus;
}
NTSTATUS NTAPI NtOpenDirectoryObject(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    HOST_CHECK(IsText(Attributes->ObjectName, L"\\KnownDlls") && Access == (DIRECTORY_QUERY | DIRECTORY_TRAVERSE));
    if (NT_SUCCESS(Process.DirectoryStatus))
    {
        *Handle = DIRECTORY_HANDLE;
        System.OpenObjects++;
    }
    return Process.DirectoryStatus;
}
NTSTATUS NTAPI NtOpenSymbolicLinkObject(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    HOST_CHECK(IsText(Attributes->ObjectName, L"KnownDllPath") && Attributes->RootDirectory == DIRECTORY_HANDLE);
    if (NT_SUCCESS(Process.LinkStatus))
    {
        *Handle = LINK_HANDLE;
        System.OpenObjects++;
    }
    return Process.LinkStatus;
}
NTSTATUS NTAPI NtQuerySymbolicLinkObject(HANDLE Handle, PUNICODE_STRING Target, PULONG Length)
{
    ULONG Size = Characters(Process.Link) * sizeof(WCHAR);

    HOST_CHECK(Handle == LINK_HANDLE);
    Process.LinkQueries++;
    if (!NT_SUCCESS(Process.LinkQueryStatus))
        return Process.LinkQueryStatus;
    if (Length)
        *Length = Size + sizeof(UNICODE_NULL);
    if (Size + (Length ? sizeof(UNICODE_NULL) : 0) > Target->MaximumLength)
        return STATUS_BUFFER_TOO_SMALL;
    memcpy(Target->Buffer, Process.Link, Size + (Length ? sizeof(UNICODE_NULL) : 0));
    Target->Length = Size;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtQueryInformationProcess(HANDLE Handle, PROCESSINFOCLASS Class, PVOID Buffer, ULONG Size, PULONG Length)
{
    if (Class == ProcessMitigationPolicy)
    {
        HOST_CHECK(Size == 8 && ((PULONG)Buffer)[0] == 10);
        ((PULONG)Buffer)[1] = Process.LoadPolicy;
    }
    else
    {
        HOST_CHECK(Class == ProcessExecuteFlags && Size == sizeof(ULONG));
        *(PULONG)Buffer = Process.ExecuteFlags;
    }
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtSetInformationProcess(HANDLE Handle, PROCESSINFOCLASS Class, PVOID Buffer, ULONG Size)
{
    if (Class == ProcessAffinityMask)
    {
        Process.AffinitySet++;
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Class == ProcessExecuteFlags && Size == sizeof(ULONG));
    Process.NewExecuteFlags = *(PULONG)Buffer;
    Process.ExecuteFlagsSet++;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtQueryVirtualMemory(HANDLE Handle, PVOID Address, MEMORY_INFORMATION_CLASS Class, PVOID Buffer, SIZE_T Size, PSIZE_T Length)
{
    PMEMORY_BASIC_INFORMATION Information = Buffer;

    HOST_CHECK(Class == MemoryBasicInformation && Size == sizeof(*Information));
    memset(Information, 0, sizeof(*Information));
    Information->Type = MEM_PRIVATE;
    if (Address == World.Teb.NtTib.StackLimit)
    {
        Information->AllocationBase = Process.StackAllocation;
        return Process.StackStatus;
    }
    Information->AllocationBase = Address == (PVOID)&Process.Parameters ? Address : (PVOID)Process.Environment;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtFreeVirtualMemory(HANDLE Handle, PVOID *Base, PSIZE_T Size, ULONG Type)
{
    HOST_CHECK(Type == MEM_RELEASE && *Size == 0);
    Process.Freed = *Base;
    memset(*Base, 0xDD, sizeof(Process.Environment));
    return STATUS_SUCCESS;
}
NTSTATUS LdrpPrepareEmulatedProcess(PCONTEXT Context, PVOID NtdllBase, PBOOLEAN Redirected)
{
    *Redirected = Process.Redirected;
    return Process.PrepareStatus;
}
NTSTATUS LdrpArchLoadEmulation(VOID)
{
    Note("emulation ");
    return Process.EmulationStatus;
}
NTSTATUS LdrpArchStartEmulation(VOID) { return Process.EmulationStart; }
NTSTATUS NTAPI LdrpInitializeApplicationVerifierPackage(HANDLE Key, PPEB Peb, BOOLEAN SystemWide, BOOLEAN Advanced)
{
    HOST_CHECK(SystemWide == (Key == NULL) && !Advanced);
    Note("package%u ", SystemWide);
    return Process.VerifierPackage;
}
NTSTATUS NTAPI AVrfInitializeVerifier(VOID)
{
    Note("verifier ");
    return Process.VerifierStart;
}
VOID __debugbreak(VOID) { Note("break "); }
VOID NTAPI RtlExitUserThread(NTSTATUS Status)
{
    Process.EndStatus = Status;
    longjmp(Process.End, 1);
}
/* The manifest is read when the lists of the modules are there and before anything is loaded */
NTSTATUS NTAPI RtlpInitializeActCtx(PVOID *ShimData)
{
    HOST_CHECK(!IsListEmpty(&World.Peb.Ldr->InLoadOrderModuleList) && World.FileCount && !World.Files[0].Opens && !World.Mapped);
    HOST_CHECK(*ShimData == Process.ShimData);
    Note("manifest ");
    return STATUS_SUCCESS;
}

/* THE PROCESS ***************************************************************/

static NTSTATUS PostImportStatus;
static NTSTATUS WINAPI PostImport(void)
{
    Note("post ");
    return PostImportStatus;
}
static VOID FASTCALL ThreadThunk(ULONG Zero, PVOID Start, PVOID Parameter)
{
    HOST_CHECK(Zero == 0);
    Note("thunk ");
    ((NTSTATUS (NTAPI *)(PVOID))Start)(Parameter);
    RtlExitUserThread(0x55);
}
static NTSTATUS NTAPI ProgramStart(PVOID Parameter)
{
    HOST_CHECK(Parameter == &World.Peb);
    Note("program ");
    return 0x66;
}
static NTSTATUS NTAPI ManagedStart(PVOID Parameter)
{
    Note("managed ");
    return 0x77;
}
static int PostProcess(void)
{
    Note("last ");
    return 0;
}
static VOID WINAPI EnterWow64(PCONTEXT Context) { Note("wow64%u ", LdrpInLdrInit); }

static PVOID FindExport(PVOID Base, PCSTR Name)
{
    if (Process.MissingExport && !strcmp(Name, Process.MissingExport))
        return NULL;
    if (!strcmp(Name, "BaseProcessInitPostImport"))
        return PostImport;
    if (!strcmp(Name, "BaseThreadInitThunk"))
        return ThreadThunk;
    if (!strcmp(Name, "_CorExeMain"))
        return ManagedStart;
    return NULL;
}
static void WalkImports(PLDR_DATA_TABLE_ENTRY Entry)
{
    PFAKE_MODULE Module;

    if (Entry != LdrpImageEntry)
        return;
    Module = AddModule('A');
    Module->Entry->ProcessStaticImport = 1;
    Note("imports ");
}

static void SetString(PUNICODE_STRING Target, PCWSTR Text)
{
    ULONG Length = Characters(Text);
    PWSTR Buffer = Process.Parameters.Strings + Process.StringsUsed;

    HOST_CHECK(Process.StringsUsed + Length < RTL_NUMBER_OF(Process.Parameters.Strings));
    memcpy(Buffer, Text, (Length + 1) * sizeof(WCHAR));
    Process.StringsUsed += Length + 1;
    Target->Buffer = Buffer;
    Target->Length = Length * sizeof(WCHAR);
    Target->MaximumLength = Target->Length + sizeof(WCHAR);
    if (!(Process.Parameters.Header.Flags & RTL_USER_PROCESS_PARAMETERS_NORMALIZED))
        Target->Buffer = (PWSTR)((PUCHAR)Buffer - (PUCHAR)&Process.Parameters);
}
static PIMAGE MapImage(ULONG Flags)
{
    PIMAGE Template = NewImage(1), Image = mmap(NULL, IMAGE_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | Flags, -1, 0);

    HOST_CHECK(Image != MAP_FAILED);
    memcpy(Image, Template, IMAGE_SIZE);
    free(Template);
    Image->Nt.OptionalHeader.ImageBase = (ULONG_PTR)Image;
    Image->Nt.OptionalHeader.AddressOfEntryPoint = 0;
    return Image;
}

/* As the kernel leaves it: the PEB, the images and the parameters are there, and nothing of ntdll has run */
static void Create(ULONG ParameterFlags)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters = &Process.Parameters.Header;
    PFAKE_FILE File;

    ResetStart();
    memset(&Process, 0, sizeof(Process));
    World.Peb.Ldr = NULL;
    World.Peb.ProcessHeap = LdrpHeap = NULL;
    World.Peb.FastPebLock = NULL;
    World.Peb.LoaderLock = NULL;
    memset(LdrpHashTable, 0, sizeof(LdrpHashTable));
    memset(&LdrpDefaultPath, 0, sizeof(LdrpDefaultPath));
    memset(&LdrpKnownDllPath, 0, sizeof(LdrpKnownDllPath));
    LdrpKnownDllObjectDirectory = NULL;
    LdrpLdrDatabaseIsSetup = FALSE;

    Process.Program = MapImage(0);
    Process.Program->Nt.OptionalHeader.AddressOfEntryPoint = ENTRY_RVA;
    Process.Program->Nt.OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_CUI;
    Process.Program->Nt.OptionalHeader.MajorSubsystemVersion = 10;
    Process.Program->Nt.OptionalHeader.SizeOfHeapReserve = 0x100000;
    Process.Program->Nt.OptionalHeader.SizeOfHeapCommit = 0x2000;
    Process.Ntdll = MapImage(0);
    World.Peb.ImageBaseAddress = Process.Program;
    World.Peb.NumberOfProcessors = 1;
    World.Peb.AnsiCodePageData = &Process.Tables[0];
    World.Peb.OemCodePageData = &Process.Tables[1];
    World.Peb.UnicodeCaseTableData = &Process.Tables[2];
    World.Peb.CriticalSectionTimeout.QuadPart = -100LL * 10000000;
    World.Peb.ActiveProcessAffinityMask = 3;
    World.Teb.NtTib.StackLimit = (PVOID)0x770000;
    Process.StackAllocation = (PVOID)0x700000;

    Parameters->Flags = ParameterFlags;
    Parameters->Length = Parameters->MaximumLength = sizeof(Process.Parameters);
    SetString(&Parameters->CurrentDirectory.DosPath, L"C:\\Work\\");
    SetString(&Parameters->DllPath, L"C:\\App;C:\\Windows\\System32");
    SetString(&Parameters->ImagePathName, PROGRAM_PATH);
    SetString(&Parameters->CommandLine, L"P.exe /a");
    memcpy(Process.Environment, ENVIRONMENT, sizeof(ENVIRONMENT));
    Parameters->Environment = Process.Environment;
    World.Peb.ProcessParameters = Parameters;
    memcpy(Process.Link, SYSTEM_DIRECTORY, sizeof(SYSTEM_DIRECTORY));

    File = AddFile(SYSTEM_DIRECTORY L"\\kernel32.dll");
    File->KnownDll = TRUE;
    File->Image->Nt.OptionalHeader.AddressOfEntryPoint = 0;
    World.FindExport = FindExport;
    World.WalkingImports = WalkImports;
    Process.Context.Rip = (ULONG_PTR)Process.Program + ENTRY_RVA;
}
/* The status it raises, or success */
static NTSTATUS StartThis(void)
{
    volatile NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        LdrpInit(&Process.Context, Process.Ntdll, NULL);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}
#define START_LOG "manifest emulation imports pool fls+ "
#define END_LOG "post A1* "

static void TestStart(void)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters;
    PLDR_DATA_TABLE_ENTRY Program, Ntdll;
    ULONG i;

    Create(0);
    World.Peb.PostProcessInitRoutine = PostProcess;
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    CHECK_LOG(START_LOG END_LOG "last alert ");
    HOST_CHECK(!LdrpInLdrInit && LdrpLdrDatabaseIsSetup && World.HardErrors == 0);
    HOST_CHECK(World.Teb.DeallocationStack == Process.StackAllocation && NtDllBase == Process.Ntdll);
    HOST_CHECK(World.Teb.ActivationContextStackPointer != NULL && World.Teb.FlsData != NULL);
    HOST_CHECK(World.Peb.LoaderLock == &LdrpLoaderLock && World.Peb.FastPebLock == &FastPebLock);
    HOST_CHECK(LdrpLoaderLock.LockSemaphore == LOCK_EVENT);
    HOST_CHECK(World.Peb.ProcessHeap == (PVOID)PROCESS_HEAP && LdrpHeap == World.Peb.ProcessHeap);
    HOST_CHECK(World.Teb.InitialThread && World.Teb.RanProcessInit);
    for (i = 0; i < RTL_NUMBER_OF(Process.Tables); i++)
        HOST_CHECK(Process.NlsTables[i] == &Process.Tables[i]);
    HOST_CHECK(World.Peb.Ldr->Length == sizeof(PEB_LDR_DATA) && World.Peb.Ldr->Initialized && !World.Peb.Ldr->ShutdownInProgress);
    HOST_CHECK(System.OpenKeys == 1 && System.OpenObjects == 1);

    Program = CONTAINING_RECORD(World.Peb.Ldr->InLoadOrderModuleList.Flink, LDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
    Ntdll = CONTAINING_RECORD(Program->InLoadOrderLinks.Flink, LDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
    HOST_CHECK(Program == LdrpImageEntry && Program->DllBase == Process.Program && Ntdll->DllBase == Process.Ntdll);
    HOST_CHECK(IsText(&Program->FullDllName, PROGRAM_PATH) && IsText(&Program->BaseDllName, L"P.exe"));
    HOST_CHECK(IsText(&Ntdll->FullDllName, SYSTEM_DIRECTORY L"\\ntdll.dll") && IsText(&Ntdll->BaseDllName, NTDLL_NAME_HASHED));
    HOST_CHECK(Program->DdagNode->LoadCount == MAXULONG && Ntdll->DdagNode->LoadCount == MAXULONG);
    HOST_CHECK(Program->DdagNode->State == LdrModulesReadyToRun && Ntdll->DdagNode->State == LdrModulesReadyToRun);
    HOST_CHECK(World.Peb.Ldr->InInitializationOrderModuleList.Flink == &Ntdll->InInitializationOrderLinks);
    HOST_CHECK(Program->EntryPoint == (PUCHAR)Process.Program + ENTRY_RVA && Ntdll == LdrpNtDllDataTableEntry);
    HOST_CHECK(!(Program->Flags & LDRP_COR_IMAGE) && (Program->Flags & LDRP_IMAGE_DLL));
    HOST_CHECK(Program->EntryPointActivationContext == NULL && !World.Relocated);

    Parameters = World.Peb.ProcessParameters;
    HOST_CHECK(Parameters != &Process.Parameters.Header && Parameters->Flags & RTL_USER_PROCESS_PARAMETERS_NORMALIZED);
    HOST_CHECK(Parameters->ProcessGroupId == 0x40);
    HOST_CHECK(Process.Freed == Process.Environment && Parameters->EnvironmentSize == sizeof(ENVIRONMENT));
    HOST_CHECK(!memcmp(Parameters->Environment, ENVIRONMENT, sizeof(ENVIRONMENT)));
    memset(&Process.Parameters, 0xDD, sizeof(Process.Parameters));
    HOST_CHECK(IsText(&Parameters->CommandLine, L"P.exe /a") && IsText(&Parameters->ImagePathName, PROGRAM_PATH));
    HOST_CHECK(IsText(&Parameters->CurrentDirectory.DosPath, L"C:\\Work\\"));
    HOST_CHECK(IsText(&LdrpDefaultPath, L"C:\\App;C:\\Windows\\System32") && IsText(&LdrpKnownDllPath, SYSTEM_DIRECTORY));
    HOST_CHECK(LdrpKnownDllObjectDirectory == DIRECTORY_HANDLE && World.Files[0].Opens == 0);
    HOST_CHECK(SameText(Process.Directory, L"C:\\Work\\", 9));

    HOST_CHECK(Process.Context.Rip == (ULONG_PTR)RtlpUserThreadStart);
    HOST_CHECK(Process.Context.Rcx == (ULONG_PTR)Process.Program + ENTRY_RVA && Process.Context.Rdx == (ULONG_PTR)&World.Peb);
    HOST_CHECK(Process.ExecuteFlagsSet == 1);
}

/* The affinity belongs to the kernel: starting must not take back what the creator changed since */
static void TestAffinity(void)
{
    Create(0);
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    CHECK_VALUE(Process.AffinitySet, 0);
}

static void TestNextThread(void)
{
    Create(0);
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    System.Log[0] = 0;
    CurrentTeb = StartThread();
    Process.Context.Rip = 0x1234;
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    CHECK_LOG("fls+ A2 alert ");
    HOST_CHECK(Process.Context.Rip == 0x1234);
}

/* A second thread can arrive while the first one starts the process */
static void StartIsDone(void)
{
    if (System.Delays == 2)
    {
        Note("done ");
        CurrentTeb = NULL;
        System.OnDelay = NULL;
        LdrpInit(&Process.Context, Process.Ntdll, NULL);
        CurrentTeb = &System.Threads[0].Teb;
    }
}
static void ThreadDuringStart(PLDR_DATA_TABLE_ENTRY Entry)
{
    static CONTEXT Context;

    if (Entry != LdrpImageEntry)
        return;
    Note("imports ");
    CurrentTeb = StartThread();
    System.OnDelay = NULL;
    Context.Rip = 0x1234;
    CurrentTeb = NULL;
}
static void TestWaiting(void)
{
    Create(0);
    World.WalkingImports = ThreadDuringStart;
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    CHECK_LOG("manifest emulation imports pool fls+ post alert ");
}

static void TestHeap(void)
{
    PIMAGE_LOAD_CONFIG_DIRECTORY64 Config;

    Create(0);
    Process.Program->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG] = (IMAGE_DATA_DIRECTORY){ 0x3100, 0x40 };
    Config = (PVOID)((PUCHAR)Process.Program + 0x3100);
    Config->Size = sizeof(*Config);
    Config->ProcessHeapFlags = HEAP_NO_SERIALIZE | 0xF000;
    Config->DeCommitFreeBlockThreshold = 0x11000;
    Config->DeCommitTotalFreeThreshold = 0x22000;
    Config->MaximumAllocationSize = 0x33000;
    Config->VirtualMemoryThreshold = 0x44000;
    Config->GlobalFlagsClear = FLG_HEAP_ENABLE_TAIL_CHECK | FLG_STOP_ON_EXCEPTION;
    Config->GlobalFlagsSet = FLG_HEAP_ENABLE_TAIL_CHECK;
    Config->CriticalSectionDefaultTimeout = 5000;
    World.Peb.NtGlobalFlag = FLG_STOP_ON_EXCEPTION;
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    CHECK_VALUE(Process.Heap.Flags, HEAP_NO_SERIALIZE);
    HOST_CHECK(Process.Heap.Reserve == 0x100000 && Process.Heap.Commit == 0x2000);
    HOST_CHECK(Process.Heap.Limits.DeCommitFreeBlockThreshold == 0x11000 && Process.Heap.Limits.DeCommitTotalFreeThreshold == 0x22000);
    HOST_CHECK(Process.Heap.Limits.MaximumAllocationSize == 0x33000 && Process.Heap.Limits.VirtualMemoryThreshold == 0x44000);
    CHECK_VALUE(World.Peb.NtGlobalFlag, FLG_HEAP_ENABLE_TAIL_CHECK);
    HOST_CHECK(RtlpTimeout.QuadPart == -50000000 && !RtlpTimeoutDisable);
}
/* Only as much of the configuration counts as its size says */
static void TestShortConfig(void)
{
    PIMAGE_LOAD_CONFIG_DIRECTORY64 Config;

    Create(0);
    Process.Program->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG] = (IMAGE_DATA_DIRECTORY){ 0x3100, 0x200 };
    Config = (PVOID)((PUCHAR)Process.Program + 0x3100);
    Config->Size = FIELD_OFFSET(IMAGE_LOAD_CONFIG_DIRECTORY64, CriticalSectionDefaultTimeout);
    Config->GlobalFlagsSet = FLG_HEAP_ENABLE_TAIL_CHECK;
    Config->CriticalSectionDefaultTimeout = 5000;
    Config->ProcessHeapFlags = HEAP_NO_SERIALIZE;
    Process.Program->Nt.OptionalHeader.MajorSubsystemVersion = 3;
    Process.Program->Nt.OptionalHeader.MinorSubsystemVersion = 10;
    World.Peb.CriticalSectionTimeout.QuadPart = -3601LL * 10000000;
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    CHECK_VALUE(World.Peb.NtGlobalFlag, FLG_HEAP_ENABLE_TAIL_CHECK);
    HOST_CHECK(RtlpTimeout.QuadPart == World.Peb.CriticalSectionTimeout.QuadPart && RtlpTimeoutDisable);
    CHECK_VALUE(Process.Heap.Flags, HEAP_GROWABLE | HEAP_CREATE_ALIGN_16);
}
static void TestConfigOutside(void)
{
    PIMAGE_LOAD_CONFIG_DIRECTORY64 Config;

    Create(0);
    Process.Program->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG] = (IMAGE_DATA_DIRECTORY){ IMAGE_SIZE - 0x20, 0x20 };
    Config = (PVOID)((PUCHAR)Process.Program + IMAGE_SIZE - 0x20);
    Config->Size = sizeof(*Config);
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    CHECK_VALUE(Process.Heap.Flags, HEAP_GROWABLE);
}

static void TestTlsSlots(void)
{
    Create(0);
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    CHECK_VALUE(World.Peb.TlsBitmapBits[0], 1 | 1 << 16);
    CHECK_VALUE(World.Peb.TlsBitmapBits[1], 0);
    CHECK_VALUE(World.Peb.TlsExpansionBitmapBits[0], 0);
    HOST_CHECK(((PRTL_BITMAP)World.Peb.TlsBitmap)->SizeOfBitMap == 64 && ((PRTL_BITMAP)World.Peb.TlsExpansionBitmap)->SizeOfBitMap == 1024);
}

/* OPTIONS AND PATHS *********************************************************/

static void TestOptions(void)
{
    static const ULONG Flags = FLG_SHOW_LDR_SNAPS | FLG_APPLICATION_VERIFIER, One = 1, Stack = 0x8000;

    Create(0);
    World.Peb.NtGlobalFlag = FLG_STOP_ON_EXCEPTION;
    AddValue(IMAGE_KEY, L"GlobalFlag", REG_DWORD, &Flags, 4);
    AddValue(IMAGE_KEY, L"DisableHeapLookaside", REG_DWORD, &One, 4);
    AddValue(IMAGE_KEY, L"MinimumStackCommitInBytes", REG_DWORD, &Stack, 4);
    AddValue(IMAGE_KEY, L"DebugProcessHeapOnly", REG_DWORD, &One, 4);
    RtlpPageHeapEnabled = TRUE;
    RtlpDphGlobalFlags = 0x43;
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    CHECK_LOG("package0 manifest verifier emulation imports pool fls+ " END_LOG "alert ");
    HOST_CHECK(World.Peb.NtGlobalFlag == Flags && ShowSnaps && RtlpDisableHeapLookaside == 1 && World.Peb.MinimumStackCommit == Stack);
    HOST_CHECK(!RtlpPageHeapEnabled && RtlpDphGlobalFlags == 0x03);
    HOST_CHECK(SameText(System.KeyName, L"P.exe", 6));
    CHECK_VALUE(System.OpenKeys, 1);
}
static void TestNoOptions(void)
{
    Create(0);
    System.NoImageKey = TRUE;
    World.Peb.NtGlobalFlag = FLG_HEAP_PAGE_ALLOCS;
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    CHECK_LOG("package1 " START_LOG END_LOG "alert ");
}
/* The creator has looked for the key and found none */
static void TestKnownMissingKey(void)
{
    static const ULONG Flags = FLG_SHOW_LDR_SNAPS;

    Create(RTL_USER_PROCESS_PARAMETERS_IMAGE_KEY_MISSING);
    AddValue(IMAGE_KEY, L"GlobalFlag", REG_DWORD, &Flags, 4);
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    CHECK_VALUE(System.KeysOpened, 0);
    CHECK_VALUE(World.Peb.NtGlobalFlag, 0);
}
static void TestKnownDlls(void)
{
    ULONG i;

    /* Longer than any path the old limit had room for */
    Create(0);
    for (i = 0; i < 250; i++) Process.Link[i] = L'x';
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    HOST_CHECK(IsText(&LdrpKnownDllPath, Process.Link) && LdrpKnownDllObjectDirectory == DIRECTORY_HANDLE);
}
static void TestNoKnownDlls(void)
{
    Create(0);
    Process.DirectoryStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    HOST_CHECK(LdrpKnownDllObjectDirectory == NULL && IsText(&LdrpKnownDllPath, SYSTEM_DIRECTORY));
    HOST_CHECK(World.Files[0].Opens == 1 && System.OpenObjects == 0);
}
static void TestNoKnownDllPath(void)
{
    Create(0);
    Process.LinkStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    HOST_CHECK(LdrpKnownDllObjectDirectory == NULL && IsText(&LdrpKnownDllPath, SYSTEM_DIRECTORY));
    HOST_CHECK(System.OpenObjects == 0);
}
static void TestPreferSystem32(void)
{
    Create(0);
    Process.LoadPolicy = 4;
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    HOST_CHECK(IsText(&LdrpDefaultPath, L"C:\\Windows\\system32;C:\\App;C:\\Windows\\System32"));
    HOST_CHECK(LdrpDefaultPath.Buffer[LdrpDefaultPath.Length / sizeof(WCHAR)] == 0);
}

static PCWSTR CurrentDirectory, ExpectedDirectory;
static NTSTATUS DirectorySet;
static void TestCurrentDirectory(void)
{
    Create(0);
    SetString(&Process.Parameters.Header.CurrentDirectory.DosPath, CurrentDirectory);
    if (!*CurrentDirectory)
        memset(&Process.Parameters.Header.CurrentDirectory.DosPath, 0, sizeof(UNICODE_STRING));
    Process.DirectorySet = DirectorySet;
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    HOST_CHECK(SameText(Process.Directory, ExpectedDirectory, Characters(ExpectedDirectory) + 1));
}
/* Without a search path of the creator the process computes its own */
static void TestNoDllPath(void)
{
    Create(0);
    memset(&Process.Parameters.Header.DllPath, 0, sizeof(UNICODE_STRING));
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    HOST_CHECK(IsText(&LdrpDefaultPath, L"C:\\App;C:\\Computed"));
}

/* KINDS OF IMAGES ***********************************************************/

static void TestNative(void)
{
    Create(0);
    Process.Program->Nt.OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_NATIVE;
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    CHECK_LOG(START_LOG "A1* alert ");
    HOST_CHECK(Process.Context.Rip == (ULONG_PTR)Process.Program + ENTRY_RVA && World.Mapped == 0);
}

/* The image has moved, and the first thread starts where it is now */
static void TestMoved(void)
{
    Create(0);
    Process.Program->Nt.OptionalHeader.ImageBase = 0x140000000;
    Process.Context.Rip = 0x140000000 + ENTRY_RVA;
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    HOST_CHECK(World.Relocated && Process.Context.Rip == (ULONG_PTR)RtlpUserThreadStart);
    HOST_CHECK(Process.Context.Rcx == (ULONG_PTR)Process.Program + ENTRY_RVA);
}
static void TestCannotMove(void)
{
    Create(0);
    Process.Program->Nt.OptionalHeader.ImageBase = 0x140000000;
    World.RelocateStatus = STATUS_CONFLICTING_ADDRESSES;
    HOST_CHECK(StartThis() == STATUS_CONFLICTING_ADDRESSES);
}

/* A 32-bit image of managed code in a 64-bit process */
static void MakeManaged(ULONG Flags, USHORT SizeOfOptionalHeader)
{
    PIMAGE_NT_HEADERS32 Headers = (PIMAGE_NT_HEADERS32)&Process.Program->Nt;
    IMAGE_OPTIONAL_HEADER64 Wide = Process.Program->Nt.OptionalHeader;
    IMAGE_SECTION_HEADER Sections[RTL_NUMBER_OF(Process.Program->Sections)];
    PIMAGE_COR20_HEADER Cor = (PVOID)((PUCHAR)Process.Program + 0x3200);
    PFAKE_FILE File = AddFile(SYSTEM_DIRECTORY L"\\mscoree.dll");

    File->KnownDll = TRUE;
    File->Image->Nt.OptionalHeader.AddressOfEntryPoint = 0;
    memcpy(Sections, Process.Program->Sections, sizeof(Sections));
    memset(&Headers->OptionalHeader, 0, sizeof(Wide));
    Headers->FileHeader.Machine = IMAGE_FILE_MACHINE_I386;
    Headers->FileHeader.SizeOfOptionalHeader = SizeOfOptionalHeader;
    Headers->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
    Headers->OptionalHeader.AddressOfEntryPoint = ENTRY_RVA;
    Headers->OptionalHeader.BaseOfData = 0xBAD;
    Headers->OptionalHeader.ImageBase = 0x400000;
    Headers->OptionalHeader.SectionAlignment = 0x1000;
    Headers->OptionalHeader.SizeOfImage = IMAGE_SIZE;
    Headers->OptionalHeader.SizeOfHeaders = 0x400;
    Headers->OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_CUI;
    Headers->OptionalHeader.MajorSubsystemVersion = 4;
    Headers->OptionalHeader.DllCharacteristics = 0x8540;
    Headers->OptionalHeader.SizeOfStackReserve = 0x100000;
    Headers->OptionalHeader.SizeOfHeapReserve = 0x80000;
    Headers->OptionalHeader.SizeOfHeapCommit = 0x3000;
    Headers->OptionalHeader.NumberOfRvaAndSizes = 16;
    Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR] = (IMAGE_DATA_DIRECTORY){ 0x3200, sizeof(*Cor) };
    memcpy(IMAGE_FIRST_SECTION(Headers), Sections, sizeof(Sections));
    Cor->cb = sizeof(*Cor);
    Cor->Flags = Flags;
}
static void TestManaged(void)
{
    PIMAGE_OPTIONAL_HEADER64 Header;

    Create(0);
    MakeManaged(COMIMAGE_FLAGS_ILONLY, sizeof(IMAGE_OPTIONAL_HEADER32));
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    CHECK_LOG("manifest emulation pool fls+ post alert ");
    Header = &Process.Program->Nt.OptionalHeader;
    HOST_CHECK(Header->Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC && Header->ImageBase == 0x400000 && Header->SizeOfImage == IMAGE_SIZE);
    HOST_CHECK(Header->SectionAlignment == 0x1000 && Header->SizeOfHeaders == 0x400 && Header->Subsystem == IMAGE_SUBSYSTEM_WINDOWS_CUI);
    HOST_CHECK(Header->DllCharacteristics == 0x8540 && Header->SizeOfStackReserve == 0x100000 && Header->SizeOfHeapReserve == 0x80000);
    HOST_CHECK(Header->DataDirectory[IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR].VirtualAddress == 0x3200 && Header->NumberOfRvaAndSizes == 16);
    HOST_CHECK(Process.Program->Nt.FileHeader.SizeOfOptionalHeader == sizeof(*Header));
    HOST_CHECK(Process.Program->Sections[0].VirtualAddress == 0x1000 && Process.Program->Sections[3].VirtualAddress == 0x4000);
    HOST_CHECK(LdrpImageEntry->Flags & LDRP_COR_IMAGE && LdrpImageEntry->EntryPoint == ManagedStart && !World.Relocated);
    HOST_CHECK(LdrpGetThreadStartAddress((PUCHAR)Process.Program + ENTRY_RVA) == ManagedStart);
    HOST_CHECK(LdrpGetThreadStartAddress(BAD) == BAD && Process.Context.Rip == (ULONG_PTR)RtlpUserThreadStart);
}
static void TestShortManagedHeader(void)
{
    Create(0);
    MakeManaged(COMIMAGE_FLAGS_ILONLY, FIELD_OFFSET(IMAGE_OPTIONAL_HEADER32, DataDirectory) - 1);
    HOST_CHECK(StartThis() == STATUS_INVALID_IMAGE_FORMAT);
    Create(0);
}
static void TestManagedHeaderTooSmall(void)
{
    Create(0);
    MakeManaged(COMIMAGE_FLAGS_ILONLY, sizeof(IMAGE_OPTIONAL_HEADER32));
    ((PIMAGE_NT_HEADERS32)&Process.Program->Nt)->OptionalHeader.SizeOfHeaders = 0x180;
    HOST_CHECK(StartThis() == STATUS_INVALID_IMAGE_FORMAT);
}

static ULONG BlockRva = 0x2800;

/* The names must come in order. Each routine is at 0x1100 plus 0x20 times its place. */
static void AddExports(PIMAGE Image, PIMAGE_DATA_DIRECTORY Entry, const PCSTR *Names, ULONG Count)
{
    PIMAGE_EXPORT_DIRECTORY Directory = (PVOID)((PUCHAR)Image + 0x3400);
    ULONG i, Text = 0x3800, Position = 0;

    *Entry = (IMAGE_DATA_DIRECTORY){ 0x3400, 0xC00 };
    Directory->AddressOfFunctions = 0x3500;
    Directory->AddressOfNames = 0x3600;
    Directory->AddressOfNameOrdinals = 0x3700;
    for (i = 0; i < Count; i++)
    {
        if (Process.MissingExport && !strcmp(Names[i], Process.MissingExport))
            continue;
        ((PULONG)((PUCHAR)Image + 0x3500))[Position] = strcmp(Names[i], "LdrSystemDllInitBlock") ? 0x1100 + 0x20 * i : BlockRva;
        ((PULONG)((PUCHAR)Image + 0x3600))[Position] = Text;
        ((PUSHORT)((PUCHAR)Image + 0x3700))[Position] = Position;
        strcpy((char *)Image + Text, Names[i]);
        Text += strlen(Names[i]) + 1;
        Position++;
    }
    Directory->NumberOfFunctions = Directory->NumberOfNames = Position;
}

/* A 32-bit process: the 32-bit ntdll is there already, and wow64.dll takes over */
static void MakeWow64(PCSTR MissingExport)
{
    static const PCSTR Exports32[] = {
        "KiUserApcDispatcher", "KiUserCallbackDispatcher", "KiUserExceptionDispatcher", "LdrInitializeThunk", "LdrSystemDllInitBlock",
        "RtlUserThreadStart", "RtlpFreezeTimeBias", "RtlpQueryProcessDebugInformationRemote" };
    static const PCSTR Exports64[] = { "Wow64LdrpInitialize", "Wow64PrepareForException" };
    static const UCHAR Jump[] = { 0xFF, 0x25, 0, 0, 0, 0 };
    PIMAGE_NT_HEADERS32 Headers;
    PVOID Target = EnterWow64;
    PFAKE_FILE File;
    ULONG i;

    Create(0);
    Process.MissingExport = MissingExport;
    MakeManaged(0, sizeof(IMAGE_OPTIONAL_HEADER32));
    ((PIMAGE_NT_HEADERS32)&Process.Program->Nt)->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR].VirtualAddress = 0;
    World.Teb.WowTebOffset = 0x2000;
    File = AddFile(SYSTEM_DIRECTORY L"\\wow64.dll");
    File->Image->Nt.OptionalHeader.AddressOfEntryPoint = 0;
    AddExports(File->Image, &File->Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT], Exports64, RTL_NUMBER_OF(Exports64));
    for (i = 0; i < RTL_NUMBER_OF(Exports64); i++)
    {
        memcpy((PUCHAR)File->Image + 0x1100 + 0x20 * i, Jump, sizeof(Jump));
        memcpy((PUCHAR)File->Image + 0x1100 + 0x20 * i + sizeof(Jump), &Target, sizeof(Target));
    }

    Process.Wow64Ntdll = MapImage(MAP_32BIT);
    Headers = (PIMAGE_NT_HEADERS32)&((PIMAGE)Process.Wow64Ntdll)->Nt;
    memset(&Headers->OptionalHeader, 0, sizeof(IMAGE_OPTIONAL_HEADER64));
    Headers->FileHeader.Machine = IMAGE_FILE_MACHINE_I386;
    Headers->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
    Headers->OptionalHeader.ImageBase = PtrToUlong(Process.Wow64Ntdll);
    Headers->OptionalHeader.SizeOfImage = IMAGE_SIZE;
    AddExports(Process.Wow64Ntdll, &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT], Exports32, RTL_NUMBER_OF(Exports32));
    if (BlockRva + sizeof(SYSTEM_DLL_INIT_BLOCK) <= IMAGE_SIZE)
        ((PSYSTEM_DLL_INIT_BLOCK)((PUCHAR)Process.Wow64Ntdll + BlockRva))->Size = sizeof(SYSTEM_DLL_INIT_BLOCK);
    LdrSystemDllInitBlock.ntdll_handle = (ULONG_PTR)Process.Wow64Ntdll;
}
static void TestWow64(void)
{
    PSYSTEM_DLL_INIT_BLOCK Block;

    MakeWow64(NULL);
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    CHECK_LOG("manifest pool wow640 alert ");
    Block = (PVOID)((PUCHAR)Process.Wow64Ntdll + 0x2800);
    HOST_CHECK(Block->ntdll_handle == (ULONG_PTR)Process.Wow64Ntdll && Block->pLdrSystemDllInitBlock == (ULONG_PTR)Block);
    HOST_CHECK(LdrSystemDllInitBlock.pLdrInitializeThunk == (ULONG_PTR)Process.Wow64Ntdll + 0x1100 + 0x20 * 3);
    HOST_CHECK(LdrpWow64PrepareForException != NULL && *(PUSHORT)LdrpWow64PrepareForException == 0x25FF);
    HOST_CHECK(Process.Heap.Reserve == 0 && Process.Heap.Commit == 0);
    CHECK_VALUE(World.Peb.TlsBitmapBits[0], 0x7FFFF);
    HOST_CHECK(SameText(Process.Directory, SYSTEM_ROOT, Characters(SYSTEM_ROOT) + 1));
    HOST_CHECK(System.OpenKeys == 1);

    CurrentTeb = StartThread();
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    CHECK_LOG("fls+ wow640 alert ");
}
static void TestWow64MissingExport(void)
{
    MakeWow64("KiUserApcDispatcher");
    HOST_CHECK(StartThis() == STATUS_ENTRYPOINT_NOT_FOUND);
}
static void TestWow64OptionalExport(void)
{
    MakeWow64("RtlpFreezeTimeBias");
    HOST_CHECK(StartThis() == STATUS_SUCCESS && LdrSystemDllInitBlock.pRtlpFreezeTimeBias == 0);
}

static void TestWow64BlockOutside(void)
{
    BlockRva = IMAGE_SIZE - 0x20;
    MakeWow64(NULL);
    HOST_CHECK(StartThis() == STATUS_INVALID_IMAGE_FORMAT);
}

/* FAILURES ******************************************************************/

static ULONG FailurePoint;
static void TestFailure(void)
{
    NTSTATUS Expected = STATUS_INTERNAL_ERROR;

    Create(0);
    switch (FailurePoint)
    {
        case 0: World.ImportStatus = Expected; break;
        case 1: Process.PathStatus = Expected; memset(&Process.Parameters.Header.DllPath, 0, sizeof(UNICODE_STRING)); break;
        case 2: Process.EmulationStatus = Expected; break;
        case 3: Process.EmulationStart = Expected; break;
        case 4: World.LoadConfigStatus = Expected; break;
        case 5: PostImportStatus = Expected; break;
        case 6: Process.LinkQueryStatus = Expected; break;
        case 7: World.Files[0].KnownDll = FALSE; World.Files[0].OpenStatus = Expected; break;
        case 8: Process.StackStatus = Expected; break;
        case 9: Process.NoHeap = TRUE; Expected = STATUS_NO_MEMORY; break;
        case 10: Process.MissingExport = "BaseProcessInitPostImport"; Expected = STATUS_ENTRYPOINT_NOT_FOUND; break;
        case 11: World.Peb.NtGlobalFlag = FLG_APPLICATION_VERIFIER; Process.VerifierStart = Expected; break;
        case 12: World.Peb.NtGlobalFlag = FLG_APPLICATION_VERIFIER; Process.VerifierPackage = Expected; break;
        case 13: Process.EventStatus = Expected; break;
    }
    HOST_CHECK_MSG(StartThis() == Expected, "failure point %lu", (unsigned long)FailurePoint);
    HOST_CHECK_MSG(World.HardErrors == 1 && World.HardError == STATUS_APP_INIT_FAILURE && World.HardErrorStatus == Expected, "failure point %lu", (unsigned long)FailurePoint);
    HOST_CHECK(!LdrpInLdrInit && !strstr(System.Log, "A1"));
}
/* Every allocation can fail, and never does the process start then */
static ULONG FailedAllocation;
static void TestNoMemory(void)
{
    NTSTATUS Status;

    Create(0);
    World.WalkingImports = NULL;
    World.FailAfter = FailedAllocation;
    Status = StartThis();
    HOST_CHECK_MSG(Status == STATUS_SUCCESS || Status == STATUS_NO_MEMORY, "allocation %lu: %#lx", (unsigned long)FailedAllocation,
                   (unsigned long)(ULONG)Status);
}
static void TestException(void)
{
    Create(0);
    World.FindExport = (PVOID)BAD;
    HOST_CHECK(StartThis() == STATUS_ACCESS_VIOLATION);
    HOST_CHECK(World.HardErrors == 1);
}
static void TestEarlierHardError(void)
{
    Create(0);
    World.ImportStatus = STATUS_DLL_NOT_FOUND;
    World.WalkingImports = NULL;
    LdrpFatalHardErrorCount = 1;
    HOST_CHECK(StartThis() == STATUS_DLL_NOT_FOUND && World.HardErrors == 0);
}
static void TestRedirected(void)
{
    Create(0);
    Process.Redirected = TRUE;
    HOST_CHECK(StartThis() == STATUS_SUCCESS && World.Peb.Ldr == NULL);
    CHECK_LOG("");
    Process.Redirected = FALSE;
    Process.PrepareStatus = STATUS_NOT_SUPPORTED;
    HOST_CHECK(StartThis() == STATUS_SUCCESS && World.HardErrors == 1 && System.Terminated == STATUS_NOT_SUPPORTED);
}

/* THE REST ******************************************************************/

static void TestDebugger(void)
{
    Create(0);
    World.Peb.BeingDebugged = TRUE;
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    CHECK_LOG(START_LOG "break " END_LOG "alert ");
}
static void TestServicePack(void)
{
    Create(0);
    World.Peb.OSCSDVersion = 0x0200;
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    HOST_CHECK_MSG(IsText(&World.Peb.CSDVersion, L"Service Pack 2"), "%u bytes", World.Peb.CSDVersion.Length);
}
static void TestExecuteOptions(void)
{
    Create(0);
    Process.ExecuteFlags = MEM_EXECUTE_OPTION_PERMANENT;
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    CHECK_VALUE(Process.ExecuteFlagsSet, 0);
}
static void TestThreadStart(void)
{
    Create(0);
    HOST_CHECK(StartThis() == STATUS_SUCCESS);
    System.Log[0] = 0;
    if (!setjmp(Process.End))
        RtlpUserThreadStart(ProgramStart, &World.Peb);
    CHECK_LOG("thunk program ");
    CHECK_VALUE(Process.EndStatus, 0x55);
}
static void TestThreadStartWithoutKernel32(void)
{
    Create(0);
    if (!setjmp(Process.End))
        RtlpUserThreadStart(ProgramStart, &World.Peb);
    CHECK_LOG("program ");
    CHECK_VALUE(Process.EndStatus, 0x66);
}

/* SHIM DATA *****************************************************************/

static ACTIVATION_CONTEXT_COMPATIBILITY_INFORMATION *Compatibility;
NTSTATUS NTAPI RtlQueryInformationActivationContext(ULONG Flags, PVOID Context, PVOID SubInstance, ULONG Class, PVOID Buffer,
                                                    SIZE_T Size, PSIZE_T Length)
{
    SIZE_T Needed;

    HOST_CHECK(Class == CompatibilityInformationInActivationContext && Context == BAD);
    if (Compatibility == NULL)
        return STATUS_SUCCESS;
    Needed = FIELD_OFFSET(ACTIVATION_CONTEXT_COMPATIBILITY_INFORMATION, Elements) +
             Compatibility->ElementCount * sizeof(COMPATIBILITY_CONTEXT_ELEMENT);
    *Length = Needed;
    if (Needed > Size)
        return STATUS_BUFFER_TOO_SMALL;
    memcpy(Buffer, Compatibility, Needed);
    return STATUS_SUCCESS;
}
static void TestCompatibility(void)
{
    static const ULONG One = 1;
    union
    {
        ACTIVATION_CONTEXT_COMPATIBILITY_INFORMATION Information;
        UCHAR Bytes[1024];
    } Buffer;
    PVOID ShimData = NULL;
    ReactOS_ShimData Known;

    ResetStart();
    memset(&Buffer, 0, sizeof(Buffer));
    Compatibility = &Buffer.Information;
    LdrpInitializeProcessCompat(BAD, &ShimData);
    HOST_CHECK(ShimData == NULL && World.Peb.pShimData == NULL);

    Buffer.Information.ElementCount = 2;
    Buffer.Information.Elements[0].Id = COMPAT_GUID_WIN7;
    Buffer.Information.Elements[0].Type = ACTCTX_COMPATIBILITY_ELEMENT_TYPE_OS;
    Buffer.Information.Elements[1].Id = COMPAT_GUID_WIN10;
    Buffer.Information.Elements[1].Type = ACTCTX_COMPATIBILITY_ELEMENT_TYPE_OS;
    AddValue(POLICY_KEY, L"DisableCompatGuidDetection", REG_DWORD, &One, 4);
    LdrpInitializeProcessCompat(BAD, &ShimData);
    HOST_CHECK(ShimData == NULL && System.OpenKeys == 0);
    System.ValueCount = 0;
    LdrpInitializeProcessCompat(BAD, &ShimData);
    HOST_CHECK(ShimData != NULL && World.Peb.pShimData == ShimData);
    CHECK_VALUE(((ReactOS_ShimData *)ShimData)->dwRosProcessCompatVersion, _WIN32_WINNT_WIN10);
    HOST_CHECK(!LdrpShimDataNeedsEngine(ShimData));
    RtlFreeHeap(World.Peb.ProcessHeap, 0, ShimData);

    /* The buffer still holds the last answer when the context has no manifest */
    ShimData = World.Peb.pShimData = NULL;
    Compatibility = NULL;
    LdrpInitializeProcessCompat(BAD, &ShimData);
    HOST_CHECK(ShimData == NULL && World.Peb.pShimData == NULL);
    Compatibility = &Buffer.Information;

    memset(&Known, 0, sizeof(Known));
    Known.dwMagic = REACTOS_SHIMDATA_MAGIC;
    Known.dwSize = sizeof(Known);
    Known.dwRosProcessCompatVersion = _WIN32_WINNT_VISTA;
    ShimData = &Known;
    LdrpInitializeProcessCompat(BAD, &ShimData);
    HOST_CHECK(Known.dwRosProcessCompatVersion == _WIN32_WINNT_VISTA && ShimData == &Known);
    Known.dwRosProcessCompatVersion = 0;
    Buffer.Information.ElementCount = 1;
    LdrpInitializeProcessCompat(BAD, &ShimData);
    CHECK_VALUE(Known.dwRosProcessCompatVersion, _WIN32_WINNT_WIN7);
    Known.dwLayerCount = 1;
    HOST_CHECK(LdrpShimDataNeedsEngine(&Known));
    Known.dwLayerCount = 0;
    Known.dwSize--;
    Known.dwRosProcessCompatVersion = 0;
    LdrpInitializeProcessCompat(BAD, &ShimData);
    HOST_CHECK(Known.dwRosProcessCompatVersion == 0 && LdrpShimDataNeedsEngine(&Known));
}

int main(void)
{
    static const struct { PCWSTR Current, Expected; NTSTATUS Set; } Directories[] =
    {
        { L"", L"C:\\" }, { L"D:\\Data\\", L"D:\\Data\\" }, { L"D:\\Gone\\", L"D:\\Gone\\", STATUS_OBJECT_PATH_NOT_FOUND },
    };
    ULONG i;

    RUN(TestStart);
    RUN(TestAffinity);
    RUN(TestNextThread);
    RUN(TestWaiting);
    RUN(TestHeap);
    RUN(TestShortConfig);
    RUN(TestConfigOutside);
    RUN(TestTlsSlots);
    RUN(TestOptions);
    RUN(TestNoOptions);
    RUN(TestKnownMissingKey);
    RUN(TestKnownDlls);
    RUN(TestNoKnownDlls);
    RUN(TestNoKnownDllPath);
    RUN(TestPreferSystem32);
    for (i = 0; i < RTL_NUMBER_OF(Directories); i++)
    {
        CurrentDirectory = Directories[i].Current;
        ExpectedDirectory = Directories[i].Expected;
        DirectorySet = Directories[i].Set;
        RUN(TestCurrentDirectory);
    }
    RUN(TestNoDllPath);
    RUN(TestNative);
    RUN(TestMoved);
    RUN(TestCannotMove);
    RUN(TestManaged);
    RUN(TestShortManagedHeader);
    RUN(TestManagedHeaderTooSmall);
    RUN(TestWow64);
    RUN(TestWow64MissingExport);
    RUN(TestWow64OptionalExport);
    RUN(TestWow64BlockOutside);
    for (FailurePoint = 0; FailurePoint <= 13; FailurePoint++) RUN(TestFailure);
    for (FailedAllocation = 1; FailedAllocation <= 24; FailedAllocation++) RUN(TestNoMemory);
    RUN(TestException);
    RUN(TestEarlierHardError);
    RUN(TestRedirected);
    RUN(TestDebugger);
    RUN(TestServicePack);
    RUN(TestExecuteOptions);
    RUN(TestThreadStart);
    RUN(TestThreadStartWithoutKernel32);
    RUN(TestCompatibility);
    return HOST_CHECK_DONE();
}
