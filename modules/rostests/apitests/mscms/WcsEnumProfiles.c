/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the WCS color profile enumeration
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <stdio.h>
#include <windows.h>
#include <icm.h>

static BYTE Wcs[16384], Classic[16384];

static BOOL ListHas(const BYTE *List, PCWSTR Name)
{
    PCWSTR Entry;

    for (Entry = (PCWSTR)List; *Entry; Entry += wcslen(Entry) + 1)
    {
        if (!_wcsicmp(Entry, Name))
            return TRUE;
    }
    return FALSE;
}

static VOID CheckEnum(PCSTR What, WCS_PROFILE_MANAGEMENT_SCOPE Scope, ENUMTYPEW *Record)
{
    DWORD Size = 0, Count = 0, ClassicSize = sizeof(Classic), ClassicCount = 0, Listed = 0, Bytes;
    PCWSTR Entry, Previous = NULL;
    BOOL Sorted = TRUE;

    ok(WcsEnumColorProfilesSize(Scope, Record, &Size) && Size >= sizeof(WCHAR), "%s: size %lu\n", What, Size);
    memset(Wcs, 0xcc, sizeof(Wcs));
    ok(WcsEnumColorProfiles(Scope, Record, Wcs, sizeof(Wcs), &Count), "%s: enumeration failed %lu\n", What,
       GetLastError());
    ok(EnumColorProfilesW(NULL, Record, Classic, &ClassicSize, &ClassicCount) || !ClassicCount,
       "%s: classic enumeration failed\n", What);
    ok(Count == ClassicCount && ClassicSize == Size && !memcmp(Wcs, Classic, Size), "%s: %lu profiles, %lu classic\n",
       What, Count, ClassicCount);
    for (Entry = (PCWSTR)Wcs; *Entry; Entry += wcslen(Entry) + 1)
    {
        if (Previous && _wcsicmp(Previous, Entry) < 0)
            Sorted = FALSE;
        Previous = Entry;
        Listed++;
    }
    Bytes = (DWORD)((BYTE *)Entry - Wcs + sizeof(WCHAR));
    ok(Listed == Count && Bytes == Size, "%s: %lu names in %lu bytes\n", What, Listed, Bytes);
    ok(Sorted, "%s: names not in descending order\n", What);
    if (Size > sizeof(WCHAR))
    {
        Count = 77;
        SetLastError(0xdeadbeef);
        ok(!WcsEnumColorProfiles(Scope, Record, Wcs, Size - 2, &Count) && GetLastError() == ERROR_INSUFFICIENT_BUFFER &&
           Count == Listed, "%s: short buffer %lu %lu\n", What, GetLastError(), Count);
        ok(WcsEnumColorProfiles(Scope, Record, Wcs, Size, NULL), "%s: exact buffer without count\n", What);
    }
}

static BOOL PlaceFile(PCWSTR Directory, PCWSTR Name, PCWSTR Source)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Written;

    _snwprintf(Path, MAX_PATH - 1, L"%s\\%s", Directory, Name);
    Path[MAX_PATH - 1] = 0;
    if (Source)
        return CopyFileW(Source, Path, FALSE);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(File, "<?xml version=\"1.0\"?>", 21, &Written, NULL);
    CloseHandle(File);
    return TRUE;
}

static VOID RemoveFile(PCWSTR Directory, PCWSTR Name)
{
    WCHAR Path[MAX_PATH];

    _snwprintf(Path, MAX_PATH - 1, L"%s\\%s", Directory, Name);
    Path[MAX_PATH - 1] = 0;
    DeleteFileW(Path);
}

START_TEST(WcsEnumProfiles)
{
    WCHAR Directory[MAX_PATH], Icc[MAX_PATH];
    DWORD Length = sizeof(Directory), Size, Count;
    ENUMTYPEW Record;

    ok(GetColorDirectoryW(NULL, Directory, &Length), "GetColorDirectoryW failed\n");
    memset(&Record, 0, sizeof(Record));
    Record.dwSize = sizeof(Record);
    Record.dwVersion = ENUM_TYPE_VERSION;
    CheckEnum("system", WCS_PROFILE_MANAGEMENT_SCOPE_SYSTEM_WIDE, &Record);
    CheckEnum("user", WCS_PROFILE_MANAGEMENT_SCOPE_CURRENT_USER, &Record);
    Record.dwFields = ET_DEVICECLASS;
    Record.dwDeviceClass = CLASS_MONITOR;
    CheckEnum("monitors", WCS_PROFILE_MANAGEMENT_SCOPE_SYSTEM_WIDE, &Record);

    _snwprintf(Icc, MAX_PATH - 1, L"%s\\sRGB Color Space Profile.icm", Directory);
    Icc[MAX_PATH - 1] = 0;
    if (PlaceFile(Directory, L"LiberNT Test A.cdmp", NULL))
    {
        ok(PlaceFile(Directory, L"LiberNT Test B.gmmp", NULL), "gmmp not written\n");
        ok(PlaceFile(Directory, L"LiberNT Test C.icm", Icc), "icm not written\n");
        ok(PlaceFile(Directory, L"LiberNT Test D.txt", NULL), "txt not written\n");
        Record.dwFields = 0;
        CheckEnum("added", WCS_PROFILE_MANAGEMENT_SCOPE_SYSTEM_WIDE, &Record);
        ok(!ListHas(Wcs, L"LiberNT Test A.cdmp") && !ListHas(Wcs, L"LiberNT Test B.gmmp") &&
           ListHas(Wcs, L"LiberNT Test C.icm") && !ListHas(Wcs, L"LiberNT Test D.txt"), "added profiles\n");
        Record.dwFields = ET_DEVICECLASS;
        Record.dwDeviceClass = 0x12345678;
        CheckEnum("no class", WCS_PROFILE_MANAGEMENT_SCOPE_SYSTEM_WIDE, &Record);
        ok(!ListHas(Wcs, L"LiberNT Test A.cdmp") && !ListHas(Wcs, L"LiberNT Test C.icm"), "filtered profiles\n");
        RemoveFile(Directory, L"LiberNT Test A.cdmp");
        RemoveFile(Directory, L"LiberNT Test B.gmmp");
        RemoveFile(Directory, L"LiberNT Test C.icm");
        RemoveFile(Directory, L"LiberNT Test D.txt");
        Record.dwFields = 0;
        CheckEnum("removed", WCS_PROFILE_MANAGEMENT_SCOPE_SYSTEM_WIDE, &Record);
        ok(!ListHas(Wcs, L"LiberNT Test C.icm"), "profile still listed\n");
    }
    else
    {
        skip("the color directory is not writable\n");
    }

    Record.dwFields = 0;
    Record.dwVersion = 1;
    SetLastError(0xdeadbeef);
    ok(!WcsEnumColorProfilesSize(WCS_PROFILE_MANAGEMENT_SCOPE_SYSTEM_WIDE, &Record, &Size) &&
       GetLastError() == ERROR_INVALID_PARAMETER, "bad version\n");
    Record.dwVersion = ENUM_TYPE_VERSION;
    Record.dwSize = 4;
    SetLastError(0xdeadbeef);
    ok(!WcsEnumColorProfiles(WCS_PROFILE_MANAGEMENT_SCOPE_SYSTEM_WIDE, &Record, Wcs, sizeof(Wcs), &Count) &&
       GetLastError() == ERROR_INVALID_PARAMETER, "bad record size\n");
    Record.dwSize = sizeof(Record);
    SetLastError(0xdeadbeef);
    ok(!WcsEnumColorProfilesSize((WCS_PROFILE_MANAGEMENT_SCOPE)7, &Record, &Size) &&
       GetLastError() == ERROR_INVALID_PARAMETER, "bad scope\n");
    SetLastError(0xdeadbeef);
    ok(!WcsEnumColorProfiles(WCS_PROFILE_MANAGEMENT_SCOPE_SYSTEM_WIDE, NULL, Wcs, sizeof(Wcs), &Count) &&
       GetLastError() == ERROR_INVALID_PARAMETER, "no record\n");
    SetLastError(0xdeadbeef);
    ok(!WcsEnumColorProfilesSize(WCS_PROFILE_MANAGEMENT_SCOPE_SYSTEM_WIDE, &Record, NULL) &&
       GetLastError() == ERROR_INVALID_PARAMETER, "no size\n");
    Count = 77;
    SetLastError(0xdeadbeef);
    ok(!WcsEnumColorProfiles(WCS_PROFILE_MANAGEMENT_SCOPE_SYSTEM_WIDE, &Record, NULL, 100, &Count) &&
       GetLastError() == ERROR_INVALID_PARAMETER && Count == 77, "no buffer\n");
}
