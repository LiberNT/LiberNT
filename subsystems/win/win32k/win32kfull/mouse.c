/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Mouse input: pointer moves and buttons sent with SendInput or SetCursorPos, and the mouse messages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "dpivirt.h"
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

/* The thread that got the press that started the current run of held mouse buttons */
typedef struct _W32K_MOUSE_BUTTON_SESSION
{
    PW32K_THREAD W32kMouseButtonThread;
    HWND PressedWindow;
    HWND TrackedWindow;
} W32K_MOUSE_BUTTON_SESSION;

W32K_DEFINE_SESSION_PART(W32kMouseButtonSession, W32K_MOUSE_BUTTON_SESSION, NULL);

#define W32kMouseButtonThread (W32K_FULL_SESSION(W32kMouseButtonSession, W32K_MOUSE_BUTTON_SESSION)->W32kMouseButtonThread)

VOID
W32kMouseThreadExit(
    _In_ PW32K_THREAD W32Thread)
{
    ASSERT(W32kIsUserLockedExclusive());
    if (W32kMouseButtonThread == W32Thread)
        W32kMouseButtonThread = NULL;
}

/* The capture of a background thread counts from a press on one of its windows until every button is up */
static
PW32K_WINDOW
W32kGetMouseCapture(VOID)
{
    PW32K_INPUT_QUEUE Input = W32kGetForegroundInputQueue();

    ASSERT(W32kIsUserLocked());

    if (Input != NULL && Input->Capture != NULL)
        return (PW32K_WINDOW)Input->Capture;
    if (W32kMouseButtonThread == NULL)
        return NULL;
    Input = W32kThreadInput(W32kMouseButtonThread);
    return Input != NULL ? (PW32K_WINDOW)Input->Capture : NULL;
}

static
PW32K_WINDOW
W32kMouseTarget(
    _In_opt_ PW32K_DESKTOP Desktop,
    _In_ POINT Point)
{
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());

    Window = W32kGetMouseCapture();
    if (Window != NULL)
        return Window;
    Window = W32kWindowFromScreenPoint(Desktop, Point);
    if (Window == NULL || Window->Thread == NULL || (Window->Flags & W32K_WINDOW_DESKTOP))
        return NULL;
    return Window;
}

/* From a press until every button is up the mouse belongs to the thread that got the press, whatever is below the pointer */
static
PW32K_WINDOW
W32kButtonTarget(
    _In_opt_ PW32K_DESKTOP Desktop,
    _In_ POINT Point,
    _Out_ PBOOLEAN Held)
{
    PW32K_THREAD Owner = W32kMouseButtonThread;
    PW32K_WINDOW Window = W32kMouseTarget(Desktop, Point);
    PW32K_WINDOW Pressed;

    ASSERT(W32kIsUserLockedExclusive());

    *Held = Owner != NULL;
    if (Owner == NULL || W32kGetMouseCapture() != NULL)
        return Window;
    if (Window != NULL && W32kWindowInput(Window) == W32kThreadInput(Owner))
        return Window;
    Pressed = W32kValidateWindow(W32K_FULL_SESSION(W32kMouseButtonSession, W32K_MOUSE_BUTTON_SESSION)->PressedWindow);
    if (W32kWindowAlive(Pressed) && Pressed->Thread == Owner && W32kWindowInput(Pressed) != NULL)
        return Pressed;
    *Held = FALSE;
    return Window;
}

#define W32K_MOUSE_BUTTON_FLAGS (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON | MK_XBUTTON1 | MK_XBUTTON2)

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

/* A move nobody has looked at yet belongs to the queue the pointer is over: it goes when the pointer leaves */
static
VOID
W32kDropPendingMoves(
    _Inout_ PW32K_INPUT_QUEUE Input)
{
    PW32K_INPUT_MESSAGE Entry;
    PW32K_QUEUE Queue;
    PLIST_ENTRY Link;
    PLIST_ENTRY Next;

    ASSERT(W32kIsUserLockedExclusive());

    for (Link = Input->Messages.Flink; Link != &Input->Messages; Link = Next)
    {
        Next = Link->Flink;
        Entry = CONTAINING_RECORD(Link, W32K_INPUT_MESSAGE, Link);
        if (Entry->WakeBit != QS_MOUSEMOVE || Entry->Translated || Entry->Busy || Entry->Viewers != 0 || Entry->Dead)
            continue;
        Queue = W32kThreadQueue(Entry->Thread);
        ASSERT(Queue != NULL);
        W32kFreeInputMessage(Entry);
        W32kRefreshQueueBits(Queue);
    }
}

static VOID W32kEndTrackingElsewhere(_In_opt_ PW32K_THREAD W32Thread);

static
VOID
W32kQueueMouseMove(
    _In_opt_ PW32K_DESKTOP Desktop,
    _In_ POINT Point,
    _In_ DWORD Time,
    _In_ ULONG_PTR ExtraInfo,
    _In_ BOOLEAN Coalesce,
    _In_ const INPUT_MESSAGE_SOURCE *Source)
{
    PW32K_WINDOW Target;
    PW32K_INPUT_MESSAGE Last;
    PW32K_INPUT_QUEUE Previous;
    PW32K_INPUT_QUEUE Input;
    PW32K_INPUT_MESSAGE Entry;
    BOOLEAN ToSink;
    BOOLEAN Held;

    ASSERT(W32kIsUserLockedExclusive());

    if (!(W32kMouseKeyFlags() & W32K_MOUSE_BUTTON_FLAGS))
        W32kMouseButtonThread = NULL;
    Target = W32kButtonTarget(Desktop, Point, &Held);
    W32kEndTrackingElsewhere(Target != NULL ? Target->Thread : NULL);
    ToSink = W32kMouseToSink(Target, W32kGetMouseCapture() != NULL, WM_MOUSEMOVE, W32kMouseKeyFlags(), Point, Time,
                             (LPARAM)ExtraInfo, Source);
    if (Target == NULL)
        return;
    Input = W32kWindowInput(Target);
    if (Input == NULL)
        return;
    Previous = W32kGetPointerQueue();
    W32kSetPointerQueue(Input);
    if (Previous != NULL && Previous != Input)
        W32kDropPendingMoves(Previous);
    W32kRefreshScreenPointer(FALSE);
    if (ToSink)
        return;
    if (Source->originId == IMO_INJECTED && !W32kInjectedInputAllowed(Target))
        return;
    if (W32kDelegateMouse(Target, WM_MOUSEMOVE, W32kMouseKeyFlags(), Time, Point, (LPARAM)ExtraInfo, Source))
        return;
    if (Coalesce && !IsListEmpty(&Input->Messages))
    {
        Last = CONTAINING_RECORD(Input->Messages.Blink, W32K_INPUT_MESSAGE, Link);
        if (Last->WakeBit == QS_MOUSEMOVE && Last->Delegated == W32kInputOwn && !Last->ToSink && !Last->Busy &&
            Last->Viewers == 0 && !Last->Dead &&
            Last->Thread == Target->Thread && (Last->Source.originId == IMO_SYSTEM) == (Source->originId == IMO_SYSTEM))
        {
            ASSERT(Last->Translated || Last->Message.message == WM_MOUSEMOVE);
            Last->Translated = FALSE;
            Last->Message.message = WM_MOUSEMOVE;
            Last->Message.lParam = 0;
            Last->Message.hwnd = W32kWindowHandle(Target);
            Last->Message.wParam = W32kMouseKeyFlags();
            Last->Message.time = Time;
            Last->Message.pt = Point;
            Last->ExtraInfo = (LPARAM)ExtraInfo;
            Last->Source = *Source;
            Last->Held = Held;
            return;
        }
    }
    Entry = W32kPostInputMessage(Target, WM_MOUSEMOVE, W32kMouseKeyFlags(), 0, Time, Point, ExtraInfo, 0, QS_MOUSEMOVE, Source);
    if (Entry != NULL)
        Entry->Held = Held;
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
    ASSERT(W32kIsUserLockedExclusive());

    W32kPrependCursorHistory(Point, Time, ExtraInfo);
    W32kQueueMouseMove(Desktop, Point, Time, ExtraInfo, Coalesce, Source);
}

/* After a change of the windows the one under the pointer hears of it, without the low-level hooks */
VOID
W32kNotifyStillMouse(
    _In_opt_ PW32K_DESKTOP Desktop)
{
    static const INPUT_MESSAGE_SOURCE SystemSource = { IMDT_UNAVAILABLE, IMO_SYSTEM };
    POINT Point;

    ASSERT(W32kIsUserLockedExclusive());

    if (Desktop == NULL || Desktop != W32kGetInputDesktop())
        return;
    W32kGetCursorPosition(&Point);
    W32kQueueMouseMove(Desktop, Point, W32kGetTickCount(), 0, TRUE, &SystemSource);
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
    PW32K_INPUT_MESSAGE Entry;
    PW32K_WINDOW Target;
    BOOLEAN Held;
    WORD Buttons;
    POINT Point;

    ASSERT(W32kIsUserLockedExclusive());

    W32kUpdateAsyncKeyState(Vk, 0, Down);
    Buttons = W32kMouseKeyFlags() & W32K_MOUSE_BUTTON_FLAGS;
    if (Down && (Buttons & (Buttons - 1)) == 0)
        W32kMouseButtonThread = NULL;
    if (NoLegacy)
    {
        if (Buttons == 0)
            W32kMouseButtonThread = NULL;
        return;
    }
    W32kGetCursorPosition(&Point);
    Target = W32kButtonTarget(Desktop, Point, &Held);
    if (Buttons == 0)
    {
        W32kMouseButtonThread = NULL;
    }
    else if (Down && W32kMouseButtonThread == NULL && Target != NULL)
    {
        W32kMouseButtonThread = Target->Thread;
        W32K_FULL_SESSION(W32kMouseButtonSession, W32K_MOUSE_BUTTON_SESSION)->PressedWindow = W32kWindowHandle(Target);
    }
    if (W32kMouseToSink(Target, W32kGetMouseCapture() != NULL, Message, MAKEWPARAM(W32kMouseKeyFlags(), XButton), Point, Time,
                        (LPARAM)ExtraInfo, Source))
        return;
    if (Target != NULL && !W32kDelegateMouse(Target, Message, MAKEWPARAM(W32kMouseKeyFlags(), XButton), Time, Point,
                                             (LPARAM)ExtraInfo, Source))
    {
        Entry = W32kPostInputMessage(Target, Message, MAKEWPARAM(W32kMouseKeyFlags(), XButton), 0, Time, Point, ExtraInfo, 0,
                                     QS_MOUSEBUTTON, Source);
        if (Entry != NULL)
        {
            Entry->Held = Held;
            W32kGetKeyChange(Vk, 0, &Entry->KeyChange);
        }
    }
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
    if (W32kMouseToSink(Target, W32kGetMouseCapture() != NULL, Message, MAKEWPARAM(W32kMouseKeyFlags(), (WORD)Delta), Point,
                        Time, (LPARAM)ExtraInfo, Source))
        return;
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
    BOOLEAN Moves;
    POINT Aimed;
    UINT LeftDown;
    UINT LeftUp;
    UINT RightDown;
    UINT RightUp;
    RAWMOUSE Converted;
    LONG Width;
    LONG Height;
    POINT Point;
    POINT Origin;
    POINT Clipped;
    POINT Previous;
    LONG Dx;
    LONG Dy;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32kInputBlocked(Injected))
        return;
    W32kNoteInputSender(Injected ? PsGetCurrentProcess() : NULL);
    if (Raw == NULL)
    {
        W32kRawMouseFromInput(Mouse, &Converted);
        Raw = &Converted;
    }
    NoLegacy = W32kDeliverRawInput(RIM_TYPEMOUSE, Device, Raw, sizeof(*Raw), Time);

    W32kUpdateLastInputTime(TRUE);
    W32kMouseInputShowsCursor((Flags & MOUSEEVENTF_MOVE) &&
                              ((Flags & MOUSEEVENTF_ABSOLUTE) || Mouse->dx != 0 || Mouse->dy != 0));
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
        Previous = Point;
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
            Dx = Mouse->dx;
            Dy = Mouse->dy;
            W32kAccelerateMouseMove(&Dx, &Dy);
            Point.x += Dx;
            Point.y += Dy;
        }
        Aimed = Point;
        Clipped = Point;
        W32kClampCursorPosition(&Clipped);
        if (Flags & MOUSEEVENTF_ABSOLUTE)
            Moves = Clipped.x != Previous.x || Clipped.y != Previous.y;
        else
            Moves = !Injected || Mouse->dx != 0 || Mouse->dy != 0;
        /* The low-level hook learns where the motion points, also past the edge of the screen */
        if (Moves && !W32kMouseHookBlocks(WM_MOUSEMOVE, &Point, 0, Time, Mouse->dwExtraInfo, Injected))
        {
            W32kSetCursorPosition(Aimed.x, Aimed.y);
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

VOID
W32kPromotedTouchEvent(
    _In_ POINT Point,
    _In_ BOOLEAN Move,
    _In_ DWORD Flags,
    _In_ LONG Data,
    _In_ DWORD Time,
    _In_ ULONG_PTR ExtraInfo)
{
    static const struct
    {
        DWORD Flag;
        BOOLEAN Left;
        BOOLEAN Down;
        UINT Message;
    } Buttons[] =
    {
        { MOUSEEVENTF_LEFTDOWN, TRUE, TRUE, WM_LBUTTONDOWN },
        { MOUSEEVENTF_LEFTUP, TRUE, FALSE, WM_LBUTTONUP },
        { MOUSEEVENTF_RIGHTDOWN, FALSE, TRUE, WM_RBUTTONDOWN },
        { MOUSEEVENTF_RIGHTUP, FALSE, FALSE, WM_RBUTTONUP },
    };
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_DESKTOP Desktop = W32Thread != NULL ? W32Thread->Desktop : W32kGetInputDesktop();
    INPUT_MESSAGE_SOURCE Source = { IMDT_TOUCH, IMO_INJECTED };
    BOOLEAN Swapped;
    ULONG Index;
    UINT Wheel;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT((Flags & ~(MOUSEEVENTF_LEFTDOWN | MOUSEEVENTF_LEFTUP | MOUSEEVENTF_RIGHTDOWN | MOUSEEVENTF_RIGHTUP |
                      MOUSEEVENTF_WHEEL | MOUSEEVENTF_HWHEEL)) == 0);

    if (W32kInputBlocked(TRUE))
        return;
    W32kNoteInputSender(W32Thread != NULL ? PsGetCurrentProcess() : NULL);
    W32kUpdateLastInputTime(TRUE);
    /* TODO: the EnableCursorSuppression policy value that keeps the cursor shown under touch */
    W32kSetCursorSuppressed(TRUE);
    W32kRefreshScreenPointer(FALSE);
    if (Move)
    {
        W32kClampCursorPosition(&Point);
        if (!W32kMouseHookBlocks(WM_MOUSEMOVE, &Point, 0, Time, ExtraInfo, TRUE))
        {
            W32kSetCursorPosition(Point.x, Point.y);
            W32kGetCursorPosition(&Point);
            W32kPostMouseMove(Desktop, Point, Time, ExtraInfo, TRUE, &Source);
        }
    }
    /* FIXME: the button a touch contact presses with swapped mouse buttons is not measured; it is the primary one here */
    Swapped = W32kGetSystemMetric(SM_SWAPBUTTON) != 0;
    for (Index = 0; Index < RTL_NUMBER_OF(Buttons); Index++)
    {
        if ((Flags & Buttons[Index].Flag) && !W32kMouseHookBlocks(Buttons[Index].Message, NULL, 0, Time, ExtraInfo, TRUE))
            W32kMouseButton(Desktop, FALSE, Buttons[Index].Left != Swapped ? VK_LBUTTON : VK_RBUTTON, Buttons[Index].Down,
                            Buttons[Index].Message, 0, Time, ExtraInfo, &Source);
    }
    if (Flags & (MOUSEEVENTF_WHEEL | MOUSEEVENTF_HWHEEL))
    {
        Wheel = (Flags & MOUSEEVENTF_WHEEL) ? WM_MOUSEWHEEL : WM_MOUSEHWHEEL;
        if (!W32kMouseHookBlocks(Wheel, NULL, (DWORD)Data << 16, Time, ExtraInfo, TRUE))
            W32kMouseWheel(Desktop, FALSE, Wheel, (SHORT)Data, Time, ExtraInfo, &Source);
    }
}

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

/* The mouse messages a menu left in the queue of its owner go to the windows under their points: the click that ends a menu is not lost */
VOID
W32kReplayMenuMouse(
    _Inout_ PW32K_QUEUE Queue,
    _In_ HWND Owner)
{
    PW32K_INPUT_QUEUE Input = Queue->Input;
    PW32K_INPUT_MESSAGE Entry;
    PW32K_QUEUE TargetQueue;
    PW32K_WINDOW Target;
    PLIST_ENTRY Link;
    PLIST_ENTRY Next;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Input != NULL);
    ASSERT(Input->Capture == NULL);

    for (Link = Input->Messages.Flink; Link != &Input->Messages; Link = Next)
    {
        Next = Link->Flink;
        Entry = CONTAINING_RECORD(Link, W32K_INPUT_MESSAGE, Link);
        if (Entry->Thread != Queue->Thread || Entry->Busy || Entry->Viewers != 0 || Entry->Dead || Entry->Message.hwnd != Owner ||
            Entry->Delegated != W32kInputOwn || Entry->ToSink ||
            (Entry->WakeBit != QS_MOUSEMOVE && Entry->WakeBit != QS_MOUSEBUTTON) ||
            Entry->Message.message == WM_MOUSEWHEEL || Entry->Message.message == WM_MOUSEHWHEEL)
        {
            continue;
        }
        Target = W32kWindowFromScreenPoint(Queue->Thread->Desktop, Entry->Message.pt);
        TargetQueue = (Target != NULL && Target->Thread != NULL && !(Target->Flags & W32K_WINDOW_DESKTOP)) ?
                      W32kThreadQueue(Target->Thread) : NULL;
        if (TargetQueue == NULL || TargetQueue->Exiting)
        {
            W32kFreeInputMessage(Entry);
            continue;
        }
        if (Entry->Translated)
        {
            Entry->Message.message = Entry->RawMessage;
            Entry->Message.lParam = 0;
            Entry->Translated = FALSE;
        }
        if (W32kIsButtonDown(Entry->Message.message))
        {
            Queue->LastClick.message = 0;
            if (W32kMouseButtonThread == Queue->Thread)
            {
                W32kMouseButtonThread = Target->Thread;
                W32K_FULL_SESSION(W32kMouseButtonSession, W32K_MOUSE_BUTTON_SESSION)->PressedWindow = W32kWindowHandle(Target);
            }
        }
        Entry->Message.hwnd = W32kWindowHandle(Target);
        if (TargetQueue == Queue)
            continue;
        ASSERT(TargetQueue->Input != NULL);
        Entry->Thread = Target->Thread;
        if (Entry->WakeBit == QS_MOUSEBUTTON && Entry->Message.message != WM_MOUSEWHEEL &&
            Entry->Message.message != WM_MOUSEHWHEEL)
        {
            W32kForegroundInputEvent(Target->Thread, FALSE);
        }
        if (TargetQueue->Input != Input)
        {
            RemoveEntryList(&Entry->Link);
            InsertTailList(&TargetQueue->Input->Messages, &Entry->Link);
            W32kKeyStateChanged();
        }
        W32kWakeQueue(TargetQueue, Entry->WakeBit);
    }
    W32kRefreshQueueBits(Queue);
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

/* WM_PARENTNOTIFY goes up to the first ancestor that is no child window; the message of a double or non-client click is the plain button message */
static
VOID
W32kNotifyParentsOfClick(
    _In_ PW32K_WINDOW Window,
    _In_ UINT RawMessage,
    _In_ POINT Position)
{
    PW32K_WINDOW Current = Window;
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Parent;
    BOOLEAN Alive;
    POINT Client;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kIsButtonDown(RawMessage));

    while ((Current->Style & WS_CHILD) && !(Current->ExStyle & WS_EX_NOPARENTNOTIFY))
    {
        Parent = Current->Parent;
        if (Parent == NULL || (Parent->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)))
            break;
        Client = Position;
        W32kScreenToClientPoint(Parent, &Client);
        W32kThreadLock(Parent, &Lock);
        W32kSendMessage(Parent, WM_PARENTNOTIFY, MAKEWPARAM(RawMessage, 0), MAKELPARAM(Client.x, Client.y), FALSE);
        Alive = W32kWindowAlive(Parent);
        W32kThreadUnlock(&Lock);
        if (!Alive)
            break;
        Current = Parent;
    }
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
    ASSERT(Entry->Viewers > 0);
    ASSERT(W32kIsButtonDown(RawMessage));

    if (Window == (PW32K_WINDOW)Input->Active)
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
W32kPrepareClick(
    _In_ PW32K_QUEUE Queue,
    _In_ PW32K_INPUT_QUEUE Input,
    _In_ PW32K_INPUT_MESSAGE Entry,
    _In_ PW32K_WINDOW Window,
    _In_ LONG HitTest,
    _In_ const MSG *Raw)
{
    PW32K_WINDOW Active = (PW32K_WINDOW)Input->Active;
    W32K_THREAD_LOCK Lock;

    ASSERT(W32kIsUserLockedExclusive());

    /* A window that became active in the background comes forward without a WM_MOUSEACTIVATE */
    if (Active != NULL && !(Active->ExStyle & WS_EX_NOACTIVATE) && W32kGetForegroundInputQueue() != Input &&
        W32kRootWindow(Window) == Active)
    {
        W32kThreadLock(Active, &Lock);
        (VOID)W32kActivateForMouse(Active);
        W32kThreadUnlock(&Lock);
        if (Entry->Dead || !W32kWindowAlive(Window) || Queue->Input != Input || W32kWindowInput(Window) != Input)
            return TRUE;
    }
    W32kNotifyParentsOfClick(Window, Raw->message, Raw->pt);
    if (Entry->Dead || !W32kWindowAlive(Window))
        return TRUE;
    return W32kMouseActivate(Input, Entry, Window, HitTest, Raw->message);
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

/* No window gets this button message: the key state of the queue follows it all the same */
VOID
W32kFollowLostButton(
    _Inout_ PW32K_INPUT_QUEUE Input,
    _In_ const W32K_INPUT_MESSAGE *Entry)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Input != NULL);

    if (Entry->WakeBit == QS_MOUSEBUTTON && !Entry->Dead)
        W32kUpdateKeyStateForMessage(Input, Entry->Message.message, Entry->Message.wParam, 0, &Entry->KeyChange);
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
    PW32K_QUEUE BelowQueue;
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

    Window = W32kValidateWindow(Entry->Message.hwnd);
    /* A window that was hidden since the pointer moved over it leaves the message to the one below */
    if (W32kWindowAlive(Window) &&
        (Entry->Held || (!W32kIsWindowShown(Window) && (PW32K_WINDOW)Input->Capture != Window)))
    {
        if (Input->Capture == NULL)
            Window = W32kWindowFromScreenPoint(Window->Desktop, Entry->Message.pt);
        else if (((PW32K_WINDOW)Input->Capture)->Thread == Queue->Thread)
            Window = (PW32K_WINDOW)Input->Capture;
        Entry->Message.hwnd = W32kWindowHandle(Window);
    }
    Raw = Entry->Message;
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
            BelowQueue = (W32kWindowAlive(Below) && Below->Thread != NULL) ? W32kThreadQueue(Below->Thread) : NULL;
            if (BelowQueue == NULL || BelowQueue->Exiting || BelowQueue->Input != Input)
            {
                /* The message does not leave the input queue: it ends here when the window below reads from another one */
                W32kFollowLostButton(Input, Entry);
                W32kFinishMouseTranslation(Entry, Window, TRUE, &BusyLock);
                W32kThreadUnlock(&WindowLock);
                return FALSE;
            }
            if (W32kFinishMouseTranslation(Entry, Window, FALSE, &BusyLock))
            {
                Entry->Thread = Below->Thread;
                Entry->Message.hwnd = W32kWindowHandle(Below);
                W32kWakeQueue(BelowQueue, Entry->WakeBit);
                W32kRefreshQueueBits(Queue);
            }
            W32kThreadUnlock(&WindowLock);
            return FALSE;
        }
    }

    Message = Raw.message;
    if (W32kIsButtonDown(Raw.message) && HitTest != HTERROR)
    {
        Message = W32kDoubleClickMessage(Queue, Window, &Raw, HitTest);
    }
    Entry->HitTest = HitTest;
    Entry->RawMessage = Raw.message;
    if (!W32kFinishMouseTranslation(Entry, Window, FALSE, &BusyLock))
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

static VOID W32kCheckMouseLeave(_Inout_ PW32K_QUEUE Queue, _In_opt_ HWND Window, _In_ LONG HitTest);
static VOID W32kStopMouseTracking(_Inout_ PW32K_QUEUE Queue);

/* Between the mouse hook and the window: the click activates and the window sets its pointer. FALSE when the message ends here */
BOOLEAN
W32kDeliverMouseInput(
    _Inout_ PW32K_QUEUE Queue,
    _Inout_ PW32K_INPUT_MESSAGE Entry,
    _In_ BOOLEAN Remove)
{
    W32K_THREAD_LOCK WindowLock;
    W32K_POOL_LOCK InputLock;
    W32K_POOL_LOCK BusyLock;
    PW32K_INPUT_QUEUE Input = Queue->Input;
    PW32K_WINDOW Window;
    BOOLEAN Refused;
    BOOLEAN Eat = FALSE;
    BOOLEAN Result;
    MSG Raw;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Input != NULL);
    ASSERT(Entry->WakeBit == QS_MOUSEMOVE || Entry->WakeBit == QS_MOUSEBUTTON);
    ASSERT(Entry->Translated);
    ASSERT(!Entry->Busy);
    ASSERT(!Entry->Dead);

    if (Entry->Message.message == WM_MOUSEWHEEL || Entry->Message.message == WM_MOUSEHWHEEL)
        return TRUE;
    Refused = Entry->HitTest == HTERROR;
    if (!Remove && !Refused)
        return TRUE;
    Window = W32kValidateWindow(Entry->Message.hwnd);
    if (!W32kWindowAlive(Window))
    {
        W32kFreeInputMessage(Entry);
        return FALSE;
    }

    Raw = Entry->Message;
    Raw.message = Entry->RawMessage;
    W32kLockInputQueue(Input, &InputLock);
    Entry->Viewers++;
    W32kPushReleaseLock(Entry, W32kReleaseInputViewer, &BusyLock);
    W32kThreadLock(Window, &WindowLock);
    if (W32kIsButtonDown(Raw.message) && !Refused && (PW32K_WINDOW)Input->Capture == NULL)
        Eat = W32kPrepareClick(Queue, Input, Entry, Window, Entry->HitTest, &Raw);
    if (!Entry->Dead && W32kWindowAlive(Window) && (PW32K_WINDOW)Input->Capture == NULL)
        W32kSendMessage(Window, WM_SETCURSOR, (WPARAM)W32kWindowHandle(Window),
                        MAKELPARAM((WORD)Entry->HitTest, (WORD)Raw.message), FALSE);
    W32kPopAndFreePoolLock(&BusyLock);
    Result = !Entry->Dead && !Eat && !Refused && W32kWindowAlive(Window);
    if (!Result)
    {
        W32kFollowLostButton(Input, Entry);
        W32kFreeInputMessage(Entry);
    }
    W32kThreadUnlock(&WindowLock);
    W32kUnlockInputQueue(&InputLock);
    return Result;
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

    if (!W32kSetCursorPosition(X, Y))
    {
        W32kGetCursorPosition(&Point);
        W32kPrependCursorHistory(Point, W32kGetTickCount(), 0);
    }
    else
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
    POINT Point;
    ULONG Dpi;

    PAGED_CODE();

    W32kEnterUserExclusive();
    /* A caller away from the input desktop is refused without a last error */
    if (!W32kIsOnInputDesktop())
    {
        W32kLeaveUser();
        return FALSE;
    }
    /* FIXME: the last error of a refused caller stands in until measured */
    if (!W32kHasWindowStationAccess(WINSTA_WRITEATTRIBUTES))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    Point.x = X;
    Point.y = Y;
    Dpi = W32kCallerVirtualDpi();
    if (Dpi != 0)
        W32kDpiPointToPhysical(&Point, Dpi);
    W32kSetCursorPosLocked(Point.x, Point.y);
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
    ULONG Dpi;

    PAGED_CODE();

    W32kEnterUserShared();
    W32Thread = W32kGetCurrentThread();
    Queue = (W32Thread != NULL) ? W32kThreadQueue(W32Thread) : NULL;
    if (Queue != NULL)
        Position = Queue->MessagePos;
    Dpi = W32kCallerVirtualDpi();
    if (Dpi != 0)
        Position = MAKELONG(W32kDpiToLogical((SHORT)LOWORD(Position), Dpi), W32kDpiToLogical((SHORT)HIWORD(Position), Dpi));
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

/* The tracking of a window ends when the mouse goes to another thread, which retrieves the messages from then on */
static
VOID
W32kEndTrackingElsewhere(
    _In_opt_ PW32K_THREAD W32Thread)
{
    W32K_MOUSE_BUTTON_SESSION *Session = W32K_FULL_SESSION(W32kMouseButtonSession, W32K_MOUSE_BUTTON_SESSION);
    PW32K_WINDOW Track;
    PW32K_QUEUE Queue;

    ASSERT(W32kIsUserLockedExclusive());

    if (Session->TrackedWindow == NULL)
        return;
    Track = W32kValidateWindow(Session->TrackedWindow);
    if (Track != NULL && Track->Thread == W32Thread)
        return;
    Queue = (Track != NULL && Track->Thread != NULL) ? W32kThreadQueue(Track->Thread) : NULL;
    if (Queue != NULL && Queue->Tracking.hwndTrack == Session->TrackedWindow)
    {
        if (Queue->Tracking.dwFlags & TME_LEAVE)
        {
            W32kPostPendingMouseLeave(Queue);
            Queue->LeftWindow = Queue->Tracking.hwndTrack;
            Queue->LeftFlags = Queue->Tracking.dwFlags;
            W32kWakeQueue(Queue, W32K_QS_EVENT);
        }
        W32kStopMouseTracking(Queue);
    }
    Session->TrackedWindow = NULL;
}

/* The thread learns that the mouse went to another thread while it retrieves messages; the next retrieval returns the leave */
VOID
W32kPostPendingMouseLeave(
    _Inout_ PW32K_QUEUE Queue)
{
    HWND Left = Queue->LeftWindow;

    ASSERT(W32kIsUserLockedExclusive());

    if (Left == NULL)
        return;
    Queue->LeftWindow = NULL;
    W32kPostMouseLeave(Left, Queue->LeftFlags);
}

/* A retrieved mouse message ends the tracking of the window it left, even when a hook drops it */
VOID
W32kTrackRetrievedMouse(
    _Inout_ PW32K_QUEUE Queue,
    _In_ const W32K_INPUT_MESSAGE *Entry)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Entry->Translated);
    ASSERT(Entry->WakeBit == QS_MOUSEMOVE || Entry->WakeBit == QS_MOUSEBUTTON);

    if (!(Queue->Tracking.dwFlags & TME_LEAVE) || Entry->Message.message == WM_MOUSEWHEEL ||
        Entry->Message.message == WM_MOUSEHWHEEL)
        return;
    W32kCheckMouseLeave(Queue, Entry->Message.hwnd, Entry->HitTest);
    if (!(Queue->Tracking.dwFlags & TME_LEAVE))
        W32kStopMouseTracking(Queue);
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
    else if (!(Tracking->dwFlags & TME_HOVER))
        W32kKillSystemTimer(Tracking->hwndTrack, W32K_SYSTEM_TIMER_TRACK_MOUSE);
}

BOOL
W32kTrackMouseEventLocked(
    _Inout_ LPTRACKMOUSEEVENT Info)
{
    PW32K_THREAD W32Thread;
    PW32K_QUEUE Queue;
    PW32K_WINDOW Window;
    DWORD HoverTime;
    DWORD Kept = 0;
    HWND Under;
    LONG HitTest;
    POINT Position;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Info->cbSize == sizeof(TRACKMOUSEEVENT));

    W32Thread = W32kGetCurrentThread();
    Queue = (W32Thread != NULL) ? W32kThreadQueue(W32Thread) : NULL;
    if (Info->dwFlags & TME_QUERY)
    {
        if (Queue != NULL)
            *Info = Queue->Tracking;
        else
            RtlZeroMemory(Info, sizeof(*Info));
        Info->cbSize = sizeof(TRACKMOUSEEVENT);
        return TRUE;
    }

    if (Queue == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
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
    /* A request adds to what the window is tracked for already */
    if (Queue->Tracking.hwndTrack == Info->hwndTrack && Info->hwndTrack == Under &&
        ((Queue->Tracking.dwFlags ^ Info->dwFlags) & TME_NONCLIENT) == 0)
        Kept = Queue->Tracking.dwFlags & (TME_HOVER | TME_LEAVE);
    if ((Kept & TME_HOVER) && !(Info->dwFlags & TME_HOVER))
    {
        Queue->Tracking.dwFlags |= Info->dwFlags & TME_LEAVE;
        return TRUE;
    }
    W32kStopMouseTracking(Queue);
    if (Info->hwndTrack == Under)
    {
        Queue->Tracking = *Info;
        Queue->Tracking.dwFlags |= Kept;
        Queue->Tracking.hwndTrack = W32kWindowHandle(Window);
        Queue->Tracking.dwHoverTime = HoverTime;
        Queue->TrackPosition = Position;
        W32K_FULL_SESSION(W32kMouseButtonSession, W32K_MOUSE_BUTTON_SESSION)->TrackedWindow = Queue->Tracking.hwndTrack;
        if (Queue->Tracking.dwFlags & TME_HOVER)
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

/* A pixel in the 0 to 65535 range of absolute mouse input */
static
INT
W32kHighResolutionCoordinate(
    _In_ INT Coordinate,
    _In_ INT Origin,
    _In_ INT Extent)
{
    LONGLONG Value;

    if (Extent <= 0)
        return 0;
    Value = (((LONGLONG)Coordinate - Origin) * 65536 + Extent - 1) / Extent;
    return (INT)max(min(Value, MAXUSHORT), 0);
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
    BOOLEAN Interactive;
    POINT Origin;
    SIZE Extent;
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
    if (Resolution != GMMP_USE_DISPLAY_POINTS && Resolution != GMMP_USE_HIGH_RESOLUTION_POINTS)
    {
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
    Interactive = W32kIsOnInteractiveStation();
    Origin.x = W32kGetSystemMetric(SM_XVIRTUALSCREEN);
    Origin.y = W32kGetSystemMetric(SM_YVIRTUALSCREEN);
    Extent.cx = W32kGetSystemMetric(SM_CXVIRTUALSCREEN);
    Extent.cy = W32kGetSystemMetric(SM_CYVIRTUALSCREEN);
    W32kLeaveUser();
    if (!Interactive)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return -1;
    }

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
    /* FIXME: the device coordinates of a move are not kept: the pixel stands in for them */
    if (Resolution == GMMP_USE_HIGH_RESOLUTION_POINTS)
    {
        for (Latest = Index; Latest < Index + Copied; Latest++)
        {
            History[Latest].x = W32kHighResolutionCoordinate(History[Latest].x, Origin.x, Extent.cx);
            History[Latest].y = W32kHighResolutionCoordinate(History[Latest].y, Origin.y, Extent.cy);
        }
    }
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
    if (Enable != FALSE && Enable != TRUE)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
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
    /* TODO: pointer messages for the mouse input of windows; the input sinks of composition visuals get them */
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
