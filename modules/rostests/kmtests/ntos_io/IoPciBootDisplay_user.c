/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Disables the device that shows the boot screen and enables it again
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <kmt_test.h>
#include <winuser.h>
#include <setupapi.h>
#include <cfgmgr32.h>

#define DISPLAY_KEY L"SOFTWARE\\KmtIoPciBootDisplay"

static BOOLEAN
FindDisplay(DEVINST *DevInst)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    WCHAR Ids[1024];
    HDEVINFO Set;
    DWORD Index;
    BOOLEAN Found = FALSE;

    Set = SetupDiGetClassDevsW(NULL, L"PCI", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (Set == INVALID_HANDLE_VALUE)
        return FALSE;
    for (Index = 0; !Found && SetupDiEnumDeviceInfo(Set, Index, &Data); ++Index)
    {
        PCWSTR Id;

        ZeroMemory(Ids, sizeof(Ids));
        if (!SetupDiGetDeviceRegistryPropertyW(Set, &Data, SPDRP_COMPATIBLEIDS, NULL, (PBYTE)Ids, sizeof(Ids) - 2 * sizeof(WCHAR), NULL))
            continue;
        for (Id = Ids; *Id && !Found; Id += wcslen(Id) + 1)
            Found = !_wcsnicmp(Id, L"PCI\\CC_0300", 11);
        *DevInst = Data.DevInst;
    }
    SetupDiDestroyDeviceInfoList(Set);
    return Found;
}

static VOID
CheckState(DEVINST Display, BOOLEAN Disabled)
{
    ULONG Status = 0, Problem = 0;

    ok_eq_ulong(CM_Get_DevNode_Status(&Status, &Problem, Display, 0), (ULONG)CR_SUCCESS);
    ok((Problem == CM_PROB_DISABLED) == Disabled, "Status %lx problem %lu\n", Status, Problem);
    ok_eq_ulong(KmtRunKernelTest("IoPciBootDisplay"), ERROR_SUCCESS);
}

START_TEST(IoPciBootDisplay)
{
    ULONG Bus, Address, Length, Location, Round;
    DEVINST Display = 0;
    CONFIGRET Result;
    LONG Error;
    HKEY Key;

    if (skip(FindDisplay(&Display), "No PCI display\n"))
        return;
    Length = sizeof(Bus);
    Result = CM_Get_DevNode_Registry_PropertyW(Display, CM_DRP_BUSNUMBER, NULL, &Bus, &Length, 0);
    ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
    if (Result != CR_SUCCESS)
        return;
    Length = sizeof(Address);
    Result = CM_Get_DevNode_Registry_PropertyW(Display, CM_DRP_ADDRESS, NULL, &Address, &Length, 0);
    ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
    if (Result != CR_SUCCESS)
        return;
    Location = (Bus << 24) | Address;
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, DISPLAY_KEY, 0, NULL, REG_OPTION_VOLATILE, KEY_SET_VALUE, NULL, &Key, NULL);
    ok_eq_long(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return;
    Error = RegSetValueExW(Key, L"Location", 0, REG_DWORD, (const BYTE *)&Location, sizeof(Location));
    RegCloseKey(Key);
    ok_eq_long(Error, ERROR_SUCCESS);
    if (Error == ERROR_SUCCESS)
    {
        CheckState(Display, FALSE);
        /* A disabled device is removed again by the next request */
        for (Round = 0; Round < 2; ++Round)
        {
            Result = CM_Disable_DevNode(Display, CM_DISABLE_UI_NOT_OK);
            ok(Result == CR_SUCCESS, "Round %lu: disabling the display returned %lu\n", Round, Result);
            CheckState(Display, TRUE);
        }
        Result = CM_Enable_DevNode(Display, 0);
        ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
        CheckState(Display, FALSE);
    }
    ok_eq_long(RegDeleteKeyW(HKEY_LOCAL_MACHINE, DISPLAY_KEY), ERROR_SUCCESS);
}
