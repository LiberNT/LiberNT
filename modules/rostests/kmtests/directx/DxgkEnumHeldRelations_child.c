/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Enumerates the display devices and their monitors in a process that the test can end
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include "DxgkEnumHeldRelations.h"

int main(void)
{
    DISPLAY_DEVICEW Display, Monitor;
    DWORD Index, MonitorIndex, Result = 0;

    for (Index = 0;; Index++)
    {
        ZeroMemory(&Display, sizeof(Display));
        Display.cb = sizeof(Display);
        if (!EnumDisplayDevicesW(NULL, Index, &Display, 0))
            break;
        for (MonitorIndex = 0;; MonitorIndex++)
        {
            ZeroMemory(&Monitor, sizeof(Monitor));
            Monitor.cb = sizeof(Monitor);
            if (!EnumDisplayDevicesW(Display.DeviceName, MonitorIndex, &Monitor, 0))
                break;
        }
        if (_wcsnicmp(Display.DeviceID, TEST_ADAPTER_ID, RTL_NUMBER_OF(TEST_ADAPTER_ID) - 1) == 0)
            Result |= ENUM_FOUND_ADAPTER;
    }
    if (Index != 0)
        Result |= ENUM_FOUND_DISPLAYS;
    return ENUM_FINISHED | Result;
}
