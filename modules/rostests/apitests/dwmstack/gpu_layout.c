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
    static const ULONG Level[2], UpsideDown[2] = { DMDO_180 }, ExtraUpsideDown[2] = { DMDO_DEFAULT, DMDO_180 };
    static const SIZEL Desktop = { 600, 1024 };
    static const RECTL Whole = { 0, 0, 1024, 600 };
    static const RECT Corner = { 0, 0, 64, 32 };
    RECT Shown;
    WCHAR OutputDevice[CCHDEVICENAME] = L"\\\\.\\DISPLAY1";
    WCHAR ExtraDevices[1][CCHDEVICENAME] = { L"\\\\.\\DISPLAY2" };
    WCHAR SameDevices[2][CCHDEVICENAME] = { L"\\\\.\\DISPLAY1", L"\\\\.\\DISPLAY2" };
    WCHAR SwappedDevices[2][CCHDEVICENAME] = { L"\\\\.\\DISPLAY2", L"\\\\.\\DISPLAY1" };

    ok_int(DwmGpuLayoutKept(3840, 1080, 3840, 1080, &Output, OutputDevice, 0, Extras, ExtraDevices, Level, 1, Same, SameDevices, Level, 2), TRUE);
    ok_int(DwmGpuLayoutKept(3840, 1080, 3840, 1080, &Output, OutputDevice, 0, Extras, ExtraDevices, Level, 1, Swapped, SameDevices, Level, 2), FALSE);
    ok_int(DwmGpuLayoutKept(3840, 1080, 3840, 1080, &Output, OutputDevice, 0, Extras, ExtraDevices, Level, 1, Same, SwappedDevices, Level, 2), FALSE);
    ok_int(DwmGpuLayoutKept(3840, 1080, 3840, 2160, &Output, OutputDevice, 0, Extras, ExtraDevices, Level, 1, Same, SameDevices, Level, 2), FALSE);
    ok_int(DwmGpuLayoutKept(3840, 1080, 3840, 1080, &Output, OutputDevice, 0, Extras, ExtraDevices, Level, 1, Single, SameDevices, Level, 1), FALSE);
    ok_int(DwmGpuLayoutKept(3840, 1080, 3840, 1080, &Output, OutputDevice, 0, Extras, ExtraDevices, Level, 0, Same, SameDevices, Level, 2), FALSE);
    ok_int(DwmGpuLayoutKept(1920, 1080, 1920, 1080, &Output, OutputDevice, 0, Extras, ExtraDevices, Level, 0, Single, SameDevices, Level, 1), TRUE);
    ok_int(DwmGpuLayoutKept(1920, 1080, 1920, 1080, &Output, OutputDevice, 0, Extras, ExtraDevices, Level, 0, Single, SwappedDevices, Level, 1), FALSE);
    ok_int(DwmGpuLayoutKept(1920, 1080, 1920, 1080, &Output, OutputDevice, 0, Extras, ExtraDevices, Level, 0, Single, SameDevices, Level, 0), FALSE);

    ok(!DwmGpuLayoutKept(1920, 1080, 1920, 1080, &Output, OutputDevice, 0, Extras, ExtraDevices, Level, 0, Single, SameDevices, UpsideDown, 1),
       "the main display was turned and kept its output\n");
    ok(!DwmGpuLayoutKept(3840, 1080, 3840, 1080, &Output, OutputDevice, 0, Extras, ExtraDevices, Level, 1, Same, SameDevices, ExtraUpsideDown, 2),
       "a further display was turned and kept its output\n");

    DwmGpuPicturePart(&Desktop, DMDO_90, &Whole, &Corner, &Shown);
    ok(Shown.left == 0 && Shown.top == 535 && Shown.right == 33 && Shown.bottom == 600, "90: %s\n", wine_dbgstr_rect(&Shown));
    DwmGpuPicturePart(&Desktop, DMDO_270, &Whole, &Corner, &Shown);
    ok(Shown.left == 991 && Shown.top == 0 && Shown.right == 1024 && Shown.bottom == 65, "270: %s\n", wine_dbgstr_rect(&Shown));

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
