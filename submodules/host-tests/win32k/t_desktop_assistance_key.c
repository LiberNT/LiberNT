/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A remote assistance key that comes after the first paint of the desktop is drawn by the next one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/desktop.c"
#include <hostrt.h>

static BOOLEAN HaveKey;
static int KeysDrawn, LinesDrawn;

NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE Table, PVOID Context,
                                      PVOID Environment)
{
    PUNICODE_STRING Key = Table->EntryContext;

    if (!HaveKey)
        return STATUS_OBJECT_NAME_NOT_FOUND;

    Key->Buffer[0] = L'K';
    Key->Length = sizeof(WCHAR);
    return STATUS_SUCCESS;
}

BOOL APIENTRY GreExtTextOutW(HDC hDC, INT X, INT Y, UINT Options, PRECTL Rect, PCWCH String, INT Count,
                             const INT *Dx, DWORD CodePage)
{
    LinesDrawn++;
    if (wcsstr(String, L"key K"))
        KeysDrawn++;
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

INT FASTCALL GdiGetClipBox(HDC hDC, PRECTL Rect)
{
    *Rect = Screen;
    return SIMPLEREGION;
}

PWND FASTCALL UserGetWindowObject(HWND hWnd) { return &DesktopWindow; }
LONG NTAPI UserGetSystemMetrics(ULONG Index) { return 0; }

BOOL FASTCALL UserIsEnteredExclusive(VOID) { return FALSE; }
HBRUSH APIENTRY NtGdiSelectBrush(HDC hDC, HBRUSH Brush) { return Brush; }
HFONT APIENTRY NtGdiSelectFont(HDC hDC, HFONT Font) { return Font; }
HFONT FASTCALL GreCreateFontIndirectW(const LOGFONTW *Font) { return NULL; }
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

static int Paint(void)
{
    POINTL Origin = {0, 0};

    KeysDrawn = LinesDrawn = 0;
    HOST_CHECK(IntPaintDesktopContent((HDC)1, &Origin));
    return KeysDrawn;
}

int main(void)
{
    DesktopWindow.pcls = &Class;
    g_AlwaysDisplayVersion = TRUE;

    HOST_CHECK(Paint() == 0 && LinesDrawn);
    HaveKey = TRUE;
    HOST_CHECK(Paint() == 1);
    HOST_CHECK(Paint() == 1);
    return HOST_CHECK_DONE();
}
