/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Session of the system services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>

DWORD
WINAPI
WTSGetServiceSessionId(VOID)
{
    /* TODO: a process in a server silo gets the ServiceSessionId of its silo */
    return 0;
}
