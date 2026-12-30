/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Removing a PCI-to-PCI bridge's bus leaves no device object of the functions below it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <winuser.h>
#include <setupapi.h>
#include <cfgmgr32.h>

#define EDU_HARDWARE_ID L"PCI\\VEN_1234&DEV_11E8"

static
BOOLEAN
FindEdu(
    _Out_ DEVINST *DevInst)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    WCHAR Ids[512];
    HDEVINFO Set;
    DWORD Index;
    BOOLEAN Found = FALSE;

    Set = SetupDiGetClassDevsW(NULL, L"PCI", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (Set == INVALID_HANDLE_VALUE)
        return FALSE;

    for (Index = 0; !Found && SetupDiEnumDeviceInfo(Set, Index, &Data); Index++)
    {
        if (SetupDiGetDeviceRegistryPropertyW(Set, &Data, SPDRP_HARDWAREID, NULL, (PBYTE)Ids, sizeof(Ids), NULL) &&
            _wcsnicmp(Ids, EDU_HARDWARE_ID, wcslen(EDU_HARDWARE_ID)) == 0)
        {
            *DevInst = Data.DevInst;
            Found = TRUE;
        }
    }

    SetupDiDestroyDeviceInfoList(Set);
    return Found;
}

START_TEST(IoPciOrphanPdo)
{
    DEVINST Edu, Bridge;
    CONFIGRET Result;

    if (skip(FindEdu(&Edu), "No QEMU edu device behind a PCI-to-PCI bridge\n"))
        return;

    Result = CM_Get_Parent(&Bridge, Edu, 0);
    ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
    if (Result != CR_SUCCESS)
        return;

    Result = CM_Disable_DevNode(Bridge, 0);
    ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
    if (Result != CR_SUCCESS)
        return;

    KmtRunKernelTest("IoPciOrphanPdo");

    Result = CM_Enable_DevNode(Bridge, 0);
    ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
    ok(FindEdu(&Edu), "the edu device did not come back with its bridge\n");
}
