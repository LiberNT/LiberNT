/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Import BluetoothAuthenticateDeviceEx the way a fresh normal build does for the rebuilt-client test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <bluetoothapis.h>

DWORD
WINAPI
BluetoothAuthenticateDeviceExNewImport(
    _In_ HWND Owner,
    _In_ HANDLE Radio,
    _Inout_ BLUETOOTH_DEVICE_INFO *DeviceInfo,
    _Inout_opt_ BLUETOOTH_OOB_DATA_INFO *OobData,
    _In_ AUTHENTICATION_REQUIREMENTS AuthenticationRequirements)
{
    return BluetoothAuthenticateDeviceEx(Owner, Radio, DeviceInfo, OobData, AuthenticationRequirements);
}
