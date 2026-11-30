/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that no PCI device on ARM64 is given an I/O port resource
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>

static ULONG
CountAllocated(DEVINST Node, RESOURCEID Type)
{
    LOG_CONF LogConf;
    RES_DES ResDes, Next;
    ULONG Count = 0;

    if (CM_Get_First_Log_Conf(&LogConf, Node, ALLOC_LOG_CONF) != CR_SUCCESS)
        return 0;

    if (CM_Get_Next_Res_Des(&ResDes, LogConf, Type, NULL, 0) == CR_SUCCESS)
    {
        for (;;)
        {
            Count++;
            if (CM_Get_Next_Res_Des(&Next, ResDes, Type, NULL, 0) != CR_SUCCESS)
                break;
            CM_Free_Res_Des_Handle(ResDes);
            ResDes = Next;
        }
        CM_Free_Res_Des_Handle(ResDes);
    }

    CM_Free_Log_Conf_Handle(LogConf);
    return Count;
}

START_TEST(PciPortResources)
{
    WCHAR Id[MAX_DEVICE_ID_LEN];
    SP_DEVINFO_DATA Data;
    SYSTEM_INFO Info;
    ULONG Status, Problem, Ports, Memory, Checked = 0, VirtioNet = 0;
    HDEVINFO Set;
    DWORD Index;

    GetNativeSystemInfo(&Info);
    if (Info.wProcessorArchitecture != PROCESSOR_ARCHITECTURE_ARM64)
    {
        skip("PCI I/O ports are assigned on this architecture\n");
        return;
    }

    Set = SetupDiGetClassDevsW(NULL, L"PCI", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsW failed with %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;

    Data.cbSize = sizeof(Data);
    for (Index = 0; SetupDiEnumDeviceInfo(Set, Index, &Data); Index++)
    {
        Status = Problem = 0;
        if (!SetupDiGetDeviceInstanceIdW(Set, &Data, Id, ARRAYSIZE(Id), NULL) ||
            CM_Get_DevNode_Status(&Status, &Problem, Data.DevInst, 0) != CR_SUCCESS ||
            !(Status & DN_STARTED))
        {
            continue;
        }

        Ports = CountAllocated(Data.DevInst, ResType_IO);
        Memory = CountAllocated(Data.DevInst, ResType_Mem) + CountAllocated(Data.DevInst, ResType_MemLarge);
        ok(Ports == 0, "%ls: given %lu I/O port ranges\n", Id, Ports);
        Checked++;

        if (_wcsnicmp(Id, L"PCI\\VEN_1AF4&DEV_1000&", 22) == 0)
        {
            ok(Memory != 0, "%ls: started without a memory range\n", Id);
            VirtioNet++;
        }
    }

    trace("%lu started PCI devices checked, %lu transitional virtio network adapters\n", Checked, VirtioNet);
    if (Checked == 0)
        skip("No started PCI device\n");
    SetupDiDestroyDeviceInfoList(Set);
}
