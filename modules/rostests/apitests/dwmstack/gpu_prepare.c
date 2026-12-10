/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests when the compositor keeps a Direct3D device it prepared in the background
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <apitest.h>
#include <windows.h>
#include "../../../../base/system/dwm/gpuprepare.h"

START_TEST(gpu_prepare)
{
    LUID Basic = {0x3f4, 0};
    LUID Hardware = {0x3f5, 0};
    LUID HighPart = {0x3f4, 1};

    ok_int(DwmGpuPreparedForPrimary(TRUE, Basic, Basic), TRUE);
    ok_int(DwmGpuPreparedForPrimary(TRUE, Hardware, Basic), FALSE);
    ok_int(DwmGpuPreparedForPrimary(TRUE, HighPart, Basic), FALSE);
    ok_int(DwmGpuPreparedForPrimary(FALSE, Basic, Basic), FALSE);
}
