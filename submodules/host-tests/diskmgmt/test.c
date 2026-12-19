/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Disk Management sidebar colors follow the active light/dark theme
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef int BOOL;
typedef void VOID;
typedef uint32_t COLORREF;
#define TRUE 1
#define FALSE 0
#define _In_
#define _Out_
#define RGB(r, g, b) ((COLORREF)(((uint8_t)(r)) | ((uint16_t)((uint8_t)(g)) << 8) | (((uint32_t)(uint8_t)(b)) << 16)))

#include "base/applications/mscutils/diskmgmt/theme.h"

static int Failures;

static void
Check(int Condition, const char *Message)
{
    if (!Condition)
    {
        fprintf(stderr, "FAIL: %s\n", Message);
        Failures++;
    }
}

int main(void)
{
    COLORREF Bk = 0, Text = 0;

    /* Light theme (Breeze Light) on DWM glass */
    DuComputeSidebarColors(TRUE, RGB(255, 255, 255), RGB(35, 38, 41), &Bk, &Text);
    Check(Bk == RGB(0, 0, 0), "glass light theme background must be transparent black");
    Check(Text == RGB(35, 38, 41), "glass light theme text must use theme foreground");

    /* Pure black text on DWM glass must avoid the 0x000000 glass transparency key */
    DuComputeSidebarColors(TRUE, RGB(255, 255, 255), RGB(0, 0, 0), &Bk, &Text);
    Check(Bk == RGB(0, 0, 0), "glass Windows 11 light theme background must be transparent black");
    Check(Text == RGB(1, 1, 1), "glass pure black text must be lifted to RGB(1, 1, 1)");

    /* Dark theme (Breeze Dark) on DWM glass */
    DuComputeSidebarColors(TRUE, RGB(27, 30, 32), RGB(252, 252, 252), &Bk, &Text);
    Check(Bk == RGB(0, 0, 0), "glass dark theme background must be transparent black");
    Check(Text == RGB(252, 252, 252), "glass dark theme text must use theme foreground");

    /* Non-glass (DWM disabled / Classic theme) uses COLOR_WINDOW and COLOR_WINDOWTEXT verbatim */
    DuComputeSidebarColors(FALSE, RGB(255, 255, 255), RGB(0, 0, 0), &Bk, &Text);
    Check(Bk == RGB(255, 255, 255), "non-glass background must use COLOR_WINDOW");
    Check(Text == RGB(0, 0, 0), "non-glass text must use COLOR_WINDOWTEXT");

    return Failures ? 1 : 0;
}
