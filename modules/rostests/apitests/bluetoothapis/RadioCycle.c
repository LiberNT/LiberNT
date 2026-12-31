/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Authentication and global state changes on a disposable virtual Bluetooth radio
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <initguid.h>
#include <devguid.h>
#include <cfgmgr32.h>
#include <setupapi.h>
#include <regstr.h>
#include <bthdef.h>
#include <bluetoothapis.h>
#include <bthioctl.h>
#include <bthledef.h>
#include <wine/winebth.h>

typedef BOOL (WINAPI *UPDATE_DRIVER)(HWND, PCWSTR, PCWSTR, DWORD, PBOOL);
typedef DWORD (WINAPI *AUTHENTICATE)(HWND, HANDLE, BLUETOOTH_DEVICE_INFO *, BLUETOOTH_OOB_DATA_INFO *, AUTHENTICATION_REQUIREMENTS);

static HANDLE OpenRadio(DEVINST Node)
{
    SP_DEVICE_INTERFACE_DATA Interface = { sizeof(Interface) };
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    BYTE Buffer[sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) + MAX_PATH * sizeof(WCHAR)];
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W Detail = (PVOID)Buffer;
    HANDLE Radio = INVALID_HANDLE_VALUE;
    HDEVINFO Set;
    DWORD i;

    Set = SetupDiGetClassDevsW(&GUID_BTHPORT_DEVICE_INTERFACE, NULL, NULL, DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    if (Set == INVALID_HANDLE_VALUE)
        return Radio;
    Detail->cbSize = sizeof(*Detail);
    for (i = 0; SetupDiEnumDeviceInterfaces(Set, NULL, &GUID_BTHPORT_DEVICE_INTERFACE, i, &Interface); i++)
    {
        if (SetupDiGetDeviceInterfaceDetailW(Set, &Interface, Detail, sizeof(Buffer), NULL, &Data) && Node == Data.DevInst)
        {
            Radio = CreateFileW(Detail->DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                NULL, OPEN_EXISTING, 0, NULL);
            break;
        }
    }
    SetupDiDestroyDeviceInfoList(Set);
    return Radio;
}

static BOOL ChangeRadio(DEVINST Node, DWORD Change)
{
    SP_PROPCHANGE_PARAMS Params = { { sizeof(SP_CLASSINSTALL_HEADER), DIF_PROPERTYCHANGE }, Change, DICS_FLAG_GLOBAL, 0 };
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    WCHAR Id[MAX_DEVICE_ID_LEN];
    HDEVINFO Set = SetupDiCreateDeviceInfoList(NULL, NULL);
    BOOL Result;

    Result = Set != INVALID_HANDLE_VALUE && CM_Get_Device_IDW(Node, Id, ARRAYSIZE(Id), 0) == CR_SUCCESS &&
             SetupDiOpenDeviceInfoW(Set, Id, NULL, 0, &Data) &&
             SetupDiSetClassInstallParamsW(Set, &Data, &Params.ClassInstallHeader, sizeof(Params)) &&
             SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, Set, &Data);
    ok(Result, "state change %lu failed %#lx\n", Change, GetLastError());
    if (Set != INVALID_HANDLE_VALUE)
        SetupDiDestroyDeviceInfoList(Set);
    return Result;
}

static DWORD CALLBACK RadioNotification(HCMNOTIFICATION Notify, PVOID Context, CM_NOTIFY_ACTION Action,
                                        PCM_NOTIFY_EVENT_DATA Data, DWORD Size)
{
    HANDLE *Radio = Context;
    if (Action == CM_NOTIFY_ACTION_DEVICEQUERYREMOVE)
    {
        CloseHandle(*Radio);
        *Radio = INVALID_HANDLE_VALUE;
    }
    return ERROR_SUCCESS;
}

typedef struct
{
    AUTHENTICATE Authenticate;
    BLUETOOTH_DEVICE_INFO Device;
    HANDLE Radio;
    HANDLE Prompt;
} PAIRING;

static BOOL CALLBACK Prompt(PVOID Context, BLUETOOTH_AUTHENTICATION_CALLBACK_PARAMS *Params)
{
    PAIRING *Pair = Context;
    SetEvent(Pair->Prompt);
    return TRUE;
}

static DWORD WINAPI PairThread(PVOID Context)
{
    PAIRING *Pair = Context;
    return Pair->Authenticate(NULL, Pair->Radio, &Pair->Device, NULL, MITMProtectionNotRequiredGeneralBonding);
}

static void DisableWhilePairing(DEVINST Node, AUTHENTICATE Authenticate)
{
    HMODULE Apis = GetModuleHandleW(L"bluetoothapis.dll");
    DWORD (WINAPI *Register)(const BLUETOOTH_DEVICE_INFO *, HBLUETOOTH_AUTHENTICATION_REGISTRATION *,
                             PFN_AUTHENTICATION_CALLBACK_EX, void *);
    BOOL (WINAPI *Unregister)(HBLUETOOTH_AUTHENTICATION_REGISTRATION);
    DWORD (WINAPI *Respond)(HANDLE, BLUETOOTH_AUTHENTICATE_RESPONSE *);
    HBLUETOOTH_AUTHENTICATION_REGISTRATION Registration = NULL;
    BLUETOOTH_AUTHENTICATE_RESPONSE Response = {0};
    PAIRING Pair = {0};
    HANDLE Events[2];
    DWORD Result;

    Register = (PVOID)GetProcAddress(Apis, "BluetoothRegisterForAuthenticationEx");
    Unregister = (PVOID)GetProcAddress(Apis, "BluetoothUnregisterAuthentication");
    Respond = (PVOID)GetProcAddress(Apis, "BluetoothSendAuthenticationResponseEx");
    ok(Register && Unregister && Respond, "authentication exports unavailable\n");
    if (!Register || !Unregister || !Respond)
        return;
    Pair.Authenticate = Authenticate;
    Pair.Device.dwSize = sizeof(Pair.Device);
    Pair.Device.Address.ullLong = 0x0254425a0002ULL;
    Pair.Radio = OpenRadio(Node);
    Pair.Prompt = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok_int(Register(&Pair.Device, &Registration, Prompt, &Pair), ERROR_SUCCESS);
    if (Registration)
    {
        Events[0] = Pair.Prompt;
        Events[1] = CreateThread(NULL, 0, PairThread, &Pair, 0, NULL);
        Result = WaitForMultipleObjects(2, Events, FALSE, INFINITE);
        ok(Result == WAIT_OBJECT_0, "authentication did not reach the prompt, wait %lu\n", Result);
        CloseHandle(Pair.Radio);
        if (Result == WAIT_OBJECT_0)
        {
            if (!ChangeRadio(Node, DICS_DISABLE))
            {
                Response.bthAddressRemote = Pair.Device.Address;
                Response.authMethod = BLUETOOTH_AUTHENTICATION_METHOD_NUMERIC_COMPARISON;
                Response.negativeResponse = TRUE;
                Respond(NULL, &Response);
            }
            WaitForSingleObject(Events[1], INFINITE);
            GetExitCodeThread(Events[1], &Result);
            ok(Result == ERROR_CANCELLED || Result == ERROR_OPERATION_ABORTED || Result == ERROR_DEVICE_NOT_CONNECTED,
               "pending pairing returned %lu\n", Result);
            ChangeRadio(Node, DICS_ENABLE);
            CM_WaitNoPendingInstallEvents(INFINITE);
        }
        CloseHandle(Events[1]);
        ok(Unregister(Registration), "unregister failed %lu\n", GetLastError());
    }
    else
        CloseHandle(Pair.Radio);
    CloseHandle(Pair.Prompt);
}

static void CheckFlags(DEVINST Node, BOOL Disabled)
{
    ULONG Size = sizeof(ULONG), Type, Flags = 0, Status, Problem;

    ok_int(CM_Get_DevNode_Registry_PropertyW(Node, CM_DRP_CONFIGFLAGS, &Type, &Flags, &Size, 0), CR_SUCCESS);
    ok(!!(Flags & CONFIGFLAG_DISABLED) == Disabled, "unexpected ConfigFlags %#lx\n", Flags);
    ok_int(CM_Get_DevNode_Status(&Status, &Problem, Node, 0), CR_SUCCESS);
    ok((Status & DN_STARTED) && (!Disabled || (Status & DN_NEED_RESTART)), "status %#lx problem %lu\n", Status, Problem);
}

static void DiscoveryLease(DEVINST Node)
{
    HMODULE Apis = GetModuleHandleW(L"bluetoothapis.dll");
    BOOL (WINAPI *Discover)(HANDLE, BOOL) = (PVOID)GetProcAddress(Apis, "BluetoothEnableDiscovery");
    BOOL (WINAPI *Visible)(HANDLE) = (PVOID)GetProcAddress(Apis, "BluetoothIsDiscoverable");
    HANDLE Radio = OpenRadio(Node);

    ok(Discover && Visible && Radio != INVALID_HANDLE_VALUE, "cannot test discovery\n");
    if (Radio == INVALID_HANDLE_VALUE)
        return;
    if (Discover && Visible)
    {
        ok(Discover(Radio, TRUE), "discovery failed %lu\n", GetLastError());
        ok_int(CM_Disable_DevNode(Node, CM_DISABLE_PERSIST), CR_REMOVE_VETOED);
        CheckFlags(Node, TRUE);
        ChangeRadio(Node, DICS_ENABLE);
        CheckFlags(Node, FALSE);
        ok(Visible(Radio), "discovery not restored after veto\n");
        CloseHandle(Radio);
        ChangeRadio(Node, DICS_DISABLE);
        ChangeRadio(Node, DICS_ENABLE);
        CM_WaitNoPendingInstallEvents(INFINITE);
        Radio = OpenRadio(Node);
        ok(Radio != INVALID_HANDLE_VALUE, "cannot reopen radio after discovery\n");
        if (Radio == INVALID_HANDLE_VALUE)
            return;
        ok(Discover(Radio, TRUE), "cannot renew discovery lease %lu\n", GetLastError());
        ok(Discover(Radio, FALSE), "cannot end discovery lease %lu\n", GetLastError());
    }
    CloseHandle(Radio);
}

static void ExerciseRadio(DEVINST Node, AUTHENTICATE Authenticate)
{
    CM_NOTIFY_FILTER Filter = { sizeof(Filter) };
    HCMNOTIFICATION Notify = NULL;
    BLUETOOTH_DEVICE_INFO Device = { sizeof(Device) };
    BTH_LOCAL_RADIO_INFO Local;
    DWORD Bytes, Status, Problem;
    HANDLE Radio;
    ULONG i;

    for (i = 0; i < 2; i++)
    {
        Radio = OpenRadio(Node);
        ok(Radio != INVALID_HANDLE_VALUE, "cannot open radio before cycle %lu\n", i);
        if (Radio == INVALID_HANDLE_VALUE)
            return;
        ok(DeviceIoControl(Radio, IOCTL_BTH_GET_LOCAL_INFO, NULL, 0, &Local, sizeof(Local), &Bytes, NULL),
           "local info before cycle %lu failed %lu\n", i, GetLastError());
        if (i)
        {
            Filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEHANDLE;
            Filter.u.DeviceHandle.hTarget = Radio;
            ok_int(CM_Register_Notification(&Filter, &Radio, RadioNotification, &Notify), CR_SUCCESS);
            ok(DeviceIoControl(Radio, IOCTL_WINEBTH_RADIO_START_DISCOVERY, NULL, 0, NULL, 0, &Bytes, NULL),
               "start inquiry failed %lu\n", GetLastError());
        }
        else
        {
            CloseHandle(Radio);
            Radio = INVALID_HANDLE_VALUE;
        }
        ChangeRadio(Node, DICS_DISABLE);
        if (Notify)
        {
            CM_Unregister_Notification(Notify);
            ok(Radio == INVALID_HANDLE_VALUE, "missing query-remove\n");
        }
        if (Radio != INVALID_HANDLE_VALUE)
            CloseHandle(Radio);
        ok_int(CM_Get_DevNode_Status(&Status, &Problem, Node, 0), CR_SUCCESS);
        ok(!(Status & DN_STARTED) && Problem == CM_PROB_DISABLED, "disabled status %#lx problem %lu\n", Status, Problem);
        ChangeRadio(Node, DICS_ENABLE);
        CM_WaitNoPendingInstallEvents(INFINITE);
        ok_int(CM_Get_DevNode_Status(&Status, &Problem, Node, 0), CR_SUCCESS);
        ok((Status & DN_STARTED) && !Problem, "enabled status %#lx problem %lu\n", Status, Problem);
    }
    Radio = OpenRadio(Node);
    ok(Radio != INVALID_HANDLE_VALUE, "cannot reopen radio\n");
    if (Radio != INVALID_HANDLE_VALUE)
    {
        Device.Address.ullLong = 0x0254425a0001ULL;
        DeviceIoControl(Radio, IOCTL_WINEBTH_RADIO_REMOVE_DEVICE, &Device.Address, sizeof(Device.Address), NULL, 0, &Bytes, NULL);
        ok_int(Authenticate(NULL, Radio, &Device, NULL, MITMProtectionNotRequiredGeneralBonding), ERROR_SUCCESS);
        ok(Device.fAuthenticated && Device.fRemembered && Device.fConnected, "missing completed bond or link\n");
        CloseHandle(Radio);
        DisableWhilePairing(Node, Authenticate);
        Radio = OpenRadio(Node);
        ok(Radio != INVALID_HANDLE_VALUE, "cannot reopen radio after cancelling pairing\n");
        if (Radio != INVALID_HANDLE_VALUE)
        {
            BTH_DEVICE_INFO_LIST List;

            ok(DeviceIoControl(Radio, IOCTL_BTH_GET_DEVICE_INFO, NULL, 0, &List, sizeof(List), &Bytes, NULL),
               "cannot query bonded devices %lu\n", GetLastError());
            ok(List.numOfDevices && (List.deviceList[0].flags & BDIF_PAIRED), "bond did not survive restart\n");
            CloseHandle(Radio);
        }
    }
    DiscoveryLease(Node);
}

START_TEST(RadioCycle)
{
    static const WCHAR HardwareId[] = L"ROOT\\VBTHHCI\0";
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    WCHAR Path[MAX_PATH], Id[MAX_DEVICE_ID_LEN];
    BLUETOOTH_DEVICE_INFO Info = {0};
    HMODULE Props = LoadLibraryW(L"bthprops.cpl");
    AUTHENTICATE Authenticate = Props ? (AUTHENTICATE)GetProcAddress(Props, "BluetoothAuthenticateDeviceEx") : NULL;
    HMODULE Newdev;
    UPDATE_DRIVER Update;
    HDEVINFO Set;
    BOOL Registered, Reboot = FALSE;
    DEVINST Radio;

    if (!Authenticate)
    {
        skip("No Bluetooth API in this image\n");
        return;
    }
    ok_int(Authenticate(NULL, NULL, &Info, NULL, MITMProtectionNotRequired), ERROR_INVALID_PARAMETER);
    if (!GetEnvironmentVariableW(L"VBTHHCI_TEST_INF", Path, ARRAYSIZE(Path)))
    {
        skip("Set VBTHHCI_TEST_INF only in a clean virtual machine\n");
        FreeLibrary(Props);
        return;
    }
    Newdev = LoadLibraryW(L"newdev.dll");
    Update = Newdev ? (UPDATE_DRIVER)GetProcAddress(Newdev, "UpdateDriverForPlugAndPlayDevicesW") : NULL;
    Set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_BLUETOOTH, NULL);
    Registered = Update && Set != INVALID_HANDLE_VALUE &&
                 SetupDiCreateDeviceInfoW(Set, L"VBTHHCI", &GUID_DEVCLASS_BLUETOOTH, NULL, NULL, DICD_GENERATE_ID, &Data) &&
                 SetupDiSetDeviceRegistryPropertyW(Set, &Data, SPDRP_HARDWAREID, (PBYTE)HardwareId, sizeof(HardwareId)) &&
                 SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Set, &Data);
    ok(Registered, "registering virtual controller failed %#lx\n", GetLastError());
    if (Registered)
    {
        ok(Update(NULL, HardwareId, Path, 1, &Reboot), "install failed %#lx\n", GetLastError());
        CM_WaitNoPendingInstallEvents(INFINITE);
        if (CM_Get_Child(&Radio, Data.DevInst, 0) == CR_SUCCESS &&
            CM_Get_Device_IDW(Radio, Id, ARRAYSIZE(Id), 0) == CR_SUCCESS && !_wcsnicmp(Id, L"VBTHHCI\\RADIO\\", 14))
            ExerciseRadio(Radio, Authenticate);
        else
            ok(0, "missing virtual radio child\n");
        ok(SetupDiCallClassInstaller(DIF_REMOVE, Set, &Data), "removing controller failed %#lx\n", GetLastError());
    }
    if (Set != INVALID_HANDLE_VALUE)
        SetupDiDestroyDeviceInfoList(Set);
    if (Newdev)
        FreeLibrary(Newdev);
    FreeLibrary(Props);
}
