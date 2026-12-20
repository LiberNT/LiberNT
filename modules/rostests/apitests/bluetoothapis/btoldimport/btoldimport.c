/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Statically import BluetoothAuthenticateDeviceEx from bluetoothapis for the compatibility binding test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <bluetoothapis.h>

DWORD
WINAPI
BluetoothAuthenticateDeviceExOldImport(
    _In_ HWND Owner,
    _In_ HANDLE Radio,
    _Inout_ BLUETOOTH_DEVICE_INFO *DeviceInfo,
    _Inout_opt_ BLUETOOTH_OOB_DATA_INFO *OobData,
    _In_ AUTHENTICATION_REQUIREMENTS AuthenticationRequirements)
{
    return BluetoothAuthenticateDeviceEx(Owner, Radio, DeviceInfo, OobData, AuthenticationRequirements);
}
