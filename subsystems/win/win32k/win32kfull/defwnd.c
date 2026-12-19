/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The default window procedure
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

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
    _In_ BOOLEAN Kernel)
{
    UNICODE_STRING Text;
    BOOLEAN Done;

    if (!NT_SUCCESS(W32kCaptureText(Source, Ansi, Kernel, &Text)))
        return FALSE;
    Done = W32kSetWindowText(Window, Text.Buffer != NULL ? &Text : NULL);
    W32kFreeText(&Text);
    /* TODO: repaint the caption of a WS_CAPTION window */
    return Done;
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

    if (LParam == 0)
        return TRUE;

    _SEH2_TRY
    {
        if (!Kernel)
            ProbeForRead((PVOID)LParam, sizeof(CREATESTRUCTW), sizeof(ULONG_PTR));
        Name = ((const CREATESTRUCTW *)LParam)->lpszName;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return FALSE;

    /* TODO: the scroll bars of WS_HSCROLL and WS_VSCROLL windows */
    if (Name != NULL && !W32kDefSetText(Window, Name, Ansi, Kernel))
        return FALSE;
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
    PRECT Target = (PRECT)LParam;
    NTSTATUS Status = STATUS_SUCCESS;
    RECT Rect;

    if (LParam == 0)
        return 0;
    _SEH2_TRY
    {
        if (!Kernel)
            ProbeForWrite(Target, sizeof(RECT), sizeof(ULONG));
        Rect = *Target;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return 0;

    W32kNcCalcClientRect(Window, WParam != 0, &Rect);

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
    LONG OriginX = 0;
    LONG OriginY = 0;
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

    if (Window->Parent != NULL)
    {
        OriginX = Window->Parent->ClientRect.left;
        OriginY = Window->Parent->ClientRect.top;
    }
    Client = Window->ClientRect;
    W32kOffsetRect(&Client, -OriginX, -OriginY);

    if (!(Flags & W32K_SWP_NOCLIENTMOVE))
    {
        W32kSendMessage(Window, WM_MOVE, 0, MAKELONG(Client.left, Client.top), FALSE);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return 0;
    }
    if (!(Flags & W32K_SWP_NOCLIENTSIZE) || (Flags & W32K_SWP_STATECHANGED))
    {
        if (Window->Style & WS_MINIMIZE)
            W32kSendMessage(Window, WM_SIZE, SIZE_MINIMIZED, 0, FALSE);
        else
            W32kSendMessage(Window, WM_SIZE, (Window->Style & WS_MAXIMIZE) ? SIZE_MAXIMIZED : SIZE_RESTORED,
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

    return Queue != NULL && Queue->Input != NULL && (W32kGetKeyState(Queue->Input, VK_SHIFT) & 0x8000) != 0;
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
        W32kTrackPopupMenu(Menu, TPM_LEFTBUTTON | TPM_RIGHTBUTTON, X, Y, Handle);
}

static
LRESULT
W32kDefSysCommand(
    _In_ PW32K_WINDOW Window,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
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

        case SC_MOUSEMENU:
            W32kTrackMouseMenuBar(Window, (INT)(WParam & 0x000F), (SHORT)LOWORD(LParam), (SHORT)HIWORD(LParam));
            break;

        case SC_KEYMENU:
            W32kTrackKeyboardMenuBar(Window, WParam, (WCHAR)LParam);
            break;

        case SC_SIZE:
        case SC_MOVE:
        case SC_MINIMIZE:
        case SC_MAXIMIZE:
        case SC_RESTORE:
        case SC_VSCROLL:
        case SC_HSCROLL:
        case SC_HOTKEY:
        case SC_ARRANGE:
        case SC_NEXTWINDOW:
        case SC_PREVWINDOW:
            /* TODO: the move and size loop, minimize, maximize, restore, the scroll bar tracking and the window switches */
            break;

        default:
            /* SC_TASKLIST, SC_SCREENSAVE and the commands of the application go back to user32 */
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
    HDC Dc;

    ASSERT(W32kIsUserLockedExclusive());

    switch (WParam)
    {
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
            W32kSendMessage(Window, WM_SYSCOMMAND, SC_MOUSEMENU, LParam, FALSE);
            break;

        default:
            /* TODO: the caption drag, the frame sizing, the scroll bars and the caption buttons */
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
    else if (WParam != L'\x1b')
    {
        /* TODO: MessageBeep(0) for a system character that is no menu key */
    }
    return 0;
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

    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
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

        case WM_SETICON:
        {
            HICON Previous = W32kSetWindowIcon(Window, WParam, (HICON)LParam);

            if ((Window->Style & WS_CAPTION) == WS_CAPTION)
                W32kDefNcPaint(Window, (HRGN)1);
            return (LRESULT)Previous;
        }

        case WM_GETICON:
            return (LRESULT)W32kGetWindowIcon(Window, WParam);

        case WM_WINDOWPOSCHANGED:
            if (LParam == 0)
                return 0;
            return W32kDefWindowPosChanged(Window, LParam, KernelLParam);

        case WM_GETTEXTLENGTH:
            return W32kDefGetTextLength(Window, Ansi);

        case WM_GETTEXT:
            return W32kDefGetText(Window, WParam, (PVOID)LParam, Ansi, KernelLParam);

        case WM_SETTEXT:
            return W32kDefSetText(Window, (LPCVOID)LParam, Ansi, KernelLParam);

        case WM_CLOSE:
            W32kDestroyWindow(Window);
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
                    W32kSendMessage(Window->Parent, Message, WParam, LParam, FALSE);
                return 0;
            }
            Point.x = (SHORT)LOWORD(LParam);
            Point.y = (SHORT)HIWORD(LParam);
            HitTest = W32kDefNcHitTest(Window, Point);
            /* A right click on the caption shows the system menu */
            if (HitTest == HTCAPTION || HitTest == HTSYSMENU)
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
            if (Window->ExStyle & WS_EX_LAYOUTRTL)
                Point.x = Window->ClientRect.right - 1 - Point.x;
            else
                Point.x += Window->ClientRect.left;
            Point.y += Window->ClientRect.top;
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
                    Root = W32kRootWindow(Window);
                    if ((Root->Class == NULL || !(Root->Class->Style & CS_NOCLOSE)) && Root->Thread != NULL &&
                        W32kThreadQueue(Root->Thread) != NULL)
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
            RECT Client;

            if (Window->Class == NULL || Window->Class->Background == 0)
                return 0;
            if (Window->Class->Style & CS_PARENTDC)
            {
                Client.left = 0;
                Client.top = 0;
                Client.right = Window->ClientRect.right - Window->ClientRect.left;
                Client.bottom = Window->ClientRect.bottom - Window->ClientRect.top;
                return W32kFillDcBackground((HDC)WParam, &Client, Window->Class->Background);
            }
            return W32kFillDcBackground((HDC)WParam, NULL, Window->Class->Background);
        }

        case WM_PAINT:
        {
            W32K_THREAD_LOCK WindowLock;
            PAINTSTRUCT Paint;
            HDC Dc;

            W32kThreadLock(Window, &WindowLock);
            Dc = W32kBeginPaint(Window, &Paint);
            /* TODO: draw the class icon centered in the client area of a minimized window */
            if (Dc != NULL)
                W32kEndPaint(Dc);
            W32kThreadUnlock(&WindowLock);
            return 0;
        }

        case WM_SYNCPAINT:
            W32kRedrawWindow(Window, NULL, RDW_ERASENOW | RDW_ERASE | RDW_ALLCHILDREN);
            return 0;

        case WM_SETCURSOR:
            /* TODO: the class cursor in the client area and the sizing cursors on the frame */
            return FALSE;

        case WM_SHOWWINDOW:
        case WM_NCDESTROY:
        case WM_DESTROY:
        case WM_CREATE:
        case WM_GETMINMAXINFO:
        case WM_WINDOWPOSCHANGING:
        case WM_STYLECHANGING:
        case WM_STYLECHANGED:
        default:
            /* TODO: keyboard and mouse defaults, the system menu, icons, colors and IME messages */
            return 0;
    }
}
