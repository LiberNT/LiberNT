/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that the PCI network adapters with an installed driver start
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winreg.h>
#include <winuser.h>
#include <setupapi.h>
#include <cfgmgr32.h>

static const GUID NetClassGuid = {0x4d36e972, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};

/* A driver package must not claim an adapter its driver cannot start. */
START_TEST(AdapterStart)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR Id[MAX_DEVICE_ID_LEN], Service[64];
    DWORD Index, Tested = 0;
    ULONG Status, Problem;
    CONFIGRET Result;
    HDEVINFO Devices;

    Devices = SetupDiGetClassDevsW(&NetClassGuid, L"PCI", NULL, DIGCF_PRESENT);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsW failed with %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
        return;

    for (Index = 0; SetupDiEnumDeviceInfo(Devices, Index, &Device); Index++)
    {
        if (!SetupDiGetDeviceInstanceIdW(Devices, &Device, Id, ARRAYSIZE(Id), NULL) ||
            !SetupDiGetDeviceRegistryPropertyW(Devices, &Device, SPDRP_SERVICE, NULL, (PBYTE)Service,
                                               sizeof(Service), NULL))
        {
            continue;
        }

        Status = Problem = 0;
        Result = CM_Get_DevNode_Status(&Status, &Problem, Device.DevInst, 0);
        ok(Result == CR_SUCCESS, "%ls: CM_Get_DevNode_Status returned %lu\n", Id, Result);
        if (Result != CR_SUCCESS || ((Status & DN_HAS_PROBLEM) && Problem == CM_PROB_DISABLED))
            continue;

        ok(!(Status & DN_HAS_PROBLEM), "%ls: driver %ls has problem %lu\n", Id, Service, Problem);
        ok(Status & DN_STARTED, "%ls: driver %ls did not start, status 0x%08lx\n", Id, Service, Status);
        Tested++;
    }

    if (!Tested)
        skip("no PCI network adapter has a driver\n");
    SetupDiDestroyDeviceInfoList(Devices);
}
