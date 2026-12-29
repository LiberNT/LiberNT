/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Radio state after a removal veto and Bluetooth device info projection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cfgmgr32.h>
#include <setupapi.h>
#include <regstr.h>
#include <bthdef.h>
#include <bluetoothapis.h>
#include <hostcheck.h>

typedef struct
{
    WCHAR szInstance[8][MAX_DEVICE_ID_LEN];
    BOOL bDisabled[8];
    BOOL Bluetooth;
    UINT cDevices;
} TFYDEVICES;

static ULONG Status, Problem, Flags;
static CONFIGRET ReadStatus(PULONG State, PULONG Code, DEVINST Node, ULONG Options)
{
    *State = Status;
    *Code = Problem;
    return CR_SUCCESS;
}

static CONFIGRET ReadProperty(DEVINST Node, ULONG Property, PULONG Type, PVOID Data, PULONG Size, ULONG Options)
{
    if (Property != CM_DRP_CONFIGFLAGS || *Size != sizeof(Flags))
        return CR_FAILURE;
    *(PULONG)Data = Flags;
    if (Type)
        *Type = REG_DWORD;
    return CR_SUCCESS;
}

#define CM_Get_DevNode_Status ReadStatus
#define CM_Get_DevNode_Registry_PropertyW ReadProperty
#define StringCchCopyW(d,n,s) ((void)0)
#define MultiByteToWideChar(...) ((void)0)
#include "drivers/bluetooth/include/radiostate.h"
#include "tray_radio.h"
#include "device_info.h"

static HANDLE DiscoveryRadio, ScanCancelled;
static SRWLOCK DiscoveredLock;
static ULONG Closed, Cancelled;
static struct { void (*push_back)(BLUETOOTH_DEVICE_INFO); } Discovered;
static BOOL CloseRadio(HANDLE Radio)
{
    if (Radio == (HANDLE)1)
        Closed++;
    return TRUE;
}

static BOOL CancelScan(HANDLE Event)
{
    if (Event == (HANDLE)2)
        Cancelled++;
    return TRUE;
}

#define DeviceIoControl(...) ((void)0)
#define CloseHandle CloseRadio
#define SetEvent CancelScan
#define AcquireSRWLockExclusive(lock) ((void)0)
#define ReleaseSRWLockExclusive(lock) ((void)0)
#define PostMessageW(...) ((void)0)
#undef IsEqualGUID
#define IsEqualGUID(a,b) FALSE
#include "scan.h"

static BOOL Disabled(ULONG State, ULONG Code, ULONG Config)
{
    TFYDEVICES Devices = {0};

    Status = State;
    Problem = Code;
    Flags = Config;
    Devices.Bluetooth = TRUE;
    TfyAddDevice(&Devices, 1, L"Radio");
    return Devices.cDevices == 1 && Devices.bDisabled[0];
}

int main(void)
{
    BLUETOOTH_DEVICE_INFO Device;
    BTH_DEVICE_INFO Info = {0};

    HOST_CHECK(Disabled(DN_HAS_PROBLEM, CM_PROB_DISABLED, 0));
    HOST_CHECK(Disabled(DN_STARTED | DN_NEED_RESTART, 0, CONFIGFLAG_DISABLED));
    HOST_CHECK(Disabled(DN_STARTED, 0, CONFIGFLAG_DISABLED));
    HOST_CHECK(!Disabled(DN_STARTED | DN_NEED_RESTART, 0, 0));
    HOST_CHECK(!Disabled(DN_STARTED, 0, 0));
    Info.flags = BDIF_LE | BDIF_LE_CONNECTED;
    device_info_from_bth_info(&Device, &Info);
    HOST_CHECK(Device.fConnected && !Device.fRemembered && !Device.fAuthenticated);
    Info.flags = BDIF_LE | BDIF_LE_PAIRED | BDIF_LE_PERSONAL;
    device_info_from_bth_info(&Device, &Info);
    HOST_CHECK(!Device.fConnected && Device.fRemembered && Device.fAuthenticated);
    Info.flags = BDIF_BR | BDIF_PAIRED | BDIF_PERSONAL | BDIF_CONNECTED;
    device_info_from_bth_info(&Device, &Info);
    HOST_CHECK(Device.fConnected && Device.fRemembered && Device.fAuthenticated);
    DiscoveryRadio = (HANDLE)1;
    ScanCancelled = (HANDLE)2;
    DeviceInRange(NULL, NULL, CM_NOTIFY_ACTION_DEVICEQUERYREMOVE, NULL, 0);
    HOST_CHECK(!DiscoveryRadio && Closed == 1 && Cancelled == 1);
    DeviceInRange(NULL, NULL, CM_NOTIFY_ACTION_DEVICEREMOVECOMPLETE, NULL, 0);
    HOST_CHECK(Closed == 1);
    return HOST_CHECK_DONE();
}
