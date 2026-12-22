/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Enter key presses the button that has the focus
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

/* TRUE: the message is dealt with. A switch is left to the space bar, as in Windows 11 */
static inline BOOL
SettingsEnterKey(const MSG *Message)
{
    LRESULT Code;

    if (Message->message != WM_KEYDOWN || Message->wParam != VK_RETURN)
        return FALSE;
    Code = SendMessageW(Message->hwnd, WM_GETDLGCODE, VK_RETURN, 0);
    if (!(Code & (DLGC_DEFPUSHBUTTON | DLGC_UNDEFPUSHBUTTON)) &&
        !((Code & DLGC_BUTTON) && (GetWindowLongW(Message->hwnd, GWL_STYLE) & BS_TYPEMASK) == BS_OWNERDRAW))
        return FALSE;
    if (!(HIWORD(Message->lParam) & KF_REPEAT) && IsWindowEnabled(Message->hwnd))
        SendMessageW(GetParent(Message->hwnd), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(Message->hwnd), BN_CLICKED),
                     (LPARAM)Message->hwnd);
    return TRUE;
}
