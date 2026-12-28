/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that programs Windows 11 no longer has are gone with their registrations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winreg.h>
#include <stdio.h>

static BOOL
KeyExists(HKEY Root, PCWSTR Path)
{
    HKEY Key;

    if (RegOpenKeyExW(Root, Path, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(Key);
    return TRUE;
}

START_TEST(LegacyPrograms)
{
    static const PCWSTR Programs[] =
    {
        L"bootok.exe", L"cards.dll", L"clipbrd.exe", L"conime.exe", L"drwtsn32.exe", L"progman.exe", L"setup16.exe",
        L"sndrec32.exe", L"sol.exe", L"spider.exe", L"telnetd.exe", L"tftpd.exe", L"winmine.exe", L"wordpad.exe",
        L"write.exe"
    };
    static const PCWSTR Classes[] =
    {
        L".clp", L"clpfile", L"rtffile", L"Applications\\clipbrd.exe", L"Applications\\wordpad.exe",
        L"*\\OpenWithList\\wordpad.exe", L"SystemFileAssociations\\text\\OpenWithList\\wordpad.exe"
    };
    static const PCWSTR MachineKeys[] =
    {
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\wordpad.exe",
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\write.exe",
        L"SYSTEM\\CurrentControlSet\\Services\\telnetd"
    };
    WCHAR Directory[MAX_PATH], Path[MAX_PATH + 32], Value[64];
    DWORD Size;
    LONG Error;
    ULONG i;

    GetSystemDirectoryW(Directory, ARRAYSIZE(Directory));
    for (i = 0; i < ARRAYSIZE(Programs); ++i)
    {
        _snwprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", Directory, Programs[i]);
        ok(GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES, "%ls exists\n", Path);
    }
    for (i = 0; i < ARRAYSIZE(Classes); ++i)
        ok(!KeyExists(HKEY_CLASSES_ROOT, Classes[i]), "HKCR\\%ls exists\n", Classes[i]);
    for (i = 0; i < ARRAYSIZE(MachineKeys); ++i)
        ok(!KeyExists(HKEY_LOCAL_MACHINE, MachineKeys[i]), "HKLM\\%ls exists\n", MachineKeys[i]);

    Size = sizeof(Value);
    Error = RegGetValueW(HKEY_CLASSES_ROOT, L".rtf", NULL, RRF_RT_REG_SZ, NULL, Value, &Size);
    ok(Error == ERROR_FILE_NOT_FOUND, ".rtf has a file type, error %ld\n", Error);
    Size = sizeof(Value);
    Error = RegGetValueW(HKEY_CLASSES_ROOT, L".rtf", L"PerceivedType", RRF_RT_REG_SZ, NULL, Value, &Size);
    ok(Error == ERROR_SUCCESS && !wcscmp(Value, L"document"), "the perceived type of .rtf gives error %ld\n", Error);

    ok(ExpandEnvironmentStringsW(L"%ProgramFiles%\\Internet Explorer\\iexplore.exe", Path, ARRAYSIZE(Path)) != 0 &&
       GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES, "%ls is missing\n", Path);
}
