/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the version numbers the registry gives under Windows NT\CurrentVersion
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define CURRENT_VERSION_KEY L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion"

static
VOID
TestView(
    _In_ REGSAM View,
    _In_ PCSTR ViewName,
    _In_ ULONG Major,
    _In_ ULONG Minor,
    _Out_writes_(EditionCount) PWSTR Edition,
    _In_ DWORD EditionCount)
{
    DWORD Type, Data, Size;
    HKEY Key;
    LONG Error;

    Edition[0] = UNICODE_NULL;
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, CURRENT_VERSION_KEY, 0, KEY_QUERY_VALUE | View, &Key);
    ok(Error == ERROR_SUCCESS, "%s: RegOpenKeyExW returned %ld\n", ViewName, Error);
    if (Error != ERROR_SUCCESS)
        return;

    Data = MAXDWORD;
    Size = sizeof(Data);
    Error = RegQueryValueExW(Key, L"CurrentMajorVersionNumber", NULL, &Type, (PBYTE)&Data, &Size);
    ok(Error == ERROR_SUCCESS, "%s: CurrentMajorVersionNumber returned %ld\n", ViewName, Error);
    ok(Type == REG_DWORD && Size == sizeof(DWORD), "%s: CurrentMajorVersionNumber type %lu size %lu\n",
       ViewName, Type, Size);
    ok(Data == Major, "%s: CurrentMajorVersionNumber is %lu, expected %lu\n", ViewName, Data, Major);

    Data = MAXDWORD;
    Size = sizeof(Data);
    Error = RegQueryValueExW(Key, L"CurrentMinorVersionNumber", NULL, &Type, (PBYTE)&Data, &Size);
    ok(Error == ERROR_SUCCESS, "%s: CurrentMinorVersionNumber returned %ld\n", ViewName, Error);
    ok(Type == REG_DWORD && Size == sizeof(DWORD), "%s: CurrentMinorVersionNumber type %lu size %lu\n",
       ViewName, Type, Size);
    ok(Data == Minor, "%s: CurrentMinorVersionNumber is %lu, expected %lu\n", ViewName, Data, Minor);

    Size = EditionCount * sizeof(WCHAR);
    Error = RegQueryValueExW(Key, L"EditionID", NULL, &Type, (PBYTE)Edition, &Size);
    ok(Error == ERROR_SUCCESS, "%s: EditionID returned %ld\n", ViewName, Error);
    if (Error == ERROR_SUCCESS)
    {
        ok(Type == REG_SZ, "%s: EditionID type %lu\n", ViewName, Type);
        ok(Size >= 2 * sizeof(WCHAR) && Size % sizeof(WCHAR) == 0 && Edition[Size / sizeof(WCHAR) - 1] == UNICODE_NULL,
           "%s: EditionID size %lu\n", ViewName, Size);
        ok(Edition[0] != UNICODE_NULL, "%s: EditionID is empty\n", ViewName);
    }
    else
    {
        Edition[0] = UNICODE_NULL;
    }

    RegCloseKey(Key);
}

START_TEST(WindowsVersionValues)
{
    RTL_OSVERSIONINFOW Version = { sizeof(Version) };
    WCHAR NativeEdition[64], Wow64Edition[64];
    NTSTATUS Status;

    Status = RtlGetVersion(&Version);
    ok(Status == STATUS_SUCCESS, "RtlGetVersion returned 0x%08lx\n", Status);
    if (Status != STATUS_SUCCESS)
        return;

    TestView(KEY_WOW64_64KEY, "native", Version.dwMajorVersion, Version.dwMinorVersion,
             NativeEdition, ARRAYSIZE(NativeEdition));
    TestView(KEY_WOW64_32KEY, "32-bit", Version.dwMajorVersion, Version.dwMinorVersion,
             Wow64Edition, ARRAYSIZE(Wow64Edition));
    ok(!wcscmp(NativeEdition, Wow64Edition), "EditionID is %s natively and %s in the 32-bit view\n",
       wine_dbgstr_w(NativeEdition), wine_dbgstr_w(Wow64Edition));
}
