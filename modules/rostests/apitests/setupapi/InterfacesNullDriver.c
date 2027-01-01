/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that installing the interfaces of a device without a selected driver succeeds and does nothing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <devguid.h>

START_TEST(InterfacesNullDriver)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    HDEVINFO Set;
    DWORD Error;
    BOOL Result;

    Set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_SYSTEM, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;

    if (!SetupDiCreateDeviceInfoW(Set, L"LNTNULLDRIVER", &GUID_DEVCLASS_SYSTEM, NULL, NULL, DICD_GENERATE_ID, &Data))
    {
        Error = GetLastError();
        if (Error == ERROR_ACCESS_DENIED)
            skip("Creating a device needs an administrator\n");
        else
            ok(0, "SetupDiCreateDeviceInfoW failed: 0x%lx\n", Error);
        SetupDiDestroyDeviceInfoList(Set);
        return;
    }

    SetLastError(0xdeadbeef);
    Result = SetupDiInstallDeviceInterfaces(Set, &Data);
    Error = GetLastError();
    ok(Result, "SetupDiInstallDeviceInterfaces failed\n");
    ok(Error == NO_ERROR, "SetupDiInstallDeviceInterfaces set error 0x%lx\n", Error);

    Result = SetupDiCallClassInstaller(DIF_INSTALLINTERFACES, Set, &Data);
    ok(Result, "SetupDiCallClassInstaller failed: 0x%lx\n", GetLastError());

    SetupDiDestroyDeviceInfoList(Set);
}
