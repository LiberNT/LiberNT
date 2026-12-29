/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Mouse input: pointer moves and buttons sent with SendInput or SetCursorPos, and the mouse messages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include <stdlib.h>

#define W32K_NC_MESSAGE_DELTA (WM_LBUTTONDOWN - WM_NCLBUTTONDOWN)

static
BOOLEAN
W32kPointInRect(
    _In_ const RECT *Rect,
    _In_ POINT Point)
{
    return Point.x >= Rect->left && Point.x < Rect->right && Point.y >= Rect->top && Point.y < Rect->bottom;
}

static
PW32K_WINDOW
W32kFirstChildAt(
    _In_ PW32K_WINDOW Parent,
    _In_ POINT Point)
{
    PW32K_WINDOW Child;
    PLIST_ENTRY Link;

    for (Link = Parent->Children.Flink; Link != &Parent->Children; Link = Link->Flink)
    {
        Child = CONTAINING_RECORD(Link, W32K_WINDOW, SiblingLink);
        if (W32kIsPointInWindow(Child, Point))
            return Child;
    }
    return NULL;
}

static
PW32K_WINDOW
W32kWindowFromScreenPoint(
    _In_opt_ PW32K_DESKTOP Desktop,
    _In_ POINT Point)
{
    PW32K_WINDOW DesktopWindow = (Desktop != NULL) ? W32kGetDesktopWindow(Desktop) : NULL;
    PW32K_WINDOW Window;
    PW32K_WINDOW Child;

    ASSERT(W32kIsUserLocked());

    if (DesktopWindow == NULL)
        return NULL;
    Window = W32kFirstChildAt(DesktopWindow, Point);
    if (Window == NULL)
        return DesktopWindow;
    while (!(Window->Style & (WS_DISABLED | WS_MINIMIZE)) && W32kPointInRect(&Window->ClientRect, Point))
    {
        Child = W32kFirstChildAt(Window, Point);
        if (Child == NULL)
            break;
        Window = Child;
    }
    return Window;
}

static
PW32K_WINDOW
W32kMouseTarget(
    _In_opt_ PW32K_DESKTOP Desktop,
    _In_ POINT Point)
{
    PW32K_INPUT_QUEUE Foreground = W32kGetForegroundInputQueue();
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());

    if (Foreground != NULL && Foreground->Capture != NULL)
        return (PW32K_WINDOW)Foreground->Capture;
    Window = W32kWindowFromScreenPoint(Desktop, Point);
    if (Window == NULL || Window->Thread == NULL || (Window->Flags & W32K_WINDOW_DESKTOP))
        return NULL;
    return Window;
}

static
WORD
W32kMouseKeyFlags(VOID)
{
    BOOLEAN Swapped = W32kGetSystemMetric(SM_SWAPBUTTON) != 0;
    WORD Flags = 0;

    /* The asynchronous state keeps the physical buttons, the messages carry the logical ones */
    if (W32kIsAsyncKeyDown(VK_LBUTTON))
        Flags |= Swapped ? MK_RBUTTON : MK_LBUTTON;
    if (W32kIsAsyncKeyDown(VK_RBUTTON))
        Flags |= Swapped ? MK_LBUTTON : MK_RBUTTON;
    if (W32kIsAsyncKeyDown(VK_SHIFT))
        Flags |= MK_SHIFT;
    if (W32kIsAsyncKeyDown(VK_CONTROL))
        Flags |= MK_CONTROL;
    if (W32kIsAsyncKeyDown(VK_MBUTTON))
        Flags |= MK_MBUTTON;
    if (W32kIsAsyncKeyDown(VK_XBUTTON1))
        Flags |= MK_XBUTTON1;
    if (W32kIsAsyncKeyDown(VK_XBUTTON2))
        Flags |= MK_XBUTTON2;
    return Flags;
}

/* The last 64 cursor positions of mouse moves, newest at W32kCursorHistoryLatest, as GetMouseMovePointsEx reads them */
typedef struct _W32K_CURSOR_HISTORY_SESSION
{
    MOUSEMOVEPOINT W32kCursorHistory[64];
    ULONG W32kCursorHistoryLatest;
} W32K_CURSOR_HISTORY_SESSION;

W32K_DEFINE_SESSION_PART(W32kCursorHistorySession, W32K_CURSOR_HISTORY_SESSION, NULL);

#define W32kCursorHistorySessionOf() W32K_FULL_SESSION(W32kCursorHistorySession, W32K_CURSOR_HISTORY_SESSION)
#define W32kCursorHistory (W32kCursorHistorySessionOf()->W32kCursorHistory)
#define W32kCursorHistoryLatest (W32kCursorHistorySessionOf()->W32kCursorHistoryLatest)

static
VOID
W32kPrependCursorHistory(
    _In_ POINT Point,
    _In_ DWORD Time,
    _In_ ULONG_PTR ExtraInfo)
{
    PMOUSEMOVEPOINT Entry;

    ASSERT(W32kIsUserLockedExclusive());

    W32kCursorHistoryLatest--;
    Entry = &W32kCursorHistory[W32kCursorHistoryLatest % RTL_NUMBER_OF(W32kCursorHistory)];
    Entry->x = Point.x;
    Entry->y = Point.y;
    Entry->time = Time;
    Entry->dwExtraInfo = ExtraInfo;
}

static
VOID
W32kPostMouseMove(
    _In_opt_ PW32K_DESKTOP Desktop,
    _In_ POINT Point,
    _In_ DWORD Time,
    _In_ ULONG_PTR ExtraInfo,
    _In_ BOOLEAN Coalesce,
    _In_ const INPUT_MESSAGE_SOURCE *Source)
{
    PW32K_WINDOW Target;
    PW32K_INPUT_MESSAGE Last;
    PW32K_INPUT_QUEUE Input;

    ASSERT(W32kIsUserLockedExclusive());

    W32kPrependCursorHistory(Point, Time, ExtraInfo);
    Target = W32kMouseTarget(Desktop, Point);
    if (Target == NULL)
        return;
    Input = W32kWindowInput(Target);
    if (Input == NULL)
        return;
    W32kSetPointerQueue(Input);
    W32kRefreshScreenPointer(FALSE);
    if (Source->originId == IMO_INJECTED && !W32kInjectedInputAllowed(Target))
        return;
    if (Coalesce && !IsListEmpty(&Input->Messages))
    {
        Last = CONTAINING_RECORD(Input->Messages.Blink, W32K_INPUT_MESSAGE, Link);
        if (Last->WakeBit == QS_MOUSEMOVE && !Last->Translated && !Last->Busy && !Last->Dead &&
            Last->Thread == Target->Thread)
        {
            ASSERT(Last->Message.message == WM_MOUSEMOVE);
            Last->Message.hwnd = W32kWindowHandle(Target);
            Last->Message.wParam = W32kMouseKeyFlags();
            Last->Message.time = Time;
            Last->Message.pt = Point;
            Last->ExtraInfo = (LPARAM)ExtraInfo;
            Last->Source = *Source;
            return;
        }
    }
    W32kPostInputMessage(Target, WM_MOUSEMOVE, W32kMouseKeyFlags(), 0, Time, Point, ExtraInfo, 0, QS_MOUSEMOVE, Source);
}

static
VOID
W32kMouseButton(
    _In_opt_ PW32K_DESKTOP Desktop,
    _In_ BOOLEAN NoLegacy,
    _In_ UCHAR Vk,
    _In_ BOOLEAN Down,
    _In_ UINT Message,
    _In_ WORD XButton,
    _In_ DWORD Time,
    _In_ ULONG_PTR ExtraInfo,
    _In_ const INPUT_MESSAGE_SOURCE *Source)
{
    PW32K_WINDOW Target;
    POINT Point;

    ASSERT(W32kIsUserLockedExclusive());

    W32kUpdateAsyncKeyState(Vk, 0, Down);
    if (NoLegacy)
        return;
    W32kGetCursorPosition(&Point);
    Target = W32kMouseTarget(Desktop, Point);
    if (Target != NULL)
        W32kPostInputMessage(Target, Message, MAKEWPARAM(W32kMouseKeyFlags(), XButton), 0, Time, Point, ExtraInfo, 0,
                             QS_MOUSEBUTTON, Source);
}

static
VOID
W32kMouseWheel(
    _In_opt_ PW32K_DESKTOP Desktop,
    _In_ BOOLEAN NoLegacy,
    _In_ UINT Message,
    _In_ SHORT Delta,
    _In_ DWORD Time,
    _In_ ULONG_PTR ExtraInfo,
    _In_ const INPUT_MESSAGE_SOURCE *Source)
{
    PW32K_WINDOW Target;
    POINT Point;

    ASSERT(W32kIsUserLockedExclusive());

    if (NoLegacy)
        return;
    W32kGetCursorPosition(&Point);
    Target = W32kMouseTarget(Desktop, Point);
    if (Target != NULL)
        W32kPostInputMessage(Target, Message, MAKEWPARAM(W32kMouseKeyFlags(), (WORD)Delta),
                             MAKELPARAM((WORD)Point.x, (WORD)Point.y), Time, Point, ExtraInfo, 0, QS_MOUSEBUTTON, Source);
}

static
BOOLEAN
W32kMouseHookBlocks(
    _In_ UINT Message,
    _In_opt_ const POINT *Point,
    _In_ DWORD Data,
    _In_ DWORD Time,
    _In_ ULONG_PTR ExtraInfo,
    _In_ BOOLEAN Injected)
{
    MSLLHOOKSTRUCT Info;

    ASSERT(W32kIsUserLockedExclusive());

    if (Point != NULL)
        Info.pt = *Point;
    else
        W32kGetCursorPosition(&Info.pt);
    Info.mouseData = Data;
    /* TODO: LLMHF_LOWER_IL_INJECTED for input from a process of a lower integrity level */
    Info.flags = Injected ? LLMHF_INJECTED : 0;
    Info.time = Time;
    Info.dwExtraInfo = ExtraInfo;
    return W32kCallLowLevelHook(WH_MOUSE_LL, Message, &Info, sizeof(Info)) != 0;
}

static
VOID
W32kRawMouseFromInput(
    _In_ const MOUSEINPUT *Mouse,
    _Out_ PRAWMOUSE Raw)
{
    DWORD Flags = Mouse->dwFlags;
    WORD XButton = (WORD)Mouse->mouseData;

    RtlZeroMemory(Raw, sizeof(*Raw));
    if (Flags & MOUSEEVENTF_ABSOLUTE)
        Raw->usFlags |= MOUSE_MOVE_ABSOLUTE;
    if (Flags & MOUSEEVENTF_VIRTUALDESK)
        Raw->usFlags |= MOUSE_VIRTUAL_DESKTOP;
    if (Flags & MOUSEEVENTF_MOVE)
    {
        Raw->lLastX = Mouse->dx;
        Raw->lLastY = Mouse->dy;
    }
    if (Flags & MOUSEEVENTF_LEFTDOWN)
        Raw->usButtonFlags |= RI_MOUSE_LEFT_BUTTON_DOWN;
    if (Flags & MOUSEEVENTF_LEFTUP)
        Raw->usButtonFlags |= RI_MOUSE_LEFT_BUTTON_UP;
    if (Flags & MOUSEEVENTF_RIGHTDOWN)
        Raw->usButtonFlags |= RI_MOUSE_RIGHT_BUTTON_DOWN;
    if (Flags & MOUSEEVENTF_RIGHTUP)
        Raw->usButtonFlags |= RI_MOUSE_RIGHT_BUTTON_UP;
    if (Flags & MOUSEEVENTF_MIDDLEDOWN)
        Raw->usButtonFlags |= RI_MOUSE_MIDDLE_BUTTON_DOWN;
    if (Flags & MOUSEEVENTF_MIDDLEUP)
        Raw->usButtonFlags |= RI_MOUSE_MIDDLE_BUTTON_UP;
    if ((Flags & MOUSEEVENTF_XDOWN) && XButton == XBUTTON1)
        Raw->usButtonFlags |= RI_MOUSE_BUTTON_4_DOWN;
    if ((Flags & MOUSEEVENTF_XUP) && XButton == XBUTTON1)
        Raw->usButtonFlags |= RI_MOUSE_BUTTON_4_UP;
    if ((Flags & MOUSEEVENTF_XDOWN) && XButton == XBUTTON2)
        Raw->usButtonFlags |= RI_MOUSE_BUTTON_5_DOWN;
    if ((Flags & MOUSEEVENTF_XUP) && XButton == XBUTTON2)
        Raw->usButtonFlags |= RI_MOUSE_BUTTON_5_UP;
    if (Flags & MOUSEEVENTF_WHEEL)
    {
        Raw->usButtonFlags |= RI_MOUSE_WHEEL;
        Raw->usButtonData = (USHORT)Mouse->mouseData;
    }
    else if (Flags & MOUSEEVENTF_HWHEEL)
    {
        Raw->usButtonFlags |= RI_MOUSE_HWHEEL;
        Raw->usButtonData = (USHORT)Mouse->mouseData;
    }
    Raw->ulExtraInformation = (ULONG)Mouse->dwExtraInfo;
}

VOID
W32kMouseEvent(
    _In_ const MOUSEINPUT *Mouse,
    _In_opt_ HANDLE Device,
    _In_opt_ const RAWMOUSE *Raw)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_DESKTOP Desktop = (Device != NULL || W32Thread == NULL) ? W32kGetInputDesktop() : W32Thread->Desktop;
    DWORD Flags = Mouse->dwFlags;
    DWORD Time = Mouse->time ? Mouse->time : W32kGetTickCount();
    WORD XButton = (WORD)Mouse->mouseData;
    BOOLEAN Injected = (Device == NULL);
    INPUT_MESSAGE_SOURCE Source = { IMDT_MOUSE, Injected ? IMO_INJECTED : IMO_HARDWARE };
    BOOLEAN NoLegacy;
    BOOLEAN Swapped;
    UINT LeftDown;
    UINT LeftUp;
    UINT RightDown;
    UINT RightUp;
    RAWMOUSE Converted;
    LONG Width;
    LONG Height;
    POINT Point;
    POINT Origin;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32kInputBlocked(Injected))
        return;
    if (Raw == NULL)
    {
        W32kRawMouseFromInput(Mouse, &Converted);
        Raw = &Converted;
    }
    NoLegacy = W32kDeliverRawInput(RIM_TYPEMOUSE, Device, Raw, sizeof(*Raw), Time);

    W32kUpdateLastInputTime();
    /* FIXME: injected mouse input ends the cursor suppression as device input does until measured */
    W32kMouseInputShowsCursor();
    W32kRefreshScreenPointer(FALSE);
    /* SwapMouseButton: the physical left button sends the right button messages and the other way round */
    Swapped = W32kGetSystemMetric(SM_SWAPBUTTON) != 0;
    LeftDown = Swapped ? WM_RBUTTONDOWN : WM_LBUTTONDOWN;
    LeftUp = Swapped ? WM_RBUTTONUP : WM_LBUTTONUP;
    RightDown = Swapped ? WM_LBUTTONDOWN : WM_RBUTTONDOWN;
    RightUp = Swapped ? WM_LBUTTONUP : WM_RBUTTONUP;
    if (Flags & MOUSEEVENTF_MOVE)
    {
        W32kGetCursorPosition(&Point);
        if (Flags & MOUSEEVENTF_ABSOLUTE)
        {
            if (Flags & MOUSEEVENTF_VIRTUALDESK)
            {
                Origin.x = W32kGetSystemMetric(SM_XVIRTUALSCREEN);
                Origin.y = W32kGetSystemMetric(SM_YVIRTUALSCREEN);
                Width = W32kGetSystemMetric(SM_CXVIRTUALSCREEN);
                Height = W32kGetSystemMetric(SM_CYVIRTUALSCREEN);
            }
            else
            {
                Origin.x = 0;
                Origin.y = 0;
                Width = W32kGetSystemMetric(SM_CXSCREEN);
                Height = W32kGetSystemMetric(SM_CYSCREEN);
            }
            Point.x = Origin.x + (LONG)(((LONGLONG)Mouse->dx * Width) / 65536);
            Point.y = Origin.y + (LONG)(((LONGLONG)Mouse->dy * Height) / 65536);
        }
        else
        {
            /* FIXME: relative motion moves the pointer by the raw counts, without the pointer speed and acceleration */
            Point.x += Mouse->dx;
            Point.y += Mouse->dy;
        }
        W32kClampCursorPosition(&Point);
        if (!W32kMouseHookBlocks(WM_MOUSEMOVE, &Point, 0, Time, Mouse->dwExtraInfo, Injected))
        {
            W32kSetCursorPosition(Point.x, Point.y);
            W32kGetCursorPosition(&Point);
            if (!NoLegacy)
                W32kPostMouseMove(Desktop, Point, Time, Mouse->dwExtraInfo, !(Flags & MOUSEEVENTF_MOVE_NOCOALESCE), &Source);
        }
    }
    if ((Flags & MOUSEEVENTF_LEFTDOWN) && !W32kMouseHookBlocks(LeftDown, NULL, 0, Time, Mouse->dwExtraInfo, Injected))
        W32kMouseButton(Desktop, NoLegacy, VK_LBUTTON, TRUE, LeftDown, 0, Time, Mouse->dwExtraInfo, &Source);
    if ((Flags & MOUSEEVENTF_LEFTUP) && !W32kMouseHookBlocks(LeftUp, NULL, 0, Time, Mouse->dwExtraInfo, Injected))
        W32kMouseButton(Desktop, NoLegacy, VK_LBUTTON, FALSE, LeftUp, 0, Time, Mouse->dwExtraInfo, &Source);
    if ((Flags & MOUSEEVENTF_RIGHTDOWN) && !W32kMouseHookBlocks(RightDown, NULL, 0, Time, Mouse->dwExtraInfo, Injected))
        W32kMouseButton(Desktop, NoLegacy, VK_RBUTTON, TRUE, RightDown, 0, Time, Mouse->dwExtraInfo, &Source);
    if ((Flags & MOUSEEVENTF_RIGHTUP) && !W32kMouseHookBlocks(RightUp, NULL, 0, Time, Mouse->dwExtraInfo, Injected))
        W32kMouseButton(Desktop, NoLegacy, VK_RBUTTON, FALSE, RightUp, 0, Time, Mouse->dwExtraInfo, &Source);
    if ((Flags & MOUSEEVENTF_MIDDLEDOWN) && !W32kMouseHookBlocks(WM_MBUTTONDOWN, NULL, 0, Time, Mouse->dwExtraInfo, Injected))
        W32kMouseButton(Desktop, NoLegacy, VK_MBUTTON, TRUE, WM_MBUTTONDOWN, 0, Time, Mouse->dwExtraInfo, &Source);
    if ((Flags & MOUSEEVENTF_MIDDLEUP) && !W32kMouseHookBlocks(WM_MBUTTONUP, NULL, 0, Time, Mouse->dwExtraInfo, Injected))
        W32kMouseButton(Desktop, NoLegacy, VK_MBUTTON, FALSE, WM_MBUTTONUP, 0, Time, Mouse->dwExtraInfo, &Source);
    if ((Flags & MOUSEEVENTF_XDOWN) && (XButton == XBUTTON1 || XButton == XBUTTON2) &&
        !W32kMouseHookBlocks(WM_XBUTTONDOWN, NULL, (DWORD)XButton << 16, Time, Mouse->dwExtraInfo, Injected))
        W32kMouseButton(Desktop, NoLegacy, (XButton == XBUTTON1) ? VK_XBUTTON1 : VK_XBUTTON2, TRUE, WM_XBUTTONDOWN, XButton, Time,
                        Mouse->dwExtraInfo, &Source);
    if ((Flags & MOUSEEVENTF_XUP) && (XButton == XBUTTON1 || XButton == XBUTTON2) &&
        !W32kMouseHookBlocks(WM_XBUTTONUP, NULL, (DWORD)XButton << 16, Time, Mouse->dwExtraInfo, Injected))
        W32kMouseButton(Desktop, NoLegacy, (XButton == XBUTTON1) ? VK_XBUTTON1 : VK_XBUTTON2, FALSE, WM_XBUTTONUP, XButton, Time,
                        Mouse->dwExtraInfo, &Source);
    if ((Flags & MOUSEEVENTF_WHEEL) &&
        !W32kMouseHookBlocks(WM_MOUSEWHEEL, NULL, (DWORD)Mouse->mouseData << 16, Time, Mouse->dwExtraInfo, Injected))
        W32kMouseWheel(Desktop, NoLegacy, WM_MOUSEWHEEL, (SHORT)Mouse->mouseData, Time, Mouse->dwExtraInfo, &Source);
    if ((Flags & MOUSEEVENTF_HWHEEL) &&
        !W32kMouseHookBlocks(WM_MOUSEHWHEEL, NULL, (DWORD)Mouse->mouseData << 16, Time, Mouse->dwExtraInfo, Injected))
        W32kMouseWheel(Desktop, NoLegacy, WM_MOUSEHWHEEL, (SHORT)Mouse->mouseData, Time, Mouse->dwExtraInfo, &Source);
}

/* FIXME: the low bits of the extra information of mouse input promoted from touch stand in until measured */
VOID
W32kPromotedTouchEvent(
    _In_ POINT Point,
    _In_ BOOLEAN Move,
    _In_ DWORD Buttons,
    _In_ DWORD Time)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_DESKTOP Desktop = W32Thread != NULL ? W32Thread->Desktop : W32kGetInputDesktop();
    INPUT_MESSAGE_SOURCE Source = { IMDT_TOUCH, IMO_INJECTED };
    UCHAR Primary;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT((Buttons & ~(MOUSEEVENTF_LEFTDOWN | MOUSEEVENTF_LEFTUP)) == 0);

    if (W32kInputBlocked(TRUE))
        return;
    /* TODO: the EnableCursorSuppression policy value that keeps the cursor shown under touch */
    W32kSetCursorSuppressed(TRUE);
    W32kRefreshScreenPointer(FALSE);
    if (Move)
    {
        W32kClampCursorPosition(&Point);
        if (!W32kMouseHookBlocks(WM_MOUSEMOVE, &Point, 0, Time, W32K_TOUCH_PROMOTED_EXTRA_INFO, TRUE))
        {
            W32kSetCursorPosition(Point.x, Point.y);
            W32kGetCursorPosition(&Point);
            W32kPostMouseMove(Desktop, Point, Time, W32K_TOUCH_PROMOTED_EXTRA_INFO, TRUE, &Source);
        }
    }
    /* FIXME: the button a touch contact presses with swapped mouse buttons is not measured; it is the primary one here */
    Primary = (W32kGetSystemMetric(SM_SWAPBUTTON) != 0) ? VK_RBUTTON : VK_LBUTTON;
    if ((Buttons & MOUSEEVENTF_LEFTDOWN) &&
        !W32kMouseHookBlocks(WM_LBUTTONDOWN, NULL, 0, Time, W32K_TOUCH_PROMOTED_EXTRA_INFO, TRUE))
        W32kMouseButton(Desktop, FALSE, Primary, TRUE, WM_LBUTTONDOWN, 0, Time, W32K_TOUCH_PROMOTED_EXTRA_INFO, &Source);
    if ((Buttons & MOUSEEVENTF_LEFTUP) &&
        !W32kMouseHookBlocks(WM_LBUTTONUP, NULL, 0, Time, W32K_TOUCH_PROMOTED_EXTRA_INFO, TRUE))
        W32kMouseButton(Desktop, FALSE, Primary, FALSE, WM_LBUTTONUP, 0, Time, W32K_TOUCH_PROMOTED_EXTRA_INFO, &Source);
}

static
BOOLEAN
W32kIsButtonDown(
    _In_ UINT Message)
{
    return Message == WM_LBUTTONDOWN || Message == WM_RBUTTONDOWN || Message == WM_MBUTTONDOWN ||
           Message == WM_XBUTTONDOWN;
}

static
UINT
W32kDoubleClickMessage(
    _Inout_ PW32K_QUEUE Queue,
    _In_ PW32K_WINDOW Window,
    _In_ const MSG *Raw,
    _In_ LONG HitTest)
{
    MSG *Last = &Queue->LastClick;
    LONG Width;
    LONG Height;

    ASSERT(W32kIsButtonDown(Raw->message));

    if (HitTest == HTCLIENT && Queue->Input->MenuOwner == NULL && Queue->Input->MoveSize == NULL &&
        (Window->Class == NULL || !(Window->Class->Style & CS_DBLCLKS)))
    {
        Last->message = 0;
        return Raw->message;
    }
    Width = W32kGetSystemMetric(SM_CXDOUBLECLK);
    Height = W32kGetSystemMetric(SM_CYDOUBLECLK);
    if (Last->message == Raw->message && Last->hwnd == Raw->hwnd && HIWORD(Last->wParam) == HIWORD(Raw->wParam) &&
        Raw->time - Last->time < W32kGetDoubleClickTime() && labs(Raw->pt.x - Last->pt.x) < Width / 2 &&
        labs(Raw->pt.y - Last->pt.y) < Height / 2)
    {
        Last->message = 0;
        return Raw->message + (WM_LBUTTONDBLCLK - WM_LBUTTONDOWN);
    }
    *Last = *Raw;
    return Raw->message;
}

static
VOID
NTAPI
W32kReleaseTranslatingInput(
    _In_ PVOID Object)
{
    PW32K_INPUT_MESSAGE Entry = Object;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Entry->Busy);

    Entry->Busy = FALSE;
}

static
BOOLEAN
W32kMouseActivate(
    _In_ PW32K_INPUT_QUEUE Input,
    _In_ PW32K_INPUT_MESSAGE Entry,
    _In_ PW32K_WINDOW Window,
    _In_ LONG HitTest,
    _In_ UINT RawMessage)
{
    PW32K_WINDOW Top = W32kRootWindow(Window);
    W32K_THREAD_LOCK TopLock;
    BOOLEAN Eat = FALSE;
    LRESULT Result;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Entry->Busy);
    ASSERT(W32kIsButtonDown(RawMessage));

    if (Top == (PW32K_WINDOW)Input->Active && W32kGetForegroundInputQueue() == Input)
        return FALSE;
    if ((Top->Style & (WS_POPUP | WS_CHILD)) == WS_CHILD)
        return FALSE;
    W32kThreadLock(Top, &TopLock);
    Result = W32kSendMessage(Window, WM_MOUSEACTIVATE, (WPARAM)W32kWindowHandle(Top),
                             MAKELPARAM((WORD)HitTest, (WORD)RawMessage), FALSE);
    if (Result == MA_ACTIVATEANDEAT || Result == MA_NOACTIVATEANDEAT)
        Eat = TRUE;
    if (Result != MA_NOACTIVATE && Result != MA_NOACTIVATEANDEAT && !Entry->Dead && W32kWindowAlive(Top) &&
        !W32kActivateForMouse(Top))
        Eat = TRUE;
    W32kThreadUnlock(&TopLock);
    return Eat;
}

static
BOOLEAN
W32kFinishMouseTranslation(
    _Inout_ PW32K_INPUT_MESSAGE Entry,
    _In_ PW32K_WINDOW Window,
    _In_ BOOLEAN Drop,
    _Inout_ PW32K_POOL_LOCK BusyLock)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Entry->Busy);
    ASSERT(BusyLock->Pool == Entry);
    ASSERT(BusyLock->Release == W32kReleaseTranslatingInput);

    W32kPopAndFreePoolLock(BusyLock);
    ASSERT(!Entry->Busy);
    if (Entry->Dead || Drop || !W32kWindowAlive(Window))
    {
        W32kFreeInputMessage(Entry);
        return FALSE;
    }
    return TRUE;
}

static
BOOLEAN
W32kTranslateInputLocked(
    _Inout_ PW32K_QUEUE Queue,
    _Inout_ PW32K_INPUT_QUEUE Input,
    _Inout_ PW32K_INPUT_MESSAGE Entry)
{
    W32K_THREAD_LOCK WindowLock;
    W32K_POOL_LOCK BusyLock;
    PW32K_WINDOW Window;
    PW32K_WINDOW Below;
    BOOLEAN Eat = FALSE;
    LONG BelowHitTest;
    LONG HitTest;
    UINT Message;
    POINT Client;
    MSG Raw;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Entry->WakeBit == QS_MOUSEMOVE || Entry->WakeBit == QS_MOUSEBUTTON);
    ASSERT(Entry->Thread == Queue->Thread);
    ASSERT(!Entry->Translated);
    ASSERT(!Entry->Busy);
    ASSERT(!Entry->Dead);

    Raw = Entry->Message;
    Window = W32kValidateWindow(Raw.hwnd);
    if (Window == NULL || Window->Thread != Queue->Thread)
    {
        W32kFreeInputMessage(Entry);
        return FALSE;
    }
    if (Raw.message == WM_MOUSEWHEEL || Raw.message == WM_MOUSEHWHEEL)
    {
        Entry->Translated = TRUE;
        return TRUE;
    }

    Entry->Busy = TRUE;
    W32kPushReleaseLock(Entry, W32kReleaseTranslatingInput, &BusyLock);
    W32kThreadLock(Window, &WindowLock);
    if ((PW32K_WINDOW)Input->Capture == Window)
        HitTest = HTCLIENT;
    else if (Window->Style & WS_DISABLED)
        HitTest = HTERROR;
    else
        HitTest = (LONG)W32kSendMessage(Window, WM_NCHITTEST, 0, MAKELPARAM((WORD)Raw.pt.x, (WORD)Raw.pt.y), FALSE);
    if (Entry->Dead || !W32kWindowAlive(Window))
    {
        W32kFinishMouseTranslation(Entry, Window, TRUE, &BusyLock);
        W32kThreadUnlock(&WindowLock);
        return FALSE;
    }
    if (HitTest == HTTRANSPARENT)
    {
        Below = W32kValidateWindow(W32kWindowFromPointBelowLocked(W32kGetDesktopWindow(Window->Desktop), Raw.pt,
                                                                  Window, &BelowHitTest));
        if (Entry->Dead || !W32kWindowAlive(Window))
        {
            W32kFinishMouseTranslation(Entry, Window, TRUE, &BusyLock);
            W32kThreadUnlock(&WindowLock);
            return FALSE;
        }
        if (W32kWindowAlive(Below) && Below->Thread == Queue->Thread)
        {
            W32kThreadUnlock(&WindowLock);
            Window = Below;
            W32kThreadLock(Window, &WindowLock);
            Raw.hwnd = W32kWindowHandle(Window);
            Entry->Message.hwnd = Raw.hwnd;
            HitTest = BelowHitTest;
        }
        else
        {
            /* FIXME: a window of another thread below a transparent one does not get the message; the transparent window takes it in its client area */
            HitTest = HTCLIENT;
        }
    }

    Message = Raw.message;
    if (W32kIsButtonDown(Raw.message) && HitTest != HTERROR)
    {
        Message = W32kDoubleClickMessage(Queue, Window, &Raw, HitTest);
        Eat = W32kMouseActivate(Input, Entry, Window, HitTest, Raw.message);
    }
    if (!Entry->Dead && W32kWindowAlive(Window) && (PW32K_WINDOW)Input->Capture == NULL)
        W32kSendMessage(Window, WM_SETCURSOR, (WPARAM)W32kWindowHandle(Window),
                        MAKELPARAM((WORD)HitTest, (WORD)Raw.message), FALSE);
    if (!W32kFinishMouseTranslation(Entry, Window, Eat || HitTest == HTERROR, &BusyLock))
    {
        W32kThreadUnlock(&WindowLock);
        return FALSE;
    }

    Queue->LastMouseWindow = W32kWindowHandle(Window);
    Queue->LastMouseHitTest = HitTest;
    Queue->LastMousePosition = Raw.pt;

    if (HitTest == HTCLIENT && Input->MenuOwner != NULL)
    {
        Entry->Message.message = Message;
        Entry->Message.lParam = MAKELPARAM((WORD)Raw.pt.x, (WORD)Raw.pt.y);
    }
    else if (HitTest == HTCLIENT)
    {
        Client = Raw.pt;
        W32kScreenToClientPoint(Window, &Client);
        Entry->Message.message = Message;
        Entry->Message.lParam = MAKELPARAM((WORD)Client.x, (WORD)Client.y);
    }
    else
    {
        Entry->Message.message = Message - W32K_NC_MESSAGE_DELTA;
        Entry->Message.wParam = MAKEWPARAM((WORD)HitTest, HIWORD(Raw.wParam));
        Entry->Message.lParam = MAKELPARAM((WORD)Raw.pt.x, (WORD)Raw.pt.y);
    }
    Entry->Translated = TRUE;
    W32kThreadUnlock(&WindowLock);
    return TRUE;
}

BOOLEAN
W32kTranslateMouseInput(
    _Inout_ PW32K_QUEUE Queue,
    _Inout_ PW32K_INPUT_MESSAGE Entry)
{
    W32K_POOL_LOCK InputLock;
    PW32K_INPUT_QUEUE Input = Queue->Input;
    BOOLEAN Result;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Input != NULL);

    W32kLockInputQueue(Input, &InputLock);
    Result = W32kTranslateInputLocked(Queue, Input, Entry);
    W32kUnlockInputQueue(&InputLock);
    return Result;
}

VOID
W32kSetCursorPosLocked(
    _In_ INT X,
    _In_ INT Y)
{
    static const INPUT_MESSAGE_SOURCE SystemSource = { IMDT_UNAVAILABLE, IMO_SYSTEM };
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    POINT Point;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (W32kSetCursorPosition(X, Y))
    {
        W32kGetCursorPosition(&Point);
        W32kPostMouseMove((W32Thread != NULL) ? W32Thread->Desktop : NULL, Point, W32kGetTickCount(), 0, TRUE, &SystemSource);
    }
}

BOOL
APIENTRY
NtUserSetCursorPos(
    _In_ INT X,
    _In_ INT Y)
{
    PAGED_CODE();

    W32kEnterUserExclusive();
    /* FIXME: the last error of a refused caller stands in until measured */
    if (!W32kHasWindowStationAccess(WINSTA_WRITEATTRIBUTES) || !W32kIsOnInputDesktop())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kSetCursorPosLocked(X, Y);
    W32kLeaveUser();
    return TRUE;
}

DWORD
APIENTRY
NtUserGetMessagePos(VOID)
{
    PW32K_THREAD W32Thread;
    PW32K_QUEUE Queue;
    DWORD Position = 0;

    PAGED_CODE();

    W32kEnterUserShared();
    W32Thread = W32kGetCurrentThread();
    Queue = (W32Thread != NULL) ? W32kThreadQueue(W32Thread) : NULL;
    if (Queue != NULL)
        Position = Queue->MessagePos;
    W32kLeaveUser();
    return Position;
}

static
HWND
W32kTrackedMouseWindow(
    _Inout_ PW32K_QUEUE Queue,
    _In_ PW32K_WINDOW Scope,
    _Out_ PLONG HitTest,
    _Out_ PPOINT Position)
{
    HWND Result;
    POINT Point;

    ASSERT(W32kIsUserLockedExclusive());

    W32kGetCursorPosition(&Point);
    Result = W32kWindowFromPointLocked(Scope, Point, HitTest, FALSE);
    /* The window of the last mouse message keeps the hit test and position that message had */
    if (Result != NULL && Result == Queue->LastMouseWindow)
    {
        *HitTest = Queue->LastMouseHitTest;
        *Position = Queue->LastMousePosition;
    }
    else
    {
        Queue->LastMouseWindow = NULL;
        *Position = Point;
    }
    return Result;
}

static
VOID
W32kTrackPost(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    PW32K_QUEUE Queue = (Window->Thread != NULL) ? W32kThreadQueue(Window->Thread) : NULL;

    if (Queue != NULL)
        W32kPostMessage(Queue, W32kWindowHandle(Window), Message, WParam, LParam);
}

static
VOID
W32kPostMouseLeave(
    _In_ HWND Track,
    _In_ DWORD Flags)
{
    PW32K_WINDOW Window = W32kValidateWindow(Track);

    if (Window != NULL)
        W32kTrackPost(Window, (Flags & TME_NONCLIENT) ? WM_NCMOUSELEAVE : WM_MOUSELEAVE, 0, 0);
}

static
VOID
W32kCheckMouseLeave(
    _Inout_ PW32K_QUEUE Queue,
    _In_opt_ HWND Window,
    _In_ LONG HitTest)
{
    TRACKMOUSEEVENT *Tracking = &Queue->Tracking;

    ASSERT(Tracking->dwFlags & TME_LEAVE);

    /* Leaving the window, or moving between its client and non-client parts, ends the leave tracking */
    if (Tracking->hwndTrack != Window || ((HitTest == HTCLIENT) == ((Tracking->dwFlags & TME_NONCLIENT) != 0)))
    {
        W32kPostMouseLeave(Tracking->hwndTrack, Tracking->dwFlags);
        Tracking->dwFlags &= ~TME_LEAVE;
    }
}

static
VOID
W32kStopMouseTracking(
    _Inout_ PW32K_QUEUE Queue)
{
    if (Queue->Tracking.hwndTrack != NULL)
        W32kKillSystemTimer(Queue->Tracking.hwndTrack, W32K_SYSTEM_TIMER_TRACK_MOUSE);
    Queue->Tracking.hwndTrack = NULL;
    Queue->Tracking.dwFlags = 0;
    Queue->Tracking.dwHoverTime = 0;
}

VOID
W32kUpdateMouseTracking(
    _In_ PW32K_WINDOW Window)
{
    PW32K_QUEUE Queue = (Window->Thread != NULL) ? W32kThreadQueue(Window->Thread) : NULL;
    PW32K_WINDOW Track;
    TRACKMOUSEEVENT *Tracking;
    HWND Under;
    LONG HitTest;
    POINT Position;
    POINT Client;
    LONG HoverWidth;
    LONG HoverHeight;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Queue == NULL)
        return;
    Tracking = &Queue->Tracking;
    Track = W32kValidateWindow(Tracking->hwndTrack);
    if (Track == NULL || Track != Window)
    {
        W32kKillSystemTimer(W32kWindowHandle(Window), W32K_SYSTEM_TIMER_TRACK_MOUSE);
        if (Track == NULL)
            W32kStopMouseTracking(Queue);
        return;
    }

    Under = W32kTrackedMouseWindow(Queue, Track, &HitTest, &Position);
    HoverWidth = (LONG)W32kGetSystemParameterLocked(SPI_GETMOUSEHOVERWIDTH);
    HoverHeight = (LONG)W32kGetSystemParameterLocked(SPI_GETMOUSEHOVERHEIGHT);
    if (Tracking->dwFlags & TME_LEAVE)
        W32kCheckMouseLeave(Queue, Under, HitTest);
    if (Tracking->hwndTrack != Under)
        Tracking->dwFlags &= ~TME_HOVER;

    if (Tracking->dwFlags & TME_HOVER)
    {
        /* The pointer hovers while it stays inside the hover rectangle centred on where tracking started */
        if (abs(Position.x - Queue->TrackPosition.x) > HoverWidth / 2 ||
            abs(Position.y - Queue->TrackPosition.y) > HoverHeight / 2)
        {
            Queue->TrackPosition = Position;
        }
        else
        {
            Client = Position;
            W32kScreenToClientPoint(Track, &Client);
            if (HitTest == HTCLIENT)
                W32kTrackPost(Track, WM_MOUSEHOVER, W32kMouseKeyFlags(), MAKELPARAM((WORD)Client.x, (WORD)Client.y));
            else if (Tracking->dwFlags & TME_NONCLIENT)
                W32kTrackPost(Track, WM_NCMOUSEHOVER, (WPARAM)HitTest,
                                      MAKELPARAM((WORD)Position.x, (WORD)Position.y));
            Tracking->dwFlags &= ~TME_HOVER;
        }
    }
    if (!(Tracking->dwFlags & (TME_HOVER | TME_LEAVE)))
        W32kStopMouseTracking(Queue);
}

BOOL
W32kTrackMouseEventLocked(
    _Inout_ LPTRACKMOUSEEVENT Info)
{
    PW32K_THREAD W32Thread;
    PW32K_QUEUE Queue;
    PW32K_WINDOW Window;
    DWORD HoverTime;
    HWND Under;
    LONG HitTest;
    POINT Position;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Info->cbSize == sizeof(TRACKMOUSEEVENT));

    W32Thread = W32kGetCurrentThread();
    Queue = (W32Thread != NULL) ? W32kThreadQueue(W32Thread) : NULL;
    if (Queue == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Info->dwFlags & TME_QUERY)
    {
        *Info = Queue->Tracking;
        Info->cbSize = sizeof(TRACKMOUSEEVENT);
        return TRUE;
    }

    Window = W32kValidateWindow(Info->hwndTrack);
    if (Window == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    /* The tracking state lives with the thread of the tracked window */
    Queue = (Window->Thread != NULL) ? W32kThreadQueue(Window->Thread) : NULL;
    if (Queue == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }

    HoverTime = (Info->dwFlags & TME_HOVER) ? Info->dwHoverTime : HOVER_DEFAULT;
    if (HoverTime == HOVER_DEFAULT || HoverTime == 0)
        HoverTime = (DWORD)W32kGetSystemParameterLocked(SPI_GETMOUSEHOVERTIME);
    Under = W32kTrackedMouseWindow(Queue, Window, &HitTest, &Position);

    if (Info->dwFlags & TME_CANCEL)
    {
        if (Queue->Tracking.hwndTrack == Info->hwndTrack)
        {
            Queue->Tracking.dwFlags &= ~(Info->dwFlags & ~TME_CANCEL);
            if (!(Queue->Tracking.dwFlags & (TME_HOVER | TME_LEAVE)))
                W32kStopMouseTracking(Queue);
        }
        return TRUE;
    }

    /* TME_LEAVE away from the window posts the leave message at once and keeps the current tracking */
    if ((Info->dwFlags & TME_LEAVE) && Under == NULL)
    {
        W32kPostMouseLeave(Info->hwndTrack, Info->dwFlags);
        return TRUE;
    }
    if ((Queue->Tracking.dwFlags & TME_LEAVE) && Queue->Tracking.hwndTrack != NULL)
        W32kCheckMouseLeave(Queue, Under, HitTest);
    W32kStopMouseTracking(Queue);
    if (Info->hwndTrack == Under)
    {
        Queue->Tracking = *Info;
        Queue->Tracking.hwndTrack = W32kWindowHandle(Window);
        Queue->Tracking.dwHoverTime = HoverTime;
        Queue->TrackPosition = Position;
        W32kSetSystemTimer(Queue->Tracking.hwndTrack, W32K_SYSTEM_TIMER_TRACK_MOUSE, HoverTime);
    }
    return TRUE;
}

BOOL
NTAPI
NtUserTrackMouseEvent(
    _Inout_ LPTRACKMOUSEEVENT UserInfo)
{
    NTSTATUS Status = STATUS_SUCCESS;
    TRACKMOUSEEVENT Info;
    BOOLEAN Query;
    BOOL Result;

    PAGED_CODE();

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
        W32kSetLastNtError(Status);
        return FALSE;
    }
    if (Info.cbSize != sizeof(TRACKMOUSEEVENT))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Query = (Info.dwFlags & TME_QUERY) != 0;
    W32kEnterUserExclusive();
    Result = W32kTrackMouseEventLocked(&Info);
    W32kLeaveUser();
    if (!Result || !Query)
        return Result;
    _SEH2_TRY
    {
        ProbeForWrite(UserInfo, sizeof(*UserInfo), sizeof(ULONG));
        *UserInfo = Info;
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

INT
NTAPI
NtUserGetMouseMovePointsEx(
    _In_ UINT Size,
    _In_ MOUSEMOVEPOINT *UserIn,
    _Out_writes_opt_(Count) MOUSEMOVEPOINT *UserOut,
    _In_ INT Count,
    _In_ DWORD Resolution)
{
    MOUSEMOVEPOINT History[RTL_NUMBER_OF(W32kCursorHistory)];
    MOUSEMOVEPOINT Target;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index, Latest;
    INT Copied;

    PAGED_CODE();

    if (Size != sizeof(MOUSEMOVEPOINT) || Count < 0 || Count > (INT)RTL_NUMBER_OF(History))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return -1;
    }
    if (UserIn == NULL || (UserOut == NULL && Count != 0))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return -1;
    }
    if (Resolution != GMMP_USE_DISPLAY_POINTS)
    {
        /* TODO: GMMP_USE_HIGH_RESOLUTION_POINTS, the device coordinates of the moves */
        W32kSetLastError(ERROR_POINT_NOT_FOUND);
        return -1;
    }
    _SEH2_TRY
    {
        ProbeForRead(UserIn, sizeof(*UserIn), sizeof(ULONG));
        Target = *UserIn;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return -1;
    }

    W32kEnterUserShared();
    Latest = W32kCursorHistoryLatest;
    for (Index = 0; Index < RTL_NUMBER_OF(History); Index++)
        History[Index] = W32kCursorHistory[(Index + Latest) % RTL_NUMBER_OF(W32kCursorHistory)];
    W32kLeaveUser();

    for (Index = 0; Index < RTL_NUMBER_OF(History); Index++)
    {
        if (Target.x == History[Index].x && Target.y == History[Index].y &&
            (Target.time == 0 || Target.time == History[Index].time))
            break;
    }
    if (Index == RTL_NUMBER_OF(History))
    {
        W32kSetLastError(ERROR_POINT_NOT_FOUND);
        return -1;
    }

    Copied = min(Count, (INT)(RTL_NUMBER_OF(History) - Index));
    if (Copied == 0)
        return 0;
    _SEH2_TRY
    {
        ProbeForWrite(UserOut, Copied * sizeof(MOUSEMOVEPOINT), sizeof(ULONG));
        RtlCopyMemory(UserOut, &History[Index], Copied * sizeof(MOUSEMOVEPOINT));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return -1;
    }
    return Copied;
}

BOOL
APIENTRY
NtUserEnableMouseInPointer(
    _In_ BOOL Enable)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_FULL_PROCESS FullProcess;
    NTSTATUS Status;
    BOOL Result = TRUE;

    PAGED_CODE();
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kLeaveUser();
        W32kSetLastNtError(Status);
        return FALSE;
    }
    FullProcess = W32kFullProcess(W32Thread->Process);
    ASSERT(FullProcess != NULL);
    /* TODO: mouse input delivered as WM_POINTER messages once the pointer stack exists */
    if (!FullProcess->MouseInPointerSet)
    {
        FullProcess->MouseInPointerSet = TRUE;
        FullProcess->MouseInPointer = (Enable != FALSE);
    }
    else if (FullProcess->MouseInPointer != (Enable != FALSE))
    {
        Result = FALSE;
    }
    W32kLeaveUser();
    if (!Result)
        W32kSetLastError(ERROR_ACCESS_DENIED);
    return Result;
}

/* FIXME: what the promotion switches change in mouse delivery is not measured; the process keeps them */
static
BOOL
W32kSetMouseInPointerPromotion(
    _In_ BOOLEAN Automatic,
    _In_ BOOL Enable)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_FULL_PROCESS FullProcess;
    NTSTATUS Status;

    PAGED_CODE();

    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kLeaveUser();
        W32kSetLastNtError(Status);
        return FALSE;
    }
    FullProcess = W32kFullProcess(W32Thread->Process);
    ASSERT(FullProcess != NULL);
    if (Automatic)
        FullProcess->MouseInPointerAutoPromote = Enable != FALSE;
    else
        FullProcess->MouseInPointerPromote = Enable != FALSE;
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserAutoPromoteMouseInPointer(
    _In_ BOOL Enable)
{
    return W32kSetMouseInPointerPromotion(TRUE, Enable);
}

BOOL
APIENTRY
NtUserPromoteMouseInPointer(
    _In_ BOOL Enable)
{
    return W32kSetMouseInPointerPromotion(FALSE, Enable);
}

BOOL
APIENTRY
NtUserIsMouseInPointerEnabled(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_FULL_PROCESS FullProcess;
    BOOL Result = FALSE;

    PAGED_CODE();
    if (W32Thread == NULL)
        return FALSE;
    W32kEnterUserShared();
    FullProcess = W32kFullProcess(W32Thread->Process);
    if (FullProcess != NULL)
        Result = FullProcess->MouseInPointer;
    W32kLeaveUser();
    return Result;
}

BOOL
NTAPI
NtUserResetDblClk(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue;

    PAGED_CODE();

    if (W32Thread == NULL)
        return FALSE;
    W32kEnterUserExclusive();
    Queue = W32kThreadQueue(W32Thread);
    if (Queue != NULL)
        Queue->LastClick.message = 0;
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserIsMouseInputEnabled(VOID)
{
    /* FIXME: stands in until measured; mouse input is never turned off */
    return TRUE;
}
