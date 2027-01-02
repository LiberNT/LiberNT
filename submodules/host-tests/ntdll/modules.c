/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The loader lock, and the loaded modules: references, unloading, lists, names, delayed imports, checksums
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "library.h"

#define THREAD_SHIFT 48
#define OTHER_THREAD ((HANDLE)0x88)

static PVOID First, Second, Third;

static PVOID LoadOne(PCWSTR Text)
{
    UNICODE_STRING DllName;
    PVOID Base = NULL;

    RtlInitUnicodeString(&DllName, Text);
    HOST_CHECK(LdrLoadDll(NULL, NULL, &DllName, &Base) == STATUS_SUCCESS && Base);
    return Base;
}

/* Three modules, initialized in this order: a.dll, b.dll, c.dll */
static void LoadThree(void)
{
    Reset();
    AddFile(L"C:\\App\\a.dll");
    AddFile(L"C:\\App\\b.dll");
    AddFile(L"C:\\App\\c.dll");
    First = LoadOne(L"a");
    Second = LoadOne(L"b");
    Third = LoadOne(L"c");
    memset(World.Events, 0, sizeof(World.Events));
}

static void ExpectEvents(PCSTR What, PCSTR Expected)
{
    HOST_CHECK_MSG(!strcmp(World.Events, Expected), "%s: %s", What, World.Events);
    memset(World.Events, 0, sizeof(World.Events));
}

#define RAISED(Call) ({ NTSTATUS Raised = STATUS_SUCCESS; \
    _SEH2_TRY { Call; } _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER) { Raised = _SEH2_GetExceptionCode(); } _SEH2_END; Raised; })

static void TestLock(void)
{
    ULONG_PTR Cookie, Again;
    ULONG Disposition;

    Reset();
    Cookie = Disposition = 77;
    HOST_CHECK(LdrLockLoaderLock(4, &Disposition, &Cookie) == STATUS_INVALID_PARAMETER_1 && !Cookie && !Disposition);
    HOST_CHECK(RAISED(LdrLockLoaderLock(5, &Disposition, &Cookie)) == STATUS_INVALID_PARAMETER_1);
    Disposition = 77;
    HOST_CHECK(LdrLockLoaderLock(0, &Disposition, NULL) == STATUS_INVALID_PARAMETER_3 && !Disposition);
    HOST_CHECK(RAISED(LdrLockLoaderLock(1, &Disposition, NULL)) == STATUS_INVALID_PARAMETER_3);
    HOST_CHECK(LdrLockLoaderLock(2, NULL, &Cookie) == STATUS_INVALID_PARAMETER_2);
    HOST_CHECK(RAISED(LdrLockLoaderLock(3, NULL, &Cookie)) == STATUS_INVALID_PARAMETER_2);
    HOST_CHECK(LdrpLoaderLock.RecursionCount == 0);

    /* The lock counts, and each cookie is another one */
    HOST_CHECK(LdrLockLoaderLock(0, NULL, &Cookie) == STATUS_SUCCESS && Cookie);
    HOST_CHECK(Cookie >> THREAD_SHIFT == (ULONG_PTR)World.Teb.ClientId.UniqueThread);
    HOST_CHECK(LdrLockLoaderLock(3, &Disposition, &Again) == STATUS_SUCCESS && Again && Disposition == 1);
    HOST_CHECK(LdrpLoaderLock.RecursionCount == 2);
    HOST_CHECK(LdrUnlockLoaderLock(1, Again) == STATUS_SUCCESS && LdrUnlockLoaderLock(0, Cookie) == STATUS_SUCCESS);
    HOST_CHECK(LdrpLoaderLock.RecursionCount == 0);

    /* Another thread has it */
    LdrpLoaderLock.OwningThread = OTHER_THREAD;
    for (Disposition = 0; Disposition < 2; Disposition++)
    {
        ULONG Result = 77;

        Cookie = 77;
        HOST_CHECK(LdrLockLoaderLock(2 + Disposition, &Result, &Cookie) == STATUS_SUCCESS && Result == 2 && !Cookie);
    }
    LdrpLoaderLock.OwningThread = NULL;

    HOST_CHECK(LdrLockLoaderLock(0, NULL, &Cookie) == STATUS_SUCCESS);
    HOST_CHECK(LdrUnlockLoaderLock(2, Cookie) == STATUS_INVALID_PARAMETER_1);
    HOST_CHECK(RAISED(LdrUnlockLoaderLock(3, Cookie)) == STATUS_INVALID_PARAMETER_1);
    HOST_CHECK(LdrUnlockLoaderLock(0, 0) == STATUS_SUCCESS);
    HOST_CHECK(LdrUnlockLoaderLock(0, Cookie ^ (ULONG_PTR)1 << THREAD_SHIFT) == STATUS_INVALID_PARAMETER_2);
    HOST_CHECK(RAISED(LdrUnlockLoaderLock(1, Cookie ^ (ULONG_PTR)1 << THREAD_SHIFT)) == STATUS_INVALID_PARAMETER_2);
    HOST_CHECK(LdrpLoaderLock.RecursionCount == 1);

    /* An exception of the lock itself */
    World.LeaveStatus = STATUS_RESOURCE_NOT_OWNED;
    HOST_CHECK(LdrUnlockLoaderLock(0, Cookie) == STATUS_RESOURCE_NOT_OWNED);
    HOST_CHECK(RAISED(LdrUnlockLoaderLock(1, Cookie)) == STATUS_RESOURCE_NOT_OWNED);
    World.LeaveStatus = STATUS_SUCCESS;
    HOST_CHECK(LdrUnlockLoaderLock(0, Cookie) == STATUS_SUCCESS);
    World.EnterStatus = STATUS_POSSIBLE_DEADLOCK;
    HOST_CHECK(LdrLockLoaderLock(0, NULL, &Cookie) == STATUS_POSSIBLE_DEADLOCK && !Cookie);
    HOST_CHECK(RAISED(LdrLockLoaderLock(1, NULL, &Cookie)) == STATUS_POSSIBLE_DEADLOCK);
    World.EnterStatus = STATUS_SUCCESS;

    /* A process that starts has one thread */
    LdrpInLdrInit = TRUE;
    HOST_CHECK(LdrLockLoaderLock(0, &Disposition, &Cookie) == STATUS_SUCCESS && !Cookie && !Disposition);
    HOST_CHECK(LdrUnlockLoaderLock(0, Cookie) == STATUS_SUCCESS && LdrpLoaderLock.RecursionCount == 0);
}

static PVOID ReleasedInCall, ReleasedInNotification;
static BOOLEAN DetachFaults;

static BOOLEAN NTAPI Detach(PVOID Base, ULONG Reason, PVOID Context)
{
    PLDR_DATA_TABLE_ENTRY Entry = LdrpFindImageByAddress(Base);
    PVOID Released = ReleasedInCall;

    HOST_CHECK(Reason == DLL_PROCESS_DETACH && !Context && LdrpOwnsLoaderLock());
    HOST_CHECK(World.ActiveContext == (PVOID)((ULONG_PTR)Base + 1));
    HOST_CHECK(EntryOf(Base) == NULL);
    AddEvent('d', Entry);
    ReleasedInCall = NULL;
    if (Released)
        HOST_CHECK(LdrUnloadDll(Released) == STATUS_SUCCESS);
    if (DetachFaults)
        *(volatile ULONG *)BAD = 0;
    return TRUE;
}
static void Unloading(PLDR_DATA_TABLE_ENTRY Entry)
{
    PVOID Released = ReleasedInNotification;

    ReleasedInNotification = NULL;
    if (Released)
        HOST_CHECK(LdrUnloadDll(Released) == STATUS_SUCCESS);
}
static void SetEntryPoint(PVOID Base)
{
    PLDR_DATA_TABLE_ENTRY Entry = EntryOf(Base);

    Entry->EntryPoint = (PVOID)Detach;
    Entry->EntryPointActivationContext = (PVOID)((ULONG_PTR)Base + 1);
    Entry->Flags |= LDRP_PROCESS_ATTACH_CALLED;
}
static void LoadWithEntryPoints(void)
{
    LoadThree();
    SetEntryPoint(First);
    SetEntryPoint(Second);
    SetEntryPoint(Third);
    World.Unloading = Unloading;
}
static void Depend(PVOID Owner, PVOID Target)
{
    RtlEnterCriticalSection(&LdrpLoaderLock);
    HOST_CHECK(LdrpAddDependency(EntryOf(Owner), EntryOf(Target), LoadReasonStaticDependency) == STATUS_SUCCESS);
    RtlLeaveCriticalSection(&LdrpLoaderLock);
    HOST_CHECK(LdrUnloadDll(Target) == STATUS_SUCCESS && EntryOf(Target));
}

static void TestUnload(void)
{
    /* One after the other */
    LoadWithEntryPoints();
    HOST_CHECK(LdrUnloadDll(Second) == STATUS_SUCCESS);
    ExpectEvents("single", "rb db tb ub a ");
    HOST_CHECK(!EntryOf(Second) && World.Mapped == 2 && EntryOf(First) && EntryOf(Third));
    HOST_CHECK(LdrUnloadDll(Second) == STATUS_DLL_NOT_FOUND);
    HOST_CHECK(LdrUnloadDll(First) == STATUS_SUCCESS && LdrUnloadDll(Third) == STATUS_SUCCESS);
    ExpectEvents("two", "ra da ta ua a rc dc tc uc a ");
    CheckNothingLeft(0);

    /* A DLL takes along those that only it needs; all are called before the first one goes */
    LoadWithEntryPoints();
    Depend(Third, First);
    Depend(Third, Second);
    HOST_CHECK(LdrUnloadDll(Third) == STATUS_SUCCESS);
    ExpectEvents("dependencies", "rc dc tc rb db tb ra da ta uc a ub a ua a ");
    CheckNothingLeft(0);

    LoadWithEntryPoints();
    Depend(Third, First);
    Depend(Second, First);
    HOST_CHECK(LdrUnloadDll(Third) == STATUS_SUCCESS && EntryOf(First));
    ExpectEvents("shared", "rc dc tc uc a ");
    HOST_CHECK(LdrUnloadDll(Second) == STATUS_SUCCESS);
    ExpectEvents("shared, last", "rb db tb ra da ta ub a ua a ");
    CheckNothingLeft(0);

    /* An entry point releases another DLL */
    LoadWithEntryPoints();
    ReleasedInCall = Third;
    HOST_CHECK(LdrUnloadDll(First) == STATUS_SUCCESS);
    ExpectEvents("nested", "ra da ta rc dc tc ua a uc a ");
    HOST_CHECK(LdrUnloadDll(Second) == STATUS_SUCCESS);
    CheckNothingLeft(0);

    /* An entry point that faults */
    LoadWithEntryPoints();
    DetachFaults = TRUE;
    HOST_CHECK(LdrUnloadDll(First) == STATUS_SUCCESS && !World.ActiveContext);
    DetachFaults = FALSE;
    ExpectEvents("fault", "ra da ta ua a ");
    HOST_CHECK(LdrUnloadDll(Second) == STATUS_SUCCESS && LdrUnloadDll(Third) == STATUS_SUCCESS);
    CheckNothingLeft(0);
}

/* One that is told of the unloading releases another DLL */
static void TestUnloadInNotification(void)
{
    LoadWithEntryPoints();
    ReleasedInNotification = Third;
    HOST_CHECK(LdrUnloadDll(First) == STATUS_SUCCESS);
    ExpectEvents("in a notification", "ra da ta ua a rc dc tc uc a ");
    HOST_CHECK(LdrUnloadDll(Second) == STATUS_SUCCESS);
    CheckNothingLeft(0);
}

static ULONG Told;
static VOID NTAPI DllUnloaded(PLDR_DATA_TABLE_ENTRY Entry)
{
    HOST_CHECK(EntryOf(Entry->DllBase) == Entry);
    Told++;
}

static void TestUnloadStates(void)
{
    ULONG Locks;
    PVOID Base;

    /* Only the last reference needs the loader lock */
    LoadThree();
    HOST_CHECK(LdrAddRefDll(0, First) == STATUS_SUCCESS && EntryOf(First)->DdagNode->LoadCount == 2);
    Locks = World.LoaderLocks;
    HOST_CHECK(LdrUnloadDll(First) == STATUS_SUCCESS && World.LoaderLocks == Locks && World.Unloads == 0);
    HOST_CHECK(LdrUnloadDll(First) == STATUS_SUCCESS && World.LoaderLocks == Locks + 1 && World.Unloads == 1);
    HOST_CHECK(LdrUnloadDll(NULL) == STATUS_DLL_NOT_FOUND && LdrUnloadDll(BAD) == STATUS_DLL_NOT_FOUND);
    HOST_CHECK(LdrpActiveUnloadCount == 0 && LdrpLoaderLock.RecursionCount == 0);

    /* Its owner unmaps the image itself */
    Base = Second;
    EntryOf(Second)->Flags |= LDR_COR_OWNS_UNMAP;
    HOST_CHECK(LdrUnloadDll(Second) == STATUS_SUCCESS && !EntryOf(Base) && FindView(Base));
    NtUnmapViewOfSection(NtCurrentProcess(), Base);

    /* The shim engine and the verifier are told */
    memset(World.Events, 0, sizeof(World.Events));
    World.Peb.NtGlobalFlag = FLG_HEAP_ENABLE_TAIL_CHECK;
    g_pfnSE_DllUnloaded = RtlEncodeSystemPointer(DllUnloaded);
    g_ShimsEnabled = TRUE;
    HOST_CHECK(LdrUnloadDll(Third) == STATUS_SUCCESS && Told == 1);
    g_ShimsEnabled = FALSE;
    ExpectEvents("verifier", "rc tc vc uc a ");
    CheckNothingLeft(0);

    /* The start of a process, and its end */
    LoadThree();
    LdrpInLdrInit = TRUE;
    Locks = World.LoaderLocks;
    HOST_CHECK(LdrUnloadDll(First) == STATUS_SUCCESS && !EntryOf(First) && World.LoaderLocks == Locks);
    LdrpInLdrInit = FALSE;
    LdrpShutdownInProgress = TRUE;
    HOST_CHECK(RtlDllShutdownInProgress());
    HOST_CHECK(LdrUnloadDll(Second) == STATUS_SUCCESS && LdrUnloadDll(BAD) == STATUS_SUCCESS && EntryOf(Second));
    HOST_CHECK(LdrDisableThreadCalloutsForDll(BAD) == STATUS_SUCCESS);
    LdrpShutdownInProgress = FALSE;
    HOST_CHECK(!RtlDllShutdownInProgress());
    HOST_CHECK(LdrUnloadDll(Second) == STATUS_SUCCESS && LdrUnloadDll(Third) == STATUS_SUCCESS);
    CheckNothingLeft(0);
}

static void TestReferences(void)
{
    LoadThree();
    HOST_CHECK(LdrAddRefDll(2, First) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(LdrAddRefDll(0, First) == STATUS_SUCCESS && EntryOf(First)->DdagNode->LoadCount == 2);
    HOST_CHECK(LdrAddRefDll(0, BAD) == STATUS_DLL_NOT_FOUND);
    HOST_CHECK(LdrAddRefDll(0, NULL) == STATUS_DLL_NOT_FOUND);
    HOST_CHECK(LdrAddRefDll(LDR_ADDREF_DLL_PIN, BAD) == STATUS_DLL_NOT_FOUND);
    HOST_CHECK(LdrAddRefDll(LDR_ADDREF_DLL_PIN, First) == STATUS_SUCCESS);
    HOST_CHECK(LdrUnloadDll(First) == STATUS_SUCCESS && LdrUnloadDll(First) == STATUS_SUCCESS && LdrUnloadDll(First) == STATUS_SUCCESS);
    HOST_CHECK(EntryOf(First) && World.Unloads == 0);

    HOST_CHECK(LdrDisableThreadCalloutsForDll(BAD) == STATUS_DLL_NOT_FOUND);
    HOST_CHECK(LdrDisableThreadCalloutsForDll(First) == STATUS_SUCCESS && (EntryOf(First)->Flags & LDRP_DONT_CALL_FOR_THREADS));
    EntryOf(Second)->TlsIndex = 1;
    HOST_CHECK(LdrDisableThreadCalloutsForDll(Second) == STATUS_SUCCESS && !(EntryOf(Second)->Flags & LDRP_DONT_CALL_FOR_THREADS));
    LdrpInLdrInit = TRUE;
    HOST_CHECK(LdrDisableThreadCalloutsForDll(Third) == STATUS_SUCCESS && (EntryOf(Third)->Flags & LDRP_DONT_CALL_FOR_THREADS));
    HOST_CHECK(LdrpLoaderLock.RecursionCount == 0);
}

static void TestAddresses(void)
{
    PLDR_DATA_TABLE_ENTRY Entry;
    ULONG Held;

    LoadThree();
    for (Held = 0; Held < 2; Held++)
    {
        if (Held)
            RtlEnterCriticalSection(&LdrpLoaderLock);
        HOST_CHECK(LdrFindEntryForAddress(Second, &Entry) == STATUS_SUCCESS && Entry == EntryOf(Second));
        HOST_CHECK(LdrFindEntryForAddress((PUCHAR)First + IMAGE_SIZE - 1, &Entry) == STATUS_SUCCESS && Entry == EntryOf(First));
        Entry = BAD;
        HOST_CHECK(LdrFindEntryForAddress(BAD, &Entry) == STATUS_DLL_NOT_FOUND);
        HOST_CHECK(LdrFindEntryForAddress(NULL, &Entry) == STATUS_DLL_NOT_FOUND);
        if (Held)
            RtlLeaveCriticalSection(&LdrpLoaderLock);
    }
    HOST_CHECK(LdrpModuleDatatableLock.Ptr == NULL);
}

static ULONG Calls, StopAfter;
static BOOLEAN CallbackFaults;
static VOID NTAPI CountModule(PLDR_DATA_TABLE_ENTRY Entry, PVOID Context, PBOOLEAN Stop)
{
    PVOID Expected[] = { First, Second, Third };

    HOST_CHECK(Context == BAD && LdrpOwnsLoaderLock() && !*Stop);
    HOST_CHECK(Calls < 3 && Entry->DllBase == Expected[Calls]);
    Calls++;
    if (CallbackFaults)
        *(volatile ULONG *)BAD = 0;
    *Stop = Calls == StopAfter;
}

static void TestEnumerate(void)
{
    NTSTATUS Status;

    LoadThree();
    HOST_CHECK(LdrEnumerateLoadedModules(0, CountModule, BAD) == STATUS_SUCCESS && Calls == 3);
    Calls = 0;
    StopAfter = 2;
    HOST_CHECK(LdrEnumerateLoadedModules(0, CountModule, BAD) == STATUS_SUCCESS && Calls == 2);
    Calls = 0;
    HOST_CHECK(LdrEnumerateLoadedModules(1, CountModule, BAD) == STATUS_INVALID_PARAMETER && Calls == 0);
    HOST_CHECK(LdrEnumerateLoadedModules(0, NULL, BAD) == STATUS_INVALID_PARAMETER);
    World.EnterStatus = STATUS_POSSIBLE_DEADLOCK;
    HOST_CHECK(LdrEnumerateLoadedModules(0, CountModule, BAD) == STATUS_POSSIBLE_DEADLOCK && Calls == 0);
    World.EnterStatus = STATUS_SUCCESS;

    /* An exception of the callback is the caller's, and the lock is free again */
    CallbackFaults = TRUE;
    Status = RAISED(LdrEnumerateLoadedModules(0, CountModule, BAD));
    HOST_CHECK_MSG(Status == STATUS_ACCESS_VIOLATION && Calls == 1, "raised %08x", Status);
    HOST_CHECK(LdrpLoaderLock.RecursionCount == 0);
}

static void TestQuery(void)
{
    const ULONG Header = FIELD_OFFSET(RTL_PROCESS_MODULES, Modules), Each = sizeof(RTL_PROCESS_MODULE_INFORMATION), All = Header + 3 * Each;
    static UCHAR Buffer[0x1000];
    PRTL_PROCESS_MODULES Modules = (PRTL_PROCESS_MODULES)Buffer;
    PVOID Bases[3];
    NTSTATUS Status;
    ULONG Needed, i;

    LoadThree();
    Bases[0] = First; Bases[1] = Second; Bases[2] = Third;
    HOST_CHECK(LdrAddRefDll(0, Second) == STATUS_SUCCESS);

    memset(Buffer, 0xCC, sizeof(Buffer));
    Needed = 77;
    HOST_CHECK(LdrQueryProcessModuleInformation(Modules, All, &Needed) == STATUS_SUCCESS && Needed == All);
    HOST_CHECK(Modules->NumberOfModules == 3 && Buffer[All] == 0xCC);
    for (i = 0; i < 3; i++)
    {
        CHAR Path[] = "C:\\App\\a.DLL";

        Path[7] += i;
        HOST_CHECK(Modules->Modules[i].ImageBase == Bases[i] && Modules->Modules[i].ImageSize == IMAGE_SIZE);
        HOST_CHECK(Modules->Modules[i].Section == 0xCCCCCCCC && Modules->Modules[i].LoadOrderIndex == 0xCCCC);
        HOST_CHECK(Modules->Modules[i].Flags == EntryOf(Bases[i])->Flags);
        HOST_CHECK(Modules->Modules[i].InitOrderIndex == i + 1);
        HOST_CHECK(Modules->Modules[i].LoadCount == (i == 1 ? 2 : 1));
        HOST_CHECK(Modules->Modules[i].OffsetToFileName == 7 && !strcmp((PCSTR)Modules->Modules[i].FullPathName, Path));
    }
    HOST_CHECK(LdrQueryProcessModuleInformation(Modules, sizeof(Buffer), NULL) == STATUS_SUCCESS);

    /* What does not fit is counted */
    for (i = 0; i < All; i += i < Header ? 1 : 40)
    {
        memset(Buffer, 0xCC, sizeof(Buffer));
        Needed = 77;
        Status = LdrQueryProcessModuleInformationEx(0, 0, Modules, i, &Needed);
        HOST_CHECK_MSG(Status == STATUS_INFO_LENGTH_MISMATCH && Needed == All, "size %u: %08x, %u", i, Status, Needed);
        HOST_CHECK(Buffer[i] == 0xCC);
        if (i >= sizeof(RTL_PROCESS_MODULES))
            HOST_CHECK_MSG(Modules->NumberOfModules == 3, "size %u: %u modules", i, Modules->NumberOfModules);
    }
    Status = RAISED(LdrQueryProcessModuleInformation(BAD, All, &Needed));
    HOST_CHECK_MSG(Status == STATUS_ACCESS_VIOLATION, "bad buffer: %08x", Status);
    HOST_CHECK(LdrpLoaderLock.RecursionCount == 0);
}

/* The path of a module that is longer than the place for it */
static void TestQueryLongPath(void)
{
    static UCHAR Buffer[0x1000];
    PRTL_PROCESS_MODULES Modules = (PRTL_PROCESS_MODULES)Buffer;
    static const ULONG Lengths[] = { 200, 254, 255, 256, 257, 400 };
    WCHAR Path[512];
    NTSTATUS Status;
    ULONG i, j, Needed;

    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    {
        for (j = 0; j < Lengths[i]; j++) Path[j] = j % 100 == 0 ? L'\\' : L'a';
        memcpy(Path, L"C:\\", 3 * sizeof(WCHAR));
        memcpy(Path + j - 6, L"\\a.dll", sizeof(L"\\a.dll"));
        Reset();
        AddFile(Path);
        First = LoadOne(Path);
        Status = LdrQueryProcessModuleInformation(Modules, sizeof(Buffer), &Needed);
        HOST_CHECK_MSG(Status == (Lengths[i] <= 255 ? STATUS_SUCCESS : STATUS_BUFFER_OVERFLOW), "%u characters: %08x", Lengths[i], Status);
        HOST_CHECK(Modules->Modules[0].ImageBase == First);
        HOST_CHECK(LdrUnloadDll(First) == STATUS_SUCCESS);
        CheckNothingLeft(0);
    }
}

static NTSTATUS ByName(PCWSTR Base, PCWSTR Full, PVOID *Handle)
{
    UNICODE_STRING BaseName, FullName;

    RtlInitUnicodeString(&BaseName, Base);
    RtlInitUnicodeString(&FullName, Full);
    *Handle = BAD;
    return LdrGetDllHandleByName(Base ? &BaseName : NULL, Full ? &FullName : NULL, Handle);
}

static void TestHandleByName(void)
{
    PVOID Handle;

    LoadThree();
    HOST_CHECK(ByName(L"B.DLL", NULL, &Handle) == STATUS_SUCCESS && Handle == Second);
    HOST_CHECK(ByName(NULL, L"c:\\app\\b.dll", &Handle) == STATUS_SUCCESS && Handle == Second);
    HOST_CHECK(ByName(L"b.dll", L"C:\\App\\b.dll", &Handle) == STATUS_SUCCESS && Handle == Second);
    HOST_CHECK(EntryOf(Second)->DdagNode->LoadCount == 4);
    HOST_CHECK(ByName(L"a.dll", L"C:\\App\\b.dll", &Handle) == STATUS_DLL_NOT_FOUND);
    HOST_CHECK(ByName(L"b", NULL, &Handle) == STATUS_DLL_NOT_FOUND);
    HOST_CHECK(ByName(NULL, NULL, &Handle) == STATUS_INVALID_PARAMETER);

    /* The name of ntdll.dll means the system's */
    LdrpNtDllDataTableEntry = EntryOf(Third);
    LdrpNtDllDataTableEntry->BaseDllName = EntryOf(First)->BaseDllName;
    HOST_CHECK(ByName(L"a.dll", NULL, &Handle) == STATUS_SUCCESS && Handle == Third);
    HOST_CHECK(ByName(NULL, L"C:\\App\\a.dll", &Handle) == STATUS_SUCCESS && Handle == First);
    HOST_CHECK(LdrpLoaderLock.RecursionCount == 0);
}

static void TestFullName(void)
{
    static const WCHAR Expected[] = L"C:\\App\\b.dll";
    const USHORT Length = sizeof(Expected) - sizeof(WCHAR);
    WCHAR Buffer[64];
    UNICODE_STRING Name;

    LoadThree();
    RtlInitEmptyUnicodeString(&Name, Buffer, sizeof(Buffer));
    HOST_CHECK(LdrGetDllFullName(Second, &Name) == STATUS_SUCCESS && IsText(&Name, Expected) && Buffer[Length / sizeof(WCHAR)] == 0);
    Name.MaximumLength = Length + sizeof(WCHAR);
    HOST_CHECK(LdrGetDllFullName(Second, &Name) == STATUS_SUCCESS && IsText(&Name, Expected));
    Name.MaximumLength = 10;
    HOST_CHECK(LdrGetDllFullName(Second, &Name) == STATUS_BUFFER_TOO_SMALL && Name.Length == 10 && !memcmp(Buffer, Expected, 10));
    Name.MaximumLength = sizeof(Buffer);
    HOST_CHECK(LdrGetDllFullName(BAD, &Name) == STATUS_DLL_NOT_FOUND);
    HOST_CHECK(RAISED(LdrGetDllFullName(Second, NULL)) == STATUS_ACCESS_VIOLATION);

    /* No handle means the program */
    HOST_CHECK(LdrGetDllFullName(NULL, &Name) == STATUS_DLL_NOT_FOUND);
    World.Peb.ImageBaseAddress = Third;
    HOST_CHECK(LdrGetDllFullName(NULL, &Name) == STATUS_SUCCESS && IsText(&Name, L"C:\\App\\c.dll"));
    Name.Buffer = BAD;
    HOST_CHECK(RAISED(LdrGetDllFullName(Second, &Name)) == STATUS_ACCESS_VIOLATION);
    HOST_CHECK(LdrpModuleDatatableLock.Ptr == NULL);
}

static void TestLongFullName(void)
{
    static const ULONG Lengths[] = { 126, 127, 128, 129, 260, 1000 };
    WCHAR Path[1001], Buffer[1001];
    UNICODE_STRING Name;
    ULONG i, j;
    LONG Blocks;

    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    {
        for (j = 0; j < Lengths[i]; j++) Path[j] = j % 100 == 0 ? L'\\' : L'a';
        memcpy(Path, L"C:\\", 3 * sizeof(WCHAR));
        memcpy(Path + j - 6, L"\\a.dll", sizeof(L"\\a.dll"));
        Reset();
        AddFile(Path);
        First = LoadOne(Path);
        Blocks = World.Blocks;
        World.LockedAllocations = 0;
        RtlInitEmptyUnicodeString(&Name, Buffer, sizeof(Buffer));
        HOST_CHECK_MSG(LdrGetDllFullName(First, &Name) == STATUS_SUCCESS && IsText(&Name, Path), "%u characters", Lengths[i]);
        RtlEnterCriticalSection(&LdrpLoaderLock);
        HOST_CHECK(LdrGetDllFullName(First, &Name) == STATUS_SUCCESS && IsText(&Name, Path));
        RtlLeaveCriticalSection(&LdrpLoaderLock);
        HOST_CHECK(World.Blocks == Blocks && LdrpModuleDatatableLock.Ptr == NULL);
        HOST_CHECK_MSG(World.LockedAllocations == 0, "%u characters: %u allocations with the list locked", Lengths[i], World.LockedAllocations);
        HOST_CHECK(LdrUnloadDll(First) == STATUS_SUCCESS);
        CheckNothingLeft(0);
    }
}

static PDELAYLOAD_INFO Seen;
static DELAYLOAD_INFO SeenCopy;
static PVOID WINAPI DllHook(ULONG Reason, PDELAYLOAD_INFO Information)
{
    HOST_CHECK(Reason == DELAYLOAD_GPA_FAILURE);
    Seen = Information;
    SeenCopy = *Information;
    return (PVOID)0xD0;
}
static PCSTR SeenDll, SeenName;
static PVOID WINAPI SystemHook(PCSTR Dll, PCSTR Name)
{
    SeenDll = Dll;
    SeenName = Name;
    return (PVOID)0x50;
}

static void TestDelayedImports(void)
{
    PIMAGE_DELAYLOAD_DESCRIPTOR Descriptors;
    PIMAGE_THUNK_DATA Addresses, Names;
    PVOID *Handles, Function, Expected;
    PUCHAR Image;

    /* a.dll imports a name and an ordinal of b.dll, and one of a DLL that is not there */
    LoadThree();
    Image = First;
    Descriptors = (PVOID)(Image + 0x2000);
    Addresses = (PVOID)(Image + 0x2200);
    Names = (PVOID)(Image + 0x2300);
    Handles = (PVOID)(Image + 0x2400);
    strcpy((PSTR)Image + 0x2500, "b.dll");
    strcpy((PSTR)Image + 0x2510, "none.dll");
    strcpy((PSTR)Image + 0x2522, "Function");
    Descriptors[0].DllNameRVA = 0x2500;
    Descriptors[0].ModuleHandleRVA = 0x2400;
    Descriptors[0].ImportAddressTableRVA = 0x2200;
    Descriptors[0].ImportNameTableRVA = 0x2300;
    Descriptors[1] = Descriptors[0];
    Descriptors[1].DllNameRVA = 0x2510;
    Descriptors[1].ModuleHandleRVA = 0x2408;
    Addresses[0].u1.Function = Addresses[1].u1.Function = 0x1111;
    Names[0].u1.AddressOfData = 0x2520;
    Names[1].u1.Ordinal = IMAGE_ORDINAL_FLAG64 | 7;
    ((PIMAGE)Image)->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT] =
        (IMAGE_DATA_DIRECTORY){ 0x2000, 3 * sizeof(*Descriptors) };
    Expected = (PUCHAR)Second + 0x1020;

    HOST_CHECK(LdrResolveDelayLoadedAPI(Image, &Descriptors[0], NULL, NULL, &Addresses[0], 0) == Expected);
    HOST_CHECK(Addresses[0].u1.Function == (ULONG_PTR)Expected && Handles[0] == Second);
    HOST_CHECK(EntryOf(Second)->DdagNode->LoadCount == 2);
    HOST_CHECK(LdrResolveDelayLoadedAPI(Image, &Descriptors[0], NULL, NULL, &Addresses[1], 0) == Expected);
    HOST_CHECK(World.ExportOrdinal == (IMAGE_ORDINAL_FLAG64 | 7) && EntryOf(Second)->DdagNode->LoadCount == 2);

    /* The hooks have the last word */
    World.SnapStatus = STATUS_ENTRYPOINT_NOT_FOUND;
    HOST_CHECK(LdrResolveDelayLoadedAPI(Image, &Descriptors[0], NULL, NULL, &Addresses[0], 0) == NULL);
    HOST_CHECK(LdrResolveDelayLoadedAPI(Image, &Descriptors[0], DllHook, SystemHook, &Addresses[0], 0) == (PVOID)0xD0);
    HOST_CHECK(SeenCopy.Size == sizeof(SeenCopy) && SeenCopy.DelayloadDescriptor == &Descriptors[0]);
    HOST_CHECK(SeenCopy.ThunkAddress == &Addresses[0] && !strcmp(SeenCopy.TargetDllName, "b.dll"));
    HOST_CHECK(SeenCopy.TargetApiDescriptor.ImportDescribedByName && !strcmp(SeenCopy.TargetApiDescriptor.Description.Name, "Function"));
    HOST_CHECK(SeenCopy.TargetModuleBase == Second && SeenCopy.LastError == (ULONG)STATUS_ENTRYPOINT_NOT_FOUND);
    HOST_CHECK(LdrResolveDelayLoadedAPI(Image, &Descriptors[0], NULL, SystemHook, &Addresses[0], 0) == (PVOID)0x50);
    HOST_CHECK(!strcmp(SeenDll, "b.dll") && !strcmp(SeenName, "Function"));
    HOST_CHECK(LdrResolveDelayLoadedAPI(Image, &Descriptors[0], NULL, SystemHook, &Addresses[1], 0) == (PVOID)0x50);
    HOST_CHECK(SeenName == (PCSTR)7);
    World.SnapStatus = STATUS_SUCCESS;
    HOST_CHECK(LdrResolveDelayLoadedAPI(Image, &Descriptors[1], DllHook, NULL, &Addresses[0], 0) == (PVOID)0xD0);
    HOST_CHECK(!SeenCopy.TargetModuleBase && SeenCopy.LastError == (ULONG)STATUS_DLL_NOT_FOUND && !Handles[1]);

    /* All of a DLL */
    Addresses[0].u1.Function = Addresses[1].u1.Function = 0x1111;
    HOST_CHECK(LdrResolveDelayLoadsFromDll(Image, "B.dll", 1) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(LdrResolveDelayLoadsFromDll(Image, "c.dll", 0) == STATUS_DLL_NOT_FOUND);
    HOST_CHECK(LdrResolveDelayLoadsFromDll(Second, "b.dll", 0) == STATUS_DLL_NOT_FOUND);
    HOST_CHECK(LdrResolveDelayLoadsFromDll(Image, "B.dll", 0) == STATUS_SUCCESS);
    HOST_CHECK(Addresses[0].u1.Function == (ULONG_PTR)Expected && Addresses[1].u1.Function == (ULONG_PTR)Expected);
    HOST_CHECK(LdrResolveDelayLoadsFromDll(Image, "none.dll", 0) == STATUS_DELAY_LOAD_FAILED);

    /* The table ends with its size too */
    ((PIMAGE)Image)->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT].Size = sizeof(*Descriptors);
    HOST_CHECK(LdrResolveDelayLoadsFromDll(Image, "none.dll", 0) == STATUS_DLL_NOT_FOUND);
}

static ULONG Imports;
static BOOLEAN ImportFaults;
static VOID NTAPI CountImport(PVOID Context, PSTR Text)
{
    HOST_CHECK(Context == BAD && (!strcmp(Text, "one.dll") || !strcmp(Text, "two.dll")));
    Imports++;
    if (ImportFaults)
        *(volatile ULONG *)BAD = 0;
}

static ULONG SeenNames;

/* Does not read the name */
static VOID NTAPI SeeImport(PVOID Context, PSTR Name)
{
    SeenNames++;
}

static void TestChecksum(void)
{
    static const ULONG Outside[] = { IMAGE_SIZE, 0x3FFFF000, 0x80000000 };
    const HANDLE File = HANDLE_OF(FILE_HANDLES, 0), Trusted = (HANDLE)((ULONG_PTR)File | 1);
    PIMAGE_IMPORT_DESCRIPTOR Descriptors;
    IMAGE_DATA_DIRECTORY *Directory;
    PFAKE_FILE Entry;
    USHORT Characteristics = 77;
    PIMAGE Image;
    ULONG i;

    Reset();
    Entry = AddFile(L"C:\\App\\a.dll");
    Image = Entry->Image;
    World.FileSize = IMAGE_SIZE - 10;
    Directory = &Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    *Directory = (IMAGE_DATA_DIRECTORY){ 0x2000, 3 * sizeof(*Descriptors) };
    Descriptors = (PVOID)((PUCHAR)Image + 0x2000);
    Descriptors[0].Name = 0x2100;
    Descriptors[1].Name = 0x2110;
    strcpy((PSTR)Image + 0x2100, "one.dll");
    strcpy((PSTR)Image + 0x2110, "two.dll");

    HOST_CHECK(LdrVerifyImageMatchesChecksum(File, NULL, NULL, NULL) == STATUS_SUCCESS);
    SetCheckSum(Image);
    HOST_CHECK(LdrVerifyImageMatchesChecksum(File, NULL, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(LdrVerifyImageMatchesChecksum(File, CountImport, BAD, &Characteristics) == STATUS_SUCCESS);
    HOST_CHECK(Imports == 2 && Characteristics == Image->Nt.FileHeader.Characteristics);
    Image->Nt.OptionalHeader.CheckSum++;
    HOST_CHECK(LdrVerifyImageMatchesChecksum(File, CountImport, BAD, &Characteristics) == STATUS_IMAGE_CHECKSUM_MISMATCH && Imports == 2);

    /* The caller trusts the file */
    HOST_CHECK(LdrVerifyImageMatchesChecksum(Trusted, CountImport, BAD, &Characteristics) == STATUS_SUCCESS);
    HOST_CHECK(Imports == 4);
    Image->Nt.OptionalHeader.CheckSum = 0;
    *Directory = (IMAGE_DATA_DIRECTORY){ 0, 0 };
    HOST_CHECK(LdrVerifyImageMatchesChecksum(File, CountImport, BAD, &Characteristics) == STATUS_SUCCESS && Imports == 4);
    *Directory = (IMAGE_DATA_DIRECTORY){ 0x2000, 3 * sizeof(*Descriptors) };

    /* What fails on the way */
    ImportFaults = TRUE;
    HOST_CHECK(LdrVerifyImageMatchesChecksum(File, CountImport, BAD, &Characteristics) == STATUS_IMAGE_CHECKSUM_MISMATCH);
    ImportFaults = FALSE;
    Entry->QueryStatus = STATUS_ACCESS_DENIED;
    HOST_CHECK(LdrVerifyImageMatchesChecksum(File, NULL, NULL, NULL) == STATUS_ACCESS_DENIED);
    Entry->QueryStatus = STATUS_SUCCESS;
    Entry->SectionStatus = STATUS_SHARING_VIOLATION;
    HOST_CHECK(LdrVerifyImageMatchesChecksum(File, NULL, NULL, NULL) == STATUS_SHARING_VIOLATION);
    Entry->SectionStatus = STATUS_SUCCESS;
    CheckNothingLeft(0);

    /* The characteristics alone, and a file that is no image */
    Characteristics = 77;
    HOST_CHECK(LdrVerifyImageMatchesChecksum(File, NULL, NULL, &Characteristics) == STATUS_SUCCESS);
    HOST_CHECK(Characteristics == Image->Nt.FileHeader.Characteristics);
    Image->Dos.e_magic = 0;
    HOST_CHECK(!NT_SUCCESS(LdrVerifyImageMatchesChecksum(Trusted, CountImport, BAD, &Characteristics)));
    Image->Dos.e_magic = IMAGE_DOS_SIGNATURE;

    /* A table without an end stops with the file */
    Imports = 0;
    *Directory = (IMAGE_DATA_DIRECTORY){ IMAGE_SIZE - 10 * sizeof(*Descriptors), 0x1000 };
    Descriptors = (PVOID)((PUCHAR)Image + IMAGE_SIZE - 10 * sizeof(*Descriptors));
    for (i = 0; i < 10; i++) Descriptors[i].Name = 0x2100;
    HOST_CHECK(LdrVerifyImageMatchesChecksum(File, CountImport, BAD, &Characteristics) == STATUS_IMAGE_CHECKSUM_MISMATCH);
    HOST_CHECK(Imports == 10);

    /* A name outside the file is not given to the caller */
    for (i = 0; i < RTL_NUMBER_OF(Outside); i++)
    {
        SeenNames = 0;
        Descriptors[1].Name = Outside[i];
        HOST_CHECK(LdrVerifyImageMatchesChecksum(File, SeeImport, BAD, &Characteristics) == STATUS_IMAGE_CHECKSUM_MISMATCH);
        HOST_CHECK_MSG(SeenNames == 1, "name at %x: %u names given", Outside[i], SeenNames);
    }
    CheckNothingLeft(0);
}

static NTSTATUS NTAPI Prober(PVOID Base, PCWSTR Name, PVOID *Context)
{
    return STATUS_NOT_IMPLEMENTED;
}

static NTSTATUS NTAPI CreateContext(PACTIVATION_CONTEXT Context, LANGID Language, PACTIVATION_CONTEXT *Result)
{
    return STATUS_NOT_IMPLEMENTED;
}

static VOID NTAPI ReleaseContext(PACTIVATION_CONTEXT Context) { }

static void TestSettings(void)
{
    static const USHORT Offset = 0x100;

    Reset();
    LdrSetDllManifestProber(Prober, CreateContext, ReleaseContext);
    HOST_CHECK(LdrpManifestProberRoutine == Prober);
    HOST_CHECK(LdrpCreateActCtxLanguageW == CreateContext);
    HOST_CHECK(LdrpReleaseActCtxW == ReleaseContext);
    LdrSetDllManifestProber(NULL, NULL, NULL);
    HOST_CHECK(!LdrpManifestProberRoutine);
    HOST_CHECK(!LdrpCreateActCtxLanguageW);
    HOST_CHECK(!LdrpReleaseActCtxW);
    HOST_CHECK(LdrSetAppCompatDllRedirectionCallback(0, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(LdrUnloadAlternateResourceModule(BAD));
    HOST_CHECK(LdrFlushAlternateResourceModules());
    ExpectEvents("resources", "a f ");
    HOST_CHECK(LdrProcessRelocationBlock(0x10000, 5, (PUSHORT)&Offset, -0x20) == (PVOID)(ULONG_PTR)(0x10000 + 5 + 0x100 - 0x20));
}

int main(void)
{
    RUN(TestLock);
    RUN(TestUnload);
    RUN(TestUnloadInNotification);
    RUN(TestUnloadStates);
    RUN(TestReferences);
    RUN(TestAddresses);
    RUN(TestEnumerate);
    RUN(TestQuery);
    RUN(TestQueryLongPath);
    RUN(TestHandleByName);
    RUN(TestFullName);
    RUN(TestLongFullName);
    RUN(TestDelayedImports);
    RUN(TestChecksum);
    RUN(TestSettings);
    return HOST_CHECK_DONE();
}
