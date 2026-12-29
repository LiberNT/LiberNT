/*
 * PROJECT:     LiberNT Time Zone Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shows, lists and sets the time zone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <libernt/lntcmd.h>
#include <winreg.h>
#include <winuser.h>
#include <winnls.h>

#include "resource.h"

#define TZUTIL_INVALID_ZONE 516
#define TZUTIL_RETIRED_ZONE 520
#define DSTOFF_SUFFIX L"_dstoff"
#define ZONES_KEY L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Time Zones"
#define KEY_CHARS ARRAYSIZE(((DYNAMIC_TIME_ZONE_INFORMATION *)0)->TimeZoneKeyName)

typedef struct _ZONE_TZI
{
    LONG Bias;
    LONG StandardBias;
    LONG DaylightBias;
    SYSTEMTIME StandardDate;
    SYSTEMTIME DaylightDate;
} ZONE_TZI;
C_ASSERT(sizeof(ZONE_TZI) == 44);

typedef struct _ZONE
{
    WCHAR Key[KEY_CHARS];
    WCHAR Display[256];
    LONG Bias;
} ZONE, *PZONE;


typedef struct _ZONE_LANGUAGE_SEARCH
{
    LANGID Language;
    BOOL Found;
} ZONE_LANGUAGE_SEARCH, *PZONE_LANGUAGE_SEARCH;

static BOOL CALLBACK
ZoneStringLanguageProc(_In_ HMODULE Module, _In_ LPCWSTR Type, _In_ LPCWSTR Name, _In_ WORD Language,
                       _In_ LONG_PTR Param)
{
    PZONE_LANGUAGE_SEARCH Search = (PZONE_LANGUAGE_SEARCH)Param;

    if (PRIMARYLANGID(Language) == PRIMARYLANGID(Search->Language) || PRIMARYLANGID(Language) == LANG_NEUTRAL)
    {
        Search->Found = TRUE;
        return FALSE;
    }
    return TRUE;
}

static BOOL
MuiResourceMatchesLanguage(_In_ HKEY Key, _In_ PCWSTR MuiValue, _In_ PCWSTR SystemDirectory)
{
    WCHAR Value[512] = { 0 }, Expanded[512], ModulePath[1024];
    ZONE_LANGUAGE_SEARCH Search;
    DWORD Size = sizeof(Value) - sizeof(WCHAR), Type, Required;
    LONG Status, ResourceId;
    PCWSTR ModulePart;
    PWSTR Comma, End;
    HMODULE Module;
    BOOL Absolute;

    Status = RegQueryValueExW(Key, MuiValue, NULL, &Type, (PBYTE)Value, &Size);
    if (Status != ERROR_SUCCESS || (Type != REG_SZ && Type != REG_EXPAND_SZ) ||
        Size < 2 * sizeof(WCHAR) || Size % sizeof(WCHAR) || Value[0] != L'@')
        return TRUE;

    Required = ExpandEnvironmentStringsW(Value, Expanded, ARRAYSIZE(Expanded));
    if (!Required || Required > ARRAYSIZE(Expanded))
        return TRUE;

    Comma = wcsrchr(Expanded, L',');
    if (!Comma || Comma[1] != L'-')
        return TRUE;
    ResourceId = wcstol(Comma + 2, &End, 10);
    if (End == Comma + 2 || *End != UNICODE_NULL || ResourceId <= 0 || ResourceId > 0xffff)
        return TRUE;
    *Comma = UNICODE_NULL;
    ModulePart = Expanded + 1;
    if (!*ModulePart)
        return TRUE;

    Absolute = ModulePart[0] == L'\\' || ModulePart[0] == L'/' ||
               (((ModulePart[0] >= L'a' && ModulePart[0] <= L'z') ||
                 (ModulePart[0] >= L'A' && ModulePart[0] <= L'Z')) && ModulePart[1] == L':');
    if (Absolute || !SystemDirectory || !*SystemDirectory)
        _snwprintf(ModulePath, ARRAYSIZE(ModulePath), L"%ls", ModulePart);
    else if (SystemDirectory[wcslen(SystemDirectory) - 1] == L'\\')
        _snwprintf(ModulePath, ARRAYSIZE(ModulePath), L"%ls%ls", SystemDirectory, ModulePart);
    else
        _snwprintf(ModulePath, ARRAYSIZE(ModulePath), L"%ls\\%ls", SystemDirectory, ModulePart);
    ModulePath[ARRAYSIZE(ModulePath) - 1] = UNICODE_NULL;

    Module = LoadLibraryExW(ModulePath, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!Module)
        return TRUE;

    Search.Language = GetThreadUILanguage();
    if (!Search.Language || PRIMARYLANGID(Search.Language) == LANG_NEUTRAL)
        Search.Language = GetUserDefaultUILanguage();
    Search.Found = FALSE;
    EnumResourceLanguagesExW(Module, RT_STRING, MAKEINTRESOURCEW((UINT)ResourceId / 16 + 1),
                             ZoneStringLanguageProc, (LONG_PTR)&Search, RESOURCE_ENUM_LN | RESOURCE_ENUM_MUI, 0);
    FreeLibrary(Module);
    return Search.Found;
}

static VOID
ReadZoneString(_In_ HKEY Key, _In_ PCWSTR MuiValue, _In_ PCWSTR Value, _Out_writes_(Chars) PWSTR Buffer,
               _In_ DWORD Chars)
{
    WCHAR SystemDirectory[MAX_PATH];
    DWORD Size = (Chars - 1) * sizeof(WCHAR), Type, Required;
    UINT Length = GetSystemDirectoryW(SystemDirectory, ARRAYSIZE(SystemDirectory));

    if (Length && Length < ARRAYSIZE(SystemDirectory) &&
        MuiResourceMatchesLanguage(Key, MuiValue, SystemDirectory) &&
        RegLoadMUIStringW(Key, MuiValue, Buffer, Chars * sizeof(WCHAR), &Required, 0, SystemDirectory) == ERROR_SUCCESS)
        return;
    if (RegQueryValueExW(Key, Value, NULL, &Type, (PBYTE)Buffer, &Size) != ERROR_SUCCESS || Type != REG_SZ)
        Size = 0;
    Buffer[Size / sizeof(WCHAR)] = UNICODE_NULL;
}

static BOOL
ReadZoneTzi(_In_ HKEY Key, _Out_ ZONE_TZI *Tzi)
{
    DWORD Size = sizeof(*Tzi), Type;

    return RegQueryValueExW(Key, L"TZI", NULL, &Type, (PBYTE)Tzi, &Size) == ERROR_SUCCESS &&
           Type == REG_BINARY && Size == sizeof(*Tzi);
}

static BOOL
IsObsoleteZone(_In_ HKEY Key)
{
    DWORD Obsolete = 0, Size = sizeof(Obsolete), Type;

    return RegQueryValueExW(Key, L"IsObsolete", NULL, &Type, (PBYTE)&Obsolete, &Size) == ERROR_SUCCESS &&
           Type == REG_DWORD && Obsolete != 0;
}

static int __cdecl
CompareZones(_In_ const void *Left, _In_ const void *Right)
{
    const ZONE *First = Left, *Second = Right;

    if (First->Bias != Second->Bias)
        return First->Bias > Second->Bias ? -1 : 1;
    return lstrcmpW(First->Display, Second->Display);
}

static DWORD
ListZones(VOID)
{
    PZONE Zones = NULL, Grown;
    ULONG Count = 0, Capacity = 0, Index;
    WCHAR Name[KEY_CHARS];
    ZONE_TZI Tzi;
    HKEY Root, Key;
    DWORD Status, Length;

    Status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, ZONES_KEY, 0, KEY_READ, &Root);
    if (Status != ERROR_SUCCESS)
        return Status;
    for (Index = 0; ; Index++)
    {
        Length = ARRAYSIZE(Name);
        Status = RegEnumKeyExW(Root, Index, Name, &Length, NULL, NULL, NULL, NULL);
        if (Status == ERROR_MORE_DATA)
            continue;
        if (Status != ERROR_SUCCESS)
            break;
        if (RegOpenKeyExW(Root, Name, 0, KEY_READ, &Key) != ERROR_SUCCESS)
            continue;
        if (!IsObsoleteZone(Key) && ReadZoneTzi(Key, &Tzi))
        {
            if (Count == Capacity)
            {
                Grown = realloc(Zones, (Capacity + 64) * sizeof(*Zones));
                if (!Grown)
                {
                    RegCloseKey(Key);
                    Status = ERROR_NOT_ENOUGH_MEMORY;
                    break;
                }
                Zones = Grown;
                Capacity += 64;
            }
            wcscpy(Zones[Count].Key, Name);
            ReadZoneString(Key, L"MUI_Display", L"Display", Zones[Count].Display, ARRAYSIZE(Zones[Count].Display));
            Zones[Count].Bias = Tzi.Bias;
            Count++;
        }
        RegCloseKey(Key);
    }
    RegCloseKey(Root);
    if (Status == ERROR_NO_MORE_ITEMS)
    {
        Status = ERROR_SUCCESS;
        if (Count)
            qsort(Zones, Count, sizeof(*Zones), CompareZones);
        for (Index = 0; Index < Count; Index++)
            CmdPrint(STD_OUTPUT_HANDLE, L"%ls \n%ls\n\n", Zones[Index].Display, Zones[Index].Key);
    }
    free(Zones);
    return Status;
}

static DWORD
ShowZone(VOID)
{
    DYNAMIC_TIME_ZONE_INFORMATION Zone;

    if (GetDynamicTimeZoneInformation(&Zone) == TIME_ZONE_ID_INVALID)
        return GetLastError();
    CmdPrint(STD_OUTPUT_HANDLE, L"%ls%ls", Zone.TimeZoneKeyName, Zone.DynamicDaylightTimeDisabled ? DSTOFF_SUFFIX : L"");
    return ERROR_SUCCESS;
}

static BOOL
EnableTimeZonePrivilege(VOID)
{
    TOKEN_PRIVILEGES Privileges;
    HANDLE Token;
    BOOL Enabled;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return FALSE;
    Privileges.PrivilegeCount = 1;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    Enabled = LookupPrivilegeValueW(NULL, SE_TIME_ZONE_NAME, &Privileges.Privileges[0].Luid) &&
              AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) &&
              GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Enabled;
}

static BOOL
FindZoneKey(_In_ HKEY Root, _In_ PCWSTR Wanted, _Out_writes_(KEY_CHARS) PWSTR Name)
{
    DWORD Index, Length;
    LONG Status;

    for (Index = 0; ; Index++)
    {
        Length = KEY_CHARS;
        Status = RegEnumKeyExW(Root, Index, Name, &Length, NULL, NULL, NULL, NULL);
        if (Status == ERROR_MORE_DATA)
            continue;
        if (Status != ERROR_SUCCESS)
            return FALSE;
        if (!_wcsicmp(Name, Wanted))
            return TRUE;
    }
}

static DWORD
SetZone(_In_ PCWSTR Argument)
{
    DYNAMIC_TIME_ZONE_INFORMATION Zone;
    WCHAR Wanted[KEY_CHARS];
    size_t Length = wcslen(Argument), Suffix = wcslen(DSTOFF_SUFFIX);
    BOOL DstOff = FALSE, Found = FALSE;
    ZONE_TZI Tzi;
    HKEY Root, Key;

    ZeroMemory(&Zone, sizeof(Zone));
    if (Length > Suffix && !_wcsicmp(Argument + Length - Suffix, DSTOFF_SUFFIX))
    {
        DstOff = TRUE;
        Length -= Suffix;
    }
    if (Length && Length < ARRAYSIZE(Wanted) &&
        RegOpenKeyExW(HKEY_LOCAL_MACHINE, ZONES_KEY, 0, KEY_READ, &Root) == ERROR_SUCCESS)
    {
        wcsncpy(Wanted, Argument, Length);
        Wanted[Length] = UNICODE_NULL;
        if (FindZoneKey(Root, Wanted, Zone.TimeZoneKeyName) &&
            RegOpenKeyExW(Root, Zone.TimeZoneKeyName, 0, KEY_READ, &Key) == ERROR_SUCCESS)
        {
            if (IsObsoleteZone(Key))
            {
                RegCloseKey(Key);
                RegCloseKey(Root);
                CmdPrintResource(STD_OUTPUT_HANDLE, IDS_RETIRED_ZONE, Argument);
                return TZUTIL_RETIRED_ZONE;
            }
            Found = ReadZoneTzi(Key, &Tzi);
            ReadZoneString(Key, L"MUI_Std", L"Std", Zone.StandardName, ARRAYSIZE(Zone.StandardName));
            ReadZoneString(Key, L"MUI_Dlt", L"Dlt", Zone.DaylightName, ARRAYSIZE(Zone.DaylightName));
            RegCloseKey(Key);
        }
        RegCloseKey(Root);
    }
    if (!Found)
    {
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_BAD_ZONE, Argument);
        return TZUTIL_INVALID_ZONE;
    }

    Zone.Bias = Tzi.Bias;
    Zone.StandardBias = Tzi.StandardBias;
    Zone.DaylightBias = Tzi.DaylightBias;
    Zone.StandardDate = Tzi.StandardDate;
    Zone.DaylightDate = Tzi.DaylightDate;
    Zone.DynamicDaylightTimeDisabled = DstOff && Tzi.StandardDate.wMonth && Tzi.DaylightDate.wMonth;
    if (Zone.DynamicDaylightTimeDisabled)
    {
        ZeroMemory(&Zone.StandardDate, sizeof(Zone.StandardDate));
        ZeroMemory(&Zone.DaylightDate, sizeof(Zone.DaylightDate));
    }
    if (!EnableTimeZonePrivilege() || !SetDynamicTimeZoneInformation(&Zone))
    {
        DWORD Error = GetLastError();

        CmdPrintSystemError(Error);
        return Error;
    }
    return ERROR_SUCCESS;
}

int
wmain(int argc, WCHAR **argv)
{
    PCWSTR Option;
    int Expected;

    if (argc < 2)
    {
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_USAGE);
        return ERROR_INVALID_PARAMETER;
    }
    Option = argv[1];
    if (!_wcsicmp(Option, L"/?") || !_wcsicmp(Option, L"/g") || !_wcsicmp(Option, L"/l"))
        Expected = 2;
    else if (!_wcsicmp(Option, L"/s"))
        Expected = 3;
    else
    {
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_BAD_PARAMETER, Option);
        return ERROR_INVALID_PARAMETER;
    }
    if (argc != Expected)
    {
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_ARGUMENTS, Option);
        return ERROR_INVALID_PARAMETER;
    }

    if (!_wcsicmp(Option, L"/?"))
    {
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_USAGE);
        return ERROR_SUCCESS;
    }
    if (!_wcsicmp(Option, L"/g"))
        return ShowZone();
    if (!_wcsicmp(Option, L"/l"))
        return ListZones();
    return SetZone(argv[2]);
}
