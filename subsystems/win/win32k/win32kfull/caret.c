/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The caret of the input queues
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "gdi/gdip.h"

#define W32K_CARET_GRAY ((HANDLE)(ULONG_PTR)1)

static
PW32K_INPUT_QUEUE
W32kCallerInput(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32Thread == NULL)
        return NULL;
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }
    return W32kThreadQueue(W32Thread)->Input;
}

static
VOID
W32kDrawCaret(
    _In_ PW32K_WINDOW Window,
    _In_ const RECT *Rect,
    _In_opt_ HANDLE Bitmap)
{
    PW32K_GDI_OBJECT Gray;
    HGDIOBJ Previous;
    HDC MemoryDc;
    HDC Dc;
    LONG Width = Rect->right - Rect->left;
    LONG Height = Rect->bottom - Rect->top;

    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kWindowAlive(Window) || Width <= 0 || Height <= 0)
        return;
    Dc = W32kGetDcEx(Window, NULL, W32K_DCX_USESTYLE);
    if (Dc == NULL)
        return;

    if (Bitmap == NULL)
    {
        NtGdiPatBlt(Dc, Rect->left, Rect->top, Width, Height, DSTINVERT);
    }
    else if (Bitmap == W32K_CARET_GRAY)
    {
        Gray = W32kGetStockGdiObject(GRAY_BRUSH);
        Previous = (Gray != NULL) ? NtGdiSelectBrush(Dc, Gray->Handle) : NULL;
        if (Previous != NULL)
        {
            NtGdiPatBlt(Dc, Rect->left, Rect->top, Width, Height, PATINVERT);
            NtGdiSelectBrush(Dc, Previous);
        }
        if (Gray != NULL)
            W32kDereferenceGdiObject(Gray);
    }
    else
    {
        MemoryDc = NtGdiCreateCompatibleDC(Dc);
        Previous = (MemoryDc != NULL) ? NtGdiSelectBitmap(MemoryDc, Bitmap) : NULL;
        if (Previous != NULL)
        {
            NtGdiBitBlt(Dc, Rect->left, Rect->top, Width, Height, MemoryDc, 0, 0, SRCINVERT, CLR_INVALID, 0);
            NtGdiSelectBitmap(MemoryDc, Previous);
        }
        if (MemoryDc != NULL)
            NtGdiDeleteObjectApp(MemoryDc);
    }
    W32kReleaseDc(Dc, FALSE);
}

VOID
W32kResetQueueCaret(
    _Inout_ PW32K_INPUT_QUEUE Input)
{
    PW32K_WINDOW Window = (PW32K_WINDOW)Input->Caret.Window;

    ASSERT(W32kIsUserLockedExclusive());

    /* A caret destroyed while its window paints is not shown again by EndPaint */
    if (Window != NULL)
        Window->Flags &= ~W32K_WINDOW_PAINT_HID_CARET;
    W32kSetQueueWindow(&Input->Caret.Window, NULL);
    Input->Caret.Bitmap = NULL;
    RtlZeroMemory(&Input->Caret.Rect, sizeof(Input->Caret.Rect));
    Input->Caret.Hide = 1;
    Input->Caret.On = FALSE;
}

VOID
W32kMoveQueueCaret(
    _Inout_ PW32K_INPUT_QUEUE From,
    _Inout_ PW32K_INPUT_QUEUE To)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(From != To);

    W32kSetQueueWindow(&To->Caret.Window, From->Caret.Window);
    To->Caret.Bitmap = From->Caret.Bitmap;
    To->Caret.Rect = From->Caret.Rect;
    To->Caret.Hide = From->Caret.Hide;
    To->Caret.On = From->Caret.On;
    W32kResetQueueCaret(From);
}

static
VOID
W32kNotifyCaret(
    _In_ DWORD Event,
    _In_ PW32K_WINDOW Window)
{
    W32K_THREAD_LOCK Lock;

    ASSERT(W32kIsUserLockedExclusive());

    W32kThreadLock(Window, &Lock);
    W32kNotifyWinEvent(Event, Window, OBJID_CARET, CHILDID_SELF);
    W32kThreadUnlock(&Lock);
}

VOID
W32kRemoveCaret(
    _Inout_ PW32K_INPUT_QUEUE Input)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window = (PW32K_WINDOW)Input->Caret.Window;
    BOOLEAN Shown = Input->Caret.Hide == 0;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window == NULL)
        return;
    W32kThreadLock(Window, &Lock);
    if (Input->Caret.Hide == 0)
    {
        if (W32kWindowAlive(Window) && Window->Thread == W32kGetCurrentThread())
            W32kKillSystemTimer(W32kWindowHandle(Window), W32K_SYSTEM_TIMER_CARET);
        if (Input->Caret.On)
            W32kDrawCaret(Window, &Input->Caret.Rect, Input->Caret.Bitmap);
    }
    W32kResetQueueCaret(Input);
    if (Shown && W32kWindowAlive(Window))
        W32kNotifyWinEvent(EVENT_OBJECT_HIDE, Window, OBJID_CARET, CHILDID_SELF);
    if (W32kWindowAlive(Window))
        W32kNotifyWinEvent(EVENT_OBJECT_DESTROY, Window, OBJID_CARET, CHILDID_SELF);
    W32kThreadUnlock(&Lock);
}

static
PW32K_INPUT_QUEUE
W32kOwnedCaret(
    _In_opt_ HWND Handle)
{
    PW32K_INPUT_QUEUE Input = W32kCallerInput();
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLockedExclusive());

    if (Input == NULL)
        return NULL;
    Window = (PW32K_WINDOW)Input->Caret.Window;
    if (Handle != NULL)
    {
        if (W32kValidateWindow(Handle) == NULL)
        {
            W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
            return NULL;
        }
        if (Window == NULL || W32kWindowHandle(Window) != Handle)
        {
            W32kSetLastError(ERROR_ACCESS_DENIED);
            return NULL;
        }
    }
    if (Window == NULL || Window->Thread != W32kGetCurrentThread())
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    return Input;
}

static
VOID
W32kStartCaretBlink(
    _In_ PW32K_INPUT_QUEUE Input)
{
    PW32K_WINDOW Window = (PW32K_WINDOW)Input->Caret.Window;
    UINT Time = W32kGetCaretBlinkTime();

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window != NULL);

    if (Time != INFINITE)
        W32kSetSystemTimer(W32kWindowHandle(Window), W32K_SYSTEM_TIMER_CARET, Time);
}

VOID
W32kToggleCaret(
    _In_ PW32K_WINDOW Window)
{
    PW32K_INPUT_QUEUE Input = W32kWindowInput(Window);

    ASSERT(W32kIsUserLockedExclusive());

    if (Input == NULL || (PW32K_WINDOW)Input->Caret.Window != Window || Input->Caret.Hide != 0)
    {
        W32kKillSystemTimer(W32kWindowHandle(Window), W32K_SYSTEM_TIMER_CARET);
        return;
    }
    Input->Caret.On = !Input->Caret.On;
    W32kDrawCaret(Window, &Input->Caret.Rect, Input->Caret.Bitmap);
}

BOOL
NTAPI
NtUserCreateCaret(
    _In_ HWND Handle,
    _In_opt_ HBITMAP Bitmap,
    _In_ INT Width,
    _In_ INT Height)
{
    W32K_THREAD_LOCK Lock;
    PW32K_INPUT_QUEUE Input;
    PW32K_WINDOW Window;
    PW32K_BITMAP Object;
    RECT Rect = { 0, 0, 0, 0 };

    PAGED_CODE();

    if (Handle == NULL)
        return FALSE;

    W32kEnterUserExclusive();
    Input = W32kCallerInput();
    if (Input == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (W32kWindowInput(Window) != Input)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    if (Bitmap != NULL && Bitmap != W32K_CARET_GRAY)
    {
        Object = W32kReferenceBitmap(Bitmap);
        if (Object == NULL)
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_INVALID_HANDLE);
            return FALSE;
        }
        Width = Object->Info.bmWidth;
        Height = Object->Info.bmHeight;
        W32kDereferenceGdiObject(Object);
    }
    else
    {
        if (Width == 0)
            Width = W32kGetSystemMetric(SM_CXBORDER);
        if (Height == 0)
            Height = W32kGetSystemMetric(SM_CYBORDER);
    }

    if ((PW32K_WINDOW)Input->Caret.Window == Window)
        Rect = Input->Caret.Rect;
    W32kThreadLock(Window, &Lock);
    W32kRemoveCaret(Input);
    if (!W32kWindowAlive(Window) || W32kWindowInput(Window) != Input)
    {
        W32kThreadUnlock(&Lock);
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    W32kSetQueueWindow(&Input->Caret.Window, Window);
    Input->Caret.Bitmap = Bitmap;
    Input->Caret.Rect.left = Rect.left;
    Input->Caret.Rect.top = Rect.top;
    Input->Caret.Rect.right = Rect.left + Width;
    Input->Caret.Rect.bottom = Rect.top + Height;
    Input->Caret.Hide = 1;
    Input->Caret.On = FALSE;
    W32kNotifyWinEvent(EVENT_OBJECT_CREATE, Window, OBJID_CARET, CHILDID_SELF);
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserDestroyCaret(VOID)
{
    PW32K_INPUT_QUEUE Input;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Input = W32kOwnedCaret(NULL);
    if (Input == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    W32kRemoveCaret(Input);
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserSetCaretPos(
    _In_ INT X,
    _In_ INT Y)
{
    W32K_THREAD_LOCK Lock;
    PW32K_INPUT_QUEUE Input;
    PW32K_WINDOW Window;
    PRECT Rect;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Input = W32kOwnedCaret(NULL);
    if (Input == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    Window = (PW32K_WINDOW)Input->Caret.Window;
    Rect = &Input->Caret.Rect;
    if (X == Rect->left && Y == Rect->top)
    {
        W32kLeaveUser();
        return TRUE;
    }
    if (Input->Caret.Hide == 0 && Input->Caret.On)
        W32kDrawCaret(Window, Rect, Input->Caret.Bitmap);
    Rect->right += X - Rect->left;
    Rect->bottom += Y - Rect->top;
    Rect->left = X;
    Rect->top = Y;
    if (Input->Caret.Hide == 0)
    {
        Input->Caret.On = TRUE;
        W32kDrawCaret(Window, Rect, Input->Caret.Bitmap);
        W32kStartCaretBlink(Input);
    }
    W32kThreadLock(Window, &Lock);
    W32kNotifyWinEvent(EVENT_OBJECT_LOCATIONCHANGE, Window, OBJID_CARET, CHILDID_SELF);
    if (W32kWindowAlive(Window) && (PW32K_WINDOW)Input->Caret.Window == Window && Input->Caret.Hide == 0)
        W32kNotifyWinEvent(EVENT_OBJECT_SHOW, Window, OBJID_CARET, CHILDID_SELF);
    W32kThreadUnlock(&Lock);
    /* TODO: move the IME composition window with the caret */
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserGetCaretPos(
    _Out_ LPPOINT UserPoint)
{
    PW32K_INPUT_QUEUE Input;
    NTSTATUS Status = STATUS_SUCCESS;
    POINT Point = { 0, 0 };

    PAGED_CODE();

    W32kEnterUserExclusive();
    Input = W32kCallerInput();
    if (Input != NULL)
    {
        Point.x = Input->Caret.Rect.left;
        Point.y = Input->Caret.Rect.top;
    }
    W32kLeaveUser();
    if (Input == NULL)
        return FALSE;

    _SEH2_TRY
    {
        ProbeForWrite(UserPoint, sizeof(*UserPoint), sizeof(ULONG));
        *UserPoint = Point;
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

/* Returns whether the caret was hidden before and is seen now */
static
BOOLEAN
W32kShowQueueCaret(
    _Inout_ PW32K_INPUT_QUEUE Input)
{
    PW32K_WINDOW Window = (PW32K_WINDOW)Input->Caret.Window;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window != NULL);
    ASSERT(Input->Caret.Hide >= 0);

    if (Input->Caret.Hide == 0)
        return FALSE;
    Input->Caret.Hide--;
    if (Input->Caret.Hide != 0)
        return FALSE;
    Input->Caret.On = TRUE;
    W32kDrawCaret(Window, &Input->Caret.Rect, Input->Caret.Bitmap);
    W32kStartCaretBlink(Input);
    return TRUE;
}

/* Returns whether the caret was seen before and is hidden now */
static
BOOLEAN
W32kHideQueueCaret(
    _Inout_ PW32K_INPUT_QUEUE Input)
{
    PW32K_WINDOW Window = (PW32K_WINDOW)Input->Caret.Window;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window != NULL);
    ASSERT(Input->Caret.Hide >= 0);

    Input->Caret.Hide++;
    if (Input->Caret.Hide == 1)
    {
        if (Input->Caret.On)
            W32kDrawCaret(Window, &Input->Caret.Rect, Input->Caret.Bitmap);
        W32kKillSystemTimer(W32kWindowHandle(Window), W32K_SYSTEM_TIMER_CARET);
    }
    Input->Caret.On = FALSE;
    return Input->Caret.Hide == 1;
}

static
PW32K_INPUT_QUEUE
W32kWindowCaretInput(
    _In_ PW32K_WINDOW Window)
{
    PW32K_INPUT_QUEUE Input = W32kWindowInput(Window);

    ASSERT(W32kIsUserLockedExclusive());

    if (Input == NULL || (PW32K_WINDOW)Input->Caret.Window != Window || Window->Thread != W32kGetCurrentThread())
        return NULL;
    return Input;
}

VOID
W32kShowWindowCaret(
    _In_ PW32K_WINDOW Window)
{
    PW32K_INPUT_QUEUE Input = W32kWindowCaretInput(Window);

    if (Input != NULL && W32kShowQueueCaret(Input))
        W32kNotifyCaret(EVENT_OBJECT_SHOW, Window);
}

BOOLEAN
W32kHideWindowCaret(
    _In_ PW32K_WINDOW Window)
{
    PW32K_INPUT_QUEUE Input = W32kWindowCaretInput(Window);

    if (Input == NULL)
        return FALSE;
    if (W32kHideQueueCaret(Input))
        W32kNotifyCaret(EVENT_OBJECT_HIDE, Window);
    return TRUE;
}

BOOLEAN
W32kShowCaretLocked(
    _In_opt_ HWND Handle,
    _In_ BOOLEAN Show)
{
    PW32K_INPUT_QUEUE Input;
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLockedExclusive());

    Input = W32kOwnedCaret(Handle);
    if (Input == NULL)
        return FALSE;
    Window = (PW32K_WINDOW)Input->Caret.Window;
    if (Show ? W32kShowQueueCaret(Input) : W32kHideQueueCaret(Input))
        W32kNotifyCaret(Show ? EVENT_OBJECT_SHOW : EVENT_OBJECT_HIDE, Window);
    return TRUE;
}

BOOL
NTAPI
NtUserShowCaret(
    _In_opt_ HWND Handle)
{
    BOOLEAN Done;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Done = W32kShowCaretLocked(Handle, TRUE);
    W32kLeaveUser();
    return Done;
}

BOOL
NTAPI
NtUserHideCaret(
    _In_opt_ HWND Handle)
{
    BOOLEAN Done;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Done = W32kShowCaretLocked(Handle, FALSE);
    W32kLeaveUser();
    return Done;
}

UINT
NTAPI
NtUserGetCaretBlinkTime(VOID)
{
    UINT Time;

    PAGED_CODE();

    W32kEnterUserShared();
    Time = W32kGetCaretBlinkTime();
    W32kLeaveUser();
    return Time;
}

BOOL
NTAPI
NtUserSetCaretBlinkTime(
    _In_ UINT Time)
{
    PW32K_INPUT_QUEUE Input;

    PAGED_CODE();

    W32kEnterUserExclusive();
    /* FIXME: the last error of a refused caller stands in until measured */
    if (!W32kHasWindowStationAccess(WINSTA_WRITEATTRIBUTES))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kSetCaretBlinkTime(Time);
    Input = W32kCallerInput();
    if (Input != NULL && Input->Caret.Window != NULL && Input->Caret.Hide == 0 &&
        ((PW32K_WINDOW)Input->Caret.Window)->Thread == W32kGetCurrentThread())
    {
        if (Time == INFINITE)
            W32kKillSystemTimer(W32kWindowHandle((PW32K_WINDOW)Input->Caret.Window), W32K_SYSTEM_TIMER_CARET);
        else
            W32kStartCaretBlink(Input);
    }
    W32kLeaveUser();
    return TRUE;
}
