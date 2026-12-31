/*
 * PROJECT:     LiberNT Web Browser
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The console: messages and errors of the page
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <windowsx.h>
#include <stdlib.h>

#include <libernt/lntweb.h>

#include "console.h"
#include "glyph.h"
#include "resource.h"

#define CON_CLASS_NAME L"LiberNTWebBrowserConsole"
#define CON_HEIGHT 220
#define CON_HEADER 32
#define CON_BUTTON 26
#define CON_LIMIT 1000
#define CON_ID_LIST 1
#define CON_ID_CLEAR 2
#define CON_ID_CLOSE 3
#define CON_COLOR_LINE RGB(222, 222, 222)
#define CON_COLOR_SELECTED RGB(222, 222, 222)

static const struct { COLORREF Text, Back; } Colors[] = {
    { RGB(33, 33, 33), RGB(255, 255, 255) },
    { RGB(92, 60, 0), RGB(255, 248, 225) },
    { RGB(179, 21, 21), RGB(255, 240, 240) },
};

static HINSTANCE Instance;
static HWND MainWindow, Panel, List, ClearButton, CloseButton;
static HFONT Font;
static HICON ClearIcon, CloseIcon;
static int Dpi = 96;

static int
Scale(int Value)
{
    return MulDiv(Value, Dpi, 96);
}

static HFONT
ListFont(void)
{
    return Font ? Font : GetStockObject(DEFAULT_GUI_FONT);
}

static int
RowHeight(HDC Dc, PCWSTR Text)
{
    RECT Rect;

    GetClientRect(List, &Rect);
    Rect.right = max(Rect.right - Scale(20), Scale(50));
    DrawTextW(Dc, Text, -1, &Rect, DT_CALCRECT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX | DT_EXPANDTABS);
    /* the height of a row of a list box fits in a byte */
    return min(Rect.bottom + Scale(7), 255);
}

static PWSTR
RowText(int Row)
{
    LRESULT Length = SendMessageW(List, LB_GETTEXTLEN, Row, 0);
    PWSTR Text = Length == LB_ERR ? NULL : malloc((Length + 1) * sizeof(WCHAR));

    if (Text && SendMessageW(List, LB_GETTEXT, Row, (LPARAM)Text) == LB_ERR)
    {
        free(Text);
        Text = NULL;
    }
    return Text;
}

static void
Measure(void)
{
    int Count = (int)SendMessageW(List, LB_GETCOUNT, 0, 0);
    HDC Dc = GetDC(List);
    HGDIOBJ Old;

    if (!Dc)
        return;
    Old = SelectObject(Dc, ListFont());
    SendMessageW(List, WM_SETREDRAW, FALSE, 0);
    for (int Row = 0; Row < Count; Row++)
    {
        PWSTR Text = RowText(Row);
        if (Text)
            SendMessageW(List, LB_SETITEMHEIGHT, Row, RowHeight(Dc, Text));
        free(Text);
    }
    SendMessageW(List, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(List, NULL, TRUE);
    SelectObject(Dc, Old);
    ReleaseDC(List, Dc);
}

void
ConsoleAdd(ULONG Level, PCWSTR Text)
{
    int Count = (int)SendMessageW(List, LB_GETCOUNT, 0, 0), Row;
    SCROLLINFO Scroll = { sizeof(Scroll), SIF_ALL };
    BOOL AtEnd = !GetScrollInfo(List, SB_VERT, &Scroll) || Scroll.nPos + (int)Scroll.nPage >= Scroll.nMax;

    if (Count >= CON_LIMIT)
        SendMessageW(List, LB_DELETESTRING, 0, 0);
    Row = (int)SendMessageW(List, LB_ADDSTRING, 0, (LPARAM)Text);
    if (Row < 0)
        return;
    SendMessageW(List, LB_SETITEMDATA, Row, min(Level, LNTWEB_CONSOLE_ERROR));
    if (AtEnd)
        SendMessageW(List, LB_SETTOPINDEX, Row, 0);
}

void
ConsoleClear(void)
{
    SendMessageW(List, LB_RESETCONTENT, 0, 0);
}

int
ConsoleHeight(void)
{
    return GetWindowLongPtrW(Panel, GWL_STYLE) & WS_VISIBLE ? Scale(CON_HEIGHT) : 0;
}

void
ConsoleToggle(void)
{
    BOOL Open = !ConsoleHeight();
    int Count;

    ShowWindow(Panel, Open ? SW_SHOW : SW_HIDE);
    SendMessageW(MainWindow, WM_SIZE, 0, 0);
    if (!Open)
    {
        SetFocus(MainWindow);
        return;
    }
    Count = (int)SendMessageW(List, LB_GETCOUNT, 0, 0);
    SendMessageW(List, LB_SETTOPINDEX, Count - 1, 0);
    SetFocus(List);
}

static void
Copy(void)
{
    int Count = (int)SendMessageW(List, LB_GETCOUNT, 0, 0);
    size_t Length = 0, Size = 1;
    HGLOBAL Memory;
    PWSTR Target;

    for (int Row = 0; Row < Count; Row++)
    {
        if (SendMessageW(List, LB_GETSEL, Row, 0) > 0)
            Size += (size_t)SendMessageW(List, LB_GETTEXTLEN, Row, 0) + 2;
    }
    if (Size == 1 || !OpenClipboard(Panel))
        return;
    Memory = GlobalAlloc(GMEM_MOVEABLE, Size * sizeof(WCHAR));
    Target = Memory ? GlobalLock(Memory) : NULL;
    if (Target)
    {
        for (int Row = 0; Row < Count; Row++)
        {
            LRESULT Copied;

            if (SendMessageW(List, LB_GETSEL, Row, 0) <= 0)
                continue;
            Copied = SendMessageW(List, LB_GETTEXT, Row, (LPARAM)(Target + Length));
            if (Copied == LB_ERR)
                continue;
            Length += (size_t)Copied;
            Target[Length++] = L'\r';
            Target[Length++] = L'\n';
        }
        Target[Length] = 0;
        GlobalUnlock(Memory);
        EmptyClipboard();
        if (SetClipboardData(CF_UNICODETEXT, Memory))
            Memory = NULL;
    }
    if (Memory)
        GlobalFree(Memory);
    CloseClipboard();
}

static void
Fill(HDC Dc, const RECT *Rect, COLORREF Color)
{
    SetDCBrushColor(Dc, Color);
    FillRect(Dc, Rect, GetStockObject(DC_BRUSH));
}

static void
DrawRow(const DRAWITEMSTRUCT *Item)
{
    PWSTR Text = Item->itemID == (UINT)-1 ? NULL : RowText((int)Item->itemID);
    ULONG_PTR Level = min(Item->itemData, LNTWEB_CONSOLE_ERROR);
    RECT Rect = Item->rcItem;

    if (!Text)
        return;
    Fill(Item->hDC, &Rect, Item->itemState & ODS_SELECTED ? CON_COLOR_SELECTED : Colors[Level].Back);
    SetBkMode(Item->hDC, TRANSPARENT);
    SetTextColor(Item->hDC, Colors[Level].Text);
    InflateRect(&Rect, -Scale(10), -Scale(3));
    DrawTextW(Item->hDC, Text, -1, &Rect, DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX | DT_EXPANDTABS);
    Rect = Item->rcItem;
    Rect.top = Rect.bottom - 1;
    Fill(Item->hDC, &Rect, CON_COLOR_LINE);
    free(Text);
}

static void
DrawButton(const DRAWITEMSTRUCT *Item)
{
    int Size = Scale(16);

    FillRect(Item->hDC, &Item->rcItem, GetSysColorBrush(COLOR_BTNFACE));
    if (Item->itemState & ODS_SELECTED)
        Fill(Item->hDC, &Item->rcItem, CON_COLOR_SELECTED);
    DrawIconEx(Item->hDC, (Item->rcItem.right - Size) / 2, (Item->rcItem.bottom - Size) / 2,
               Item->CtlID == CON_ID_CLEAR ? ClearIcon : CloseIcon, Size, Size, 0, NULL, DI_NORMAL);
    if ((Item->itemState & (ODS_FOCUS | ODS_NOFOCUSRECT)) == ODS_FOCUS)
        DrawFocusRect(Item->hDC, &Item->rcItem);
}

static LRESULT CALLBACK
PanelProc(HWND Hwnd, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
        case WM_SIZE:
        {
            int Width = LOWORD(LParam), Height = HIWORD(LParam), Button = Scale(CON_BUTTON), Header = Scale(CON_HEADER);
            RECT Old, New;

            if (!List)
                break;
            GetClientRect(List, &Old);
            MoveWindow(CloseButton, Width - Scale(6) - Button, (Header - Button) / 2, Button, Button, TRUE);
            MoveWindow(ClearButton, Width - Scale(8) - 2 * Button, (Header - Button) / 2, Button, Button, TRUE);
            MoveWindow(List, 0, Header, Width, max(Height - Header, 0), TRUE);
            GetClientRect(List, &New);
            if (Old.right != New.right)
                Measure();
            InvalidateRect(Hwnd, NULL, FALSE);
            return 0;
        }

        case WM_PAINT:
        {
            PAINTSTRUCT Paint;
            HDC Dc = BeginPaint(Hwnd, &Paint);
            HGDIOBJ Old = SelectObject(Dc, ListFont());
            WCHAR Text[64];
            RECT Rect, Line;

            GetClientRect(Hwnd, &Rect);
            Rect.bottom = Scale(CON_HEADER);
            FillRect(Dc, &Rect, GetSysColorBrush(COLOR_BTNFACE));
            Line = Rect;
            Line.bottom = 1;
            Fill(Dc, &Line, CON_COLOR_LINE);
            Rect.left = Scale(10);
            if (!LoadStringW(Instance, IDS_CONSOLE, Text, ARRAYSIZE(Text)))
                Text[0] = 0;
            SetBkMode(Dc, TRANSPARENT);
            SetTextColor(Dc, Colors[0].Text);
            DrawTextW(Dc, Text, -1, &Rect, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
            SelectObject(Dc, Old);
            EndPaint(Hwnd, &Paint);
            return 0;
        }

        case WM_MEASUREITEM:
        {
            MEASUREITEMSTRUCT *Item = (MEASUREITEMSTRUCT *)LParam;
            HWND Source = GetDlgItem(Hwnd, CON_ID_LIST);
            HDC Dc = Item->CtlID == CON_ID_LIST && Source ? GetDC(Source) : NULL;

            if (Dc)
            {
                HGDIOBJ Old = SelectObject(Dc, ListFont());
                PWSTR Text = RowText((int)Item->itemID);
                Item->itemHeight = Text ? RowHeight(Dc, Text) : Scale(20);
                free(Text);
                SelectObject(Dc, Old);
                ReleaseDC(Source, Dc);
            }
            return TRUE;
        }

        case WM_DRAWITEM:
            if (WParam == CON_ID_LIST)
                DrawRow((const DRAWITEMSTRUCT *)LParam);
            else
                DrawButton((const DRAWITEMSTRUCT *)LParam);
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(WParam) == CON_ID_CLEAR && HIWORD(WParam) == BN_CLICKED)
                ConsoleClear();
            else if (LOWORD(WParam) == CON_ID_CLOSE && HIWORD(WParam) == BN_CLICKED)
                ConsoleToggle();
            return 0;
    }
    return DefWindowProcW(Hwnd, Message, WParam, LParam);
}

BOOL
ConsoleFilter(const MSG *Message)
{
    BOOL Control = GetKeyState(VK_CONTROL) < 0;

    if (Message->message != WM_KEYDOWN)
        return FALSE;
    if (Message->wParam == VK_F12 || (Control && GetKeyState(VK_SHIFT) < 0 && Message->wParam == 'J'))
    {
        ConsoleToggle();
        return TRUE;
    }
    if (Message->hwnd != List || !Control)
        return FALSE;
    if (Message->wParam == 'C')
        Copy();
    else if (Message->wParam == 'A')
        SendMessageW(List, LB_SETSEL, TRUE, -1);
    else
        return FALSE;
    return TRUE;
}

HWND
ConsoleCreate(HINSTANCE Module, HWND Main, int Id, HFONT UiFont, int ScreenDpi)
{
    WNDCLASSEXW Class = { sizeof(Class) };
    WCHAR Text[64];

    Instance = Module;
    MainWindow = Main;
    Font = UiFont;
    Dpi = ScreenDpi;
    Class.lpfnWndProc = PanelProc;
    Class.hInstance = Module;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = CON_CLASS_NAME;
    if (!RegisterClassExW(&Class))
        return NULL;
    Panel = CreateWindowExW(WS_EX_CONTROLPARENT, CON_CLASS_NAME, NULL, WS_CHILD | WS_CLIPCHILDREN, 0, 0, 0, 0, Main,
                            (HMENU)(INT_PTR)Id, Module, NULL);
    if (!Panel)
        return NULL;
    ClearIcon = GlyphCreate(L"delete_16_regular", Scale(16), Colors[0].Text);
    CloseIcon = GlyphCreate(L"dismiss_16_regular", Scale(16), Colors[0].Text);
    if (!LoadStringW(Module, IDS_CLEAR_CONSOLE, Text, ARRAYSIZE(Text)))
        Text[0] = 0;
    ClearButton = CreateWindowExW(0, L"BUTTON", Text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, Panel,
                                  (HMENU)CON_ID_CLEAR, Module, NULL);
    if (!LoadStringW(Module, IDS_CLOSE_CONSOLE, Text, ARRAYSIZE(Text)))
        Text[0] = 0;
    CloseButton = CreateWindowExW(0, L"BUTTON", Text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, Panel,
                                  (HMENU)CON_ID_CLOSE, Module, NULL);
    List = CreateWindowExW(0, L"LISTBOX", NULL,
                           WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | LBS_OWNERDRAWVARIABLE | LBS_HASSTRINGS |
                               LBS_EXTENDEDSEL | LBS_NOINTEGRALHEIGHT,
                           0, 0, 0, 0, Panel, (HMENU)CON_ID_LIST, Module, NULL);
    if (!ClearButton || !CloseButton || !List)
        return NULL;
    SendMessageW(List, WM_SETFONT, (WPARAM)Font, FALSE);
    return Panel;
}
