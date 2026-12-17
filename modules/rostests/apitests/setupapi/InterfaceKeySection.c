/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the installation file section that fills the key of a device interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>

static const GUID TestInterface = { 0x6a0d4c41, 0x8e53, 0x4f2a, { 0x8b, 0x71, 0x2d, 0x3e, 0x4f, 0x50, 0x61, 0x72 } };
static const GUID TestClass = { 0x4d36e97d, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };

static HINF OpenTestFile(PWSTR FileName)
{
    static const CHAR Text[] = "[Version]\r\nSignature=\"$Windows NT$\"\r\n[Interface]\r\nAddReg=Interface.Reg\r\n"
                               "[Interface.Reg]\r\nHKR,,FriendlyName,,\"Section test\"\r\nHKR,,Number,0x00010001,7\r\n";
    DWORD Written = 0;
    HANDLE File;
    HINF Inf;

    GetTempPathW(MAX_PATH, FileName);
    lstrcatW(FileName, L"ifkey.inf");
    File = CreateFileW(FileName, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls: error %lu\n", FileName, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return INVALID_HANDLE_VALUE;
    ok(WriteFile(File, Text, sizeof(Text) - 1, &Written, NULL), "error %lu\n", GetLastError());
    CloseHandle(File);
    Inf = SetupOpenInfFileW(FileName, NULL, INF_STYLE_WIN4, NULL);
    ok(Inf != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    return Inf;
}

static void TestKey(HDEVINFO Set, PSP_DEVICE_INTERFACE_DATA Interface, HINF Inf)
{
    WCHAR Name[32] = L"";
    DWORD Number = 0, Size;
    HKEY Key;

    SetLastError(0xdeadbeef);
    Key = SetupDiCreateDeviceInterfaceRegKeyW(Set, Interface, 0, KEY_ALL_ACCESS, Inf, NULL);
    ok(Key == INVALID_HANDLE_VALUE, "A file without a section succeeds\n");
    ok_dec(GetLastError(), (DWORD)ERROR_INVALID_PARAMETER);

    /* No device of the set is selected */
    Key = SetupDiCreateDeviceInterfaceRegKeyW(Set, Interface, 0, KEY_ALL_ACCESS, Inf, L"Interface");
    ok(Key != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    if (Key == INVALID_HANDLE_VALUE)
        return;
    Size = sizeof(Name);
    ok_dec(RegQueryValueExW(Key, L"FriendlyName", NULL, NULL, (PBYTE)Name, &Size), (LONG)ERROR_SUCCESS);
    ok_wstr(Name, L"Section test");
    Size = sizeof(Number);
    ok_dec(RegQueryValueExW(Key, L"Number", NULL, NULL, (PBYTE)&Number, &Size), (LONG)ERROR_SUCCESS);
    ok_dec(Number, 7UL);
    RegCloseKey(Key);
}

START_TEST(InterfaceKeySection)
{
    SP_DEVICE_INTERFACE_DATA Interface = { sizeof(Interface) };
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR FileName[MAX_PATH + 20];
    HDEVINFO Set;
    HINF Inf;

    Inf = OpenTestFile(FileName);
    if (Inf == INVALID_HANDLE_VALUE)
        return;
    Set = SetupDiCreateDeviceInfoList(&TestClass, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ok(SetupDiCreateDeviceInfoW(Set, L"IFKEYTEST", &TestClass, NULL, NULL, DICD_GENERATE_ID, &Device), "error %lu\n", GetLastError());
    if (SetupDiRegisterDeviceInfo(Set, &Device, 0, NULL, NULL, NULL))
    {
        ok(SetupDiCreateDeviceInterfaceW(Set, &Device, &TestInterface, L"key", 0, &Interface), "error %lu\n", GetLastError());
        TestKey(Set, &Interface, Inf);
        ok(SetupDiRemoveDeviceInterface(Set, &Interface), "error %lu\n", GetLastError());
        ok(SetupDiRemoveDevice(Set, &Device), "error %lu\n", GetLastError());
    }
    else
    {
        skip("The device is not registered: error %lu\n", GetLastError());
    }
    SetupDiDestroyDeviceInfoList(Set);
    SetupCloseInfFile(Inf);
    DeleteFileW(FileName);
}
