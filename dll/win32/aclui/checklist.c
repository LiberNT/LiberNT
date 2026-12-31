/*
 * PROJECT:     LiberNT Access Control List Editor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The list of permissions, with a box to allow and a box to deny each
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "precomp.h"
#include "checklist.h"
#include <windowsx.h>

#define ROW_HEIGHT 18
#define BOX_WIDTH  14
#define BOX_HEIGHT 13
#define MARK_SIZE  16
#define MARGIN     4

typedef struct _CHECKLIST {
    HWND Window;
    HFONT Font;
    UINT Lines;
    INT Columns[2];
    INT Dpi;
    INT Top;            /* how far the list is scrolled down */
    BOOL ReadOnly;
} CHECKLIST, *PCHECKLIST;

static INT
ListScale(const CHECKLIST *List, INT Pixels)
{
    return MulDiv(Pixels, List->Dpi, 96);
}

static HWND
ListChild(const CHECKLIST *List, UINT Line, UINT Column)
{
    return GetDlgItem(List->Window, CHECKLIST_ID(Line, Column));
}

static VOID
ListLayout(PCHECKLIST List)
{
    INT Row = ListScale(List, ROW_HEIGHT), Margin = ListScale(List, MARGIN);
    INT Width = ListScale(List, List->ReadOnly ? MARK_SIZE : BOX_WIDTH);
    INT Height = ListScale(List, List->ReadOnly ? MARK_SIZE : BOX_HEIGHT);
    SCROLLINFO Info = { sizeof(Info), SIF_ALL };
    UINT Line, Column;
    INT Text, y;
    RECT Client;
    HDC Dc;
    HFONT Old;
    TEXTMETRICW Metrics = { 0 };

    GetClientRect(List->Window, &Client);
    Info.nMax = max((INT)List->Lines * Row - 1, 0);
    Info.nPage = Client.bottom;
    List->Top = max(0, min(List->Top, Info.nMax + 1 - (INT)Info.nPage));
    Info.nPos = List->Top;
    SetScrollInfo(List->Window, SB_VERT, &Info, TRUE);

    Dc = GetDC(List->Window);
    Old = SelectObject(Dc, List->Font);
    GetTextMetricsW(Dc, &Metrics);
    SelectObject(Dc, Old);
    ReleaseDC(List->Window, Dc);

    Text = max(0, List->Columns[0] - Width / 2 - 2 * Margin);
    for (Line = 0; Line < List->Lines; Line++)
    {
        y = (INT)Line * Row - List->Top;
        SetWindowPos(ListChild(List, Line, 0), NULL, Margin, y + (Row - Metrics.tmHeight) / 2, Text, Metrics.tmHeight,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        for (Column = CHECKLIST_ALLOW; Column <= CHECKLIST_DENY; Column++)
            SetWindowPos(ListChild(List, Line, Column), NULL, List->Columns[Column - 1] - Width / 2,
                         y + (Row - Height) / 2, Width, Height, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

static VOID
ListScrollTo(PCHECKLIST List, INT Top)
{
    INT Old = List->Top;
    SCROLLINFO Info = { sizeof(Info), SIF_RANGE | SIF_PAGE };

    GetScrollInfo(List->Window, SB_VERT, &Info);
    List->Top = max(0, min(Top, Info.nMax + 1 - (INT)Info.nPage));
    if (List->Top == Old)
        return;
    SetScrollPos(List->Window, SB_VERT, List->Top, TRUE);
    ScrollWindowEx(List->Window, 0, Old - List->Top, NULL, NULL, NULL, NULL,
                   SW_SCROLLCHILDREN | SW_INVALIDATE | SW_ERASE);
}

static VOID
ListScroll(PCHECKLIST List, UINT Code)
{
    INT Row = ListScale(List, ROW_HEIGHT);
    SCROLLINFO Info = { sizeof(Info), SIF_ALL };

    GetScrollInfo(List->Window, SB_VERT, &Info);
    switch (Code)
    {
        case SB_LINEUP:
            ListScrollTo(List, List->Top - Row);
            break;
        case SB_LINEDOWN:
            ListScrollTo(List, List->Top + Row);
            break;
        case SB_PAGEUP:
            ListScrollTo(List, List->Top - (INT)Info.nPage);
            break;
        case SB_PAGEDOWN:
            ListScrollTo(List, List->Top + (INT)Info.nPage);
            break;
        case SB_THUMBPOSITION:
        case SB_THUMBTRACK:
            ListScrollTo(List, Info.nTrackPos);
            break;
        case SB_TOP:
            ListScrollTo(List, 0);
            break;
        case SB_BOTTOM:
            ListScrollTo(List, Info.nMax);
            break;
    }
}

static VOID
ListShowLine(PCHECKLIST List, UINT Line)
{
    INT Row = ListScale(List, ROW_HEIGHT);
    RECT Client;

    GetClientRect(List->Window, &Client);
    if ((INT)Line * Row < List->Top)
        ListScrollTo(List, (INT)Line * Row);
    else if ((INT)(Line + 1) * Row > List->Top + Client.bottom)
        ListScrollTo(List, (INT)(Line + 1) * Row - Client.bottom);
}

static VOID
ListReset(PCHECKLIST List, BOOL ReadOnly)
{
    UINT Line, Column;

    for (Line = 0; Line < List->Lines; Line++)
    {
        for (Column = 0; Column <= CHECKLIST_DENY; Column++)
            DestroyWindow(ListChild(List, Line, Column));
    }
    List->Lines = 0;
    List->Top = 0;
    List->ReadOnly = ReadOnly;
    ListLayout(List);
}

static HWND
ListCreateChild(PCHECKLIST List, PCWSTR Class, PCWSTR Text, DWORD Style, UINT Column)
{
    HWND Child = CreateWindowExW(WS_EX_NOPARENTNOTIFY, Class, Text, WS_CHILD | Style, 0, 0, 0, 0, List->Window,
                                 (HMENU)(ULONG_PTR)CHECKLIST_ID(List->Lines, Column),
                                 (HINSTANCE)GetWindowLongPtrW(List->Window, GWLP_HINSTANCE), NULL);

    if (Child != NULL)
        SetWindowFont(Child, List->Font, FALSE);
    return Child;
}

static BOOL
ListCreateBox(PCHECKLIST List, PCWSTR Side, PCWSTR Name, UINT Column)
{
    WCHAR Text[300];

    StringCchPrintfW(Text, ARRAYSIZE(Text), L"%s %s", Side, Name);
    if (List->ReadOnly)
        return ListCreateChild(List, WC_STATICW, Text, SS_OWNERDRAW, Column) != NULL;
    return ListCreateChild(List, WC_BUTTONW, Text, WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX | BS_NOTIFY | BS_FLAT,
                           Column) != NULL;
}

static INT
ListAddLine(PCHECKLIST List, const CHECKLIST_LINE *Line)
{
    UINT Column;

    if (ListCreateChild(List, WC_STATICW, Line->Name, WS_VISIBLE | SS_NOPREFIX | SS_ENDELLIPSIS, 0) == NULL ||
        !ListCreateBox(List, Line->Allow, Line->Name, CHECKLIST_ALLOW) ||
        !ListCreateBox(List, Line->Deny, Line->Name, CHECKLIST_DENY))
    {
        for (Column = 0; Column <= CHECKLIST_DENY; Column++)
        {
            HWND Child = ListChild(List, List->Lines, Column);

            if (Child != NULL)
                DestroyWindow(Child);
        }
        return -1;
    }
    List->Lines++;
    ListLayout(List);
    return (INT)List->Lines - 1;
}

static VOID
ListSetState(PCHECKLIST List, UINT Id, DWORD State)
{
    HWND Child = GetDlgItem(List->Window, Id);

    if (Child == NULL)
        return;
    if (List->ReadOnly)
    {
        ShowWindow(Child, (State & CHECKLIST_CHECKED) ? SW_SHOWNA : SW_HIDE);
        return;
    }
    Button_SetCheck(Child, (State & CHECKLIST_CHECKED) ? BST_CHECKED : BST_UNCHECKED);
    /* a box that goes grey under the focus would take the keyboard with it */
    if ((State & CHECKLIST_GREYED) && GetFocus() == Child)
        SendMessageW(GetParent(List->Window), WM_NEXTDLGCTL, 0, FALSE);
    EnableWindow(Child, !(State & CHECKLIST_GREYED));
}

static VOID
ListDrawMark(const DRAWITEMSTRUCT *Draw)
{
    INT Width = Draw->rcItem.right - Draw->rcItem.left, Height = Draw->rcItem.bottom - Draw->rcItem.top;
    HDC Dc = CreateCompatibleDC(Draw->hDC);
    HBITMAP Mask = CreateBitmap(Width, Height, 1, 1, NULL);
    RECT Rect = { 0, 0, Width, Height };
    HGDIOBJ Old;

    FillRect(Draw->hDC, &Draw->rcItem, GetSysColorBrush(COLOR_WINDOW));
    if (Dc != NULL && Mask != NULL)
    {
        Old = SelectObject(Dc, Mask);
        DrawFrameControl(Dc, &Rect, DFC_MENU, DFCS_MENUCHECK);
        /* the black of a bitmap of one color comes out in the text color */
        SetTextColor(Draw->hDC, GetSysColor(COLOR_WINDOWTEXT));
        SetBkColor(Draw->hDC, GetSysColor(COLOR_WINDOW));
        BitBlt(Draw->hDC, Draw->rcItem.left, Draw->rcItem.top, Width, Height, Dc, 0, 0, SRCCOPY);
        SelectObject(Dc, Old);
    }
    if (Mask != NULL)
        DeleteObject(Mask);
    if (Dc != NULL)
        DeleteDC(Dc);
}

static VOID
ListCommand(PCHECKLIST List, UINT Id, UINT Code)
{
    NMCHECKLIST Notify;

    if (List->ReadOnly || Id % 4 == 0)
        return;
    if (Code == BN_SETFOCUS)
    {
        ListShowLine(List, Id / 4);
    }
    else if (Code == BN_CLICKED)
    {
        Notify.Header.hwndFrom = List->Window;
        Notify.Header.idFrom = GetDlgCtrlID(List->Window);
        Notify.Header.code = CLN_CHANGED;
        Notify.Line = Id / 4;
        Notify.Deny = Id % 4 == CHECKLIST_DENY;
        Notify.Checked = Button_GetCheck(GetDlgItem(List->Window, Id)) == BST_CHECKED;
        SendMessageW(GetParent(List->Window), WM_NOTIFY, Notify.Header.idFrom, (LPARAM)&Notify);
    }
}

static LRESULT CALLBACK
CheckListProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    PCHECKLIST List = (PCHECKLIST)GetWindowLongPtrW(Window, 0);
    UINT Line, Column;

    if (List == NULL)
    {
        if (Message != WM_NCCREATE)
            return DefWindowProcW(Window, Message, wParam, lParam);
        List = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*List));
        if (List == NULL)
            return FALSE;
        List->Window = Window;
        List->Dpi = GetDpiForWindow(Window);
        SetWindowLongPtrW(Window, 0, (LONG_PTR)List);
        return DefWindowProcW(Window, Message, wParam, lParam);
    }

    switch (Message)
    {
        case WM_NCDESTROY:
            SetWindowLongPtrW(Window, 0, 0);
            HeapFree(GetProcessHeap(), 0, List);
            break;

        case WM_SIZE:
            ListLayout(List);
            return 0;

        case WM_SETFONT:
            List->Font = (HFONT)wParam;
            for (Line = 0; Line < List->Lines; Line++)
            {
                for (Column = 0; Column <= CHECKLIST_DENY; Column++)
                    SendMessageW(ListChild(List, Line, Column), WM_SETFONT, wParam, lParam);
            }
            ListLayout(List);
            return 0;

        case WM_GETFONT:
            return (LRESULT)List->Font;

        case WM_VSCROLL:
            ListScroll(List, LOWORD(wParam));
            return 0;

        case WM_MOUSEWHEEL:
            ListScrollTo(List, List->Top - GET_WHEEL_DELTA_WPARAM(wParam) * 3 * ListScale(List, ROW_HEIGHT) / WHEEL_DELTA);
            return 0;

        case WM_CTLCOLORSTATIC:
            SetTextColor((HDC)wParam, GetSysColor(COLOR_WINDOWTEXT));
            SetBkColor((HDC)wParam, GetSysColor(COLOR_WINDOW));
            return (LRESULT)GetSysColorBrush(COLOR_WINDOW);

        case WM_DRAWITEM:
            ListDrawMark((const DRAWITEMSTRUCT *)lParam);
            return TRUE;

        case WM_COMMAND:
            ListCommand(List, LOWORD(wParam), HIWORD(wParam));
            return 0;

        case CLM_RESET:
            ListReset(List, (BOOL)wParam);
            return 0;

        case CLM_ADDLINE:
            return ListAddLine(List, (const CHECKLIST_LINE *)lParam);

        case CLM_SETCOLUMNS:
            List->Columns[0] = (INT)wParam;
            List->Columns[1] = (INT)lParam;
            ListLayout(List);
            return 0;

        case CLM_SETSTATE:
            ListSetState(List, (UINT)wParam, (DWORD)lParam);
            return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

BOOL
CheckListRegister(HINSTANCE Instance)
{
    WNDCLASSEXW Class = { sizeof(Class) };

    Class.style = CS_DBLCLKS;
    Class.lpfnWndProc = CheckListProc;
    Class.cbWndExtra = sizeof(PCHECKLIST);
    Class.hInstance = Instance;
    Class.hCursor = LoadCursorW(NULL, (PCWSTR)IDC_ARROW);
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    Class.lpszClassName = CHECKLIST_CLASS;
    return RegisterClassExW(&Class) != 0;
}

VOID
CheckListUnregister(HINSTANCE Instance)
{
    UnregisterClassW(CHECKLIST_CLASS, Instance);
}
