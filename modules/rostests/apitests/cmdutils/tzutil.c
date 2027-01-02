/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the tzutil command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"
#include <winreg.h>

#define ZONES_KEY L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Time Zones"
#define BAD_PARAMETER(x) "TZUTIL: Invalid command line parameter " x ".\r\nUse TZUTIL /? for a list of valid parameters.\r\n"
#define ARGUMENTS(x) "TZUTIL: Invalid number of arguments for " x ".\r\nUse TZUTIL /? for a list of valid options.\r\n"
#define BAD_ZONE(x) "TZUTIL: Invalid time zone " x ".\r\nUse TZUTIL /l for a list of valid time zones.\r\n"
#define RETIRED_ZONE(x) "TZUTIL: Time zone " x " has been retired and cannot be set as the current time zone.\r\n"

typedef struct _ZONE
{
    WCHAR Key[128];
    WCHAR Display[256];
    LONG Bias;
} ZONE, *PZONE;

static ZONE Zones[400];
static CHAR ExpectedList[64 * 1024];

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
    Enabled = LookupPrivilegeValueW(NULL, L"SeTimeZonePrivilege", &Privileges.Privileges[0].Luid) &&
              AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) &&
              GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Enabled;
}

static int __cdecl
CompareZones(const void *Left, const void *Right)
{
    const ZONE *A = Left, *B = Right;

    if (A->Bias != B->Bias)
        return A->Bias > B->Bias ? -1 : 1;
    return lstrcmpW(A->Display, B->Display);
}

static DWORD
QueryDword(HKEY Key, PCWSTR Value)
{
    DWORD Data = 0, Size = sizeof(Data), Type;

    if (RegQueryValueExW(Key, Value, NULL, &Type, (PBYTE)&Data, &Size) || Type != REG_DWORD)
        return 0;
    return Data;
}

/* The zones tzutil /l shows: the ones not marked obsolete, by UTC offset from the west, then by display name */
static ULONG
ReadZones(VOID)
{
    HKEY Root, Key;
    DWORD Size, Type, Required;
    LONG Tzi[11];
    ULONG Count = 0, Index;
    WCHAR Name[128], Directory[MAX_PATH];
    UINT Length = GetSystemDirectoryW(Directory, ARRAYSIZE(Directory));

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, ZONES_KEY, 0, KEY_READ, &Root))
        return 0;
    for (Index = 0; Count < ARRAYSIZE(Zones) && RegEnumKeyW(Root, Index, Name, ARRAYSIZE(Name)) == ERROR_SUCCESS; Index++)
    {
        PZONE Zone = &Zones[Count];

        if (RegOpenKeyExW(Root, Name, 0, KEY_READ, &Key))
            continue;
        if (!QueryDword(Key, L"IsObsolete"))
        {
            wcscpy(Zone->Key, Name);
            if (!Length || Length >= ARRAYSIZE(Directory) ||
                RegLoadMUIStringW(Key, L"MUI_Display", Zone->Display, sizeof(Zone->Display), &Required, 0, Directory))
            {
                Size = sizeof(Zone->Display) - sizeof(WCHAR);
                if (RegQueryValueExW(Key, L"Display", NULL, &Type, (PBYTE)Zone->Display, &Size) || Type != REG_SZ)
                    Size = 0;
                Zone->Display[Size / sizeof(WCHAR)] = 0;
            }
            Size = sizeof(Tzi);
            Zone->Bias = !RegQueryValueExW(Key, L"TZI", NULL, &Type, (PBYTE)Tzi, &Size) && Size >= sizeof(LONG) ? Tzi[0] : 0;
            Count++;
        }
        RegCloseKey(Key);
    }
    RegCloseKey(Root);
    qsort(Zones, Count, sizeof(Zones[0]), CompareZones);
    return Count;
}

static VOID
TestObsoleteZone(PCWSTR Name, PCSTR Line)
{
    HKEY Key = NULL;
    WCHAR Path[256];

    _snwprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", ZONES_KEY, Name);
    Path[ARRAYSIZE(Path) - 1] = 0;
    ok(!RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ, &Key), "%ls is not in the registry\n", Name);
    if (Key)
    {
        ok(QueryDword(Key, L"IsObsolete") == 1, "%ls is not marked obsolete\n", Name);
        RegCloseKey(Key);
    }
    ok(!strstr(Output, Line), "tzutil /l lists the obsolete %ls\n", Name);
}

static VOID
TestList(VOID)
{
    ULONG Count, Index;
    size_t Used = 0, Diff;
    DWORD Result;

    Count = ReadZones();
    ok(Count > 100, "Only %lu time zones in the registry\n", Count);
    for (Index = 0; Index < Count && Used < sizeof(ExpectedList) - 512; Index++)
    {
        Used += _snprintf(ExpectedList + Used, sizeof(ExpectedList) - Used, "%ls \r\n%ls\r\n\r\n", Zones[Index].Display,
                          Zones[Index].Key);
    }
    Result = RunTool(L"tzutil", L"/l", NULL);
    ok(Result == 0, "tzutil /l returned %lu\n", Result);
    for (Diff = 0; ExpectedList[Diff] && ExpectedList[Diff] == Output[Diff]; Diff++)
        ;
    ok(ExpectedList[Diff] == Output[Diff], "tzutil /l differs at byte %Iu of %Iu: '%.80s' instead of '%.80s'\n", Diff,
       strlen(Output), Output + (Diff > 20 ? Diff - 20 : 0), ExpectedList + (Diff > 20 ? Diff - 20 : 0));
    ok(!strcmp(Errors, ""), "tzutil /l reported '%s'\n", Errors);
    TestObsoleteZone(L"Mid-Atlantic Standard Time", "\r\nMid-Atlantic Standard Time\r\n");
    TestObsoleteZone(L"Kamchatka Standard Time", "\r\nKamchatka Standard Time\r\n");
}

static BOOL
ReadKoreaDisplay(PSTR Display, size_t Size)
{
    PCSTR Begin, End;
    DWORD Result = RunTool(L"tzutil", L"/l", NULL);

    ok(Result == 0, "tzutil /l returned %lu\n", Result);
    End = strstr(Output, "\r\nKorea Standard Time\r\n");
    ok(End != NULL, "tzutil /l has no Korea Standard Time entry\n");
    if (!End)
        return FALSE;

    for (Begin = End; Begin > Output && Begin[-1] != '\n'; --Begin)
        ;
    if ((size_t)(End - Begin) >= Size)
    {
        ok(FALSE, "Korea display is too long: %Iu bytes\n", (size_t)(End - Begin));
        return FALSE;
    }

    memcpy(Display, Begin, End - Begin);
    Display[End - Begin] = '\0';
    return TRUE;
}

START_TEST(tzutil_list_names)
{
    static const WCHAR Plain[] = L"LiberNT plain Korea display";
    static const CHAR PlainRow[] = "LiberNT plain Korea display ";
    WCHAR Enable[2], Mui[256], RawDisplay[256], Directory[MAX_PATH], Rooted[512];
    CHAR Original[512], Current[512];
    DWORD MuiSize = sizeof(Mui), MuiType, RawSize = sizeof(RawDisplay), RawType;
    LONG Status;
    UINT Length;
    HKEY Key;

    if (GetEnvironmentVariableW(L"LIBERNT_TEST_TZUTIL_LIST_NAMES", Enable, ARRAYSIZE(Enable)) != 1 ||
        Enable[0] != L'1')
    {
        skip("Set LIBERNT_TEST_TZUTIL_LIST_NAMES=1 to test temporary changes to the Korea list entry\n");
        return;
    }

    Status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, ZONES_KEY L"\\Korea Standard Time", 0,
                           KEY_QUERY_VALUE | KEY_SET_VALUE, &Key);
    ok(Status == ERROR_SUCCESS, "Opening Korea Standard Time returned %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        return;

    Status = RegQueryValueExW(Key, L"Display", NULL, &RawType, (BYTE *)RawDisplay, &RawSize);
    ok(Status == ERROR_SUCCESS, "Reading Display returned %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        goto Close;
    Status = RegQueryValueExW(Key, L"MUI_Display", NULL, &MuiType, (BYTE *)Mui, &MuiSize);
    ok(Status == ERROR_SUCCESS, "Reading MUI_Display returned %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        goto Close;
    if ((MuiType != REG_SZ && MuiType != REG_EXPAND_SZ) ||
        MuiSize < sizeof(L"@tzres.dll,") || MuiSize % sizeof(WCHAR) ||
        Mui[MuiSize / sizeof(WCHAR) - 1] || _wcsnicmp(Mui, L"@tzres.dll,", 11) != 0)
    {
        skip("The installed Korea entry has no relative tzres.dll reference\n");
        goto Close;
    }

    Length = GetSystemDirectoryW(Directory, ARRAYSIZE(Directory));
    if (!Length || Length >= ARRAYSIZE(Directory) ||
        _snwprintf(Rooted, ARRAYSIZE(Rooted), L"@%ls\\%ls", Directory, Mui + 1) < 0)
    {
        ok(FALSE, "Building the rooted resource reference failed\n");
        goto Close;
    }
    if (!ReadKoreaDisplay(Original, sizeof(Original)))
        goto Close;

    Status = RegSetValueExW(Key, L"Display", 0, REG_SZ, (const BYTE *)Plain, sizeof(Plain));
    ok(Status == ERROR_SUCCESS, "Writing the plain Korea display returned %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        goto Close;

    if (ReadKoreaDisplay(Current, sizeof(Current)))
        ok(!strcmp(Current, Original), "The relative reference gave '%s', expected '%s'\n", Current, Original);

    Status = RegDeleteValueW(Key, L"MUI_Display");
    ok(Status == ERROR_SUCCESS, "Removing MUI_Display returned %ld\n", Status);
    if (Status == ERROR_SUCCESS && ReadKoreaDisplay(Current, sizeof(Current)))
        ok(!strcmp(Current, PlainRow), "Without MUI_Display the Korea row was '%s'\n", Current);

    Status = RegSetValueExW(Key, L"MUI_Display", 0, MuiType, (const BYTE *)Rooted, (lstrlenW(Rooted) + 1) * sizeof(WCHAR));
    ok(Status == ERROR_SUCCESS, "Writing the rooted MUI_Display returned %ld\n", Status);
    if (Status == ERROR_SUCCESS && ReadKoreaDisplay(Current, sizeof(Current)))
        ok(!strcmp(Current, PlainRow), "With a rooted MUI_Display the Korea row was '%s'\n", Current);

    Status = RegSetValueExW(Key, L"MUI_Display", 0, MuiType, (const BYTE *)Mui, MuiSize);
    ok(Status == ERROR_SUCCESS, "Restoring MUI_Display returned %ld\n", Status);
    Status = RegSetValueExW(Key, L"Display", 0, RawType, (const BYTE *)RawDisplay, RawSize);
    ok(Status == ERROR_SUCCESS, "Restoring Display returned %ld\n", Status);
    if (Status == ERROR_SUCCESS && ReadKoreaDisplay(Current, sizeof(Current)))
        ok(!strcmp(Current, Original), "After restoration the Korea row was '%s', expected '%s'\n", Current, Original);

Close:
    RegCloseKey(Key);
}

static VOID
TestListOrder(VOID)
{
    static const PCWSTR ZoneKeys[] =
    {
        ZONES_KEY L"\\Korea Standard Time",
        ZONES_KEY L"\\Tokyo Standard Time",
    };
    static const PCWSTR Labels[] = { L"apple time sample", L"Banana time sample" };
    static const PCWSTR ValueNames[] = { L"Display", L"MUI_Display" };
    struct
    {
        WCHAR Data[256];
        DWORD Size, Type;
    } Original[ARRAYSIZE(ZoneKeys)][ARRAYSIZE(ValueNames)];
    HKEY Keys[ARRAYSIZE(ZoneKeys)] = { 0 };
    ULONG Index, Value;
    LONG Status;
    DWORD Result;
    PCSTR Korea, Tokyo;

    for (Index = 0; Index < ARRAYSIZE(Keys); Index++)
    {
        Status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, ZoneKeys[Index], 0,
                               KEY_QUERY_VALUE | KEY_SET_VALUE, &Keys[Index]);
        ok(Status == ERROR_SUCCESS, "Opening %ls returned %ld\n", ZoneKeys[Index], Status);
        if (Status != ERROR_SUCCESS)
            goto Close;
        for (Value = 0; Value < ARRAYSIZE(ValueNames); Value++)
        {
            Original[Index][Value].Size = sizeof(Original[Index][Value].Data);
            Status = RegQueryValueExW(Keys[Index], ValueNames[Value], NULL, &Original[Index][Value].Type,
                                      (BYTE *)Original[Index][Value].Data, &Original[Index][Value].Size);
            ok(Status == ERROR_SUCCESS, "Reading %ls from %ls returned %ld\n",
               ValueNames[Value], ZoneKeys[Index], Status);
            if (Status != ERROR_SUCCESS)
                goto Close;
        }
    }

    for (Index = 0; Index < ARRAYSIZE(Keys); Index++)
    {
        Status = RegSetValueExW(Keys[Index], L"Display", 0, REG_SZ, (const BYTE *)Labels[Index],
                                (lstrlenW(Labels[Index]) + 1) * sizeof(WCHAR));
        ok(Status == ERROR_SUCCESS, "Setting Display on %ls returned %ld\n", ZoneKeys[Index], Status);
        if (Status != ERROR_SUCCESS)
            goto Restore;
        Status = RegDeleteValueW(Keys[Index], L"MUI_Display");
        ok(Status == ERROR_SUCCESS, "Removing MUI_Display from %ls returned %ld\n", ZoneKeys[Index], Status);
        if (Status != ERROR_SUCCESS)
            goto Restore;
    }
    Result = RunTool(L"tzutil", L"/l", NULL);
    ok(Result == 0, "tzutil /l returned %lu with equal-offset labels\n", Result);
    Korea = strstr(Output, "apple time sample \r\nKorea Standard Time\r\n");
    Tokyo = strstr(Output, "Banana time sample \r\nTokyo Standard Time\r\n");
    ok(Korea && Tokyo, "The two equal-offset labels were missing from tzutil /l\n");
    if (Korea && Tokyo)
        ok(Korea < Tokyo, "tzutil /l sorted Banana ahead of apple at the same offset\n");

Restore:
    for (Index = 0; Index < ARRAYSIZE(Keys); Index++)
    {
        for (Value = 0; Value < ARRAYSIZE(ValueNames); Value++)
        {
            Status = RegSetValueExW(Keys[Index], ValueNames[Value], 0, Original[Index][Value].Type,
                                    (const BYTE *)Original[Index][Value].Data, Original[Index][Value].Size);
            ok(Status == ERROR_SUCCESS, "Restoring %ls on %ls returned %ld\n",
               ValueNames[Value], ZoneKeys[Index], Status);
        }
    }
Close:
    for (Index = 0; Index < ARRAYSIZE(Keys); Index++)
    {
        if (Keys[Index])
            RegCloseKey(Keys[Index]);
    }
}

#define TEST_MUI_MODULE L"lnttzlang.dll"

#define LANGUAGE_VALUE_COUNT 6

static const PCWSTR LanguageValueNames[LANGUAGE_VALUE_COUNT] =
{
    L"Std", L"Dlt", L"Display", L"MUI_Std", L"MUI_Dlt", L"MUI_Display"
};

typedef struct _ZONE_VALUE_BACKUP
{
    LONG Status;
    DWORD Type;
    DWORD Size;
    BYTE Data[512];
} ZONE_VALUE_BACKUP;

typedef struct _PREPARED_ZONE
{
    HKEY Key;
    ZONE_VALUE_BACKUP Values[LANGUAGE_VALUE_COUNT];
} PREPARED_ZONE;

static VOID
RestorePreparedZone(PREPARED_ZONE *Prepared)
{
    UINT Index;

    if (!Prepared->Key)
        return;
    for (Index = 0; Index < LANGUAGE_VALUE_COUNT; Index++)
    {
        ZONE_VALUE_BACKUP *Backup = &Prepared->Values[Index];
        LONG Status;

        if (Backup->Status == ERROR_SUCCESS)
        {
            Status = RegSetValueExW(Prepared->Key, LanguageValueNames[Index], 0, Backup->Type, Backup->Data, Backup->Size);
            ok(Status == ERROR_SUCCESS, "Restoring %ls returned %ld\n", LanguageValueNames[Index], Status);
        }
        else
        {
            Status = RegDeleteValueW(Prepared->Key, LanguageValueNames[Index]);
            ok(Status == ERROR_SUCCESS || Status == ERROR_FILE_NOT_FOUND,
               "Removing replacement %ls returned %ld\n", LanguageValueNames[Index], Status);
        }
    }
    RegCloseKey(Prepared->Key);
    Prepared->Key = NULL;
}

static LONG
WriteZoneString(HKEY Key, PCWSTR Name, PCWSTR Text)
{
    return RegSetValueExW(Key, Name, 0, REG_SZ, (const BYTE *)Text, (lstrlenW(Text) + 1) * sizeof(WCHAR));
}

static BOOL
PrepareRealZone(PCWSTR Name, UINT BaseId, PCWSTR PlainTag, PREPARED_ZONE *Prepared)
{
    static const PCWSTR PlainNames[3] = { L"Std", L"Dlt", L"Display" };
    static const PCWSTR PlainFormats[3] = { L"PLAIN-%ls-STD", L"PLAIN-%ls-DLT", L"PLAIN-%ls-DISPLAY" };
    static const PCWSTR MuiNames[3] = { L"MUI_Std", L"MUI_Dlt", L"MUI_Display" };
    WCHAR Path[512], Text[128];
    LONG Status = ERROR_SUCCESS;
    UINT Index;

    ZeroMemory(Prepared, sizeof(*Prepared));
    _snwprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", ZONES_KEY, Name);
    Path[ARRAYSIZE(Path) - 1] = 0;
    Status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Prepared->Key);
    ok(Status == ERROR_SUCCESS, "Opening %ls returned %ld\n", Path, Status);
    if (Status != ERROR_SUCCESS)
        return FALSE;

    for (Index = 0; Index < LANGUAGE_VALUE_COUNT; Index++)
    {
        ZONE_VALUE_BACKUP *Backup = &Prepared->Values[Index];

        Backup->Size = sizeof(Backup->Data);
        Backup->Status = RegQueryValueExW(Prepared->Key, LanguageValueNames[Index], NULL,
                                          &Backup->Type, Backup->Data, &Backup->Size);
    }
    for (Index = 0; Status == ERROR_SUCCESS && Index < 3; Index++)
    {
        _snwprintf(Text, ARRAYSIZE(Text), PlainFormats[Index], PlainTag);
        Text[ARRAYSIZE(Text) - 1] = 0;
        Status = WriteZoneString(Prepared->Key, PlainNames[Index], Text);
        ok(Status == ERROR_SUCCESS, "Writing %ls on %ls returned %ld\n", PlainNames[Index], Name, Status);
    }
    for (Index = 0; Status == ERROR_SUCCESS && Index < 3; Index++)
    {
        _snwprintf(Text, ARRAYSIZE(Text), L"@%ls,-%u", TEST_MUI_MODULE, BaseId + Index);
        Text[ARRAYSIZE(Text) - 1] = 0;
        Status = WriteZoneString(Prepared->Key, MuiNames[Index], Text);
        ok(Status == ERROR_SUCCESS, "Writing %ls on %ls returned %ld\n", MuiNames[Index], Name, Status);
    }
    if (Status != ERROR_SUCCESS)
    {
        RestorePreparedZone(Prepared);
        return FALSE;
    }
    return TRUE;
}

static BOOL
GetLanguageFixturePath(PWSTR DllPath, DWORD Chars)
{
    WCHAR Module[MAX_PATH];
    PWSTR Slash;

    if (!GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module)))
        return FALSE;
    Slash = wcsrchr(Module, L'\\');
    if (!Slash)
        return FALSE;
    Slash[1] = UNICODE_NULL;
    return _snwprintf(DllPath, Chars, L"%lscmdutils_tzlang.dll", Module) > 0 &&
           GetFileAttributesW(DllPath) != INVALID_FILE_ATTRIBUTES;
}


static BOOL
InstallLanguageFixture(PCWSTR Source)
{
    WCHAR SystemDirectory[MAX_PATH], Target[MAX_PATH];
    UINT Length;
    BOOL Copied;

    Length = GetSystemDirectoryW(SystemDirectory, ARRAYSIZE(SystemDirectory));
    ok(Length && Length < ARRAYSIZE(SystemDirectory), "GetSystemDirectoryW returned %u\n", Length);
    if (!Length || Length >= ARRAYSIZE(SystemDirectory))
        return FALSE;
    _snwprintf(Target, ARRAYSIZE(Target), L"%ls\\%ls", SystemDirectory, TEST_MUI_MODULE);
    Target[ARRAYSIZE(Target) - 1] = 0;
    Copied = CopyFileW(Source, Target, TRUE);
    ok(Copied, "Copying the fixture to %ls failed: %lu\n", Target, GetLastError());
    if (Copied)
        trace("Installed language fixture at %ls\n", Target);
    return Copied;
}

static VOID
RemoveLanguageFixture(VOID)
{
    WCHAR SystemDirectory[MAX_PATH], Target[MAX_PATH];
    UINT Length;

    Length = GetSystemDirectoryW(SystemDirectory, ARRAYSIZE(SystemDirectory));
    if (!Length || Length >= ARRAYSIZE(SystemDirectory))
        return;
    _snwprintf(Target, ARRAYSIZE(Target), L"%ls\\%ls", SystemDirectory, TEST_MUI_MODULE);
    Target[ARRAYSIZE(Target) - 1] = 0;
    SetFileAttributesW(Target, FILE_ATTRIBUTE_NORMAL);
    for (Length = 0; Length < 20; Length++)
    {
        if (DeleteFileW(Target) || GetLastError() == ERROR_FILE_NOT_FOUND)
            break;
        Sleep(100);
    }
    ok(Length < 20, "Deleting %ls failed: %lu\n", Target, GetLastError());
}

static VOID
CheckLanguageZoneNames(PCWSTR Name, PCWSTR ExpectedStandard, PCWSTR ExpectedDaylight)
{
    DYNAMIC_TIME_ZONE_INFORMATION Zone;
    WCHAR Arguments[160];
    DWORD Result;

    _snwprintf(Arguments, ARRAYSIZE(Arguments), L"/s \"%ls\"", Name);
    Arguments[ARRAYSIZE(Arguments) - 1] = 0;
    Result = RunTool(L"tzutil", Arguments, NULL);
    ok(Result == 0, "tzutil %ls returned %lu\n", Arguments, Result);
    ok(!strcmp(Output, ""), "tzutil %ls wrote '%s'\n", Arguments, Output);
    ok(!strcmp(Errors, ""), "tzutil %ls reported '%s'\n", Arguments, Errors);
    ok(GetDynamicTimeZoneInformation(&Zone) != TIME_ZONE_ID_INVALID, "GetDynamicTimeZoneInformation failed: %lu\n",
       GetLastError());
    if (!lstrcmpW(Zone.TimeZoneKeyName, Name))
    {
        ok(!lstrcmpW(Zone.StandardName, ExpectedStandard), "%ls standard name is %s, expected %s\n",
           Name, wine_dbgstr_w(Zone.StandardName), wine_dbgstr_w(ExpectedStandard));
        ok(!lstrcmpW(Zone.DaylightName, ExpectedDaylight), "%ls daylight name is %s, expected %s\n",
           Name, wine_dbgstr_w(Zone.DaylightName), wine_dbgstr_w(ExpectedDaylight));
    }
    else
        ok(FALSE, "tzutil %ls set %ls\n", Arguments, Zone.TimeZoneKeyName);
}

START_TEST(tzutil_language_fallback)
{
    static const WCHAR MatchZone[] = L"Tokyo Standard Time";
    static const WCHAR FallbackZone[] = L"Central Europe Standard Time";
    PREPARED_ZONE MatchPrepared = {0}, FallbackPrepared = {0};
    DYNAMIC_TIME_ZONE_INFORMATION Saved;
    WCHAR DllPath[MAX_PATH];
    DWORD Result;
    BOOL MatchCreated = FALSE, FallbackCreated = FALSE, FixtureInstalled = FALSE;

    ok(GetDynamicTimeZoneInformation(&Saved) != TIME_ZONE_ID_INVALID, "GetDynamicTimeZoneInformation failed: %lu\n",
       GetLastError());
    if (!GetLanguageFixturePath(DllPath, ARRAYSIZE(DllPath)))
    {
        ok(FALSE, "The cmdutils_tzlang.dll fixture is missing next to the test\n");
        return;
    }

    FixtureInstalled = InstallLanguageFixture(DllPath);
    if (FixtureInstalled)
    {
        MatchCreated = PrepareRealZone(MatchZone, 101, L"MATCH", &MatchPrepared);
        FallbackCreated = PrepareRealZone(FallbackZone, 201, L"FALLBACK", &FallbackPrepared);
    }
    if (MatchCreated && FallbackCreated)
    {
        CHAR MatchRow[256], FallbackRow[256];

        Result = RunTool(L"tzutil", L"/l", NULL);
        ok(Result == 0, "tzutil /l returned %lu\n", Result);
        _snprintf(MatchRow, sizeof(MatchRow), "RES-MATCH-DISPLAY \r\n%ls\r\n", MatchZone);
        MatchRow[sizeof(MatchRow) - 1] = 0;
        _snprintf(FallbackRow, sizeof(FallbackRow), "PLAIN-FALLBACK-DISPLAY \r\n%ls\r\n", FallbackZone);
        FallbackRow[sizeof(FallbackRow) - 1] = 0;
        ok(strstr(Output, MatchRow) != NULL, "tzutil /l has no matching-resource row '%s'\n", MatchRow);
        ok(strstr(Output, FallbackRow) != NULL, "tzutil /l has no fallback-resource row '%s'\n", FallbackRow);
        ok(!strcmp(Errors, ""), "tzutil /l reported '%s'\n", Errors);

        CheckLanguageZoneNames(MatchZone, L"RES-MATCH-STD", L"RES-MATCH-DLT");
        CheckLanguageZoneNames(FallbackZone, L"PLAIN-FALLBACK-STD", L"PLAIN-FALLBACK-DLT");
    }

    ok(EnableTimeZonePrivilege(), "Cannot enable the time zone privilege: %lu\n", GetLastError());
    ok(SetDynamicTimeZoneInformation(&Saved), "Cannot restore the time zone: %lu\n", GetLastError());
    RestorePreparedZone(&MatchPrepared);
    RestorePreparedZone(&FallbackPrepared);
    if (FixtureInstalled)
        RemoveLanguageFixture();
}

static VOID
TestGet(PCWSTR Option, PCSTR What)
{
    DYNAMIC_TIME_ZONE_INFORMATION Zone;
    CHAR Expected[160];
    DWORD Result;

    ok(GetDynamicTimeZoneInformation(&Zone) != TIME_ZONE_ID_INVALID, "GetDynamicTimeZoneInformation failed: %lu\n",
       GetLastError());
    _snprintf(Expected, sizeof(Expected), "%ls%s", Zone.TimeZoneKeyName, Zone.DynamicDaylightTimeDisabled ? "_dstoff" : "");
    Expected[sizeof(Expected) - 1] = 0;
    Result = RunTool(L"tzutil", Option, NULL);
    ok(Result == 0, "%s: tzutil %ls returned %lu\n", What, Option, Result);
    ok(!strcmp(Output, Expected), "%s: tzutil %ls wrote '%s', expected '%s'\n", What, Option, Output, Expected);
    ok(!strcmp(Errors, ""), "%s: tzutil %ls reported '%s'\n", What, Option, Errors);
}

static VOID
TestWow64Executable(VOID)
{
    static const WCHAR FileName[] = L"\\tzutil.exe";
    WCHAR Path[MAX_PATH];
    BOOL Wow64 = FALSE;
    UINT Length;
    DWORD Type;

    if (!IsWow64Process(GetCurrentProcess(), &Wow64))
    {
        ok(FALSE, "IsWow64Process failed with %lu\n", GetLastError());
        return;
    }
    if (!Wow64)
        return;

    Length = GetSystemWow64DirectoryW(Path, ARRAYSIZE(Path));
    ok(Length && Length <= ARRAYSIZE(Path) - ARRAYSIZE(FileName),
       "GetSystemWow64DirectoryW returned %u\n", Length);
    if (!Length || Length > ARRAYSIZE(Path) - ARRAYSIZE(FileName))
        return;

    memcpy(Path + Length, FileName, sizeof(FileName));
    if (!GetBinaryTypeW(Path, &Type))
    {
        ok(FALSE, "GetBinaryTypeW failed for the WoW64 tzutil.exe with %lu\n", GetLastError());
        return;
    }
    ok(Type == SCS_32BIT_BINARY, "The WoW64 tzutil.exe has binary type %lu\n", Type);
}

static VOID
TestSet(PCWSTR Argument, PCWSTR KeyName, BOOL DstOff, WORD StandardMonth, WORD DaylightMonth)
{
    DYNAMIC_TIME_ZONE_INFORMATION Zone;
    WCHAR Arguments[128];
    DWORD Result;

    _snwprintf(Arguments, ARRAYSIZE(Arguments), L"/s \"%ls\"", Argument);
    Arguments[ARRAYSIZE(Arguments) - 1] = 0;
    Result = RunTool(L"tzutil", Arguments, NULL);
    ok(Result == 0, "tzutil %ls returned %lu\n", Arguments, Result);
    ok(!strcmp(Output, ""), "tzutil %ls wrote '%s'\n", Arguments, Output);
    ok(!strcmp(Errors, ""), "tzutil %ls reported '%s'\n", Arguments, Errors);
    ok(GetDynamicTimeZoneInformation(&Zone) != TIME_ZONE_ID_INVALID, "GetDynamicTimeZoneInformation failed: %lu\n",
       GetLastError());
    ok(!wcscmp(Zone.TimeZoneKeyName, KeyName), "tzutil %ls set %ls\n", Arguments, Zone.TimeZoneKeyName);
    ok(Zone.DynamicDaylightTimeDisabled == DstOff, "tzutil %ls left daylight time disabled %u\n", Arguments,
       Zone.DynamicDaylightTimeDisabled);
    ok(Zone.StandardDate.wMonth == StandardMonth, "tzutil %ls set standard time in month %u\n", Arguments,
       Zone.StandardDate.wMonth);
    ok(Zone.DaylightDate.wMonth == DaylightMonth, "tzutil %ls set daylight time in month %u\n", Arguments,
       Zone.DaylightDate.wMonth);
    TestGet(L"/g", "after /s");
}

START_TEST(tzutil)
{
    static const TOOL_TEST Tests[] =
    {
        { L"/x", ERROR_INVALID_PARAMETER, BAD_PARAMETER("/x"), "" },
        { L"-g", ERROR_INVALID_PARAMETER, BAD_PARAMETER("-g"), "" },
        { L"/s", ERROR_INVALID_PARAMETER, ARGUMENTS("/s"), "" },
        { L"/s Pacific Standard Time", ERROR_INVALID_PARAMETER, ARGUMENTS("/s"), "" },
        { L"/g /l", ERROR_INVALID_PARAMETER, ARGUMENTS("/g"), "" },
        { L"/G x", ERROR_INVALID_PARAMETER, ARGUMENTS("/G"), "" },
        { L"/l x", ERROR_INVALID_PARAMETER, ARGUMENTS("/l"), "" },
        { L"/? x", ERROR_INVALID_PARAMETER, ARGUMENTS("/?"), "" },
        { L"/s \"No Such Zone\"", 516, BAD_ZONE("No Such Zone"), "" },
        { L"/s \"No Such Zone_dstoff\"", 516, BAD_ZONE("No Such Zone_dstoff"), "" },
    };
    static const TOOL_TEST Retired[] =
    {
        { L"/s \"Mid-Atlantic Standard Time\"", 520, RETIRED_ZONE("Mid-Atlantic Standard Time"), "" },
        { L"/g", 0, "UTC", "" },
        { L"/s \"Kamchatka Standard Time_dstoff\"", 520, RETIRED_ZONE("Kamchatka Standard Time_dstoff"), "" },
        { L"/g", 0, "UTC", "" },
    };
    DYNAMIC_TIME_ZONE_INFORMATION Saved;
    WCHAR ListOrder[2];
    DWORD Result;

    if (GetEnvironmentVariableW(L"LIBERNT_TEST_TZUTIL_LIST_ORDER", ListOrder, ARRAYSIZE(ListOrder)) == 1 &&
        ListOrder[0] == L'1')
    {
        TOKEN_ELEVATION Elevation;
        HANDLE Token;
        DWORD Size;

        trace("List order context: thread locale %04lx, user locale %04lx, UI language %04x\n",
              GetThreadLocale(), GetUserDefaultLCID(), GetUserDefaultUILanguage());
        if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        {
            if (GetTokenInformation(Token, TokenElevation, &Elevation, sizeof(Elevation), &Size))
                trace("List order token elevation: %lu\n", Elevation.TokenIsElevated);
            else
                trace("Could not query list order token elevation: %lu\n", GetLastError());
            CloseHandle(Token);
        }
        else
            trace("Could not open the list order token: %lu\n", GetLastError());

        TestListOrder();
        return;
    }

    ok(GetDynamicTimeZoneInformation(&Saved) != TIME_ZONE_ID_INVALID, "GetDynamicTimeZoneInformation failed: %lu\n",
       GetLastError());
    TestGet(L"/g", "start");
    TestGet(L"/G", "start");
    if (GetEnvironmentVariableW(L"LIBERNT_TEST_TZUTIL_LAUNCH_ONLY", NULL, 0))
    {
        TestWow64Executable();
        return;
    }
    TestList();

    Result = RunTool(L"tzutil", L"/?", NULL);
    ok(Result == 0, "tzutil /? returned %lu\n", Result);
    ok(strlen(Output) > 100, "tzutil /? wrote %Iu bytes\n", strlen(Output));
    Result = RunTool(L"tzutil", L"", NULL);
    ok(Result == ERROR_INVALID_PARAMETER, "tzutil returned %lu\n", Result);
    ok(strlen(Output) > 100, "tzutil wrote %Iu bytes\n", strlen(Output));
    CheckTool(L"tzutil", Tests, ARRAYSIZE(Tests));

    TestSet(L"UTC", L"UTC", FALSE, 0, 0);
    CheckTool(L"tzutil", Retired, ARRAYSIZE(Retired));
    TestSet(L"UTC_dstoff", L"UTC", FALSE, 0, 0);
    TestSet(L"Pacific Standard Time", L"Pacific Standard Time", FALSE, 11, 3);
    TestSet(L"Pacific Standard Time_dstoff", L"Pacific Standard Time", TRUE, 0, 0);
    TestSet(L"India Standard Time_dstoff", L"India Standard Time", FALSE, 0, 0);
    TestSet(L"pacific standard time", L"Pacific Standard Time", FALSE, 11, 3);

    ok(EnableTimeZonePrivilege(), "Cannot enable the time zone privilege: %lu\n", GetLastError());
    ok(SetDynamicTimeZoneInformation(&Saved), "Cannot restore the time zone: %lu\n", GetLastError());
}
