/*
 * PROJECT:     LiberNT Bluetooth
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Connections of the paired devices, shared by Settings, Explorer and the system tray
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#include <setupapi.h>
#include <cfgmgr32.h>
#include <bthdef.h>
#include <bthioctl.h>
#include <libernt/drivers/bthlocal.h>

#define BTH_RADIO_MAX_LISTED 64

typedef struct _BTH_RADIO_WATCH
{
    HWND Window;
    UINT Message;
    PVOID volatile Radio;
    HCMNOTIFICATION Notification;
} BTH_RADIO_WATCH, *PBTH_RADIO_WATCH;

static inline HANDLE
BthOpenRadio(VOID)
{
    union
    {
        SP_DEVICE_INTERFACE_DETAIL_DATA_W Detail;
        BYTE Bytes[FIELD_OFFSET(SP_DEVICE_INTERFACE_DETAIL_DATA_W, DevicePath) + MAX_PATH * sizeof(WCHAR)];
    } Buffer;
    SP_DEVICE_INTERFACE_DATA Data = { sizeof(Data) };
    HANDLE Radio = INVALID_HANDLE_VALUE;
    HDEVINFO Set;

    Set = SetupDiGetClassDevsW(&GUID_BTHPORT_DEVICE_INTERFACE, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (Set == INVALID_HANDLE_VALUE)
        return NULL;
    Buffer.Detail.cbSize = sizeof(Buffer.Detail);
    if (SetupDiEnumDeviceInterfaces(Set, NULL, &GUID_BTHPORT_DEVICE_INTERFACE, 0, &Data) &&
        SetupDiGetDeviceInterfaceDetailW(Set, &Data, &Buffer.Detail, sizeof(Buffer), NULL, NULL))
    {
        Radio = CreateFileW(Buffer.Detail.DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            NULL, OPEN_EXISTING, 0, NULL);
    }
    SetupDiDestroyDeviceInfoList(Set);
    return Radio == INVALID_HANDLE_VALUE ? NULL : Radio;
}

static inline DWORD
BthSetConnection(ULONGLONG Address, BOOL Connect)
{
    BTHMINI_CONNECTION Connection = { Address, (ULONG)!!Connect, 0 };
    HANDLE Radio = BthOpenRadio();
    DWORD Error = ERROR_SUCCESS, Bytes;

    if (!Radio)
        return ERROR_DEVICE_NOT_CONNECTED;
    if (!DeviceIoControl(Radio, IOCTL_BTHMINI_SET_CONNECTION, &Connection, sizeof(Connection), NULL, 0, &Bytes, NULL))
        Error = GetLastError();
    CloseHandle(Radio);
    return Connect && Error && Error != ERROR_BUSY ? ERROR_DEVICE_UNREACHABLE : Error;
}

/* Returns how many paired devices are connected and lists their names, one per line, as far as they fit */
static inline UINT
BthConnectedDevices(HANDLE Radio, PWSTR Names, UINT Length)
{
    DWORD Size = FIELD_OFFSET(BTH_DEVICE_INFO_LIST, deviceList) + BTH_RADIO_MAX_LISTED * sizeof(BTH_DEVICE_INFO), Bytes = 0;
    PBTH_DEVICE_INFO_LIST List = (PBTH_DEVICE_INFO_LIST)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    UINT Connected = 0, Used = 0;

    Names[0] = UNICODE_NULL;
    if (!List)
        return 0;
    if (DeviceIoControl(Radio, IOCTL_BTH_GET_DEVICE_INFO, NULL, 0, List, Size, &Bytes, NULL))
    {
        for (ULONG i = 0; i < List->numOfDevices && i < BTH_RADIO_MAX_LISTED; i++)
        {
            const BTH_DEVICE_INFO *Device = &List->deviceList[i];
            WCHAR Name[BTH_MAX_NAME_SIZE];
            int Count;

            if (Bytes < FIELD_OFFSET(BTH_DEVICE_INFO_LIST, deviceList) + (i + 1) * sizeof(*Device))
                break;
            if (!((Device->flags & BDIF_PAIRED) && (Device->flags & BDIF_CONNECTED)) &&
                !((Device->flags & BDIF_LE_PAIRED) && (Device->flags & BDIF_LE_CONNECTED)))
                continue;
            Connected++;
            Count = MultiByteToWideChar(CP_UTF8, 0, Device->name, (int)strnlen(Device->name, sizeof(Device->name)),
                                        Name, BTH_MAX_NAME_SIZE);
            if (Count <= 0 || Used + Count + 2 > Length)
                continue;
            if (Used)
                Names[Used++] = L'\n';
            CopyMemory(Names + Used, Name, Count * sizeof(WCHAR));
            Used += Count;
            Names[Used] = UNICODE_NULL;
        }
    }
    HeapFree(GetProcessHeap(), 0, List);
    return Connected;
}

static DWORD CALLBACK
BthWatchEvent(HCMNOTIFICATION Notification, PVOID Context, CM_NOTIFY_ACTION Action, PCM_NOTIFY_EVENT_DATA Data, DWORD Size)
{
    PBTH_RADIO_WATCH Watch = (PBTH_RADIO_WATCH)Context;
    const ULONG Shown = BDIF_NAME | BDIF_PAIRED | BDIF_CONNECTED | BDIF_LE_PAIRED | BDIF_LE_CONNECTED;
    const BTH_RADIO_IN_RANGE *Range;
    HANDLE Radio;

    switch (Action)
    {
        /* The window opens the radio again when it hears of a change, which would stop its removal */
        case CM_NOTIFY_ACTION_DEVICEQUERYREMOVE:
        case CM_NOTIFY_ACTION_DEVICEREMOVEPENDING:
        case CM_NOTIFY_ACTION_DEVICEREMOVECOMPLETE:
            Radio = InterlockedExchangePointer(&Watch->Radio, NULL);
            if (Radio)
                CloseHandle(Radio);
            if (Action != CM_NOTIFY_ACTION_DEVICEREMOVECOMPLETE)
                return ERROR_SUCCESS;
            break;

        case CM_NOTIFY_ACTION_DEVICEQUERYREMOVEFAILED:
            break;

        case CM_NOTIFY_ACTION_DEVICECUSTOMEVENT:
            if (Size < FIELD_OFFSET(CM_NOTIFY_EVENT_DATA, u.DeviceHandle.Data) + sizeof(*Range) ||
                !IsEqualGUID(Data->u.DeviceHandle.EventGuid, GUID_BLUETOOTH_RADIO_IN_RANGE) ||
                Data->u.DeviceHandle.DataSize < sizeof(*Range))
                return ERROR_SUCCESS;
            Range = (const BTH_RADIO_IN_RANGE *)Data->u.DeviceHandle.Data;
            if (!((Range->deviceInfo.flags ^ Range->previousDeviceFlags) & Shown))
                return ERROR_SUCCESS;
            break;

        default:
            return ERROR_SUCCESS;
    }
    PostMessageW(Watch->Window, Watch->Message, 0, 0);
    return ERROR_SUCCESS;
}

static inline VOID
BthWatchStop(PBTH_RADIO_WATCH Watch)
{
    HANDLE Radio;

    if (Watch->Notification)
        CM_Unregister_Notification(Watch->Notification);
    Watch->Notification = NULL;
    Radio = InterlockedExchangePointer(&Watch->Radio, NULL);
    if (Radio)
        CloseHandle(Radio);
}

/* Posts Message to Window on every change of a paired device, until the radio goes away or the watch stops */
static inline BOOL
BthWatchStart(PBTH_RADIO_WATCH Watch, HWND Window, UINT Message)
{
    CM_NOTIFY_FILTER Filter = { sizeof(Filter) };
    HANDLE Radio;

    if (Watch->Radio && Watch->Window == Window && Watch->Message == Message)
        return TRUE;
    BthWatchStop(Watch);
    Radio = BthOpenRadio();
    if (!Radio)
        return FALSE;
    Watch->Window = Window;
    Watch->Message = Message;
    Watch->Radio = Radio;
    Filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEHANDLE;
    Filter.u.DeviceHandle.hTarget = Radio;
    if (CM_Register_Notification(&Filter, Watch, BthWatchEvent, &Watch->Notification) == CR_SUCCESS)
        return TRUE;
    Watch->Notification = NULL;
    BthWatchStop(Watch);
    return FALSE;
}
