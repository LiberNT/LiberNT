/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The zone a file came from is found with paths of every length
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <shellutils.h>
#include <shobjidl.h>
#include <propkey.h>
#include <strsafe.h>

static WCHAR s_Folder[MAX_PATH];

static BOOL
MakeFile(PCWSTR Path, const void *Data, DWORD Size)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD Written = 0;
    BOOL IsWritten;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    IsWritten = WriteFile(File, Data, Size, &Written, NULL) && Written == Size;
    CloseHandle(File);
    return IsWritten;
}

/* A file from the internet zone stays one, however long its path is */
static void
TestZone(ULONG Length)
{
    static const char Zone[] = "[ZoneTransfer]\r\nZoneId=3\r\n";
    CComPtr<IShellItem2> Item;
    WCHAR Path[MAX_PATH], Stream[MAX_PATH + 32];
    ULONG Found = 0;
    size_t Used;

    StringCchPrintfW(Path, _countof(Path), L"%s\\", s_Folder);
    for (Used = wcslen(Path); Used < Length - 4; Used++)
        Path[Used] = L'n';
    StringCchCopyW(Path + Used, _countof(Path) - Used, L".txt");
    ok_int((int)wcslen(Path), (int)Length);
    ok(MakeFile(Path, "text", 4), "%lu: error %lu\n", Length, GetLastError());
    StringCchPrintfW(Stream, _countof(Stream), L"\\\\?\\%s:Zone.Identifier", Path);
    ok(MakeFile(Stream, Zone, sizeof(Zone) - 1), "%lu: error %lu\n", Length, GetLastError());

    ok_hr(SHCreateItemFromParsingName(Path, NULL, IID_PPV_ARG(IShellItem2, &Item)), S_OK);
    if (Item)
    {
        ok_hr(Item->GetUInt32(PKEY_ZoneIdentifier, &Found), S_OK);
        ok(Found == 3, "%lu characters: zone %lu\n", Length, Found);
    }
    Item.Release();
    ok(DeleteFileW(Path), "%lu: error %lu\n", Length, GetLastError());
}

START_TEST(ShellItemZone)
{
    WCHAR Temp[MAX_PATH];

    ok_hr(CoInitialize(NULL), S_OK);
    GetTempPathW(_countof(Temp), Temp);
    GetLongPathNameW(Temp, Temp, _countof(Temp));
    StringCchPrintfW(s_Folder, _countof(s_Folder), L"%slntzone%lx", Temp, GetCurrentProcessId());
    ok(CreateDirectoryW(s_Folder, NULL), "error %lu\n", GetLastError());
    TestZone(100);
    TestZone(243);
    TestZone(244);
    TestZone(250);
    TestZone(259);
    RemoveDirectoryW(s_Folder);
    CoUninitialize();
}
