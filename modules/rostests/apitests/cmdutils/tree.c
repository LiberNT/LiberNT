/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the volume serial number in tree output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

START_TEST(tree)
{
    WCHAR Image[MAX_PATH], Root[MAX_PATH], FileSystem[MAX_PATH + 1], Arguments[8];
    CHAR Expected[64];
    PCSTR EndOfHeader;
    DWORD Length, Serial, Result;

    if (!IsEnglish())
    {
        skip("The tree banner checks require an English UI\n");
        return;
    }

    Length = GetModuleFileNameW(NULL, Image, ARRAYSIZE(Image));
    if (!Length || Length >= ARRAYSIZE(Image) || !GetVolumePathNameW(Image, Root, ARRAYSIZE(Root)))
    {
        ok(0, "Could not find the drive of the test executable: %lu\n", GetLastError());
        return;
    }
    if (wcslen(Root) != 3 || Root[1] != L':' || Root[2] != L'\\' || GetDriveTypeW(Root) != DRIVE_CDROM)
    {
        skip("Run this test from a CDFS disc to check an optical drive root\n");
        return;
    }
    if (!GetVolumeInformationW(Root, NULL, 0, &Serial, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)))
    {
        ok(0, "Could not get the serial number of %ls: %lu\n", Root, GetLastError());
        return;
    }

    if (_wcsicmp(FileSystem, L"CDFS") != 0)
    {
        skip("The drive root uses %ls, expected CDFS\n", FileSystem);
        return;
    }

    _snwprintf(Arguments, ARRAYSIZE(Arguments), L"%ls /A", Root);
    Result = RunTool(L"tree.com", Arguments, NULL);
    ok(Result == 0, "tree returned %lu, expected zero\n", Result);
    ok(!Errors[0], "Unexpected tree stderr: %s\n", Errors);

    sprintf(Expected, "Volume serial number is %04X-%04X\r\n", (UINT)HIWORD(Serial), (UINT)LOWORD(Serial));
    EndOfHeader = strstr(Output, "\r\n");
    ok(EndOfHeader != NULL, "Missing first banner line: %s\n", Output);
    if (EndOfHeader != NULL)
        ok(!strncmp(EndOfHeader + 2, Expected, strlen(Expected)), "Expected %s, got %s\n", Expected, EndOfHeader + 2);
}
