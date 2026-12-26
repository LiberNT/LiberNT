/*
 * PROJECT:     LiberNT Setup API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Enable and disable a device for every hardware profile
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "setupapi_private.h"

BOOL
SETUPAPI_ChangeGlobalState(DEVINST Node, DWORD Change, HMACHINE Machine)
{
    CONFIGRET Result;

    /* TODO: Keep a refused change for the next start and ask for a restart. */
    if (Change == DICS_DISABLE)
        Result = CM_Disable_DevNode_Ex(Node, CM_DISABLE_PERSIST, Machine);
    else
        Result = CM_Enable_DevNode_Ex(Node, 0, Machine);
    if (Result == CR_SUCCESS)
        return TRUE;
    SetLastError(GetErrorCodeFromCrCode(Result));
    return FALSE;
}
