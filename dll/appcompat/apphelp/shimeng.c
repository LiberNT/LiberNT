/*
 * PROJECT:     ReactOS Application compatibility module
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shim engine core
 * COPYRIGHT:   Copyright 2015-2019 Mark Jansen (mark.jansen@reactos.org)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <ntndk.h>
#define IN_APPHELP
#include "shimlib.h"
#include <stdlib.h>
#include <strsafe.h>
#define APPHELP_NOSDBPAPI
#include "apphelp.h"
#include "shimeng.h"

#define ARRAY_GROWTH            5
#define MAX_LAYER_LENGTH        256
#define MAX_LIBRARY_NAME        512
#define MAX_ORDINAL_NAME        10
#define DEBUG_LEVEL_UNKNOWN     0xffffffff

typedef FARPROC (WINAPI *GETPROCADDRESSPROC)(HINSTANCE, LPCSTR);

FARPROC WINAPI StubGetProcAddress(HINSTANCE hModule, LPCSTR lpProcName);
BOOL WINAPI SE_IsShimDll(PVOID BaseAddress);
BOOLEAN NTAPI LdrInitShimEngineDynamic(IN PVOID BaseAddress);

extern HMODULE g_hInstance;

ULONG g_ShimEngDebugLevel = DEBUG_LEVEL_UNKNOWN;

static const UNICODE_STRING UnshimmedLibraries[] =
{
    RTL_CONSTANT_STRING(L"ntdll.dll"),
    RTL_CONSTANT_STRING(L"kernel32.dll"),
    RTL_CONSTANT_STRING(L"verifier.dll"),
};

static const UNICODE_STRING UnshimmedPrograms[] =
{
    RTL_CONSTANT_STRING(L"ntsd.exe"),
    RTL_CONSTANT_STRING(L"windbg.exe"),
    RTL_CONSTANT_STRING(L"slsvc.exe"),
};

static HOOKAPIEX g_IntHookEx[] =
{
    { "kernel32.dll", "GetProcAddress", StubGetProcAddress },
};

static UNICODE_STRING g_System32Directory;
static UNICODE_STRING g_SxsDirectory;
static UNICODE_STRING g_LoadingShimDll;
static ARRAY g_SuppressedEntries;   /* PLDR_DATA_TABLE_ENTRY */
static ARRAY g_pShimInfo;           /* PSHIMMODULE */
static ARRAY g_pHookArray;          /* HOOKMODULEINFO */
static ARRAY g_InExclude;           /* INEXCLUDE */
static BOOL g_bShimEngInitialized;

static VOID SeiArrayInit(_Out_ PARRAY Array, _In_ DWORD ItemSize)
{
    RtlZeroMemory(Array, sizeof(*Array));
    Array->ItemSize__ = ItemSize;
}

static VOID SeiArrayFree(_Inout_ PARRAY Array)
{
    if (Array->Data__)
        SeiFree(Array->Data__);
    SeiArrayInit(Array, Array->ItemSize__);
}

static PVOID SeiArrayAt(_In_ const ARRAY *Array, _In_ DWORD Index)
{
    ASSERT(Index < Array->Size__);
    return (PBYTE)Array->Data__ + (SIZE_T)Index * Array->ItemSize__;
}

static BOOL SeiArrayReserve(_Inout_ PARRAY Array, _In_ DWORD Count)
{
    DWORD NewSize = Array->Size__ + Count;
    PVOID NewData;

    if (NewSize <= Array->MaxSize__)
        return TRUE;

    NewData = SeiAlloc((SIZE_T)NewSize * Array->ItemSize__);
    if (!NewData)
    {
        SHIMENG_FAIL("Failed to allocate %u entries\n", NewSize);
        return FALSE;
    }

    if (Array->Data__)
    {
        RtlCopyMemory(NewData, Array->Data__, (SIZE_T)Array->Size__ * Array->ItemSize__);
        SeiFree(Array->Data__);
    }
    Array->Data__ = NewData;
    Array->MaxSize__ = NewSize;
    return TRUE;
}

static PVOID SeiArrayAppend(_Inout_ PARRAY Array)
{
    if (Array->Size__ == Array->MaxSize__ && !SeiArrayReserve(Array, ARRAY_GROWTH))
        return NULL;
    return SeiArrayAt(Array, Array->Size__++);
}

static VOID SeiInitDebugSupport(VOID)
{
    static const UNICODE_STRING Name = RTL_CONSTANT_STRING(L"SHIMENG_DEBUG_LEVEL");
    UNICODE_STRING Value;
    WCHAR Buffer[40];
    ULONG Level = SEI_MSG;

    RtlInitEmptyUnicodeString(&Value, Buffer, sizeof(Buffer));
    if (NT_SUCCESS(RtlQueryEnvironmentVariable_U(NULL, &Name, &Value)) &&
        !NT_SUCCESS(RtlUnicodeStringToInteger(&Value, 10, &Level)))
    {
        Level = 0;
    }
    g_ShimEngDebugLevel = Level;
}

BOOL WINAPIV SeiDbgPrint(SEI_LOG_LEVEL Level, PCSTR Function, PCSTR Format, ...)
{
    PCSTR LevelName;
    CHAR Buffer[512];
    PSTR End = Buffer;
    size_t Left = sizeof(Buffer);
    va_list Arguments;
    HRESULT Result;

    if (g_ShimEngDebugLevel == DEBUG_LEVEL_UNKNOWN)
        SeiInitDebugSupport();
    if (Level > g_ShimEngDebugLevel)
        return FALSE;

    switch (Level)
    {
        case SEI_MSG:
            LevelName = "MSG ";
            break;
        case SEI_FAIL:
            LevelName = "FAIL";
            break;
        case SEI_WARN:
            LevelName = "WARN";
            break;
        case SEI_INFO:
            LevelName = "INFO";
            break;
        default:
            LevelName = "USER";
            break;
    }

    if (Function)
        Result = StringCchPrintfExA(End, Left, &End, &Left, STRSAFE_NULL_ON_FAILURE, "[%s] [%s] ", LevelName, Function);
    else
        Result = StringCchPrintfExA(End, Left, &End, &Left, STRSAFE_NULL_ON_FAILURE, "[%s] ", LevelName);
    if (FAILED(Result))
        return FALSE;

    va_start(Arguments, Format);
    Result = StringCchVPrintfExA(End, Left, NULL, NULL, STRSAFE_NULL_ON_FAILURE, Format, Arguments);
    va_end(Arguments);
    if (FAILED(Result))
        return FALSE;

    DbgPrint("%s", Buffer);
    return TRUE;
}

static BOOL SeiIsOrdinal(_In_ LPCSTR Function)
{
    return (ULONG_PTR)Function <= MAXUSHORT;
}

static LPCSTR SeiFunctionName(_In_ LPCSTR Function, _Out_writes_(MAX_ORDINAL_NAME) PSTR Buffer)
{
    if (!SeiIsOrdinal(Function))
        return Function;
    StringCchPrintfA(Buffer, MAX_ORDINAL_NAME, "#%Iu", (ULONG_PTR)Function);
    return Buffer;
}

static BOOL SeiIsSameFunction(_In_ LPCSTR First, _In_ LPCSTR Second)
{
    if (SeiIsOrdinal(First) || SeiIsOrdinal(Second))
        return First == Second;
    return !strcmp(First, Second);
}

static BOOL SeiIsListed(_In_ PCUNICODE_STRING Name, _In_reads_(Count) const UNICODE_STRING *List, _In_ DWORD Count)
{
    DWORD Index;

    for (Index = 0; Index < Count; ++Index)
    {
        if (RtlEqualUnicodeString(Name, &List[Index], TRUE))
            return TRUE;
    }
    return FALSE;
}

static LPCWSTR SeiGetString(_In_ PDB Database, _In_ TAGID Parent, _In_ TAG Tag)
{
    TAGID Entry = SdbFindFirstTag(Database, Parent, Tag);

    return Entry != TAGID_NULL ? SdbGetStringTagPtr(Database, Entry) : NULL;
}

static DWORD SeiGetDword(_In_ PDB Database, _In_ TAGID Parent, _In_ TAG Tag)
{
    TAGID Entry = SdbFindFirstTag(Database, Parent, Tag);

    return Entry != TAGID_NULL ? SdbReadDWORDTag(Database, Entry, 0) : 0;
}

static QWORD SeiGetQword(_In_ PDB Database, _In_ TAGID Parent, _In_ TAG Tag)
{
    TAGID Entry = SdbFindFirstTag(Database, Parent, Tag);

    return Entry != TAGID_NULL ? SdbReadQWORDTag(Database, Entry, 0) : 0;
}

static PSHIMMODULE SeiGetShimModule(_In_ DWORD Index)
{
    return *(PSHIMMODULE *)SeiArrayAt(&g_pShimInfo, Index);
}

static PSHIMMODULE SeiFindShimModule(_In_ PVOID BaseAddress)
{
    DWORD Index;

    for (Index = 0; Index < g_pShimInfo.Size__; ++Index)
    {
        PSHIMMODULE Module = SeiGetShimModule(Index);

        if (Module->BaseAddress == BaseAddress)
            return Module;
    }
    return NULL;
}

/* TODO: guard against recursive calls */
static VOID SeiNotifyShims(_In_ DWORD Reason, _In_opt_ PVOID Argument)
{
    DWORD Index;

    for (Index = 0; Index < g_pShimInfo.Size__; ++Index)
    {
        PSHIMMODULE Module = SeiGetShimModule(Index);

        if (Module->pNotifyShims)
            Module->pNotifyShims(Reason, Argument);
    }
}

static PSHIMMODULE SeiCreateShimModule(_In_ PCWSTR DllName, _In_ PVOID BaseAddress)
{
    static const ANSI_STRING GetHookAPIs = RTL_CONSTANT_STRING("GetHookAPIs");
    static const ANSI_STRING NotifyShims = RTL_CONSTANT_STRING("NotifyShims");
    PVOID GetHookAPIsAddress, NotifyShimsAddress;
    PSHIMMODULE Module;
    PSHIMMODULE *Entry;

    if (!NT_SUCCESS(LdrGetProcedureAddress(BaseAddress, (PANSI_STRING)&GetHookAPIs, 0, &GetHookAPIsAddress)) ||
        !NT_SUCCESS(LdrGetProcedureAddress(BaseAddress, (PANSI_STRING)&NotifyShims, 0, &NotifyShimsAddress)))
    {
        SHIMENG_WARN("Failed to resolve entry points for %S\n", DllName);
        return NULL;
    }

    Module = SeiAlloc(sizeof(*Module));
    if (!Module)
        return NULL;
    if (!RtlCreateUnicodeString(&Module->Name, DllName))
    {
        SeiFree(Module);
        return NULL;
    }

    Entry = (PSHIMMODULE *)SeiArrayAppend(&g_pShimInfo);
    if (!Entry)
    {
        RtlFreeUnicodeString(&Module->Name);
        SeiFree(Module);
        return NULL;
    }

    Module->BaseAddress = BaseAddress;
    Module->pGetHookAPIs = GetHookAPIsAddress;
    Module->pNotifyShims = NotifyShimsAddress;
    SeiArrayInit(&Module->EnabledShims, sizeof(PSHIMINFO));
    *Entry = Module;
    return Module;
}

static PSHIMMODULE SeiLoadShimModule(_In_ PCWSTR DllName)
{
    PSHIMMODULE Module = NULL;
    UNICODE_STRING Path;
    PVOID BaseAddress;
    WCHAR Buffer[MAX_PATH];
    NTSTATUS Status;

    if (FAILED(SdbGetAppPatchDir(NULL, Buffer, _countof(Buffer))) ||
        FAILED(StringCchCatW(Buffer, _countof(Buffer), L"\\")) ||
        FAILED(StringCchCatW(Buffer, _countof(Buffer), DllName)))
    {
        SHIMENG_WARN("Failed to build a full path for %S\n", DllName);
        return NULL;
    }

    RtlInitUnicodeString(&Path, Buffer);
    if (NT_SUCCESS(LdrGetDllHandle(NULL, NULL, &Path, &BaseAddress)))
    {
        Module = SeiFindShimModule(BaseAddress);
    }
    else
    {
        RtlInitUnicodeString(&g_LoadingShimDll, DllName);
        Status = LdrLoadDll(NULL, NULL, &Path, &BaseAddress);
        RtlInitUnicodeString(&g_LoadingShimDll, NULL);
        if (!NT_SUCCESS(Status))
        {
            SHIMENG_WARN("Failed to load %wZ: 0x%lx\n", &Path, Status);
            return NULL;
        }
    }
    return Module ? Module : SeiCreateShimModule(DllName, BaseAddress);
}

static PHOOKMODULEINFO SeiFindHookedByAddress(_In_ PVOID BaseAddress)
{
    DWORD Index;

    for (Index = 0; Index < g_pHookArray.Size__; ++Index)
    {
        PHOOKMODULEINFO Hooked = SeiArrayAt(&g_pHookArray, Index);

        if (Hooked->BaseAddress == BaseAddress)
            return Hooked;
    }
    return NULL;
}

static PHOOKMODULEINFO SeiFindHookedByName(_In_ PCUNICODE_STRING Name)
{
    DWORD Index;

    for (Index = 0; Index < g_pHookArray.Size__; ++Index)
    {
        PHOOKMODULEINFO Hooked = SeiArrayAt(&g_pHookArray, Index);

        if (RtlEqualUnicodeString(&Hooked->Name, Name, TRUE))
            return Hooked;
    }
    return NULL;
}

static PHOOKAPIEX SeiGetHook(_In_ PHOOKMODULEINFO Hooked, _In_ DWORD Index)
{
    return *(PHOOKAPIEX *)SeiArrayAt(&Hooked->HookApis, Index);
}

static BOOL SeiGetLibraryName(_In_ PCSTR Library,
                              _Out_writes_(MAX_LIBRARY_NAME) PWSTR Buffer,
                              _Out_ PUNICODE_STRING Name)
{
    ANSI_STRING AnsiName;

    RtlInitEmptyUnicodeString(Name, Buffer, (MAX_LIBRARY_NAME - 1) * sizeof(WCHAR));
    if (!NT_SUCCESS(RtlInitAnsiStringEx(&AnsiName, Library)) ||
        !NT_SUCCESS(RtlAnsiStringToUnicodeString(Name, &AnsiName, FALSE)))
    {
        SHIMENG_FAIL("Unable to convert %s to Unicode\n", Library);
        return FALSE;
    }
    Buffer[Name->Length / sizeof(WCHAR)] = UNICODE_NULL;
    return TRUE;
}

static PHOOKMODULEINFO SeiFindHooked(_In_ PUNICODE_STRING Name, _Out_ PVOID *BaseAddress)
{
    if (NT_SUCCESS(LdrGetDllHandle(NULL, NULL, Name, BaseAddress)))
        return SeiFindHookedByAddress(*BaseAddress);
    *BaseAddress = NULL;
    return SeiFindHookedByName(Name);
}

static PHOOKMODULEINFO SeiCreateHooked(_In_ PCUNICODE_STRING Name, _In_opt_ PVOID BaseAddress)
{
    PHOOKMODULEINFO Hooked;
    UNICODE_STRING Copy;

    if (!RtlCreateUnicodeString(&Copy, Name->Buffer))
        return NULL;

    Hooked = SeiArrayAppend(&g_pHookArray);
    if (!Hooked)
    {
        RtlFreeUnicodeString(&Copy);
        return NULL;
    }

    Hooked->Name = Copy;
    Hooked->BaseAddress = BaseAddress;
    SeiArrayInit(&Hooked->HookApis, sizeof(PHOOKAPIEX));
    return Hooked;
}

static VOID SeiLinkHook(_Inout_ PHOOKMODULEINFO Hooked, _In_ PHOOKAPIEX Hook)
{
    DWORD Index;

    for (Index = 0; Index < Hooked->HookApis.Size__; ++Index)
    {
        PHOOKAPIEX Last = SeiGetHook(Hooked, Index);

        if (SeiIsSameFunction(Hook->FunctionName, Last->FunctionName))
        {
            while (Last != Hook && Last->ApiLink)
                Last = Last->ApiLink;
            if (Last != Hook)
                Last->ApiLink = Hook;
            return;
        }
    }
    *(PHOOKAPIEX *)SeiArrayAppend(&Hooked->HookApis) = Hook;
}

static BOOL SeiAddHooks(_Inout_updates_(Count) PHOOKAPIEX Hooks, _In_ DWORD Count, _In_opt_ PSHIMINFO Shim)
{
    WCHAR Buffer[MAX_LIBRARY_NAME];
    PHOOKMODULEINFO Hooked;
    UNICODE_STRING Name;
    PVOID BaseAddress;
    DWORD Index;

    for (Index = 0; Index < Count; ++Index)
    {
        if (!SeiGetLibraryName(Hooks[Index].LibraryName, Buffer, &Name))
            continue;
        Hooked = SeiFindHooked(&Name, &BaseAddress);
        if (!Hooked)
            Hooked = SeiCreateHooked(&Name, BaseAddress);
        if (!Hooked || !SeiArrayReserve(&Hooked->HookApis, Count))
            return FALSE;
    }

    for (Index = 0; Index < Count; ++Index)
    {
        Hooks[Index].pShimInfo = Shim;
        if (!SeiGetLibraryName(Hooks[Index].LibraryName, Buffer, &Name))
            continue;
        Hooked = SeiFindHooked(&Name, &BaseAddress);
        if (Hooked)
            SeiLinkHook(Hooked, &Hooks[Index]);
    }
    return TRUE;
}

static BOOL SeiAddAllHooks(VOID)
{
    DWORD ModuleIndex, ShimIndex;

    if (!SeiAddHooks(g_IntHookEx, _countof(g_IntHookEx), NULL))
        return FALSE;

    for (ModuleIndex = 0; ModuleIndex < g_pShimInfo.Size__; ++ModuleIndex)
    {
        PSHIMMODULE Module = SeiGetShimModule(ModuleIndex);

        for (ShimIndex = 0; ShimIndex < Module->EnabledShims.Size__; ++ShimIndex)
        {
            PSHIMINFO Shim = *(PSHIMINFO *)SeiArrayAt(&Module->EnabledShims, ShimIndex);

            if (!SeiAddHooks(Shim->pHookApi, Shim->dwHookCount, Shim))
                return FALSE;
        }
    }
    return TRUE;
}

FARPROC WINAPI StubGetProcAddress(HINSTANCE hModule, LPCSTR lpProcName)
{
    PVOID ReturnAddress = _ReturnAddress();
    FARPROC Function = ((GETPROCADDRESSPROC)g_IntHookEx[0].OriginalFunction)(hModule, lpProcName);
    CHAR Ordinal[MAX_ORDINAL_NAME];
    PHOOKMODULEINFO Hooked;
    PVOID Caller = NULL;
    DWORD Index;

    RtlPcToFileHeader(ReturnAddress, &Caller);
    if (SE_IsShimDll(Caller))
    {
        SHIMENG_MSG("Not touching GetProcAddress for shim dll (%p!%s)\n", hModule, SeiFunctionName(lpProcName, Ordinal));
        return Function;
    }

    Hooked = SeiFindHookedByAddress(hModule ? (PVOID)hModule : NtCurrentPeb()->ImageBaseAddress);
    if (!Hooked)
        return Function;

    for (Index = 0; Index < Hooked->HookApis.Size__; ++Index)
    {
        PHOOKAPIEX Hook = SeiGetHook(Hooked, Index);

        if (SeiIsSameFunction(lpProcName, Hook->FunctionName))
        {
            SHIMENG_MSG("Redirecting %p to %p\n", Function, Hook->ReplacementFunction);
            return Hook->ReplacementFunction;
        }
    }
    return Function;
}

static VOID SeiResolveHooks(_In_ PHOOKMODULEINFO Hooked)
{
    DWORD Index;

    for (Index = 0; Index < Hooked->HookApis.Size__; ++Index)
    {
        PHOOKAPIEX Hook = SeiGetHook(Hooked, Index);
        CHAR Ordinal[MAX_ORDINAL_NAME];
        ANSI_STRING Name;
        PVOID Function;
        NTSTATUS Status;

        if (SeiIsOrdinal(Hook->FunctionName))
        {
            Status = LdrGetProcedureAddress(Hooked->BaseAddress, NULL, (ULONG)(ULONG_PTR)Hook->FunctionName, &Function);
        }
        else
        {
            RtlInitAnsiString(&Name, Hook->FunctionName);
            Status = LdrGetProcedureAddress(Hooked->BaseAddress, &Name, 0, &Function);
        }
        if (!NT_SUCCESS(Status))
        {
            SHIMENG_FAIL("Unable to retrieve %s!%s\n", Hook->LibraryName, SeiFunctionName(Hook->FunctionName, Ordinal));
            continue;
        }

        for (; Hook->ApiLink; Hook = Hook->ApiLink)
            Hook->OriginalFunction = Hook->ApiLink->ReplacementFunction;
        Hook->OriginalFunction = Function;
    }
}

static VOID SeiResolveAllHooks(VOID)
{
    DWORD Index;

    for (Index = 0; Index < g_pHookArray.Size__; ++Index)
    {
        PHOOKMODULEINFO Hooked = SeiArrayAt(&g_pHookArray, Index);

        if (Hooked->BaseAddress)
            SeiResolveHooks(Hooked);
    }
}

static PINEXCLUDE SeiFindInExclude(_In_ const ARRAY *List, _In_ PCUNICODE_STRING Module)
{
    DWORD Index;

    for (Index = 0; Index < List->Size__; ++Index)
    {
        PINEXCLUDE Entry = SeiArrayAt(List, Index);

        if (RtlEqualUnicodeString(&Entry->Module, Module, TRUE))
            return Entry;
    }
    return NULL;
}

static VOID SeiFreeInExclude(_Inout_ PARRAY List)
{
    DWORD Index;

    for (Index = 0; Index < List->Size__; ++Index)
        SeiFree(((PINEXCLUDE)SeiArrayAt(List, Index))->Module.Buffer);
    SeiArrayFree(List);
}

static BOOL SeiAppendInExclude(_Inout_ PARRAY List, _In_ PCWSTR ModuleName, _In_ BOOL Include)
{
    UNICODE_STRING Module;
    PINEXCLUDE Entry;
    PWSTR Copy;

    RtlInitUnicodeString(&Module, ModuleName);
    Entry = SeiFindInExclude(List, &Module);
    if (!Entry)
    {
        Copy = SdbpStrDup(ModuleName);
        if (!Copy)
            return FALSE;
        Entry = SeiArrayAppend(List);
        if (!Entry)
        {
            SeiFree(Copy);
            return FALSE;
        }
        RtlInitUnicodeString(&Entry->Module, Copy);
    }
    Entry->Include = Include;
    return TRUE;
}

static BOOL SeiReadInExclude(_In_ PDB Database, _In_ TAGID Parent, _Inout_ PARRAY List)
{
    TAGID Entry;

    /* TODO: the module names '*' (all libraries) and '$' (the program) */
    for (Entry = SdbFindFirstTag(Database, Parent, TAG_INEXCLUD);
         Entry != TAGID_NULL;
         Entry = SdbFindNextTag(Database, Parent, Entry))
    {
        PCWSTR Module = SeiGetString(Database, Entry, TAG_MODULE);
        BOOL Include = SdbFindFirstTag(Database, Entry, TAG_INCLUDE) != TAGID_NULL;

        if (!Module)
            SHIMENG_WARN("INEXCLUDE without Module: 0x%x\n", Entry);
        else if (!SeiAppendInExclude(List, Module, Include))
            return FALSE;
    }
    return TRUE;
}

static VOID SeiReadGlobalInExclude(_In_ HSDB Databases)
{
    TAGID Root, Library = TAGID_NULL;
    PDB Database;

    if (SdbTagRefToTagID(Databases, TAGREF_ROOT, &Database, &Root))
    {
        Root = SdbFindFirstTag(Database, Root, TAG_DATABASE);
        if (Root != TAGID_NULL)
            Library = SdbFindFirstTag(Database, Root, TAG_LIBRARY);
    }
    if (Library == TAGID_NULL)
    {
        SHIMENG_WARN("Unable to resolve library\n");
        return;
    }

    if (!SeiReadInExclude(Database, Library, &g_InExclude))
    {
        SHIMENG_FAIL("Failed to read the global include and exclude list\n");
        SeiFreeInExclude(&g_InExclude);
    }
}

static BOOL SeiIsExcluded(_In_ PLDR_DATA_TABLE_ENTRY LdrEntry, _In_ PHOOKAPIEX Hook)
{
    PINEXCLUDE Entry;

    if (!Hook->pShimInfo)
        return FALSE;

    /* TODO: a chain of hooks follows the list of its first shim only */
    Entry = SeiFindInExclude(&Hook->pShimInfo->InExclude, &LdrEntry->BaseDllName);
    if (Entry)
        return !Entry->Include;

    return RtlPrefixUnicodeString(&g_System32Directory, &LdrEntry->FullDllName, TRUE) ||
           RtlPrefixUnicodeString(&g_SxsDirectory, &LdrEntry->FullDllName, TRUE);
}

static VOID SeiPatchImport(_Inout_ PIMAGE_THUNK_DATA Thunk, _In_ PHOOKAPIEX Hook)
{
    PVOID Page = &Thunk->u1.Function;
    SIZE_T Size = sizeof(Thunk->u1.Function);
    ULONG Protection;

    if (!NT_SUCCESS(NtProtectVirtualMemory(NtCurrentProcess(), &Page, &Size, PAGE_EXECUTE_READWRITE, &Protection)))
    {
        SHIMENG_FAIL("Unable to unprotect 0x%p\n", &Thunk->u1.Function);
        return;
    }

    SHIMENG_INFO("changing 0x%p to 0x%p\n", (PVOID)Thunk->u1.Function, Hook->ReplacementFunction);
    Thunk->u1.Function = (ULONG_PTR)Hook->ReplacementFunction;

    if (!NT_SUCCESS(NtProtectVirtualMemory(NtCurrentProcess(), &Page, &Size, Protection, &Protection)))
        SHIMENG_WARN("Unable to reprotect 0x%p\n", &Thunk->u1.Function);
}

static VOID SeiPatchImportsByName(_In_ PBYTE DllBase,
                                  _In_ PIMAGE_THUNK_DATA Name,
                                  _Inout_ PIMAGE_THUNK_DATA Address,
                                  _In_ PHOOKAPIEX Hook)
{
    for (; Name->u1.AddressOfData && Address->u1.Function; ++Name, ++Address)
    {
        PCSTR Function;

        if (IMAGE_SNAP_BY_ORDINAL(Name->u1.Ordinal))
            Function = (PCSTR)(ULONG_PTR)IMAGE_ORDINAL(Name->u1.Ordinal);
        else
            Function = (PCSTR)((PIMAGE_IMPORT_BY_NAME)(DllBase + Name->u1.AddressOfData))->Name;

        if (SeiIsSameFunction(Function, Hook->FunctionName))
            SeiPatchImport(Address, Hook);
    }
}

static VOID SeiPatchImportsByAddress(_Inout_ PIMAGE_THUNK_DATA Address, _In_ PHOOKAPIEX Hook)
{
    PHOOKAPIEX Last = Hook;

    while (Last->ApiLink)
        Last = Last->ApiLink;

    for (; Address->u1.Function; ++Address)
    {
        if ((PVOID)Address->u1.Function == Last->OriginalFunction)
            SeiPatchImport(Address, Hook);
    }
}

static VOID SeiHookImports(_Inout_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    PIMAGE_IMPORT_DESCRIPTOR Import;
    PBYTE DllBase = LdrEntry->DllBase;
    WCHAR Buffer[MAX_LIBRARY_NAME];
    BOOL HasNames;
    ULONG Size;

    if (SE_IsShimDll(DllBase) ||
        (PVOID)g_hInstance == LdrEntry->DllBase ||
        RtlEqualUnicodeString(&g_LoadingShimDll, &LdrEntry->BaseDllName, TRUE) ||
        (LdrEntry->Flags & LDRP_COMPAT_DATABASE_PROCESSED))
    {
        SHIMENG_INFO("Skipping module 0x%p \"%wZ\"\n", LdrEntry->DllBase, &LdrEntry->BaseDllName);
        return;
    }

    Import = RtlImageDirectoryEntryToData(DllBase, TRUE, IMAGE_DIRECTORY_ENTRY_IMPORT, &Size);
    if (!Import)
        return;

    SHIMENG_INFO("Hooking module 0x%p \"%wZ\"\n", LdrEntry->DllBase, &LdrEntry->BaseDllName);
    HasNames = Import->OriginalFirstThunk != 0;

    for (; Import->Name && (HasNames ? Import->OriginalFirstThunk : Import->FirstThunk); ++Import)
    {
        PIMAGE_THUNK_DATA Addresses = (PIMAGE_THUNK_DATA)(DllBase + Import->FirstThunk);
        PHOOKMODULEINFO Hooked;
        UNICODE_STRING Name;
        PVOID BaseAddress;
        DWORD Index;

        if (!SeiGetLibraryName((PCSTR)(DllBase + Import->Name), Buffer, &Name) ||
            !NT_SUCCESS(LdrGetDllHandle(NULL, NULL, &Name, &BaseAddress)))
        {
            continue;
        }
        Hooked = SeiFindHookedByAddress(BaseAddress);
        if (!Hooked)
            continue;

        for (Index = 0; Index < Hooked->HookApis.Size__; ++Index)
        {
            PHOOKAPIEX Hook = SeiGetHook(Hooked, Index);

            if (SeiIsExcluded(LdrEntry, Hook))
                continue;
            if (HasNames)
                SeiPatchImportsByName(DllBase, (PIMAGE_THUNK_DATA)(DllBase + Import->OriginalFirstThunk), Addresses, Hook);
            else
                SeiPatchImportsByAddress(Addresses, Hook);
        }
    }

    LdrEntry->Flags |= LDRP_COMPAT_DATABASE_PROCESSED;
}

static VOID SeiHookLoadedModules(VOID)
{
    PLIST_ENTRY ListHead = &NtCurrentPeb()->Ldr->InLoadOrderModuleList;
    PLIST_ENTRY Entry;

    /* TODO: hold the loader lock when the process runs already */
    for (Entry = ListHead->Flink; Entry != ListHead; Entry = Entry->Flink)
    {
        PLDR_DATA_TABLE_ENTRY LdrEntry = CONTAINING_RECORD(Entry, LDR_DATA_TABLE_ENTRY, InLoadOrderLinks);

        LdrEntry->Flags &= ~LDRP_COMPAT_DATABASE_PROCESSED;
        SeiHookImports(LdrEntry);
    }
}

static BOOL SeiCreateSystemPath(_Out_ PUNICODE_STRING Path, _In_ PCWSTR Name)
{
    PCWSTR Root = (PCWSTR)SharedUserData->NtSystemRoot;
    SIZE_T Size = (wcslen(Root) + wcslen(Name) + 1) * sizeof(WCHAR);

    RtlInitEmptyUnicodeString(Path, SeiAlloc(Size), (USHORT)Size);
    if (!Path->Buffer)
        return FALSE;
    RtlAppendUnicodeToString(Path, Root);
    RtlAppendUnicodeToString(Path, Name);
    return TRUE;
}

static BOOL SeiInitPaths(VOID)
{
    if (!SeiCreateSystemPath(&g_System32Directory, L"\\system32"))
        return FALSE;
    if (!SeiCreateSystemPath(&g_SxsDirectory, L"\\winsxs"))
    {
        SeiFree(g_System32Directory.Buffer);
        RtlInitUnicodeString(&g_System32Directory, NULL);
        return FALSE;
    }
    return TRUE;
}

static VOID SeiSuppressLoadedModules(VOID)
{
    PLIST_ENTRY ListHead = &NtCurrentPeb()->Ldr->InInitializationOrderModuleList;
    PLIST_ENTRY Entry;

    for (Entry = ListHead->Flink; Entry != ListHead; Entry = Entry->Flink)
    {
        PLDR_DATA_TABLE_ENTRY LdrEntry = CONTAINING_RECORD(Entry, LDR_DATA_TABLE_ENTRY, InInitializationOrderLinks);
        PLDR_DATA_TABLE_ENTRY *Suppressed;

        if ((LdrEntry->Flags & LDRP_ENTRY_PROCESSED) ||
            SeiIsListed(&LdrEntry->BaseDllName, UnshimmedLibraries, _countof(UnshimmedLibraries)))
        {
            continue;
        }

        Suppressed = (PLDR_DATA_TABLE_ENTRY *)SeiArrayAppend(&g_SuppressedEntries);
        if (Suppressed)
        {
            *Suppressed = LdrEntry;
            LdrEntry->Flags |= LDRP_ENTRY_PROCESSED;
        }
    }
}

static VOID SeiRestoreSuppressedModules(VOID)
{
    DWORD Index;

    for (Index = 0; Index < g_SuppressedEntries.Size__; ++Index)
    {
        PLDR_DATA_TABLE_ENTRY LdrEntry = *(PLDR_DATA_TABLE_ENTRY *)SeiArrayAt(&g_SuppressedEntries, Index);

        if (!SE_IsShimDll(LdrEntry->DllBase) && (PVOID)g_hInstance != LdrEntry->DllBase)
            LdrEntry->Flags &= ~LDRP_ENTRY_PROCESSED;
    }
    SeiArrayFree(&g_SuppressedEntries);
}

static VOID SeiCollectFlags(_In_ PDB Database, _In_ TAGID Parent, _Inout_ PFLAGINFO Flags)
{
    TAGID Reference;

    for (Reference = SdbFindFirstTag(Database, Parent, TAG_FLAG_REF);
         Reference != TAGID_NULL;
         Reference = SdbFindNextTag(Database, Parent, Reference))
    {
        TAGID Flag = SeiGetDword(Database, Reference, TAG_FLAG_TAGID);

        if (Flag == TAGID_NULL)
            continue;
        Flags->AppCompatFlags.QuadPart |= SeiGetQword(Database, Flag, TAG_FLAG_MASK_KERNEL);
        Flags->AppCompatFlagsUser.QuadPart |= SeiGetQword(Database, Flag, TAG_FLAG_MASK_USER);
        Flags->ProcessParameters_Flags |= (ULONG)SeiGetQword(Database, Flag, TAG_FLAG_PROCESSPARAM);
    }
}

static VOID SeiApplyFlags(_In_ const FLAGINFO *Flags)
{
    PPEB Peb = NtCurrentPeb();

    if (Flags->AppCompatFlags.QuadPart)
    {
        SeiDbgPrint(SEI_MSG, NULL, "Using KERNEL apphack flags 0x%llx\n", Flags->AppCompatFlags.QuadPart);
        Peb->AppCompatFlags.QuadPart |= Flags->AppCompatFlags.QuadPart;
    }
    if (Flags->AppCompatFlagsUser.QuadPart)
    {
        SeiDbgPrint(SEI_MSG, NULL, "Using USER apphack flags 0x%llx\n", Flags->AppCompatFlagsUser.QuadPart);
        Peb->AppCompatFlagsUser.QuadPart |= Flags->AppCompatFlagsUser.QuadPart;
    }
    if (Flags->ProcessParameters_Flags)
    {
        SeiDbgPrint(SEI_MSG, NULL, "Using ProcessParameters flags 0x%x\n", Flags->ProcessParameters_Flags);
        Peb->ProcessParameters->Flags |= Flags->ProcessParameters_Flags;
    }
}

static VOID SeiSetLayerVariable(_In_ PCWSTR Layers)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"__COMPAT_LAYER");
    UNICODE_STRING Value;
    NTSTATUS Status;

    RtlInitUnicodeString(&Value, Layers);
    Status = RtlSetEnvironmentVariable(NULL, &Name, &Value);
    if (!NT_SUCCESS(Status))
        SHIMENG_FAIL("Failed to set %wZ: 0x%lx\n", &Name, Status);
}

static VOID SeiApplyQuery(_In_ HSDB Databases, _In_ const SDBQUERYRESULT *Query)
{
    WCHAR Layers[MAX_LAYER_LENGTH] = { 0 };
    FLAGINFO Flags = { { { 0 } } };
    PDB Database;
    PCWSTR Name;
    DWORD Index;
    TAGID Entry;

    for (Index = 0; Index < Query->dwExeCount; ++Index)
    {
        if (!SdbTagRefToTagID(Databases, Query->atrExes[Index], &Database, &Entry))
            continue;
        Name = SeiGetString(Database, Entry, TAG_NAME);
        if (Name)
            SeiDbgPrint(SEI_MSG, NULL, "ShimInfo(Exe(%S))\n", Name);
        SeiCollectFlags(Database, Entry, &Flags);
    }

    for (Index = 0; Index < Query->dwLayerCount; ++Index)
    {
        if (!SdbTagRefToTagID(Databases, Query->atrLayers[Index], &Database, &Entry))
            continue;
        Name = SeiGetString(Database, Entry, TAG_NAME);
        if (Name)
        {
            SeiDbgPrint(SEI_MSG, NULL, "ShimInfo(Layer(%S))\n", Name);
            if ((Layers[0] && FAILED(StringCchCatW(Layers, _countof(Layers), L" "))) ||
                FAILED(StringCchCatW(Layers, _countof(Layers), Name)))
            {
                SHIMENG_FAIL("Unable to append %S\n", Name);
            }
        }
        SeiCollectFlags(Database, Entry, &Flags);
    }

    if (Layers[0])
        SeiSetLayerVariable(Layers);
    SeiApplyFlags(&Flags);
}

static VOID SeiFreeShim(_In_ PSHIMINFO Shim)
{
    SeiFreeInExclude(&Shim->InExclude);
    if (Shim->ShimName)
        SeiFree((PVOID)Shim->ShimName);
    SeiFree(Shim);
}

static BOOL SeiFillInExclude(_Inout_ PSHIMINFO Shim, _In_ PDB Database, _In_ TAGID ShimTag)
{
    DWORD Index;

    for (Index = 0; Index < g_InExclude.Size__; ++Index)
    {
        PINEXCLUDE Entry = SeiArrayAt(&g_InExclude, Index);

        if (!SeiAppendInExclude(&Shim->InExclude, Entry->Module.Buffer, Entry->Include))
            return FALSE;
    }
    return SeiReadInExclude(Database, ShimTag, &Shim->InExclude);
}

static PSHIMINFO SeiCreateShim(_In_ PSHIMMODULE Module, _In_ PCWSTR Name, _In_ PDB Database, _In_ TAGID ShimTag)
{
    PSHIMINFO Shim = SeiAlloc(sizeof(*Shim));

    if (!Shim)
        return NULL;

    SeiArrayInit(&Shim->InExclude, sizeof(INEXCLUDE));
    Shim->pShimModule = Module;
    Shim->ShimName = SdbpStrDup(Name);
    if (!Shim->ShimName || !SeiFillInExclude(Shim, Database, ShimTag))
    {
        SeiFreeShim(Shim);
        return NULL;
    }
    return Shim;
}

static BOOL SeiIsShimEnabled(_In_ PSHIMMODULE Module, _In_ PCWSTR Name)
{
    DWORD Index;

    for (Index = 0; Index < Module->EnabledShims.Size__; ++Index)
    {
        if (!_wcsicmp((*(PSHIMINFO *)SeiArrayAt(&Module->EnabledShims, Index))->ShimName, Name))
            return TRUE;
    }
    return FALSE;
}

static BOOL SeiEnableShim(_In_ PSHIMMODULE Module,
                          _In_ PCWSTR Name,
                          _In_ PCSTR CommandLine,
                          _In_ PDB Database,
                          _In_ TAGID ShimTag)
{
    PSHIMINFO Shim = NULL;

    if (SeiArrayReserve(&Module->EnabledShims, 1))
        Shim = SeiCreateShim(Module, Name, Database, ShimTag);
    if (!Shim)
        return FALSE;

    Shim->pHookApi = Module->pGetHookAPIs(CommandLine, Name, &Shim->dwHookCount);
    SHIMENG_INFO("GetHookAPIs returns %u hooks for SHIM \"%S\"\n", Shim->dwHookCount, Name);
    if (!Shim->pHookApi)
        Shim->dwHookCount = 0;
    *(PSHIMINFO *)SeiArrayAppend(&Module->EnabledShims) = Shim;
    return TRUE;
}

static BOOL SeiLoadShim(_In_ PDB Database, _In_ TAGID Reference)
{
    PCWSTR Name = SeiGetString(Database, Reference, TAG_NAME);
    PCWSTR CommandLine = SeiGetString(Database, Reference, TAG_COMMAND_LINE);
    TAGID ShimTag = SeiGetDword(Database, Reference, TAG_SHIM_TAGID);
    ANSI_STRING AnsiCommandLine;
    UNICODE_STRING Text;
    PSHIMMODULE Module;
    PCWSTR DllName;
    BOOL Enabled;

    if (!Name || ShimTag == TAGID_NULL)
        return FALSE;

    DllName = SeiGetString(Database, ShimTag, TAG_DLLFILE);
    if (!DllName)
        return FALSE;

    Module = SeiLoadShimModule(DllName);
    if (!Module)
        return FALSE;

    /* TODO: a shim that takes more than one command line gets the one of the further reference too */
    if (SeiIsShimEnabled(Module, Name))
    {
        SHIMENG_INFO("SHIM \"%S!%S\" is in use already\n", DllName, Name);
        return TRUE;
    }

    SHIMENG_INFO("Using SHIM \"%S!%S\"\n", DllName, Name);
    if (!CommandLine || !*CommandLine)
        return SeiEnableShim(Module, Name, "", Database, ShimTag);

    RtlInitUnicodeString(&Text, CommandLine);
    if (!NT_SUCCESS(RtlUnicodeStringToAnsiString(&AnsiCommandLine, &Text, TRUE)))
        return FALSE;
    Enabled = SeiEnableShim(Module, Name, AnsiCommandLine.Buffer, Database, ShimTag);
    RtlFreeAnsiString(&AnsiCommandLine);
    return Enabled;
}

static VOID SeiLoadShims(_In_ HSDB Databases, _In_reads_(Count) const TAGREF *Entries, _In_ DWORD Count)
{
    TAGID Entry, Reference;
    PDB Database;
    DWORD Index;

    for (Index = 0; Index < Count; ++Index)
    {
        if (!SdbTagRefToTagID(Databases, Entries[Index], &Database, &Entry))
            continue;

        for (Reference = SdbFindFirstTag(Database, Entry, TAG_SHIM_REF);
             Reference != TAGID_NULL;
             Reference = SdbFindNextTag(Database, Entry, Reference))
        {
            if (!SeiLoadShim(Database, Reference))
                SHIMENG_FAIL("Skipping shim 0x%x\n", Reference);
        }
    }
}

static BOOL SeiHasHooks(VOID)
{
    DWORD ModuleIndex, ShimIndex;

    for (ModuleIndex = 0; ModuleIndex < g_pShimInfo.Size__; ++ModuleIndex)
    {
        PSHIMMODULE Module = SeiGetShimModule(ModuleIndex);

        for (ShimIndex = 0; ShimIndex < Module->EnabledShims.Size__; ++ShimIndex)
        {
            if ((*(PSHIMINFO *)SeiArrayAt(&Module->EnabledShims, ShimIndex))->dwHookCount)
                return TRUE;
        }
    }
    return FALSE;
}

static BOOL SeiCreateEngine(VOID)
{
    if (!SeiInitPaths())
    {
        SHIMENG_FAIL("Failed to create the engine\n");
        return FALSE;
    }

    SeiArrayInit(&g_pShimInfo, sizeof(PSHIMMODULE));
    SeiArrayInit(&g_pHookArray, sizeof(HOOKMODULEINFO));
    SeiArrayInit(&g_InExclude, sizeof(INEXCLUDE));
    SeiArrayInit(&g_SuppressedEntries, sizeof(PLDR_DATA_TABLE_ENTRY));
    return TRUE;
}

static BOOL SeiInit(_In_ LPCWSTR ProcessImage,
                    _In_ HSDB Databases,
                    _In_ const SDBQUERYRESULT *Query,
                    _In_ BOOLEAN ProcessInit)
{
    BOOL Create = !g_bShimEngInitialized;

    if (Create && !SeiCreateEngine())
        return FALSE;

    if (ProcessInit)
        SeiSuppressLoadedModules();

    /* TODO: show the message of Query->trApphelp */
    SeiDbgPrint(SEI_MSG, NULL, "ShimInfo(ExePath(%S))\n", ProcessImage);
    SeiApplyQuery(Databases, Query);
    SeiDbgPrint(SEI_MSG, NULL, "ShimInfo(Complete)\n");

    if (Create)
        SeiReadGlobalInExclude(Databases);
    SeiLoadShims(Databases, Query->atrExes, Query->dwExeCount);
    SeiLoadShims(Databases, Query->atrLayers, Query->dwLayerCount);

    if (SeiHasHooks() && !SeiAddAllHooks())
        SHIMENG_FAIL("Failed to install all hooks\n");
    SeiResolveAllHooks();
    SeiHookLoadedModules();

    if (ProcessInit)
        SeiRestoreSuppressedModules();
    g_bShimEngInitialized = TRUE;
    return TRUE;
}

static BOOL SeiIsUnshimmedProgram(_In_ PCUNICODE_STRING ProcessImage)
{
    static const UNICODE_STRING Separators = RTL_CONSTANT_STRING(L"\\/");
    UNICODE_STRING Name = *ProcessImage;
    USHORT Position;

    if (NT_SUCCESS(RtlFindCharInUnicodeString(RTL_FIND_CHAR_IN_UNICODE_STRING_START_AT_END,
                                              ProcessImage,
                                              &Separators,
                                              &Position)))
    {
        Position += sizeof(WCHAR);
        Name.Buffer += Position / sizeof(WCHAR);
        Name.Length -= Position;
        Name.MaximumLength -= Position;
    }
    return SeiIsListed(&Name, UnshimmedPrograms, _countof(UnshimmedPrograms));
}

VOID NTAPI SE_InstallBeforeInit(PUNICODE_STRING ProcessImage, PVOID pShimData)
{
    SDBQUERYRESULT Query = { { 0 } };
    HSDB Databases;

    if (SeiIsUnshimmedProgram(ProcessImage))
    {
        SHIMENG_MSG("Not shimming %wZ\n", ProcessImage);
        return;
    }

    /* TODO: open the other databases named in the shim data */
    Databases = SdbInitDatabase(HID_DOS_PATHS | SDB_DATABASE_MAIN_SHIM, NULL);
    if (!Databases)
    {
        SHIMENG_FAIL("Failed to open the shim database\n");
        return;
    }

    if (SdbUnpackAppCompatData(Databases, ProcessImage->Buffer, pShimData, &Query))
        SeiInit(ProcessImage->Buffer, Databases, &Query, TRUE);
    else
        SHIMENG_FAIL("Failed to get shim data\n");
    SdbReleaseDatabase(Databases);
}

VOID NTAPI SE_InstallAfterInit(PUNICODE_STRING ProcessImage, PVOID pShimData)
{
    SeiNotifyShims(SHIM_NOTIFY_ATTACH, NULL);
}

VOID NTAPI SE_ProcessDying(VOID)
{
    SHIMENG_MSG("()\n");
    SeiNotifyShims(SHIM_NOTIFY_DETACH, NULL);
}

VOID WINAPI SE_DllLoaded(PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    PHOOKMODULEINFO Hooked = SeiFindHookedByName(&LdrEntry->BaseDllName);

    SHIMENG_INFO("loading DLL \"%wZ\"\n", &LdrEntry->BaseDllName);

    /* TODO: hook the calls into a second library of the same name */
    if (Hooked && !Hooked->BaseAddress)
    {
        Hooked->BaseAddress = LdrEntry->DllBase;
        SeiResolveHooks(Hooked);
    }

    SeiHookImports(LdrEntry);
    SeiNotifyShims(SHIM_REASON_DLL_LOAD, LdrEntry);
}

VOID WINAPI SE_DllUnloaded(PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    PHOOKMODULEINFO Hooked = SeiFindHookedByAddress(LdrEntry->DllBase);

    SHIMENG_INFO("(%p)\n", LdrEntry);

    if (Hooked)
        Hooked->BaseAddress = NULL;
    SeiNotifyShims(SHIM_REASON_DLL_UNLOAD, LdrEntry);
}

BOOL WINAPI SE_IsShimDll(PVOID BaseAddress)
{
    return SeiFindShimModule(BaseAddress) != NULL;
}

BOOL WINAPI SE_DynamicShim(LPCWSTR ProcessImage, HSDB hsdb, PVOID pQueryResult, LPCSTR Module, LPDWORD lpdwDynamicToken)
{
    /* TODO: an engine lock, and the module that the request is for */
    if (!SeiInit(ProcessImage, hsdb, pQueryResult, FALSE) || !LdrInitShimEngineDynamic(g_hInstance))
        return FALSE;
    SeiNotifyShims(SHIM_NOTIFY_ATTACH, (PVOID)(ULONG_PTR)TRUE);
    return TRUE;
}
