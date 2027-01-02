/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Mouse input for the input sinks of composition visuals
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_SINK_BUTTON_FLAGS (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON | MK_XBUTTON1 | MK_XBUTTON2)

/* The input sink that has the mouse. A pressed button keeps the mouse on the sink until the last one is up */
typedef struct _W32K_MOUSE_SINK_SESSION
{
    HWND Window;
    HWND Source;
    BOOLEAN Held;
    BOOLEAN Entered;
    BOOLEAN Promoted;
    LPARAM LastFrameId;
    WORD LastFlags;
    FLOAT Transform[16];
} W32K_MOUSE_SINK_SESSION, *PW32K_MOUSE_SINK_SESSION;

W32K_DEFINE_SESSION_PART(W32kMouseSinkSession, W32K_MOUSE_SINK_SESSION, NULL);

#define W32kMouseSinkSessionOf() W32K_FULL_SESSION(W32kMouseSinkSession, W32K_MOUSE_SINK_SESSION)

static
WORD
W32kSinkMouseButton(
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _Out_ PBOOLEAN Down)
{
    *Down = Message == WM_LBUTTONDOWN || Message == WM_RBUTTONDOWN || Message == WM_MBUTTONDOWN || Message == WM_XBUTTONDOWN;
    switch (Message)
    {
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
            return MK_LBUTTON;
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
            return MK_RBUTTON;
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
            return MK_MBUTTON;
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
            return HIWORD(WParam) == XBUTTON1 ? MK_XBUTTON1 : MK_XBUTTON2;
        default:
            return 0;
    }
}

/* The last message of a queue, when it is one that a later one of its kind for the window replaces */
static
PW32K_INPUT_MESSAGE
W32kLastSinkMessage(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message)
{
    PW32K_INPUT_QUEUE Input = W32kWindowInput(Window);
    PW32K_INPUT_MESSAGE Last;

    if (Input == NULL || IsListEmpty(&Input->Messages))
        return NULL;
    Last = CONTAINING_RECORD(Input->Messages.Blink, W32K_INPUT_MESSAGE, Link);
    if (!Last->ToSink || Last->Busy || Last->Dead || Last->Delegated != W32kInputOwn || Last->Thread != Window->Thread ||
        Last->Message.hwnd != W32kWindowHandle(Window) || Last->Message.message != Message)
    {
        return NULL;
    }
    return Last;
}

static
VOID
W32kPostSinkMessage(
    _In_ PW32K_WINDOW Window,
    _In_ const MSG *Message,
    _In_ LPARAM ExtraInfo,
    _In_ ULONG WakeBit,
    _In_ BOOLEAN Replace,
    _In_ const INPUT_MESSAGE_SOURCE *Source)
{
    PW32K_INPUT_MESSAGE Entry;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Message->hwnd == W32kWindowHandle(Window));

    if (W32kWindowInput(Window) == NULL)
        return;
    Entry = Replace ? W32kLastSinkMessage(Window, Message->message) : NULL;
    if (Entry != NULL && WakeBit == QS_POINTER && !W32kIsMouseFrameMove(Entry->ExtraInfo))
        Entry = NULL;
    if (Entry != NULL)
    {
        ASSERT(Entry->Translated);
        ASSERT(Entry->WakeBit == WakeBit);
        Entry->Message = *Message;
        Entry->ExtraInfo = ExtraInfo;
        Entry->Source = *Source;
        return;
    }
    Entry = W32kPostInputMessage(Window, Message->message, Message->wParam, Message->lParam, Message->time, Message->pt,
                                 ExtraInfo, 0, WakeBit, Source);
    if (Entry != NULL)
    {
        Entry->Translated = TRUE;
        Entry->ToSink = TRUE;
    }
}

/* TODO: double clicks for a sink window whose class has CS_DBLCLKS */
VOID
W32kPostSinkMouse(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ POINT Point,
    _In_ DWORD Time,
    _In_ LPARAM ExtraInfo,
    _In_ const INPUT_MESSAGE_SOURCE *Source)
{
    BOOLEAN Wheel = Message == WM_MOUSEWHEEL || Message == WM_MOUSEHWHEEL;
    MSG Msg;

    Msg.hwnd = W32kWindowHandle(Window);
    Msg.message = Message;
    Msg.wParam = WParam;
    Msg.lParam = Wheel ? MAKELPARAM((WORD)Point.x, (WORD)Point.y)
                       : MAKELPARAM((WORD)(Point.x - Window->ClientRect.left), (WORD)(Point.y - Window->ClientRect.top));
    Msg.time = Time;
    Msg.pt = Point;
    W32kPostSinkMessage(Window, &Msg, ExtraInfo, Message == WM_MOUSEMOVE ? QS_MOUSEMOVE : QS_MOUSEBUTTON,
                        Message == WM_MOUSEMOVE, Source);
}

static
BOOLEAN
W32kSinkTakesPointer(
    _In_ PW32K_WINDOW Window)
{
    PW32K_FULL_PROCESS FullProcess = W32kFullProcess(Window->Thread->Process);

    return W32kThreadQueue(Window->Thread)->MouseInPointer || (FullProcess != NULL && FullProcess->MouseInPointer);
}

/* What a mouse message says as a pointer message, by the buttons that are down after it */
static
POINTER_FLAGS
W32kMousePointerFlags(
    _In_ UINT Message,
    _In_ WORD Buttons,
    _In_ WORD Button,
    _In_ BOOLEAN Down,
    _Out_ POINTER_BUTTON_CHANGE_TYPE *Change,
    _Out_ PUINT Pointer)
{
    static const struct
    {
        WORD Button;
        POINTER_FLAGS Flag;
        POINTER_BUTTON_CHANGE_TYPE Change;
    } Map[] =
    {
        { MK_LBUTTON, POINTER_FLAG_FIRSTBUTTON, POINTER_CHANGE_FIRSTBUTTON_DOWN },
        { MK_RBUTTON, POINTER_FLAG_SECONDBUTTON, POINTER_CHANGE_SECONDBUTTON_DOWN },
        { MK_MBUTTON, POINTER_FLAG_THIRDBUTTON, POINTER_CHANGE_THIRDBUTTON_DOWN },
        { MK_XBUTTON1, POINTER_FLAG_FOURTHBUTTON, POINTER_CHANGE_FOURTHBUTTON_DOWN },
        { MK_XBUTTON2, POINTER_FLAG_FIFTHBUTTON, POINTER_CHANGE_FIFTHBUTTON_DOWN },
    };
    BOOLEAN Wheel = Message == WM_MOUSEWHEEL || Message == WM_MOUSEHWHEEL;
    POINTER_FLAGS Flags = POINTER_FLAG_INRANGE;
    ULONG Index;

    C_ASSERT(POINTER_CHANGE_FIRSTBUTTON_UP == POINTER_CHANGE_FIRSTBUTTON_DOWN + 1);
    C_ASSERT(POINTER_CHANGE_FIFTHBUTTON_UP == POINTER_CHANGE_FIFTHBUTTON_DOWN + 1);

    *Change = POINTER_CHANGE_NONE;
    *Pointer = WM_POINTERUPDATE;
    for (Index = 0; Index < RTL_NUMBER_OF(Map); Index++)
    {
        if (Buttons & Map[Index].Button)
            Flags |= Map[Index].Flag;
        if (Button == Map[Index].Button)
            *Change = Map[Index].Change + (Down ? 0 : 1);
    }
    if (Buttons & W32K_SINK_BUTTON_FLAGS)
        Flags |= POINTER_FLAG_INCONTACT;
    if (Wheel)
    {
        *Pointer = Message == WM_MOUSEWHEEL ? WM_POINTERWHEEL : WM_POINTERHWHEEL;
        Flags |= Message == WM_MOUSEWHEEL ? POINTER_FLAG_WHEEL : POINTER_FLAG_HWHEEL;
    }
    else if (Button != 0 && Down && !(Buttons & W32K_SINK_BUTTON_FLAGS & ~Button))
    {
        *Pointer = WM_POINTERDOWN;
        Flags |= POINTER_FLAG_DOWN;
    }
    else if (Button != 0 && !Down && !(Buttons & W32K_SINK_BUTTON_FLAGS))
    {
        *Pointer = WM_POINTERUP;
        Flags |= POINTER_FLAG_UP;
    }
    else
    {
        Flags |= POINTER_FLAG_UPDATE;
    }
    return Flags;
}

/* A thread that takes the mouse as a pointer finds the frame of the mouse message it retrieved last */
VOID
W32kRecordMousePointer(
    _Inout_ PW32K_QUEUE Queue,
    _In_ const W32K_INPUT_MESSAGE *Entry)
{
    PW32K_WINDOW Window = W32kValidateWindow(Entry->Message.hwnd);
    POINTER_BUTTON_CHANGE_TYPE Change;
    W32K_MOUSE_FRAME Mouse;
    POINTER_FLAGS Flags;
    BOOLEAN Down;
    WORD Buttons;
    WORD Button;
    UINT Pointer;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Entry->Translated);
    ASSERT(Entry->WakeBit == QS_MOUSEMOVE || Entry->WakeBit == QS_MOUSEBUTTON);

    /* A window that appears under the resting pointer hears a move, but the pointer did nothing */
    if (Entry->Source.originId == IMO_SYSTEM)
        return;
    if (Window == NULL || Window->Thread != Queue->Thread || !W32kSinkTakesPointer(Window))
        return;
    RtlZeroMemory(&Mouse, sizeof(Mouse));
    Mouse.Message = Entry->RawMessage != 0 ? Entry->RawMessage : Entry->Message.message;
    Mouse.WParam = Entry->Message.wParam;
    Mouse.Point = Entry->Message.pt;
    Mouse.Time = Entry->Message.time;
    Mouse.ExtraInfo = Entry->ExtraInfo;
    Mouse.Source = Entry->Source;
    Buttons = Mouse.Message == Entry->Message.message ? LOWORD(Mouse.WParam) : W32kMouseKeyFlags();
    Button = W32kSinkMouseButton(Mouse.Message, Mouse.WParam, &Down);
    Flags = W32kMousePointerFlags(Mouse.Message, Buttons, Button, Down, &Change, &Pointer);
    Queue->PointerFrameId = W32kMakeMouseFrame(Window, &Mouse, Flags | POINTER_FLAG_PRIMARY, Change, Buttons);
}

/* The program took the press as a mouse message: the pointer is no longer the primary one until the buttons are up */
VOID
W32kSinkPressPromoted(
    _In_ HWND Window)
{
    PW32K_MOUSE_SINK_SESSION Sink = W32kMouseSinkSessionOf();

    ASSERT(W32kIsUserLockedExclusive());

    if (Sink->Window == Window && Sink->Held)
        Sink->Promoted = TRUE;
}

static
VOID
W32kPostSinkPointer(
    _In_ PW32K_WINDOW Window,
    _In_ const W32K_MOUSE_FRAME *Mouse,
    _In_ WORD Buttons,
    _In_ WORD Button,
    _In_ BOOLEAN Down)
{
    PW32K_MOUSE_SINK_SESSION Sink = W32kMouseSinkSessionOf();
    BOOLEAN Wheel = Mouse->Message == WM_MOUSEWHEEL || Mouse->Message == WM_MOUSEHWHEEL;
    POINTER_BUTTON_CHANGE_TYPE Change;
    POINTER_FLAGS Flags;
    LPARAM FrameId;
    UINT Message;
    MSG Msg;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Sink->Window == W32kWindowHandle(Window));

    Flags = W32kMousePointerFlags(Mouse->Message, Buttons, Button, Down, &Change, &Message) | POINTER_FLAG_HASTRANSFORM;
    if (!Sink->Promoted)
        Flags |= POINTER_FLAG_PRIMARY;

    FrameId = W32kMakeMouseFrame(Window, Mouse, Flags, Change, Buttons);
    if (FrameId == 0)
        return;
    Msg.hwnd = W32kWindowHandle(Window);
    Msg.message = Message;
    Msg.wParam = MAKEWPARAM(W32K_POINTER_MOUSE_ID, Wheel ? HIWORD(Mouse->WParam) : LOWORD(Flags));
    Msg.lParam = MAKELPARAM((WORD)Mouse->Point.x, (WORD)Mouse->Point.y);
    Msg.time = Mouse->Time;
    Msg.pt = Mouse->Point;
    Sink->LastFrameId = FrameId;
    Sink->LastFlags = LOWORD(Flags);
    if (Mouse->Message == WM_MOUSEMOVE)
        Sink->Entered = TRUE;
    if (Down)
        W32kForegroundInputEvent(Window->Thread, FALSE);
    if (W32kDelegatePointer(Window, &Msg, FrameId, &Mouse->Source))
        return;
    /* TODO: the history of the moves that are merged here */
    W32kPostSinkMessage(Window, &Msg, FrameId, QS_POINTER, Message == WM_POINTERUPDATE && Button == 0, &Mouse->Source);
}

static
VOID
W32kLeaveSink(
    _Inout_ PW32K_MOUSE_SINK_SESSION Sink,
    _In_ const INPUT_MESSAGE_SOURCE *Source)
{
    PW32K_WINDOW Window = Sink->Entered ? W32kValidateWindow(Sink->Window) : NULL;
    MSG Msg;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window != NULL && Window->Thread != NULL)
    {
        Msg.hwnd = Sink->Window;
        Msg.message = WM_POINTERLEAVE;
        Msg.wParam = MAKEWPARAM(W32K_POINTER_MOUSE_ID, Sink->LastFlags);
        Msg.lParam = 0;
        Msg.time = W32kGetTickCount();
        W32kGetCursorPosition(&Msg.pt);
        if (!W32kDelegatePointer(Window, &Msg, Sink->LastFrameId, Source))
            W32kPostSinkMessage(Window, &Msg, Sink->LastFrameId, QS_POINTER, FALSE, Source);
    }
    RtlZeroMemory(Sink, sizeof(*Sink));
}

/* Looks from the window under the mouse up to its top-level window, as a topmost target covers the child windows */
static
HWND
W32kFindMouseSink(
    _In_ PW32K_WINDOW Window,
    _In_ POINT Point,
    _Outptr_result_maybenull_ PW32K_WINDOW *Source,
    _Inout_updates_(16) FLOAT *Transform)
{
    PW32K_WINDOW Root = W32kRootWindow(Window);
    PW32K_WINDOW Current;
    FLOAT Matrix[16];
    HWND Sink = NULL;
    HWND Hit;
    LONG X;
    LONG Y;

    C_ASSERT(sizeof(FLOAT) == sizeof(ULONG));
    ASSERT(W32kIsUserLocked());

    *Source = NULL;
    if (Root == NULL || (Root->Style & WS_DISABLED))
        return NULL;
    for (Current = Window; Current != NULL; Current = Current->Parent)
    {
        if (Point.x >= Current->ClientRect.left && Point.x < Current->ClientRect.right &&
            Point.y >= Current->ClientRect.top && Point.y < Current->ClientRect.bottom)
        {
            X = Point.x - Current->ClientRect.left;
            Y = Point.y - Current->ClientRect.top;
            if (W32kDCompositionInputFromPoint(W32kWindowHandle(Current), TRUE, X, Y, &Hit, (PULONG)Matrix) ||
                (Current == Window &&
                 W32kDCompositionInputFromPoint(W32kWindowHandle(Current), FALSE, X, Y, &Hit, (PULONG)Matrix)))
            {
                Sink = Hit;
                *Source = Current;
                RtlCopyMemory(Transform, Matrix, sizeof(Matrix));
            }
        }
        if (Current == Root)
            break;
    }
    return Sink;
}

/* Adds the place of the client area on the screen to a matrix that ends at the client area */
static
VOID
W32kTransformToScreen(
    _Inout_updates_(16) FLOAT *Matrix,
    _In_ PW32K_WINDOW Window)
{
    ULONG Row;

    for (Row = 0; Row < 4; Row++)
    {
        Matrix[Row * 4] += Matrix[Row * 4 + 3] * (FLOAT)Window->ClientRect.left;
        Matrix[Row * 4 + 1] += Matrix[Row * 4 + 3] * (FLOAT)Window->ClientRect.top;
    }
}

static
PW32K_WINDOW
W32kUsableSink(
    _In_opt_ HWND Handle)
{
    PW32K_WINDOW Window = Handle != NULL ? W32kValidateWindow(Handle) : NULL;

    if (Window == NULL || Window->Thread == NULL || W32kThreadQueue(Window->Thread) == NULL ||
        W32kThreadQueue(Window->Thread)->Exiting || W32kWindowInput(Window) == NULL)
    {
        return NULL;
    }
    return Window;
}

/* Hands mouse input to the input sink of the composition visual at the mouse. FALSE when it is for the window.
 * A press may activate the window, so the caller validates its windows again. */
BOOLEAN
W32kMouseToSink(
    _In_opt_ PW32K_WINDOW Target,
    _In_ BOOLEAN Captured,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ POINT Point,
    _In_ DWORD Time,
    _In_ LPARAM ExtraInfo,
    _In_ const INPUT_MESSAGE_SOURCE *Source)
{
    PW32K_MOUSE_SINK_SESSION Sink = W32kMouseSinkSessionOf();
    PW32K_WINDOW Window = NULL;
    PW32K_WINDOW Visual = NULL;
    W32K_THREAD_LOCK Lock;
    W32K_MOUSE_FRAME Mouse;
    FLOAT Transform[16];
    HWND Handle = NULL;
    WORD Buttons = LOWORD(WParam);
    BOOLEAN Down;
    WORD Button;

    ASSERT(W32kIsUserLockedExclusive());

    if (Sink->Window == NULL && !W32kDCompositionHasInputRegions())
        return FALSE;

    Button = W32kSinkMouseButton(Message, WParam, &Down);
    if (!Captured)
    {
        if (Target != NULL)
            Handle = W32kFindMouseSink(Target, Point, &Visual, Transform);
        if (Sink->Held && Handle != Sink->Window && W32kValidateWindow(Sink->Window) != NULL)
        {
            Handle = Sink->Window;
            Visual = W32kValidateWindow(Sink->Source);
        }
        else if (Handle != NULL)
        {
            ASSERT(Visual != NULL);
            W32kTransformToScreen(Transform, Visual);
            if (Sink->Window != Handle || !Sink->Held || Sink->Source != W32kWindowHandle(Visual))
            {
                if (Sink->Window != NULL && Sink->Window != Handle)
                    W32kLeaveSink(Sink, Source);
                Sink->Window = Handle;
                Sink->Source = W32kWindowHandle(Visual);
                RtlCopyMemory(Sink->Transform, Transform, sizeof(Transform));
            }
        }
        Window = W32kUsableSink(Handle);
    }
    if (Window == NULL)
    {
        if (Sink->Window != NULL)
            W32kLeaveSink(Sink, Source);
        return FALSE;
    }
    ASSERT(Sink->Window == Handle);

    if (Button != 0 && Down)
        Sink->Held = TRUE;
    if (W32kSinkTakesPointer(Window))
    {
        Mouse.Message = Message;
        Mouse.WParam = WParam;
        Mouse.Point = Point;
        Mouse.Time = Time;
        Mouse.ExtraInfo = ExtraInfo;
        Mouse.Source = *Source;
        RtlCopyMemory(Mouse.Transform, Sink->Transform, sizeof(Mouse.Transform));
        W32kPostSinkPointer(Window, &Mouse, Buttons, Button, Down);
    }
    else
    {
        W32kPostSinkMouse(Window, Message, WParam, Point, Time, ExtraInfo, Source);
    }
    if (!(Buttons & W32K_SINK_BUTTON_FLAGS))
    {
        Sink->Held = FALSE;
        Sink->Promoted = FALSE;
    }

    Visual = (Button != 0 && Down && Visual != NULL) ? W32kRootWindow(Visual) : NULL;
    if (Visual != NULL && (Visual->Style & (WS_POPUP | WS_CHILD)) != WS_CHILD && !(Visual->ExStyle & WS_EX_NOACTIVATE))
    {
        W32kThreadLock(Visual, &Lock);
        (VOID)W32kActivateForMouse(Visual);
        W32kThreadUnlock(&Lock);
    }
    return TRUE;
}
