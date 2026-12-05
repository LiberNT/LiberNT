/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test that a virtio network adapter behind a PCI bridge starts with an interrupt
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

static BOOL
IsBehindPciBridge(DEVINST Node)
{
    WCHAR ParentId[MAX_DEVICE_ID_LEN];
    DEVINST Parent;

    if (CM_Get_Parent(&Parent, Node, 0) != CR_SUCCESS ||
        CM_Get_Device_IDW(Parent, ParentId, ARRAYSIZE(ParentId), 0) != CR_SUCCESS)
    {
        return FALSE;
    }

    return _wcsnicmp(ParentId, L"PCI\\", 4) == 0;
}

START_TEST(PciBridgeInterrupt)
{
    WCHAR Id[MAX_DEVICE_ID_LEN];
    SP_DEVINFO_DATA Data;
    ULONG Status, Problem, Interrupts, Memory, Checked = 0;
    HDEVINFO Set;
    DWORD Index;

    Set = SetupDiGetClassDevsW(NULL, L"PCI", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsW failed with %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;

    Data.cbSize = sizeof(Data);
    for (Index = 0; SetupDiEnumDeviceInfo(Set, Index, &Data); Index++)
    {
        if (!SetupDiGetDeviceInstanceIdW(Set, &Data, Id, ARRAYSIZE(Id), NULL) ||
            (_wcsnicmp(Id, L"PCI\\VEN_1AF4&DEV_1000&", 22) != 0 &&
             _wcsnicmp(Id, L"PCI\\VEN_1AF4&DEV_1041&", 22) != 0) ||
            !IsBehindPciBridge(Data.DevInst))
        {
            continue;
        }

        Status = Problem = 0;
        ok(CM_Get_DevNode_Status(&Status, &Problem, Data.DevInst, 0) == CR_SUCCESS, "%ls: no status\n", Id);
        if (Problem == CM_PROB_NOT_CONFIGURED || Problem == CM_PROB_FAILED_INSTALL)
        {
            skip("%ls: no driver installed\n", Id);
            continue;
        }

        Interrupts = CountAllocated(Data.DevInst, ResType_IRQ);
        Memory = CountAllocated(Data.DevInst, ResType_Mem) + CountAllocated(Data.DevInst, ResType_MemLarge);
        ok(Status & DN_STARTED, "%ls: not started, problem %lu\n", Id, Problem);
        ok(Interrupts != 0, "%ls: given no interrupt\n", Id);
        ok(Memory != 0, "%ls: given no memory range\n", Id);
        Checked++;
    }

    trace("%lu virtio network adapters behind a PCI bridge checked\n", Checked);
    if (Checked == 0)
        skip("No virtio network adapter with a driver behind a PCI bridge\n");
    SetupDiDestroyDeviceInfoList(Set);
}
