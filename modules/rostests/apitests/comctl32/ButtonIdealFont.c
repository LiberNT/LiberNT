/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a themed push button measures its ideal size with its own font
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "wine/test.h"

#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>

static SIZE
IdealSize(HWND Button, INT Height, SIZE *Text)
{
    LOGFONTW Log = { 0 };
    HFONT Font, Old;
    SIZE Size = { 0, 0 };
    HDC Dc;

    Log.lfHeight = Height;
    Log.lfWeight = FW_NORMAL;
    Log.lfCharSet = DEFAULT_CHARSET;
    lstrcpyW(Log.lfFaceName, L"Segoe UI");
    Font = CreateFontIndirectW(&Log);
    SendMessageW(Button, WM_SETFONT, (WPARAM)Font, FALSE);
    ok(SendMessageW(Button, BCM_GETIDEALSIZE, 0, (LPARAM)&Size), "BCM_GETIDEALSIZE failed\n");
    Dc = GetDC(Button);
    Old = SelectObject(Dc, Font);
    GetTextExtentPoint32W(Dc, L"Save changes", 12, Text);
    SelectObject(Dc, Old);
    ReleaseDC(Button, Dc);
    SendMessageW(Button, WM_SETFONT, 0, FALSE);
    DeleteObject(Font);
    return Size;
}

START_TEST(ButtonIdealFont)
{
    HWND Button;
    SIZE Small, Large, SmallText, LargeText;

    Button = CreateWindowExW(0, WC_BUTTONW, L"Save changes", WS_POPUP | BS_PUSHBUTTON, 0, 0, 200, 60, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    ok(Button != NULL, "The push button was not created, error %lu\n", GetLastError());
    if (!Button)
        return;
    if (!GetWindowTheme(Button))
    {
        skip("The push button is not themed\n");
        DestroyWindow(Button);
        return;
    }
    Small = IdealSize(Button, -12, &SmallText);
    Large = IdealSize(Button, -24, &LargeText);
    trace("ideal %ldx%ld for text %ldx%ld, %ldx%ld for text %ldx%ld\n", Small.cx, Small.cy, SmallText.cx, SmallText.cy,
          Large.cx, Large.cy, LargeText.cx, LargeText.cy);
    ok(Large.cx - Small.cx == LargeText.cx - SmallText.cx && Large.cy - Small.cy == LargeText.cy - SmallText.cy,
       "The ideal size went from %ldx%ld to %ldx%ld while the button's text grew from %ldx%ld to %ldx%ld\n", Small.cx,
       Small.cy, Large.cx, Large.cy, SmallText.cx, SmallText.cy, LargeText.cx, LargeText.cy);
    DestroyWindow(Button);
}
