/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shim engine of the application compatibility library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/appcompat/apphelp/shimeng.c"
#include <pseh/pseh2.h>
#include <sys/mman.h>
#include "hostcheck.h"

#define PAGE 4096
#define SYSTEM L"C:\\Windows\\system32\\"

typedef struct _NODE
{
    TAGID Parent;
    TAG Tag;
    PCWSTR Text;
    QWORD Value;
} NODE;

typedef struct _TEST_IMAGE
{
    IMAGE_IMPORT_DESCRIPTOR Imports[2];
    IMAGE_THUNK_DATA Names[3];
    DECLSPEC_ALIGN(256) IMAGE_THUNK_DATA AlignedNames[3];
    IMAGE_THUNK_DATA Addresses[3];
    CHAR Library[16];
    struct
    {
        WORD Hint;
        CHAR Name[16];
    } Function;
} TEST_IMAGE, *PTEST_IMAGE;

enum { APP, NTDLL, KERNEL32, TARGET, OTHER, INCLUDED, SYSTEM_DLL, SHIM_DLL, LATE, MODULES };

VOID HostUseProcessorBlock(PVOID Pcr);

HMODULE g_hInstance = (HMODULE)(ULONG_PTR)0x1000;

static const PCWSTR ModulePaths[MODULES] =
{
    L"C:\\app\\app.exe", SYSTEM L"ntdll.dll", SYSTEM L"kernel32.dll", L"C:\\app\\target.dll", L"C:\\app\\other.dll",
    SYSTEM L"included.dll", SYSTEM L"system.dll", L"C:\\Windows\\AppPatch\\AcTest.dll", L"C:\\app\\latest.dll"
};

static NODE Nodes[40];
static TAGID NodeCount;
static TAGID ShimNode;
static TAGID FlagNode;
static PWSTR DatabaseText;
static SIZE_T DatabaseTextUsed;
static TEST_IMAGE Images[MODULES];
static LDR_DATA_TABLE_ENTRY Entries[MODULES];
static PEB_LDR_DATA LoaderData;
static RTL_USER_PROCESS_PARAMETERS Parameters;
static PEB Peb;
static TEB Teb;
static HOOKAPI Hooks[2][2];
static LONG Allocations;
static LONG AllocationsUntilFailure;
static BOOL AllocationFailed;
static LONG DatabasesOpen;
static LONG Notifications;
static LONG LoaderConnections;
static BOOL ShimDllMissing;
static CHAR CommandLines[2][16];
static PVOID CallerModule;

static VOID Original(VOID) { }
static VOID First(VOID) { }
static VOID Second(VOID) { }
static VOID KernelOriginal(VOID) { }
static VOID KernelFirst(VOID) { }
static VOID KernelSecond(VOID) { }
static FARPROC WINAPI KernelGetProcAddress(HINSTANCE Module, LPCSTR Name) { return !strcmp(Name, "Sleep") ? (FARPROC)KernelOriginal : (FARPROC)Original; }

static PVOID Allocate(SIZE_T Size)
{
    if (AllocationsUntilFailure && !--AllocationsUntilFailure)
    {
        AllocationFailed = TRUE;
        return NULL;
    }
    ++Allocations;
    return calloc(1, Size);
}

static VOID Release(PVOID Block)
{
    if (Block)
        --Allocations;
    free(Block);
}

LPVOID SdbpAlloc(SIZE_T size) { return Allocate(size); }
VOID SdbpFree(LPVOID mem) { Release(mem); }
DWORD SdbpStrlen(PCWSTR string) { return (DWORD)wcslen(string); }
DWORD SdbpStrsize(PCWSTR string) { return (SdbpStrlen(string) + 1) * sizeof(WCHAR); }

PWSTR SdbpStrDup(LPCWSTR string)
{
    PWSTR Copy = Allocate(SdbpStrsize(string));

    if (Copy)
        wcscpy(Copy, string);
    return Copy;
}

BOOLEAN NTAPI RtlCreateUnicodeString(PUNICODE_STRING Destination, PCWSTR Source)
{
    PWSTR Copy = SdbpStrDup(Source);

    if (Copy)
        RtlInitUnicodeString(Destination, Copy);
    return Copy != NULL;
}

BOOLEAN NTAPI RtlCreateUnicodeStringFromAsciiz(PUNICODE_STRING Destination, PCSZ Source)
{
    WCHAR Text[64] = { 0 };

    for (SIZE_T i = 0; Source[i]; ++i)
        Text[i] = Source[i];
    return RtlCreateUnicodeString(Destination, Text);
}

VOID NTAPI RtlFreeUnicodeString(PUNICODE_STRING String)
{
    Release(String->Buffer);
    RtlZeroMemory(String, sizeof(*String));
}

NTSTATUS NTAPI RtlUnicodeStringToAnsiString(PANSI_STRING Destination, PCUNICODE_STRING Source, BOOLEAN AllocateIt)
{
    USHORT Length = Source->Length / sizeof(WCHAR);

    if (AllocateIt)
        Destination->Buffer = Allocate(Length + 1);
    if (!Destination->Buffer)
        return STATUS_NO_MEMORY;
    for (USHORT i = 0; i < Length; ++i)
        Destination->Buffer[i] = (CHAR)Source->Buffer[i];
    Destination->Length = Length;
    Destination->MaximumLength = Length + 1;
    return STATUS_SUCCESS;
}

VOID NTAPI RtlFreeAnsiString(PANSI_STRING String)
{
    Release(String->Buffer);
    RtlZeroMemory(String, sizeof(*String));
}

NTSTATUS NTAPI RtlFindCharInUnicodeString(ULONG Flags, PCUNICODE_STRING Text, PCUNICODE_STRING Set, PUSHORT Position)
{
    for (USHORT i = Text->Length / sizeof(WCHAR); i--;)
        for (USHORT j = 0; j < Set->Length / sizeof(WCHAR); ++j)
            if (Text->Buffer[i] == Set->Buffer[j])
            {
                *Position = i * sizeof(WCHAR);
                return STATUS_SUCCESS;
            }
    return STATUS_NOT_FOUND;
}

NTSTATUS NTAPI RtlQueryEnvironmentVariable_U(PWSTR Environment, PCUNICODE_STRING Name, PUNICODE_STRING Value) { return STATUS_VARIABLE_NOT_FOUND; }
NTSTATUS NTAPI RtlSetEnvironmentVariable(PWSTR *Environment, PUNICODE_STRING Name, PUNICODE_STRING Value) { return STATUS_SUCCESS; }

PVOID NTAPI RtlPcToFileHeader(PVOID Address, PVOID *Base) { return *Base = CallerModule; }

PVOID NTAPI RtlImageDirectoryEntryToData(PVOID Base, BOOLEAN Mapped, USHORT Directory, PULONG Size)
{
    PTEST_IMAGE Image = Base;

    *Size = sizeof(Image->Imports);
    return Directory == IMAGE_DIRECTORY_ENTRY_IMPORT && Image->Imports[0].Name ? Image->Imports : NULL;
}

NTSTATUS NTAPI NtProtectVirtualMemory(HANDLE Process, PVOID *Base, PSIZE_T Size, ULONG Protection, PULONG Old)
{
    *Old = PAGE_READWRITE;
    return STATUS_SUCCESS;
}

static BOOL IsLinked(ULONG Module) { return Entries[Module].InLoadOrderLinks.Flink != NULL; }

NTSTATUS NTAPI LdrGetDllHandle(PWSTR Path, PULONG Characteristics, PUNICODE_STRING Name, PVOID *Base)
{
    for (ULONG i = 0; i < MODULES; ++i)
    {
        if (IsLinked(i) &&
            (RtlEqualUnicodeString(Name, &Entries[i].BaseDllName, TRUE) || RtlEqualUnicodeString(Name, &Entries[i].FullDllName, TRUE)))
        {
            *Base = Entries[i].DllBase;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_DLL_NOT_FOUND;
}

static VOID Link(ULONG Module)
{
    InsertTailList(&LoaderData.InLoadOrderModuleList, &Entries[Module].InLoadOrderLinks);
    InsertTailList(&LoaderData.InMemoryOrderModuleList, &Entries[Module].InMemoryOrderLinks);
    if (Module != APP)
        InsertTailList(&LoaderData.InInitializationOrderModuleList, &Entries[Module].InInitializationOrderLinks);
}

NTSTATUS NTAPI LdrLoadDll(PWSTR Path, PULONG Characteristics, PUNICODE_STRING Name, PVOID *Base)
{
    if (ShimDllMissing || !RtlEqualUnicodeString(Name, &Entries[SHIM_DLL].FullDllName, TRUE))
        return STATUS_DLL_NOT_FOUND;
    Link(SHIM_DLL);
    *Base = Entries[SHIM_DLL].DllBase;
    return STATUS_SUCCESS;
}

static PHOOKAPIEX WINAPI TestGetHookAPIs(LPCSTR CommandLine, LPCWSTR ShimName, PDWORD Count)
{
    ULONG Shim = ShimName[0] == L'S';

    StringCbCopyA(CommandLines[Shim], sizeof(CommandLines[Shim]), CommandLine);
    *Count = _countof(Hooks[Shim]);
    return (PHOOKAPIEX)Hooks[Shim];
}

static BOOL WINAPI TestNotifyShims(DWORD Reason, PVOID Argument)
{
    ++Notifications;
    return TRUE;
}

NTSTATUS NTAPI LdrGetProcedureAddress(PVOID Base, PANSI_STRING Name, ULONG Ordinal, PVOID *Address)
{
    *Address = NULL;
    if (!Name)
        *Address = Base == &Images[TARGET] ? (PVOID)Original : NULL;
    else if (Base == &Images[SHIM_DLL])
        *Address = !strcmp(Name->Buffer, "GetHookAPIs") ? (PVOID)TestGetHookAPIs : (PVOID)TestNotifyShims;
    else if (Base == &Images[TARGET] && !strcmp(Name->Buffer, "Hooked"))
        *Address = (PVOID)Original;
    else if (Base == &Images[KERNEL32] && !strcmp(Name->Buffer, "GetProcAddress"))
        *Address = (PVOID)KernelGetProcAddress;
    else if (Base == &Images[KERNEL32] && !strcmp(Name->Buffer, "Sleep"))
        *Address = (PVOID)KernelOriginal;
    return *Address ? STATUS_SUCCESS : STATUS_PROCEDURE_NOT_FOUND;
}

BOOLEAN NTAPI LdrInitShimEngineDynamic(PVOID BaseAddress)
{
    ++LoaderConnections;
    return TRUE;
}

HRESULT WINAPI SdbGetAppPatchDir(HSDB db, LPWSTR path, DWORD size) { return StringCchCopyW(path, size, L"C:\\Windows\\AppPatch"); }

HSDB WINAPI SdbInitDatabase(DWORD flags, LPCWSTR path)
{
    ++DatabasesOpen;
    return (HSDB)Nodes;
}

void WINAPI SdbReleaseDatabase(HSDB hsdb)
{
    --DatabasesOpen;
    mprotect(DatabaseText, PAGE, PROT_NONE);
}

BOOL WINAPI SdbUnpackAppCompatData(HSDB hsdb, LPCWSTR pszImageName, PVOID pData, PSDBQUERYRESULT pQueryResult)
{
    for (TAGID i = 1; i <= NodeCount; ++i)
        if (Nodes[i].Tag == TAG_EXE)
            pQueryResult->atrExes[pQueryResult->dwExeCount++] = i;
    return TRUE;
}

BOOL WINAPI SdbTagRefToTagID(HSDB hsdb, TAGREF trWhich, PDB *ppdb, TAGID *ptiWhich)
{
    *ppdb = (PDB)Nodes;
    *ptiWhich = trWhich;
    return TRUE;
}

BOOL WINAPI SdbTagIDToTagRef(HSDB hsdb, PDB pdb, TAGID tiWhich, TAGREF *ptrWhich)
{
    *ptrWhich = tiWhich;
    return TRUE;
}

static TAGID Next(TAGID Parent, TAGID Previous, TAG Tag)
{
    for (TAGID i = Previous + 1; i <= NodeCount; ++i)
        if (Nodes[i].Parent == Parent && Nodes[i].Tag == Tag)
            return i;
    return TAGID_NULL;
}

TAGID WINAPI SdbFindFirstTag(PDB pdb, TAGID parent, TAG tag) { return Next(parent, 0, tag); }
TAGID WINAPI SdbFindNextTag(PDB pdb, TAGID parent, TAGID prev_child) { return Next(parent, prev_child, Nodes[prev_child].Tag); }
LPWSTR WINAPI SdbGetStringTagPtr(PDB pdb, TAGID tagid) { return tagid ? (LPWSTR)Nodes[tagid].Text : NULL; }
DWORD WINAPI SdbReadDWORDTag(PDB pdb, TAGID tagid, DWORD ret) { return (DWORD)Nodes[tagid].Value; }
QWORD WINAPI SdbReadQWORDTag(PDB pdb, TAGID tagid, QWORD ret) { return Nodes[tagid].Value; }

static TAGID Add(TAGID Parent, TAG Tag, PCWSTR Text, QWORD Value)
{
    Nodes[++NodeCount] = (NODE){ Parent, Tag, NULL, Value };
    if (Text)
    {
        Nodes[NodeCount].Text = wcscpy(DatabaseText + DatabaseTextUsed, Text);
        DatabaseTextUsed += wcslen(Text) + 1;
    }
    return NodeCount;
}

static VOID AddInExclude(TAGID Parent, PCWSTR Module, BOOL Include)
{
    TAGID Entry = Add(Parent, TAG_INEXCLUD, NULL, 0);

    Add(Entry, TAG_MODULE, Module, 0);
    if (Include)
        Add(Entry, TAG_INCLUDE, NULL, 0);
}

static VOID AddShimRef(TAGID Parent, PCWSTR Name, PCWSTR CommandLine)
{
    TAGID Entry = Add(Parent, TAG_SHIM_REF, NULL, 0);

    Add(Entry, TAG_NAME, Name, 0);
    Add(Entry, TAG_SHIM_TAGID, NULL, ShimNode);
    if (CommandLine)
        Add(Entry, TAG_COMMAND_LINE, CommandLine, 0);
}

static VOID BuildDatabase(VOID)
{
    TAGID Root, Library, Exe;

    mprotect(DatabaseText, PAGE, PROT_READ | PROT_WRITE);
    DatabaseTextUsed = 0;
    NodeCount = 0;
    Root = Add(0, TAG_DATABASE, NULL, 0);
    Library = Add(Root, TAG_LIBRARY, NULL, 0);
    AddInExclude(Library, L"other.dll", FALSE);
    AddInExclude(Library, L"unused.dll", FALSE);
    ShimNode = Add(Library, TAG_SHIM, NULL, 0);
    Add(ShimNode, TAG_DLLFILE, L"AcTest.dll", 0);
    AddInExclude(ShimNode, L"included.dll", TRUE);
    AddInExclude(ShimNode, L"unused.dll", TRUE);
    FlagNode = Add(Library, TAG_FLAG, NULL, 0);
    Add(FlagNode, TAG_FLAG_MASK_KERNEL, NULL, 0x40);
    Exe = Add(Root, TAG_EXE, NULL, 0);
    Add(Exe, TAG_NAME, L"app.exe", 0);
    AddShimRef(Exe, L"FirstShim", L"argument");
    AddShimRef(Exe, L"SecondShim", NULL);
    Add(Add(Exe, TAG_FLAG_REF, NULL, 0), TAG_FLAG_TAGID, NULL, FlagNode);
}

static VOID BuildImage(PTEST_IMAGE Image)
{
    RtlZeroMemory(Image, sizeof(*Image));
    Image->Imports[0].Name = FIELD_OFFSET(TEST_IMAGE, Library);
    Image->Imports[0].OriginalFirstThunk = FIELD_OFFSET(TEST_IMAGE, Names);
    Image->Imports[0].FirstThunk = FIELD_OFFSET(TEST_IMAGE, Addresses);
    Image->Names[0].u1.AddressOfData = FIELD_OFFSET(TEST_IMAGE, Function);
    Image->Addresses[0].u1.Function = (ULONG_PTR)Original;
    strcpy(Image->Library, "target.dll");
    strcpy(Image->Function.Name, "Hooked");
}

static VOID Start(VOID)
{
    RtlZeroMemory(Entries, sizeof(Entries));
    InitializeListHead(&LoaderData.InLoadOrderModuleList);
    InitializeListHead(&LoaderData.InMemoryOrderModuleList);
    InitializeListHead(&LoaderData.InInitializationOrderModuleList);
    for (ULONG i = 0; i < MODULES; ++i)
    {
        BuildImage(&Images[i]);
        Entries[i].DllBase = &Images[i];
        RtlInitUnicodeString(&Entries[i].FullDllName, ModulePaths[i]);
        RtlInitUnicodeString(&Entries[i].BaseDllName, wcsrchr(ModulePaths[i], L'\\') + 1);
        if (i != SHIM_DLL && i != LATE)
            Link(i);
    }
    Entries[KERNEL32].Flags = LDRP_ENTRY_PROCESSED;

    RtlZeroMemory(&Peb, sizeof(Peb));
    Peb.Ldr = &LoaderData;
    Peb.ImageBaseAddress = &Images[APP];
    Peb.ProcessParameters = &Parameters;

    RtlZeroMemory(&g_pShimInfo, sizeof(g_pShimInfo));
    RtlZeroMemory(&g_pHookArray, sizeof(g_pHookArray));
    RtlZeroMemory(&g_InExclude, sizeof(g_InExclude));
    RtlZeroMemory(&g_SuppressedEntries, sizeof(g_SuppressedEntries));
    RtlZeroMemory(&g_LoadingShimDll, sizeof(g_LoadingShimDll));
    g_bShimEngInitialized = FALSE;
    g_IntHookEx[0].OriginalFunction = NULL;
    g_IntHookEx[0].ApiLink = NULL;

    RtlZeroMemory(Hooks, sizeof(Hooks));
    Hooks[0][0] = (HOOKAPI){ "target.dll", "Hooked", (PVOID)First };
    Hooks[0][1] = (HOOKAPI){ "kernel32.dll", "Sleep", (PVOID)KernelFirst };
    Hooks[1][0] = (HOOKAPI){ "target.dll", "Hooked", (PVOID)Second };
    Hooks[1][1] = (HOOKAPI){ "kernel32.dll", "Sleep", (PVOID)KernelSecond };
    RtlZeroMemory(CommandLines, sizeof(CommandLines));

    BuildDatabase();
    DatabasesOpen = 0;
    Notifications = 0;
    LoaderConnections = 0;
    ShimDllMissing = FALSE;
    CallerModule = &Images[APP];
}

static BOOL Install(LONG Failure)
{
    UNICODE_STRING Path;
    volatile BOOL Fault = FALSE;

    RtlInitUnicodeString(&Path, ModulePaths[APP]);
    AllocationFailed = FALSE;
    AllocationsUntilFailure = Failure;
    _SEH2_TRY
    {
        SE_InstallBeforeInit(&Path, NULL);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Fault = TRUE;
    }
    _SEH2_END;
    AllocationsUntilFailure = 0;
    return !Fault;
}

static BOOL LoadLate(VOID)
{
    volatile BOOL Fault = FALSE;

    Link(LATE);
    _SEH2_TRY
    {
        SE_DllLoaded(&Entries[LATE]);
        SE_InstallAfterInit(NULL, NULL);
        SE_DllUnloaded(&Entries[LATE]);
        SE_ProcessDying();
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Fault = TRUE;
    }
    _SEH2_END;
    return !Fault;
}

static PVOID Import(ULONG Module) { return (PVOID)Images[Module].Addresses[0].u1.Function; }

static FARPROC GetAddress(ULONG Module, LPCSTR Name)
{
    CallerModule = &Images[APP];
    return g_IntHookEx[0].OriginalFunction ? StubGetProcAddress((HINSTANCE)&Images[Module], Name) : KernelGetProcAddress(NULL, Name);
}

static BOOL IsHooked(VOID)
{
    return Import(APP) == (PVOID)First && Import(INCLUDED) == (PVOID)First &&
           Hooks[0][0].OriginalFunction == (PVOID)Second && Hooks[1][0].OriginalFunction == (PVOID)Original &&
           GetAddress(KERNEL32, "Sleep") == (FARPROC)KernelFirst &&
           Hooks[0][1].OriginalFunction == (PVOID)KernelSecond && Hooks[1][1].OriginalFunction == (PVOID)KernelOriginal;
}

static BOOL IsHookedBy(ULONG Shim, PVOID Replacement, PVOID KernelReplacement)
{
    return Import(APP) == Replacement && Import(INCLUDED) == Replacement &&
           GetAddress(TARGET, "Hooked") == (FARPROC)Replacement &&
           GetAddress(KERNEL32, "Sleep") == (FARPROC)KernelReplacement &&
           Hooks[Shim][0].OriginalFunction == (PVOID)Original && Hooks[Shim][1].OriginalFunction == (PVOID)KernelOriginal;
}

static BOOL IsUntouched(VOID)
{
    for (ULONG i = 0; i < MODULES; ++i)
        if (Import(i) != (PVOID)Original)
            return FALSE;
    return TRUE;
}

static BOOL IsConsistent(VOID)
{
    return IsHooked() || IsHookedBy(0, (PVOID)First, (PVOID)KernelFirst) || IsHookedBy(1, (PVOID)Second, (PVOID)KernelSecond) ||
           (IsUntouched() && !g_IntHookEx[0].OriginalFunction) ||
           (IsUntouched() && GetAddress(TARGET, "Hooked") == (FARPROC)Original && GetAddress(KERNEL32, "Sleep") == (FARPROC)KernelOriginal);
}

static BOOL EntriesRestored(VOID)
{
    for (ULONG i = 0; i < MODULES; ++i)
        if (!!(Entries[i].Flags & LDRP_ENTRY_PROCESSED) != (i == KERNEL32))
            return FALSE;
    return TRUE;
}

static VOID TestInstall(VOID)
{
    Start();
    HOST_CHECK(Install(0));
    HOST_CHECK(IsHooked());
    HOST_CHECK(Import(OTHER) == (PVOID)Original);
    HOST_CHECK(Import(SYSTEM_DLL) == (PVOID)Original);
    HOST_CHECK(Import(SHIM_DLL) == (PVOID)Original);
    HOST_CHECK(EntriesRestored());
    HOST_CHECK(DatabasesOpen == 0);
    HOST_CHECK(g_bShimEngInitialized);
    HOST_CHECK(Peb.AppCompatFlags.QuadPart == 0x40);
    HOST_CHECK_MSG(!strcmp(CommandLines[0], "argument") && !CommandLines[1][0], "'%s' '%s'", CommandLines[0], CommandLines[1]);
    HOST_CHECK(SE_IsShimDll(&Images[SHIM_DLL]) && !SE_IsShimDll(&Images[APP]));

    HOST_CHECK(StubGetProcAddress((HINSTANCE)&Images[TARGET], "Hooked") == (FARPROC)First);
    HOST_CHECK(StubGetProcAddress((HINSTANCE)&Images[TARGET], "Else") == (FARPROC)Original);
    CallerModule = &Images[SHIM_DLL];
    HOST_CHECK(StubGetProcAddress((HINSTANCE)&Images[TARGET], "Hooked") == (FARPROC)Original);

    HOST_CHECK(LoadLate());
    HOST_CHECK(Import(LATE) == (PVOID)First);
    HOST_CHECK_MSG(Notifications == 4, "%d notifications", Notifications);
}

static VOID TestMissingShimDll(VOID)
{
    Start();
    ShimDllMissing = TRUE;
    HOST_CHECK(Install(0));
    HOST_CHECK(IsUntouched());
    HOST_CHECK(EntriesRestored());
    HOST_CHECK_MSG(LoadLate(), "memory fault after a shim library could not be loaded");
    HOST_CHECK(Notifications == 0);
}

static VOID TestImportTables(VOID)
{
    Start();
    Images[APP].Imports[0].OriginalFirstThunk = FIELD_OFFSET(TEST_IMAGE, AlignedNames);
    Images[APP].AlignedNames[0] = Images[APP].Names[0];
    Images[INCLUDED].Imports[0].OriginalFirstThunk = 0;
    HOST_CHECK(Install(0));
    HOST_CHECK_MSG(Import(APP) == (PVOID)First, "name table at offset 0x%x", (UINT)FIELD_OFFSET(TEST_IMAGE, AlignedNames));
    HOST_CHECK_MSG(Import(INCLUDED) == (PVOID)First, "no name table");

    Start();
    Images[APP].Names[0].u1.Ordinal = IMAGE_ORDINAL_FLAG | 7;
    Hooks[0][0].FunctionName = Hooks[1][0].FunctionName = (PCSTR)7;
    HOST_CHECK(Install(0));
    HOST_CHECK_MSG(Import(APP) == (PVOID)First, "import by ordinal");

    Start();
    Hooks[0][0].FunctionName = Hooks[1][0].FunctionName = (PCSTR)(ULONG_PTR)FIELD_OFFSET(TEST_IMAGE, Function);
    HOST_CHECK(Install(0));
    HOST_CHECK_MSG(Import(APP) == (PVOID)Original, "import by name taken for an ordinal");
}

static VOID TestReload(VOID)
{
    Start();
    Hooks[0][0].LibraryName = "latest.dll";
    Hooks[1][0].LibraryName = "latest.dll";
    HOST_CHECK(Install(0));
    HOST_CHECK(GetAddress(LATE, "Hooked") == (FARPROC)Original);
    HOST_CHECK(LoadLate());
    HOST_CHECK_MSG(GetAddress(LATE, "Hooked") == (FARPROC)Original, "unloaded library still hooked");
    RemoveEntryList(&Entries[LATE].InLoadOrderLinks);
    RemoveEntryList(&Entries[LATE].InMemoryOrderLinks);
    RemoveEntryList(&Entries[LATE].InInitializationOrderLinks);
    Link(LATE);
    SE_DllLoaded(&Entries[LATE]);
    HOST_CHECK_MSG(GetAddress(LATE, "Hooked") == (FARPROC)First, "library loaded again is not hooked");
}

static VOID TestInstallWithoutMemory(VOID)
{
    LONG Failure;

    for (Failure = 1; ; ++Failure)
    {
        BOOL Done;

        Start();
        Done = Install(Failure);
        if (!AllocationFailed)
            break;
        HOST_CHECK_MSG(Done, "allocation %d: memory fault", Failure);
        if (!Done)
            continue;
        HOST_CHECK_MSG(DatabasesOpen == 0, "allocation %d: database open", Failure);
        HOST_CHECK_MSG(EntriesRestored(), "allocation %d: library left out of the initialization", Failure);
        HOST_CHECK_MSG(IsConsistent(), "allocation %d: shim installed in part", Failure);
        HOST_CHECK_MSG(Import(SYSTEM_DLL) == (PVOID)Original, "allocation %d: system library hooked", Failure);
        HOST_CHECK_MSG(LoadLate(), "allocation %d: memory fault later", Failure);
        HOST_CHECK_MSG(Import(LATE) == Import(APP), "allocation %d: later library hooked in another way", Failure);
    }
    HOST_CHECK_MSG(Failure > 10, "%d allocations", Failure - 1);
}

static VOID TestDynamic(VOID)
{
    SDBQUERYRESULT Result = { { 0 } };
    LONG Failure;

    Start();
    SdbUnpackAppCompatData((HSDB)Nodes, NULL, NULL, &Result);
    HOST_CHECK(SE_DynamicShim(ModulePaths[APP], (HSDB)Nodes, &Result, NULL, NULL));
    HOST_CHECK(IsHooked());
    HOST_CHECK(LoaderConnections == 1);
    HOST_CHECK(EntriesRestored());
    HOST_CHECK(SE_DynamicShim(ModulePaths[APP], (HSDB)Nodes, &Result, NULL, NULL));
    HOST_CHECK(LoaderConnections == 1);

    for (Failure = 1; ; ++Failure)
    {
        volatile BOOL Fault = FALSE;
        volatile BOOL Shimmed = FALSE;

        Start();
        AllocationFailed = FALSE;
        AllocationsUntilFailure = Failure;
        _SEH2_TRY
        {
            Shimmed = SE_DynamicShim(ModulePaths[APP], (HSDB)Nodes, &Result, NULL, NULL);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Fault = TRUE;
        }
        _SEH2_END;
        AllocationsUntilFailure = 0;
        if (!AllocationFailed)
            break;
        HOST_CHECK_MSG(!Fault, "dynamic, allocation %d: memory fault", Failure);
        if (Fault)
            continue;
        HOST_CHECK_MSG(IsConsistent(), "dynamic, allocation %d: shim installed in part", Failure);
        HOST_CHECK_MSG(LoaderConnections == Shimmed, "dynamic, allocation %d: %d connections, result %d", Failure, LoaderConnections, Shimmed);
        if (!Shimmed)
        {
            HOST_CHECK_MSG(IsUntouched(), "dynamic, allocation %d: hooks installed", Failure);
            HOST_CHECK_MSG(SE_DynamicShim(ModulePaths[APP], (HSDB)Nodes, &Result, NULL, NULL) && IsHooked(),
                           "dynamic, allocation %d: second try", Failure);
        }
    }
}

int main(void)
{
    Teb.NtTib.Self = &Teb.NtTib;
    Teb.ProcessEnvironmentBlock = &Peb;
    HostUseProcessorBlock(&Teb);
    wcscpy((PWSTR)SharedUserData->NtSystemRoot, L"C:\\Windows");
    DatabaseText = mmap(NULL, PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    g_ShimEngDebugLevel = 0;

    TestInstall();
    TestMissingShimDll();
    TestImportTables();
    TestInstallWithoutMemory();
    TestDynamic();
    TestReload();
    return HOST_CHECK_DONE();
}
