/*
 * PROJECT:     LiberNT Plug and Play Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Disables a device and enables it again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define NDEBUG
#include <debug.h>

static
VOID
StoreDisabledFlag(
    _In_ PCWSTR DeviceId,
    _In_ BOOL Disabled)
{
    DWORD Flags = 0, NewFlags, Type, Size = sizeof(Flags);
    LONG Error;
    HKEY Key;

    Error = RegOpenKeyExW(hEnumKey, DeviceId, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key);
    if (Error != ERROR_SUCCESS)
    {
        DPRINT1("Opening the key of %S failed: %ld\n", DeviceId, Error);
        return;
    }

    if (RegQueryValueExW(Key, REGSTR_VAL_CONFIGFLAGS, NULL, &Type, (PBYTE)&Flags, &Size) != ERROR_SUCCESS ||
        Type != REG_DWORD)
    {
        Flags = 0;
    }

    NewFlags = Disabled ? (Flags | CONFIGFLAG_DISABLED) : (Flags & ~CONFIGFLAG_DISABLED);
    if (NewFlags != Flags)
    {
        Error = RegSetValueExW(Key, REGSTR_VAL_CONFIGFLAGS, 0, REG_DWORD, (const BYTE *)&NewFlags, sizeof(NewFlags));
        if (Error != ERROR_SUCCESS)
            DPRINT1("Storing the flags of %S failed: %ld\n", DeviceId, Error);
    }
    RegCloseKey(Key);
}

CONFIGRET
EnableDeviceInstance(
    _In_ PWSTR DeviceId)
{
    PLUGPLAY_CONTROL_DEVICE_CONTROL_DATA ControlData;
    DWORD DeviceStatus, Problem;
    NTSTATUS Status;

    StoreDisabledFlag(DeviceId, FALSE);

    if (GetDeviceStatus(DeviceId, &DeviceStatus, &Problem) == CR_SUCCESS)
    {
        if ((DeviceStatus & DN_HAS_PROBLEM) && Problem == CM_PROB_DISABLED)
            ClearDeviceStatus(DeviceId, DN_HAS_PROBLEM, Problem);

        /* A device that never stopped keeps waiting for the restart */
        if ((DeviceStatus & (DN_NEED_RESTART | DN_STARTED)) == DN_NEED_RESTART)
            ClearDeviceStatus(DeviceId, DN_NEED_RESTART, 0);
    }

    RtlInitUnicodeString(&ControlData.DeviceInstance, DeviceId);
    Status = NtPlugPlayControl(PlugPlayControlStartDevice, &ControlData, sizeof(ControlData));
    return NT_SUCCESS(Status) ? CR_SUCCESS : NtStatusToCrError(Status);
}

/* Function 32 */
DWORD
WINAPI
PNP_DisableDevInst(
    handle_t hBinding,
    LPWSTR pDeviceID,
    PPNP_VETO_TYPE pVetoType,
    LPWSTR pszVetoName,
    DWORD ulNameLength,
    DWORD ulFlags)
{
    DWORD DeviceStatus, Problem;
    CONFIGRET Result;

    UNREFERENCED_PARAMETER(hBinding);

    if (ulFlags & ~CM_DISABLE_BITS)
        return CR_INVALID_FLAG;

    if (!IsValidDeviceInstanceID(pDeviceID) || IsRootDeviceInstanceID(pDeviceID))
        return CR_INVALID_DEVINST;

    if (GetDeviceStatus(pDeviceID, &DeviceStatus, &Problem) == CR_SUCCESS && !(DeviceStatus & DN_DISABLEABLE))
        Result = CR_NOT_DISABLEABLE;
    else
        Result = DisableDeviceInstance(pDeviceID, pVetoType, pszVetoName, ulNameLength);

    if (ulFlags & CM_DISABLE_PERSIST)
    {
        /* The next start of the system honours the flag of a device that could not be stopped now */
        if (Result == CR_SUCCESS || Result == CR_REMOVE_VETOED || Result == CR_NOT_DISABLEABLE)
            StoreDisabledFlag(pDeviceID, TRUE);
        if (Result == CR_REMOVE_VETOED)
            SetDeviceStatus(pDeviceID, DN_NEED_RESTART, 0);
    }

    return Result;
}
