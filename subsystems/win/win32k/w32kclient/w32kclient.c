/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The client side of the Wine window manager calls that have no Windows 11 system service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winuser.h"
#include "ntgdi.h"
#include "ntuser.h"

#include "wine/debug.h"
#include <w32kshared.h>
#include <w32kframe.h>
#include <libernt/lntspi.h>
#include "w32kclientp.h"

/* LastSystemRITEventTickCount of KUSER_SHARED_DATA (offset 0x2e4 in ntddk.h), which win32k sets on each input event */
#define W32K_SHARED_LAST_INPUT_TICK ((volatile const ULONG *)((ULONG_PTR)0x7FFE0000 + 0x2E4))

C_ASSERT(sizeof(GDI_HANDLE_ENTRY) == sizeof(W32K_GDI_HANDLE_ENTRY));
C_ASSERT(FIELD_OFFSET(GDI_HANDLE_ENTRY, Object) == FIELD_OFFSET(W32K_GDI_HANDLE_ENTRY, Object));
C_ASSERT(FIELD_OFFSET(GDI_HANDLE_ENTRY, Owner) == FIELD_OFFSET(W32K_GDI_HANDLE_ENTRY, Owner));
C_ASSERT(FIELD_OFFSET(GDI_HANDLE_ENTRY, Unique) == FIELD_OFFSET(W32K_GDI_HANDLE_ENTRY, Unique));
C_ASSERT(FIELD_OFFSET(GDI_HANDLE_ENTRY, Type) == FIELD_OFFSET(W32K_GDI_HANDLE_ENTRY, Type));
C_ASSERT(FIELD_OFFSET(GDI_HANDLE_ENTRY, Flags) == FIELD_OFFSET(W32K_GDI_HANDLE_ENTRY, Flags));
C_ASSERT(FIELD_OFFSET(GDI_HANDLE_ENTRY, UserPointer) == FIELD_OFFSET(W32K_GDI_HANDLE_ENTRY, UserPointer));
C_ASSERT(GDI_MAX_HANDLE_COUNT == W32K_GDI_MAX_HANDLE_COUNT);
C_ASSERT(sizeof(struct load_sys_menu_params) == sizeof(W32K_LOAD_SYS_MENU_PARAMS));
C_ASSERT(sizeof(struct draw_text_params) == sizeof(W32K_DRAW_TEXT_PARAMS));
C_ASSERT(FIELD_OFFSET(struct draw_text_params, count) == FIELD_OFFSET(W32K_DRAW_TEXT_PARAMS, Count));
C_ASSERT(FIELD_OFFSET(struct draw_text_params, rect) == FIELD_OFFSET(W32K_DRAW_TEXT_PARAMS, Rect));
C_ASSERT(FIELD_OFFSET(struct draw_text_params, flags) == FIELD_OFFSET(W32K_DRAW_TEXT_PARAMS, Flags));
C_ASSERT(FIELD_OFFSET(struct draw_text_params, str) == FIELD_OFFSET(W32K_DRAW_TEXT_PARAMS, String));
C_ASSERT(sizeof(struct draw_text_result) == sizeof(W32K_DRAW_TEXT_RESULT));
C_ASSERT(sizeof(struct draw_non_client_button_params) == sizeof(W32K_DRAW_NC_BUTTON_PARAMS));
C_ASSERT(FIELD_OFFSET(struct draw_non_client_button_params, type) == FIELD_OFFSET(W32K_DRAW_NC_BUTTON_PARAMS, Type));
C_ASSERT(FIELD_OFFSET(struct draw_non_client_button_params, rect) == FIELD_OFFSET(W32K_DRAW_NC_BUTTON_PARAMS, Rect));
C_ASSERT(FIELD_OFFSET(struct draw_non_client_button_params, grayed) == FIELD_OFFSET(W32K_DRAW_NC_BUTTON_PARAMS, Grayed));
C_ASSERT(MENU_CLOSE_BUTTON == W32K_NC_BUTTON_MENU_CLOSE);
C_ASSERT(MENU_MIN_BUTTON == W32K_NC_BUTTON_MENU_MIN);
C_ASSERT(MENU_MAX_BUTTON == W32K_NC_BUTTON_MENU_MAX);
C_ASSERT(MENU_RESTORE_BUTTON == W32K_NC_BUTTON_MENU_RESTORE);
C_ASSERT(MENU_HELP_BUTTON == W32K_NC_BUTTON_MENU_HELP);
C_ASSERT(FIELD_OFFSET(struct draw_text_result, rect) == FIELD_OFFSET(W32K_DRAW_TEXT_RESULT, Rect));
C_ASSERT(NtGdiArc == W32K_GDI_ARC);
C_ASSERT(NtGdiArcTo == W32K_GDI_ARC_TO);
C_ASSERT(NtGdiChord == W32K_GDI_CHORD);
C_ASSERT(NtGdiPie == W32K_GDI_PIE);
C_ASSERT(NtGdiPolyPolygon == W32K_GDI_POLY_POLYGON);
C_ASSERT(NtGdiPolyPolyline == W32K_GDI_POLY_POLYLINE);
C_ASSERT(NtGdiPolyBezier == W32K_GDI_POLY_BEZIER);
C_ASSERT(NtGdiPolyBezierTo == W32K_GDI_POLY_BEZIER_TO);
C_ASSERT(NtGdiPolylineTo == W32K_GDI_POLYLINE_TO);
C_ASSERT(NtGdiPolyPolygonRgn == W32K_GDI_POLY_POLYGON_RGN);
C_ASSERT(NtUserSetMenuItemInfo == W32K_MENU_SET_ITEM_INFO);
C_ASSERT(NtUserInsertMenuItem == W32K_MENU_INSERT_ITEM);
C_ASSERT(NtUserCheckMenuRadioItem == W32K_MENU_CHECK_RADIO_ITEM);
C_ASSERT(NtUserGetMenuDefaultItem == W32K_MENU_GET_DEFAULT_ITEM);
C_ASSERT(NtUserGetMenuItemID == W32K_MENU_GET_ITEM_ID);
C_ASSERT(NtUserGetMenuItemInfoA == W32K_MENU_GET_ITEM_INFO_A);
C_ASSERT(NtUserGetMenuItemInfoW == W32K_MENU_GET_ITEM_INFO_W);
C_ASSERT(NtUserGetMenuState == W32K_MENU_GET_STATE);
C_ASSERT(NtUserGetSubMenu == W32K_MENU_GET_SUB_MENU);
C_ASSERT(FIELD_OFFSET(GDI_SHARED_MEMORY, Handles) == FIELD_OFFSET(W32K_GDI_SHARED_MEMORY, Handles));
C_ASSERT(NTGDI_HANDLE_STOCK_OBJECT == W32K_GDI_HANDLE_STOCK);
C_ASSERT(sizeof(struct cursoricon_frame) == sizeof(W32K_CURSOR_FRAME));
C_ASSERT(FIELD_OFFSET(struct cursoricon_frame, color) == FIELD_OFFSET(W32K_CURSOR_FRAME, Color));
C_ASSERT(FIELD_OFFSET(struct cursoricon_frame, alpha) == FIELD_OFFSET(W32K_CURSOR_FRAME, Alpha));
C_ASSERT(FIELD_OFFSET(struct cursoricon_frame, mask) == FIELD_OFFSET(W32K_CURSOR_FRAME, Mask));
C_ASSERT(FIELD_OFFSET(struct cursoricon_frame, hotspot) == FIELD_OFFSET(W32K_CURSOR_FRAME, Hotspot));
C_ASSERT(sizeof(struct cursoricon_desc) == sizeof(W32K_CURSOR_DESC));
C_ASSERT(FIELD_OFFSET(struct cursoricon_desc, delay) == FIELD_OFFSET(W32K_CURSOR_DESC, Delay));
C_ASSERT(FIELD_OFFSET(struct cursoricon_desc, frames) == FIELD_OFFSET(W32K_CURSOR_DESC, Frames));
C_ASSERT(FIELD_OFFSET(struct cursoricon_desc, frame_seq) == FIELD_OFFSET(W32K_CURSOR_DESC, FrameSeq));
C_ASSERT(FIELD_OFFSET(struct cursoricon_desc, frame_rates) == FIELD_OFFSET(W32K_CURSOR_DESC, FrameRates));
C_ASSERT(FIELD_OFFSET(struct cursoricon_desc, rsrc) == FIELD_OFFSET(W32K_CURSOR_DESC, Rsrc));

WINE_DEFAULT_DEBUG_CHANNEL(w32kclient);

NTSTATUS W32kClientOpenAdapterFromGdiDisplayName(D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *Open);

ULONG_PTR
WINAPI
NtUserCallNoParam(
    ULONG Code)
{
    const W32K_USER_SYSTEM_INFO *System;

    switch (Code)
    {
    case NtUserCallNoParam_GetDesktopWindow:
    case NtUserCallNoParam_GetProgmanWindow:
    case NtUserCallNoParam_GetShellChangeNotifyWindow:
    case NtUserCallNoParam_GetShellWindow:
    case NtUserCallNoParam_GetTaskmanWindow:
        return HandleToUlong(W32kClientDesktopWindow(Code));
    case NtUserCallNoParam_GetDialogBaseUnits:
        System = W32kClientSystemInfo();
        return System != NULL ? *(volatile const ULONG *)&System->DialogBaseUnits : 0;
    case NtUserCallNoParam_GetLastInputTime:
        return *W32K_SHARED_LAST_INPUT_TICK;
    case NtUserCallNoParam_DisplayModeChanged:
        /* TODO: read the answer from the session's shared window state once the window manager publishes it */
        return 0;
    case NtUserExitingThread:
    case NtUserThreadDetach:
        return 0;
    default:
        ERR("unknown code %lu\n", Code);
        return 0;
    }
}

static
INT
W32kClientSystemMetric(
    INT Index)
{
    const W32K_USER_SYSTEM_INFO *System = W32kClientSystemInfo();
    const LONG *Metrics;

    if (System == NULL)
        return 0;
    Metrics = W32kClientVirtualDpi() != 0 ? System->LogicalMetrics : System->Metrics;
    if ((Index == SM_CXFRAME || Index == SM_CYFRAME || Index == SM_CXPADDEDBORDER) &&
        NtCurrentTeb()->Peb->ImageSubSystemMajorVersion < 6)
    {
        return Index == SM_CXPADDEDBORDER ? 0 : ReadNoFence(&Metrics[Index]) +
                                                    ReadNoFence(&Metrics[SM_CXPADDEDBORDER]);
    }
    if (Index >= 0 && Index < W32K_SYSTEM_METRIC_COUNT)
        return ReadNoFence(&Metrics[Index]);
    switch (Index)
    {
    case SM_REMOTESESSION:
        return System->RemoteSession;
    case SM_SHUTTINGDOWN:
        return System->ShuttingDown;
    case SM_REMOTECONTROL:
        return System->RemoteControl;
    case SM_CARETBLINKINGENABLED:
        return System->CaretBlinkingEnabled;
    case SM_CONVERTIBLESLATEMODE:
        return System->ConvertibleSlateMode;
    case SM_SYSTEMDOCKED:
        return System->SystemDocked;
    default:
        return 0;
    }
}

static
INT
W32kClientSystemMetricForDpi(
    INT Index,
    UINT Dpi)
{
    const W32K_USER_SYSTEM_INFO *System = W32kClientSystemInfo();
    UINT SystemDpi = System != NULL && System->SystemDpi != 0 ? System->SystemDpi : USER_DEFAULT_SCREEN_DPI;

    /* The padded border of an old image is folded into its frame for the system DPI only */
    if (Index >= 0 && Index < W32K_SYSTEM_METRIC_COUNT && System != NULL)
    {
        if (W32kClientVirtualDpi() == 0 && Dpi == SystemDpi)
            return ReadNoFence(&System->Metrics[Index]);
        if (W32kClientVirtualDpi() != 0 && Dpi == USER_DEFAULT_SCREEN_DPI)
            return ReadNoFence(&System->LogicalMetrics[Index]);
    }
    return NtUserScaleSystemMetricForDPIWithoutCache(Index, Dpi);
}

static
BOOL
W32kClientAdjustWindowRect(
    RECT *Rect,
    const struct adjust_window_rect_params *Params)
{
    LONG Border, Frame, Padding;

    if (Rect == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Frame = W32kClientSystemMetricForDpi(SM_CXFRAME, Params->dpi);
    Padding = W32kClientSystemMetricForDpi(SM_CXPADDEDBORDER, Params->dpi);
    /* An old image knows no padded border: its sizing frame includes it, and a caption alone gets none */
    if (NtCurrentTeb()->Peb->ImageSubSystemMajorVersion < 6)
    {
        Frame += Padding;
        Padding = 0;
    }
    Border = W32kFrameBorderWidth(Params->style & ~WS_MINIMIZE, Params->ex_style,
                                  W32kClientSystemMetricForDpi(SM_CXDLGFRAME, Params->dpi), Frame, Padding);
    if (Params->ex_style & WS_EX_CLIENTEDGE)
        Border += W32kClientSystemMetricForDpi(SM_CXEDGE, Params->dpi);
    Rect->left -= Border;
    Rect->top -= Border;
    Rect->right += Border;
    Rect->bottom += Border;
    if ((Params->style & WS_CAPTION) == WS_CAPTION)
        Rect->top -= W32kClientSystemMetricForDpi((Params->ex_style & WS_EX_TOOLWINDOW) ? SM_CYSMCAPTION : SM_CYCAPTION,
                                                  Params->dpi);
    if (Params->menu)
        Rect->top -= W32kClientSystemMetricForDpi(SM_CYMENU, Params->dpi);
    return TRUE;
}

/* What the kernel keeps in W32K_PROCESS_LIGHT_COLORS, for the colors read without a call */
static LONG W32kClientLightColors;

BOOL
W32kClientUseLightColors(
    BOOL Light)
{
    LNTSWITCH Switch = { sizeof(Switch), Light };

    if (!NtUserSystemParametersInfo(SPI_SETLNTUSESLIGHTCOLORS, 0, &Switch, 0))
        return FALSE;
    WriteNoFence(&W32kClientLightColors, Light != FALSE);
    return TRUE;
}

static
ULONG_PTR
W32kClientSystemColor(
    ULONG_PTR Index,
    ULONG Code)
{
    const W32K_USER_SYSTEM_INFO *System = W32kClientSystemInfo();

    if (System == NULL || Index >= W32K_SYSTEM_COLOR_COUNT)
        return 0;
    if (ReadNoFence(&W32kClientLightColors) && ReadNoFence(&System->ThemeActive) &&
        !(W32K_FRAME_COLORS & (1u << Index)))
    {
        if (Code == NtUserCallOneParam_GetSysColor)
            return *(volatile const ULONG *)&System->LightColors[Index];
        if (Code == NtUserCallOneParam_GetSysColorBrush && *(volatile const ULONG64 *)&System->LightColorBrushes[Index] != 0)
            return (ULONG_PTR)*(volatile const ULONG64 *)&System->LightColorBrushes[Index];
    }
    switch (Code)
    {
    case NtUserCallOneParam_GetSysColor:
        return *(volatile const ULONG *)&System->Colors[Index];
    case NtUserCallOneParam_GetSysColorBrush:
        return (ULONG_PTR)*(volatile const ULONG64 *)&System->ColorBrushes[Index];
    default:
        return (ULONG_PTR)*(volatile const ULONG64 *)&System->ColorPens[Index];
    }
}

static
BOOL
W32kClientScreenRect(
    RECT *Rect,
    BOOL Virtual)
{
    const W32K_USER_SYSTEM_INFO *System = W32kClientSystemInfo();
    ULONG VirtualDpi = W32kClientVirtualDpi();

    if (Rect == NULL)
        return FALSE;
    if (System == NULL)
    {
        SetRectEmpty(Rect);
        return FALSE;
    }
    *Rect = Virtual ? System->VirtualScreen : System->PrimaryMonitor;
    if (VirtualDpi != 0)
        W32kDpiRectToLogical(Rect, VirtualDpi);
    return TRUE;
}

static
INT
W32kClientMenuItemCount(
    HMENU Menu)
{
    const W32K_MENU_VIEW *View = W32kClientMenuView(Menu);

    if (View == NULL)
        return -1;
    return (INT)*(volatile const ULONG *)&View->ItemCount;
}

static
BOOL
W32kClientGetMenuInfo(
    HMENU Menu,
    MENUINFO *Info)
{
    const W32K_MENU_VIEW *View = W32kClientMenuView(Menu);

    if (Info == NULL || Info->cbSize != sizeof(*Info) || View == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Info->fMask & MIM_BACKGROUND)
        Info->hbrBack = (HBRUSH)(ULONG_PTR)View->Background;
    if (Info->fMask & MIM_HELPID)
        Info->dwContextHelpID = View->HelpId;
    if (Info->fMask & MIM_MAXHEIGHT)
        Info->cyMax = View->MaxHeight;
    if (Info->fMask & MIM_MENUDATA)
        Info->dwMenuData = (ULONG_PTR)View->MenuData;
    if (Info->fMask & MIM_STYLE)
        Info->dwStyle = View->Style;
    return TRUE;
}

ULONG_PTR
WINAPI
NtUserCallOneParam(
    ULONG_PTR Argument,
    ULONG Code)
{
    switch (Code)
    {
    case NtUserCallOneParam_D3DKMTOpenAdapterFromGdiDisplayName:
        return (ULONG_PTR)W32kClientOpenAdapterFromGdiDisplayName((D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *)Argument);
    case NtUserCallOneParam_GetSystemMetrics:
        return (ULONG_PTR)(LONG_PTR)W32kClientSystemMetric((INT)Argument);
    case NtUserCallOneParam_GetSysColor:
    case NtUserCallOneParam_GetSysColorBrush:
    case NtUserCallOneParam_GetSysColorPen:
        return W32kClientSystemColor(Argument, Code);
    case NtUserCallOneParam_GetPrimaryMonitorRect:
        return W32kClientScreenRect((RECT *)Argument, FALSE);
    case NtUserCallOneParam_GetVirtualScreenRect:
        return W32kClientScreenRect((RECT *)Argument, TRUE);
    case NtUserCallOneParam_CreateCursorIcon:
        return (ULONG_PTR)NtUserCreateEmptyCursorObject((BOOL)Argument);
    case NtUserCallOneParam_GetMenuItemCount:
        return (ULONG_PTR)(LONG_PTR)W32kClientMenuItemCount(UlongToHandle(Argument));
    case NtUserCallOneParam_EnableDC:
    case NtUserCallOneParam_EnableThunkLock:
    case NtUserCallOneParam_GetAsyncKeyboardState:
    case NtUserCallOneParam_GetIconParam:
    case NtUserCallOneParam_SetKeyboardAutoRepeat:
    case NtUserCallOneParam_SetThreadDpiAwarenessContext:
        /* TODO: answer from the session's shared window state, or through the Windows 11 service that does the same */
        return 0;
    default:
        ERR("unknown code %lu\n", Code);
        return 0;
    }
}

static
ULONG
W32kClientMonitors(
    W32K_MONITOR_VIEW *Views)
{
    const W32K_USER_SYSTEM_INFO *System = W32kClientSystemInfo();
    ULONG Count;

    if (System == NULL)
        return 0;
    Count = min(*(volatile const ULONG *)&System->MonitorCount, W32K_MAX_MONITORS);
    MemoryBarrier();
    memcpy(Views, (const void *)System->Monitors, Count * sizeof(*Views));
    return Count;
}

/* The rectangle is one of the screen's own pixels */
ULONG
W32kClientMonitorFromRect(
    const RECT *Rect,
    DWORD Flags)
{
    W32K_MONITOR_VIEW Views[W32K_MAX_MONITORS];
    ULONG Count = W32kClientMonitors(Views);
    ULONG Index;

    if (Rect == NULL)
        return 0;
    Index = W32kPickMonitor(Views, Count, Rect, Flags);
    return Index == W32K_NO_MONITOR ? 0 : Views[Index].Handle;
}

static
ULONG
W32kClientMonitorFromThreadRect(
    const RECT *Rect,
    DWORD Flags)
{
    ULONG VirtualDpi = W32kClientVirtualDpi();
    RECT Physical;

    if (Rect == NULL || VirtualDpi == 0)
        return W32kClientMonitorFromRect(Rect, Flags);
    Physical = *Rect;
    W32kDpiRectToPhysical(&Physical, VirtualDpi);
    return W32kClientMonitorFromRect(&Physical, Flags);
}

static
BOOL
W32kClientGetMonitorInfo(
    ULONG Handle,
    MONITORINFO *Info)
{
    W32K_MONITOR_VIEW Views[W32K_MAX_MONITORS];
    ULONG Count = W32kClientMonitors(Views);
    ULONG VirtualDpi = W32kClientVirtualDpi();
    ULONG Index;

    if (Info == NULL || (Info->cbSize != sizeof(MONITORINFOEXW) && Info->cbSize != sizeof(MONITORINFO)))
        return FALSE;
    for (Index = 0; Index < Count; Index++)
    {
        if (Handle == 0 || Views[Index].Handle != Handle)
            continue;
        Info->rcMonitor = Views[Index].Monitor;
        if (!IntersectRect(&Info->rcWork, &Views[Index].Work, &Views[Index].Monitor))
            SetRectEmpty(&Info->rcWork);
        if (VirtualDpi != 0)
        {
            W32kDpiRectToLogical(&Info->rcMonitor, VirtualDpi);
            W32kDpiRectToLogical(&Info->rcWork, VirtualDpi);
        }
        Info->dwFlags = (Views[Index].Flags & W32K_MONITOR_PRIMARY) ? MONITORINFOF_PRIMARY : 0;
        if (Info->cbSize == sizeof(MONITORINFOEXW))
        {
            C_ASSERT(sizeof(((MONITORINFOEXW *)0)->szDevice) == sizeof(Views[Index].Device));
            memcpy(((MONITORINFOEXW *)Info)->szDevice, Views[Index].Device, sizeof(Views[Index].Device));
        }
        return TRUE;
    }
    SetLastError(ERROR_INVALID_MONITOR_HANDLE);
    return FALSE;
}

ULONG_PTR
WINAPI
NtUserCallTwoParam(
    ULONG_PTR Argument1,
    ULONG_PTR Argument2,
    ULONG Code)
{
    switch (Code)
    {
    case NtUserCallTwoParam_GetSystemMetricsForDpi:
        return (ULONG_PTR)(LONG_PTR)W32kClientSystemMetricForDpi((INT)Argument1, (UINT)Argument2);
    case NtUserCallTwoParam_GetVirtualScreenRect:
        return W32kClientScreenRect((RECT *)Argument1, TRUE);
    case NtUserCallTwoParam_GetMonitorInfo:
        return W32kClientGetMonitorInfo((ULONG)Argument1, (MONITORINFO *)Argument2);
    case NtUserCallTwoParam_MonitorFromRect:
        return W32kClientMonitorFromThreadRect((const RECT *)Argument1, (DWORD)Argument2);
    case NtUserCallTwoParam_GetDialogProc:
        if ((Argument1 >> 16) != W32K_WINPROC_HANDLE)
            return Argument1;
        return NtUserGetCPD(NULL, W32K_CPD_RESOLVE | (Argument2 ? W32K_CPD_ANSI : 0), Argument1);
    case NtUserAllocWinProc:
        return NtUserGetCPD(NULL, W32K_CPD_ALLOCATE | (Argument2 ? W32K_CPD_ANSI : 0), Argument1);
    case NtUserCallTwoParam_GetMenuInfo:
        return W32kClientGetMenuInfo(UlongToHandle(Argument1), (MENUINFO *)Argument2);
    case NtUserCallTwoParam_AdjustWindowRect:
        return W32kClientAdjustWindowRect((RECT *)Argument1, (const struct adjust_window_rect_params *)Argument2);
    case NtUserCallTwoParam_SetIconParam:
    case NtUserCallTwoParam_SetIMECompositionRect:
        /* TODO: answer from the session's shared window state, or through the Windows 11 service that does the same */
        return 0;
    default:
        ERR("unknown code %lu\n", Code);
        return 0;
    }
}

ULONG_PTR
WINAPI
NtUserCallHwnd(
    HWND Window,
    DWORD Code)
{
    BOOL Handled;
    ULONG_PTR Result;

    Result = W32kClientCallHwnd(Window, Code, &Handled);
    if (Handled)
        return Result;

    switch (Code)
    {
    case NtUserCallHwnd_ActivateOtherWindow:
    case NtUserCallHwnd_GetDialogInfo:
    case NtUserCallHwnd_GetDpiForWindow:
    case NtUserCallHwnd_GetLastActivePopup:
    case NtUserCallHwnd_GetMDIClientInfo:
    case NtUserCallHwnd_GetParent:
    case NtUserCallHwnd_GetWindowDpiAwarenessContext:
    case NtUserCallHwnd_GetWindowInputContext:
    case NtUserCallHwnd_GetWindowTextLength:
    case NtUserCallHwnd_IsWindow:
    case NtUserCallHwnd_IsWindowEnabled:
    case NtUserCallHwnd_IsWindowUnicode:
    case NtUserCallHwnd_IsWindowVisible:
    case NtUserCallHwnd_SetForegroundWindowInternal:
        /* TODO: answer from the session's shared window state, or through the Windows 11 service that does the same */
        return 0;
    default:
        ERR("unknown code %lu\n", Code);
        return 0;
    }
}

static
BOOL
W32kClientMirrorRgn(
    HWND Window,
    HRGN Region)
{
    RGNDATA *Data;
    HRGN Mirrored = NULL;
    RECT *Rects;
    RECT Bounds;
    DWORD Size;
    DWORD Index;
    LONG Left;
    BOOL Result = FALSE;

    if (!GetWindowRect(Window, &Bounds))
        return FALSE;
    Size = NtGdiGetRegionData(Region, 0, NULL);
    if (Size == 0)
        return FALSE;
    Data = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Data == NULL)
        return FALSE;
    if (NtGdiGetRegionData(Region, Size, Data) != 0)
    {
        Rects = (RECT *)Data->Buffer;
        for (Index = 0; Index < Data->rdh.nCount; Index++)
        {
            Left = Rects[Index].left;
            Rects[Index].left = Bounds.right - Bounds.left - Rects[Index].right;
            Rects[Index].right = Bounds.right - Bounds.left - Left;
        }
        Mirrored = NtGdiExtCreateRegion(NULL, Size, Data);
    }
    if (Mirrored != NULL)
    {
        Result = NtGdiCombineRgn(Region, Mirrored, NULL, RGN_COPY) != ERROR;
        NtGdiDeleteObjectApp(Mirrored);
    }
    HeapFree(GetProcessHeap(), 0, Data);
    return Result;
}

ULONG_PTR
WINAPI
NtUserCallHwndParam(
    HWND Window,
    DWORD_PTR Parameter,
    DWORD Code)
{
    BOOL Handled;
    ULONG_PTR Result;

    Result = W32kClientCallHwndParam(Window, Parameter, Code, &Handled);
    if (Handled)
        return Result;

    switch (Code)
    {
    case NtUserCallHwndParam_ClientToScreen:
    case NtUserCallHwndParam_ExposeWindowSurface:
    case NtUserCallHwndParam_GetChildRect:
    case NtUserCallHwndParam_GetClassLongA:
    case NtUserCallHwndParam_GetClassLongPtrA:
    case NtUserCallHwndParam_GetClassLongPtrW:
    case NtUserCallHwndParam_GetClassLongW:
    case NtUserCallHwndParam_GetClassWord:
    case NtUserCallHwndParam_GetClientRect:
    case NtUserCallHwndParam_GetPresentRect:
    case NtUserCallHwndParam_GetWindowInfo:
    case NtUserCallHwndParam_GetWindowLongA:
    case NtUserCallHwndParam_GetWindowLongPtrA:
    case NtUserCallHwndParam_GetWindowLongPtrW:
    case NtUserCallHwndParam_GetWindowLongW:
    case NtUserCallHwndParam_GetWindowRect:
    case NtUserCallHwndParam_GetWindowRelative:
    case NtUserCallHwndParam_GetWindowThread:
    case NtUserCallHwndParam_GetWindowWord:
    case NtUserCallHwndParam_GetWinMonitorDpi:
    case NtUserCallHwndParam_IsChild:
    case NtUserCallHwndParam_MapWindowPoints:
    case NtUserCallHwndParam_ScreenToClient:
    case NtUserCallHwndParam_SendHardwareInput:
        /* TODO: answer from the session's shared window state, or through the Windows 11 service that does the same */
        return 0;
    case NtUserCallHwndParam_MirrorRgn:
        return W32kClientMirrorRgn(Window, UlongToHandle((ULONG)Parameter));
    case NtUserCallHwndParam_SetDialogInfo:
        return NtUserSetDialogPointer(Window, (void *)Parameter);
    case NtUserCallHwndParam_SetMDIClientInfo:
        return W32kClientSetMdiInfo(Window, Parameter);
    case NtUserCallHwndParam_SetRawWindowPos:
        /* TODO: answer from the session's shared window state, or through the Windows 11 service that does the same */
        return 0;
    default:
        ERR("unknown code %lu\n", Code);
        return 0;
    }
}

BOOL
WINAPI
NtGdiGetDeviceGammaRamp(
    HDC hdc,
    void *Ramp)
{
    UNREFERENCED_PARAMETER(hdc);
    UNREFERENCED_PARAMETER(Ramp);

    /* TODO: the ramp of the DC's display, which gdi32full reads through mscms InternalGetAppliedGDIGammaRamp (the adapter of the DC, then DisplayConfigGetDeviceInfo) */
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

BOOL
WINAPI
NtGdiSetDeviceGammaRamp(
    HDC hdc,
    void *Ramp)
{
    UNREFERENCED_PARAMETER(hdc);
    UNREFERENCED_PARAMETER(Ramp);

    /* TODO: the ramp gdi32full sets through mscms InternalSetDeviceGDIGammaRamp (the adapter of the DC, then DisplayConfigSetDeviceInfo), which outlasts the process */
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}
