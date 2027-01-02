/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The window under a point: WindowFromPoint and the child window lookups
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "dpivirt.h"

static
BOOLEAN
W32kHitPointInRect(
    _In_ const RECT *Rect,
    _In_ POINT Point)
{
    return Point.x >= Rect->left && Point.x < Rect->right && Point.y >= Rect->top && Point.y < Rect->bottom;
}

BOOLEAN
W32kIsPointInWindow(
    _In_ PW32K_WINDOW Window,
    _In_ POINT Point)
{
    ASSERT(W32kIsUserLocked());

    if (Window->Flags & (W32K_WINDOW_KERNEL_DESTROYED | W32K_WINDOW_CLOAKED))
        return FALSE;
    if (!(Window->Style & WS_VISIBLE))
        return FALSE;
    if (W32kIsCompositorOwned(Window))
        return FALSE;
    /* A disabled child is skipped, a disabled top-level window is hit */
    if ((Window->Style & (WS_POPUP | WS_CHILD | WS_DISABLED)) == (WS_CHILD | WS_DISABLED))
        return FALSE;
    if ((Window->ExStyle & (WS_EX_LAYERED | WS_EX_TRANSPARENT)) == (WS_EX_LAYERED | WS_EX_TRANSPARENT))
        return FALSE;
    /* A layered child takes the mouse once it has attributes or a picture */
    if ((Window->ExStyle & WS_EX_LAYERED) && (Window->Style & (WS_POPUP | WS_CHILD)) == WS_CHILD &&
        !(Window->Flags & (W32K_WINDOW_LAYERED_INFO | W32K_WINDOW_LAYERED_DRAWN)))
    {
        return FALSE;
    }
    if (!W32kHitPointInRect(&Window->WindowRect, Point))
        return FALSE;
    if (Window->WindowRegion != NULL &&
        !W32kRgnPtIn(Window->WindowRegion, Point.x - Window->WindowRect.left, Point.y - Window->WindowRect.top))
        return FALSE;
    return !W32kIsLayerTransparentAt(Window, Point);
}

static
BOOLEAN
W32kHitDescends(
    _In_ PW32K_WINDOW Window,
    _In_ POINT Point)
{
    return !(Window->Style & (WS_MINIMIZE | WS_DISABLED)) && W32kHitPointInRect(&Window->ClientRect, Point);
}

static
PW32K_WINDOW
W32kHitFirstChild(
    _In_ PW32K_WINDOW Parent,
    _In_opt_ PW32K_WINDOW After,
    _In_ POINT Point)
{
    PLIST_ENTRY Link = (After != NULL) ? After->SiblingLink.Flink : Parent->Children.Flink;
    PW32K_WINDOW Child;

    for (; Link != &Parent->Children; Link = Link->Flink)
    {
        Child = CONTAINING_RECORD(Link, W32K_WINDOW, SiblingLink);
        if (W32kIsPointInWindow(Child, Point))
            return Child;
    }
    return NULL;
}

static
PW32K_WINDOW
W32kHitDeepest(
    _In_ PW32K_WINDOW Window,
    _In_ POINT Point)
{
    PW32K_WINDOW Child;

    while (W32kHitDescends(Window, Point))
    {
        Child = W32kHitFirstChild(Window, NULL, Point);
        if (Child == NULL)
            break;
        Window = Child;
    }
    return Window;
}

/* Every window under the point, the deepest child first and each window after its children, in z-order */
static
ULONG
W32kHitWalk(
    _In_ PW32K_WINDOW Top,
    _In_ POINT Point,
    _Out_writes_opt_(Capacity) HWND *Handles,
    _In_ ULONG Capacity)
{
    PW32K_WINDOW Current = NULL;
    PW32K_WINDOW Next;
    ULONG Count = 0;

    ASSERT(W32kIsUserLocked());

    if (!(Top->Flags & W32K_WINDOW_DESKTOP) && !W32kIsPointInWindow(Top, Point))
        return 0;
    if ((Top->Flags & W32K_WINDOW_DESKTOP) || W32kHitDescends(Top, Point))
        Current = W32kHitFirstChild(Top, NULL, Point);
    if (Current != NULL)
        Current = W32kHitDeepest(Current, Point);
    while (Current != NULL && Current != Top)
    {
        if (Handles != NULL && Count < Capacity)
            Handles[Count] = W32kWindowHandle(Current);
        Count++;
        ASSERT(Current->Parent != NULL);
        Next = W32kHitFirstChild(Current->Parent, Current, Point);
        Current = (Next != NULL) ? W32kHitDeepest(Next, Point) : Current->Parent;
    }
    if (Handles != NULL && Count < Capacity)
        Handles[Count] = W32kWindowHandle(Top);
    return Count + 1;
}

static
HWND
W32kWindowFromPointWorker(
    _In_ PW32K_WINDOW Scope,
    _In_ POINT Point,
    _In_opt_ PW32K_WINDOW Below,
    _Out_ PLONG HitTest,
    _In_ BOOLEAN SendHitTest)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    W32K_THREAD_LOCK Lock;
    W32K_POOL_LOCK HandlesLock;
    PW32K_WINDOW Window;
    HWND *Handles;
    HWND Result = NULL;
    ULONG Count;
    ULONG Filled;
    ULONG Index;
    LRESULT Hit;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    *HitTest = HTNOWHERE;
    Count = W32kHitWalk(Scope, Point, NULL, 0);
    if (Count == 0)
        return NULL;
    Handles = ExAllocatePoolZero(PagedPool, Count * sizeof(HWND), W32K_TAG_HWND_LIST);
    if (Handles == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    Filled = W32kHitWalk(Scope, Point, Handles, Count);
    ASSERT(Filled == Count);
    W32kPushPoolLock(Handles, W32K_TAG_HWND_LIST, &HandlesLock);

    Index = 0;
    if (Below != NULL)
    {
        while (Index < Count && Handles[Index] != W32kWindowHandle(Below))
            Index++;
        Index++;
    }
    for (; Index < Count; Index++)
    {
        Window = W32kValidateWindow(Handles[Index]);
        if (!W32kWindowAlive(Window))
            continue;
        if (Window->Style & WS_DISABLED)
        {
            *HitTest = HTERROR;
            Result = Handles[Index];
            break;
        }
        /* Only a window of the calling thread is asked; any other window is hit in its client area */
        if (!SendHitTest || Window->Thread != W32Thread)
        {
            *HitTest = HTCLIENT;
            Result = Handles[Index];
            break;
        }
        W32kThreadLock(Window, &Lock);
        Hit = W32kSendMessage(Window, WM_NCHITTEST, 0, MAKELPARAM((WORD)Point.x, (WORD)Point.y), FALSE);
        W32kThreadUnlock(&Lock);
        if (Hit != HTTRANSPARENT)
        {
            *HitTest = (LONG)Hit;
            Result = Handles[Index];
            break;
        }
    }
    W32kPopAndFreePoolLock(&HandlesLock);
    return Result;
}

HWND
W32kWindowFromPointLocked(
    _In_ PW32K_WINDOW Scope,
    _In_ POINT Point,
    _Out_ PLONG HitTest,
    _In_ BOOLEAN SendHitTest)
{
    return W32kWindowFromPointWorker(Scope, Point, NULL, HitTest, SendHitTest);
}

/* The window under the point below Window, for a window that answered HTTRANSPARENT; NULL when Window is not under the point */
HWND
W32kWindowFromPointBelowLocked(
    _In_ PW32K_WINDOW Scope,
    _In_ POINT Point,
    _In_ PW32K_WINDOW Window,
    _Out_ PLONG HitTest)
{
    ASSERT(Window != NULL);
    return W32kWindowFromPointWorker(Scope, Point, Window, HitTest, TRUE);
}

static
PW32K_WINDOW
W32kCurrentDesktopWindow(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();

    if (W32Thread == NULL || W32Thread->Desktop == NULL || W32kFullDesktop(W32Thread->Desktop) == NULL)
        return NULL;
    return W32kGetDesktopWindow(W32Thread->Desktop);
}

static
HWND
W32kWindowFromPointService(
    _In_ LONG X,
    _In_ LONG Y)
{
    PW32K_WINDOW Desktop;
    POINT Point;
    HWND Result = NULL;
    LONG HitTest;
    ULONG Dpi;

    PAGED_CODE();

    Point.x = X;
    Point.y = Y;
    W32kEnterUserExclusive();
    Desktop = W32kCurrentDesktopWindow();
    Dpi = W32kCallerVirtualDpi();
    if (Dpi != 0)
        W32kDpiPointToPhysical(&Point, Dpi);
    if (Desktop != NULL && Point.x >= Desktop->WindowRect.left && Point.x < Desktop->WindowRect.right &&
        Point.y >= Desktop->WindowRect.top && Point.y < Desktop->WindowRect.bottom)
    {
        Result = W32kWindowFromPointLocked(Desktop, Point, &HitTest, TRUE);
    }
    W32kLeaveUser();
    return Result;
}

HWND
NTAPI
NtUserWindowFromPoint(
    _In_ LONG X,
    _In_ LONG Y)
{
    return W32kWindowFromPointService(X, Y);
}

HWND
NTAPI
NtUserWindowFromPhysicalPoint(
    _In_ LONG X,
    _In_ LONG Y)
{
    return W32kWindowFromPointService(X, Y);
}

static
BOOLEAN
W32kIsGroupBox(
    _In_ PW32K_WINDOW Window)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"Button");
    RTL_ATOM Atom;

    if (Window->Class == NULL || !(Window->Class->Flags & W32K_CLASS_BUILTIN))
        return FALSE;
    if ((Window->Style & BS_TYPEMASK) != BS_GROUPBOX)
        return FALSE;
    return NT_SUCCESS(W32kLookupClassAtom(&Name, &Atom)) && Atom == Window->Class->Atom;
}

HWND
W32kChildWindowFromPointLocked(
    _In_ PW32K_WINDOW Parent,
    _In_ POINT Point,
    _In_ UINT Flags,
    _In_ BOOLEAN Real)
{
    PW32K_WINDOW Behind = NULL;
    PW32K_WINDOW Child;
    PLIST_ENTRY Link;
    POINT Screen;
    RECT Client;

    ASSERT(W32kIsUserLocked());

    /* The point is in the client coordinates of the parent */
    Client.left = Client.top = 0;
    Client.right = Parent->ClientRect.right - Parent->ClientRect.left;
    Client.bottom = Parent->ClientRect.bottom - Parent->ClientRect.top;
    if (Parent->Flags & W32K_WINDOW_DESKTOP)
        Client = Parent->ClientRect;
    if (!W32kHitPointInRect(&Client, Point))
        return NULL;
    Screen = Point;
    W32kClientToScreenPoint(Parent, &Screen);

    for (Link = Parent->Children.Flink; Link != &Parent->Children; Link = Link->Flink)
    {
        Child = CONTAINING_RECORD(Link, W32K_WINDOW, SiblingLink);
        if (Child->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            continue;
        if (!W32kHitPointInRect(&Child->WindowRect, Screen))
            continue;
        if ((Flags & CWP_SKIPINVISIBLE) && !(Child->Style & WS_VISIBLE))
            continue;
        if ((Flags & CWP_SKIPDISABLED) && (Child->Style & WS_DISABLED))
            continue;
        if ((Flags & CWP_SKIPTRANSPARENT) && (Child->ExStyle & WS_EX_TRANSPARENT))
            continue;
        /* RealChildWindowFromPoint looks behind the inside of a group box, and names the last one when nothing is there */
        if (Real && W32kIsGroupBox(Child))
        {
            Behind = Child;
            continue;
        }
        return W32kWindowHandle(Child);
    }
    return W32kWindowHandle(Behind != NULL ? Behind : Parent);
}

HWND
NTAPI
NtUserChildWindowFromPointEx(
    _In_ HWND ParentHandle,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ UINT Flags)
{
    PW32K_WINDOW Parent;
    POINT Point;
    HWND Result = NULL;
    ULONG Dpi;

    PAGED_CODE();

    Point.x = X;
    Point.y = Y;
    W32kEnterUserShared();
    Parent = W32kValidateWindow(ParentHandle);
    if (Parent == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
    }
    else
    {
        Dpi = W32kCallerVirtualDpi();
        if (Dpi != 0)
            W32kDpiConvertClientPoint(Parent, &Point, Dpi, FALSE);
        Result = W32kChildWindowFromPointLocked(Parent, Point, Flags, FALSE);
    }
    W32kLeaveUser();
    return Result;
}

HWND
NTAPI
NtUserRealChildWindowFromPoint(
    _In_ HWND ParentHandle,
    _In_ LONG X,
    _In_ LONG Y)
{
    PW32K_WINDOW Parent;
    POINT Point;
    HWND Result = NULL;
    ULONG Dpi;

    PAGED_CODE();

    Point.x = X;
    Point.y = Y;
    W32kEnterUserShared();
    Parent = W32kValidateWindow(ParentHandle);
    if (Parent == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
    }
    else
    {
        Dpi = W32kCallerVirtualDpi();
        if (Dpi != 0)
            W32kDpiConvertClientPoint(Parent, &Point, Dpi, FALSE);
        Result = W32kChildWindowFromPointLocked(Parent, Point, CWP_SKIPINVISIBLE, TRUE);
    }
    W32kLeaveUser();
    return Result;
}

/* FIXME: the arguments are not measured: the window, a point in screen coordinates and a topmost flag stand in for the first four */
BOOL
APIENTRY
NtUserCompositionInputSinkLuidFromPoint(
    _In_ HWND Handle,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ DWORD Topmost,
    _Out_ PLUID UserLuid)
{
    PW32K_WINDOW Window;
    POINT Point;
    LUID Luid;
    BOOLEAN Found;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    Point.x = X;
    Point.y = Y;
    W32kScreenToClientPoint(Window, &Point);
    W32kLeaveUser();

    Found = W32kDCompositionInputSinkLuidFromPoint(Handle, Topmost != 0, Point.x, Point.y, &Luid);
    if (!Found)
    {
        W32kSetLastError(ERROR_NOT_FOUND);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForWrite(UserLuid, sizeof(*UserLuid), sizeof(ULONG));
        *UserLuid = Luid;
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

static
BOOL
W32kNoInputTransform(
    _In_opt_ HWND Handle)
{
    PW32K_WINDOW Window = NULL;

    if (Handle != NULL)
    {
        W32kEnterUserShared();
        Window = W32kValidateWindow(Handle);
        W32kLeaveUser();
        if (Window == NULL)
        {
            W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
            return FALSE;
        }
    }
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: points moved between the coordinate spaces of input transforms; there are none, so nothing is moved */
BOOL
APIENTRY
NtUserTransformPoint(
    _In_opt_ HWND Handle,
    _Inout_ PPOINT Point,
    _In_ DWORD From,
    _In_ DWORD To)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Point);
    UNREFERENCED_PARAMETER(From);
    UNREFERENCED_PARAMETER(To);
    return W32kNoInputTransform(Handle);
}

/* TODO: rectangles moved between the coordinate spaces of input transforms; there are none, so nothing is moved */
BOOL
APIENTRY
NtUserTransformRect(
    _In_opt_ HWND Handle,
    _Inout_ PRECT Rect,
    _In_ DWORD From,
    _In_ DWORD To)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Rect);
    UNREFERENCED_PARAMETER(From);
    UNREFERENCED_PARAMETER(To);
    return W32kNoInputTransform(Handle);
}

/* TODO: the mapping of a monitor into the uniform coordinate space; there is no uniform space */
BOOL
APIENTRY
NtUserGetUniformSpaceMapping(
    _In_opt_ HMONITOR Monitor,
    _Out_opt_ PVOID Mapping)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Monitor);
    UNREFERENCED_PARAMETER(Mapping);
    return W32kNoInputTransform(NULL);
}

/* TODO: the himetric scale of the monitor under a pixel; the scale is not computed */
BOOL
APIENTRY
NtUserGetHimetricScaleFactorFromPixelLocation(
    _In_ LONG X,
    _In_ LONG Y,
    _In_opt_ HWND Handle,
    _Out_opt_ PVOID ScaleX,
    _Out_opt_ PVOID ScaleY)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(X);
    UNREFERENCED_PARAMETER(Y);
    UNREFERENCED_PARAMETER(ScaleX);
    UNREFERENCED_PARAMETER(ScaleY);
    return W32kNoInputTransform(Handle);
}

/* TODO: the view instance of the input sink under a point; sinks carry no view instance */
BOOL
APIENTRY
NtUserCompositionInputSinkViewInstanceIdFromPoint(
    _In_ PPOINT Point,
    _Out_opt_ PULONGLONG ViewInstanceId)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Point);
    UNREFERENCED_PARAMETER(ViewInstanceId);
    W32kSetLastError(ERROR_NOT_FOUND);
    return FALSE;
}
