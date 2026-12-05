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

C_ASSERT(CM_CRP_UPPERFILTERS == SPCRP_UPPERFILTERS + 1);
C_ASSERT(CM_CRP_SECURITY == SPCRP_SECURITY + 1);

static
DWORD
ClassPropertyError(
    _In_ CONFIGRET Result)
{
    switch (Result)
    {
        case CR_SUCCESS:
            return ERROR_SUCCESS;
        case CR_BUFFER_SMALL:
            return ERROR_INSUFFICIENT_BUFFER;
        case CR_NO_SUCH_VALUE:
            return ERROR_INVALID_DATA;
        case CR_INVALID_PROPERTY:
            return ERROR_INVALID_REG_PROPERTY;
        case CR_INVALID_POINTER:
            return ERROR_INVALID_USER_BUFFER;
        case CR_INVALID_MACHINENAME:
            return ERROR_INVALID_COMPUTERNAME;
        case CR_ACCESS_DENIED:
            return ERROR_ACCESS_DENIED;
        case CR_OUT_OF_MEMORY:
            return ERROR_NOT_ENOUGH_MEMORY;
        case CR_NO_SUCH_REGISTRY_KEY:
            return ERROR_KEY_DOES_NOT_EXIST;
        default:
            return ERROR_GEN_FAILURE;
    }
}

static
BOOL
ClassPropertyFinish(
    _In_ CONFIGRET Result,
    _In_opt_ HMACHINE Machine)
{
    if (Machine)
        CM_Disconnect_Machine(Machine);
    SetLastError(ClassPropertyError(Result));
    return Result == CR_SUCCESS;
}

BOOL
WINAPI
SetupDiGetClassRegistryPropertyW(
    _In_ CONST GUID *ClassGuid,
    _In_ DWORD Property,
    _Out_opt_ PDWORD PropertyRegDataType,
    _Out_writes_bytes_to_(PropertyBufferSize, *RequiredSize) PBYTE PropertyBuffer,
    _In_ DWORD PropertyBufferSize,
    _Out_opt_ PDWORD RequiredSize,
    _In_opt_ PCWSTR MachineName,
    _Reserved_ PVOID Reserved)
{
    HMACHINE Machine = NULL;
    CONFIGRET Result;
    ULONG Length;

    if (Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (MachineName)
    {
        Result = CM_Connect_MachineW(MachineName, &Machine);
        if (Result != CR_SUCCESS)
            return ClassPropertyFinish(Result, NULL);
    }
    if (Property >= SPCRP_MAXIMUM_PROPERTY)
        return ClassPropertyFinish(CR_INVALID_PROPERTY, Machine);

    Length = PropertyBufferSize;
    Result = CM_Get_Class_Registry_PropertyW((LPGUID)ClassGuid, Property + 1, PropertyRegDataType, PropertyBuffer,
                                             &Length, 0, Machine);
    if (RequiredSize && (Result == CR_SUCCESS || Result == CR_BUFFER_SMALL))
        *RequiredSize = Length;
    return ClassPropertyFinish(Result, Machine);
}

BOOL
WINAPI
SetupDiGetClassRegistryPropertyA(
    _In_ CONST GUID *ClassGuid,
    _In_ DWORD Property,
    _Out_opt_ PDWORD PropertyRegDataType,
    _Out_writes_bytes_to_(PropertyBufferSize, *RequiredSize) PBYTE PropertyBuffer,
    _In_ DWORD PropertyBufferSize,
    _Out_opt_ PDWORD RequiredSize,
    _In_opt_ PCSTR MachineName,
    _Reserved_ PVOID Reserved)
{
    HMACHINE Machine = NULL;
    CONFIGRET Result;
    ULONG Length;

    if (Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (MachineName)
    {
        Result = CM_Connect_MachineA(MachineName, &Machine);
        if (Result != CR_SUCCESS)
            return ClassPropertyFinish(Result, NULL);
    }
    if (Property >= SPCRP_MAXIMUM_PROPERTY)
        return ClassPropertyFinish(CR_INVALID_PROPERTY, Machine);

    Length = PropertyBufferSize;
    Result = CM_Get_Class_Registry_PropertyA((LPGUID)ClassGuid, Property + 1, PropertyRegDataType, PropertyBuffer,
                                             &Length, 0, Machine);
    if (RequiredSize && (Result == CR_SUCCESS || Result == CR_BUFFER_SMALL))
        *RequiredSize = Length;
    return ClassPropertyFinish(Result, Machine);
}

BOOL
WINAPI
SetupDiSetClassRegistryPropertyW(
    _In_ CONST GUID *ClassGuid,
    _In_ DWORD Property,
    _In_reads_bytes_opt_(PropertyBufferSize) CONST BYTE *PropertyBuffer,
    _In_ DWORD PropertyBufferSize,
    _In_opt_ PCWSTR MachineName,
    _Reserved_ PVOID Reserved)
{
    HMACHINE Machine = NULL;
    CONFIGRET Result;

    if (Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (MachineName)
    {
        Result = CM_Connect_MachineW(MachineName, &Machine);
        if (Result != CR_SUCCESS)
            return ClassPropertyFinish(Result, NULL);
    }
    if (Property >= SPCRP_MAXIMUM_PROPERTY)
        return ClassPropertyFinish(CR_INVALID_PROPERTY, Machine);

    Result = CM_Set_Class_Registry_PropertyW((LPGUID)ClassGuid, Property + 1, PropertyBuffer, PropertyBufferSize, 0,
                                             Machine);
    return ClassPropertyFinish(Result, Machine);
}

BOOL
WINAPI
SetupDiSetClassRegistryPropertyA(
    _In_ CONST GUID *ClassGuid,
    _In_ DWORD Property,
    _In_reads_bytes_opt_(PropertyBufferSize) CONST BYTE *PropertyBuffer,
    _In_ DWORD PropertyBufferSize,
    _In_opt_ PCSTR MachineName,
    _Reserved_ PVOID Reserved)
{
    HMACHINE Machine = NULL;
    CONFIGRET Result;

    if (Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (MachineName)
    {
        Result = CM_Connect_MachineA(MachineName, &Machine);
        if (Result != CR_SUCCESS)
            return ClassPropertyFinish(Result, NULL);
    }
    if (Property >= SPCRP_MAXIMUM_PROPERTY)
        return ClassPropertyFinish(CR_INVALID_PROPERTY, Machine);

    Result = CM_Set_Class_Registry_PropertyA((LPGUID)ClassGuid, Property + 1, PropertyBuffer, PropertyBufferSize, 0,
                                             Machine);
    return ClassPropertyFinish(Result, Machine);
}
