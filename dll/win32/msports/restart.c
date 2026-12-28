/*
 * PROJECT:     LiberNT Ports class installer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Publish a newly assigned name on an already running serial port
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <cfgmgr32.h>
#include <wchar.h>

BOOL
PortsRestartSerial(HDEVINFO Set, PSP_DEVINFO_DATA Device, PCWSTR PortName)
{
    SP_DEVINSTALL_PARAMS_W Params = { sizeof(Params) };
    WCHAR Service[MAX_PATH], Target[MAX_PATH];
    ULONG Status, Problem;

    if (!SetupDiGetDeviceInstallParamsW(Set, Device, &Params))
        return FALSE;
    if (Params.Flags & (DI_DONOTCALLCONFIGMG | DI_NEEDRESTART | DI_NEEDREBOOT))
        return TRUE;
    if (!SetupDiGetDeviceRegistryPropertyW(Set, Device, SPDRP_SERVICE, NULL, (BYTE *)Service, sizeof(Service), NULL) ||
        _wcsicmp(Service, L"serial") != 0)
        return TRUE;

    if (CM_Get_DevNode_Status(&Status, &Problem, Device->DevInst, 0) != CR_SUCCESS || !(Status & DN_STARTED))
        return TRUE;
    if (QueryDosDeviceW(PortName, Target, ARRAYSIZE(Target)) || GetLastError() != ERROR_FILE_NOT_FOUND)
        return TRUE;

    return SetupDiRestartDevices(Set, Device);
}
