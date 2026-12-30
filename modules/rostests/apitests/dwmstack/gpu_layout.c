/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests when the Direct3D compositor lays its outputs out again
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <apitest.h>
#include <windows.h>
#include <string.h>
#include "dwm/gpulayout.h"

START_TEST(gpu_layout)
{
    RECT Output = { 0, 0, 1920, 1080 };
    RECT Extras[1] = { { 1920, 0, 3840, 1080 } };
    RECT Same[2] = { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } };
    RECT Swapped[2] = { { 1920, 0, 3840, 1080 }, { 0, 0, 1920, 1080 } };
    RECT Single[1] = { { 0, 0, 1920, 1080 } };
    WCHAR OutputDevice[CCHDEVICENAME] = L"\\\\.\\DISPLAY1";
    WCHAR ExtraDevices[1][CCHDEVICENAME] = { L"\\\\.\\DISPLAY2" };
    WCHAR SameDevices[2][CCHDEVICENAME] = { L"\\\\.\\DISPLAY1", L"\\\\.\\DISPLAY2" };
    WCHAR SwappedDevices[2][CCHDEVICENAME] = { L"\\\\.\\DISPLAY2", L"\\\\.\\DISPLAY1" };

    ok_int(DwmGpuLayoutKept(3840, 1080, 3840, 1080, &Output, OutputDevice, Extras, ExtraDevices, 1, Same, SameDevices, 2), TRUE);
    ok_int(DwmGpuLayoutKept(3840, 1080, 3840, 1080, &Output, OutputDevice, Extras, ExtraDevices, 1, Swapped, SameDevices, 2), FALSE);
    ok_int(DwmGpuLayoutKept(3840, 1080, 3840, 1080, &Output, OutputDevice, Extras, ExtraDevices, 1, Same, SwappedDevices, 2), FALSE);
    ok_int(DwmGpuLayoutKept(3840, 1080, 3840, 2160, &Output, OutputDevice, Extras, ExtraDevices, 1, Same, SameDevices, 2), FALSE);
    ok_int(DwmGpuLayoutKept(3840, 1080, 3840, 1080, &Output, OutputDevice, Extras, ExtraDevices, 1, Single, SameDevices, 1), FALSE);
    ok_int(DwmGpuLayoutKept(3840, 1080, 3840, 1080, &Output, OutputDevice, Extras, ExtraDevices, 0, Same, SameDevices, 2), FALSE);
    ok_int(DwmGpuLayoutKept(1920, 1080, 1920, 1080, &Output, OutputDevice, Extras, ExtraDevices, 0, Single, SameDevices, 1), TRUE);
    ok_int(DwmGpuLayoutKept(1920, 1080, 1920, 1080, &Output, OutputDevice, Extras, ExtraDevices, 0, Single, SwappedDevices, 1), FALSE);
    ok_int(DwmGpuLayoutKept(1920, 1080, 1920, 1080, &Output, OutputDevice, Extras, ExtraDevices, 0, Single, SameDevices, 0), FALSE);

    ok(!strcmp(DwmGpuBackendName(TRUE, TRUE), "software"), "Basic Render selected as hardware\n");
    ok(!strcmp(DwmGpuBackendName(TRUE, FALSE), "software"), "lost software fallback classification\n");
    ok(!strcmp(DwmGpuBackendName(FALSE, TRUE), "hardware"), "lost hardware renderer classification\n");
    ok(!strcmp(DwmGpuBackendName(FALSE, FALSE), "unknown"), "unconfirmed renderer selected as hardware\n");

    ok_int(DwmGpuOutputNeedsSoftwareRenderer(TRUE, FALSE, TRUE), TRUE);
    ok_int(DwmGpuOutputNeedsSoftwareRenderer(TRUE, TRUE, TRUE), FALSE);
    ok_int(DwmGpuOutputNeedsSoftwareRenderer(FALSE, FALSE, TRUE), FALSE);
    ok_int(DwmGpuOutputNeedsSoftwareRenderer(TRUE, TRUE, FALSE), TRUE);
    ok_int(DwmGpuOutputNeedsSoftwareRenderer(FALSE, FALSE, FALSE), TRUE);
    ok_int(DwmGpuScansOutMainDisplay(TRUE, L"\\\\.\\DISPLAY1", L"\\\\.\\DISPLAY1"), TRUE);
    ok_int(DwmGpuScansOutMainDisplay(TRUE, L"\\\\.\\display1", L"\\\\.\\DISPLAY1"), TRUE);
    ok_int(DwmGpuScansOutMainDisplay(FALSE, L"\\\\.\\DISPLAY1", L"\\\\.\\DISPLAY1"), FALSE);
    ok(!DwmGpuScansOutMainDisplay(TRUE, L"\\\\.\\DISPLAY2", L"\\\\.\\DISPLAY1"),
       "an adapter that scans out a duplicate of the main display took the main display\n");
    ok_int(DwmGpuScansOutMainDisplay(FALSE, L"\\\\.\\DISPLAY2", L"\\\\.\\DISPLAY1"), FALSE);
    ok(DwmGpuComposesForScanoutDevice(FALSE, 24576), "a GPU with its own memory left the main display it lists to software composition\n");
    ok_int(DwmGpuComposesForScanoutDevice(FALSE, 0), FALSE);
    ok_int(DwmGpuComposesForScanoutDevice(TRUE, 24576), FALSE);
    ok_int(DwmGpuComposesForScanoutDevice(TRUE, 0), FALSE);
}
