/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The default window procedure
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "gdi/gdip.h"
#include "arrange.h"
#include "dpivirt.h"
#include <w32kdefproc.h>

#define W32K_MAX_TEXT_CHARS 0x7FFF

static
NTSTATUS
W32kCaptureText(
    _In_opt_ LPCVOID Source,
    _In_ BOOLEAN Ansi,
    _In_ BOOLEAN Kernel,
    _Out_ PUNICODE_STRING Text)
{
    ULONG Length = 0;
    ULONG Bytes;
    PCHAR Narrow = NULL;
    NTSTATUS Status = STATUS_SUCCESS;

    RtlZeroMemory(Text, sizeof(*Text));
    if (Source == NULL || IS_INTRESOURCE(Source))
        return STATUS_SUCCESS;

    _SEH2_TRY
    {
        if (Ansi)
        {
            while (Length < W32K_MAX_TEXT_CHARS)
            {
                if (!Kernel)
                    ProbeForRead((PCCHAR)Source + Length, sizeof(CHAR), sizeof(CHAR));
                if (((PCCHAR)Source)[Length] == '\0')
                    break;
                Length++;
            }
            Narrow = ExAllocatePoolWithTag(PagedPool, Length + 1, W32K_TAG_TEXT);
            if (Narrow == NULL)
            {
                Status = STATUS_NO_MEMORY;
            }
            else
            {
                RtlCopyMemory(Narrow, Source, Length);
                Narrow[Length] = '\0';
            }
        }
        else
        {
            while (Length < W32K_MAX_TEXT_CHARS)
            {
                if (!Kernel)
                    ProbeForRead((PCWCH)Source + Length, sizeof(WCHAR), sizeof(UCHAR));
                if (((PCWCH)Source)[Length] == UNICODE_NULL)
                    break;
                Length++;
            }
            Text->Buffer = ExAllocatePoolWithTag(PagedPool, (Length + 1) * sizeof(WCHAR), W32K_TAG_TEXT);
            if (Text->Buffer == NULL)
            {
                Status = STATUS_NO_MEMORY;
            }
            else
            {
                RtlCopyMemory(Text->Buffer, Source, Length * sizeof(WCHAR));
                Text->Buffer[Length] = UNICODE_NULL;
                Text->Length = (USHORT)(Length * sizeof(WCHAR));
                Text->MaximumLength = Text->Length + sizeof(WCHAR);
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        if (Narrow != NULL)
            ExFreePoolWithTag(Narrow, W32K_TAG_TEXT);
        if (Text->Buffer != NULL)
            ExFreePoolWithTag(Text->Buffer, W32K_TAG_TEXT);
        RtlZeroMemory(Text, sizeof(*Text));
        return Status;
    }

    if (Narrow != NULL)
    {
        Status = RtlMultiByteToUnicodeSize(&Bytes, Narrow, Length);
        if (NT_SUCCESS(Status))
        {
            Text->Buffer = ExAllocatePoolWithTag(PagedPool, Bytes + sizeof(WCHAR), W32K_TAG_TEXT);
            if (Text->Buffer == NULL)
                Status = STATUS_NO_MEMORY;
        }
        if (NT_SUCCESS(Status))
            Status = RtlMultiByteToUnicodeN(Text->Buffer, Bytes, &Bytes, Narrow, Length);
        if (NT_SUCCESS(Status))
        {
            Text->Buffer[Bytes / sizeof(WCHAR)] = UNICODE_NULL;
            Text->Length = (USHORT)Bytes;
            Text->MaximumLength = (USHORT)(Bytes + sizeof(WCHAR));
        }
        else if (Text->Buffer != NULL)
        {
            ExFreePoolWithTag(Text->Buffer, W32K_TAG_TEXT);
            RtlZeroMemory(Text, sizeof(*Text));
        }
        ExFreePoolWithTag(Narrow, W32K_TAG_TEXT);
    }
    return Status;
}

static
VOID
W32kFreeText(
    _Inout_ PUNICODE_STRING Text)
{
    if (Text->Buffer != NULL)
        ExFreePoolWithTag(Text->Buffer, W32K_TAG_TEXT);
    RtlZeroMemory(Text, sizeof(*Text));
}

static
BOOLEAN
W32kDefSetText(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ LPCVOID Source,
    _In_ BOOLEAN Ansi,
    _In_ BOOLEAN Kernel,
    _In_ BOOLEAN Quiet)
{
    W32K_THREAD_LOCK Lock;
    UNICODE_STRING Text;
    BOOLEAN Done;

    if (Source != NULL && IS_INTRESOURCE(Source))
        return FALSE;
    if (!NT_SUCCESS(W32kCaptureText(Source, Ansi, Kernel, &Text)))
        return FALSE;
    Done = W32kSetWindowText(Window, Text.Buffer != NULL ? &Text : NULL);
    W32kFreeText(&Text);
    if (!Done)
        return FALSE;
    W32kThreadLock(Window, &Lock);
    if (!Quiet)
        W32kNotifyWinEvent(EVENT_OBJECT_NAMECHANGE, Window, OBJID_WINDOW, CHILDID_SELF);
    if (W32kWindowAlive(Window) && W32kIsTaskWindow(Window))
        W32kShellNotifyWindow(Window, HSHELL_REDRAW, FALSE, FALSE);
    /* A window with a caption has it drawn again with the new text */
    if (W32kWindowAlive(Window) && (Window->Style & (WS_CAPTION | WS_VISIBLE)) == (WS_CAPTION | WS_VISIBLE))
        W32kSendMessage(Window, WM_NCPAINT, 1, 0, FALSE);
    W32kThreadUnlock(&Lock);
    return TRUE;
}

static
LRESULT
W32kDefGetTextLength(
    _In_ PW32K_WINDOW Window,
    _In_ BOOLEAN Ansi)
{
    ULONG Bytes = 0;

    if (!Ansi)
        return Window->Text.Length / sizeof(WCHAR);
    if (Window->Text.Length != 0 && !NT_SUCCESS(RtlUnicodeToMultiByteSize(&Bytes, Window->Text.Buffer, Window->Text.Length)))
        return 0;
    return Bytes;
}

static
LRESULT
W32kDefGetText(
    _In_ PW32K_WINDOW Window,
    _In_ WPARAM Count,
    _Out_writes_opt_(Count) PVOID Buffer,
    _In_ BOOLEAN Ansi,
    _In_ BOOLEAN Kernel)
{
    ULONG Copied = 0;
    ULONG Chars;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Count == 0 || Buffer == NULL)
        return 0;

    _SEH2_TRY
    {
        if (Ansi)
        {
            if (!Kernel)
                ProbeForWrite(Buffer, Count, sizeof(CHAR));
            if (Window->Text.Length != 0)
                Status = RtlUnicodeToMultiByteN(Buffer, (ULONG)min(Count - 1, MAXULONG), &Copied,
                                                Window->Text.Buffer, Window->Text.Length);
            ((PCHAR)Buffer)[Copied] = '\0';
        }
        else
        {
            if (!Kernel)
                ProbeForWrite(Buffer, Count * sizeof(WCHAR), sizeof(UCHAR));
            Chars = Window->Text.Length / sizeof(WCHAR);
            Copied = (ULONG)min((WPARAM)Chars, Count - 1);
            RtlCopyMemory(Buffer, Window->Text.Buffer, Copied * sizeof(WCHAR));
            ((PWCHAR)Buffer)[Copied] = UNICODE_NULL;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return NT_SUCCESS(Status) ? Copied : 0;
}

static
LRESULT
W32kDefNcCreate(
    _Inout_ PW32K_WINDOW Window,
    _In_ LPARAM LParam,
    _In_ BOOLEAN Ansi,
    _In_ BOOLEAN Kernel)
{
    LPCVOID Name = NULL;
    NTSTATUS Status = STATUS_SUCCESS;
    LONG Style = 0;

    if (LParam == 0)
        return TRUE;

    _SEH2_TRY
    {
        if (!Kernel)
            ProbeForRead((PVOID)LParam, sizeof(CREATESTRUCTW), sizeof(ULONG_PTR));
        Name = ((const CREATESTRUCTW *)LParam)->lpszName;
        Style = ((const CREATESTRUCTW *)LParam)->style;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return FALSE;

    if (Name != NULL && !W32kDefSetText(Window, Name, Ansi, Kernel, TRUE))
        return FALSE;
    if ((Style & (WS_HSCROLL | WS_VSCROLL)) && W32kWindowAlive(Window))
        W32kInitWindowScrollBars(Window);
    return TRUE;
}

static
LRESULT
W32kDefNcCalcSize(
    _In_ PW32K_WINDOW Window,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN Kernel)
{
    const NCCALCSIZE_PARAMS *Params = (const NCCALCSIZE_PARAMS *)LParam;
    PRECT Target = (PRECT)LParam;
    NTSTATUS Status = STATUS_SUCCESS;
    const WINDOWPOS *Pos;
    UCHAR Parts;
    UINT PosFlags = 0;
    RECT Rect;

    if (LParam == 0)
        return 0;
    _SEH2_TRY
    {
        if (!Kernel)
            ProbeForWrite(Target, sizeof(RECT), sizeof(ULONG));
        Rect = *Target;
        if (WParam)
        {
            if (!Kernel)
                ProbeForRead(Params, sizeof(*Params), sizeof(ULONG));
            Pos = Params->lppos;
            if (Pos != NULL)
            {
                if (!Kernel)
                    ProbeForRead(Pos, sizeof(*Pos), sizeof(ULONG));
                PosFlags = Pos->flags;
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return 0;

    Parts = W32kNcCalcClientRect(Window, &Rect);
    ASSERT((Parts & ~W32K_FRAME_PARTS) == 0);

    _SEH2_TRY
    {
        if (!Kernel)
            ProbeForWrite(Target, sizeof(RECT), sizeof(ULONG));
        *Target = Rect;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        NOTHING;
    }
    _SEH2_END;

    if ((Window->FrameParts & W32K_FRAME_REPORTED) &&
        (Parts != (Window->FrameParts & W32K_FRAME_PARTS) ||
         (Window->Parent != NULL && (Window->Parent->Flags & W32K_WINDOW_DESKTOP) &&
          (PosFlags & (W32K_SWP_STATECHANGED | SWP_NOCOPYBITS)) == (W32K_SWP_STATECHANGED | SWP_NOCOPYBITS))))
    {
        Window->FrameParts = W32K_FRAME_REPORTED | Parts;
        W32kNotifyWinEvent(EVENT_OBJECT_REORDER, Window, OBJID_WINDOW, CHILDID_SELF);
        return 0;
    }
    Window->FrameParts = (Window->FrameParts & W32K_FRAME_REPORTED) | Parts;
    return 0;
}

static
LRESULT
W32kDefWindowPosChanged(
    _Inout_ PW32K_WINDOW Window,
    _In_ LPARAM LParam,
    _In_ BOOLEAN Kernel)
{
    UINT Flags = 0;
    RECT Client;
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        if (!Kernel)
            ProbeForRead((PVOID)LParam, sizeof(WINDOWPOS), sizeof(ULONG_PTR));
        Flags = ((const WINDOWPOS *)LParam)->flags;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return 0;

    Client = Window->ClientRect;
    W32kOffsetFromParent(Window, &Client);

    if (!(Flags & W32K_SWP_NOCLIENTMOVE))
    {
        W32kSendMessage(Window, WM_MOVE, 0, MAKELONG(Client.left, Client.top), FALSE);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return 0;
    }
    if (!(Flags & W32K_SWP_NOCLIENTSIZE) || (Flags & W32K_SWP_STATECHANGED))
    {
        W32kSendMessage(Window, WM_SIZE,
                        (Window->Style & WS_MINIMIZE) ? SIZE_MINIMIZED :
                        (Window->Style & WS_MAXIMIZE) ? SIZE_MAXIMIZED : SIZE_RESTORED,
                        MAKELONG(Client.right - Client.left, Client.bottom - Client.top), FALSE);
    }
    return 0;
}

static
PW32K_MENU_STATE
W32kDefMenuState(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue = (W32Thread != NULL) ? W32kThreadQueue(W32Thread) : NULL;

    return (Queue != NULL) ? &Queue->MenuState : NULL;
}

static
BOOLEAN
W32kDefShiftDown(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue = (W32Thread != NULL) ? W32kThreadQueue(W32Thread) : NULL;

    return Queue != NULL && Queue->Input != NULL && (W32kReadKeyState(Queue->Input, VK_SHIFT) & 0x8000) != 0;
}

static
VOID
W32kDefTrackSystemMenu(
    _In_ PW32K_WINDOW Window,
    _In_ INT X,
    _In_ INT Y)
{
    HWND Handle = W32kWindowHandle(Window);
    HMENU Menu;

    Menu = W32kGetSystemMenu(Window, FALSE);
    if (Menu != NULL && W32kWindowAlive(Window))
        W32kTrackPopupMenu(Menu, TPM_LEFTBUTTON | TPM_RIGHTBUTTON | TPM_SYSTEM_MENU, X, Y, Handle, NULL);
}

static
PW32K_INPUT_QUEUE
W32kDefCurrentInput(VOID)
{
    return W32kThreadInput(W32kGetCurrentThread());
}

static
VOID
W32kDefSetSystemCursor(
    _In_ W32K_SYSTEM_CURSOR Index)
{
    PW32K_INPUT_QUEUE Input = W32kDefCurrentInput();

    if (Input != NULL)
        W32kSetCursorObjectLocked(Input, W32kGetSystemCursor(Index));
}

BOOLEAN
W32kDefGetTrackMessage(
    _In_ PW32K_THREAD W32Thread,
    _In_ UINT First,
    _In_ UINT Last,
    _Out_ PMSG Message)
{
    if (W32kGetLoopMessage(W32Thread, First, Last, PM_NOREMOVE, TRUE, Message) <= 0)
        return FALSE;
    /* WM_QUIT ends the loop and stays queued for the message loop of the application */
    if (Message->message == WM_QUIT)
        return FALSE;
    W32kGetLoopMessage(W32Thread, Message->message, Message->message, PM_REMOVE, FALSE, Message);
    return TRUE;
}

VOID
W32kDefDispatchTrackMessage(
    _In_ const MSG *Message)
{
    switch (Message->message)
    {
        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP:
            W32kTranslateKeyMessage(Message);
            break;
        default:
            break;
    }
    W32kDispatchMessageLocked(Message);
}

static
BOOLEAN
W32kDefOnLeftBorder(
    _In_ UINT HitTest)
{
    return HitTest == HTLEFT || HitTest == HTTOPLEFT || HitTest == HTBOTTOMLEFT;
}

static
BOOLEAN
W32kDefOnRightBorder(
    _In_ UINT HitTest)
{
    return HitTest == HTRIGHT || HitTest == HTTOPRIGHT || HitTest == HTBOTTOMRIGHT;
}

static
BOOLEAN
W32kDefOnTopBorder(
    _In_ UINT HitTest)
{
    return HitTest == HTTOP || HitTest == HTTOPLEFT || HitTest == HTTOPRIGHT;
}

static
BOOLEAN
W32kDefOnBottomBorder(
    _In_ UINT HitTest)
{
    return HitTest == HTBOTTOM || HitTest == HTBOTTOMLEFT || HitTest == HTBOTTOMRIGHT;
}

static
VOID
W32kDefDrawMovingFrame(
    _In_ HDC Dc,
    _In_ PW32K_WINDOW Window,
    _In_ const RECT *Screen,
    _In_ BOOLEAN ThickFrame)
{
    RECT Rect = *Screen;
    HGDIOBJ Previous;
    LONG Width;
    LONG Height;

    W32kScreenToParentRect(Window, &Rect);
    if (ThickFrame)
    {
        Width = W32kWindowMetric(Window, SM_CXFRAME);
        Height = W32kWindowMetric(Window, SM_CYFRAME);
        Previous = NtGdiSelectBrush(Dc, (HBRUSH)W32kKStockObject(GRAY_BRUSH));
        NtGdiPatBlt(Dc, Rect.left, Rect.top, Rect.right - Rect.left - Width, Height, PATINVERT);
        NtGdiPatBlt(Dc, Rect.left, Rect.top + Height, Width, Rect.bottom - Rect.top - Height, PATINVERT);
        NtGdiPatBlt(Dc, Rect.left + Width, Rect.bottom - 1, Rect.right - Rect.left - Width, -Height, PATINVERT);
        NtGdiPatBlt(Dc, Rect.right - 1, Rect.top, -Width, Rect.bottom - Rect.top - Height, PATINVERT);
        if (Previous != NULL)
            NtGdiSelectBrush(Dc, (HBRUSH)Previous);
        return;
    }
    /* FIXME: a solid inverted frame stands in for the dotted focus rectangle */
    NtGdiPatBlt(Dc, Rect.left, Rect.top, Rect.right - Rect.left, 1, DSTINVERT);
    NtGdiPatBlt(Dc, Rect.left, Rect.bottom - 1, Rect.right - Rect.left, 1, DSTINVERT);
    NtGdiPatBlt(Dc, Rect.left, Rect.top + 1, 1, Rect.bottom - Rect.top - 2, DSTINVERT);
    NtGdiPatBlt(Dc, Rect.right - 1, Rect.top + 1, 1, Rect.bottom - Rect.top - 2, DSTINVERT);
}

static
UINT
W32kDefStartSizeMove(
    _Inout_ PW32K_WINDOW Window,
    _In_ PW32K_THREAD W32Thread,
    _In_ WPARAM WParam,
    _Out_ PPOINT Capture,
    _In_ ULONG Style)
{
    RECT WindowRect = Window->WindowRect;
    UINT HitTest = 0;
    POINT Point;
    MSG Message;
    RECT Rect;

    ASSERT(W32kIsUserLockedExclusive());

    if ((WParam & 0xFFF0) == SC_MOVE)
    {
        /* The pointer goes to the middle of the caption */
        Rect = WindowRect;
        Rect.top += W32kWindowMetric(Window, SM_CYBORDER);
        if (Style & WS_SYSMENU)
            Rect.left += W32kWindowMetric(Window, SM_CXSIZE) + 1;
        if (Style & WS_MINIMIZEBOX)
            Rect.right -= W32kWindowMetric(Window, SM_CXSIZE) + 1;
        if (Style & WS_MAXIMIZEBOX)
            Rect.right -= W32kWindowMetric(Window, SM_CXSIZE) + 1;
        Point.x = (Rect.right + Rect.left) / 2;
        Point.y = Rect.top + W32kWindowMetric(Window, SM_CYSIZE) / 2;
        HitTest = HTCAPTION;
    }
    else
    {
        W32kDefSetSystemCursor(W32kSystemCursorSizeAll);
        Point.x = Point.y = 0;
        while (HitTest == 0)
        {
            if (!W32kDefGetTrackMessage(W32Thread, 0, 0, &Message) || !W32kWindowAlive(Window))
                return 0;
            if (W32kCallMsgFilter(&Message, MSGF_SIZE))
                continue;
            switch (Message.message)
            {
                case WM_MOUSEMOVE:
                    Point.x = min(max(Message.pt.x, WindowRect.left), WindowRect.right - 1);
                    Point.y = min(max(Message.pt.y, WindowRect.top), WindowRect.bottom - 1);
                    HitTest = (UINT)W32kSendMessage(Window, WM_NCHITTEST, 0, MAKELONG(Point.x, Point.y), FALSE);
                    if (HitTest < HTLEFT || HitTest > HTBOTTOMRIGHT)
                        HitTest = 0;
                    break;

                case WM_LBUTTONUP:
                    return 0;

                case WM_KEYDOWN:
                    switch (Message.wParam)
                    {
                        case VK_UP:
                            HitTest = HTTOP;
                            Point.x = (WindowRect.left + WindowRect.right) / 2;
                            Point.y = WindowRect.top + W32kWindowMetric(Window, SM_CYFRAME) / 2;
                            break;
                        case VK_DOWN:
                            HitTest = HTBOTTOM;
                            Point.x = (WindowRect.left + WindowRect.right) / 2;
                            Point.y = WindowRect.bottom - W32kWindowMetric(Window, SM_CYFRAME) / 2;
                            break;
                        case VK_LEFT:
                            HitTest = HTLEFT;
                            Point.x = WindowRect.left + W32kWindowMetric(Window, SM_CXFRAME) / 2;
                            Point.y = (WindowRect.top + WindowRect.bottom) / 2;
                            break;
                        case VK_RIGHT:
                            HitTest = HTRIGHT;
                            Point.x = WindowRect.right - W32kWindowMetric(Window, SM_CXFRAME) / 2;
                            Point.y = (WindowRect.top + WindowRect.bottom) / 2;
                            break;
                        case VK_RETURN:
                        case VK_ESCAPE:
                            return 0;
                        default:
                            break;
                    }
                    break;

                default:
                    W32kDefDispatchTrackMessage(&Message);
                    break;
            }
            if (!W32kWindowAlive(Window))
                return 0;
        }
    }
    *Capture = Point;
    W32kSetCursorPosLocked(Point.x, Point.y);
    W32kSendMessage(Window, WM_SETCURSOR, (WPARAM)W32kWindowHandle(Window), MAKELONG(HitTest, WM_MOUSEMOVE), FALSE);
    return W32kWindowAlive(Window) ? HitTest : 0;
}

/* The largest track size may be any LONG */
static
LONG
W32kDefTrackLimit(
    _In_ LONGLONG Limit)
{
    return (LONG)max(min(Limit, (LONGLONG)MAXLONG), -(LONGLONG)MAXLONG);
}

static
VOID
W32kDefClampSizeMove(
    _In_ UINT HitTest,
    _In_ const MINMAXINFO *MinMax,
    _In_ const RECT *Sizing,
    _In_ POINT Capture,
    _Inout_ PRECT Mouse)
{
    if (W32kDefOnLeftBorder(HitTest))
    {
        Mouse->left = max(Mouse->left, W32kDefTrackLimit((LONGLONG)Sizing->right - MinMax->ptMaxTrackSize.x + Capture.x - Sizing->left));
        Mouse->right = min(Mouse->right, Sizing->right - MinMax->ptMinTrackSize.x + Capture.x - Sizing->left);
    }
    else if (W32kDefOnRightBorder(HitTest))
    {
        Mouse->left = max(Mouse->left, Sizing->left + MinMax->ptMinTrackSize.x + Capture.x - Sizing->right);
        Mouse->right = min(Mouse->right, W32kDefTrackLimit((LONGLONG)Sizing->left + MinMax->ptMaxTrackSize.x + Capture.x - Sizing->right));
    }
    if (W32kDefOnTopBorder(HitTest))
    {
        Mouse->top = max(Mouse->top, W32kDefTrackLimit((LONGLONG)Sizing->bottom - MinMax->ptMaxTrackSize.y + Capture.y - Sizing->top));
        Mouse->bottom = min(Mouse->bottom, Sizing->bottom - MinMax->ptMinTrackSize.y + Capture.y - Sizing->top);
    }
    else if (W32kDefOnBottomBorder(HitTest))
    {
        Mouse->top = max(Mouse->top, Sizing->top + MinMax->ptMinTrackSize.y + Capture.y - Sizing->bottom);
        Mouse->bottom = min(Mouse->bottom, W32kDefTrackLimit((LONGLONG)Sizing->top + MinMax->ptMaxTrackSize.y + Capture.y - Sizing->bottom));
    }
}

static
VOID
W32kDefSetSizeMovePos(
    _Inout_ PW32K_WINDOW Window,
    _In_ const RECT *Screen,
    _In_ UINT HitTest)
{
    RECT Rect = *Screen;

    W32kScreenToParentRect(Window, &Rect);
    W32kSetWindowPos(Window, HWND_TOP, Rect.left, Rect.top, Rect.right - Rect.left, Rect.bottom - Rect.top,
                     HitTest == HTCAPTION ? SWP_NOSIZE : 0);
}

/* A window maximized or arranged on another monitor than its normal place takes that place along */
static
VOID
W32kDefCarryNormalPlace(
    _In_ PW32K_WINDOW Window,
    _In_ const RECT *Area,
    _Inout_ PRECT Normal)
{
    LONG Border = W32kWindowBorderWidth(Window, Window->Style, Window->ExStyle) - W32kGetSystemMetric(SM_CXBORDER);
    SIZE Borders;
    RECT From;
    RECT FromWork;
    RECT To;
    RECT ToWork;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!(Window->Style & (WS_CHILD | WS_MINIMIZE)));

    if (!W32kGetMonitorRectsLocked(Normal, MONITOR_DEFAULTTONEAREST, &From, &FromWork) ||
        !W32kGetMonitorRectsLocked(Area, MONITOR_DEFAULTTONEAREST, &To, &ToWork) || RtlEqualMemory(&From, &To, sizeof(From)))
    {
        return;
    }
    ASSERT(From.right > From.left);
    ASSERT(From.bottom > From.top);
    Borders.cx = Borders.cy = max(Border, 0);
    MultiWorkCarryPlace(&From, &To, &ToWork, &Borders, Normal);
}

static
VOID
W32kDefDropInZone(
    _Inout_ PW32K_WINDOW Window,
    _In_ ULONG Zone,
    _In_ const RECT *Area,
    _In_ const MINMAXINFO *MinMax,
    _In_ const RECT *Normal)
{
    RECT Place = *Normal;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Zone != 0);

    W32kDefCarryNormalPlace(Window, Area, &Place);
    if (Zone != W32K_ARRANGE_TOP)
    {
        W32kArrangeWindow(Window, Zone, Area, &MinMax->ptMinTrackSize, &Place);
        return;
    }
    W32kForgetArrangement(Window);
    W32kShowWindow(Window, SW_MAXIMIZE);
    if (W32kWindowAlive(Window) && (Window->Style & WS_MAXIMIZE))
    {
        Window->NormalRect = Place;
        W32kUpdateWindowView(Window);
    }
}

static
VOID
W32kDefSizeMoveLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_ WPARAM WParam)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_INPUT_QUEUE Input = W32kDefCurrentInput();
    W32K_THREAD_LOCK Lock;
    W32K_THREAD_LOCK ParentLock;
    PW32K_WINDOW Parent = NULL;
    ULONG Style = Window->Style;
    UINT HitTest = (UINT)(WParam & 0x0F);
    UINT Command = (UINT)(WParam & 0xFFF0);
    BOOLEAN ThickFrame;
    BOOLEAN DragFull = TRUE;
    BOOLEAN Moved = FALSE;
    BOOLEAN Escaped = FALSE;
    RECT Sizing;
    RECT Mouse;
    RECT Original;
    RECT Rect;
    RECT Monitor;
    RECT Work;
    RECT Normal;
    RECT Area;
    ULONG Zone = 0;
    BOOLEAN Arranges = FALSE;
    ULONG Held;
    BOOLEAN Loosened;
    LONG Pull;
    POINT Start;
    POINT Capture;
    POINT Point;
    MINMAXINFO MinMax;
    LONG Dx;
    LONG Dy;
    HDC Dc = NULL;
    DWORD Position;
    WPARAM SizingEdge;
    MSG Message;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (W32Thread == NULL || Input == NULL || W32kWindowInput(Window) != Input)
        return;
    /* The window that has the capture gets the button release, even if it is this one */
    if (Input->Capture != NULL)
        return;
    if (!W32kIsWindowShown(Window))
        return;
    if ((Style & WS_MAXIMIZE) && (Command != SC_MOVE || HitTest != HTCAPTION || (Style & WS_CHILD)))
        return;

    ThickFrame = (Style & WS_THICKFRAME) && (Style & (WS_DLGFRAME | WS_BORDER)) != WS_DLGFRAME;
    Position = W32kThreadQueue(W32Thread)->MessagePos;
    Point.x = (SHORT)LOWORD(Position);
    Point.y = (SHORT)HIWORD(Position);
    Capture = Point;
    NtUserClipCursor(NULL);

    W32kThreadLock(Window, &Lock);
    if (Command == SC_MOVE)
    {
        if (HitTest == 0)
            HitTest = W32kDefStartSizeMove(Window, W32Thread, WParam, &Capture, Style);
        if (HitTest == 0)
        {
            W32kThreadUnlock(&Lock);
            return;
        }
    }
    else if (HitTest != 0)
    {
        HitTest += HTLEFT - WMSZ_LEFT;
    }
    else
    {
        W32kSetCaptureModeLocked(Input, Window, GUI_INMOVESIZE);
        HitTest = W32kDefStartSizeMove(Window, W32Thread, WParam, &Capture, Style);
        if (HitTest == 0)
        {
            if ((PW32K_WINDOW)Input->MoveSize == Window)
                W32kSetCaptureModeLocked(Input, NULL, GUI_INMOVESIZE);
            W32kThreadUnlock(&Lock);
            return;
        }
    }

    MinMax = W32kGetMinMaxInfo(Window);
    if (!W32kWindowAlive(Window))
    {
        W32kThreadUnlock(&Lock);
        return;
    }
    W32kGetWindowParentRect(Window, &Original);
    Normal = ((Style & WS_MAXIMIZE) || W32kIsWindowArranged(Window)) ? Window->NormalRect : Original;
    Held = W32kIsWindowArranged(Window) ? Window->Arrangement : 0;
    Arranges = Command == SC_MOVE && HitTest == HTCAPTION && !(Style & WS_MINIMIZE) &&
               W32kMayArrange(Window, SPI_GETDOCKMOVING);
    Sizing = Window->WindowRect;
    if ((Style & WS_CHILD) && Window->Parent != NULL)
    {
        Parent = Window->Parent;
        W32kThreadLock(Parent, &ParentLock);
        Mouse = Parent->ClientRect;
        /* Only a child window may be dragged as a frame */
        DragFull = W32kGetSystemParameterLocked(SPI_GETDRAGFULLWINDOWS) != 0;
    }
    else
    {
        W32kGetVirtualScreenLocked(&Mouse);
    }
    W32kDefClampSizeMove(HitTest, &MinMax, &Sizing, Capture, &Mouse);
    Start = Capture;

    if (!DragFull)
        Dc = W32kGetDcEx(Parent, NULL, DCX_CACHE);
    W32kRedrawWindow(Window, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
    if (W32kWindowAlive(Window))
        W32kSendMessage(Window, WM_ENTERSIZEMOVE, 0, 0, FALSE);
    if (W32kWindowAlive(Window))
        W32kSetCaptureModeLocked(Input, Window, GUI_INMOVESIZE);

    while (W32kWindowAlive(Window))
    {
        if (!W32kDefGetTrackMessage(W32Thread, 0, 0, &Message) || !W32kWindowAlive(Window))
            break;
        if (W32kCallMsgFilter(&Message, MSGF_SIZE))
            continue;

        /* A button release, Return or Escape ends the loop */
        if (Message.message == WM_LBUTTONUP)
        {
            if (Arranges && Moved)
                Zone = W32kArrangeZoneAt(Message.pt, &Area);
            else if (Moved && Command == SC_SIZE && W32kDefOnTopBorder(HitTest) && W32kMayArrange(Window, SPI_GETSNAPSIZING) &&
                     (W32kArrangeZoneAt(Message.pt, &Area) & W32K_ARRANGE_TOP) && Message.pt.y < Area.top + W32K_ARRANGE_TOP_ZONE)
                Zone = W32K_ARRANGE_TALL;
            break;
        }
        if (Message.message == WM_KEYDOWN && (Message.wParam == VK_RETURN || Message.wParam == VK_ESCAPE))
        {
            Escaped = Message.wParam == VK_ESCAPE;
            break;
        }

        if (Message.message != WM_KEYDOWN && Message.message != WM_MOUSEMOVE)
        {
            W32kDefDispatchTrackMessage(&Message);
            /* The window procedure may have eaten the button release */
            if (W32kWindowAlive(Window) && !(W32kReadKeyState(Input, VK_LBUTTON) & 0x8000))
            {
                Position = W32kThreadQueue(W32Thread)->MessagePos;
                Point.x = (SHORT)LOWORD(Position);
                Point.y = (SHORT)HIWORD(Position);
                break;
            }
            continue;
        }

        Point = Message.pt;
        if (Message.message == WM_KEYDOWN)
        {
            switch (Message.wParam)
            {
                case VK_UP:
                    Point.y -= 8;
                    break;
                case VK_DOWN:
                    Point.y += 8;
                    break;
                case VK_LEFT:
                    Point.x -= 8;
                    break;
                case VK_RIGHT:
                    Point.x += 8;
                    break;
                default:
                    break;
            }
        }
        Point.x = max(Point.x, Mouse.left);
        Point.x = min(Point.x, Mouse.right - 1);
        Point.y = max(Point.y, Mouse.top);
        Point.y = min(Point.y, Mouse.bottom - 1);
        if (Parent == NULL)
        {
            Rect.left = Rect.right = Point.x;
            Rect.top = Rect.bottom = Point.y;
            W32kGetMonitorRectsLocked(&Rect, MONITOR_DEFAULTTONEAREST, &Monitor, &Work);
            Point.x = max(Point.x, Work.left);
            Point.x = min(Point.x, Work.right - 1);
            Point.y = max(Point.y, Work.top);
            Point.y = min(Point.y, Work.bottom - 1);
        }

        Dx = Point.x - Capture.x;
        Dy = Point.y - Capture.y;
        if (Dx == 0 && Dy == 0)
            continue;
        Pull = Point.y - Start.y;
        if ((Window->Style & WS_MAXIMIZE) ||
            (Command == SC_MOVE && Message.message == WM_MOUSEMOVE && W32kIsWindowArranged(Window) &&
             max(Pull, -Pull) >= W32K_ARRANGE_PULL * (LONG)W32kGetMonitorDpiLocked(NULL) / USER_DEFAULT_SCREEN_DPI))
        {
            if (Message.message == WM_KEYDOWN ||
                (max(Dx, -Dx) < W32kWindowMetric(Window, SM_CXDRAG) && max(Dy, -Dy) < W32kWindowMetric(Window, SM_CYDRAG)))
                continue;
            Loosened = !(Window->Style & WS_MAXIMIZE);
            W32kRestoreDraggedWindow(Window, Capture, Point);
            if (!W32kWindowAlive(Window))
                break;
            Sizing = Window->WindowRect;
            Capture = Point;
            Moved = TRUE;
            /* FIXME: whether a maximized window gets WM_MOVING here as well is not measured */
            if (!Loosened)
                continue;
            W32kSendMessage(Window, WM_MOVING, 0, (LPARAM)&Sizing, TRUE);
            if (!W32kWindowAlive(Window))
                break;
            W32kDefSetSizeMovePos(Window, &Sizing, HitTest);
            continue;
        }
        if (!Moved)
        {
            Moved = TRUE;
            if (Dc != NULL)
                W32kDefDrawMovingFrame(Dc, Window, &Sizing, ThickFrame);
        }
        if (Message.message == WM_KEYDOWN)
        {
            W32kSetCursorPosLocked(Point.x, Point.y);
            continue;
        }

        if (Dc != NULL)
            W32kDefDrawMovingFrame(Dc, Window, &Sizing, ThickFrame);
        if (Command == SC_MOVE && W32kIsWindowArranged(Window))
            Dy = 0;
        if (HitTest == HTCAPTION || HitTest == HTBORDER)
            W32kOffsetRect(&Sizing, Dx, Dy);
        if (W32kDefOnLeftBorder(HitTest))
            Sizing.left += Dx;
        else if (W32kDefOnRightBorder(HitTest))
            Sizing.right += Dx;
        if (W32kDefOnTopBorder(HitTest))
            Sizing.top += Dy;
        else if (W32kDefOnBottomBorder(HitTest))
            Sizing.bottom += Dy;
        Capture = Point;

        if (Command == SC_SIZE && HitTest != HTBORDER)
        {
            SizingEdge = (HitTest >= HTLEFT && HitTest <= HTBOTTOMRIGHT) ? WMSZ_LEFT + (HitTest - HTLEFT) : 0;
            W32kSendMessage(Window, WM_SIZING, SizingEdge, (LPARAM)&Sizing, TRUE);
        }
        else
        {
            W32kSendMessage(Window, WM_MOVING, 0, (LPARAM)&Sizing, TRUE);
        }
        if (!W32kWindowAlive(Window))
            break;
        if (Dc != NULL)
            W32kDefDrawMovingFrame(Dc, Window, &Sizing, ThickFrame);
        else
            W32kDefSetSizeMovePos(Window, &Sizing, HitTest);
    }

    if (Moved && Dc != NULL && W32kWindowAlive(Window))
        W32kDefDrawMovingFrame(Dc, Window, &Sizing, ThickFrame);
    if ((PW32K_WINDOW)Input->MoveSize == Window || (PW32K_WINDOW)Input->Capture == Window)
        W32kSetCaptureModeLocked(Input, NULL, GUI_INMOVESIZE);
    if (Dc != NULL)
        W32kReleaseDc(Dc, FALSE);
    if (Parent != NULL)
        W32kThreadUnlock(&ParentLock);
    if (!W32kWindowAlive(Window))
    {
        W32kThreadUnlock(&Lock);
        return;
    }

    Rect = Sizing;
    W32kScreenToParentRect(Window, &Rect);
    if (W32kIsHooked(WH_CBT) &&
        W32kCallHooks(WH_CBT, HCBT_MOVESIZE, (WPARAM)W32kWindowHandle(Window), (LPARAM)&Rect, &Rect, sizeof(Rect),
                      NULL, 0) != 0)
        Moved = FALSE;
    if (Zone != 0 && Moved && W32kWindowAlive(Window) && !(Window->Style & (WS_MINIMIZE | WS_MAXIMIZE)))
        W32kDefDropInZone(Window, Zone, &Area, &MinMax, &Normal);
    if (W32kWindowAlive(Window))
        W32kSendMessage(Window, WM_EXITSIZEMOVE, 0, 0, FALSE);
    if (W32kWindowAlive(Window))
        W32kSendMessage(Window, W32K_WM_SETVISIBLE, !(Window->Style & WS_MINIMIZE), 0, FALSE);

    if (Moved && W32kWindowAlive(Window))
    {
        W32kForgetDepartedWindow(Window);
        /* Escape puts a window dragged in full back where it was */
        if (!Escaped)
        {
            if (!DragFull)
                W32kDefSetSizeMovePos(Window, &Sizing, HitTest);
        }
        else if (Style & WS_MAXIMIZE)
        {
            W32kShowWindow(Window, SW_MAXIMIZE);
        }
        else if (DragFull && Held != 0 && Window->Arrangement == 0 && !(Window->Style & (WS_MINIMIZE | WS_MAXIMIZE)))
        {
            Window->NormalRect = Normal;
            Window->Arrangement = (UCHAR)Held;
            W32kUpdateWindowView(Window);
            W32kSetWindowPos(Window, HWND_TOP, Original.left, Original.top, Original.right - Original.left,
                             Original.bottom - Original.top, 0);
        }
        else if (DragFull)
        {
            W32kSetWindowPos(Window, HWND_TOP, Original.left, Original.top, Original.right - Original.left,
                             Original.bottom - Original.top, HitTest == HTCAPTION ? SWP_NOSIZE : 0);
        }
    }
    /* A click on a minimized window shows its system menu */
    if (W32kWindowAlive(Window) && (Window->Style & WS_MINIMIZE) && !Moved && (Style & WS_SYSMENU))
        W32kSendMessage(Window, WM_SYSCOMMAND, SC_MOUSEMENU + HTSYSMENU, MAKELONG(Point.x, Point.y), FALSE);
    W32kThreadUnlock(&Lock);
}

static
VOID
W32kDefSizeMove(
    _Inout_ PW32K_WINDOW Window,
    _In_ WPARAM WParam)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_INPUT_QUEUE Input = (W32Thread != NULL) ? W32kThreadInput(W32Thread) : NULL;
    W32K_POOL_LOCK InputLock;

    ASSERT(W32kIsUserLockedExclusive());

    if (Input == NULL)
        return;
    /* AttachThreadInput during a callback takes the thread to another queue */
    W32kLockInputQueue(Input, &InputLock);
    W32kDefSizeMoveLocked(Window, WParam);
    W32kUnlockInputQueue(&InputLock);
}

static
VOID
W32kDefTrackCaptionButtonLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_ UINT HitTest,
    _In_ LPARAM LParam)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_INPUT_QUEUE Input = W32kDefCurrentInput();
    W32K_THREAD_LOCK Lock;
    BOOLEAN Pressed = TRUE;
    BOOLEAN Before;
    HMENU SystemMenu;
    UINT State;
    WPARAM Command;
    MSG Message;
    HDC Dc;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32Thread == NULL || Input == NULL || W32kWindowInput(Window) != Input)
        return;
    if ((HitTest == HTMINBUTTON && !(Window->Style & WS_MINIMIZEBOX)) ||
        (HitTest == HTMAXBUTTON && !(Window->Style & WS_MAXIMIZEBOX)))
        return;

    W32kThreadLock(Window, &Lock);
    SystemMenu = W32kGetSystemMenu(Window, FALSE);
    if (HitTest == HTCLOSE)
    {
        /* A missing, disabled or grayed close item turns the button off */
        State = W32kGetMenuState(SystemMenu, SC_CLOSE, MF_BYCOMMAND);
        if (SystemMenu == NULL || State == ~0u || (State & (MF_DISABLED | MF_GRAYED)))
        {
            W32kThreadUnlock(&Lock);
            return;
        }
    }
    else
    {
        State = W32kGetMenuState(SystemMenu, HitTest == HTMINBUTTON ? SC_MINIMIZE : SC_MAXIMIZE, MF_BYCOMMAND);
    }
    if (!W32kWindowAlive(Window))
    {
        W32kThreadUnlock(&Lock);
        return;
    }

    Dc = W32kGetDcEx(Window, NULL, W32K_DCX_USESTYLE | DCX_WINDOW);
    W32kSetCaptureLocked(Input, Window);
    if (Dc != NULL)
        W32kDrawCaptionButton(Window, Dc, HitTest, TRUE, FALSE);

    Message.pt.x = (SHORT)LOWORD(LParam);
    Message.pt.y = (SHORT)HIWORD(LParam);
    while (W32kWindowAlive(Window))
    {
        Before = Pressed;
        if (!W32kDefGetTrackMessage(W32Thread, WM_MOUSEFIRST, WM_MOUSELAST, &Message) || !W32kWindowAlive(Window))
            break;
        if (W32kCallMsgFilter(&Message, MSGF_MAX))
            continue;
        if (Message.message == WM_LBUTTONUP)
            break;
        if (Message.message != WM_MOUSEMOVE)
            continue;
        Pressed = W32kDefNcHitTest(Window, Message.pt) == (LRESULT)HitTest;
        if (Pressed != Before && Dc != NULL)
            W32kDrawCaptionButton(Window, Dc, HitTest, Pressed, FALSE);
    }

    if (Pressed && Dc != NULL && W32kWindowAlive(Window))
        W32kDrawCaptionButton(Window, Dc, HitTest, FALSE, FALSE);
    if ((PW32K_WINDOW)Input->Capture == Window)
        W32kSetCaptureLocked(Input, NULL);
    if (Dc != NULL)
        W32kReleaseDc(Dc, FALSE);

    if (Pressed && W32kWindowAlive(Window))
    {
        if (HitTest == HTCLOSE)
        {
            W32kSendMessage(Window, WM_SYSCOMMAND, SC_CLOSE, LParam, FALSE);
        }
        else if (State != ~0u)
        {
            if (HitTest == HTMINBUTTON)
                Command = (Window->Style & WS_MINIMIZE) ? SC_RESTORE : SC_MINIMIZE;
            else
                Command = (Window->Style & WS_MAXIMIZE) ? SC_RESTORE : SC_MAXIMIZE;
            W32kSendMessage(Window, WM_SYSCOMMAND, Command, MAKELONG(Message.pt.x, Message.pt.y), FALSE);
        }
    }
    W32kThreadUnlock(&Lock);
}

static
VOID
W32kDefTrackCaptionButton(
    _Inout_ PW32K_WINDOW Window,
    _In_ UINT HitTest,
    _In_ LPARAM LParam)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_INPUT_QUEUE Input = (W32Thread != NULL) ? W32kThreadInput(W32Thread) : NULL;
    W32K_POOL_LOCK InputLock;

    ASSERT(W32kIsUserLockedExclusive());

    if (Input == NULL)
        return;
    /* AttachThreadInput during a callback takes the thread to another queue */
    W32kLockInputQueue(Input, &InputLock);
    W32kDefTrackCaptionButtonLocked(Window, HitTest, LParam);
    W32kUnlockInputQueue(&InputLock);
}

static
LRESULT
W32kDefNcRButtonDownLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_INPUT_QUEUE Input = W32kDefCurrentInput();
    W32K_THREAD_LOCK Lock;
    LRESULT HitTest = (LRESULT)WParam;
    MSG Message;

    ASSERT(W32kIsUserLockedExclusive());

    if ((HitTest != HTCAPTION && HitTest != HTSYSMENU) || W32Thread == NULL || Input == NULL ||
        W32kWindowInput(Window) != Input)
        return 0;

    W32kThreadLock(Window, &Lock);
    W32kSetCaptureLocked(Input, Window);
    Message.pt.x = (SHORT)LOWORD(LParam);
    Message.pt.y = (SHORT)HIWORD(LParam);
    while (W32kWindowAlive(Window))
    {
        if (!W32kDefGetTrackMessage(W32Thread, WM_MOUSEFIRST, WM_MOUSELAST, &Message) || !W32kWindowAlive(Window))
            break;
        if (W32kCallMsgFilter(&Message, MSGF_MAX))
            continue;
        if (Message.message == WM_RBUTTONUP)
        {
            HitTest = W32kDefNcHitTest(Window, Message.pt);
            break;
        }
    }
    if ((PW32K_WINDOW)Input->Capture == Window)
        W32kSetCaptureLocked(Input, NULL);
    if (W32kWindowAlive(Window) && (HitTest == HTCAPTION || HitTest == HTSYSMENU))
        W32kSendMessage(Window, WM_CONTEXTMENU, (WPARAM)W32kWindowHandle(Window),
                        MAKELPARAM(Message.pt.x, Message.pt.y), FALSE);
    W32kThreadUnlock(&Lock);
    return 0;
}

static
LRESULT
W32kDefNcRButtonDown(
    _Inout_ PW32K_WINDOW Window,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_INPUT_QUEUE Input = (W32Thread != NULL) ? W32kThreadInput(W32Thread) : NULL;
    W32K_POOL_LOCK InputLock;
    LRESULT Result;

    ASSERT(W32kIsUserLockedExclusive());

    if (Input == NULL)
        return 0;
    /* AttachThreadInput during a callback takes the thread to another queue */
    W32kLockInputQueue(Input, &InputLock);
    Result = W32kDefNcRButtonDownLocked(Window, WParam, LParam);
    W32kUnlockInputQueue(&InputLock);
    return Result;
}

static
LRESULT
W32kDefNcButtonDblClick(
    _Inout_ PW32K_WINDOW Window,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    HMENU SystemMenu;
    UINT State;

    ASSERT(W32kIsUserLockedExclusive());

    /* A double click on an icon restores it */
    if (Window->Style & WS_MINIMIZE)
    {
        W32kSendMessage(Window, WM_SYSCOMMAND, SC_RESTORE, LParam, FALSE);
        return 0;
    }
    switch (WParam)
    {
        case HTCAPTION:
            if (Window->Style & WS_MAXIMIZEBOX)
                W32kSendMessage(Window, WM_SYSCOMMAND, (Window->Style & WS_MAXIMIZE) ? SC_RESTORE : SC_MAXIMIZE,
                                LParam, FALSE);
            break;

        case HTTOP:
        case HTBOTTOM:
            W32kToggleTallWindow(Window);
            break;

        case HTSYSMENU:
            SystemMenu = W32kGetSystemMenu(Window, FALSE);
            State = W32kGetMenuState(SystemMenu, SC_CLOSE, MF_BYCOMMAND);
            if (State == ~0u || (State & (MF_DISABLED | MF_GRAYED)) || !W32kWindowAlive(Window))
                break;
            W32kSendMessage(Window, WM_SYSCOMMAND, SC_CLOSE, LParam, FALSE);
            break;

        case HTMENU:
            W32kSendMessage(Window, WM_SYSCOMMAND, SC_MOUSEMENU + HTMENU, LParam, FALSE);
            break;

        case HTHSCROLL:
            W32kSendMessage(Window, WM_SYSCOMMAND, SC_HSCROLL + HTHSCROLL, LParam, FALSE);
            break;

        case HTVSCROLL:
            W32kSendMessage(Window, WM_SYSCOMMAND, SC_VSCROLL + HTVSCROLL, LParam, FALSE);
            break;

        default:
            break;
    }
    return 0;
}

static
LRESULT
W32kDefSetCursor(
    _Inout_ PW32K_WINDOW Window,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    W32K_SYSTEM_CURSOR Index = W32kSystemCursorArrow;
    W32K_THREAD_LOCK Lock;
    PW32K_INPUT_QUEUE Input;
    PW32K_USER_OBJECT Cursor;
    PW32K_WINDOW Parent;
    PW32K_WINDOW Target;
    LRESULT Result;

    ASSERT(W32kIsUserLockedExclusive());

    /* Except on the sizing border, the parent of a child window sets the cursor first */
    if ((Window->Style & WS_CHILD) && (LOWORD(LParam) < HTSIZEFIRST || LOWORD(LParam) > HTSIZELAST))
    {
        Parent = Window->Parent;
        if (Parent != NULL && !(Parent->Flags & W32K_WINDOW_DESKTOP))
        {
            W32kThreadLock(Parent, &Lock);
            Result = W32kSendMessage(Parent, WM_SETCURSOR, WParam, LParam, FALSE);
            W32kThreadUnlock(&Lock);
            if (Result != 0)
                return TRUE;
            if (!W32kWindowAlive(Window))
                return FALSE;
        }
    }
    Input = W32kDefCurrentInput();
    if (Input == NULL)
        return 0;

    switch ((SHORT)LOWORD(LParam))
    {
        case HTERROR:
            break;

        case HTCLIENT:
            Target = W32kValidateWindow((HWND)WParam);
            if (Target == NULL || Target->Class == NULL || Target->Class->Cursor == 0)
                return 0;
            Cursor = W32kValidateUserHandle((HANDLE)Target->Class->Cursor, W32kUserCursor);
            if (Cursor == NULL)
                return 0;
            W32kSetCursorObjectLocked(Input, Cursor);
            return 0;

        case HTLEFT:
        case HTRIGHT:
            Index = W32kSystemCursorSizeWe;
            break;

        case HTTOP:
        case HTBOTTOM:
            Index = W32kSystemCursorSizeNs;
            break;

        case HTTOPLEFT:
        case HTBOTTOMRIGHT:
            Index = W32kSystemCursorSizeNwse;
            break;

        case HTTOPRIGHT:
        case HTBOTTOMLEFT:
            Index = W32kSystemCursorSizeNesw;
            break;

        default:
            break;
    }
    W32kSetCursorObjectLocked(Input, W32kGetSystemCursor(Index));
    return 0;
}

static
LRESULT
W32kDefShowWindow(
    _Inout_ PW32K_WINDOW Window,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    W32K_THREAD_LOCK Lock;

    ASSERT(W32kIsUserLockedExclusive());

    /* Only the owner opening or closing moves an owned popup; ShowWindow itself passes 0 */
    if (LParam == 0 || Window->Owner == NULL)
        return 0;
    if (((Window->Style & WS_VISIBLE) != 0) == (WParam != 0))
        return 0;
    if (WParam != 0)
    {
        if (!(Window->Flags & W32K_WINDOW_HIDDEN_OWNED_POPUP))
            return 0;
        Window->Flags &= ~W32K_WINDOW_HIDDEN_OWNED_POPUP;
    }
    else
    {
        Window->Flags |= W32K_WINDOW_HIDDEN_OWNED_POPUP;
    }
    W32kThreadLock(Window, &Lock);
    W32kShowWindow(Window, WParam ? SW_SHOWNOACTIVATE : SW_HIDE);
    W32kThreadUnlock(&Lock);
    return 0;
}

static
LRESULT
W32kDefWindowPosChanging(
    _Inout_ PW32K_WINDOW Window,
    _In_ LPARAM LParam,
    _In_ BOOLEAN Kernel)
{
    WINDOWPOS *UserPos = (WINDOWPOS *)LParam;
    MINMAXINFO MinMax;
    WINDOWPOS Pos;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(W32kIsUserLockedExclusive());

    _SEH2_TRY
    {
        if (!Kernel)
            ProbeForRead(UserPos, sizeof(*UserPos), sizeof(ULONG_PTR));
        Pos = *UserPos;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status) || (Pos.flags & SWP_NOSIZE))
        return 0;
    if (!(Window->Style & WS_THICKFRAME) && (Window->Style & (WS_POPUP | WS_CHILD)))
        return 0;

    MinMax = W32kGetMinMaxInfo(Window);
    if (!W32kWindowAlive(Window))
        return 0;
    Pos.cx = min(Pos.cx, MinMax.ptMaxTrackSize.x);
    Pos.cy = min(Pos.cy, MinMax.ptMaxTrackSize.y);
    if (!(Window->Style & WS_MINIMIZE))
    {
        Pos.cx = max(Pos.cx, MinMax.ptMinTrackSize.x);
        Pos.cy = max(Pos.cy, MinMax.ptMinTrackSize.y);
    }
    _SEH2_TRY
    {
        if (!Kernel)
            ProbeForWrite(UserPos, sizeof(*UserPos), sizeof(ULONG_PTR));
        UserPos->cx = Pos.cx;
        UserPos->cy = Pos.cy;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return 0;
}

static
LRESULT
W32kDefSysCommand(
    _In_ PW32K_WINDOW Window,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    BOOLEAN Own = Window->Thread == W32kGetCurrentThread();
    W32K_THREAD_LOCK Lock;
    LRESULT Result = 0;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Style & WS_DISABLED)
        return 0;
    W32kThreadLock(Window, &Lock);
    if (W32kIsHooked(WH_CBT) && W32kCallHooks(WH_CBT, HCBT_SYSCOMMAND, WParam, LParam, NULL, 0, NULL, 0) != 0)
    {
        W32kThreadUnlock(&Lock);
        return 0;
    }
    if (!W32kWindowAlive(Window))
    {
        W32kThreadUnlock(&Lock);
        return 0;
    }

    switch (WParam & 0xFFF0)
    {
        case SC_CLOSE:
            Result = W32kSendMessage(Window, WM_CLOSE, 0, 0, FALSE);
            break;

        /* The loops of a menu and of a move take their input from the queue of the window */
        case SC_MOUSEMENU:
            if (Own)
                W32kTrackMouseMenuBar(Window, (INT)(WParam & 0x000F), (SHORT)LOWORD(LParam), (SHORT)HIWORD(LParam));
            break;

        case SC_KEYMENU:
            if (Own)
                W32kTrackKeyboardMenuBar(Window, WParam, (WCHAR)LParam);
            else if (Window->Thread != NULL)
                W32kPostMessage(W32kThreadQueue(Window->Thread), W32kWindowHandle(Window), WM_SYSCOMMAND, WParam, LParam);
            break;

        case SC_SIZE:
        case SC_MOVE:
            if (Own)
                W32kDefSizeMove(Window, WParam);
            break;

        case SC_MINIMIZE:
            W32kShowWindow(Window, SW_MINIMIZE);
            if (W32kWindowAlive(Window))
                W32kShowOwnedPopupsLocked(Window->Desktop, Window, FALSE);
            break;

        case SC_MAXIMIZE:
            if (Window->Style & WS_MINIMIZE)
                W32kShowOwnedPopupsLocked(Window->Desktop, Window, TRUE);
            /* A maximized window stays as it is, hidden too */
            if (W32kWindowAlive(Window) && (Window->Style & (WS_MAXIMIZE | WS_MINIMIZE)) != WS_MAXIMIZE)
                W32kShowWindow(Window, SW_MAXIMIZE);
            break;

        case SC_RESTORE:
            if (Window->Style & WS_MINIMIZE)
                W32kShowOwnedPopupsLocked(Window->Desktop, Window, TRUE);
            if (W32kWindowAlive(Window))
                W32kShowWindow(Window, SW_RESTORE);
            break;

        case SC_VSCROLL:
        case SC_HSCROLL:
        {
            POINT Point;

            if ((WParam & 0x000F) != (((WParam & 0xFFF0) == SC_HSCROLL) ? HTHSCROLL : HTVSCROLL))
                break;
            Point.x = (SHORT)LOWORD(LParam);
            Point.y = (SHORT)HIWORD(LParam);
            W32kTrackScrollBar(Window, ((WParam & 0xFFF0) == SC_HSCROLL) ? SB_HORZ : SB_VERT, Point);
            break;
        }

        case SC_HOTKEY:
        {
            PW32K_WINDOW Target = W32kValidateWindow((HWND)LParam);
            PW32K_WINDOW Popup;

            if (Target == NULL)
                break;
            /* The window's last active popup when there is one, else the window */
            Popup = (Target->LastActivePopup != NULL) ? W32kValidateWindow(Target->LastActivePopup) : NULL;
            if (Popup != NULL && (Popup->Style & WS_VISIBLE) && !(Popup->Style & WS_DISABLED))
                Target = Popup;
            W32kSetForegroundWindowLocked(Target, FALSE);
            break;
        }

        case SC_ARRANGE:
        case SC_NEXTWINDOW:
        case SC_PREVWINDOW:
            /* TODO: SC_ARRANGE and the window switches */
            break;

        case SC_TASKLIST:
            W32kShellNotify(Window, HSHELL_TASKMAN, 0, 0, 0, FALSE);
            break;

        case SC_MONITORPOWER:
            if (LParam == 2)
                W32kRequestConsoleDisplayState(PowerMonitorOff);
            else if (LParam == -1)
                W32kRequestConsoleDisplayState(PowerMonitorOn);
            break;

        case SC_SCREENSAVE:
            (VOID)W32kNotifyLogonProcess(W32K_LN_START_SCREENSAVE, 0);
            break;

        default:
            /* The commands of the application go back to user32 */
            Result = 1;
            break;
    }
    W32kThreadUnlock(&Lock);
    return Result;
}

static
LRESULT
W32kDefNcLButtonDown(
    _In_ PW32K_WINDOW Window,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Top;
    HDC Dc;

    ASSERT(W32kIsUserLockedExclusive());

    switch (WParam)
    {
        case HTCAPTION:
            /* The caption drag moves the window once its top-level window is in front */
            Top = Window;
            while ((Top->Style & (WS_POPUP | WS_CHILD)) == WS_CHILD && Top->Parent != NULL &&
                   !(Top->Parent->Flags & W32K_WINDOW_DESKTOP))
                Top = Top->Parent;
            W32kThreadLock(Window, &Lock);
            if (W32kSetForegroundWindowLocked(Top, TRUE) ||
                (W32kDefCurrentInput() != NULL && (PW32K_WINDOW)W32kDefCurrentInput()->Active == Top))
            {
                if (W32kWindowAlive(Window))
                    W32kSendMessage(Window, WM_SYSCOMMAND, SC_MOVE + HTCAPTION, LParam, FALSE);
            }
            W32kThreadUnlock(&Lock);
            break;

        case HTSYSMENU:
            if (!(Window->Style & WS_SYSMENU))
                break;
            W32kThreadLock(Window, &Lock);
            Dc = W32kGetDcEx(Window, NULL, W32K_DCX_USESTYLE | DCX_WINDOW);
            if (Dc != NULL)
            {
                W32kDrawNcSysButton(Window, Dc, TRUE);
                W32kReleaseDc(Dc, FALSE);
            }
            if (W32kWindowAlive(Window))
                W32kSendMessage(Window, WM_SYSCOMMAND, SC_MOUSEMENU + HTSYSMENU, LParam, FALSE);
            W32kThreadUnlock(&Lock);
            break;

        case HTMENU:
            W32kSendMessage(Window, WM_SYSCOMMAND, SC_MOUSEMENU + HTMENU, LParam, FALSE);
            break;

        case HTHSCROLL:
            W32kSendMessage(Window, WM_SYSCOMMAND, SC_HSCROLL + HTHSCROLL, LParam, FALSE);
            break;

        case HTVSCROLL:
            W32kSendMessage(Window, WM_SYSCOMMAND, SC_VSCROLL + HTVSCROLL, LParam, FALSE);
            break;

        case HTMINBUTTON:
        case HTMAXBUTTON:
        case HTCLOSE:
            W32kDefTrackCaptionButton(Window, (UINT)WParam, LParam);
            break;

        case HTLEFT:
        case HTRIGHT:
        case HTTOP:
        case HTTOPLEFT:
        case HTTOPRIGHT:
        case HTBOTTOM:
        case HTBOTTOMLEFT:
        case HTBOTTOMRIGHT:
            W32kSendMessage(Window, WM_SYSCOMMAND, SC_SIZE + WParam - (HTLEFT - WMSZ_LEFT), LParam, FALSE);
            break;

        default:
            break;
    }
    return 0;
}

static
LRESULT
W32kDefSysChar(
    _In_ PW32K_WINDOW Window,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN Ansi)
{
    PW32K_THREAD W32Thread;
    PW32K_QUEUE Queue;
    WCHAR Character;
    CHAR Narrow;
    ULONG Bytes;

    ASSERT(W32kIsUserLockedExclusive());

    if (WParam == L'\r' && (Window->Style & WS_MINIMIZE))
    {
        W32Thread = W32kGetCurrentThread();
        Queue = (W32Thread != NULL) ? W32kThreadQueue(W32Thread) : NULL;
        if (Queue != NULL)
            W32kPostMessage(Queue, W32kWindowHandle(Window), WM_SYSCOMMAND, SC_RESTORE, 0);
        return 0;
    }
    if ((HIWORD(LParam) & KF_ALTDOWN) && WParam != 0)
    {
        Character = (WCHAR)WParam;
        if (Ansi)
        {
            Narrow = (CHAR)WParam;
            Character = UNICODE_NULL;
            if (!NT_SUCCESS(RtlMultiByteToUnicodeN(&Character, sizeof(Character), &Bytes, &Narrow, 1)))
                return 0;
        }
        if (Character == L'\t' || Character == L'\x1b')
            return 0;
        if (Character == L' ' && (Window->Style & WS_CHILD) && Window->Parent != NULL)
            W32kSendMessage(Window->Parent, WM_SYSCHAR, Character, LParam, FALSE);
        else
            W32kSendMessage(Window, WM_SYSCOMMAND, SC_KEYMENU, Character, FALSE);
    }
    return 0;
}

static
VOID
W32kDefInputLangChange(
    _In_ PW32K_WINDOW Window,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Child;
    W32K_POOL_LOCK ChildrenLock;
    HWND *Children = NULL;
    ULONG Count;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    Count = W32kSnapshotChildren(Window, &Children, &ChildrenLock);
    for (Index = 0; Index < Count; Index++)
    {
        Child = W32kValidateWindow(Children[Index]);
        if (!W32kWindowAlive(Child) || Child->Parent != Window)
            continue;
        W32kThreadLock(Child, &Lock);
        W32kSendMessage(Child, WM_INPUTLANGCHANGE, WParam, LParam, FALSE);
        W32kThreadUnlock(&Lock);
        if (!W32kWindowAlive(Window))
            break;
    }
    if (Children != NULL)
        W32kFreeSnapshot(Children, &ChildrenLock);
}

static
VOID
W32kDefSendUiState(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ UINT Action,
    _In_ UINT States)
{
    W32K_THREAD_LOCK Lock;

    ASSERT(W32kIsUserLockedExclusive());

    W32kThreadLock(Window, &Lock);
    W32kSendMessage(Window, Message, MAKEWPARAM(Action, States), 0, FALSE);
    W32kThreadUnlock(&Lock);
}

/* WM_CHANGEUISTATE climbs to the top-level window, which hands WM_UPDATEUISTATE down to every window below it */
static
VOID
W32kDefUiState(
    _Inout_ PW32K_WINDOW Window,
    _In_ BOOLEAN Update,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    UINT Action = LOWORD(WParam);
    UINT States = HIWORD(WParam);
    W32K_POOL_LOCK ChildrenLock;
    HWND *Children = NULL;
    PW32K_WINDOW Child;
    UINT Next;
    ULONG Count;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    if (LParam != 0 || (States & ~(UISF_HIDEFOCUS | UISF_HIDEACCEL | UISF_ACTIVE)) != 0 ||
        W32kGetSystemParameterLocked(SPI_GETKEYBOARDCUES) != 0)
    {
        return;
    }
    if (Action == UIS_INITIALIZE)
    {
        Action = W32kLastInputWasMouse() ? UIS_SET : UIS_CLEAR;
        States = UISF_HIDEFOCUS | UISF_HIDEACCEL;
    }
    if (Action == UIS_SET)
        Next = Window->UiState | States;
    else if (Action == UIS_CLEAR)
        Next = Window->UiState & ~States;
    else
        return;

    if (!Update)
    {
        if (Next == Window->UiState)
            return;
        if ((Window->Style & (WS_CHILD | WS_POPUP)) == WS_CHILD && Window->Parent != NULL)
            W32kDefSendUiState(Window->Parent, WM_CHANGEUISTATE, Action, States);
        else
            W32kDefSendUiState(Window, WM_UPDATEUISTATE, Action, States);
        return;
    }

    Window->UiState = (UCHAR)Next;
    Count = W32kSnapshotChildren(Window, &Children, &ChildrenLock);
    for (Index = 0; Index < Count && W32kWindowAlive(Window); Index++)
    {
        Child = W32kValidateWindow(Children[Index]);
        if (W32kWindowAlive(Child) && Child->Parent == Window)
            W32kDefSendUiState(Child, WM_UPDATEUISTATE, Action, States);
    }
    if (Children != NULL)
        W32kFreeSnapshot(Children, &ChildrenLock);
}

/* The client part of WM_PRINT, drawn through the window's own messages; each shown child prints clipped to its window rectangle */
static
VOID
W32kDefPrintClient(
    _Inout_ PW32K_WINDOW Window,
    _In_ HDC Dc,
    _In_ LPARAM Flags)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Child;
    W32K_POOL_LOCK ChildrenLock;
    HWND *Children = NULL;
    POINT Origin;
    HRGN Saved;
    ULONG Count;
    ULONG Index;
    INT HadClip;
    RECT Rect;

    ASSERT(W32kIsUserLockedExclusive());

    if (Flags & PRF_ERASEBKGND)
        W32kSendMessage(Window, WM_ERASEBKGND, (WPARAM)Dc, 0, FALSE);
    if (!(Flags & PRF_CLIENT) || !W32kWindowAlive(Window))
        return;
    W32kSendMessage(Window, WM_PRINTCLIENT, (WPARAM)Dc, Flags, FALSE);
    if (!(Flags & PRF_CHILDREN) || !W32kWindowAlive(Window))
        return;

    Saved = NtGdiCreateRectRgn(0, 0, 0, 0);
    if (Saved == NULL)
        return;
    Count = W32kSnapshotChildren(Window, &Children, &ChildrenLock);
    for (Index = 0; Index < Count && W32kWindowAlive(Window); Index++)
    {
        Child = W32kValidateWindow(Children[Index]);
        if (!W32kWindowAlive(Child) || Child->Parent != Window || !(Child->Style & WS_VISIBLE))
            continue;
        Rect = Child->WindowRect;
        W32kScreenToClientRect(Window, &Rect);
        HadClip = NtGdiGetRandomRgn(Dc, Saved, W32K_RANDOM_RGN_MIRROR_RTL | 1);
        NtGdiIntersectClipRect(Dc, Rect.left, Rect.top, Rect.right, Rect.bottom);
        if (!W32kKSetViewportOrg(Dc, 0, 0, &Origin))
            break;
        W32kKSetViewportOrg(Dc, Origin.x + Rect.left, Origin.y + Rect.top, NULL);
        W32kThreadLock(Child, &Lock);
        W32kSendMessage(Child, WM_PRINT, (WPARAM)Dc, PRF_NONCLIENT | PRF_CLIENT | PRF_ERASEBKGND | PRF_CHILDREN, FALSE);
        W32kThreadUnlock(&Lock);
        W32kKSetViewportOrg(Dc, Origin.x, Origin.y, NULL);
        if (HadClip == 0)
            NtGdiExtSelectClipRgn(Dc, NULL, RGN_COPY);
        else if (HadClip == 1)
            NtGdiExtSelectClipRgn(Dc, Saved, RGN_COPY);
    }
    if (Children != NULL)
        W32kFreeSnapshot(Children, &ChildrenLock);
    NtGdiDeleteObjectApp(Saved);
}

/* WM_PRINT: with PRF_NONCLIENT the frame is drawn at the DC origin and the client part at its place inside it */
static
LRESULT
W32kDefPrint(
    _Inout_ PW32K_WINDOW Window,
    _In_ HDC Dc,
    _In_ LPARAM Flags)
{
    POINT Origin;
    HRGN Saved;
    INT HadClip;
    INT Level;
    RECT Client;

    ASSERT(W32kIsUserLockedExclusive());

    if ((Flags & PRF_CHECKVISIBLE) && !W32kIsWindowShown(Window))
        return 0;
    /* TODO: PRF_OWNED, the owned windows drawn into the DC */
    if (!(Flags & PRF_NONCLIENT))
    {
        W32kDefPrintClient(Window, Dc, Flags);
        return 1;
    }

    Level = NtGdiSaveDC(Dc);
    if (Level != 0)
    {
        W32kDrawWindowFrame(Window, Dc);
        NtGdiRestoreDC(Dc, Level);
    }
    if (!W32kWindowAlive(Window))
        return 1;
    Saved = NtGdiCreateRectRgn(0, 0, 0, 0);
    if (Saved == NULL)
        return 1;
    Client.left = Window->ClientRect.left - Window->WindowRect.left;
    Client.top = Window->ClientRect.top - Window->WindowRect.top;
    Client.right = Window->ClientRect.right - Window->WindowRect.left;
    Client.bottom = Window->ClientRect.bottom - Window->WindowRect.top;
    HadClip = NtGdiGetRandomRgn(Dc, Saved, W32K_RANDOM_RGN_MIRROR_RTL | 1);
    NtGdiIntersectClipRect(Dc, Client.left, Client.top, Client.right, Client.bottom);
    if (W32kKSetViewportOrg(Dc, 0, 0, &Origin))
    {
        W32kKSetViewportOrg(Dc, Origin.x + Client.left, Origin.y + Client.top, NULL);
        W32kDefPrintClient(Window, Dc, Flags);
        W32kKSetViewportOrg(Dc, Origin.x, Origin.y, NULL);
    }
    if (HadClip == 0)
        NtGdiExtSelectClipRgn(Dc, NULL, RGN_COPY);
    else if (HadClip == 1)
        NtGdiExtSelectClipRgn(Dc, Saved, RGN_COPY);
    NtGdiDeleteObjectApp(Saved);
    return 1;
}

static
PW32K_WINDOW
W32kDefGetParent(
    _In_ PW32K_WINDOW Window)
{
    if (Window->Style & WS_POPUP)
        return Window->Owner;
    if (Window->Style & WS_CHILD)
        return Window->Parent;
    return NULL;
}

static
LRESULT
W32kDefSendTo(
    _In_opt_ PW32K_WINDOW Target,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN KernelLParam)
{
    W32K_THREAD_LOCK Lock;
    LRESULT Result;

    ASSERT(W32kIsUserLockedExclusive());

    if (Target == NULL || (Target->Flags & W32K_WINDOW_DESKTOP))
        return 0;
    W32kThreadLock(Target, &Lock);
    Result = W32kSendMessage(Target, Message, WParam, LParam, KernelLParam);
    W32kThreadUnlock(&Lock);
    return Result;
}

/* The IME messages go to the default IME window of the window's thread, except from the IME's own windows */
static
LRESULT
W32kDefSendToImeWindow(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    PW32K_WINDOW ImeWindow;

    ASSERT(W32kIsUserLockedExclusive());

    ImeWindow = W32kValidateWindow(W32kDefaultImeWindow(Window->Thread));
    if (ImeWindow == NULL || ImeWindow == Window || ImeWindow == W32kDefGetParent(Window))
        return 0;
    return W32kDefSendTo(ImeWindow, Message, WParam, LParam, FALSE);
}

/* WM_SETREDRAW only sets or clears WS_VISIBLE: the window stays where it is on the screen */
static
VOID
W32kDefSetRedraw(
    _Inout_ PW32K_WINDOW Window,
    _In_ BOOLEAN Redraw)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (Redraw)
    {
        Window->Style |= WS_VISIBLE;
    }
    else
    {
        W32kRedrawWindow(Window, NULL, RDW_ALLCHILDREN | RDW_VALIDATE);
        Window->Style &= ~WS_VISIBLE;
    }
    W32kUpdateWindowView(Window);
    W32kInvalidateDces();
}

static
LRESULT
W32kDefGetTitleBarInfo(
    _In_ PW32K_WINDOW Window,
    _Inout_opt_ PTITLEBARINFOEX UserInfo,
    _In_ BOOLEAN KernelLParam)
{
    TITLEBARINFOEX Info;
    NTSTATUS Status = STATUS_SUCCESS;
    DWORD Size = 0;

    if (UserInfo == NULL)
        return FALSE;
    W32kGetTitleBarInfo(Window, &Info);
    _SEH2_TRY
    {
        if (!KernelLParam)
            ProbeForWrite(UserInfo, sizeof(*UserInfo), 1);
        Size = UserInfo->cbSize;
        if (Size == sizeof(Info))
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
    if (Size != sizeof(Info))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    return TRUE;
}

static
VOID
W32kSendWindowHelp(
    _Inout_ PW32K_WINDOW Window)
{
    HELPINFO Help;

    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(&Help, sizeof(Help));
    Help.cbSize = sizeof(Help);
    Help.iContextType = HELPINFO_WINDOW;
    if ((Window->Style & (WS_POPUP | WS_CHILD)) == WS_CHILD)
        Help.iCtrlId = (INT)Window->Id;
    Help.hItemHandle = W32kWindowHandle(Window);
    Help.dwContextId = Window->ContextHelpId;
    W32kGetCursorPosition(&Help.MousePos);
    W32kSendMessage(Window, WM_HELP, 0, (LPARAM)&Help, TRUE);
}

LRESULT
W32kDefWindowProc(
    _Inout_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN Ansi,
    _In_ BOOLEAN KernelLParam)
{
    PW32K_MENU_STATE State;
    PW32K_INPUT_QUEUE Input;
    PW32K_WINDOW Root;
    LRESULT HitTest;
    POINT Point;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if ((Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) || !W32kDefWindowProcActs(Message))
        return 0;

    switch (Message)
    {
        case WM_NCCREATE:
            return W32kDefNcCreate(Window, LParam, Ansi, KernelLParam);

        case WM_NCCALCSIZE:
            return W32kDefNcCalcSize(Window, WParam, LParam, KernelLParam);

        case WM_NCHITTEST:
            Point.x = (SHORT)LOWORD(LParam);
            Point.y = (SHORT)HIWORD(LParam);
            return W32kDefNcHitTest(Window, Point);

        case WM_NCPAINT:
            return W32kDefNcPaint(Window, (HRGN)WParam);

        case WM_NCMOUSEMOVE:
            W32kScrollNcMouseMove(Window, WParam, LParam);
            return 0;

        case WM_NCMOUSELEAVE:
            W32kScrollNcMouseLeave(Window);
            return 0;

        case WM_NCPOINTERDOWN:
        case WM_NCPOINTERUPDATE:
        case WM_NCPOINTERUP:
        case WM_POINTERDOWN:
        case WM_POINTERUPDATE:
        case WM_POINTERUP:
        case WM_POINTERWHEEL:
        case WM_POINTERHWHEEL:
            W32kDefPointerMessage(Window, Message, WParam);
            return 0;

        case WM_SETICON:
        {
            HICON Previous = W32kSetWindowIcon(Window, WParam, (HICON)LParam);

            if ((Window->Style & WS_CAPTION) == WS_CAPTION)
                W32kDefNcPaint(Window, (HRGN)1);
            return (LRESULT)Previous;
        }

        case WM_GETICON:
            return (LRESULT)W32kGetWindowIcon(Window, WParam);

        case WM_SETHOTKEY:
            return W32kSetWindowHotKeyLocked(Window, WParam);

        case WM_GETHOTKEY:
            return W32kGetWindowHotKeyLocked(Window);

        case WM_WINDOWPOSCHANGED:
            if (LParam == 0)
                return 0;
            return W32kDefWindowPosChanged(Window, LParam, KernelLParam);

        case WM_GETTEXTLENGTH:
            return W32kDefGetTextLength(Window, Ansi);

        case WM_GETTEXT:
            return W32kDefGetText(Window, WParam, (PVOID)LParam, Ansi, KernelLParam);

        case WM_SETTEXT:
            return W32kDefSetText(Window, (LPCVOID)LParam, Ansi, KernelLParam, WParam == W32K_SETTEXT_QUIET);

        case WM_NCDESTROY:
            if (Window->Thread == W32kGetCurrentThread())
                W32kSetWindowText(Window, NULL);
            return 0;

        case WM_CLOSE:
            if (Window->Thread == W32kGetCurrentThread())
                W32kDestroyWindow(Window);
            else
                W32kSetLastError(ERROR_ACCESS_DENIED);
            return 0;

        case WM_SYSCOMMAND:
            State = W32kDefMenuState();
            if (State != NULL)
            {
                State->SysKey = FALSE;
                State->F10Key = FALSE;
            }
            return W32kDefSysCommand(Window, WParam, LParam);

        case WM_CONTEXTMENU:
            if (Window->Style & WS_CHILD)
            {
                if (Window->Parent != NULL)
                    W32kSendMessage(Window->Parent, Message, (WPARAM)W32kWindowHandle(Window), LParam, FALSE);
                return 0;
            }
            Point.x = (SHORT)LOWORD(LParam);
            Point.y = (SHORT)HIWORD(LParam);
            HitTest = W32kDefNcHitTest(Window, Point);
            /* A right click on the caption or on its minimize button shows the system menu */
            if (HitTest == HTCAPTION || HitTest == HTSYSMENU || HitTest == HTMINBUTTON)
                W32kDefTrackSystemMenu(Window, Point.x, Point.y);
            return 0;

        case W32K_WM_POPUPSYSTEMMENU:
            W32kDefTrackSystemMenu(Window, (SHORT)LOWORD(LParam), (SHORT)HIWORD(LParam));
            return 0;

        case WM_NCLBUTTONDOWN:
            return W32kDefNcLButtonDown(Window, WParam, LParam);

        case WM_RBUTTONUP:
            Point.x = (SHORT)LOWORD(LParam);
            Point.y = (SHORT)HIWORD(LParam);
            W32kClientToScreenPoint(Window, &Point);
            W32kSendMessage(Window, WM_CONTEXTMENU, (WPARAM)W32kWindowHandle(Window), MAKELPARAM(Point.x, Point.y), FALSE);
            return 0;

        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
            State = W32kDefMenuState();
            if (State != NULL)
            {
                State->SysKey = FALSE;
                State->F10Key = FALSE;
            }
            return 0;

        case WM_KEYDOWN:
            State = W32kDefMenuState();
            if (WParam == VK_F10 && State != NULL)
                State->F10Key = TRUE;
            return 0;

        case WM_SYSKEYDOWN:
            State = W32kDefMenuState();
            if (State == NULL)
                return 0;
            if (HIWORD(LParam) & KF_ALTDOWN)
            {
                /* Alt pressed and released alone opens the menu bar */
                State->SysKey = (WParam == VK_MENU || WParam == VK_LMENU || WParam == VK_RMENU) && !State->SysKey;
                State->F10Key = FALSE;
                if (WParam == VK_F4)
                {
                    Root = (PW32K_WINDOW)W32kThreadInput(W32kGetCurrentThread())->Active;
                    if (Root != NULL && (Root->Class == NULL || !(Root->Class->Style & CS_NOCLOSE)) &&
                        Root->Thread != NULL && W32kThreadQueue(Root->Thread) != NULL)
                    {
                        W32kPostMessage(W32kThreadQueue(Root->Thread), W32kWindowHandle(Root), WM_SYSCOMMAND, SC_CLOSE, 0);
                    }
                }
            }
            else if (WParam == VK_F10)
            {
                if (W32kDefShiftDown())
                    W32kSendMessage(Window, WM_CONTEXTMENU, (WPARAM)W32kWindowHandle(Window), -1, FALSE);
                State = W32kDefMenuState();
                if (State != NULL)
                    State->F10Key = TRUE;
            }
            else if (WParam == VK_ESCAPE && W32kDefShiftDown())
            {
                W32kSendMessage(Window, WM_SYSCOMMAND, SC_KEYMENU, L' ', FALSE);
            }
            return 0;

        case WM_KEYUP:
        case WM_SYSKEYUP:
            State = W32kDefMenuState();
            if (State == NULL)
                return 0;
            if (((WParam == VK_MENU || WParam == VK_LMENU || WParam == VK_RMENU) && State->SysKey) ||
                (WParam == VK_F10 && State->F10Key))
            {
                State->SysKey = FALSE;
                State->F10Key = FALSE;
                W32kSendMessage(W32kRootWindow(Window), WM_SYSCOMMAND, SC_KEYMENU, 0, FALSE);
            }
            State = W32kDefMenuState();
            if (State != NULL)
            {
                State->SysKey = FALSE;
                State->F10Key = FALSE;
            }
            return 0;

        case WM_SYSCHAR:
            State = W32kDefMenuState();
            if (State != NULL)
                State->SysKey = FALSE;
            return W32kDefSysChar(Window, WParam, LParam, Ansi);

        case WM_CANCELMODE:
            State = W32kDefMenuState();
            if (State != NULL)
                State->SysKey = FALSE;
            W32kEndMenuForWindow(Window);
            Input = W32kWindowInput(Window);
            if (Input != NULL && (PW32K_WINDOW)Input->Capture == Window && Input->MenuOwner == NULL)
                W32kSetCaptureLocked(Input, NULL);
            return 0;

        case WM_NCACTIVATE:
            return W32kDefNcActivate(Window, WParam, LParam);

        case WM_ACTIVATE:
            if (LOWORD(WParam) != WA_INACTIVE && !(Window->Style & WS_MINIMIZE))
                W32kSetFocus(Window);
            return 0;

        case WM_MOUSEACTIVATE:
            if ((Window->Style & WS_CHILD) && Window->Parent != NULL)
            {
                LRESULT Result = W32kSendMessage(Window->Parent, WM_MOUSEACTIVATE, WParam, LParam, FALSE);
                if (Result != 0)
                    return Result;
            }
            return (LOWORD(LParam) == HTCAPTION && HIWORD(LParam) == WM_LBUTTONDOWN) ? MA_NOACTIVATE : MA_ACTIVATE;

        case WM_QUERYENDSESSION:
        case WM_QUERYOPEN:
            return TRUE;

        case WM_NOTIFYFORMAT:
            return (Window->Flags & W32K_WINDOW_UNICODE) ? NFR_UNICODE : NFR_ANSI;

        case WM_ERASEBKGND:
        case WM_ICONERASEBKGND:
        {
            W32K_THREAD_LOCK WindowLock;
            RECT Client;
            LRESULT Filled = 0;

            if (Window->Class == NULL || Window->Class->Background == 0)
                return 0;
            Client.left = 0;
            Client.top = 0;
            Client.right = Window->ClientRect.right - Window->ClientRect.left;
            Client.bottom = Window->ClientRect.bottom - Window->ClientRect.top;
            W32kThreadLock(Window, &WindowLock);
            W32kLeaveUser();
            W32kMergeFramesUnder((HDC)WParam, &Client);
            W32kEnterUserExclusive();
            if (W32kWindowAlive(Window) && Window->Class != NULL && Window->Class->Background != 0)
            {
                Filled = W32kFillDcBackground((HDC)WParam, (Window->Class->Style & CS_PARENTDC) ? &Client : NULL,
                                              Window->Class->Background);
            }
            W32kThreadUnlock(&WindowLock);
            return Filled;
        }

        case WM_PAINT:
        {
            W32K_THREAD_LOCK WindowLock;
            PAINTSTRUCT Paint;
            HDC Dc;

            W32kThreadLock(Window, &WindowLock);
            Dc = W32kBeginPaint(Window, &Paint);
            if (Dc != NULL && (Window->Style & WS_MINIMIZE) && Window->Class->Icon != 0)
            {
                W32kDrawIcon(Dc,
                             (Window->ClientRect.right - Window->ClientRect.left - W32kGetSystemMetric(SM_CXICON)) / 2,
                             (Window->ClientRect.bottom - Window->ClientRect.top - W32kGetSystemMetric(SM_CYICON)) / 2,
                             (HICON)Window->Class->Icon, 0, 0, 0, NULL, DI_NORMAL | DI_DEFAULTSIZE);
            }
            if (Dc != NULL)
                W32kEndPaint(Window, Dc);
            W32kThreadUnlock(&WindowLock);
            return 0;
        }

        case WM_SYNCPAINT:
            W32kRedrawWindow(Window, NULL, RDW_ERASENOW | RDW_ERASE | RDW_ALLCHILDREN);
            return 0;

        case WM_PRINT:
        {
            W32K_THREAD_LOCK WindowLock;
            LRESULT Result;

            W32kThreadLock(Window, &WindowLock);
            Result = W32kDefPrint(Window, (HDC)WParam, LParam);
            W32kThreadUnlock(&WindowLock);
            return Result;
        }

        case WM_SETCURSOR:
            return W32kDefSetCursor(Window, WParam, LParam);

        case WM_SHOWWINDOW:
            return W32kDefShowWindow(Window, WParam, LParam);

        case WM_WINDOWPOSCHANGING:
            if (LParam == 0)
                return 0;
            return W32kDefWindowPosChanging(Window, LParam, KernelLParam);

        case WM_NCRBUTTONDOWN:
            return W32kDefNcRButtonDown(Window, WParam, LParam);

        case WM_LBUTTONDBLCLK:
            return W32kDefNcButtonDblClick(Window, HTCLIENT, LParam);

        case WM_NCLBUTTONDBLCLK:
            return W32kDefNcButtonDblClick(Window, WParam, LParam);

        case WM_NCRBUTTONUP:
            return 0;

        case WM_SETREDRAW:
            W32kDefSetRedraw(Window, WParam != 0);
            return 0;

        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
            if (Window->Style & WS_CHILD)
                return W32kDefSendTo(Window->Parent, Message, WParam, LParam, FALSE);
            return 0;

        case W32K_WM_KEYF1:
            W32kSendWindowHelp(Window);
            return 0;

        case WM_HELP:
            W32kDefSendTo(W32kDefGetParent(Window), WM_HELP, WParam, LParam, KernelLParam);
            return 0;

        case WM_VKEYTOITEM:
        case WM_CHARTOITEM:
            return -1;

        case WM_IME_SETCONTEXT:
        case WM_IME_COMPOSITION:
        case WM_IME_STARTCOMPOSITION:
        case WM_IME_ENDCOMPOSITION:
        case WM_IME_NOTIFY:
            return W32kDefSendToImeWindow(Window, Message, WParam, LParam);

        case WM_APPCOMMAND:
            if ((Window->Style & WS_CHILD) && Window->Parent != NULL)
                W32kSendMessage(Window->Parent, WM_APPCOMMAND, WParam, LParam, FALSE);
            else
                W32kShellNotify(Window, HSHELL_APPCOMMAND, WParam, LParam, LParam, FALSE);
            return 0;

        case WM_XBUTTONUP:
        case WM_NCXBUTTONUP:
            if (HIWORD(WParam) == XBUTTON1 || HIWORD(WParam) == XBUTTON2)
                W32kSendMessage(Window, WM_APPCOMMAND, (WPARAM)W32kWindowHandle(Window),
                                MAKELPARAM(LOWORD(WParam), FAPPCOMMAND_MOUSE | HIWORD(WParam)), FALSE);
            return 0;

        case WM_INPUTLANGCHANGEREQUEST:
            if (W32kGetCurrentThread() != NULL)
                W32kActivateKeyboardLayoutLocked(W32kGetCurrentThread(), (HKL)LParam, 0);
            return 0;

        case WM_INPUTLANGCHANGE:
            W32kDefInputLangChange(Window, WParam, LParam);
            return 0;

        case WM_CHANGEUISTATE:
        case WM_UPDATEUISTATE:
            W32kDefUiState(Window, Message == WM_UPDATEUISTATE, WParam, LParam);
            return 0;

        case WM_QUERYUISTATE:
            return Window->UiState;

        case WM_CTLCOLORMSGBOX:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSCROLLBAR:
        case WM_CTLCOLORSTATIC:
            return (LRESULT)W32kDefControlColor((HDC)WParam, Message - WM_CTLCOLORMSGBOX);

        case W32K_WM_CTLCOLOR:
            return (LRESULT)W32kDefControlColor((HDC)WParam, min(HIWORD(LParam), CTLCOLOR_STATIC));

        case WM_GETTITLEBARINFOEX:
            return W32kDefGetTitleBarInfo(Window, (PTITLEBARINFOEX)LParam, KernelLParam);

        default:
            ASSERT(FALSE);
            return 0;
    }
}
