/*
 * PROJECT:     ReactOS Application compatibility module
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     apphelp entrypoint / generic interface functions
 * COPYRIGHT:   Copyright 2011 André Hentschel
 *              Copyright 2013 Mislav Blaževic
 *              Copyright 2015-2019 Mark Jansen (mark.jansen@reactos.org)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windows.h>
#include <ntndk.h>
#include <strsafe.h>
#include "apphelp.h"
#include "layer.h"
#include "sdbheap.h"

#define GUID_STRING_LENGTH      39
#define DEBUG_LEVEL_UNKNOWN     0xffffffff
#define INSTALLED_DATABASES     L"\\Registry\\Machine\\Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\InstalledSDB"

BOOL WINAPI BaseDumpAppcompatCache(VOID);
BOOL WINAPI BaseFlushAppcompatCache(VOID);

ULONG g_ShimDebugLevel = DEBUG_LEVEL_UNKNOWN;
HMODULE ApphelpLibrary;

static VOID SdbpInitDebugLevel(VOID)
{
    static const UNICODE_STRING Name = RTL_CONSTANT_STRING(L"SHIM_DEBUG_LEVEL");
    UNICODE_STRING Value;
    WCHAR Digits[40];
    ULONG Level = SHIM_ERR;

    RtlInitEmptyUnicodeString(&Value, Digits, sizeof(Digits));
    if (NT_SUCCESS(RtlQueryEnvironmentVariable_U(NULL, &Name, &Value)) &&
        !NT_SUCCESS(RtlUnicodeStringToInteger(&Value, 10, &Level)))
    {
        Level = SHIM_ERR;
    }
    g_ShimDebugLevel = Level;
}

static PCSTR SdbpGetLevelName(_In_ ULONG Level)
{
    static const PCSTR Names[] = { "User", [SHIM_ERR] = "Err ", [SHIM_WARN] = "Warn", [SHIM_INFO] = "Info" };

    return Names[Level < _countof(Names) ? Level : 0];
}

BOOL
WINAPIV
ShimDbgPrint(
    _In_ SHIM_LOG_LEVEL Level,
    _In_ PCSTR FunctionName,
    _In_ PCSTR Format,
    ...)
{
    CHAR Text[512];
    PSTR End = Text;
    size_t Left = sizeof(Text);
    va_list Arguments;

    if (g_ShimDebugLevel == DEBUG_LEVEL_UNKNOWN)
        SdbpInitDebugLevel();
    if ((ULONG)Level > g_ShimDebugLevel)
        return FALSE;

    StringCchPrintfExA(End, Left, &End, &Left, STRSAFE_NULL_ON_FAILURE, "[%s][%-20s] ", SdbpGetLevelName(Level), FunctionName);
    va_start(Arguments, Format);
    StringCchVPrintfExA(End, Left, NULL, NULL, STRSAFE_NULL_ON_FAILURE, Format, Arguments);
    va_end(Arguments);
    DbgPrint("%s", Text);
    return TRUE;
}

BOOL
WINAPI
DllMain(
    _In_ HINSTANCE Instance,
    _In_ DWORD Reason,
    _In_opt_ LPVOID Reserved)
{
    UNREFERENCED_PARAMETER(Reserved);

    switch (Reason)
    {
        case DLL_PROCESS_ATTACH:
            ApphelpLibrary = Instance;
            SdbpCreateHeap();
            DisableThreadLibraryCalls(Instance);
            break;

        case DLL_PROCESS_DETACH:
            SdbpDeleteHeap();
            break;

        default:
            break;
    }
    return TRUE;
}

BOOL
WINAPI
ApphelpCheckInstallShieldPackage(
    _In_opt_ void *Unknown,
    _In_ LPCWSTR Package)
{
    /* TODO: look the package up in the database */
    SHIM_WARN("The package of %S is not looked up\n", Package);
    return TRUE;
}

BOOL
WINAPI
ApphelpCheckShellObject(
    _In_ REFCLSID ClassId,
    _In_ BOOL LoadShims,
    _Out_opt_ ULONGLONG *Flags)
{
    WCHAR Guid[GUID_STRING_LENGTH];

    if (!ClassId || !SdbGUIDToString(ClassId, Guid, _countof(Guid)))
        Guid[0] = UNICODE_NULL;

    /* TODO: look the object up in the database */
    SHIM_WARN("The shell object %S is not looked up\n", Guid);
    if (Flags)
        *Flags = 0;
    return TRUE;
}

static VOID SdbpClearResult(_Out_writes_bytes_opt_(Size) PVOID Result, _In_ SIZE_T Size)
{
    if (Result)
        RtlZeroMemory(Result, Size);
}

BOOL WINAPI ApphelpCheckRunAppEx(
    _In_ HANDLE FileHandle,
    _In_opt_ PVOID Unk1,
    _In_opt_ PVOID Unk2,
    _In_opt_z_ PCWSTR ApplicationName,
    _In_opt_ PVOID Environment,
    _In_opt_ PVOID Unk3,
    _In_opt_ USHORT ExeType,
    _Inout_opt_ PULONG Reason,
    _Out_opt_ PVOID *SdbQueryAppCompatData,
    _Out_opt_ PULONG SdbQueryAppCompatDataSize,
    _Out_opt_ PVOID *SxsData,
    _Out_opt_ PULONG SxsDataSize,
    _Out_opt_ PULONG FusionFlags,
    _Out_opt_ PULONG64 SomeFlag1,
    _Out_opt_ PULONG SomeFlag2)
{
    PSDBQUERYRESULT Result = NULL;
    SDBQUERYRESULT Unwanted;
    HSDB Databases;

    /* TODO: the side by side data, the fusion flags and the reason */
    SdbpClearResult((PVOID)SxsData, sizeof(*SxsData));
    SdbpClearResult(SxsDataSize, sizeof(*SxsDataSize));
    SdbpClearResult(FusionFlags, sizeof(*FusionFlags));
    SdbpClearResult(SomeFlag1, sizeof(*SomeFlag1));
    SdbpClearResult(SomeFlag2, sizeof(*SomeFlag2));

    if (SdbQueryAppCompatData && SdbQueryAppCompatDataSize)
    {
        *SdbQueryAppCompatDataSize = 0;
        Result = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Result));
        if (Result)
        {
            *SdbQueryAppCompatData = Result;
            *SdbQueryAppCompatDataSize = sizeof(*Result);
        }
        else
        {
            SHIM_ERR("Failed to allocate %Iu bytes\n", sizeof(*Result));
        }
    }

    Databases = SdbInitDatabase(HID_DOS_PATHS | SDB_DATABASE_MAIN_SHIM, NULL);
    if (Databases)
    {
        BOOL Matched = SdbGetMatchingExe(Databases, ApplicationName, NULL, Environment, 0, Result ? Result : &Unwanted);

        if (SomeFlag2 && Matched && FileHandle != INVALID_HANDLE_VALUE)
            *SomeFlag2 = 1;
        SdbReleaseDatabase(Databases);
    }
    return TRUE;
}

static BOOL SdbpGetDatabaseKeyName(_In_ const GUID *Guid, _Out_ PUNICODE_STRING Name)
{
    WCHAR GuidString[GUID_STRING_LENGTH];

    if (!SdbGUIDToString(Guid, GuidString, _countof(GuidString)))
    {
        SHIM_ERR("The database identifier has no text form\n");
        return FALSE;
    }
    return NT_SUCCESS(RtlAppendUnicodeToString(Name, INSTALLED_DATABASES L"\\")) &&
           NT_SUCCESS(RtlAppendUnicodeToString(Name, GuidString));
}

static NTSTATUS SdbpCreateKey(_In_ PCUNICODE_STRING Name, _Out_ PHANDLE Key)
{
    OBJECT_ATTRIBUTES Attributes = RTL_CONSTANT_OBJECT_ATTRIBUTES(Name, OBJ_CASE_INSENSITIVE);
    NTSTATUS Status = NtCreateKey(Key,
                                  KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS | KEY_WRITE | Wow64QueryFlag(),
                                  &Attributes, 0, NULL, 0, NULL);

    if (!NT_SUCCESS(Status))
        SHIM_ERR("Unable to create key %wZ: 0x%lx\n", Name, Status);
    return Status;
}

static BOOL SdbpSetValue(
    _In_ HANDLE Key,
    _In_ PCWSTR Name,
    _In_ ULONG Type,
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ ULONG Size)
{
    UNICODE_STRING ValueName;
    NTSTATUS Status;

    RtlInitUnicodeString(&ValueName, Name);
    Status = NtSetValueKey(Key, &ValueName, 0, Type, (PVOID)Data, Size);
    if (!NT_SUCCESS(Status))
        SHIM_ERR("Unable to write %wZ: 0x%lx\n", &ValueName, Status);
    return NT_SUCCESS(Status);
}

static BOOL SdbpWriteRegistration(
    _In_ HANDLE Key,
    _In_ PCWSTR Path,
    _In_ DWORD Type,
    _In_opt_ PCWSTR Description,
    _In_opt_ const ULONGLONG *TimeStamp)
{
    ULARGE_INTEGER Time;

    if (TimeStamp)
    {
        Time.QuadPart = *TimeStamp;
    }
    else
    {
        FILETIME Now;

        GetSystemTimeAsFileTime(&Now);
        Time.LowPart = Now.dwLowDateTime;
        Time.HighPart = Now.dwHighDateTime;
    }

    return SdbpSetValue(Key, L"DatabasePath", REG_SZ, Path, SdbpStrsize(Path)) &&
           SdbpSetValue(Key, L"DatabaseInstallTimeStamp", REG_QWORD, &Time.QuadPart, sizeof(Time.QuadPart)) &&
           SdbpSetValue(Key, L"DatabaseType", REG_DWORD, &Type, sizeof(Type)) &&
           (!Description || SdbpSetValue(Key, L"DatabaseDescription", REG_SZ, Description, SdbpStrsize(Description)));
}

static BOOL SdbpRegisterDatabase(_In_ PDB Database, _In_ PCWSTR Path, _In_ DWORD Type, _In_opt_ const ULONGLONG *TimeStamp)
{
    static const UNICODE_STRING ParentName = RTL_CONSTANT_STRING(INSTALLED_DATABASES);
    DB_INFORMATION Information;
    UNICODE_STRING Name;
    WCHAR Buffer[MAX_PATH];
    HANDLE Parent, Key;
    BOOL Written;

    if (!SdbGetDatabaseInformation(Database, &Information) || !(Information.dwFlags & DB_INFO_FLAGS_VALID_GUID))
    {
        SHIM_ERR("%S has no identifier\n", Path);
        return FALSE;
    }

    RtlInitEmptyUnicodeString(&Name, Buffer, sizeof(Buffer));
    if (!SdbpGetDatabaseKeyName(&Information.Id, &Name) || !NT_SUCCESS(SdbpCreateKey(&ParentName, &Parent)))
        return FALSE;
    NtClose(Parent);

    if (!NT_SUCCESS(SdbpCreateKey(&Name, &Key)))
        return FALSE;
    Written = SdbpWriteRegistration(Key, Path, Type, Information.Description, TimeStamp);
    NtClose(Key);
    return Written;
}

BOOL WINAPI SdbRegisterDatabaseEx(
    _In_ LPCWSTR pszDatabasePath,
    _In_ DWORD dwDatabaseType,
    _In_opt_ const PULONGLONG pTimeStamp)
{
    PDB Database;
    BOOL Registered;

    /* TODO: expand the environment variables of the path */
    Database = SdbOpenDatabase(pszDatabasePath, DOS_PATH);
    if (!Database)
    {
        SHIM_ERR("%S is not registered, it cannot be opened\n", pszDatabasePath);
        return FALSE;
    }
    Registered = SdbpRegisterDatabase(Database, pszDatabasePath, dwDatabaseType, pTimeStamp);
    SdbCloseDatabase(Database);
    return Registered;
}

BOOL
WINAPI
SdbRegisterDatabase(
    _In_ LPCWSTR Path,
    _In_ DWORD DatabaseType)
{
    return SdbRegisterDatabaseEx(Path, DatabaseType, NULL);
}

BOOL
WINAPI
SdbUnregisterDatabase(
    _In_ const GUID *Id)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes = RTL_CONSTANT_OBJECT_ATTRIBUTES(&Name, OBJ_CASE_INSENSITIVE);
    WCHAR Buffer[MAX_PATH];
    NTSTATUS Status;
    HANDLE Key;

    RtlInitEmptyUnicodeString(&Name, Buffer, sizeof(Buffer));
    if (!SdbpGetDatabaseKeyName(Id, &Name))
        return FALSE;

    Status = NtOpenKey(&Key, DELETE | Wow64QueryFlag(), &Attributes);
    if (!NT_SUCCESS(Status))
    {
        SHIM_ERR("Unable to open %wZ: 0x%lx\n", &Name, Status);
        return FALSE;
    }

    Status = NtDeleteKey(Key);
    if (!NT_SUCCESS(Status))
        SHIM_ERR("Unable to delete %wZ: 0x%lx\n", &Name, Status);
    NtClose(Key);
    return NT_SUCCESS(Status);
}

BOOL
WINAPI
ShimDumpCache(
    _In_opt_ HWND Owner,
    _In_opt_ HINSTANCE Instance,
    _In_opt_ LPCSTR CommandLine,
    _In_ int ShowCommand)
{
    return BaseDumpAppcompatCache() ? TRUE : FALSE;
}

BOOL
WINAPI
ShimFlushCache(
    _In_opt_ HWND Owner,
    _In_opt_ HINSTANCE Instance,
    _In_opt_ LPCSTR CommandLine,
    _In_ int ShowCommand)
{
    return BaseFlushAppcompatCache() ? TRUE : FALSE;
}
