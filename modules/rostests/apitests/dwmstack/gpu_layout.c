/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests when the Direct3D compositor lays its outputs out again
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <apitest.h>
#include <windows.h>
#include "../../../../base/system/dwm/gpulayout.h"

START_TEST(gpu_layout)
{
    RECT Output = { 0, 0, 1920, 1080 };
    RECT Extras[1] = { { 1920, 0, 3840, 1080 } };
    RECT Same[2] = { { 0, 0, 1920, 1080 }, { 1920, 0, 3840, 1080 } };
    RECT Swapped[2] = { { 1920, 0, 3840, 1080 }, { 0, 0, 1920, 1080 } };
    RECT Single[1] = { { 0, 0, 1920, 1080 } };

    ok_int(DwmGpuLayoutKept(3840, 1080, 3840, 1080, &Output, Extras, 1, Same, 2), TRUE);
    ok_int(DwmGpuLayoutKept(3840, 1080, 3840, 1080, &Output, Extras, 1, Swapped, 2), FALSE);
    ok_int(DwmGpuLayoutKept(3840, 1080, 3840, 2160, &Output, Extras, 1, Same, 2), FALSE);
    ok_int(DwmGpuLayoutKept(3840, 1080, 3840, 1080, &Output, Extras, 1, Single, 1), FALSE);
    ok_int(DwmGpuLayoutKept(3840, 1080, 3840, 1080, &Output, Extras, 0, Same, 2), FALSE);
    ok_int(DwmGpuLayoutKept(1920, 1080, 1920, 1080, &Output, Extras, 0, Single, 1), TRUE);
    ok_int(DwmGpuLayoutKept(1920, 1080, 1920, 1080, &Output, Extras, 0, Single, 0), FALSE);

    ok_int(DwmGpuOutputNeedsSoftwareRenderer(TRUE, FALSE), TRUE);
    ok_int(DwmGpuOutputNeedsSoftwareRenderer(TRUE, TRUE), FALSE);
    ok_int(DwmGpuOutputNeedsSoftwareRenderer(FALSE, FALSE), FALSE);
}
