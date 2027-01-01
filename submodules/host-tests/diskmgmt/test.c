/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Disk Management sidebar colors follow the active light/dark theme
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include "base/applications/mscutils/diskmgmt/theme.h"
#include <hostcheck.h>

int main(void)
{
    COLORREF Bk = 0, Text = 0;

    /* Light theme (Breeze Light) on DWM glass */
    DuComputeSidebarColors(TRUE, RGB(255, 255, 255), RGB(35, 38, 41), &Bk, &Text);
    HOST_CHECK_MSG(Bk == RGB(0, 0, 0), "glass light theme background must be transparent black");
    HOST_CHECK_MSG(Text == RGB(35, 38, 41), "glass light theme text must use theme foreground");

    /* Pure black text on DWM glass must avoid the 0x000000 glass transparency key */
    DuComputeSidebarColors(TRUE, RGB(255, 255, 255), RGB(0, 0, 0), &Bk, &Text);
    HOST_CHECK_MSG(Bk == RGB(0, 0, 0), "glass Windows 11 light theme background must be transparent black");
    HOST_CHECK_MSG(Text == RGB(1, 1, 1), "glass pure black text must be lifted to RGB(1, 1, 1)");

    /* Dark theme (Breeze Dark) on DWM glass */
    DuComputeSidebarColors(TRUE, RGB(27, 30, 32), RGB(252, 252, 252), &Bk, &Text);
    HOST_CHECK_MSG(Bk == RGB(0, 0, 0), "glass dark theme background must be transparent black");
    HOST_CHECK_MSG(Text == RGB(252, 252, 252), "glass dark theme text must use theme foreground");

    /* Non-glass (DWM disabled / Classic theme) uses COLOR_WINDOW and COLOR_WINDOWTEXT verbatim */
    DuComputeSidebarColors(FALSE, RGB(255, 255, 255), RGB(0, 0, 0), &Bk, &Text);
    HOST_CHECK_MSG(Bk == RGB(255, 255, 255), "non-glass background must use COLOR_WINDOW");
    HOST_CHECK_MSG(Text == RGB(0, 0, 0), "non-glass text must use COLOR_WINDOWTEXT");

    return HOST_CHECK_DONE();
}
