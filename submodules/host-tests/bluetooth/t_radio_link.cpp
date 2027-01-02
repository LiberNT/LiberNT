/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The shell follows, connects and disconnects the paired devices of a radio
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <climits>
#include <algorithm>
#include <string>
#include <vector>
#include "base/applications/systemsettings/page_devices.cpp"
#include <hostcheck.h>
#include <hostkernel32.h>

#define RADIO ((HANDLE)7)

static UCHAR Reply[FIELD_OFFSET(BTH_DEVICE_INFO_LIST, deviceList) + BTH_RADIO_MAX_LISTED * sizeof(BTH_DEVICE_INFO)];
static ULONG ReplySize, Open, Opens, Posts, Registered, Error;
static BTHMINI_CONNECTION Sent;
static PCM_NOTIFY_CALLBACK Callback;
static PVOID CallbackContext;
static BOOL NoRadio, FailRegister;

WINSETUPAPI HDEVINFO WINAPI SetupDiGetClassDevsW(CONST GUID *Class, PCWSTR Name, HWND Window, DWORD Options) { return (HDEVINFO)1; }
WINSETUPAPI BOOL WINAPI SetupDiDestroyDeviceInfoList(HDEVINFO Set) { return TRUE; }

WINSETUPAPI BOOL WINAPI
SetupDiEnumDeviceInterfaces(HDEVINFO Set, PSP_DEVINFO_DATA Info, CONST GUID *Class, DWORD Index, PSP_DEVICE_INTERFACE_DATA Data)
{
    HOST_CHECK(IsEqualGUID(*Class, GUID_BTHPORT_DEVICE_INTERFACE) && !Index);
    return !NoRadio;
}

WINSETUPAPI BOOL WINAPI
SetupDiGetDeviceInterfaceDetailW(HDEVINFO Set, PSP_DEVICE_INTERFACE_DATA Data, PSP_DEVICE_INTERFACE_DETAIL_DATA_W Detail,
                                 DWORD Size, PDWORD Required, PSP_DEVINFO_DATA Info)
{
    HOST_CHECK(Detail->cbSize == sizeof(*Detail));
    CopyMemory(Detail->DevicePath, L"radio", sizeof(L"radio"));
    return TRUE;
}

HANDLE WINAPI
CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Mode, DWORD Options, HANDLE Model)
{
    HOST_CHECK(!lstrcmpW(Name, L"radio"));
    Open++;
    Opens++;
    return RADIO;
}

BOOL WINAPI CloseHandle(HANDLE Handle) { HOST_CHECK(Handle == RADIO && Open); Open--; return TRUE; }
DWORD WINAPI GetLastError(VOID) { return Error; }

BOOL WINAPI
DeviceIoControl(HANDLE Device, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned,
                LPOVERLAPPED Overlapped)
{
    HOST_CHECK(Device == RADIO && Open);
    if (Code == IOCTL_BTH_GET_DEVICE_INFO)
    {
        HOST_CHECK(OutSize >= ReplySize);
        CopyMemory(Out, Reply, ReplySize);
        *Returned = ReplySize;
        return TRUE;
    }
    HOST_CHECK(Code == IOCTL_BTHMINI_SET_CONNECTION && InSize == sizeof(Sent));
    CopyMemory(&Sent, In, sizeof(Sent));
    return !Error;
}

BOOL WINAPI
PostMessageW(HWND Window, UINT Message, WPARAM First, LPARAM Second)
{
    HOST_CHECK(Window == (HWND)3 && Message == 5);
    Posts++;
    return TRUE;
}

CMAPI CONFIGRET WINAPI
CM_Register_Notification(PCM_NOTIFY_FILTER Filter, PVOID Context, PCM_NOTIFY_CALLBACK Notify, PHCMNOTIFICATION Handle)
{
    HOST_CHECK(Filter->cbSize == sizeof(*Filter) && Filter->FilterType == CM_NOTIFY_FILTER_TYPE_DEVICEHANDLE);
    HOST_CHECK(Filter->u.DeviceHandle.hTarget == RADIO);
    if (FailRegister)
        return CR_FAILURE;
    Callback = Notify;
    CallbackContext = Context;
    *Handle = (HCMNOTIFICATION)9;
    Registered++;
    return CR_SUCCESS;
}

CMAPI CONFIGRET WINAPI
CM_Unregister_Notification(HCMNOTIFICATION Handle)
{
    HOST_CHECK(Handle == (HCMNOTIFICATION)9 && Registered);
    Registered--;
    return CR_SUCCESS;
}

static VOID
Notify(CM_NOTIFY_ACTION Action, ULONG Before, ULONG After)
{
    UCHAR Buffer[FIELD_OFFSET(CM_NOTIFY_EVENT_DATA, u.DeviceHandle.Data) + sizeof(BTH_RADIO_IN_RANGE)] = { 0 };
    PCM_NOTIFY_EVENT_DATA Data = (PCM_NOTIFY_EVENT_DATA)Buffer;
    BTH_RADIO_IN_RANGE *Range = (BTH_RADIO_IN_RANGE *)Data->u.DeviceHandle.Data;

    Data->FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEHANDLE;
    Data->u.DeviceHandle.EventGuid = GUID_BLUETOOTH_RADIO_IN_RANGE;
    Data->u.DeviceHandle.DataSize = sizeof(*Range);
    Range->previousDeviceFlags = Before;
    Range->deviceInfo.flags = After;
    HOST_CHECK(Callback((HCMNOTIFICATION)9, CallbackContext, Action, Data, sizeof(Buffer)) == ERROR_SUCCESS);
}

static VOID
Watch(VOID)
{
    BTH_RADIO_WATCH Radio = { 0 };

    HOST_CHECK(BthWatchStart(&Radio, (HWND)3, 5) && Open == 1 && Registered == 1);
    HOST_CHECK(BthWatchStart(&Radio, (HWND)3, 5) && Opens == 1 && Registered == 1);
    Notify(CM_NOTIFY_ACTION_DEVICECUSTOMEVENT, BDIF_PAIRED, BDIF_PAIRED | BDIF_RSSI);
    HOST_CHECK(Posts == 0);
    Notify(CM_NOTIFY_ACTION_DEVICECUSTOMEVENT, BDIF_PAIRED, BDIF_PAIRED | BDIF_CONNECTED);
    HOST_CHECK(Posts == 1);
    Notify(CM_NOTIFY_ACTION_DEVICECUSTOMEVENT, BDIF_LE_PAIRED | BDIF_LE_CONNECTED, BDIF_LE_PAIRED);
    HOST_CHECK(Posts == 2);

    Notify(CM_NOTIFY_ACTION_DEVICEQUERYREMOVE, 0, 0);
    HOST_CHECK(!Open && Posts == 2);
    Notify(CM_NOTIFY_ACTION_DEVICEQUERYREMOVEFAILED, 0, 0);
    HOST_CHECK(Posts == 3);
    HOST_CHECK(BthWatchStart(&Radio, (HWND)3, 5) && Open == 1 && Registered == 1);
    Notify(CM_NOTIFY_ACTION_DEVICEQUERYREMOVE, 0, 0);
    Notify(CM_NOTIFY_ACTION_DEVICEREMOVECOMPLETE, 0, 0);
    HOST_CHECK(!Open && Posts == 4);
    BthWatchStop(&Radio);
    HOST_CHECK(!Open && !Registered);

    FailRegister = TRUE;
    HOST_CHECK(!BthWatchStart(&Radio, (HWND)3, 5) && !Open && !Radio.Radio);
    FailRegister = FALSE;
    NoRadio = TRUE;
    HOST_CHECK(!BthWatchStart(&Radio, (HWND)3, 5) && !Open && !Radio.Radio);
    NoRadio = FALSE;
}

static VOID
Add(ULONG Flags, PCSTR Name)
{
    PBTH_DEVICE_INFO_LIST List = (PBTH_DEVICE_INFO_LIST)Reply;
    PBTH_DEVICE_INFO Device = &List->deviceList[List->numOfDevices++];

    Device->flags = Flags;
    strcpy(Device->name, Name);
    ReplySize = (ULONG)((PUCHAR)(Device + 1) - Reply);
}

static VOID
Names(VOID)
{
    WCHAR Text[16];

    Add(BDIF_PAIRED | BDIF_CONNECTED, "Head");
    Add(BDIF_PAIRED, "Away");
    Add(BDIF_LE_PAIRED | BDIF_LE_CONNECTED, "Mouse");
    Add(BDIF_CONNECTED, "Stranger");
    Add(BDIF_PAIRED | BDIF_LE_CONNECTED, "Other link");
    HOST_CHECK(BthConnectedDevices(BthOpenRadio(), Text, _countof(Text)) == 2 && !lstrcmpW(Text, L"Head\nMouse"));
    Add(BDIF_PAIRED | BDIF_CONNECTED, "Much too long");
    Add(BDIF_PAIRED | BDIF_CONNECTED, "");
    HOST_CHECK(BthConnectedDevices(RADIO, Text, _countof(Text)) == 4 && !lstrcmpW(Text, L"Head\nMouse"));
    ReplySize -= 3 * sizeof(BTH_DEVICE_INFO);
    HOST_CHECK(BthConnectedDevices(RADIO, Text, _countof(Text)) == 2 && Text[4] == L'\n');
    ReplySize = 0;
    HOST_CHECK(BthConnectedDevices(RADIO, Text, _countof(Text)) == 0 && !Text[0]);
    CloseHandle(RADIO);
}

static VOID
Connect(VOID)
{
    HOST_CHECK(BthSetConnection(0x112233445566ULL, TRUE) == ERROR_SUCCESS && !Open);
    HOST_CHECK(Sent.Address == 0x112233445566ULL && Sent.Connect == 1 && !Sent.Reserved);
    HOST_CHECK(BthSetConnection(0x112233445566ULL, FALSE) == ERROR_SUCCESS && Sent.Connect == 0);
    Error = ERROR_SEM_TIMEOUT;
    HOST_CHECK(BthSetConnection(1, TRUE) == ERROR_DEVICE_UNREACHABLE && !Open);
    Error = ERROR_BUSY;
    HOST_CHECK(BthSetConnection(1, TRUE) == ERROR_BUSY);
    Error = ERROR_NOT_FOUND;
    HOST_CHECK(BthSetConnection(1, FALSE) == ERROR_NOT_FOUND);
    NoRadio = TRUE;
    HOST_CHECK(BthSetConnection(1, TRUE) == ERROR_DEVICE_NOT_CONNECTED);
}

int
main(void)
{
    Watch();
    Names();
    Connect();
    return HOST_CHECK_DONE();
}
