/*
 * PROJECT:     LiberNT Plug and Play Manager
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Refuses the eject of a device that is not removable
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#include <strsafe.h>

#define NDEBUG
#include <debug.h>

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
    ASSERT(DeviceId != NULL);

    if (IsDeviceRemovable(DeviceId))
        return CR_SUCCESS;

    if (VetoType != NULL)
        *VetoType = PNP_VetoIllegalDeviceRequest;
    if (VetoName != NULL && NameLength > 0)
        StringCchCopyW(VetoName, NameLength, DeviceId);
    return CR_REMOVE_VETOED;
}
