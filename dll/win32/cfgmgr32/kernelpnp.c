/*
 * PROJECT:     LiberNT Configuration Manager API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Present device interfaces read from the Plug and Play manager without the service
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "rpc_private.h"

/* PLUGPLAY_CONTROL_INTERFACE_DEVICE_LIST_DATA and PlugPlayControlGetInterfaceDeviceList of ndk/cmtypes.h, whose headers
 * do not build next to the Wine ones this library uses */
typedef struct _CFGMGR_INTERFACE_LIST_DATA
{
    UNICODE_STRING DeviceInstance;
    LPGUID FilterGuid;
    ULONG Flags;
    PVOID Buffer;
    ULONG BufferSize;
} CFGMGR_INTERFACE_LIST_DATA;

#define CFGMGR_PLUGPLAY_GET_INTERFACE_DEVICE_LIST 0x09

NTSTATUS NTAPI NtPlugPlayControl(ULONG PlugPlayControlClass, PVOID Buffer, ULONG BufferSize);

PWSTR
CfgmgrKernelPresentInterfaceList(
    _In_ GUID *InterfaceGuid)
{
    CFGMGR_INTERFACE_LIST_DATA Data;
    ULONG Attempt, Allocated;
    PWSTR List;
    NTSTATUS Status;

    ZeroMemory(&Data, sizeof(Data));
    Data.FilterGuid = InterfaceGuid;
    Status = NtPlugPlayControl(CFGMGR_PLUGPLAY_GET_INTERFACE_DEVICE_LIST, &Data, sizeof(Data));
    if (!NT_SUCCESS(Status) || Data.BufferSize == 0)
        return NULL;

    for (Attempt = 0; Attempt < 4; Attempt++)
    {
        Allocated = Data.BufferSize + MAX_PATH;
        List = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (Allocated + 2) * sizeof(WCHAR));
        if (List == NULL)
            return NULL;
        Data.Buffer = List;
        Data.BufferSize = Allocated;
        Status = NtPlugPlayControl(CFGMGR_PLUGPLAY_GET_INTERFACE_DEVICE_LIST, &Data, sizeof(Data));
        if (NT_SUCCESS(Status) && Data.BufferSize <= Allocated)
            return List;
        HeapFree(GetProcessHeap(), 0, List);
        if (!NT_SUCCESS(Status))
            return NULL;
    }
    return NULL;
}
