/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Programs of another computer, which may not answer, on the taskbar and in Start
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <libernt/netfolder.h>

/* Whether the program, or what a shortcut to it names, can keep its caller waiting. It asks no other computer. */
BOOL IsSlowProgram(PCWSTR Path);

/* The picture of any program, for one that cannot be asked for its own yet */
HICON LoadProgramIcon(BOOL Large);

/* The lParam of the message, which the window deletes. Icon is the window's too, and NULL where there is none. */
struct LATE_ICON
{
    CStringW Item;
    CStringW Source;
    INT Kind;
    INT Size;
    HICON Icon;
    HWND Window;
    UINT Message;
};

BOOL LoadIconLate(HWND Window, UINT Message, PCWSTR Item, PCWSTR Source, INT Kind, INT Size);
