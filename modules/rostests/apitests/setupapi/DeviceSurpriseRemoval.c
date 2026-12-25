/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests a USB stick pulled out without ejecting it and plugged back in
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

#define STICK_PULLS 12

static HANDLE s_Arrival;
static LONG s_Arrived;
static WCHAR s_Volume[MAX_PATH];

static DWORD CALLBACK
VolumeNotification(HCMNOTIFICATION Notification, PVOID Context, CM_NOTIFY_ACTION Action, PCM_NOTIFY_EVENT_DATA Data,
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

static HANDLE
OpenHub(DEVINST Device, PULONG Port)
{
    WCHAR HubId[MAX_DEVICE_ID_LEN], Interfaces[512];
    DEVINST Hub;
    ULONG Size = sizeof(*Port);

    if (CM_Get_DevNode_Registry_PropertyW(Device, CM_DRP_ADDRESS, NULL, Port, &Size, 0) != CR_SUCCESS ||
        CM_Get_Parent(&Hub, Device, 0) != CR_SUCCESS ||
        CM_Get_Device_IDW(Hub, HubId, ARRAYSIZE(HubId), 0) != CR_SUCCESS ||
        CM_Get_Device_Interface_ListW((LPGUID)&GUID_DEVINTERFACE_USB_HUB, HubId, Interfaces, ARRAYSIZE(Interfaces),
                                      CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS ||
        !Interfaces[0])
    {
        return INVALID_HANDLE_VALUE;
    }
    return CreateFileW(Interfaces, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
}

static DWORD
ReadStickFile(HANDLE File, PCHAR Buffer, DWORD Length)
{
    DWORD Read = 0;

    if (SetFilePointer(File, 0, NULL, FILE_BEGIN) != 0 || !ReadFile(File, Buffer, Length, &Read, NULL))
        return 0;
    return Read;
}

START_TEST(DeviceSurpriseRemoval)
{
    CM_NOTIFY_FILTER Filter;
    HCMNOTIFICATION Notification = NULL;
    USB_CYCLE_PORT_PARAMS Params;
    CHAR Expected[64], Data[64];
    WCHAR Name[MAX_PATH];
    DEVINST Device;
    HANDLE Hub, File = INVALID_HANDLE_VALUE;
    DWORD Length = 0, Read, Returned, Error;
    ULONG Port = 0, Pull;
    WCHAR Letter;

    if (CM_Locate_DevNodeW(&Device, (DEVINSTID_W)L"USB\\VID_46F4&PID_0001\\STICK01", CM_LOCATE_DEVNODE_NORMAL) !=
        CR_SUCCESS)
    {
        skip("No USB stick with serial number STICK01\n");
        return;
    }
    for (Letter = L'C'; Letter <= L'Z' && File == INVALID_HANDLE_VALUE; Letter++)
    {
        wsprintfW(Name, L"%c:\\HELLO.TXT", Letter);
        File = CreateFileW(Name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    }
    if (File == INVALID_HANDLE_VALUE)
    {
        skip("The stick has no HELLO.TXT\n");
        return;
    }
    Length = ReadStickFile(File, Expected, sizeof(Expected));
    ok(Length != 0, "Reading %ls failed: %lu\n", Name, GetLastError());

    Hub = OpenHub(Device, &Port);
    ok(Hub != INVALID_HANDLE_VALUE, "The hub of port %lu could not be opened: %lu\n", Port, GetLastError());
    s_Arrival = CreateEventW(NULL, FALSE, FALSE, NULL);
    ZeroMemory(&Filter, sizeof(Filter));
    Filter.cbSize = sizeof(Filter);
    Filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
    Filter.u.DeviceInterface.ClassGuid = GUID_DEVINTERFACE_VOLUME;
    ok(CM_Register_Notification(&Filter, NULL, VolumeNotification, &Notification) == CR_SUCCESS,
       "CM_Register_Notification failed\n");
    if (Hub == INVALID_HANDLE_VALUE || !Notification || !Length)
        goto Done;

    for (Pull = 1; Pull <= STICK_PULLS; Pull++)
    {
        InterlockedExchange(&s_Arrived, 0);
        Params.ConnectionIndex = Port;
        Params.StatusReturned = 0;
        Returned = 0;
        if (!DeviceIoControl(Hub, IOCTL_USB_HUB_CYCLE_PORT, &Params, sizeof(Params), &Params, sizeof(Params),
                             &Returned, NULL))
        {
            ok(0, "Cycling port %lu failed: %lu\n", Port, GetLastError());
            break;
        }
        WaitForSingleObject(s_Arrival, INFINITE);

        if (File != INVALID_HANDLE_VALUE)
        {
            SetLastError(0xdeadbeef);
            Read = ReadStickFile(File, Data, sizeof(Data));
            Error = GetLastError();
            ok(Read == 0 && Error == ERROR_FILE_INVALID, "A file of the pulled stick read %lu bytes, error %lu\n", Read,
               Error);
            ok(CloseHandle(File), "Closing the file of the pulled stick failed: %lu\n", GetLastError());
            File = INVALID_HANDLE_VALUE;
        }

        wsprintfW(Name, L"%s\\HELLO.TXT", s_Volume);
        File = CreateFileW(Name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "The stick did not mount after pull %lu: %lu\n", Pull, GetLastError());
        if (File == INVALID_HANDLE_VALUE)
            break;
        Read = ReadStickFile(File, Data, sizeof(Data));
        ok(Read == Length && !memcmp(Data, Expected, Length), "HELLO.TXT read %lu bytes after pull %lu\n", Read, Pull);
        CloseHandle(File);
        File = INVALID_HANDLE_VALUE;
    }

Done:
    if (Notification)
        CM_Unregister_Notification(Notification);
    if (s_Arrival)
        CloseHandle(s_Arrival);
    if (Hub != INVALID_HANDLE_VALUE)
        CloseHandle(Hub);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}
