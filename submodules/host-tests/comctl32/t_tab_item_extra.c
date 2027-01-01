/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A new tab takes as many bytes of extra data as its control was told to keep
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/comctl32/tab.c"
#include <hostcheck.h>

static TAB_ITEM *Items[1];
static ULONG_PTR ItemData;
COMCTL32_SysColor comctl32_color;

LPVOID WINAPI Alloc(DWORD Size) { return calloc(1, Size); }
BOOL WINAPI Free(LPVOID Memory) { free(Memory); return TRUE; }
LPVOID WINAPI DPA_GetPtr(HDPA Array, INT_PTR Index) { return Items[Index]; }
INT WINAPI DPA_InsertPtr(HDPA Array, INT Index, LPVOID Pointer) { Items[Index] = Pointer; return Index; }
BOOL COMCTL32_IsThemed(HWND Window) { return FALSE; }
BOOL WINAPI GetClientRect(HWND Window, LPRECT Rect) { SetRect(Rect, 0, 0, 300, 100); return TRUE; }
BOOL WINAPI SetRect(LPRECT Rect, INT Left, INT Top, INT Right, INT Bottom)
{
    *Rect = (RECT){ Left, Top, Right, Bottom };
    return TRUE;
}
BOOL WINAPI InflateRect(LPRECT Rect, INT Width, INT Height) { return TRUE; }
BOOL WINAPI InvalidateRect(HWND Window, const RECT *Rect, BOOL Erase) { return TRUE; }
VOID WINAPI NotifyWinEvent(DWORD Event, HWND Window, LONG Object, LONG Child) { }
HDC WINAPI GetDC(HWND Window) { return NULL; }
INT WINAPI ReleaseDC(HWND Window, HDC Context) { return 1; }
HGDIOBJ WINAPI SelectObject(HDC Context, HGDIOBJ Object) { return NULL; }
BOOL WINAPI GetTextMetricsW(HDC Context, LPTEXTMETRICW Metrics) { memset(Metrics, 0, sizeof(*Metrics)); return TRUE; }
BOOL WINAPI SetRectEmpty(LPRECT Rect) { return SetRect(Rect, 0, 0, 0, 0); }
BOOL WINAPI OffsetRect(LPRECT Rect, INT Left, INT Top) { return TRUE; }
HBRUSH WINAPI CreateSolidBrush(COLORREF Color) { return NULL; }
BOOL WINAPI DrawEdge(HDC Context, LPRECT Rect, UINT Edge, UINT Flags) { return TRUE; }
INT WINAPI FillRect(HDC Context, const RECT *Rect, HBRUSH Brush) { return 1; }
COLORREF WINAPI SetBkColor(HDC Context, COLORREF Color) { return 0; }
HGDIOBJ WINAPI GetStockObject(INT Index) { return NULL; }
INT WINAPI GetSystemMetrics(INT Index) { return 0; }
HPEN WINAPI CreatePen(INT Style, INT Width, COLORREF Color) { return NULL; }
INT WINAPI SetBkMode(HDC Context, INT Mode) { return 0; }
COLORREF WINAPI SetTextColor(HDC Context, COLORREF Color) { return 0; }
HTHEME WINAPI GetWindowTheme(HWND Window) { return NULL; }
BOOL WINAPI IsWindow(HWND Window) { return TRUE; }
LONG_PTR WINAPI GetWindowLongPtrW(HWND Window, INT Index) { return 0; }
HRGN set_control_clipping(HDC Context, const RECT *Rect) { return NULL; }
INT WINAPI SelectClipRgn(HDC Context, HRGN Region) { return 0; }
BOOL WINAPI DeleteObject(HGDIOBJ Object) { return TRUE; }
LRESULT WINAPI SendMessageW(HWND Window, UINT Message, WPARAM First, LPARAM Second)
{
    if (Message == WM_DRAWITEM)
        ItemData = ((DRAWITEMSTRUCT *)Second)->itemData;
    return 0;
}

static void Check(INT Size, INT Slack)
{
    TAB_INFO Info = { .hwnd = (HWND)1, .hwndNotify = (HWND)2, .cbInfo = sizeof(LPARAM), .tabWidth = 100,
                      .iSelected = -1, .uFocus = -1, .iHotTracked = -1,
                      .dwStyle = TCS_FIXEDWIDTH | TCS_OWNERDRAWFIXED | TCS_FOCUSNEVER };
    TCITEMHEADERW *Header = malloc(FIELD_OFFSET(TCITEMW, lParam) + Size + Slack);
    BYTE *Extra = (BYTE *)Header + FIELD_OFFSET(TCITEMW, lParam), Expected[sizeof(ULONG_PTR)] = { 0 };
    RECT Rect = { 0, 0, 100, 20 };
    INT Index;

    memset(Header, 0, FIELD_OFFSET(TCITEMW, lParam));
    Header->mask = TCIF_PARAM;
    memset(Extra, 0xff, Size + Slack);
    for (Index = 0; Index < Size; Index++)
    {
        Extra[Index] = 0xa0 + Index;
        if (Index < 4)
            Expected[Index] = Extra[Index];
    }

    HOST_CHECK(TAB_SetItemExtra(&Info, Size));
    HOST_CHECK(TAB_InsertItemT(&Info, 0, (TCITEMW *)Header, TRUE) == 0);
    HOST_CHECK_MSG(!memcmp(Items[0]->extra, Extra, Size), "%d bytes: other data was stored", Size);
    TAB_DrawItemInterior(&Info, NULL, 0, &Rect);
    if (Size <= sizeof(ULONG_PTR))
        HOST_CHECK_MSG(!memcmp(&ItemData, Expected, sizeof(ItemData)), "%d bytes: the owner got %#llx", Size, ItemData);
    else
        HOST_CHECK_MSG(ItemData == (ULONG_PTR)Items[0]->extra, "%d bytes: the owner got no pointer", Size);
    free(Items[0]);
    free(Header);
}

int main(void)
{
    INT Size;

    for (Size = 0; Size <= 2 * sizeof(LPARAM); Size++)
    {
        Check(Size, 0);
        Check(Size, sizeof(LPARAM));
    }
    return HOST_CHECK_DONE();
}
