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

#define BRIDGE_KEY L"SOFTWARE\\KmtIoPciOrphanPdo"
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

/* Nothing in the system answers an interrupt line of a bridge */
static VOID
CheckInterrupt(DEVINST Bridge)
{
    static const WCHAR Enum[] = L"SYSTEM\\CurrentControlSet\\Enum\\", Control[] = L"\\Control";
    WCHAR Path[ARRAYSIZE(Enum) + MAX_DEVICE_ID_LEN + ARRAYSIZE(Control)];
    ULONG_PTR Buffer[512];
    PCM_RESOURCE_LIST List = (PCM_RESOURCE_LIST)Buffer;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item;
    ULONG Size = sizeof(Buffer), Index;
    CONFIGRET Result;
    LONG Error;

    wcscpy(Path, Enum);
    Result = CM_Get_Device_IDW(Bridge, Path + wcslen(Path), MAX_DEVICE_ID_LEN, 0);
    ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
    if (Result != CR_SUCCESS)
        return;
    wcscat(Path, Control);
    Error = RegGetValueW(HKEY_LOCAL_MACHINE, Path, L"AllocConfig", RRF_RT_ANY, NULL, Buffer, &Size);
    ok_eq_long(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return;
    ok_eq_ulong(List->Count, 1);
    for (Index = 0; Index < List->List[0].PartialResourceList.Count; ++Index)
    {
        Item = &List->List[0].PartialResourceList.PartialDescriptors[Index];
        trace("%lu: type %u flags %x, %lx %lx %lx\n", Index, Item->Type, Item->Flags, Item->u.DevicePrivate.Data[0],
              Item->u.DevicePrivate.Data[1], Item->u.DevicePrivate.Data[2]);
        ok(Item->Type != CmResourceTypeInterrupt || (Item->Flags & CM_RESOURCE_INTERRUPT_MESSAGE),
           "The bridge got interrupt line %lu\n", Item->u.Interrupt.Vector);
    }
}

static VOID
CheckRemoval(DEVINST Bridge, DEVINST Parent)
{
    DEVINST Edu;
    CONFIGRET Result;

    Result = CM_Disable_DevNode(Bridge, 0);
    ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
    if (Result != CR_SUCCESS)
        return;

    ok_eq_ulong(KmtRunKernelTest("IoPciOrphanPdo"), ERROR_SUCCESS);
    Result = CM_Enable_DevNode(Bridge, 0);
    ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
    if (Result != CR_SUCCESS)
        return;
    ok(FindEdu(&Edu), "the edu device did not come back with its bridge\n");

    Result = CM_Query_And_Remove_SubTreeW(Bridge, NULL, NULL, 0, CM_REMOVE_UI_NOT_OK);
    ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
    if (Result != CR_SUCCESS)
        return;

    ok_eq_ulong(KmtRunKernelTest("IoPciOrphanPdo"), ERROR_SUCCESS);
    ok_eq_ulong(CM_Reenumerate_DevNode(Parent, 0), (ULONG)CR_SUCCESS);
}

START_TEST(IoPciOrphanPdo)
{
    DEVINST Edu, Bridge, Parent;
    ULONG Bus, Address, Length, Location, Disposition;
    HKEY Key;
    LONG Error;
    CONFIGRET Result;

    if (skip(FindEdu(&Edu), "No QEMU edu device behind a PCI-to-PCI bridge\n"))
        return;

    Result = CM_Get_Parent(&Bridge, Edu, 0);
    ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
    if (Result != CR_SUCCESS)
        return;

    Result = CM_Get_Parent(&Parent, Bridge, 0);
    ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
    if (Result != CR_SUCCESS)
        return;

    Length = sizeof(Bus);
    Result = CM_Get_DevNode_Registry_PropertyW(Bridge, CM_DRP_BUSNUMBER, NULL, &Bus, &Length, 0);
    ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
    if (Result != CR_SUCCESS)
        return;
    Length = sizeof(Address);
    Result = CM_Get_DevNode_Registry_PropertyW(Bridge, CM_DRP_ADDRESS, NULL, &Address, &Length, 0);
    ok_eq_ulong(Result, (ULONG)CR_SUCCESS);
    if (Result != CR_SUCCESS || skip(Bus < 256 && (Address >> 16) < 32 && LOWORD(Address) < 8, "No PCI bridge above edu\n"))
        return;

    Location = (Bus << 24) | Address;
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, BRIDGE_KEY, 0, NULL, REG_OPTION_VOLATILE, KEY_SET_VALUE, NULL, &Key, &Disposition);
    ok_eq_long(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return;
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(Key);
        skip(FALSE, "Bridge test key already in use\n");
        return;
    }
    Error = RegSetValueExW(Key, L"Location", 0, REG_DWORD, (const BYTE *)&Location, sizeof(Location));
    RegCloseKey(Key);
    ok_eq_long(Error, ERROR_SUCCESS);
    if (Error == ERROR_SUCCESS)
    {
        CheckInterrupt(Bridge);
        CheckRemoval(Bridge, Parent);
    }
    ok_eq_long(RegDeleteKeyW(HKEY_LOCAL_MACHINE, BRIDGE_KEY), ERROR_SUCCESS);
}
