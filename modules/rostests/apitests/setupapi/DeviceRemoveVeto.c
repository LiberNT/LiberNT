/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for removing a USB stick through the PnP manager, with and without open files
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <cfgmgr32.h>

static HANDLE
OpenStickFile(WCHAR *Name)
{
    WCHAR Letter;

    for (Letter = L'D'; Letter <= L'Z'; Letter++)
    {
        HANDLE File;

        wsprintfW(Name, L"%c:\\HELLO.TXT", Letter);
        File = CreateFileW(Name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (File != INVALID_HANDLE_VALUE)
            return File;
    }
    return INVALID_HANDLE_VALUE;
}

static HANDLE
WaitForStickFile(WCHAR *Name, DWORD TimeoutMs)
{
    DWORD Start = GetTickCount();
    HANDLE File;

    do
    {
        File = OpenStickFile(Name);
        if (File != INVALID_HANDLE_VALUE)
            return File;
        Sleep(200);
    } while (GetTickCount() - Start < TimeoutMs);
    return INVALID_HANDLE_VALUE;
}

static BYTE Written[64 * 1024], ReadBack[64 * 1024];

START_TEST(DeviceRemoveVeto)
{
    DEVINST Device = 0, Root = 0;
    PNP_VETO_TYPE Veto;
    WCHAR Name[32], VetoName[MAX_PATH], WrittenName[32];
    HANDLE File;
    CONFIGRET Result;
    DWORD Done, Index;

    if (CM_Locate_DevNodeW(&Device, (DEVINSTID_W)L"USB\\VID_46F4&PID_0001\\STICK01", CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS)
    {
        skip("No USB stick with the serial number STICK01\n");
        return;
    }

    File = WaitForStickFile(Name, 5000);
    if (File == INVALID_HANDLE_VALUE)
    {
        skip("The stick has no HELLO.TXT\n");
        return;
    }

    Veto = PNP_VetoTypeUnknown;
    VetoName[0] = 0;
    Result = CM_Query_And_Remove_SubTreeW(Device, &Veto, VetoName, ARRAYSIZE(VetoName), 0);
    trace("MEASURE open file: cr %lu veto %d name '%ls'\n", Result, Veto, VetoName);
    ok(Result == CR_REMOVE_VETOED, "Removing with a file open: cr %lu\n", Result);
    ok(Veto == PNP_VetoDevice, "Removing with a file open: veto %d\n", Veto);
    CloseHandle(File);
    if (Result == CR_SUCCESS)
        return;

    File = WaitForStickFile(Name, 3000);
    ok(File != INVALID_HANDLE_VALUE, "The file went away after the veto\n");
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    for (Index = 0; Index < sizeof(Written); Index++)
        Written[Index] = (BYTE)(Index * 7 + 3);
    wsprintfW(WrittenName, L"%c:\\WRITTEN.BIN", Name[0]);
    Done = 0;
    File = CreateFileW(WrittenName, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Cannot create '%ls': %lu\n", WrittenName, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(WriteFile(File, Written, sizeof(Written), &Done, NULL) && Done == sizeof(Written),
           "Writing '%ls': %lu bytes, error %lu\n", WrittenName, Done, GetLastError());
        CloseHandle(File);
    }

    Veto = PNP_VetoTypeUnknown;
    VetoName[0] = 0;
    Result = CM_Query_And_Remove_SubTreeW(Device, &Veto, VetoName, ARRAYSIZE(VetoName), 0);
    trace("MEASURE no open file: cr %lu veto %d name '%ls'\n", Result, Veto, VetoName);
    ok(Result == CR_SUCCESS, "Removing with no file open: cr %lu veto %d name '%ls'\n", Result, Veto, VetoName);

    if (Result == CR_SUCCESS)
    {
        File = OpenStickFile(Name);
        ok(File == INVALID_HANDLE_VALUE, "The removed stick still serves '%ls'\n", Name);
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);

        ok(CM_Locate_DevNodeW(&Root, NULL, CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS, "CM_Locate_DevNodeW failed\n");
        ok(CM_Reenumerate_DevNode(Root, CM_REENUMERATE_SYNCHRONOUS) == CR_SUCCESS, "CM_Reenumerate_DevNode failed\n");

        File = WaitForStickFile(Name, 5000);
        ok(File != INVALID_HANDLE_VALUE, "The stick did not come back\n");
        if (File == INVALID_HANDLE_VALUE)
            return;
        CloseHandle(File);

        wsprintfW(WrittenName, L"%c:\\WRITTEN.BIN", Name[0]);
        File = CreateFileW(WrittenName, GENERIC_READ | DELETE, 0, NULL, OPEN_EXISTING, FILE_FLAG_DELETE_ON_CLOSE, NULL);
        ok(File != INVALID_HANDLE_VALUE, "The file written before the removal is gone: %lu\n", GetLastError());
        if (File != INVALID_HANDLE_VALUE)
        {
            Done = 0;
            ok(ReadFile(File, ReadBack, sizeof(ReadBack), &Done, NULL), "ReadFile failed: %lu\n", GetLastError());
            ok(Done == sizeof(Written) && !memcmp(ReadBack, Written, sizeof(Written)),
               "The file written before the removal has %lu bytes, %s\n", Done,
               memcmp(ReadBack, Written, sizeof(Written)) ? "not the ones written" : "the ones written");
            CloseHandle(File);
        }
    }
}
