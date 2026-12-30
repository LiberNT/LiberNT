/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A GDI redirection surface in system memory is not handed to a DirectX producer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include "subsystems/win/win32k/user/ntuser/composition.c"
#include <hostrt.h>

#define SHARE 77

static PROCESSINFO Process;
static THREADINFO Thread;
static WND Desktop, Window;
static SURFACE Backing;

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return &Process; }
BOOL FASTCALL UserIsEntered(VOID) { return TRUE; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return TRUE; }
PWND FASTCALL UserGetWindowObject(HWND hWnd) { return hWnd == (HWND)&Window ? &Window : NULL; }
PWND FASTCALL co_GetDesktopWindow(PWND pWnd) { return &Desktop; }
BOOL FASTCALL UserDpiIsVirtualWindow(PWND Wnd) { return FALSE; }

static VOID Reset(USHORT BackingFlags)
{
    RtlZeroMemory(&Window, sizeof(Window));
    RtlZeroMemory(&Backing, sizeof(Backing));
    RtlZeroMemory(&g_Redirects[0], sizeof(g_Redirects[0]));
    Thread.ppi = &Process;
    Window.head.pti = &Thread;
    Window.spwndParent = &Desktop;
    Window.style = WS_OVERLAPPEDWINDOW | WS_VISIBLE;
    Window.rcWindow.left = 100;
    Window.rcWindow.top = 100;
    Window.rcWindow.right = 420;
    Window.rcWindow.bottom = 340;
    Window.rcClient.left = 108;
    Window.rcClient.top = 131;
    Window.rcClient.right = 412;
    Window.rcClient.bottom = 332;
    Backing.SurfObj.fjBitmap = BackingFlags;
    Backing.SurfObj.lDelta = 320 * sizeof(ULONG);
    g_RedirectWnds[0] = &Window;
    g_RedirectHighWater = 1;
    g_Redirects[0].Wnd = &Window;
    g_Redirects[0].Redirect.psurf = &Backing;
    g_Redirects[0].Redirect.cx = 320;
    g_Redirects[0].Redirect.cy = 240;
    g_Redirects[0].Redirect.BackGlobalShare = SHARE;
    g_Redirects[0].Redirect.BackGeneration = 3;
    gbCompositionEnabled = TRUE;
    g_DwmAttached = TRUE;
}

static NTSTATUS Issue(DWM_DX_SURFACE_EXCHANGE *Exchange, ULONG InputFlags)
{
    RtlZeroMemory(Exchange, sizeof(*Exchange));
    Exchange->StructSize = sizeof(*Exchange);
    Exchange->Action = DWM_DX_SURFACE_ISSUE_GDI;
    Exchange->Window = (ULONGLONG)(ULONG_PTR)&Window;
    Exchange->Flags = InputFlags;
    return IntCompositionDwmDxSurface(Exchange);
}

int main(void)
{
    DWM_DX_SURFACE_EXCHANGE Exchange;
    NTSTATUS Status;

    Reset(0);
    Status = Issue(&Exchange, 0);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "system memory: status 0x%lx", (unsigned long)Status);
    HOST_CHECK_MSG(Exchange.Flags == DWM_DX_ISSUE_GDI_SYSTEM_MEMORY, "system memory: flags 0x%lx", (unsigned long)Exchange.Flags);
    HOST_CHECK_MSG(Exchange.GlobalShare == 0, "system memory: share %lu", (unsigned long)Exchange.GlobalShare);
    HOST_CHECK_MSG(Exchange.UpdateId == 0, "system memory: update %llu", (unsigned long long)Exchange.UpdateId);
    HOST_CHECK_MSG(g_Redirects[0].Redirect.GdiIssuedUpdateId == 0, "system memory: issued %llu",
                   (unsigned long long)g_Redirects[0].Redirect.GdiIssuedUpdateId);

    Status = Issue(&Exchange, 0);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Exchange.Flags == DWM_DX_ISSUE_GDI_SYSTEM_MEMORY && Exchange.UpdateId == 0,
                   "system memory, again: status 0x%lx flags 0x%lx update %llu", (unsigned long)Status,
                   (unsigned long)Exchange.Flags, (unsigned long long)Exchange.UpdateId);
    HOST_CHECK_MSG(g_Redirects[0].Redirect.GdiIssuedUpdateId == 0, "system memory, again: issued %llu",
                   (unsigned long long)g_Redirects[0].Redirect.GdiIssuedUpdateId);

    Reset(BMF_NOTSYSMEM);
    Status = Issue(&Exchange, DWM_DX_ISSUE_GDI_SYSTEM_MEMORY);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "video memory: status 0x%lx", (unsigned long)Status);
    HOST_CHECK_MSG(Exchange.Flags == 0, "video memory: flags 0x%lx", (unsigned long)Exchange.Flags);
    HOST_CHECK_MSG(Exchange.GlobalShare == SHARE, "video memory: share %lu", (unsigned long)Exchange.GlobalShare);
    HOST_CHECK_MSG(Exchange.UpdateId != 0 && Exchange.UpdateId == g_Redirects[0].Redirect.GdiIssuedUpdateId,
                   "video memory: update %llu issued %llu", (unsigned long long)Exchange.UpdateId,
                   (unsigned long long)g_Redirects[0].Redirect.GdiIssuedUpdateId);
    HOST_CHECK_MSG(Exchange.Info.Width == 320 && Exchange.Info.Height == 240 && Exchange.Generation == 3,
                   "video memory: %lux%lu generation %lu", (unsigned long)Exchange.Info.Width,
                   (unsigned long)Exchange.Info.Height, (unsigned long)Exchange.Generation);
    HOST_CHECK_MSG(Exchange.UpdateRect.left == 8 && Exchange.UpdateRect.top == 31 &&
                   Exchange.UpdateRect.right == 312 && Exchange.UpdateRect.bottom == 232,
                   "video memory: client (%ld,%ld)-(%ld,%ld)", (long)Exchange.UpdateRect.left, (long)Exchange.UpdateRect.top,
                   (long)Exchange.UpdateRect.right, (long)Exchange.UpdateRect.bottom);

    Reset(0);
    Window.ExStyle = WS_EX_NOREDIRECTIONBITMAP;
    Status = Issue(&Exchange, 0);
    HOST_CHECK_MSG(Status == STATUS_NOT_SUPPORTED, "no redirection bitmap: status 0x%lx", (unsigned long)Status);
    return HOST_CHECK_DONE();
}
