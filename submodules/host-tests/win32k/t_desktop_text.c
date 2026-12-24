/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A paint of the desktop prepares the version text only where the text can be
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/desktop.c"
#include <hostrt.h>

static int Lookups, Fonts, LinesDrawn, HighestLine, WidestLine;

NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE Table, PVOID Context,
                                      PVOID Environment)
{
    Lookups++;
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

BOOL APIENTRY GreExtTextOutW(HDC hDC, INT X, INT Y, UINT Options, PRECTL Rect, PCWCH String, INT Count,
                             const INT *Dx, DWORD CodePage)
{
    LinesDrawn++;
    HighestLine = min(HighestLine, Y - 16);
    WidestLine = max(WidestLine, Count * 8);
    return TRUE;
}

BOOL FASTCALL GreGetTextExtentW(HDC hDC, PCWCH String, INT Count, PSIZE Size, UINT Flags)
{
    Size->cx = Count * 8;
    Size->cy = 16;
    return TRUE;
}

static BOOLEAN DebuggerEnabled = TRUE;
PBOOLEAN KdDebuggerEnabled = &DebuggerEnabled;
BOOL g_PaintDesktopVersion, g_AlwaysDisplayVersion;
SPIVALUES gspv;
HGDIOBJ StockObjects[NB_STOCK_OBJECTS];
static CLS Class;
static WND DesktopWindow;
static const RECTL Screen = {0, 0, 1024, 768};
static RECTL Clip;

INT FASTCALL GdiGetClipBox(HDC hDC, PRECTL Rect)
{
    *Rect = Clip;
    return SIMPLEREGION;
}

PWND FASTCALL UserGetWindowObject(HWND hWnd) { return &DesktopWindow; }
LONG NTAPI UserGetSystemMetrics(ULONG Index) { return 0; }

BOOL FASTCALL UserIsEnteredExclusive(VOID) { return TRUE; }
HBRUSH APIENTRY NtGdiSelectBrush(HDC hDC, HBRUSH Brush) { return Brush; }
HFONT APIENTRY NtGdiSelectFont(HDC hDC, HFONT Font) { return Font; }
HFONT FASTCALL GreCreateFontIndirectW(const LOGFONTW *Font) { Fonts++; return NULL; }
BOOL NTAPI GreDeleteObject(HGDIOBJ Object) { return TRUE; }
BOOL APIENTRY NtGdiPatBlt(HDC hDC, INT X, INT Y, INT Width, INT Height, DWORD Rop) { return TRUE; }
INT FASTCALL IntGdiSetBkMode(HDC hDC, INT Mode) { return Mode; }
COLORREF FASTCALL IntGdiSetTextColor(HDC hDC, COLORREF Color) { return Color; }
UINT FASTCALL IntGdiSetTextAlign(HDC hDC, UINT Mode) { return Mode; }
PVOID NTAPI GDIOBJ_LockObject(HGDIOBJ Object, UCHAR Type) { return NULL; }
BOOL FASTCALL UserSystemParametersInfo(UINT Action, UINT Param, PVOID Data, UINT Update)
{
    *(PRECTL)Data = Screen;
    return TRUE;
}

PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID) { return NULL; }
PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }

static int Paint(LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    POINTL Origin = {0, 0};

    RECTL_vSetRect(&Clip, Left, Top, Right, Bottom);
    Lookups = Fonts = LinesDrawn = 0;
    HOST_CHECK(IntPaintDesktopContent((HDC)1, &Origin));
    return LinesDrawn;
}

int main(void)
{
    int Lines, Left, Top;

    DesktopWindow.pcls = &Class;
    g_AlwaysDisplayVersion = TRUE;
    gspv.ncm.lfCaptionFont.lfHeight = gspv.ncm.lfMenuFont.lfHeight = -12;
    HighestLine = Screen.bottom;

    Lines = Paint(0, 0, 1024, 768);
    Left = Screen.right - 5 - WidestLine;
    Top = HighestLine;
    HOST_CHECK(Lines > 0 && Left > 100 && Top > 100);

    /* Away from the text */
    HOST_CHECK(!Paint(0, 0, 1024, 10));
    HOST_CHECK_MSG(!Fonts && !Lookups, "%d fonts and %d registry lookups for nothing", Fonts, Lookups);
    HOST_CHECK(!Paint(0, 0, 10, 768));
    HOST_CHECK_MSG(!Fonts && !Lookups, "%d fonts and %d registry lookups for nothing", Fonts, Lookups);

    /* Every side of it, and the line that may come on top of it */
    HOST_CHECK(Paint(0, 0, Left + 1, 768) == Lines);
    HOST_CHECK(Paint(0, 0, 1024, Top + 1) == Lines);
    HOST_CHECK(Paint(0, 0, 1024, Top - 15) == Lines);
    HOST_CHECK(Paint(1019, 760, 1020, 761) == Lines);

    /* Another font may need more room */
    gspv.ncm.lfCaptionFont.lfHeight = -48;
    HOST_CHECK(Paint(0, 0, 1024, 10) == Lines);
    HOST_CHECK(!Paint(0, 0, 1024, 10));
    return HOST_CHECK_DONE();
}
