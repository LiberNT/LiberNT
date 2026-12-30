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

static BOOL WriteTestFile(PCWSTR FileName)
{
    static const CHAR Text[] = "[Version]\r\nSignature=\"$Windows NT$\"\r\n[Interface]\r\nAddReg=Interface.Reg\r\n"
                               "[Interface.Reg]\r\nHKR,,FriendlyName,,\"Section test\"\r\nHKR,,Number,0x00010001,7\r\n";
    DWORD Written = 0;
    HANDLE File;
    BOOL Success;

    File = CreateFileW(FileName, GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls: error %lu\n", FileName, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = WriteFile(File, Text, sizeof(Text) - 1, &Written, NULL);
    ok(Success, "error %lu\n", GetLastError());
    ok_dec(Written, (DWORD)(sizeof(Text) - 1));
    CloseHandle(File);
    return Success && Written == sizeof(Text) - 1;
}

static void TestKey(HDEVINFO Set, PSP_DEVICE_INTERFACE_DATA Interface, HINF Inf)
{
    DWORD Number = 0, Size, Type;
    WCHAR Name[32] = L"";
    HKEY Key;

    SetLastError(0xdeadbeef);
    Key = SetupDiCreateDeviceInterfaceRegKeyW(Set, Interface, 0, KEY_ALL_ACCESS, Inf, NULL);
    ok(Key == INVALID_HANDLE_VALUE, "A file without a section succeeds\n");
    if (Key == INVALID_HANDLE_VALUE)
        ok_dec(GetLastError(), (DWORD)ERROR_INVALID_PARAMETER);
    else
        RegCloseKey(Key);

    /* No device of the set is selected */
    Key = SetupDiCreateDeviceInterfaceRegKeyW(Set, Interface, 0, KEY_ALL_ACCESS, Inf, L"Interface");
    ok(Key != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    if (Key == INVALID_HANDLE_VALUE)
        return;
    Size = sizeof(Name) - sizeof(WCHAR);
    Type = REG_NONE;
    ok_dec(RegQueryValueExW(Key, L"FriendlyName", NULL, &Type, (PBYTE)Name, &Size), (LONG)ERROR_SUCCESS);
    ok_dec(Type, (DWORD)REG_SZ);
    ok_wstr(Name, L"Section test");
    Size = sizeof(Number);
    Type = REG_NONE;
    ok_dec(RegQueryValueExW(Key, L"Number", NULL, &Type, (PBYTE)&Number, &Size), (LONG)ERROR_SUCCESS);
    ok_dec(Type, (DWORD)REG_DWORD);
    ok_dec(Number, 7UL);
    RegCloseKey(Key);
}

static void TestDevice(HDEVINFO Set, HINF Inf)
{
    SP_DEVICE_INTERFACE_DATA Interface = { sizeof(Interface) };
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    DWORD Error;

    if (!SetupDiCreateDeviceInfoW(Set, L"IFKEYTEST", &TestClass, NULL, NULL, DICD_GENERATE_ID, &Device))
    {
        Error = GetLastError();
        if (Error == ERROR_ACCESS_DENIED)
            skip("Only an administrator can make a device\n");
        else
            ok(FALSE, "The device is not created: error %lu\n", Error);
        return;
    }
    if (!SetupDiRegisterDeviceInfo(Set, &Device, 0, NULL, NULL, NULL))
    {
        Error = GetLastError();
        if (Error == ERROR_ACCESS_DENIED)
            skip("Only an administrator can register a device\n");
        else
            ok(FALSE, "The device is not registered: error %lu\n", Error);
        return;
    }
    if (SetupDiCreateDeviceInterfaceW(Set, &Device, &TestInterface, L"key", 0, &Interface))
    {
        TestKey(Set, &Interface, Inf);
        ok(SetupDiRemoveDeviceInterface(Set, &Interface), "error %lu\n", GetLastError());
    }
    else
    {
        ok(FALSE, "The interface is not created: error %lu\n", GetLastError());
    }
    ok(SetupDiRemoveDevice(Set, &Device), "error %lu\n", GetLastError());
}

static void TestWithFile(PCWSTR FileName)
{
    HDEVINFO Set;
    HINF Inf;

    Inf = SetupOpenInfFileW(FileName, NULL, INF_STYLE_WIN4, NULL);
    ok(Inf != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    if (Inf == INVALID_HANDLE_VALUE)
        return;
    Set = SetupDiCreateDeviceInfoList(&TestClass, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    if (Set != INVALID_HANDLE_VALUE)
    {
        TestDevice(Set, Inf);
        ok(SetupDiDestroyDeviceInfoList(Set), "error %lu\n", GetLastError());
    }
    SetupCloseInfFile(Inf);
}

START_TEST(InterfaceKeySection)
{
    WCHAR Directory[MAX_PATH + 1], FileName[MAX_PATH];
    DWORD Length;
    UINT Unique;

    Length = GetTempPathW(_countof(Directory), Directory);
    ok(Length != 0 && Length < _countof(Directory), "length %lu, error %lu\n", Length, GetLastError());
    if (Length == 0 || Length >= _countof(Directory))
        return;

    /* GetTempFileNameW takes a shorter path than GetTempPathW returns */
    if (Length > MAX_PATH - 14)
    {
        skip("The path of the temporary directory has %lu characters, which leaves no room for a file name\n", Length);
        return;
    }

    /* This creates the file, so that nobody else gets the name */
    Unique = GetTempFileNameW(Directory, L"ifk", 0, FileName);
    ok(Unique != 0, "error %lu\n", GetLastError());
    if (Unique == 0)
        return;
    if (WriteTestFile(FileName))
        TestWithFile(FileName);
    ok(DeleteFileW(FileName), "error %lu\n", GetLastError());
}
