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
    _In_ LPARAM LParam,
    _In_ BOOLEAN Kernel)
{
    RECT Frame = { 0, 0, 0, 0 };
    PRECT Rect = (PRECT)LParam;
    NTSTATUS Status = STATUS_SUCCESS;

    if (LParam == 0)
        return 0;

    /* TODO: the menu bar height of a window with a menu */
    W32kAdjustWindowRect(&Frame, Window->Style, FALSE, Window->ExStyle);
    _SEH2_TRY
    {
        if (!Kernel)
            ProbeForWrite(Rect, sizeof(RECT), sizeof(ULONG));
        Rect->left -= Frame.left;
        Rect->top -= Frame.top;
        Rect->right -= Frame.right;
        Rect->bottom -= Frame.bottom;
        if (Rect->right < Rect->left)
            Rect->right = Rect->left;
        if (Rect->bottom < Rect->top)
            Rect->bottom = Rect->top;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    /* TODO: the scroll bar areas of WS_HSCROLL and WS_VSCROLL windows */
    UNREFERENCED_PARAMETER(Status);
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
LRESULT
W32kDefNcHitTest(
    _In_ PW32K_WINDOW Window,
    _In_ LPARAM LParam)
{
    POINT Point;
    RECT Caption;

    Point.x = (SHORT)LOWORD(LParam);
    Point.y = (SHORT)HIWORD(LParam);

    if (Point.x < Window->WindowRect.left || Point.x >= Window->WindowRect.right ||
        Point.y < Window->WindowRect.top || Point.y >= Window->WindowRect.bottom)
        return HTNOWHERE;
    if (Point.x >= Window->ClientRect.left && Point.x < Window->ClientRect.right &&
        Point.y >= Window->ClientRect.top && Point.y < Window->ClientRect.bottom)
        return HTCLIENT;

    if ((Window->Style & WS_CAPTION) == WS_CAPTION)
    {
        Caption = Window->WindowRect;
        Caption.bottom = Window->ClientRect.top;
        if (Point.y < Caption.bottom && Point.y >= Window->ClientRect.top - W32K_CY_CAPTION)
            return HTCAPTION;
    }
    /* TODO: the sizing borders, the system menu and caption buttons, menus and scroll bars */
    return HTBORDER;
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
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return 0;

    switch (Message)
    {
        case WM_NCCREATE:
            return W32kDefNcCreate(Window, LParam, Ansi, KernelLParam);

        case WM_NCCALCSIZE:
            return W32kDefNcCalcSize(Window, LParam, KernelLParam);

        case WM_NCHITTEST:
            return W32kDefNcHitTest(Window, LParam);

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
            if ((WParam & 0xFFF0) == SC_CLOSE)
                W32kSendMessage(Window, WM_CLOSE, 0, 0, FALSE);
            /* TODO: SC_MOVE, SC_SIZE, SC_MINIMIZE, SC_MAXIMIZE, SC_RESTORE, SC_KEYMENU and the rest */
            return 0;

        case WM_CONTEXTMENU:
            if ((Window->Style & WS_CHILD) && Window->Parent != NULL)
                W32kSendMessage(Window->Parent, Message, WParam, LParam, FALSE);
            /* TODO: the system menu of a top-level window on a caption right click */
            return 0;

        case WM_NCACTIVATE:
            /* TODO: repaint the frame in its active or inactive state */
            return TRUE;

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
