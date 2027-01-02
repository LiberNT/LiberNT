/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The state of a classic or low energy Bluetooth device as programs read it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/bluetoothapis/main.c"
#include <hostcheck.h>
#include <hostwine.h>
#include <hostkernel32.h>

int main(void)
{
    BLUETOOTH_DEVICE_INFO Device;
    BTH_DEVICE_INFO Info = {0};

    Info.flags = BDIF_LE | BDIF_LE_CONNECTED;
    device_info_from_bth_info(&Device, &Info);
    HOST_CHECK(Device.fConnected && !Device.fRemembered && !Device.fAuthenticated);
    Info.flags = BDIF_LE | BDIF_LE_PAIRED | BDIF_LE_PERSONAL;
    device_info_from_bth_info(&Device, &Info);
    HOST_CHECK(!Device.fConnected && Device.fRemembered && Device.fAuthenticated);
    Info.flags = BDIF_BR | BDIF_PAIRED | BDIF_PERSONAL | BDIF_CONNECTED;
    device_info_from_bth_info(&Device, &Info);
    HOST_CHECK(Device.fConnected && Device.fRemembered && Device.fAuthenticated);
    return HOST_CHECK_DONE();
}
