/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for disabling several devices in the current hardware profile
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <regstr.h>

static const GUID SystemClass = { 0x4d36e97d, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };

static BOOL ChangeState(HDEVINFO Set, PSP_DEVINFO_DATA Device, DWORD State)
{
    SP_PROPCHANGE_PARAMS Params;

    ZeroMemory(&Params, sizeof(Params));
    Params.ClassInstallHeader.cbSize = sizeof(Params.ClassInstallHeader);
    Params.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
    Params.StateChange = State;
    Params.Scope = DICS_FLAG_CONFIGSPECIFIC;
    if (!SetupDiSetClassInstallParamsW(Set, Device, &Params.ClassInstallHeader, sizeof(Params)))
        return FALSE;
    SetLastError(0xdeadbeef);
    return SetupDiChangeState(Set, Device);
}

static void CheckState(PCWSTR Id, DEVINST DevInst, BOOL Disabled)
{
    ULONG Status = 0, Problem = 0, Flags = 0xdeadbeef;
    CONFIGRET Result;

    Result = CM_Get_HW_Prof_FlagsW((DEVINSTID_W)Id, 0, &Flags, 0);
    ok(Result == CR_SUCCESS, "%ls: CM_Get_HW_Prof_FlagsW returned %lu\n", Id, Result);
    ok(Flags == (Disabled ? CSCONFIGFLAG_DISABLED : 0), "%ls: profile flags 0x%lx\n", Id, Flags);
    Result = CM_Get_DevNode_Status(&Status, &Problem, DevInst, 0);
    ok(Result == CR_SUCCESS, "%ls: CM_Get_DevNode_Status returned %lu\n", Id, Result);
    ok((Problem == CM_PROB_DISABLED) == Disabled, "%ls: status 0x%lx problem %lu\n", Id, Status, Problem);
}

static void TestRemovedDevice(HDEVINFO Set, PSP_DEVINFO_DATA Device, DWORD Scope)
{
    static const struct
    {
        DWORD Type;
        DWORD Error;
    } Tests[] =
    {
        { DIREG_DEV, ERROR_NO_SUCH_DEVINST },
        { DIREG_DRV, ERROR_DEVINFO_NOT_REGISTERED }
    };
    DWORD Error;
    ULONG Index;
    HKEY Key;
    BOOL Ret;

    for (Index = 0; Index < _countof(Tests); Index++)
    {
        SetLastError(0xdeadbeef);
        Key = SetupDiOpenDevRegKey(Set, Device, Scope, 0, Tests[Index].Type, KEY_READ);
        Error = GetLastError();
        ok(Key == INVALID_HANDLE_VALUE, "scope %lu type %lu: opened %p\n", Scope, Tests[Index].Type, Key);
        ok(Error == Tests[Index].Error, "scope %lu type %lu: open error 0x%lx\n", Scope, Tests[Index].Type, Error);
        if (Key != INVALID_HANDLE_VALUE)
            RegCloseKey(Key);
        SetLastError(0xdeadbeef);
        Key = SetupDiCreateDevRegKeyW(Set, Device, Scope, 0, Tests[Index].Type, NULL, NULL);
        Error = GetLastError();
        ok(Key == INVALID_HANDLE_VALUE, "scope %lu type %lu: created %p\n", Scope, Tests[Index].Type, Key);
        ok(Error == Tests[Index].Error, "scope %lu type %lu: create error 0x%lx\n", Scope, Tests[Index].Type, Error);
        if (Key != INVALID_HANDLE_VALUE)
            RegCloseKey(Key);
        SetLastError(0xdeadbeef);
        Ret = SetupDiDeleteDevRegKey(Set, Device, Scope, 0, Tests[Index].Type);
        Error = GetLastError();
        ok(Ret, "scope %lu type %lu: delete failed\n", Scope, Tests[Index].Type);
        ok(Error == ERROR_SUCCESS, "scope %lu type %lu: delete error 0x%lx\n", Scope, Tests[Index].Type, Error);
    }
}

static void TestDevice(HDEVINFO Set, PCWSTR Id)
{
    SP_DEVINFO_DATA Device;
    BOOL Ret;

    Device.cbSize = sizeof(Device);
    Ret = SetupDiCreateDeviceInfoW(Set, Id, &SystemClass, NULL, NULL, 0, &Device);
    ok(Ret, "%ls: SetupDiCreateDeviceInfoW failed: 0x%lx\n", Id, GetLastError());
    if (!Ret)
        return;
    Ret = SetupDiRegisterDeviceInfo(Set, &Device, 0, NULL, NULL, NULL);
    ok(Ret, "%ls: SetupDiRegisterDeviceInfo failed: 0x%lx\n", Id, GetLastError());
    if (!Ret)
        return;

    CheckState(Id, Device.DevInst, FALSE);
    Ret = ChangeState(Set, &Device, DICS_DISABLE);
    ok(Ret, "%ls: disabling failed: 0x%lx\n", Id, GetLastError());
    CheckState(Id, Device.DevInst, TRUE);
    Ret = ChangeState(Set, &Device, DICS_ENABLE);
    ok(Ret, "%ls: enabling failed: 0x%lx\n", Id, GetLastError());
    CheckState(Id, Device.DevInst, FALSE);

    Ret = SetupDiRemoveDevice(Set, &Device);
    ok(Ret, "%ls: SetupDiRemoveDevice failed: 0x%lx\n", Id, GetLastError());
    if (Ret)
    {
        TestRemovedDevice(Set, &Device, DICS_FLAG_GLOBAL);
        TestRemovedDevice(Set, &Device, DICS_FLAG_CONFIGSPECIFIC);
    }
}

START_TEST(ProfileDisable)
{
    WCHAR Id[MAX_DEVICE_ID_LEN];
    HDEVINFO Set;
    ULONG Index;

    if (!IsUserAdmin())
    {
        skip("Creating devices needs administrator rights\n");
        return;
    }
    Set = SetupDiCreateDeviceInfoList(NULL, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: 0x%lx\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;
    for (Index = 0; Index < 2; Index++)
    {
        wsprintfW(Id, L"ROOT\\LNTPROFILE%08lX\\%04lu", GetTickCount(), Index);
        TestDevice(Set, Id);
    }
    SetupDiDestroyDeviceInfoList(Set);
}
