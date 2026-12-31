/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start check and database registration of the application compatibility library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/appcompat/apphelp/apphelp.c"
#include <pseh/pseh2.h>
#include "hostcheck.h"

#define PATH L"C:\\app\\test.exe"
#define INSTALLED L"\\Registry\\Machine\\Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\InstalledSDB"
#define DATABASE_KEY L"{12345678-9abc-def0-0102-030405060708}"
#define UNTOUCHED 0x5555

typedef struct _KEY
{
    WCHAR Name[256];
    BOOL Exists;
} KEY;

typedef struct _VALUE
{
    WCHAR Name[32];
    ULONG Type;
    ULONG Size;
    BYTE Data[64];
} VALUE;

VOID HostUseProcessorBlock(PVOID Pcr);

static const GUID TestGuid = { 0x12345678, 0x9abc, 0xdef0, { 1, 2, 3, 4, 5, 6, 7, 8 } };
static const GUID OtherGuid = { 0 };

static KEY Keys[2];
static VALUE Values[8];
static ULONG ValueCount;
static LONG OpenKeys;
static LONG Allocations;
static LONG OpenDatabases;
static LONG Heaps;
static ULONG ThreadCallsOff;
static BOOL NoMemory;
static BOOL NoDatabase;
static PCWSTR DebugLevel;
static CHAR Printed[600];
static BOOL CacheResult;
static BOOL Matching;
static ULONG Matches;
static DB Database;
static DB_INFORMATION DatabaseInformation;

PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, SIZE_T Size)
{
    if (NoMemory)
        return NULL;
    ++Allocations;
    return calloc(1, Size);
}

LOGICAL NTAPI RtlFreeHeap(PVOID Heap, ULONG Flags, PVOID Block)
{
    if (Block)
        --Allocations;
    free(Block);
    return TRUE;
}

DWORD SdbpStrsize(PCWSTR string) { return (DWORD)(wcslen(string) + 1) * sizeof(WCHAR); }
void SdbpCreateHeap(void) { ++Heaps; }
void SdbpDeleteHeap(void) { --Heaps; }
BOOL WINAPI DisableThreadLibraryCalls(HMODULE Module) { ThreadCallsOff += Module == (HMODULE)&Heaps; return TRUE; }

ULONG __cdecl DbgPrint(PCSTR Format, ...)
{
    va_list Arguments;

    va_start(Arguments, Format);
    vsnprintf(Printed, sizeof(Printed), Format, Arguments);
    va_end(Arguments);
    return 0;
}

NTSTATUS NTAPI RtlQueryEnvironmentVariable_U(PWSTR Environment, PCUNICODE_STRING Name, PUNICODE_STRING Value)
{
    if (!DebugLevel || wcscmp(Name->Buffer, L"SHIM_DEBUG_LEVEL"))
        return STATUS_VARIABLE_NOT_FOUND;
    wcscpy(Value->Buffer, DebugLevel);
    Value->Length = (USHORT)(wcslen(DebugLevel) * sizeof(WCHAR));
    return STATUS_SUCCESS;
}

ACCESS_MASK Wow64QueryFlag(void) { return 0; }
VOID WINAPI GetSystemTimeAsFileTime(LPFILETIME Time) { Time->dwLowDateTime = 1; Time->dwHighDateTime = 2; }
BOOL WINAPI BaseDumpAppcompatCache(VOID) { return CacheResult; }
BOOL WINAPI BaseFlushAppcompatCache(VOID) { return !CacheResult; }

BOOL WINAPI SdbGUIDToString(CONST GUID *Guid, PWSTR GuidString, SIZE_T Length)
{
    if (!IsEqualGUID(Guid, &TestGuid))
        return FALSE;
    wcscpy(GuidString, DATABASE_KEY);
    return TRUE;
}

HSDB WINAPI SdbInitDatabase(DWORD flags, LPCWSTR path)
{
    if (NoDatabase)
        return NULL;
    ++OpenDatabases;
    return (HSDB)&Database;
}

void WINAPI SdbReleaseDatabase(HSDB hsdb) { --OpenDatabases; }

BOOL WINAPI SdbGetMatchingExe(HSDB hsdb, LPCWSTR path, LPCWSTR module_name, LPCWSTR env, DWORD flags, PSDBQUERYRESULT result)
{
    ++Matches;
    HOST_CHECK(!wcscmp(path, PATH));
    ZeroMemory(result, sizeof(*result));
    result->dwExeCount = Matching;
    return Matching;
}

PDB WINAPI SdbOpenDatabase(LPCWSTR path, PATH_TYPE type)
{
    if (NoDatabase)
        return NULL;
    ++OpenDatabases;
    return &Database;
}

void WINAPI SdbCloseDatabase(PDB pdb) { --OpenDatabases; }

BOOL WINAPI SdbGetDatabaseInformation(PDB pdb, PDB_INFORMATION information)
{
    *information = DatabaseInformation;
    return TRUE;
}

static KEY *FindKey(POBJECT_ATTRIBUTES Attributes, PWSTR Name)
{
    size_t Used = 0;

    if (Attributes->RootDirectory)
    {
        wcscpy(Name, ((KEY *)Attributes->RootDirectory)->Name);
        Used = wcslen(Name);
        Name[Used++] = L'\\';
    }
    memcpy(Name + Used, Attributes->ObjectName->Buffer, Attributes->ObjectName->Length);
    Name[Used + Attributes->ObjectName->Length / sizeof(WCHAR)] = 0;
    for (ULONG n = 0; n < _countof(Keys); ++n)
        if (Keys[n].Exists && !_wcsicmp(Keys[n].Name, Name))
            return &Keys[n];
    return NULL;
}

NTSTATUS NTAPI NtOpenKey(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    WCHAR Name[256];
    KEY *Key = FindKey(Attributes, Name);

    if (!Key)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    ++OpenKeys;
    *Handle = Key;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtCreateKey(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, ULONG Index,
                           PUNICODE_STRING Class, ULONG Options, PULONG Disposition)
{
    WCHAR Name[256];
    KEY *Key = FindKey(Attributes, Name);

    for (ULONG n = 0; !Key && n < _countof(Keys); ++n)
    {
        if (!Keys[n].Exists)
        {
            Key = &Keys[n];
            Key->Exists = TRUE;
            wcscpy(Key->Name, Name);
        }
    }
    ++OpenKeys;
    *Handle = Key;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtDeleteKey(HANDLE Handle)
{
    if (!Handle)
        return STATUS_INVALID_HANDLE;
    ((KEY *)Handle)->Exists = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    HOST_CHECK(Handle != NULL);
    --OpenKeys;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtSetValueKey(HANDLE Handle, PUNICODE_STRING Name, ULONG Index, ULONG Type, PVOID Data, ULONG Size)
{
    VALUE *Value = &Values[ValueCount++];

    wcscpy(Value->Name, Name->Buffer);
    Value->Type = Type;
    Value->Size = Size;
    memcpy(Value->Data, Data, Size);
    return STATUS_SUCCESS;
}

static BOOL HasValue(PCWSTR Name, ULONG Type, const VOID *Data, ULONG Size)
{
    for (ULONG n = 0; n < ValueCount; ++n)
        if (!wcscmp(Values[n].Name, Name))
            return Values[n].Type == Type && Values[n].Size == Size && !memcmp(Values[n].Data, Data, Size);
    return FALSE;
}

static void CheckRun(PCSTR What, BOOL WantData, BOOL WantSize)
{
    PVOID Data = (PVOID)UNTOUCHED, SxsData = (PVOID)UNTOUCHED;
    ULONG Size = UNTOUCHED, SxsSize = UNTOUCHED, Fusion = UNTOUCHED, Flag2 = UNTOUCHED;
    volatile BOOL Fault = FALSE;
    volatile BOOL Result = FALSE;
    BOOL Kept = WantData && WantSize && !NoMemory;
    ULONG64 Flag1 = UNTOUCHED;

    Matches = 0;
    _SEH2_TRY
    {
        Result = ApphelpCheckRunAppEx((HANDLE)8, NULL, NULL, PATH, NULL, NULL, IMAGE_FILE_MACHINE_AMD64, NULL,
                                      WantData ? &Data : NULL, WantSize ? &Size : NULL, &SxsData, &SxsSize, &Fusion,
                                      &Flag1, &Flag2);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Fault = TRUE;
        OpenDatabases = 0;
    }
    _SEH2_END;
    HOST_CHECK_MSG(!Fault, "%s: memory fault", What);
    if (!Fault)
    {
        HOST_CHECK_MSG(Result, "%s: the program may not start", What);
        HOST_CHECK_MSG(Matches == !NoDatabase, "%s: %u searches", What, Matches);
        HOST_CHECK_MSG(!SxsData && !SxsSize && !Fusion && !Flag1, "%s: side by side output", What);
        HOST_CHECK_MSG(Flag2 == (ULONG)(Matching && !NoDatabase), "%s: match flag %u", What, Flag2);
        if (Kept)
            HOST_CHECK_MSG(Size == sizeof(SDBQUERYRESULT) && ((PSDBQUERYRESULT)Data)->dwExeCount == (Matching && !NoDatabase),
                           "%s: size %u", What, Size);
        else
            HOST_CHECK_MSG(Data == (PVOID)UNTOUCHED && Size == (WantData && WantSize ? 0 : UNTOUCHED), "%s: data %p, size %u", What, Data, Size);
    }
    HOST_CHECK_MSG(OpenDatabases == 0, "%s: %d databases open", What, OpenDatabases);
    if (Data != (PVOID)UNTOUCHED)
        RtlFreeHeap(NULL, 0, Data);
    HOST_CHECK_MSG(Allocations == 0, "%s: %d allocations left", What, Allocations);
    Allocations = OpenDatabases = 0;
}

static void TestRunCheck(void)
{
    volatile BOOL Result = FALSE;

    for (Matching = FALSE; Matching <= TRUE; ++Matching)
    {
        CheckRun("data and size", TRUE, TRUE);
        CheckRun("no data", FALSE, TRUE);
        CheckRun("no size", TRUE, FALSE);
        CheckRun("no data and no size", FALSE, FALSE);
        NoMemory = TRUE;
        CheckRun("no memory", TRUE, TRUE);
        NoMemory = FALSE;
        NoDatabase = TRUE;
        CheckRun("no database", TRUE, TRUE);
        NoDatabase = FALSE;
    }

    _SEH2_TRY
    {
        Result = ApphelpCheckRunAppEx(INVALID_HANDLE_VALUE, NULL, NULL, PATH, NULL, NULL, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Allocations = OpenDatabases = 0;
    }
    _SEH2_END;
    HOST_CHECK_MSG(Result, "no output at all");
}

static void TestRegister(void)
{
    static const WCHAR Path[] = L"C:\\a.sdb", Description[] = L"Test";
    ULONGLONG Time = 0x1122334455667788ULL, Now = 0x200000001ULL;
    DWORD Type = 7;

    DatabaseInformation.dwFlags = DB_INFO_FLAGS_VALID_GUID;
    DatabaseInformation.Id = TestGuid;
    DatabaseInformation.Description = Description;
    HOST_CHECK(SdbRegisterDatabaseEx(Path, Type, &Time));
    HOST_CHECK(Keys[0].Exists && !wcscmp(Keys[0].Name, INSTALLED));
    HOST_CHECK(Keys[1].Exists && !wcscmp(Keys[1].Name, INSTALLED L"\\" DATABASE_KEY));
    HOST_CHECK(HasValue(L"DatabasePath", REG_SZ, Path, sizeof(Path)));
    HOST_CHECK(HasValue(L"DatabaseInstallTimeStamp", REG_QWORD, &Time, sizeof(Time)));
    HOST_CHECK(HasValue(L"DatabaseType", REG_DWORD, &Type, sizeof(Type)));
    HOST_CHECK(HasValue(L"DatabaseDescription", REG_SZ, Description, sizeof(Description)));
    HOST_CHECK(OpenKeys == 0 && OpenDatabases == 0);

    ValueCount = 0;
    DatabaseInformation.Description = NULL;
    HOST_CHECK(SdbRegisterDatabase(Path, Type) && ValueCount == 3);
    HOST_CHECK(HasValue(L"DatabaseInstallTimeStamp", REG_QWORD, &Now, sizeof(Now)));

    HOST_CHECK(SdbUnregisterDatabase(&TestGuid) && !Keys[1].Exists && Keys[0].Exists);
    HOST_CHECK_MSG(!SdbUnregisterDatabase(&TestGuid), "removed a database that is not registered");
    HOST_CHECK(!Keys[1].Exists && OpenKeys == 0);
    HOST_CHECK(!SdbUnregisterDatabase(&OtherGuid));

    ValueCount = 0;
    DatabaseInformation.dwFlags = 0;
    HOST_CHECK(!SdbRegisterDatabase(Path, Type));
    NoDatabase = TRUE;
    HOST_CHECK(!SdbRegisterDatabase(Path, Type));
    NoDatabase = FALSE;
    HOST_CHECK(ValueCount == 0 && !Keys[1].Exists && OpenKeys == 0 && OpenDatabases == 0);
}

static void TestMessages(void)
{
    static const struct { PCWSTR Text; ULONG Level; } Levels[] =
    {
        { NULL, 1 }, { L"0", 0 }, { L"2", 2 }, { L"3", 3 }, { L"127", 127 }
    };
    static const PCSTR Names[] = { "User", "Err ", "Warn", "Info", "User" };
    CHAR Expected[64];

    for (ULONG n = 0; n < _countof(Levels); ++n)
    {
        for (ULONG Level = 1; Level < _countof(Names); ++Level)
        {
            BOOL Wanted = Level <= Levels[n].Level;

            DebugLevel = Levels[n].Text;
            g_ShimDebugLevel = ~0u;
            Printed[0] = 0;
            snprintf(Expected, sizeof(Expected), "[%s][%-20s] %s", Names[Level], "Function", "number 5\n");
            HOST_CHECK_MSG(ShimDbgPrint((SHIM_LOG_LEVEL)Level, "Function", "number %d\n", 5) == Wanted, "level %u of %u", Level, Levels[n].Level);
            HOST_CHECK_MSG(!strcmp(Printed, Wanted ? Expected : ""), "level %u of %u: '%s'", Level, Levels[n].Level, Printed);
            HOST_CHECK(g_ShimDebugLevel == Levels[n].Level);
        }
    }
    DebugLevel = NULL;
    g_ShimDebugLevel = 0;
}

static void TestSmallExports(void)
{
    ULONGLONG Flags = UNTOUCHED;

    for (g_ShimDebugLevel = 0; g_ShimDebugLevel < 4; g_ShimDebugLevel += 3)
    {
        Flags = UNTOUCHED;
        HOST_CHECK(ApphelpCheckShellObject(&TestGuid, TRUE, &Flags) && Flags == 0);
        HOST_CHECK(ApphelpCheckShellObject(NULL, FALSE, NULL));
        HOST_CHECK(ApphelpCheckInstallShieldPackage((PVOID)&TestGuid, PATH) && ApphelpCheckInstallShieldPackage((PVOID)&TestGuid, NULL));
    }
    g_ShimDebugLevel = 0;

    for (CacheResult = FALSE; CacheResult <= TRUE; ++CacheResult)
        HOST_CHECK(ShimDumpCache(NULL, NULL, NULL, 0) == CacheResult && ShimFlushCache(NULL, NULL, NULL, 0) == !CacheResult);
}

static void TestEntryPoint(void)
{
    HINSTANCE Instance = (HINSTANCE)&Heaps;

    HOST_CHECK(DllMain(Instance, DLL_PROCESS_ATTACH, NULL) && Heaps == 1 && ThreadCallsOff == 1 && ApphelpLibrary == Instance);
    HOST_CHECK(DllMain(Instance, DLL_THREAD_ATTACH, NULL) && DllMain(Instance, DLL_THREAD_DETACH, NULL) && Heaps == 1);
    HOST_CHECK(DllMain(Instance, DLL_PROCESS_DETACH, NULL) && Heaps == 0 && ThreadCallsOff == 1);
}

int main(void)
{
    static PEB Peb;
    static TEB Teb;

    Teb.NtTib.Self = &Teb.NtTib;
    Teb.ProcessEnvironmentBlock = &Peb;
    HostUseProcessorBlock(&Teb);
    TestRunCheck();
    TestRegister();
    TestMessages();
    TestSmallExports();
    TestEntryPoint();
    return HOST_CHECK_DONE();
}
