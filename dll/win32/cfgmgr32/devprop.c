/*
 * PROJECT:     LiberNT Configuration Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read live device properties from the PnP manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "cfgmgr32_private.h"
#include <winioctl.h>
#include <drivers/cmapi.h>

static LSTATUS
CfgmgrReturnBoolean(struct property *Property, DEVPROP_BOOLEAN Value)
{
    DWORD Capacity = *Property->size;

    *Property->size = sizeof(DEVPROP_BOOLEAN);
    *Property->type = DEVPROP_TYPE_BOOLEAN;
    if (Capacity < sizeof(DEVPROP_BOOLEAN))
        return ERROR_MORE_DATA;
    *(DEVPROP_BOOLEAN *)Property->buffer = Value;
    return ERROR_SUCCESS;
}

LSTATUS
CfgmgrQueryDeviceProperty(DEVINST Node, struct property *Property)
{
    struct
    {
        CMAPI_PROPERTY_RESULT Header;
        BYTE Data[512];
    } Local;
    CMAPI_PROPERTY_REQUEST Request;
    CMAPI_PROPERTY_RESULT *Result = &Local.Header;
    DWORD InputSize, OutputSize, Returned;
    LSTATUS Error;
    HANDLE Device;

    if (!Node || !CfgmgrIdFromDevInst(Node, Request.Instance, ARRAYSIZE(Request.Instance)))
        return ERROR_NOT_FOUND;

    Request.Key = Property->key;
    InputSize = FIELD_OFFSET(CMAPI_PROPERTY_REQUEST, Instance) + (lstrlenW(Request.Instance) + 1) * sizeof(WCHAR);
    OutputSize = sizeof(*Result) + min(sizeof(Local.Data), *Property->size);
    Device = CreateFileW(CMAPI_USER_DEVICE_NAME, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Device == INVALID_HANDLE_VALUE)
        return GetLastError();

    for (;;)
    {
        if (DeviceIoControl(Device, IOCTL_CMAPI_GET_DEVICE_PROPERTY, &Request, InputSize, Result, OutputSize, &Returned, NULL))
        {
            if (Returned < sizeof(*Result) || Returned > OutputSize || Result->Size != Returned - sizeof(*Result))
            {
                Error = ERROR_INVALID_DATA;
                break;
            }
            if (Result->Size)
                memcpy(Property->buffer, Result + 1, Result->Size);
            Error = ERROR_SUCCESS;
            break;
        }

        Error = GetLastError();
        if (Error == ERROR_FILE_NOT_FOUND)
            Error = ERROR_NOT_FOUND;
        if (Error != ERROR_MORE_DATA)
            break;
        if (Returned != sizeof(*Result) || Result->Size <= OutputSize - sizeof(*Result) ||
            Result->Size > MAXDWORD - sizeof(*Result))
        {
            Error = ERROR_INVALID_DATA;
            break;
        }
        if (Result->Size > *Property->size)
            break;

        OutputSize = sizeof(*Result) + Result->Size;
        if (Result != &Local.Header)
            free(Result);
        Result = malloc(OutputSize);
        if (!Result)
        {
            Error = ERROR_OUTOFMEMORY;
            break;
        }
    }

    CloseHandle(Device);
    if (Error == ERROR_SUCCESS || Error == ERROR_MORE_DATA)
    {
        *Property->size = Result->Size;
        *Property->type = Result->Type;
    }
    if (Result != &Local.Header)
        free(Result);
    if (Error == ERROR_NO_SUCH_DEVICE)
    {
        if (IsEqualDevPropKey(Property->key, DEVPKEY_Device_IsPresent) ||
            IsEqualDevPropKey(Property->key, DEVPKEY_Device_HasProblem) ||
            IsEqualDevPropKey(Property->key, DEVPKEY_Device_IsRebootRequired))
            return CfgmgrReturnBoolean(Property, DEVPROP_FALSE);
        return ERROR_NOT_FOUND;
    }
    return Error;
}

LSTATUS
CfgmgrQueryMachineContainer(DEVINST Node, struct property *Property)
{
    static const GUID Machine = { 0, 0, 0, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff } };
    GUID Container;
    DEVPROPTYPE Type;
    ULONG Size = sizeof(Container);

    if (CM_Get_DevNode_PropertyW(Node, &DEVPKEY_Device_ContainerId, &Type, (BYTE *)&Container, &Size, 0) != CR_SUCCESS ||
        Type != DEVPROP_TYPE_GUID || Size != sizeof(Container))
        return ERROR_NOT_FOUND;

    return CfgmgrReturnBoolean(Property, IsEqualGUID(&Container, &Machine) ? DEVPROP_TRUE : DEVPROP_FALSE);
}
