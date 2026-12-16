/*
 * PROJECT:     LiberNT package queue
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     List of the queue's packages with a summary line and one filled row per package
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include <commctrl.h>
#include <strsafe.h>
#include <assert.h>
#include <libernt/pkgqueue.h>

#define PKGQ_GROW 8

typedef struct _PKGQ_ROW
{
    PWSTR Title;
    PWSTR Detail;
    PKGQ_STATE State;
    ULONG Percent;
} PKGQ_ROW, *PPKGQ_ROW;

typedef struct _PKGQ_LIST
{
    HWND Window;
    PKGQ_VIEW_TEXT Text;
    HFONT Font;
    PPKGQ_ROW Rows;
    int Count;
    int Capacity;
    int Scroll;
    int Line;
    int Pad;
    int RowHeight;
    int RowGap;
    int HeaderHeight;
    int IconSize;
} PKGQ_LIST, *PPKGQ_LIST;

static PPKGQ_LIST
PkgqListGet(
    _In_ HWND Window)
{
    return (PPKGQ_LIST)GetWindowLongPtrW(Window, 0);
}

static COLORREF
PkgqBlend(
    _In_ COLORREF Fore,
    _In_ COLORREF Back,
    _In_ ULONG ForeWeight)
{
    ULONG BackWeight = 256 - ForeWeight;

    return RGB((GetRValue(Fore) * ForeWeight + GetRValue(Back) * BackWeight) >> 8,
               (GetGValue(Fore) * ForeWeight + GetGValue(Back) * BackWeight) >> 8,
               (GetBValue(Fore) * ForeWeight + GetBValue(Back) * BackWeight) >> 8);
}

static VOID
PkgqFill(
    _In_ HDC Dc,
    _In_ const RECT *Rect,
    _In_ COLORREF Color)
{
    COLORREF Old = SetBkColor(Dc, Color);

    ExtTextOutW(Dc, 0, 0, ETO_OPAQUE, Rect, NULL, 0, NULL);
    SetBkColor(Dc, Old);
}

static BOOLEAN
PkgqWorking(
    _In_ PKGQ_STATE State)
{
    return State == PkgqDownloading || State == PkgqDownloaded || State == PkgqInstalling;
}

static VOID
PkgqListMeasure(
    _Inout_ PPKGQ_LIST List)
{
    HDC Dc = GetDC(List->Window);
    TEXTMETRICW Metrics;
    HGDIOBJ Old;

    Old = SelectObject(Dc, List->Font);
    GetTextMetricsW(Dc, &Metrics);
    List->Line = Metrics.tmHeight;
    SelectObject(Dc, Old);
    ReleaseDC(List->Window, Dc);

    List->IconSize = GetSystemMetrics(SM_CXSMICON);
    List->Pad = max(6, List->Line / 2);
    List->RowGap = max(2, List->Line / 6);
    List->RowHeight = max(List->Line, List->IconSize) + 2 * List->Pad;
    List->HeaderHeight = List->Line + List->Pad;
}

static int
PkgqListContent(
    _In_ PPKGQ_LIST List)
{
    return List->HeaderHeight + List->Count * (List->RowHeight + List->RowGap);
}

static VOID
PkgqListUpdateScroll(
    _Inout_ PPKGQ_LIST List)
{
    SCROLLINFO Info = { sizeof(Info) };
    RECT Client;
    int Content = PkgqListContent(List);
    int Limit;

    GetClientRect(List->Window, &Client);
    Limit = max(0, Content - (Client.bottom - Client.top));
    if (List->Scroll > Limit)
        List->Scroll = Limit;
    Info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    Info.nMin = 0;
    Info.nMax = Content - 1;
    Info.nPage = (UINT)(Client.bottom - Client.top);
    Info.nPos = List->Scroll;
    SetScrollInfo(List->Window, SB_VERT, &Info, TRUE);
}

static VOID
PkgqListScrollTo(
    _Inout_ PPKGQ_LIST List,
    _In_ int Position)
{
    RECT Client;
    int Limit;

    GetClientRect(List->Window, &Client);
    Limit = max(0, PkgqListContent(List) - (Client.bottom - Client.top));
    Position = max(0, min(Position, Limit));
    if (Position == List->Scroll)
        return;
    List->Scroll = Position;
    SetScrollPos(List->Window, SB_VERT, Position, TRUE);
    InvalidateRect(List->Window, NULL, FALSE);
}

static VOID
PkgqListRowRect(
    _In_ PPKGQ_LIST List,
    _In_ int Item,
    _Out_ RECT *Rect)
{
    assert(Item >= 0 && Item < List->Count);
    GetClientRect(List->Window, Rect);
    Rect->top = List->HeaderHeight - List->Scroll + Item * (List->RowHeight + List->RowGap);
    Rect->bottom = Rect->top + List->RowHeight;
}

/* Brings the row that starts working into view, unless it already is. */
static VOID
PkgqListReveal(
    _Inout_ PPKGQ_LIST List,
    _In_ int Item)
{
    RECT Client, Row;

    GetClientRect(List->Window, &Client);
    PkgqListRowRect(List, Item, &Row);
    if (Row.top < List->HeaderHeight)
        PkgqListScrollTo(List, List->Scroll - (List->HeaderHeight - Row.top));
    else if (Row.bottom > Client.bottom)
        PkgqListScrollTo(List, List->Scroll + Row.bottom - Client.bottom);
}

static VOID
PkgqDrawText(
    _In_ HDC Dc,
    _In_ COLORREF Color,
    _In_ PCWSTR Text,
    _Inout_ RECT *Rect,
    _In_ UINT Align)
{
    SetTextColor(Dc, Color);
    DrawTextW(Dc, Text, -1, Rect, DT_SINGLELINE | DT_TOP | DT_END_ELLIPSIS | DT_NOPREFIX | Align);
}

static VOID
PkgqListSummary(
    _In_ PPKGQ_LIST List,
    _Out_writes_(cchText) PWSTR Text,
    _In_ SIZE_T cchText,
    _Out_writes_(cchActive) PWSTR Active,
    _In_ SIZE_T cchActive)
{
    ULONG Working = 0, Installed = 0;
    int Item;

    for (Item = 0; Item < List->Count; Item++)
    {
        if (List->Rows[Item].State == PkgqInstalled)
            Installed++;
        if (PkgqWorking(List->Rows[Item].State))
            Working++;
    }
    assert(Installed + Working <= (ULONG)List->Count);
    Text[0] = UNICODE_NULL;
    Active[0] = UNICODE_NULL;
    if (List->Text.SummaryFormat)
        StringCchPrintfW(Text, cchText, List->Text.SummaryFormat, Installed, (ULONG)List->Count);
    if (Working && List->Text.ActiveFormat)
        StringCchPrintfW(Active, cchActive, List->Text.ActiveFormat, Working);
}

/* How far the row is filled: a download by its percentage, an install or a download of unknown size whole. */
static int
PkgqRowFill(
    _In_ const PKGQ_ROW *Row,
    _In_ int Width,
    _Out_ PBOOLEAN Busy)
{
    *Busy = FALSE;
    if (Row->State == PkgqDownloading && Row->Percent <= 100)
        return MulDiv(Width, (int)Row->Percent, 100);
    if (Row->State == PkgqInstalling || Row->State == PkgqDownloading)
    {
        *Busy = TRUE;
        return Width;
    }
    return 0;
}

/* The list sits on its parent's background, as the page's own controls do. */
static COLORREF
PkgqListBackground(
    _In_ PPKGQ_LIST List,
    _In_ HDC Dc)
{
    HBRUSH Brush = (HBRUSH)SendMessageW(GetParent(List->Window), WM_CTLCOLORSTATIC, (WPARAM)Dc,
                                        (LPARAM)List->Window);
    LOGBRUSH Info;

    if (Brush && GetObjectW(Brush, sizeof(Info), &Info) == sizeof(Info) && Info.lbStyle == BS_SOLID)
        return Info.lbColor;
    return GetSysColor(COLOR_3DFACE);
}

static VOID
PkgqListPaint(
    _In_ PPKGQ_LIST List,
    _In_ HDC Target,
    _In_ const RECT *Update)
{
    COLORREF Back, Ink, Secondary, Idle, Progress, Busy;
    RECT Client, Rect;
    WCHAR Line[256], Active[64];
    HBITMAP Bitmap;
    HGDIOBJ OldBitmap, OldFont;
    HDC Dc;
    int Item, Width;

    GetClientRect(List->Window, &Client);
    Dc = CreateCompatibleDC(Target);
    Bitmap = Dc ? CreateCompatibleBitmap(Target, max(1, Client.right), max(1, Client.bottom)) : NULL;
    if (!Dc || !Bitmap)
    {
        if (Dc)
            DeleteDC(Dc);
        return;
    }
    OldBitmap = SelectObject(Dc, Bitmap);
    Back = PkgqListBackground(List, Dc);
    Ink = GetSysColor(COLOR_BTNTEXT);
    Secondary = PkgqBlend(Ink, Back, 160);
    Idle = PkgqBlend(Ink, Back, 10);
    Progress = PkgqBlend(GetSysColor(COLOR_HIGHLIGHT), Back, 72);
    Busy = PkgqBlend(GetSysColor(COLOR_HIGHLIGHT), Back, 44);
    PkgqFill(Dc, &Client, Back);
    SetBkMode(Dc, TRANSPARENT);
    OldFont = SelectObject(Dc, List->Font);
    Width = Client.right - Client.left;

    for (Item = 0; Item < List->Count; Item++)
    {
        const PKGQ_ROW *Row = &List->Rows[Item];
        PCWSTR Status = Row->Detail ? Row->Detail : List->Text.State[Row->State];
        RECT Text, Fill;
        SIZE Extent = { 0, 0 };
        BOOLEAN Whole;
        int Top, Filled;

        PkgqListRowRect(List, Item, &Rect);
        if (Rect.bottom <= List->HeaderHeight || Rect.top >= Client.bottom)
            continue;

        PkgqFill(Dc, &Rect, Idle);
        Filled = PkgqRowFill(Row, Width, &Whole);
        assert(Filled >= 0 && Filled <= Width);
        if (Filled > 0)
        {
            Fill = Rect;
            Fill.right = Fill.left + Filled;
            PkgqFill(Dc, &Fill, Whole ? Busy : Progress);
        }

        Top = Rect.top + (List->RowHeight - List->Line) / 2;
        if (List->Text.Icons[Row->State])
            DrawIconEx(Dc, Rect.left + List->Pad, Rect.top + (List->RowHeight - List->IconSize) / 2,
                       List->Text.Icons[Row->State], List->IconSize, List->IconSize, 0, NULL, DI_NORMAL);

        if (!Row->Detail && Row->State == PkgqDownloading && Row->Percent <= 100 && List->Text.PercentFormat)
        {
            StringCchPrintfW(Line, ARRAYSIZE(Line), List->Text.PercentFormat, Row->Percent);
            Status = Line;
        }
        Text.left = Rect.left + 2 * List->Pad + List->IconSize;
        Text.right = Rect.right - List->Pad;
        Text.top = Top;
        Text.bottom = Top + List->Line;
        if (Status)
        {
            GetTextExtentPoint32W(Dc, Status, (int)wcslen(Status), &Extent);
            PkgqDrawText(Dc, Secondary, Status, &Text, DT_RIGHT);
        }
        Text.right = max(Text.left, Rect.right - List->Pad - Extent.cx - List->Pad);
        PkgqDrawText(Dc, Row->State == PkgqQueued ? Secondary : Ink, Row->Title, &Text, DT_LEFT);
    }

    /* The summary stays on top while the rows scroll under it */
    Rect = Client;
    Rect.bottom = List->HeaderHeight;
    PkgqFill(Dc, &Rect, Back);
    PkgqListSummary(List, Line, ARRAYSIZE(Line), Active, ARRAYSIZE(Active));
    Rect.bottom = List->Line;
    if (Active[0])
    {
        SIZE Extent;

        PkgqDrawText(Dc, Secondary, Active, &Rect, DT_RIGHT);
        if (GetTextExtentPoint32W(Dc, Active, (int)wcslen(Active), &Extent))
            Rect.right = max(Rect.left, Rect.right - Extent.cx - List->Pad);
    }
    PkgqDrawText(Dc, Secondary, Line, &Rect, DT_LEFT);

    BitBlt(Target, Update->left, Update->top, Update->right - Update->left, Update->bottom - Update->top,
           Dc, Update->left, Update->top, SRCCOPY);
    SelectObject(Dc, OldFont);
    SelectObject(Dc, OldBitmap);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}

static VOID
PkgqListFree(
    _In_ PPKGQ_LIST List)
{
    int Item;

    for (Item = 0; Item < List->Count; Item++)
    {
        HeapFree(GetProcessHeap(), 0, List->Rows[Item].Title);
        HeapFree(GetProcessHeap(), 0, List->Rows[Item].Detail);
    }
    HeapFree(GetProcessHeap(), 0, List->Rows);
    HeapFree(GetProcessHeap(), 0, List);
}

static LRESULT CALLBACK
PkgqListProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    PPKGQ_LIST List = PkgqListGet(Window);

    if (!List && Message != WM_NCCREATE)
        return DefWindowProcW(Window, Message, WParam, LParam);

    switch (Message)
    {
        case WM_NCCREATE:
        {
            const CREATESTRUCTW *Create = (const CREATESTRUCTW *)LParam;

            List = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*List));
            if (!List)
                return FALSE;
            List->Window = Window;
            if (Create->lpCreateParams)
                List->Text = *(const PKGQ_VIEW_TEXT *)Create->lpCreateParams;
            SetWindowLongPtrW(Window, 0, (LONG_PTR)List);
            List->Font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            break;
        }

        case WM_CREATE:
            PkgqListMeasure(List);
            PkgqListUpdateScroll(List);
            return 0;

        case WM_SETFONT:
            List->Font = WParam ? (HFONT)WParam : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            PkgqListMeasure(List);
            PkgqListUpdateScroll(List);
            if (LOWORD(LParam))
                InvalidateRect(Window, NULL, FALSE);
            return 0;

        case WM_GETFONT:
            return (LRESULT)List->Font;

        case WM_SIZE:
            PkgqListUpdateScroll(List);
            InvalidateRect(Window, NULL, FALSE);
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT:
        {
            PAINTSTRUCT Paint;
            HDC Dc = BeginPaint(Window, &Paint);

            if (Dc)
            {
                PkgqListPaint(List, Dc, &Paint.rcPaint);
                EndPaint(Window, &Paint);
            }
            return 0;
        }

        case WM_PRINTCLIENT:
        {
            RECT Client;

            GetClientRect(Window, &Client);
            PkgqListPaint(List, (HDC)WParam, &Client);
            return 0;
        }

        case WM_VSCROLL:
        {
            SCROLLINFO Info = { sizeof(Info), SIF_ALL };
            int Position = List->Scroll;

            GetScrollInfo(Window, SB_VERT, &Info);
            switch (LOWORD(WParam))
            {
                case SB_LINEUP: Position -= List->RowHeight; break;
                case SB_LINEDOWN: Position += List->RowHeight; break;
                case SB_PAGEUP: Position -= (int)Info.nPage; break;
                case SB_PAGEDOWN: Position += (int)Info.nPage; break;
                case SB_THUMBTRACK:
                case SB_THUMBPOSITION: Position = Info.nTrackPos; break;
                case SB_TOP: Position = 0; break;
                case SB_BOTTOM: Position = Info.nMax; break;
                default: break;
            }
            PkgqListScrollTo(List, Position);
            return 0;
        }

        case WM_MOUSEWHEEL:
            PkgqListScrollTo(List, List->Scroll - GET_WHEEL_DELTA_WPARAM(WParam) * List->RowHeight / WHEEL_DELTA);
            return 0;

        case WM_NCDESTROY:
            PkgqListFree(List);
            SetWindowLongPtrW(Window, 0, 0);
            break;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static BOOL CALLBACK
PkgqRegisterOnce(
    _Inout_ PINIT_ONCE Once,
    _Inout_opt_ PVOID Parameter,
    _Out_opt_ PVOID *Context)
{
    WNDCLASSEXW Class = { sizeof(Class) };

    UNREFERENCED_PARAMETER(Once);
    UNREFERENCED_PARAMETER(Parameter);
    UNREFERENCED_PARAMETER(Context);
    Class.style = CS_HREDRAW | CS_VREDRAW;
    Class.lpfnWndProc = PkgqListProc;
    Class.cbWndExtra = sizeof(LONG_PTR);
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = WC_PKGQLISTW;
    return RegisterClassExW(&Class) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

HWND
PkgqViewCreate(
    _In_ HWND Parent,
    _In_ UINT Id,
    _In_ const RECT *Rect,
    _In_ const PKGQ_VIEW_TEXT *Text,
    _In_opt_ HFONT Font)
{
    static INIT_ONCE Registered = INIT_ONCE_STATIC_INIT;
    HWND Window;

    assert(Parent != NULL);
    assert(Rect != NULL);
    assert(Text != NULL);

    if (!InitOnceExecuteOnce(&Registered, PkgqRegisterOnce, NULL, NULL))
        return NULL;
    Window = CreateWindowExW(0, WC_PKGQLISTW, NULL, WS_CHILD | WS_VISIBLE | WS_VSCROLL,
                             Rect->left, Rect->top, Rect->right - Rect->left, Rect->bottom - Rect->top,
                             Parent, (HMENU)(ULONG_PTR)Id, GetModuleHandleW(NULL), (LPVOID)Text);
    if (Window && Font)
        SendMessageW(Window, WM_SETFONT, (WPARAM)Font, FALSE);
    return Window;
}

static PWSTR
PkgqDuplicate(
    _In_opt_ PCWSTR Text)
{
    SIZE_T Size;
    PWSTR Copy;

    if (!Text)
        return NULL;
    Size = (wcslen(Text) + 1) * sizeof(WCHAR);
    Copy = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Copy)
        CopyMemory(Copy, Text, Size);
    return Copy;
}

int
PkgqViewAddItem(
    _In_ HWND View,
    _In_ PCWSTR Title)
{
    PPKGQ_LIST List = PkgqListGet(View);
    PPKGQ_ROW Row;

    assert(Title != NULL);
    if (!List)
        return -1;
    if (List->Count == List->Capacity)
    {
        int Capacity = List->Capacity + PKGQ_GROW;
        PPKGQ_ROW Rows = List->Rows ? HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, List->Rows,
                                                  Capacity * sizeof(*Rows))
                                    : HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Capacity * sizeof(*Rows));
        if (!Rows)
            return -1;
        List->Rows = Rows;
        List->Capacity = Capacity;
    }
    Row = &List->Rows[List->Count];
    Row->Title = PkgqDuplicate(Title);
    if (!Row->Title)
        return -1;
    Row->Detail = NULL;
    Row->State = PkgqQueued;
    Row->Percent = (ULONG)-1;
    List->Count++;
    PkgqListUpdateScroll(List);
    InvalidateRect(View, NULL, FALSE);
    return List->Count - 1;
}

VOID
PkgqViewSetTitle(
    _In_ HWND View,
    _In_ int Item,
    _In_ PCWSTR Title)
{
    PPKGQ_LIST List = PkgqListGet(View);
    PWSTR Copy;
    RECT Rect;

    assert(Title != NULL);
    if (!List || Item < 0 || Item >= List->Count)
        return;
    Copy = PkgqDuplicate(Title);
    if (!Copy)
        return;
    HeapFree(GetProcessHeap(), 0, List->Rows[Item].Title);
    List->Rows[Item].Title = Copy;
    PkgqListRowRect(List, Item, &Rect);
    InvalidateRect(View, &Rect, FALSE);
}

VOID
PkgqViewSetState(
    _In_ HWND View,
    _In_ int Item,
    _In_ PKGQ_STATE State,
    _In_ ULONG Percent,
    _In_opt_ PCWSTR Detail)
{
    PPKGQ_LIST List = PkgqListGet(View);
    PPKGQ_ROW Row;
    RECT Rect;
    BOOLEAN Started;

    assert(State < PkgqStateCount);
    assert(Percent <= 100 || Percent == (ULONG)-1);
    if (!List || Item < 0 || Item >= List->Count)
        return;
    Row = &List->Rows[Item];
    Started = Row->State != State && State == PkgqDownloading;
    Row->State = State;
    Row->Percent = Percent;
    HeapFree(GetProcessHeap(), 0, Row->Detail);
    Row->Detail = PkgqDuplicate(Detail);

    PkgqListRowRect(List, Item, &Rect);
    InvalidateRect(View, &Rect, FALSE);
    GetClientRect(View, &Rect);
    Rect.bottom = List->HeaderHeight;
    InvalidateRect(View, &Rect, FALSE);
    if (Started)
        PkgqListReveal(List, Item);
}
