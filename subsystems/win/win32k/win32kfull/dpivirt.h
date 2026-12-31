/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The scaled view that DPI unaware threads have of the screen
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *              Copyright 2026 LiberNT
 */

#pragma once

typedef union _W32K_DPI_MESSAGE_DATA
{
    WINDOWPOS Position;
    MINMAXINFO MinMax;
    RECT Rect;
    CREATESTRUCTW Create;
    TITLEBARINFOEX TitleBar;
    struct
    {
        NCCALCSIZE_PARAMS Params;
        WINDOWPOS Position;
    } Calc;
} W32K_DPI_MESSAGE_DATA;

typedef struct _W32K_DPI_MESSAGE
{
    UINT Message;
    ULONG Dpi;
    WPARAM WParam;
    PVOID Source;
    POINT Origin;
    BOOLEAN ToLogical;
    W32K_DPI_MESSAGE_DATA Data;
    W32K_DPI_MESSAGE_DATA Given;
} W32K_DPI_MESSAGE, *PW32K_DPI_MESSAGE;

ULONG NTAPI W32kCallerVirtualDpi(VOID);
ULONG W32kWindowVirtualDpi(_In_opt_ PW32K_WINDOW Window);
LONG W32kWindowMetric(_In_opt_ PW32K_WINDOW Window, _In_ INT Index);
VOID W32kDpiConvertClientRect(_In_ PW32K_WINDOW Window, _Inout_ PRECT Rect, _In_ ULONG Dpi, _In_ BOOLEAN ToLogical);
VOID W32kDpiConvertClientPoint(_In_ PW32K_WINDOW Window, _Inout_ PPOINT Point, _In_ ULONG Dpi, _In_ BOOLEAN ToLogical);
BOOLEAN W32kDpiConvertRegion(_Inout_ PW32K_RGN Region, _In_ POINT Origin, _In_ ULONG Dpi, _In_ BOOLEAN ToLogical);
BOOLEAN W32kDpiConvertClientRegion(_In_ PW32K_WINDOW Window, _Inout_ PW32K_RGN Region, _In_ ULONG Dpi,
                                   _In_ BOOLEAN ToLogical);
VOID W32kDpiWindowPosToPhysical(_In_ PW32K_WINDOW Window, _Inout_ PLONG X, _Inout_ PLONG Y, _Inout_ PLONG Width,
                                _Inout_ PLONG Height, _In_ UINT Flags, _In_ ULONG Dpi);
VOID W32kDpiCreateToPhysical(_In_opt_ PW32K_WINDOW Parent, _Inout_ CREATESTRUCTW *Create, _In_ ULONG Dpi);
VOID W32kDpiCreateToLogical(_In_opt_ PW32K_WINDOW Parent, _Inout_ CREATESTRUCTW *Create, _In_ ULONG Dpi);
VOID W32kDpiConvertMessageValue(_In_ PW32K_WINDOW Window, _In_ UINT Message, _Inout_ WPARAM *WParam,
                                _Inout_ LPARAM *LParam, _In_ ULONG Dpi, _In_ BOOLEAN ToLogical);
BOOLEAN W32kDpiMessageHasRects(_In_ UINT Message);
LPARAM W32kDpiBeginMessage(_In_ PW32K_WINDOW Window, _In_ UINT Message, _In_ WPARAM WParam, _In_ PVOID Data,
                           _Out_ PW32K_DPI_MESSAGE Convert, _In_ ULONG Dpi, _In_ BOOLEAN ToLogical);
VOID W32kDpiEndMessage(_In_ const W32K_DPI_MESSAGE *Convert);
VOID W32kDpiConvertRetrievedMessage(_Inout_ PMSG Message);
VOID W32kDpiReturnRetrievedMessage(_Inout_ PMSG Message, _In_ const MSG *Given, _In_ const MSG *Seen);
VOID W32kDpiConvertTitleBar(_Inout_ TITLEBARINFOEX *TitleBar, _In_ ULONG Dpi);
VOID W32kDpiConvertUserTitleBar(_Inout_ TITLEBARINFOEX *UserTitleBar, _In_ ULONG Dpi);
VOID W32kDpiConvertPlacement(_In_ PW32K_WINDOW Window, _Inout_ WINDOWPLACEMENT *Placement, _In_ ULONG Dpi,
                             _In_ BOOLEAN ToLogical);
ULONG W32kDpiContentArea(_In_ PW32K_WINDOW TopLevel, _In_ const RECT *WindowRect, _In_ const RECT *ClientRect,
                         _Out_ PRECT Area, _Out_ PSIZE Size);
VOID W32kDpiExpandDirty(_In_ PW32K_WINDOW TopLevel, _In_ const RECT *WindowRect, _In_ const RECT *ClientRect,
                        _Inout_ PRECTL Dirty);
INT W32kDpiBeginScale(_In_ HDC Dc, _In_ ULONG FromDpi, _In_ ULONG ToDpi);
VOID W32kDpiEndScale(_In_ HDC Dc, _In_ INT Level);
