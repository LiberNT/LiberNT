/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Monitors: the HMONITOR of each display, its rectangles and EnumDisplayMonitors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "eng/engp.h"
#include <ndk/kefuncs.h>
#include <ntstrsafe.h>

C_ASSERT(W32K_MONITOR_DEFAULT_PRIMARY == MONITOR_DEFAULTTOPRIMARY);
C_ASSERT(W32K_MONITOR_DEFAULT_NEAREST == MONITOR_DEFAULTTONEAREST);

typedef struct _W32K_MONITOR
{
    W32K_USER_OBJECT Header;
    PW32K_PDEV Pdev;
} W32K_MONITOR, *PW32K_MONITOR;

static PW32K_MONITOR W32kMonitors[W32K_MAX_MONITORS];
static W32K_MONITOR_VIEW W32kMonitorViews[W32K_MAX_MONITORS];
static ULONG W32kMonitorCount;

static
BOOLEAN
W32kIntersectRect(
    _Out_ PRECT Result,
    _In_ const RECT *A,
    _In_ const RECT *B)
{
    Result->left = max(A->left, B->left);
    Result->top = max(A->top, B->top);
    Result->right = min(A->right, B->right);
    Result->bottom = min(A->bottom, B->bottom);
    if (Result->left < Result->right && Result->top < Result->bottom)
        return TRUE;
    Result->left = Result->top = Result->right = Result->bottom = 0;
    return FALSE;
}

static
VOID
W32kPdevSize(
    _In_ PW32K_PDEV Pdev,
    _Out_ PLONG Width,
    _Out_ PLONG Height)
{
    if (Pdev->GdiInfo.ulHorzRes != 0 && Pdev->GdiInfo.ulVertRes != 0)
    {
        *Width = (LONG)Pdev->GdiInfo.ulHorzRes;
        *Height = (LONG)Pdev->GdiInfo.ulVertRes;
        return;
    }
    *Width = (LONG)Pdev->DevMode.dmPelsWidth;
    *Height = (LONG)Pdev->DevMode.dmPelsHeight;
}

NTSTATUS
W32kCreateMonitors(VOID)
{
    PW32K_PDEV Pdevs[W32K_MAX_MONITORS];
    PW32K_MONITOR_VIEW View;
    PW32K_MONITOR Monitor;
    HANDLE Handle;
    ULONG Count, Index;
    LONG Width, Height, Left, Top, NextLeft = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    Count = W32kQueryDisplayPdevs(Pdevs, RTL_NUMBER_OF(Pdevs));
    W32kEnterUserExclusive();
    ASSERT(W32kMonitorCount == 0);
    for (Index = 0; Index < Count; Index++)
    {
        ASSERT(Pdevs[Index] != NULL);
        Monitor = W32kCreateUserObject(W32kUserMonitor, sizeof(*Monitor), NULL, &Handle);
        if (Monitor == NULL)
        {
            Status = STATUS_NO_MEMORY;
            break;
        }
        ASSERT(W32kIsHandleValue(Handle));
        Monitor->Pdev = Pdevs[Index];

        W32kPdevSize(Pdevs[Index], &Width, &Height);
        if (Index == 0)
        {
            Left = 0;
            Top = 0;
        }
        else if (Pdevs[Index]->DevMode.dmFields & DM_POSITION)
        {
            Left = Pdevs[Index]->DevMode.dmPosition.x;
            Top = Pdevs[Index]->DevMode.dmPosition.y;
        }
        else
        {
            /* FIXME: a display with no configured position is placed right of the previous ones */
            Left = NextLeft;
            Top = 0;
        }

        View = &W32kMonitorViews[W32kMonitorCount];
        RtlZeroMemory(View, sizeof(*View));
        View->Handle = HandleToULong(Handle);
        View->Flags = Index == 0 ? W32K_MONITOR_PRIMARY : 0;
        View->Monitor.left = Left;
        View->Monitor.top = Top;
        View->Monitor.right = Left + Width;
        View->Monitor.bottom = Top + Height;
        View->Work = View->Monitor;
        /* FIXME: every monitor reports the system DPI */
        View->Dpi = USER_DEFAULT_SCREEN_DPI;
        Status = RtlStringCbPrintfW(View->Device, sizeof(View->Device), L"\\\\.\\DISPLAY%lu",
                                   Pdevs[Index]->DeviceNumber + 1);
        ASSERT(NT_SUCCESS(Status));
        NextLeft = max(NextLeft, View->Monitor.right);
        W32kMonitors[W32kMonitorCount++] = Monitor;
    }
    ASSERT(W32kMonitorCount <= W32K_MAX_MONITORS);
    ASSERT(W32kMonitorCount == 0 || (W32kMonitorViews[0].Flags & W32K_MONITOR_PRIMARY));
    W32kLeaveUser();
    return Status;
}

PW32K_PDEV
NTAPI
W32kGetDisplayPdev(
    _In_opt_ PCUNICODE_STRING Name)
{
    UNICODE_STRING Device;
    UNICODE_STRING Display = RTL_CONSTANT_STRING(L"DISPLAY");
    PW32K_PDEV Pdev = NULL;
    ULONG Index;

    PAGED_CODE();
    if (Name == NULL || RtlEqualUnicodeString(Name, &Display, TRUE))
        return W32kGetPrimaryPdev();
    W32kEnterUserShared();
    for (Index = 0; Index < W32kMonitorCount; Index++)
    {
        ASSERT(W32kMonitors[Index] != NULL);
        RtlInitUnicodeString(&Device, W32kMonitorViews[Index].Device);
        if (RtlEqualUnicodeString(&Device, Name, TRUE))
        {
            Pdev = W32kMonitors[Index]->Pdev;
            break;
        }
    }
    W32kLeaveUser();
    return Pdev;
}

ULONG
W32kGetMonitorCountLocked(VOID)
{
    ASSERT(W32kIsUserLocked());
    return W32kMonitorCount;
}

BOOLEAN
W32kGetPrimaryMonitorLocked(
    _Out_ PRECT Monitor,
    _Out_ PRECT Work)
{
    ASSERT(W32kIsUserLocked());

    if (W32kMonitorCount == 0)
    {
        RtlZeroMemory(Monitor, sizeof(*Monitor));
        RtlZeroMemory(Work, sizeof(*Work));
        return FALSE;
    }
    ASSERT(W32kMonitorViews[0].Flags & W32K_MONITOR_PRIMARY);
    *Monitor = W32kMonitorViews[0].Monitor;
    *Work = W32kMonitorViews[0].Work;
    return TRUE;
}

BOOLEAN
NTAPI
W32kGetMonitorRectsLocked(
    _In_ const RECT *Rect,
    _In_ ULONG Flags,
    _Out_ PRECT Monitor,
    _Out_ PRECT Work)
{
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    Index = W32kPickMonitor(W32kMonitorViews, W32kMonitorCount, Rect, Flags);
    if (Index == W32K_NO_MONITOR)
    {
        RtlZeroMemory(Monitor, sizeof(*Monitor));
        RtlZeroMemory(Work, sizeof(*Work));
        return FALSE;
    }
    ASSERT(Index < W32kMonitorCount);
    *Monitor = W32kMonitorViews[Index].Monitor;
    *Work = W32kMonitorViews[Index].Work;
    return TRUE;
}

/* The DPI of a monitor, or the system DPI for NULL or a handle that names no monitor */
ULONG
NTAPI
W32kGetMonitorDpiLocked(
    _In_opt_ HMONITOR Monitor)
{
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    if (Monitor != NULL)
    {
        for (Index = 0; Index < W32kMonitorCount; Index++)
        {
            if (W32kMonitorViews[Index].Handle == HandleToULong(Monitor))
                return W32kMonitorViews[Index].Dpi;
        }
    }
    return W32kGetSystemDpi();
}

VOID
NTAPI
W32kGetVirtualScreenLocked(
    _Out_ PRECT Rect)
{
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    RtlZeroMemory(Rect, sizeof(*Rect));
    for (Index = 0; Index < W32kMonitorCount; Index++)
    {
        const RECT *Monitor = &W32kMonitorViews[Index].Monitor;

        if (Index == 0)
        {
            *Rect = *Monitor;
            continue;
        }
        Rect->left = min(Rect->left, Monitor->left);
        Rect->top = min(Rect->top, Monitor->top);
        Rect->right = max(Rect->right, Monitor->right);
        Rect->bottom = max(Rect->bottom, Monitor->bottom);
    }
}

BOOLEAN
W32kSetMonitorWorkAreaLocked(
    _In_ const RECT *Work)
{
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    /* FIXME: a rectangle outside every monitor sets the work area of the primary monitor */
    Index = W32kPickMonitor(W32kMonitorViews, W32kMonitorCount, Work, MONITOR_DEFAULTTOPRIMARY);
    if (Index == W32K_NO_MONITOR)
        return FALSE;
    ASSERT(Index < W32kMonitorCount);
    W32kMonitorViews[Index].Work = *Work;
    /* TODO: resize the maximized windows of the monitor to the new work area */
    return TRUE;
}

VOID
W32kPublishMonitorsLocked(
    _Inout_ PW32K_USER_SYSTEM_INFO System)
{
    W32K_MONITOR_VIEW Empty;
    RECT Virtual;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kMonitorCount <= RTL_NUMBER_OF(System->Monitors));

    RtlZeroMemory(&Empty, sizeof(Empty));
    for (Index = 0; Index < RTL_NUMBER_OF(System->Monitors); Index++)
    {
        RtlCopyMemory((PVOID)&System->Monitors[Index], Index < W32kMonitorCount ? &W32kMonitorViews[Index] : &Empty,
                      sizeof(Empty));
    }
    W32kGetVirtualScreenLocked(&Virtual);
    WriteULongNoFence(&System->MonitorCount, W32kMonitorCount);
    if (W32kMonitorCount != 0)
    {
        System->PrimaryMonitor = W32kMonitorViews[0].Monitor;
        System->WorkArea = W32kMonitorViews[0].Work;
    }
    else
    {
        RtlZeroMemory(&System->PrimaryMonitor, sizeof(System->PrimaryMonitor));
        RtlZeroMemory(&System->WorkArea, sizeof(System->WorkArea));
    }
    System->VirtualScreen = Virtual;
}

BOOL
NTAPI
NtUserEnumDisplayMonitors(
    _In_opt_ HDC Dc,
    _In_opt_ LPCRECT UserRect,
    _In_ MONITORENUMPROC Proc,
    _In_ LPARAM LParam)
{
    W32K_ENUM_MONITOR_PARAMS Params;
    HANDLE Handles[W32K_MAX_MONITORS];
    RECT Rects[W32K_MAX_MONITORS];
    POINT Origin = { 0, 0 };
    RECT Limit = { MINLONG, MINLONG, MAXLONG, MAXLONG };
    RECT Rect;
    PVOID Output;
    ULONG OutputLength, Count = 0, Index;
    BOOL Result = TRUE;
    NTSTATUS Status;

    PAGED_CODE();

    if (PsIsSystemThread(PsGetCurrentThread()))
        return FALSE;
    if (Dc != NULL)
    {
        if (W32kFullCallbacks.GetDcEnumClip == NULL || !W32kFullCallbacks.GetDcEnumClip(Dc, &Origin, &Limit))
            return FALSE;
    }
    if (UserRect != NULL)
    {
        Status = STATUS_SUCCESS;
        _SEH2_TRY
        {
            if (ExGetPreviousMode() != KernelMode)
                ProbeForRead((PVOID)UserRect, sizeof(RECT), sizeof(ULONG));
            Rect = *UserRect;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return FALSE;
        }
        if (!W32kIntersectRect(&Limit, &Limit, &Rect))
            return TRUE;
    }

    W32kEnterUserShared();
    if (W32kMonitorCount == 0)
    {
        W32kLeaveUser();
        return FALSE;
    }
    for (Index = 0; Index < W32kMonitorCount; Index++)
    {
        ASSERT(HandleToULong(W32kMonitors[Index]->Header.Handle) == W32kMonitorViews[Index].Handle);
        Rect = W32kMonitorViews[Index].Monitor;
        Rect.left -= Origin.x;
        Rect.top -= Origin.y;
        Rect.right -= Origin.x;
        Rect.bottom -= Origin.y;
        if (!W32kIntersectRect(&Rects[Count], &Rect, &Limit))
            continue;
        Handles[Count++] = W32kMonitors[Index]->Header.Handle;
    }
    W32kLeaveUser();
    ASSERT(Count <= RTL_NUMBER_OF(Handles));

    for (Index = 0; Index < Count && Result; Index++)
    {
        Params.Proc = (ULONG_PTR)Proc;
        Params.Monitor = Handles[Index];
        Params.Dc = Dc;
        Params.Rect = Rects[Index];
        Params.LParam = LParam;
        Status = KeUserModeCallback(W32kCallbackEnumDisplayMonitor, &Params, sizeof(Params), &Output, &OutputLength);
        if (!NT_SUCCESS(Status) || OutputLength != sizeof(BOOL) || Output == NULL)
        {
            Result = FALSE;
            break;
        }
        _SEH2_TRY
        {
            ProbeForRead(Output, sizeof(BOOL), sizeof(ULONG));
            Result = *(volatile BOOL *)Output;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = FALSE;
        }
        _SEH2_END;
    }
    return Result;
}
