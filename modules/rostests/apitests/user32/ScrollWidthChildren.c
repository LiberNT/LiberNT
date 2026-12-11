/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a new scroll bar width reaches the scroll bars of existing child windows
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#include <winreg.h>

/* NONCLIENTMETRICS reports the caption button width but stores what it is given: setting the reported value back
 * would grow the stored width, so the metrics are set with the stored one */
static INT
StoredCaptionWidth(INT Reported)
{
    WCHAR Value[32] = L"";
    DWORD Size = sizeof(Value) - sizeof(WCHAR);
    LONG Number;
    HKEY Key;
    HDC Dc;
    INT Dpi;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop\\WindowMetrics", 0, KEY_QUERY_VALUE, &Key) !=
        ERROR_SUCCESS)
        return Reported;
    if (RegQueryValueExW(Key, L"CaptionWidth", NULL, NULL, (PBYTE)Value, &Size) != ERROR_SUCCESS)
        Value[0] = UNICODE_NULL;
    RegCloseKey(Key);
    if (!Value[0])
        return Reported;
    Dc = GetDC(NULL);
    Dpi = GetDeviceCaps(Dc, LOGPIXELSX);
    ReleaseDC(NULL, Dc);
    Number = _wtol(Value);
    return Number < 0 ? MulDiv(-Number, Dpi, 1440) : Number;
}

static VOID
CheckLane(PCSTR Name, HWND Window, LONG Width, LONG Expected)
{
    SCROLLBARINFO Bar = { sizeof(Bar) };
    RECT Client;

    ok(GetScrollBarInfo(Window, OBJID_VSCROLL, &Bar) && GetClientRect(Window, &Client),
       "The %s scroll bar cannot be read: %lu\n", Name, GetLastError());
    ok(Bar.rcScrollBar.right - Bar.rcScrollBar.left == Expected,
       "The %s scroll bar is %ld px wide instead of the new %ld\n", Name, Bar.rcScrollBar.right - Bar.rcScrollBar.left,
       Expected);
    ok(Client.right == Width - Expected, "The %s client is %ld px wide instead of %ld\n", Name, Client.right,
       Width - Expected);
}

START_TEST(ScrollWidthChildren)
{
    NONCLIENTMETRICSW Initial = { sizeof(Initial) }, Wider;
    HWND Top, Child, Grandchild;

    ok(SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Initial), &Initial, 0), "The metrics cannot be read: %lu\n",
       GetLastError());
    Initial.iCaptionWidth = StoredCaptionWidth(Initial.iCaptionWidth);
    Top = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP | WS_VISIBLE | WS_VSCROLL, 0, 0, 300, 300, NULL,
                          NULL, NULL, NULL);
    Child = Top ? CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL, 0, 0, 200, 200, Top, NULL,
                                  NULL, NULL) : NULL;
    Grandchild = Child ? CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL, 0, 0, 100, 100, Child,
                                         NULL, NULL, NULL) : NULL;
    ok(Grandchild != NULL, "The windows could not be created: %lu\n", GetLastError());
    if (!Grandchild)
        goto Done;
    CheckLane("top-level", Top, 300, Initial.iScrollWidth);
    CheckLane("child", Child, 200, Initial.iScrollWidth);
    CheckLane("grandchild", Grandchild, 100, Initial.iScrollWidth);
    Wider = Initial;
    Wider.iScrollWidth = Initial.iScrollWidth + 5;
    ok(SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Wider), &Wider, 0), "The metrics cannot be set: %lu\n",
       GetLastError());
    CheckLane("top-level", Top, 300, Wider.iScrollWidth);
    CheckLane("child", Child, 200, Wider.iScrollWidth);
    CheckLane("grandchild", Grandchild, 100, Wider.iScrollWidth);
    ok(SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Initial), &Initial, 0),
       "The metrics cannot be restored: %lu\n", GetLastError());
    CheckLane("restored child", Child, 200, Initial.iScrollWidth);
    ok(StoredCaptionWidth(-1) == Initial.iCaptionWidth, "The stored caption width is %d after the test instead of %d\n",
       StoredCaptionWidth(-1), Initial.iCaptionWidth);

Done:
    if (Top)
        DestroyWindow(Top);
}
