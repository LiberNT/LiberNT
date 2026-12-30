/*
 * PROJECT:     LiberNT Bluetooth
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Global radio state shared by Settings and Explorer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <regstr.h>

static inline BOOL
BthRadioDisabled(DEVINST Node)
{
    ULONG Flags, Size = sizeof(Flags), Type, Status, Problem;

    if (CM_Get_DevNode_Registry_PropertyW(Node, CM_DRP_CONFIGFLAGS, &Type, &Flags, &Size, 0) == CR_SUCCESS &&
        Type == REG_DWORD && Size == sizeof(Flags) && (Flags & CONFIGFLAG_DISABLED))
        return TRUE;
    return CM_Get_DevNode_Status(&Status, &Problem, Node, 0) == CR_SUCCESS &&
           (Status & DN_HAS_PROBLEM) && Problem == CM_PROB_DISABLED;
}

static inline DWORD
BthChangeRadioState(HDEVINFO Set, PSP_DEVINFO_DATA Data, BOOL Enable)
{
    SP_PROPCHANGE_PARAMS Params = { { sizeof(SP_CLASSINSTALL_HEADER), DIF_PROPERTYCHANGE }, 0, DICS_FLAG_GLOBAL, 0 };
    SP_DEVINSTALL_PARAMS_W Install = { sizeof(Install) };
    ULONG Status, Problem;

    Params.StateChange = Enable ? DICS_ENABLE : DICS_DISABLE;
    if (!SetupDiSetClassInstallParamsW(Set, Data, &Params.ClassInstallHeader, sizeof(Params)) ||
        !SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, Set, Data))
        return GetLastError();
    if (CM_Get_DevNode_Status(&Status, &Problem, Data->DevInst, 0) != CR_SUCCESS)
        return ERROR_NO_SUCH_DEVINST;
    if (BthRadioDisabled(Data->DevInst) == Enable || !!(Status & DN_STARTED) != !!Enable)
    {
        if ((Status & DN_NEED_RESTART) || (SetupDiGetDeviceInstallParamsW(Set, Data, &Install) &&
            (Install.Flags & (DI_NEEDREBOOT | DI_NEEDRESTART))))
            return ERROR_SUCCESS_REBOOT_REQUIRED;
        return ERROR_NOT_READY;
    }
    return ERROR_SUCCESS;
}
