/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Register the Bluetooth authentication wizard API tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_BluetoothAuthenticateDeviceEx(void);

const struct test winetest_testlist[] =
{
    { "BluetoothAuthenticateDeviceEx", func_BluetoothAuthenticateDeviceEx },
    { 0, 0 }
};
