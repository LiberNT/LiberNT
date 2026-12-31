/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Window regions, layered attributes, help ids, display affinity, flashing, update locks and drag detection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "dpivirt.h"
#include <libernt/dwmframe.h>

typedef struct _W32K_UPDATE_LOCK_SESSION
{
    PW32K_WINDOW W32kLockedUpdateWindow;
} W32K_UPDATE_LOCK_SESSION;

W32K_DEFINE_SESSION_PART(W32kUpdateLockSession, W32K_UPDATE_LOCK_SESSION, NULL);

#define W32kUpdateLockSessionOf() W32K_FULL_SESSION(W32kUpdateLockSession, W32K_UPDATE_LOCK_SESSION)
#define W32kLockedUpdateWindow (W32kUpdateLockSessionOf()->W32kLockedUpdateWindow)

static
BOOLEAN
W32kMirrorRegion(
    _In_ LONG Width,
    _In_ const W32K_RGN *Source,
    _Inout_ PW32K_RGN Target)
{
    const RECT *Rects = W32kRgnRects(Source);
    RECT Rect;
    ULONG Index;

    W32kRgnSetRect(Target, 0, 0, 0, 0);
    for (Index = 0; Index < Source->Count; Index++)
    {
        Rect.left = Width - Rects[Index].right;
        Rect.right = Width - Rects[Index].left;
        Rect.top = Rects[Index].top;
        Rect.bottom = Rects[Index].bottom;
        if (!W32kRgnCombineRect(Target, Target, &Rect, RGN_OR))
            return FALSE;
    }
    return TRUE;
}

VOID
W32kFreeWindowRegion(
    _Inout_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    Window->MonitorRegion = FALSE;
    if (Window->WindowRegion == NULL)
        return;
    W32kRgnFree(Window->WindowRegion);
    ExFreePoolWithTag(Window->WindowRegion, W32K_TAG_WINDOW_REGION);
    Window->WindowRegion = NULL;
}

/* The window owns the region from here on */
VOID
W32kReplaceWindowRegion(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ PW32K_RGN Region)
{
    W32kFreeWindowRegion(Window);
    Window->WindowRegion = Region;
    W32kInvalidateDces();
    W32kCompositionWindowChanged(Window);
}

INT
NTAPI
NtUserSetWindowRgn(
    _In_ HWND Handle,
    _In_opt_ HRGN RegionHandle,
    _In_ BOOL Redraw)
{
    static const POINT Origin = { 0, 0 };
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    PW32K_RGN Region = NULL;
    W32K_RGN Captured;
    BOOLEAN Refresh;
    ULONG Dpi;
    UINT Flags;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    if (RegionHandle != NULL)
    {
        if (!W32kCaptureRegion(RegionHandle, &Captured))
        {
            W32kLeaveUser();
            return 0;
        }
        Dpi = W32kCallerVirtualDpi();
        if (Dpi != 0 && !W32kDpiConvertRegion(&Captured, Origin, Dpi, FALSE))
        {
            W32kRgnFree(&Captured);
            W32kLeaveUser();
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return 0;
        }
        Region = ExAllocatePoolZero(PagedPool, sizeof(*Region), W32K_TAG_WINDOW_REGION);
        if (Region == NULL)
        {
            W32kRgnFree(&Captured);
            W32kLeaveUser();
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return 0;
        }
        W32kRgnInitialize(Region);
        /* A mirrored window keeps its region in left-to-right coordinates */
        if (!((Window->ExStyle & WS_EX_LAYOUTRTL)
                  ? W32kMirrorRegion(Window->WindowRect.right - Window->WindowRect.left, &Captured, Region)
                  : W32kRgnCopy(Region, &Captured)))
        {
            W32kRgnFree(Region);
            ExFreePoolWithTag(Region, W32K_TAG_WINDOW_REGION);
            W32kRgnFree(&Captured);
            W32kLeaveUser();
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return 0;
        }
        W32kRgnFree(&Captured);
    }

    /* The themed frame returns with the region gone: it is calculated and painted a second time */
    Refresh = Region == NULL && Window->WindowRegion != NULL && (Window->Style & WS_CAPTION) == WS_CAPTION &&
              Window->Parent != NULL && (Window->Parent->Flags & W32K_WINDOW_DESKTOP) && W32kIsCompositorAttached() &&
              W32kGetPropertyByName(Window, DWM_PROP_THEMED_FRAME) != NULL;
    W32kReplaceWindowRegion(Window, Region);

    Flags = SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED | W32K_SWP_NOCLIENTSIZE |
            W32K_SWP_NOCLIENTMOVE;
    if (!Redraw)
        Flags |= SWP_NOREDRAW;
    W32kThreadLock(Window, &Lock);
    W32kReframeWindow(Window, Flags, Refresh);
    if (Refresh && W32kWindowAlive(Window))
        W32kReframeWindow(Window, Flags, W32kGetPropertyByName(Window, DWM_PROP_NC_RENDERING_POLICY) !=
                                             (HANDLE)(ULONG_PTR)DWM_NC_RENDERING_DISABLED);
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();

    /* FIXME: the region is copied and its handle deleted; Windows keeps the handle itself as the window region */
    if (RegionHandle != NULL)
        NtGdiDeleteObjectApp(RegionHandle);
    return 1;
}

INT
NTAPI
NtUserGetWindowRgnEx(
    _In_ HWND Handle,
    _In_ HRGN RegionHandle,
    _In_ UINT Unknown)
{
    static const POINT Origin = { 0, 0 };
    PW32K_WINDOW Window;
    W32K_RGN Mirrored;
    INT Result = ERROR;
    ULONG Dpi;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Unknown);

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return ERROR;
    }
    if (Window->WindowRegion != NULL && !Window->MonitorRegion)
    {
        Dpi = W32kCallerVirtualDpi();
        if ((Window->ExStyle & WS_EX_LAYOUTRTL) || Dpi != 0)
        {
            W32kRgnInitialize(&Mirrored);
            if (((Window->ExStyle & WS_EX_LAYOUTRTL)
                     ? W32kMirrorRegion(Window->WindowRect.right - Window->WindowRect.left, Window->WindowRegion,
                                        &Mirrored)
                     : W32kRgnCopy(&Mirrored, Window->WindowRegion)) &&
                (Dpi == 0 || W32kDpiConvertRegion(&Mirrored, Origin, Dpi, TRUE)) &&
                W32kStoreRegion(RegionHandle, &Mirrored))
                Result = W32kRgnComplexity(&Mirrored);
            W32kRgnFree(&Mirrored);
        }
        else if (W32kStoreRegion(RegionHandle, Window->WindowRegion))
        {
            Result = W32kRgnComplexity(Window->WindowRegion);
        }
    }
    W32kLeaveUser();
    return Result;
}

BOOL
NTAPI
NtUserGetLayeredWindowAttributes(
    _In_ HWND Handle,
    _Out_opt_ COLORREF *Key,
    _Out_opt_ BYTE *Alpha,
    _Out_opt_ DWORD *Flags)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PW32K_WINDOW Window;
    COLORREF KeyValue;
    BYTE AlphaValue;
    DWORD FlagsValue;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    /* A layered window that UpdateLayeredWindow draws has no attributes */
    if (Window == NULL || !(Window->Flags & W32K_WINDOW_LAYERED_INFO))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    KeyValue = Window->LayeredKey;
    AlphaValue = Window->LayeredAlpha;
    FlagsValue = Window->LayeredFlags;
    W32kLeaveUser();

    _SEH2_TRY
    {
        if (Key != NULL)
        {
            ProbeForWrite(Key, sizeof(*Key), sizeof(ULONG));
            *Key = KeyValue;
        }
        if (Alpha != NULL)
        {
            ProbeForWrite(Alpha, sizeof(*Alpha), sizeof(UCHAR));
            *Alpha = AlphaValue;
        }
        if (Flags != NULL)
        {
            ProbeForWrite(Flags, sizeof(*Flags), sizeof(ULONG));
            *Flags = FlagsValue;
        }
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
    return TRUE;
}

BOOL
NTAPI
NtUserSetLayeredWindowAttributes(
    _In_ HWND Handle,
    _In_ COLORREF Key,
    _In_ BYTE Alpha,
    _In_ DWORD Flags)
{
    PW32K_WINDOW Window;
    BOOLEAN WasLayered;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL || !(Window->ExStyle & WS_EX_LAYERED))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    WasLayered = (Window->Flags & W32K_WINDOW_LAYERED_INFO) != 0;
    /* Without LWA_ALPHA the alpha keeps its value, which starts at 0 */
    if (Flags & LWA_ALPHA)
        Window->LayeredAlpha = Alpha;
    else if (!WasLayered)
        Window->LayeredAlpha = 0;
    Window->LayeredKey = Key;
    Window->LayeredFlags = Flags;
    Window->LayeredPixelAlpha = FALSE;
    Window->Flags |= W32K_WINDOW_LAYERED_INFO;
    if (Window->Flags & W32K_WINDOW_LAYERED_DRAWN)
    {
        Window->Flags &= ~W32K_WINDOW_LAYERED_DRAWN;
        W32kInvalidateDces();
    }
    /* TODO: blend a child window, and any window without a compositor, with its alpha and color key */
    W32kCompositionWindowChanged(Window);
    if (!WasLayered)
        W32kRedrawWindow(Window, NULL, RDW_ALLCHILDREN | RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
    W32kLeaveUser();
    return TRUE;
}

DWORD
NTAPI
NtUserGetWindowContextHelpId(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;
    DWORD Result = 0;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
    else
        Result = Window->ContextHelpId;
    W32kLeaveUser();
    return Result;
}

BOOL
NTAPI
NtUserSetWindowContextHelpId(
    _In_ HWND Handle,
    _In_ DWORD Id)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    Window->ContextHelpId = Id;
    W32kLeaveUser();
    return TRUE;
}

typedef struct _W32K_COMPOSITION_REQUEST
{
    ULONG Attribute;
    PVOID Data;
    SIZE_T DataSize;
} W32K_COMPOSITION_REQUEST;

static
ULONG
W32kCompositionAttributeSize(
    _In_ ULONG Attribute,
    _Out_ PBOOLEAN SetOnly)
{
    *SetOnly = FALSE;
    switch (Attribute)
    {
        case 1:
        case 18:
        case 20:
        case 21:
        case 23:
        case 24:
        case 25:
        case 26:
        case 27:
        case 29:
        case 30:
        case 34:
            return sizeof(ULONG);
        case 5:
        case 8:
            return sizeof(RECT);
        case 12:
            return 5 * sizeof(ULONG);
        case 19:
        case 31:
            *SetOnly = TRUE;
            return 4 * sizeof(ULONG);
        case 22:
        case 28:
        case 37:
            *SetOnly = TRUE;
            return 2 * sizeof(ULONG);
        default:
            return 0;
    }
}

BOOL
APIENTRY
NtUserGetWindowCompositionAttribute(
    _In_ HWND Handle,
    _In_ PVOID UserRequest)
{
    W32K_COMPOSITION_REQUEST Request;
    NTSTATUS Status = STATUS_SUCCESS;
    PW32K_WINDOW Window;
    BOOLEAN SetOnly;
    ULONG Required;
    RECT Bounds = { 0 };
    RECT Caption;
    BOOLEAN DarkModeColors = FALSE;
    ULONG CornerStyle = 0;
    ULONG BackdropType = 0;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window != NULL)
    {
        Bounds = Window->WindowRect;
        DarkModeColors = Window->DarkModeColors;
        CornerStyle = Window->CornerStyle;
        BackdropType = Window->BackdropType;
    }
    W32kLeaveUser();
    if (Window == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    _SEH2_TRY
    {
        ProbeForRead(UserRequest, sizeof(Request), sizeof(ULONG_PTR));
        Request = *(const W32K_COMPOSITION_REQUEST *)UserRequest;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }

    Required = W32kCompositionAttributeSize(Request.Attribute, &SetOnly);
    if (Required == 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Request.DataSize < Required)
    {
        W32kSetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    if (SetOnly || Request.Data == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    /* FIXME: no compositor reports the caption button and extended frame bounds; the window rectangle stands in */
    Caption.left = 0;
    Caption.top = 0;
    Caption.right = Bounds.right - Bounds.left;
    Caption.bottom = Bounds.bottom - Bounds.top;

    _SEH2_TRY
    {
        ProbeForWrite(Request.Data, Required, sizeof(ULONG));
        switch (Request.Attribute)
        {
            case 5:
                *(PRECT)Request.Data = Caption;
                break;
            case 8:
                *(PRECT)Request.Data = Bounds;
                break;
            case 12:
                RtlZeroMemory((PULONG)Request.Data + 1, 4 * sizeof(ULONG));
                break;
            case 26:
                *(PULONG)Request.Data = DarkModeColors;
                break;
            case 27:
                *(PULONG)Request.Data = CornerStyle;
                break;
            case 30:
                *(PULONG)Request.Data = BackdropType;
                break;
            default:
                *(PULONG)Request.Data = Request.Attribute == 1 || Request.Attribute == 21;
                break;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }
    return TRUE;
}

/* The window keeps its accent policy and dark mode colors; the other attributes are kept for the compositor */
BOOL
APIENTRY
NtUserSetWindowCompositionAttribute(
    _In_ HWND Handle,
    _In_ PVOID UserRequest)
{
    W32K_COMPOSITION_REQUEST Request;
    NTSTATUS Status = STATUS_SUCCESS;
    PW32K_WINDOW Window;
    ULONG Value[5];
    BOOLEAN SetOnly;
    ULONG Required;

    PAGED_CODE();
    C_ASSERT(sizeof(Value) >= sizeof(RECT));

    _SEH2_TRY
    {
        ProbeForRead(UserRequest, sizeof(Request), sizeof(ULONG_PTR));
        Request = *(const W32K_COMPOSITION_REQUEST *)UserRequest;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }

    Required = W32kCompositionAttributeSize(Request.Attribute, &SetOnly);
    if (Required == 0 || Request.Data == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Request.DataSize < Required)
    {
        W32kSetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    ASSERT(Required <= sizeof(Value));
    RtlZeroMemory(Value, sizeof(Value));
    _SEH2_TRY
    {
        ProbeForRead(Request.Data, Required, sizeof(ULONG));
        RtlCopyMemory(Value, Request.Data, Required);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    /* FIXME: which attributes another process may set, and which ones only the compositor reports, are not measured */
    switch (Request.Attribute)
    {
        case 19:
            RtlCopyMemory(Window->AccentPolicy, Value, sizeof(Window->AccentPolicy));
            break;
        case 26:
            Window->DarkModeColors = (Value[0] != 0);
            break;
        case 27:
            Window->CornerStyle = Value[0];
            break;
        case 30:
            Window->BackdropType = Value[0];
            break;
        default:
            /* TODO: the attributes the compositor applies, which it does not read from the window yet */
            break;
    }
    /* TODO: the compositor draws no accent, dark mode colors, corners or backdrop from these yet */
    W32kCompositionWindowChanged(Window);
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserGetWindowDisplayAffinity(
    _In_ HWND Handle,
    _Out_ DWORD *Affinity)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PW32K_WINDOW Window;
    DWORD Value;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    Value = Window->DisplayAffinity;
    W32kLeaveUser();

    if (Affinity == NULL)
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForWrite(Affinity, sizeof(*Affinity), sizeof(ULONG));
        *Affinity = Value;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }
    return TRUE;
}

BOOL
NTAPI
NtUserSetWindowDisplayAffinity(
    _In_ HWND Handle,
    _In_ DWORD Affinity)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if ((Window->Style & (WS_CHILD | WS_POPUP)) == WS_CHILD)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Window->Thread == NULL || Window->Thread->Process != W32kGetCurrentProcess())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (Affinity != WDA_NONE && Affinity != WDA_MONITOR && Affinity != WDA_EXCLUDEFROMCAPTURE)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!W32kIsCompositorAttached())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    if (Window->DisplayAffinity != Affinity)
    {
        Window->DisplayAffinity = Affinity;
        W32kProtectWindowPicture(Window);
        W32kCaptureChanged(Window);
    }
    W32kLeaveUser();
    return TRUE;
}

/* One flash: the taskbar button, then the caption, of a window flashed with Flags; FLASHW_STOP restores it */
static
BOOL
W32kFlashWindowStep(
    _Inout_ PW32K_WINDOW Window,
    _In_ DWORD Flags)
{
    WPARAM Active;

    ASSERT(W32kIsUserLockedExclusive());

    if ((Flags & FLASHW_TRAY) && W32kIsTaskWindow(Window))
        W32kShellNotifyWindow(Window, HSHELL_REDRAW, TRUE, TRUE);
    if (Window->Style & WS_MINIMIZE)
    {
        /* The window repaints when its own thread reads its queue: a flash from another thread never waits on it */
        W32kRedrawWindow(Window, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
        if (W32kWindowAlive(Window))
        {
            if ((Flags & FLASHW_CAPTION) && !(Window->Flags & W32K_WINDOW_NCACTIVATED))
                Window->Flags |= W32K_WINDOW_NCACTIVATED;
            else if (Flags == 0)
                Window->Flags &= ~W32K_WINDOW_NCACTIVATED;
            W32kUpdateWindowView(Window);
        }
        return TRUE;
    }
    if (Flags != 0)
        Active = !(Window->Flags & W32K_WINDOW_NCACTIVATED);
    else
        Active = (W32kGetForegroundWindow() == Window);
    /* FIXME: Windows returns FALSE for a FLASHW_TIMER flash of a hidden window, which this state does not give */
    if (Flags == 0 || (Flags & FLASHW_CAPTION))
        W32kSendNotifyMessage(W32kWindowHandle(Window), WM_NCACTIVATE, Active, 0);
    return (BOOL)Active;
}

/* FLASHW_STOP, the end of uCount flashes and the foreground reached by a FLASHW_TIMERNOFG window */
static
VOID
W32kStopFlash(
    _Inout_ PW32K_WINDOW Window)
{
    DWORD Flags = Window->FlashFlags;

    ASSERT(W32kIsUserLockedExclusive());

    if (Flags == 0)
        return;
    Window->FlashFlags = 0;
    Window->FlashCount = 0;
    W32kKillSystemTimer(W32kWindowHandle(Window), W32K_SYSTEM_TIMER_FLASH);
    if ((Flags & FLASHW_TRAY) && W32kIsTaskWindow(Window))
        W32kShellNotifyWindow(Window, HSHELL_REDRAW, TRUE, FALSE);
}

static
BOOLEAN
W32kFlashUntilForeground(
    _In_ DWORD Flags)
{
    return (Flags & FLASHW_TIMERNOFG) == FLASHW_TIMERNOFG;
}

VOID
W32kFlashTimerExpired(
    _Inout_ PW32K_WINDOW Window)
{
    W32K_THREAD_LOCK Lock;
    DWORD Flags = Window->FlashFlags;

    ASSERT(W32kIsUserLockedExclusive());

    if (Flags == 0)
    {
        W32kKillSystemTimer(W32kWindowHandle(Window), W32K_SYSTEM_TIMER_FLASH);
        return;
    }
    if (W32kFlashUntilForeground(Flags) && W32kGetForegroundWindow() == Window)
    {
        W32kThreadLock(Window, &Lock);
        W32kStopFlash(Window);
        W32kFlashWindowStep(Window, FLASHW_STOP);
        W32kThreadUnlock(&Lock);
        return;
    }
    if (!(Flags & FLASHW_TIMER))
    {
        ASSERT(Window->FlashCount != 0);
        Window->FlashCount--;
    }
    W32kThreadLock(Window, &Lock);
    W32kFlashWindowStep(Window, Flags & FLASHW_ALL);
    /* After its last flash the window stays as the flash left it until it is flashed with FLASHW_STOP */
    if (W32kWindowAlive(Window) && !(Window->FlashFlags & FLASHW_TIMER) && Window->FlashCount == 0)
    {
        Window->FlashFlags = 0;
        W32kKillSystemTimer(W32kWindowHandle(Window), W32K_SYSTEM_TIMER_FLASH);
    }
    W32kThreadUnlock(&Lock);
}

/* A window flashed until it comes to the foreground stops when it does */
VOID
W32kStopFlashOnForeground(
    _Inout_ PW32K_WINDOW Window)
{
    W32K_THREAD_LOCK Lock;

    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kFlashUntilForeground(Window->FlashFlags))
        return;
    W32kThreadLock(Window, &Lock);
    W32kStopFlash(Window);
    W32kFlashWindowStep(Window, FLASHW_STOP);
    W32kThreadUnlock(&Lock);
}

static
BOOL
W32kFlashWindowLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_ DWORD Flags,
    _In_ UINT Count,
    _In_ DWORD Timeout)
{
    W32K_THREAD_LOCK Lock;
    BOOL Result;

    ASSERT(W32kIsUserLockedExclusive());

    W32kThreadLock(Window, &Lock);
    W32kStopFlash(Window);
    Result = W32kFlashWindowStep(Window, Flags);
    /* The call itself is the first of the uCount flashes; FLASHW_TIMER flashes until FLASHW_STOP or the foreground */
    /* FIXME: a flash is counted as one change of the caption until a Windows run counts them */
    if (W32kWindowAlive(Window) && (Flags & FLASHW_ALL) != 0 && ((Flags & FLASHW_TIMER) || Count > 1))
    {
        Window->FlashFlags = Flags;
        Window->FlashCount = (Flags & FLASHW_TIMER) ? 0 : Count - 1;
        if (W32kSetSystemTimer(W32kWindowHandle(Window), W32K_SYSTEM_TIMER_FLASH,
                               (Timeout != 0) ? Timeout : W32kGetCaretBlinkTime()) == 0)
        {
            Window->FlashFlags = 0;
            Window->FlashCount = 0;
        }
    }
    W32kThreadUnlock(&Lock);
    return Result;
}

/* SetForegroundWindow refused: the taskbar button flashes SPI_GETFOREGROUNDFLASHCOUNT times */
VOID
W32kFlashTaskButton(
    _Inout_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (W32kWindowAlive(Window) && W32kIsTaskWindow(Window))
        W32kFlashWindowLocked(Window, FLASHW_TRAY, W32kGetSystemParameterLocked(SPI_GETFOREGROUNDFLASHCOUNT), 0);
}

BOOL
NTAPI
NtUserFlashWindowEx(
    _In_ PFLASHWINFO UserInfo)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PW32K_WINDOW Window;
    FLASHWINFO Info;
    BOOL Result;

    PAGED_CODE();

    if (UserInfo == NULL)
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForRead(UserInfo, sizeof(*UserInfo), sizeof(ULONG));
        Info = *UserInfo;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Window = (Info.hwnd != NULL && Info.cbSize == sizeof(FLASHWINFO)) ? W32kValidateWindow(Info.hwnd) : NULL;
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Window->Flags & W32K_WINDOW_DESKTOP)
    {
        W32kLeaveUser();
        return FALSE;
    }
    Result = W32kFlashWindowLocked(Window, Info.dwFlags, Info.uCount, Info.dwTimeout);
    W32kLeaveUser();
    return Result;
}

BOOLEAN
W32kIsUpdateLocked(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Current;

    ASSERT(W32kIsUserLocked());

    for (Current = Window; Current != NULL; Current = Current->Parent)
    {
        if (Current == W32kLockedUpdateWindow)
            return TRUE;
    }
    return FALSE;
}

VOID
W32kUpdateLockWindowGone(
    _In_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (W32kLockedUpdateWindow == Window)
    {
        W32kLockedUpdateWindow = NULL;
        W32kInvalidateDces();
    }
}

BOOL
NTAPI
NtUserLockWindowUpdate(
    _In_opt_ HWND Handle)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    PW32K_WINDOW Locked;

    PAGED_CODE();

    W32kEnterUserExclusive();
    if (Handle == NULL)
    {
        Locked = W32kLockedUpdateWindow;
        W32kLockedUpdateWindow = NULL;
        W32kInvalidateDces();
        if (Locked != NULL && W32kWindowAlive(Locked))
        {
            /* FIXME: Windows invalidates only what was drawn while locked; the whole window is redrawn */
            W32kThreadLock(Locked, &Lock);
            W32kRedrawWindow(Locked, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
            W32kThreadUnlock(&Lock);
        }
        W32kLeaveUser();
        return TRUE;
    }

    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    /* Only one window is locked at a time */
    if (W32kLockedUpdateWindow != NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    W32kLockedUpdateWindow = Window;
    W32kInvalidateDces();
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserDragDetect(
    _In_ HWND Handle,
    _In_ INT X,
    _In_ INT Y)
{
    PW32K_THREAD W32Thread;
    PW32K_INPUT_QUEUE Input;
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    BOOL Result = FALSE;
    LONG Width;
    LONG Height;
    RECT Rect;
    POINT Point;
    MSG Message;
    LONG Status;
    ULONG Dpi;

    PAGED_CODE();

    W32kEnterUserExclusive();
    W32Thread = W32kGetCurrentThread();
    Input = W32kThreadInput(W32Thread);
    Window = W32kValidateWindow(Handle);
    if (Window == NULL || Input == NULL)
    {
        W32kLeaveUser();
        if (Window == NULL)
            W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (!(W32kGetKeyState(Input, VK_LBUTTON) & 0x8000))
    {
        W32kLeaveUser();
        return FALSE;
    }

    /* The point is in the client coordinates of the window */
    Point.x = X;
    Point.y = Y;
    Dpi = W32kCallerVirtualDpi();
    if (Dpi != 0)
        W32kDpiConvertClientPoint(Window, &Point, Dpi, FALSE);
    Width = W32kGetSystemMetric(SM_CXDRAG);
    Height = W32kGetSystemMetric(SM_CYDRAG);
    Rect.left = Point.x - Width;
    Rect.top = Point.y - Height;
    Rect.right = Point.x + Width;
    Rect.bottom = Point.y + Height;

    W32kThreadLock(Window, &Lock);
    W32kSetCaptureLocked(Input, Window);
    for (;;)
    {
        Status = W32kGetLoopMessage(W32Thread, WM_MOUSEFIRST, WM_MOUSELAST, PM_REMOVE, TRUE, &Message);
        if (Status <= 0 || !W32kWindowAlive(Window))
            break;
        if (Message.message == WM_LBUTTONUP)
            break;
        if (Message.message != WM_MOUSEMOVE)
            continue;
        Point.x = (SHORT)LOWORD(Message.lParam);
        Point.y = (SHORT)HIWORD(Message.lParam);
        if (Point.x < Rect.left || Point.x >= Rect.right || Point.y < Rect.top || Point.y >= Rect.bottom)
        {
            Result = TRUE;
            break;
        }
    }
    if ((PW32K_WINDOW)Input->Capture == Window)
        W32kSetCaptureLocked(Input, NULL);
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();
    return Result;
}

static
VOID
W32kSetLayerAttributes(
    _Inout_ PW32K_WINDOW Window,
    _In_ COLORREF Key,
    _In_ const BLENDFUNCTION *Blend,
    _In_ DWORD Flags)
{
    BYTE Alpha = (Flags & ULW_ALPHA) ? Blend->SourceConstantAlpha : 0xFF;
    BOOLEAN PixelAlpha = (Flags & ULW_ALPHA) && (Blend->AlphaFormat & AC_SRC_ALPHA);

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->Flags & W32K_WINDOW_LAYERED_DRAWN);
    ASSERT(!(Window->Flags & W32K_WINDOW_LAYERED_INFO));
    C_ASSERT(ULW_ALPHA == LWA_ALPHA);
    C_ASSERT(ULW_COLORKEY == LWA_COLORKEY);

    Flags &= ULW_ALPHA | ULW_COLORKEY;
    if (Window->LayeredKey == Key && Window->LayeredAlpha == Alpha && Window->LayeredPixelAlpha == PixelAlpha &&
        Window->LayeredFlags == Flags)
    {
        return;
    }
    Window->LayeredKey = Key;
    Window->LayeredAlpha = Alpha;
    Window->LayeredPixelAlpha = PixelAlpha;
    Window->LayeredFlags = Flags;
    W32kCompositionWindowChanged(Window);
}

BOOL
NTAPI
NtUserUpdateLayeredWindow(
    _In_ HWND Handle,
    _In_opt_ HDC TargetDc,
    _In_opt_ POINT *UserTarget,
    _In_opt_ SIZE *UserSize,
    _In_opt_ HDC SourceDc,
    _In_opt_ POINT *UserSource,
    _In_ COLORREF Key,
    _In_opt_ BLENDFUNCTION *UserBlend,
    _In_ DWORD Flags,
    _In_opt_ RECT *UserDirty)
{
    UINT Swp = SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW;
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 0xFF, 0 };
    POINT Target = { 0 }, Source = { 0 };
    W32K_THREAD_LOCK WindowLock;
    RECT Rect, Dirty = { 0 };
    PW32K_WINDOW Window;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN HasDirty = FALSE, Moved, Composed, Protected;
    SIZE Size = { 0 };
    PVOID Surface = NULL;
    RECT Place;
    ULONG Dpi;
    HDC WindowDc;
    BOOL Result = TRUE;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(TargetDc);

    if (Flags & ~(ULW_COLORKEY | ULW_ALPHA | ULW_OPAQUE | ULW_EX_NORESIZE))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    _SEH2_TRY
    {
        if (UserTarget != NULL)
        {
            ProbeForRead(UserTarget, sizeof(*UserTarget), sizeof(ULONG));
            Target = *UserTarget;
        }
        if (UserSize != NULL)
        {
            ProbeForRead(UserSize, sizeof(*UserSize), sizeof(ULONG));
            Size = *UserSize;
        }
        if (UserSource != NULL)
        {
            ProbeForRead(UserSource, sizeof(*UserSource), sizeof(ULONG));
            Source = *UserSource;
        }
        if (UserBlend != NULL)
        {
            ProbeForRead(UserBlend, sizeof(*UserBlend), sizeof(UCHAR));
            Blend = *UserBlend;
        }
        if (UserDirty != NULL)
        {
            ProbeForRead(UserDirty, sizeof(*UserDirty), sizeof(ULONG));
            Dirty = *UserDirty;
            HasDirty = TRUE;
        }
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

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (!(Window->ExStyle & WS_EX_LAYERED) || (Window->Flags & W32K_WINDOW_LAYERED_INFO))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    /* The picture and the place are in the pixels of the window, logical ones for an unaware window */
    Dpi = W32kWindowVirtualDpi(Window);
    Rect = Window->WindowRect;
    W32kScreenToParentRect(Window, &Rect);
    if (Dpi != 0)
        W32kDpiRectToLogical(&Rect, Dpi);
    if (UserTarget != NULL)
    {
        W32kOffsetRect(&Rect, Target.x - Rect.left, Target.y - Rect.top);
        Swp &= ~SWP_NOMOVE;
    }
    if (UserSize != NULL)
    {
        if (Size.cx <= 0 || Size.cy <= 0)
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        if ((Flags & ULW_EX_NORESIZE) &&
            (Size.cx != Rect.right - Rect.left || Size.cy != Rect.bottom - Rect.top))
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_INCORRECT_SIZE);
            return FALSE;
        }
        Rect.right = Rect.left + Size.cx;
        Rect.bottom = Rect.top + Size.cy;
        Swp &= ~SWP_NOSIZE;
    }
    if (SourceDc != NULL && Window->Parent != NULL && (Window->Parent->Flags & W32K_WINDOW_DESKTOP) &&
        W32kIsComposedTopLevel(Window) && !W32kSurfaceHoldsSize(Rect.right - Rect.left, Rect.bottom - Rect.top))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_GEN_FAILURE);
        return FALSE;
    }
    W32kThreadLock(Window, &WindowLock);
    if (SourceDc != NULL && !(Window->Flags & W32K_WINDOW_LAYERED_DRAWN))
    {
        Window->Flags |= W32K_WINDOW_LAYERED_DRAWN;
        W32kInvalidateDces();
    }
    Moved = (Swp & (SWP_NOMOVE | SWP_NOSIZE)) != (SWP_NOMOVE | SWP_NOSIZE);
    Place = Rect;
    if (Dpi != 0)
        W32kDpiRectToPhysical(&Place, Dpi);
    if (Moved)
        Result = W32kSetWindowPos(Window, NULL, Place.left, Place.top, Place.right - Place.left,
                                  Place.bottom - Place.top, Swp);
    Result = Result && W32kWindowAlive(Window);
    if (Result && SourceDc != NULL)
        Surface = W32kReferenceLayerSurface(Window);
    else if (Result && (Window->Flags & W32K_WINDOW_LAYERED_DRAWN))
        W32kSetLayerAttributes(Window, Key, &Blend, Flags);
    Composed = W32kIsCompositorAttached();
    Protected = Result && Window->DisplayAffinity != WDA_NONE;
    W32kThreadUnlock(&WindowLock);
    W32kLeaveUser();
    if (!Result || SourceDc == NULL)
        return Result;

    W32kOffsetRect(&Rect, -Rect.left, -Rect.top);
    if (HasDirty)
    {
        Rect.left = max(Rect.left, Dirty.left);
        Rect.top = max(Rect.top, Dirty.top);
        Rect.right = min(Rect.right, Dirty.right);
        Rect.bottom = min(Rect.bottom, Dirty.bottom);
        if (Surface == NULL && (Rect.left >= Rect.right || Rect.top >= Rect.bottom))
            return TRUE;
    }
    if (Surface != NULL)
    {
        Result = W32kUpdateLayerPicture(Surface, &Rect, SourceDc, Source);
        if (!Result)
            return FALSE;
        W32kEnterUserExclusive();
        Window = W32kValidateWindow(Handle);
        if (Window != NULL && (Window->Flags & W32K_WINDOW_LAYERED_DRAWN))
            W32kSetLayerAttributes(Window, Key, &Blend, Flags);
        W32kLeaveUser();
        if (Composed)
            return TRUE;
    }
    /* Only the compositor can show a protected window without letting others read it */
    if (!Composed && (Protected || Rect.left >= Rect.right || Rect.top >= Rect.bottom))
        return TRUE;
    /* FIXME: for a child window, and without a compositor, the content is drawn once on the screen instead of being kept and composed with what is below it */
    WindowDc = NtUserGetDCEx(Handle, NULL, DCX_WINDOW | DCX_CACHE);
    if (WindowDc == NULL)
        return FALSE;
    if (Flags & ULW_ALPHA)
        Result = NtGdiAlphaBlend(WindowDc, Rect.left, Rect.top, Rect.right - Rect.left, Rect.bottom - Rect.top, SourceDc,
                                 Rect.left + Source.x, Rect.top + Source.y, Rect.right - Rect.left,
                                 Rect.bottom - Rect.top, Blend, NULL);
    else if (Flags & ULW_COLORKEY)
        Result = NtGdiTransparentBlt(WindowDc, Rect.left, Rect.top, Rect.right - Rect.left, Rect.bottom - Rect.top,
                                     SourceDc, Rect.left + Source.x, Rect.top + Source.y, Rect.right - Rect.left,
                                     Rect.bottom - Rect.top, Key);
    else
        Result = NtGdiBitBlt(WindowDc, Rect.left, Rect.top, Rect.right - Rect.left, Rect.bottom - Rect.top, SourceDc,
                             Rect.left + Source.x, Rect.top + Source.y, SRCCOPY, CLR_INVALID, 0);
    NtUserReleaseDC(WindowDc);
    return Result;
}

/* FIXME: what the extended form adds stands in until measured */
INT
NTAPI
NtUserSetWindowRgnEx(
    _In_ HWND Handle,
    _In_opt_ HRGN RegionHandle,
    _In_ BOOL Redraw)
{
    return NtUserSetWindowRgn(Handle, RegionHandle, Redraw);
}
