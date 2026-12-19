/*
 * PROJECT:     LiberNT Multimedia Driver for Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Entry points of the driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wdmaud.h"

LRESULT
WINAPI
DriverProc(
    _In_ DWORD_PTR Id,
    _In_ HDRVR Driver,
    _In_ UINT Message,
    _In_ LPARAM Param1,
    _In_ LPARAM Param2)
{
    switch (Message)
    {
        case DRV_LOAD:
        case DRV_FREE:
        case DRV_OPEN:
        case DRV_CLOSE:
        case DRV_ENABLE:
        case DRV_DISABLE:
            return 1;
        case DRV_INSTALL:
        case DRV_REMOVE:
            return DRVCNF_RESTART;
        case DRV_QUERYCONFIGURE:
            return 0;
        default:
            return DefDriverProc(Id, Driver, Message, Param1, Param2);
    }
}

/* winmm plays and records waves through the audio sessions, so there is no wave device and no mixer here */
static
DWORD
NoDevice(
    _In_ UINT Message,
    _In_ UINT CountMessage)
{
    if (Message == DRVM_INIT || Message == DRVM_EXIT || Message == DRVM_ENABLE || Message == DRVM_DISABLE)
        return MMSYSERR_NOERROR;
    return Message == CountMessage ? 0 : MMSYSERR_NOTSUPPORTED;
}

DWORD
WINAPI
wodMessage(
    _In_ UINT Id,
    _In_ UINT Message,
    _In_ DWORD_PTR User,
    _In_ DWORD_PTR Param1,
    _In_ DWORD_PTR Param2)
{
    return NoDevice(Message, WODM_GETNUMDEVS);
}

DWORD
WINAPI
widMessage(
    _In_ UINT Id,
    _In_ UINT Message,
    _In_ DWORD_PTR User,
    _In_ DWORD_PTR Param1,
    _In_ DWORD_PTR Param2)
{
    return NoDevice(Message, WIDM_GETNUMDEVS);
}

DWORD
WINAPI
mxdMessage(
    _In_ UINT Id,
    _In_ UINT Message,
    _In_ DWORD_PTR User,
    _In_ DWORD_PTR Param1,
    _In_ DWORD_PTR Param2)
{
    return NoDevice(Message, MXDM_GETNUMDEVS);
}

BOOL
WINAPI
DllMain(
    _In_ HINSTANCE Instance,
    _In_ DWORD Reason,
    _In_opt_ PVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(Instance);
        DeviceInit();
    }
    else if (Reason == DLL_PROCESS_DETACH && Reserved == NULL)
    {
        DeviceExit();
    }
    return TRUE;
}
