/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Walk the device tree built from the PCI companion fixture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <winuser.h>
#include <setupapi.h>
#include <cfgmgr32.h>

static VOID
CheckChildren(DEVINST Parent, BOOLEAN Port)
{
    static const PCWSTR PortIds[] = {L"PCI\\VEN_1B36&DEV_000E&", L"ACPI\\LBR5301\\7", L"ACPI\\LBR5302\\", L"ACPI\\LBR5301\\3"};
    static const PCWSTR CardIds[] = {L"ACPI\\LBR5303\\B", L"ACPI\\LBR5304\\", L"ACPI\\LBR5303\\A"};
    const PCWSTR *Expected = Port ? PortIds : CardIds;
    ULONG Count = Port ? ARRAYSIZE(PortIds) : ARRAYSIZE(CardIds);
    DEVINST Child, Actual;
    WCHAR Id[MAX_DEVICE_ID_LEN];
    CONFIGRET Result;
    ULONG Index = 0;

    Result = CM_Get_Child(&Child, Parent, 0);
    while (Result == CR_SUCCESS && Index < Count)
    {
        PCWSTR Name = Expected[Index];
        BOOLEAN Partial = Name[wcslen(Name) - 1] == L'\\' || Name[0] == L'P';

        Result = CM_Get_Device_IDW(Child, Id, ARRAYSIZE(Id), 0);
        ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
        if (Result != CR_SUCCESS)
            return;
        ok(!(Partial ? _wcsnicmp(Id, Name, wcslen(Name)) : _wcsicmp(Id, Name)), "Child %lu is %ls, expected %ls\n", Index, Id, Name);
        Result = CM_Get_Parent(&Actual, Child, 0);
        ok(Result == CR_SUCCESS && Actual == Parent, "Wrong parent of %ls, result %lu\n", Id, Result);
        ++Index;
        Result = CM_Get_Sibling(&Child, Child, 0);
    }
    ok_eq_ulong(Index, Count);
    ok_eq_ulong(Result, (ULONG)CR_NO_SUCH_DEVNODE);
}

START_TEST(IoPciCompanion)
{
    WCHAR Id[MAX_DEVICE_ID_LEN] = L"ACPI\\PNP0A08\\0";
    DEVINST Root, Child;
    ULONG Ports = 0, Cards = 0;
    CONFIGRET Result;
    DWORD Error = KmtRunKernelTest("IoPciCompanion");

    ok_eq_ulong(Error, ERROR_SUCCESS);
    Result = CM_Locate_DevNodeW(&Root, Id, CM_LOCATE_DEVNODE_NORMAL);
    ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
    if (Result != CR_SUCCESS)
        return;
    Result = CM_Get_Child(&Child, Root, 0);
    while (Result == CR_SUCCESS)
    {
        ULONG Address, Size = sizeof(Address);

        Result = CM_Get_Device_IDW(Child, Id, ARRAYSIZE(Id), 0);
        ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
        if (Result != CR_SUCCESS)
            return;
        ok(_wcsnicmp(Id, L"ACPI\\LBR53", 10), "Root reports %ls\n", Id);
        if (!_wcsnicmp(Id, L"PCI\\", 4) &&
            CM_Get_DevNode_Registry_PropertyW(Child, CM_DRP_ADDRESS, NULL, &Address, &Size, 0) == CR_SUCCESS)
        {
            if (Address == 0xf0000)
            {
                ++Ports;
                CheckChildren(Child, TRUE);
            }
            else if (Address == 0x1d0000)
            {
                ++Cards;
                CheckChildren(Child, FALSE);
            }
        }
        Result = CM_Get_Sibling(&Child, Child, 0);
    }
    ok_eq_ulong(Result, (ULONG)CR_NO_SUCH_DEVNODE);
    ok_eq_ulong(Ports, 1);
    ok_eq_ulong(Cards, 1);
}
