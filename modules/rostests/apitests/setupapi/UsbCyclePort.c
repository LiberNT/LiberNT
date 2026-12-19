/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that cycling the port of a USB stick unplugs it and plugs it back in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <winioctl.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <ntddstor.h>
#include <usbiodef.h>
#include <usbioctl.h>

static HANDLE s_Arrival;
static LONG s_Arrived;
static WCHAR s_Volume[MAX_PATH];

static DWORD CALLBACK
VolumeArrival(HCMNOTIFICATION Notification, PVOID Context, CM_NOTIFY_ACTION Action, PCM_NOTIFY_EVENT_DATA Data,
              DWORD Size)
{
    UNREFERENCED_PARAMETER(Notification);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Size);

    if (Action == CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL && InterlockedCompareExchange(&s_Arrived, 1, 0) == 0)
    {
        lstrcpynW(s_Volume, Data->u.DeviceInterface.SymbolicLink, ARRAYSIZE(s_Volume));
        SetEvent(s_Arrival);
    }
    return ERROR_SUCCESS;
}

START_TEST(UsbCyclePort)
{
    WCHAR HubId[MAX_DEVICE_ID_LEN], Interfaces[512], Name[MAX_PATH];
    CM_NOTIFY_FILTER Filter;
    HCMNOTIFICATION Notification = NULL;
    USB_CYCLE_PORT_PARAMS Params;
    DEVINST Device, Hub, Again;
    HANDLE HubHandle = INVALID_HANDLE_VALUE, File;
    ULONG Port = 0, Size = sizeof(Port);
    DWORD Returned = 0;

    if (CM_Locate_DevNodeW(&Device, (DEVINSTID_W)L"USB\\VID_46F4&PID_0001\\STICK01", CM_LOCATE_DEVNODE_NORMAL) !=
        CR_SUCCESS)
    {
        skip("No USB stick with serial number STICK01\n");
        return;
    }
    ok(CM_Get_DevNode_Registry_PropertyW(Device, CM_DRP_ADDRESS, NULL, &Port, &Size, 0) == CR_SUCCESS,
       "The stick has no port number\n");
    ok(CM_Get_Parent(&Hub, Device, 0) == CR_SUCCESS && CM_Get_Device_IDW(Hub, HubId, ARRAYSIZE(HubId), 0) == CR_SUCCESS,
       "The stick has no hub\n");
    if (CM_Get_Device_Interface_ListW((LPGUID)&GUID_DEVINTERFACE_USB_HUB, HubId, Interfaces, ARRAYSIZE(Interfaces),
                                      CM_GET_DEVICE_INTERFACE_LIST_PRESENT) == CR_SUCCESS && Interfaces[0])
    {
        HubHandle = CreateFileW(Interfaces, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0,
                                NULL);
    }
    ok(HubHandle != INVALID_HANDLE_VALUE, "The hub %ls could not be opened: %lu\n", HubId, GetLastError());

    s_Arrival = CreateEventW(NULL, TRUE, FALSE, NULL);
    ZeroMemory(&Filter, sizeof(Filter));
    Filter.cbSize = sizeof(Filter);
    Filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
    Filter.u.DeviceInterface.ClassGuid = GUID_DEVINTERFACE_VOLUME;
    ok(CM_Register_Notification(&Filter, NULL, VolumeArrival, &Notification) == CR_SUCCESS,
       "CM_Register_Notification failed\n");
    if (HubHandle == INVALID_HANDLE_VALUE || !Notification)
        goto Done;

    Params.ConnectionIndex = Port;
    Params.StatusReturned = 0;
    ok(DeviceIoControl(HubHandle, IOCTL_USB_HUB_CYCLE_PORT, &Params, sizeof(Params), &Params, sizeof(Params),
                       &Returned, NULL),
       "Cycling port %lu failed: %lu\n", Port, GetLastError());
    WaitForSingleObject(s_Arrival, INFINITE);

    ok(CM_Locate_DevNodeW(&Again, (DEVINSTID_W)L"USB\\VID_46F4&PID_0001\\STICK01", CM_LOCATE_DEVNODE_NORMAL) ==
       CR_SUCCESS, "The stick did not come back\n");
    wsprintfW(Name, L"%s\\HELLO.TXT", s_Volume);
    File = CreateFileW(Name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls could not be opened: %lu\n", Name, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

Done:
    if (Notification)
        CM_Unregister_Notification(Notification);
    if (s_Arrival)
        CloseHandle(s_Arrival);
    if (HubHandle != INVALID_HANDLE_VALUE)
        CloseHandle(HubHandle);
}
