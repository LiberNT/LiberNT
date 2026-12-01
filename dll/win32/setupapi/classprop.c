/*
 * PROJECT:     LiberNT Setup API
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Device setup and interface class properties
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "setupapi_private.h"

#ifndef DICLASSPROP_INSTALLER
#define DICLASSPROP_INSTALLER 0x00000001
#endif

static BOOL
ClassPropertyFlags(DWORD Flags, ULONG *CmFlags)
{
    if (Flags == DICLASSPROP_INSTALLER)
        *CmFlags = CM_CLASS_PROPERTY_INSTALLER;
    else if (Flags == DICLASSPROP_INTERFACE)
        *CmFlags = CM_CLASS_PROPERTY_INTERFACE;
    else
        return FALSE;
    return TRUE;
}

static BOOL
ConnectMachine(PCWSTR MachineName, HMACHINE *Machine)
{
    CONFIGRET cr;

    *Machine = NULL;
    if (!MachineName || !MachineName[0])
        return TRUE;
    cr = CM_Connect_MachineW(MachineName, Machine);
    if (cr != CR_SUCCESS)
    {
        SetLastError(CM_MapCrToWin32Err(cr, ERROR_INVALID_MACHINENAME));
        return FALSE;
    }
    return TRUE;
}

static BOOL
FinishConfigRet(CONFIGRET cr, HMACHINE Machine)
{
    if (Machine)
        CM_Disconnect_Machine(Machine);
    if (cr == CR_SUCCESS)
    {
        SetLastError(ERROR_SUCCESS);
        return TRUE;
    }
    SetLastError(cr == CR_BUFFER_SMALL ? ERROR_INSUFFICIENT_BUFFER : CM_MapCrToWin32Err(cr, ERROR_INVALID_DATA));
    return FALSE;
}

BOOL WINAPI
SetupDiGetClassPropertyExW(const GUID *ClassGuid, const DEVPROPKEY *PropertyKey, DEVPROPTYPE *PropertyType,
                           PBYTE PropertyBuffer, DWORD PropertyBufferSize, PDWORD RequiredSize, DWORD Flags,
                           PCWSTR MachineName, PVOID Reserved)
{
    HMACHINE Machine;
    ULONG CmFlags, Size = PropertyBufferSize;
    CONFIGRET cr;

    if (Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!ClassPropertyFlags(Flags, &CmFlags))
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }
    if (!ClassGuid || !PropertyKey || !PropertyType || (!PropertyBuffer && PropertyBufferSize))
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }
    if (!ConnectMachine(MachineName, &Machine))
        return FALSE;

    cr = CM_Get_Class_Property_ExW(ClassGuid, PropertyKey, PropertyType, PropertyBuffer, &Size, CmFlags, Machine);
    if (RequiredSize && (cr == CR_SUCCESS || cr == CR_BUFFER_SMALL))
        *RequiredSize = Size;
    return FinishConfigRet(cr, Machine);
}

BOOL WINAPI
SetupDiGetClassPropertyW(const GUID *ClassGuid, const DEVPROPKEY *PropertyKey, DEVPROPTYPE *PropertyType,
                         PBYTE PropertyBuffer, DWORD PropertyBufferSize, PDWORD RequiredSize, DWORD Flags)
{
    return SetupDiGetClassPropertyExW(ClassGuid, PropertyKey, PropertyType, PropertyBuffer, PropertyBufferSize,
                                      RequiredSize, Flags, NULL, NULL);
}

BOOL WINAPI
SetupDiGetClassPropertyKeysExW(const GUID *ClassGuid, DEVPROPKEY *PropertyKeyArray, DWORD PropertyKeyCount,
                               PDWORD RequiredPropertyKeyCount, DWORD Flags, PCWSTR MachineName, PVOID Reserved)
{
    HMACHINE Machine;
    ULONG CmFlags, Count = PropertyKeyCount;
    CONFIGRET cr;

    if (Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!ClassPropertyFlags(Flags, &CmFlags))
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }
    if (!ClassGuid || (!PropertyKeyArray && PropertyKeyCount))
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }
    if (!ConnectMachine(MachineName, &Machine))
        return FALSE;

    cr = CM_Get_Class_Property_Keys_Ex(ClassGuid, PropertyKeyArray, &Count, CmFlags, Machine);
    if (RequiredPropertyKeyCount && (cr == CR_SUCCESS || cr == CR_BUFFER_SMALL))
        *RequiredPropertyKeyCount = Count;
    return FinishConfigRet(cr, Machine);
}

BOOL WINAPI
SetupDiGetClassPropertyKeys(const GUID *ClassGuid, DEVPROPKEY *PropertyKeyArray, DWORD PropertyKeyCount,
                            PDWORD RequiredPropertyKeyCount, DWORD Flags)
{
    return SetupDiGetClassPropertyKeysExW(ClassGuid, PropertyKeyArray, PropertyKeyCount, RequiredPropertyKeyCount,
                                          Flags, NULL, NULL);
}

BOOL WINAPI
SetupDiSetClassPropertyExW(const GUID *ClassGuid, const DEVPROPKEY *PropertyKey, DEVPROPTYPE PropertyType,
                           const PBYTE PropertyBuffer, DWORD PropertyBufferSize, DWORD Flags,
                           PCWSTR MachineName, PVOID Reserved)
{
    HMACHINE Machine;
    ULONG CmFlags;
    CONFIGRET cr;

    if (Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!ClassPropertyFlags(Flags, &CmFlags))
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }
    if (!ClassGuid || !PropertyKey || (!PropertyBuffer && PropertyBufferSize))
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }
    if (!ConnectMachine(MachineName, &Machine))
        return FALSE;

    cr = CM_Set_Class_Property_ExW(ClassGuid, PropertyKey, PropertyType, PropertyBuffer, PropertyBufferSize, CmFlags, Machine);
    return FinishConfigRet(cr, Machine);
}

BOOL WINAPI
SetupDiSetClassPropertyW(const GUID *ClassGuid, const DEVPROPKEY *PropertyKey, DEVPROPTYPE PropertyType,
                         const PBYTE PropertyBuffer, DWORD PropertyBufferSize, DWORD Flags)
{
    return SetupDiSetClassPropertyExW(ClassGuid, PropertyKey, PropertyType, PropertyBuffer, PropertyBufferSize,
                                      Flags, NULL, NULL);
}
