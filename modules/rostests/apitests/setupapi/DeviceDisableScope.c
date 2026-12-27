/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the scope of a device state change on a temporary root device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <devguid.h>
#include <regstr.h>

static void
CheckFlags(PCWSTR Id, PCWSTR Base, PCWSTR Name, DWORD Bit, BOOL Disabled)
{
    WCHAR Path[MAX_DEVICE_ID_LEN + 100];
    DWORD Value = 0, Size = sizeof(Value), Type = 0;
    LONG Error;
    HKEY Key;

    wsprintfW(Path, L"SYSTEM\\CurrentControlSet\\%s\\%s", Base, Id);
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE, &Key);
    if (!Error)
    {
        Error = RegQueryValueExW(Key, Name, NULL, &Type, (BYTE *)&Value, &Size);
        RegCloseKey(Key);
    }
    ok((!Error && Type == REG_DWORD && Size == sizeof(Value)) || (!Disabled && Error == ERROR_FILE_NOT_FOUND),
       "%S %S %S error %ld type %lu size %lu\n", Id, Base, Name, Error, Type, Size);
    ok(!!(Value & Bit) == Disabled, "%S %S %S flags %lx, expected disabled %d\n", Id, Base, Name, Value, Disabled);
}

static void
CheckPnpUtil(PCWSTR Id)
{
    WCHAR Command[MAX_PATH + MAX_DEVICE_ID_LEN + 32], Path[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD Code = 0;

    DWORD Length = GetSystemDirectoryW(Path, ARRAYSIZE(Path));

    if (!Length || Length > ARRAYSIZE(Path) - ARRAYSIZE(L"\\pnputil.exe"))
    {
        ok(0, "System directory length %lu\n", Length);
        return;
    }
    lstrcatW(Path, L"\\pnputil.exe");
    wsprintfW(Command, L"\"%s\" /disable-device \"%s\"", Path, Id);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(0, "pnputil failed %lu\n", GetLastError());
        return;
    }
    CloseHandle(Process.hThread);
    ok(WaitForSingleObject(Process.hProcess, INFINITE) == WAIT_OBJECT_0, "Wait failed %lu\n", GetLastError());
    ok(GetExitCodeProcess(Process.hProcess, &Code) && Code == ERROR_SUCCESS, "pnputil exit %lu\n", Code);
    CloseHandle(Process.hProcess);
    CheckFlags(Id, L"Enum", L"ConfigFlags", CONFIGFLAG_DISABLED, TRUE);
}

static void
CheckDevice(HDEVINFO Set, PSP_DEVINFO_DATA Data, DWORD Scope)
{
    SP_PROPCHANGE_PARAMS Change = { { sizeof(SP_CLASSINSTALL_HEADER), DIF_PROPERTYCHANGE } };
    WCHAR Id[MAX_DEVICE_ID_LEN];
    HKEY Key;
    LONG Error;
    BOOL Result;

    if (!SetupDiGetDeviceInstanceIdW(Set, Data, Id, ARRAYSIZE(Id), NULL))
    {
        ok(0, "Get instance failed %lu\n", GetLastError());
        return;
    }
    Key = SetupDiCreateDevRegKeyW(Set, Data, DICS_FLAG_GLOBAL, 0, DIREG_DRV, NULL, NULL);
    ok(Key != INVALID_HANDLE_VALUE, "Creating driver key failed %lu\n", GetLastError());
    if (Key == INVALID_HANDLE_VALUE)
        return;

    Change.Scope = Scope;
    Change.StateChange = DICS_DISABLE;
    for (;;)
    {
        Result = SetupDiSetClassInstallParamsW(Set, Data, &Change.ClassInstallHeader, sizeof(Change)) &&
                 SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, Set, Data);
        ok(Result, "scope %lu change %lu failed %lu\n", Scope, Change.StateChange, GetLastError());
        CheckFlags(Id, L"Enum", L"ConfigFlags", CONFIGFLAG_DISABLED, Scope == DICS_FLAG_GLOBAL && Change.StateChange == DICS_DISABLE);
        CheckFlags(Id, L"Enum", L"CSConfigFlags", CSCONFIGFLAG_DISABLED, FALSE);
        CheckFlags(Id, L"Hardware Profiles\\Current\\System\\CurrentControlSet\\Enum", L"CSConfigFlags",
                   CSCONFIGFLAG_DISABLED, Scope == DICS_FLAG_CONFIGSPECIFIC && Change.StateChange == DICS_DISABLE);
        Error = RegQueryValueExW(Key, L"ConfigFlags", NULL, NULL, NULL, NULL);
        ok(Error == ERROR_FILE_NOT_FOUND, "scope %lu change %lu driver ConfigFlags error %ld\n", Scope, Change.StateChange, Error);
        if (Change.StateChange == DICS_ENABLE)
            break;
        Change.StateChange = DICS_ENABLE;
    }
    if (Scope == DICS_FLAG_GLOBAL)
        CheckPnpUtil(Id);
    RegCloseKey(Key);
}

START_TEST(DeviceDisableScope)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    HDEVINFO Set;
    DWORD Scope;

    Set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_SYSTEM, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "Create list failed %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;
    for (Scope = DICS_FLAG_GLOBAL; Scope <= DICS_FLAG_CONFIGSPECIFIC; ++Scope)
    {
        if (!SetupDiCreateDeviceInfoW(Set, L"LNTDISABLESCOPE", &GUID_DEVCLASS_SYSTEM, NULL, NULL, DICD_GENERATE_ID, &Data))
        {
            ok(0, "Create device failed %lu\n", GetLastError());
            break;
        }
        if (SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Set, &Data))
            CheckDevice(Set, &Data, Scope);
        else
            ok(0, "Register failed %lu\n", GetLastError());
        ok(SetupDiCallClassInstaller(DIF_REMOVE, Set, &Data), "Remove failed %lu\n", GetLastError());
    }
    SetupDiDestroyDeviceInfoList(Set);
}
