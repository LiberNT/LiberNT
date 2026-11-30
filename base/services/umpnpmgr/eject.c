/*
 * PROJECT:     LiberNT Plug and Play Manager
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Refuses the eject of a device no removable device leads to
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#include <strsafe.h>

#define NDEBUG
#include <debug.h>

#define EJECT_MAX_DEPTH 64

static
BOOL
IsDeviceRemovable(
    _In_ PCWSTR DeviceId)
{
    ULONG Capabilities = 0, DataType, Transfer = sizeof(Capabilities), Length = sizeof(Capabilities);

    return PNP_GetDeviceRegProp(NULL, (LPWSTR)DeviceId, CM_DRP_CAPABILITIES, &DataType, (PBYTE)&Capabilities, &Transfer,
                                &Length, 0) == CR_SUCCESS &&
           (Capabilities & CM_DEVCAP_REMOVABLE);
}

CONFIGRET
CheckDeviceEjectable(
    _In_ PCWSTR DeviceId,
    _Out_opt_ PPNP_VETO_TYPE VetoType,
    _Out_writes_opt_(NameLength) PWSTR VetoName,
    _In_ ULONG NameLength)
{
    WCHAR Current[MAX_DEVICE_ID_LEN], Parent[MAX_DEVICE_ID_LEN];
    PNP_RPC_STRING_LEN ParentLength;
    ULONG Depth;

    StringCchCopyW(Current, ARRAYSIZE(Current), DeviceId);
    for (Depth = 0; Depth < EJECT_MAX_DEPTH; Depth++)
    {
        if (IsDeviceRemovable(Current))
            return CR_SUCCESS;
        if (IsRootDeviceInstanceID(Current))
            break;
        ParentLength = ARRAYSIZE(Parent);
        if (PNP_GetRelatedDeviceInstance(NULL, PNP_GET_PARENT_DEVICE_INSTANCE, Current, Parent, &ParentLength, 0) !=
            CR_SUCCESS)
        {
            break;
        }
        StringCchCopyW(Current, ARRAYSIZE(Current), Parent);
    }

    if (VetoType != NULL)
        *VetoType = PNP_VetoIllegalDeviceRequest;
    if (VetoName != NULL && NameLength > 0)
        StringCchCopyW(VetoName, NameLength, DeviceId);
    return CR_REMOVE_VETOED;
}
