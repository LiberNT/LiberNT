/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for long names in file system item ID lists
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"

static const BYTE MyComputerItem[] =
{
    0x14, 0x00, 0x1f, 0x50, 0xe0, 0x4f, 0xd0, 0x20, 0xea, 0x3a, 0x69, 0x10,
    0xa2, 0xd8, 0x08, 0x00, 0x2b, 0x30, 0x30, 0x9d
};

static const BYTE DriveItem[] =
{
    0x19, 0x00, 0x2f, 'C', ':', '\\', 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};

static PBYTE
AppendFileItem(PBYTE Out, BYTE Type, WORD Attributes, PCSTR ShortName,
               PCWSTR LongName, WORD Version, WORD NameOffset)
{
    WORD ShortBytes = (WORD)((strlen(ShortName) + 2) & ~1);
    WORD LongBytes = (WORD)((wcslen(LongName) + 1) * sizeof(WCHAR));
    WORD BlockOffset = 14 + ShortBytes;
    WORD BlockBytes = NameOffset + LongBytes + sizeof(WORD);
    WORD ItemBytes = BlockOffset + BlockBytes;
    PBYTE Block = Out + BlockOffset;

    ZeroMemory(Out, ItemBytes);
    CopyMemory(Out, &ItemBytes, sizeof(WORD));
    Out[2] = Type;
    CopyMemory(Out + 12, &Attributes, sizeof(WORD));
    CopyMemory(Out + 14, ShortName, strlen(ShortName));

    CopyMemory(Block, &BlockBytes, sizeof(WORD));
    CopyMemory(Block + 2, &Version, sizeof(WORD));
    *(UNALIGNED DWORD *)(Block + 4) = 0xbeef0004;
    CopyMemory(Block + 16, &NameOffset, sizeof(WORD));
    CopyMemory(Block + NameOffset, LongName, LongBytes);
    CopyMemory(Block + NameOffset + LongBytes, &BlockOffset, sizeof(WORD));

    return Out + ItemBytes;
}

static void
CheckPath(WORD Version, WORD NameOffset)
{
    BYTE Buffer[512];
    WCHAR Path[MAX_PATH] = L"";
    PBYTE Out = Buffer;
    BOOL Result;

    CopyMemory(Out, MyComputerItem, sizeof(MyComputerItem));
    Out += sizeof(MyComputerItem);
    CopyMemory(Out, DriveItem, sizeof(DriveItem));
    Out += sizeof(DriveItem);
    Out = AppendFileItem(Out, 0x31, FILE_ATTRIBUTE_DIRECTORY, "LNTLON~1",
                         L"LntLongFolderName", Version, NameOffset);
    Out = AppendFileItem(Out, 0x32, 0, "LNTLON~1.EXE",
                         L"LntLongFileName.exe", Version, NameOffset);
    ZeroMemory(Out, sizeof(WORD));

    Result = SHGetPathFromIDListW((PCIDLIST_ABSOLUTE)Buffer, Path);
    ok(Result, "version %u: SHGetPathFromIDListW failed\n", Version);
    ok(!_wcsicmp(Path, L"C:\\LntLongFolderName\\LntLongFileName.exe"),
       "version %u: got %s\n", Version, wine_dbgstr_w(Path));
}

START_TEST(ItemIDListLongName)
{
    HRESULT hr = CoInitialize(NULL);

    CheckPath(3, 20);
    CheckPath(9, 46);

    if (SUCCEEDED(hr))
        CoUninitialize();
}
