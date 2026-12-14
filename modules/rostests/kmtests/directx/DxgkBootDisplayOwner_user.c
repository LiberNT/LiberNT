/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that an adapter added while the desktop is up leaves the display to the desktop
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <winuser.h>
#include <winreg.h>
#include <setupapi.h>
#include <newdev.h>
#include <cfgmgr32.h>
#include <swdevice.h>
#include <initguid.h>
#include <ntddvdeo.h>

#define TEST_ENUMERATOR L"KmtestBootDisplay"
#define TEST_INSTANCE   L"Owner0001"
#define TEST_DEVICE_ID  L"SWD\\" TEST_ENUMERATOR L"\\" TEST_INSTANCE
#define TEST_LINK_PART  L"SWD#KMTESTBOOTDISPLAY#OWNER0001#"
#define ARRIVAL_LIMIT   15000

typedef struct _CREATE_CONTEXT
{
    HANDLE Event;
    HRESULT Result;
} CREATE_CONTEXT, *PCREATE_CONTEXT;

static VOID WINAPI
CreateCallback(HSWDEVICE Device, HRESULT CreateResult, PVOID Context, PCWSTR InstanceId)
{
    PCREATE_CONTEXT Create = Context;

    UNREFERENCED_PARAMETER(Device);
    trace("The adapter %ls was created with 0x%08lx\n", InstanceId ? InstanceId : L"", CreateResult);
    Create->Result = CreateResult;
    SetEvent(Create->Event);
}

static DWORD CALLBACK
AdapterArrived(HCMNOTIFICATION Notify, PVOID Context, CM_NOTIFY_ACTION Action, PCM_NOTIFY_EVENT_DATA Data, DWORD Size)
{
    UNREFERENCED_PARAMETER(Notify);
    UNREFERENCED_PARAMETER(Size);
    if (Action == CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL &&
        wcsstr(_wcsupr(Data->u.DeviceInterface.SymbolicLink), TEST_LINK_PART))
        SetEvent(Context);
    return ERROR_SUCCESS;
}

/* An adapter without memory resources: the remote display adapter or, where it does not exist, the software one */
static const struct
{
    WCHAR HardwareIds[32];
    PCWSTR Inf;
} Adapters[] =
{
    { L"RdpVdd_RemoteDisplay\0", L"%SystemRoot%\\INF\\rdpvdd.inf" },
    { L"ROOT\\BasicRender\0", L"%SystemRoot%\\INF\\basicrender.inf" },
};

static ULONG
FindAdapter(PWSTR InfPath, ULONG Length)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Adapters); Index++)
    {
        if (ExpandEnvironmentStringsW(Adapters[Index].Inf, InfPath, Length) &&
            GetFileAttributesW(InfPath) != INVALID_FILE_ATTRIBUTES)
        {
            break;
        }
    }
    return Index;
}

START_TEST(DxgkBootDisplayOwner)
{
    CM_NOTIFY_FILTER Filter = { 0 };
    SW_DEVICE_CREATE_INFO Info = { 0 };
    HCMNOTIFICATION Notify = NULL;
    HSWDEVICE Device = NULL;
    CREATE_CONTEXT Create = { NULL, E_PENDING };
    HANDLE Arrived;
    BOOL Created = FALSE;
    DEVINST DevInst;
    CONFIGRET cr;
    HRESULT hr;
    WCHAR InfPath[MAX_PATH];
    BOOL Reboot = FALSE;
    ULONG Adapter = FindAdapter(InfPath, RTL_NUMBER_OF(InfPath));

    if (skip(Adapter < RTL_NUMBER_OF(Adapters), "No driver for a second adapter\n"))
        return;
    KmtRunKernelTest("DxgkBootDisplayOwner");

    Create.Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    Arrived = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Create.Event != NULL && Arrived != NULL, "CreateEventW failed with %lu\n", GetLastError());
    Filter.cbSize = sizeof(Filter);
    Filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
    Filter.u.DeviceInterface.ClassGuid = GUID_DEVINTERFACE_DISPLAY_ADAPTER;
    cr = CM_Register_Notification(&Filter, Arrived, AdapterArrived, &Notify);
    ok(cr == CR_SUCCESS, "CM_Register_Notification returned %lu\n", cr);

    Info.cbSize = sizeof(Info);
    Info.pszInstanceId = TEST_INSTANCE;
    Info.pszzHardwareIds = Adapters[Adapter].HardwareIds;
    Info.CapabilityFlags = SWDeviceCapabilitiesRemovable | SWDeviceCapabilitiesSilentInstall |
                           SWDeviceCapabilitiesDriverRequired;
    Info.pszDeviceDescription = L"Kmtest second display adapter";
    hr = SwDeviceCreate(TEST_ENUMERATOR, L"HTREE\\ROOT\\0", &Info, 0, NULL, CreateCallback, &Create, &Device);
    if (SUCCEEDED(hr))
        Created = WaitForSingleObject(Create.Event, ARRIVAL_LIMIT) == WAIT_OBJECT_0 && SUCCEEDED(Create.Result);
    if (Created)
    {
        /* Nobody else installs the driver in a session without an interactive logon */
        if (!UpdateDriverForPlugAndPlayDevicesW(NULL, Adapters[Adapter].HardwareIds, InfPath,
                                                INSTALLFLAG_NONINTERACTIVE, &Reboot))
        {
            trace("UpdateDriverForPlugAndPlayDevicesW failed with 0x%08lx\n", GetLastError());
        }
    }
    if (cr == CR_SUCCESS && Created && WaitForSingleObject(Arrived, ARRIVAL_LIMIT) == WAIT_OBJECT_0)
    {
        KmtRunKernelTest("DxgkBootDisplayOwner");
    }
    else
    {
        skip(FALSE, "No second adapter, SwDeviceCreate returned 0x%08lx and 0x%08lx\n", hr, Create.Result);
    }

    if (Device)
        SwDeviceClose(Device);
    if (Notify)
        CM_Unregister_Notification(Notify);
    if (Created && CM_Locate_DevNodeW(&DevInst, (DEVINSTID_W)TEST_DEVICE_ID, CM_LOCATE_DEVNODE_PHANTOM) == CR_SUCCESS)
        CM_Uninstall_DevNode(DevInst, 0);
    CloseHandle(Create.Event);
    CloseHandle(Arrived);
}
