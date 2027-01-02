/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The messages the default window procedure of the window manager acts on
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The one colour message of 16-bit Windows: the high word of lParam names the control type */
#define W32K_WM_KEYF1 0x004D
#define W32K_WM_CTLCOLOR 0x0019

/* WM_SETTEXT has no wParam; with this one the title changes without EVENT_OBJECT_NAMECHANGE, as an MDI frame's does */
#define W32K_SETTEXT_QUIET 0x5154

/* Not in the SDK: the command NtUserMinMaximize and HCBT_MINMAX know for a restore without activation */
#ifndef SW_NORMALNA
#define SW_NORMALNA 0xCC
#endif

/* user32 answers every other message itself, and the window manager does not look at one that is missing here */
FORCEINLINE
BOOLEAN
W32kDefWindowProcActs(
    _In_ UINT Message)
{
    switch (Message)
    {
        case WM_NCCREATE:
        case WM_NCCALCSIZE:
        case WM_NCHITTEST:
        case WM_NCPAINT:
        case WM_NCMOUSEMOVE:
        case WM_NCMOUSELEAVE:
        case WM_NCPOINTERDOWN:
        case WM_NCPOINTERUPDATE:
        case WM_NCPOINTERUP:
        case WM_POINTERDOWN:
        case WM_POINTERUPDATE:
        case WM_POINTERUP:
        case WM_POINTERWHEEL:
        case WM_POINTERHWHEEL:
        case WM_SETICON:
        case WM_GETICON:
        case WM_SETHOTKEY:
        case WM_GETHOTKEY:
        case WM_WINDOWPOSCHANGED:
        case WM_GETTEXTLENGTH:
        case WM_GETTEXT:
        case WM_SETTEXT:
        case WM_NCDESTROY:
        case WM_CLOSE:
        case WM_SYSCOMMAND:
        case WM_CONTEXTMENU:
        case W32K_WM_POPUPSYSTEMMENU:
        case WM_NCLBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYUP:
        case WM_SYSCHAR:
        case WM_CANCELMODE:
        case WM_NCACTIVATE:
        case WM_ACTIVATE:
        case WM_MOUSEACTIVATE:
        case WM_QUERYENDSESSION:
        case WM_QUERYOPEN:
        case WM_NOTIFYFORMAT:
        case WM_ERASEBKGND:
        case WM_ICONERASEBKGND:
        case WM_PAINT:
        case WM_SYNCPAINT:
        case WM_PRINT:
        case WM_SETCURSOR:
        case WM_SHOWWINDOW:
        case WM_WINDOWPOSCHANGING:
        case WM_NCRBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        case WM_NCLBUTTONDBLCLK:
        case WM_NCRBUTTONUP:
        case WM_SETREDRAW:
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
        case WM_HELP:
        case W32K_WM_KEYF1:
        case WM_VKEYTOITEM:
        case WM_CHARTOITEM:
        case WM_IME_SETCONTEXT:
        case WM_IME_COMPOSITION:
        case WM_IME_STARTCOMPOSITION:
        case WM_IME_ENDCOMPOSITION:
        case WM_IME_NOTIFY:
        case WM_APPCOMMAND:
        case WM_XBUTTONUP:
        case WM_NCXBUTTONUP:
        case WM_INPUTLANGCHANGEREQUEST:
        case WM_INPUTLANGCHANGE:
        case WM_CHANGEUISTATE:
        case WM_UPDATEUISTATE:
        case WM_QUERYUISTATE:
        case W32K_WM_CTLCOLOR:
        case WM_CTLCOLORMSGBOX:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSCROLLBAR:
        case WM_CTLCOLORSTATIC:
        case WM_GETTITLEBARINFOEX:
            return TRUE;
        default:
            /* TODO: keyboard and mouse defaults, the system menu, icons and IME messages */
            return FALSE;
    }
}

FORCEINLINE
LRESULT
W32kDefWindowProcAnswer(
    _In_ UINT Message)
{
    switch (Message)
    {
        case WM_DEVICECHANGE:
        case WM_POWERBROADCAST:
            return TRUE;
        default:
            return 0;
    }
}
