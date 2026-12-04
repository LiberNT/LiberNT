/*
 * PROJECT:     LiberNT package queue
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     List of the queue's packages with a summary and one row per package
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include <commctrl.h>
#include <strsafe.h>
#include <math.h>
#include <assert.h>
#include <libernt/pkgqueue.h>

#define PKGQ_TIMER 1
#define PKGQ_FRAME_MS 33
#define PKGQ_PHASES 48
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
    HFONT Bold;
    HFONT Heading;
    BOOL OwnFonts;
    PPKGQ_ROW Rows;
    int Count;
    int Capacity;
    int Scroll;
    int Phase;
    BOOL Animating;
    int Line;
    int HeadingLine;
    int Pad;
    int RowHeight;
    int HeaderHeight;
    int IconSize;
    int BarHeight;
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
PkgqAnimated(
    _In_ PKGQ_STATE State,
    _In_ ULONG Percent)
{
    return State == PkgqInstalling || (State == PkgqDownloading && Percent > 100);
}

static BOOLEAN
PkgqWorking(
    _In_ PKGQ_STATE State)
{
    return State == PkgqDownloading || State == PkgqDownloaded || State == PkgqInstalling;
}

static BOOLEAN
PkgqEnded(
    _In_ PKGQ_STATE State)
{
    return State == PkgqInstalled || State == PkgqFailed || State == PkgqCancelled;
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
    SelectObject(Dc, List->Heading);
    GetTextMetricsW(Dc, &Metrics);
    List->HeadingLine = Metrics.tmHeight;
    SelectObject(Dc, Old);
    ReleaseDC(List->Window, Dc);

    List->Pad = max(6, List->Line / 2);
    List->BarHeight = max(3, List->Line / 4);
    List->IconSize = List->Line >= 24 ? 40 : 20;
    List->RowHeight = 2 * List->Line + List->BarHeight + 2 * List->Pad;
    List->HeaderHeight = List->HeadingLine + List->Line + List->BarHeight + 3 * List->Pad;
}

static VOID
PkgqListFonts(
    _Inout_ PPKGQ_LIST List,
    _In_opt_ HFONT Font)
{
    LOGFONTW Face;
    HFONT Bold, Heading;

    if (List->OwnFonts)
    {
        DeleteObject(List->Bold);
        DeleteObject(List->Heading);
    }
    List->Font = Font ? Font : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    List->Bold = List->Heading = List->Font;
    List->OwnFonts = FALSE;
    if (!GetObjectW(List->Font, sizeof(Face), &Face))
        return;
    Face.lfWeight = FW_SEMIBOLD;
    Bold = CreateFontIndirectW(&Face);
    Face.lfHeight = Face.lfHeight * 4 / 3;
    Heading = CreateFontIndirectW(&Face);
    if (!Bold || !Heading)
    {
        if (Bold)
            DeleteObject(Bold);
        if (Heading)
            DeleteObject(Heading);
        return;
    }
    List->Bold = Bold;
    List->Heading = Heading;
    List->OwnFonts = TRUE;
}

static int
PkgqListContent(
    _In_ PPKGQ_LIST List)
{
    return List->HeaderHeight + List->Count * List->RowHeight + List->Pad;
}

static VOID
PkgqListUpdateScroll(
    _Inout_ PPKGQ_LIST List)
{
    SCROLLINFO Info = { sizeof(Info) };
    RECT Client;
    int Limit;

    GetClientRect(List->Window, &Client);
    Limit = max(0, PkgqListContent(List) - (Client.bottom - Client.top));
    if (List->Scroll > Limit)
        List->Scroll = Limit;
    Info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    Info.nMin = 0;
    Info.nMax = PkgqListContent(List) - 1;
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
    GetClientRect(List->Window, Rect);
    Rect->top = List->HeaderHeight + Item * List->RowHeight - List->Scroll;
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
PkgqDrawBar(
    _In_ HDC Dc,
    _In_ const RECT *Track,
    _In_ COLORREF TrackColor,
    _In_ COLORREF Fill,
    _In_ ULONG Percent,
    _In_ int Phase,
    _In_ BOOLEAN Moving)
{
    RECT Bar = *Track;
    int Width = Track->right - Track->left;

    PkgqFill(Dc, Track, TrackColor);
    if (Moving)
    {
        /* A pill a third of the track wide slides across it */
        int Pill = max(8, Width / 3);
        int Start = MulDiv(Width + Pill, Phase, PKGQ_PHASES) - Pill;

        Bar.left = Track->left + max(0, Start);
        Bar.right = Track->left + min(Width, Start + Pill);
        if (Bar.right > Bar.left)
            PkgqFill(Dc, &Bar, Fill);
        return;
    }
    if (Percent > 100)
        return;
    Bar.right = Bar.left + MulDiv(Width, (int)Percent, 100);
    if (Bar.right > Bar.left)
        PkgqFill(Dc, &Bar, Fill);
}

static VOID
PkgqDrawRing(
    _In_ HDC Dc,
    _In_ int X,
    _In_ int Y,
    _In_ int Size,
    _In_ COLORREF Track,
    _In_ COLORREF Fill,
    _In_ int Phase)
{
    int Width = max(2, Size / 10);
    int Radius = (Size - Width) / 2;
    int Cx = X + Size / 2, Cy = Y + Size / 2;
    double Angle = 6.283185307179586 * Phase / PKGQ_PHASES;
    HPEN Pen;
    HGDIOBJ OldPen, OldBrush;

    OldBrush = SelectObject(Dc, GetStockObject(NULL_BRUSH));
    Pen = CreatePen(PS_SOLID, Width, Track);
    OldPen = SelectObject(Dc, Pen);
    Ellipse(Dc, Cx - Radius, Cy - Radius, Cx + Radius, Cy + Radius);
    SelectObject(Dc, OldPen);
    DeleteObject(Pen);
    Pen = CreatePen(PS_SOLID, Width, Fill);
    OldPen = SelectObject(Dc, Pen);
    /* A quarter of the ring turns clockwise */
    Arc(Dc, Cx - Radius, Cy - Radius, Cx + Radius, Cy + Radius,
        Cx + (int)(2 * Radius * cos(-Angle + 1.5707963267948966)),
        Cy - (int)(2 * Radius * sin(-Angle + 1.5707963267948966)),
        Cx + (int)(2 * Radius * cos(-Angle)),
        Cy - (int)(2 * Radius * sin(-Angle)));
    SelectObject(Dc, OldPen);
    DeleteObject(Pen);
    SelectObject(Dc, OldBrush);
}

static VOID
PkgqDrawText(
    _In_ HDC Dc,
    _In_ HFONT Font,
    _In_ COLORREF Color,
    _In_ PCWSTR Text,
    _Inout_ RECT *Rect)
{
    HGDIOBJ Old = SelectObject(Dc, Font);

    SetTextColor(Dc, Color);
    DrawTextW(Dc, Text, -1, Rect, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(Dc, Old);
}

static VOID
PkgqListSummary(
    _In_ PPKGQ_LIST List,
    _Out_writes_(cchText) PWSTR Text,
    _In_ SIZE_T cchText,
    _Out_ PULONG Progress)
{
    ULONG Working = 0, Installed = 0, Units = 0;
    int Item;

    for (Item = 0; Item < List->Count; Item++)
    {
        const PKGQ_ROW *Row = &List->Rows[Item];

        if (Row->State == PkgqInstalled)
            Installed++;
        if (PkgqWorking(Row->State))
            Working++;
        /* A package counts half for its download and half for its install */
        if (PkgqEnded(Row->State))
            Units += 200;
        else if (Row->State == PkgqDownloaded || Row->State == PkgqInstalling)
            Units += 100;
        else if (Row->State == PkgqDownloading && Row->Percent <= 100)
            Units += Row->Percent;
    }
    *Progress = List->Count ? Units / (ULONG)(2 * List->Count) : 0;
    Text[0] = UNICODE_NULL;
    if (List->Text.SummaryFormat)
        StringCchPrintfW(Text, cchText, List->Text.SummaryFormat, Installed, (ULONG)List->Count);
    if (Working && List->Text.ActiveFormat)
    {
        WCHAR Active[64];

        StringCchPrintfW(Active, ARRAYSIZE(Active), List->Text.ActiveFormat, Working);
        StringCchCatW(Text, cchText, L"  \x00B7  ");
        StringCchCatW(Text, cchText, Active);
    }
}

static VOID
PkgqListPaint(
    _In_ PPKGQ_LIST List,
    _In_ HDC Target,
    _In_ const RECT *Update)
{
    COLORREF Back = GetSysColor(COLOR_WINDOW);
    COLORREF Ink = GetSysColor(COLOR_WINDOWTEXT);
    COLORREF Accent = GetSysColor(COLOR_HIGHLIGHT);
    COLORREF Secondary = PkgqBlend(Ink, Back, 150);
    COLORREF Track = PkgqBlend(Accent, Back, 40);
    COLORREF Divider = PkgqBlend(Ink, Back, 24);
    COLORREF Error = RGB(196, 43, 28);
    RECT Client, Rect, Header;
    WCHAR Line[256];
    ULONG Progress;
    HBITMAP Bitmap;
    HGDIOBJ OldBitmap;
    HDC Dc;
    int Item, Left;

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
    PkgqFill(Dc, &Client, Back);
    SetBkMode(Dc, TRANSPARENT);
    Left = Client.left + List->Pad + List->IconSize + List->Pad;

    for (Item = 0; Item < List->Count; Item++)
    {
        const PKGQ_ROW *Row = &List->Rows[Item];
        COLORREF TitleColor = Row->State == PkgqQueued ? Secondary : Ink;
        PCWSTR Status = Row->Detail ? Row->Detail : List->Text.State[Row->State];
        RECT Text, Bar;
        int IconY;

        PkgqListRowRect(List, Item, &Rect);
        if (Rect.bottom <= List->HeaderHeight || Rect.top >= Client.bottom)
            continue;

        IconY = Rect.top + List->Pad + (List->Line - List->IconSize) / 2 + 1;
        if (Row->State == PkgqInstalling)
            PkgqDrawRing(Dc, Client.left + List->Pad, IconY, List->IconSize, Track, Accent, List->Phase);
        else if (List->Text.Icons[Row->State])
            DrawIconEx(Dc, Client.left + List->Pad, IconY, List->Text.Icons[Row->State], List->IconSize,
                       List->IconSize, 0, NULL, DI_NORMAL);

        Text.left = Left;
        Text.right = Client.right - List->Pad;
        Text.top = Rect.top + List->Pad;
        Text.bottom = Text.top + List->Line;
        PkgqDrawText(Dc, List->Bold, TitleColor, Row->Title, &Text);

        if (!Row->Detail && Row->State == PkgqDownloading && Row->Percent <= 100 && List->Text.PercentFormat)
        {
            StringCchPrintfW(Line, ARRAYSIZE(Line), List->Text.PercentFormat, Row->Percent);
            Status = Line;
        }
        OffsetRect(&Text, 0, List->Line);
        if (Status)
            PkgqDrawText(Dc, List->Font, Row->State == PkgqFailed ? Error : Secondary, Status, &Text);

        if (Row->State == PkgqDownloading || Row->State == PkgqInstalling)
        {
            Bar.left = Left;
            Bar.right = Client.right - List->Pad;
            Bar.top = Text.bottom + List->Pad / 2;
            Bar.bottom = Bar.top + List->BarHeight;
            PkgqDrawBar(Dc, &Bar, Track, Accent, Row->Percent, List->Phase,
                        PkgqAnimated(Row->State, Row->Percent));
        }

        if (Item + 1 < List->Count)
        {
            RECT Rule = { Left, Rect.bottom - 1, Client.right - List->Pad, Rect.bottom };

            PkgqFill(Dc, &Rule, Divider);
        }
    }

    /* The summary stays on top while the rows scroll under it */
    Header = Client;
    Header.bottom = List->HeaderHeight;
    PkgqFill(Dc, &Header, Back);
    Rect.left = Client.left + List->Pad;
    Rect.right = Client.right - List->Pad;
    Rect.top = List->Pad / 2;
    Rect.bottom = Rect.top + List->HeadingLine;
    if (List->Text.Title)
        PkgqDrawText(Dc, List->Heading, Ink, List->Text.Title, &Rect);
    PkgqListSummary(List, Line, ARRAYSIZE(Line), &Progress);
    Rect.top = Rect.bottom;
    Rect.bottom = Rect.top + List->Line;
    PkgqDrawText(Dc, List->Font, Secondary, Line, &Rect);
    Rect.top = Rect.bottom + List->Pad / 2 + 2;
    Rect.bottom = Rect.top + List->BarHeight;
    PkgqDrawBar(Dc, &Rect, Track, Accent, Progress, 0, FALSE);

    BitBlt(Target, Update->left, Update->top, Update->right - Update->left, Update->bottom - Update->top,
           Dc, Update->left, Update->top, SRCCOPY);
    SelectObject(Dc, OldBitmap);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}

static VOID
PkgqListAnimate(
    _Inout_ PPKGQ_LIST List)
{
    BOOL Needed = FALSE;
    int Item;

    for (Item = 0; Item < List->Count && !Needed; Item++)
        Needed = PkgqAnimated(List->Rows[Item].State, List->Rows[Item].Percent);
    if (Needed && !List->Animating)
    {
        List->Animating = SetTimer(List->Window, PKGQ_TIMER, PKGQ_FRAME_MS, NULL) != 0;
    }
    else if (!Needed && List->Animating)
    {
        KillTimer(List->Window, PKGQ_TIMER);
        List->Animating = FALSE;
    }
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
    if (List->OwnFonts)
    {
        DeleteObject(List->Bold);
        DeleteObject(List->Heading);
    }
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
            PkgqListFonts(List, NULL);
            break;
        }

        case WM_CREATE:
            PkgqListMeasure(List);
            PkgqListUpdateScroll(List);
            return 0;

        case WM_SETFONT:
            PkgqListFonts(List, (HFONT)WParam);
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

        case WM_TIMER:
            if (WParam == PKGQ_TIMER)
            {
                int Item;

                List->Phase = (List->Phase + 1) % PKGQ_PHASES;
                for (Item = 0; Item < List->Count; Item++)
                {
                    if (PkgqAnimated(List->Rows[Item].State, List->Rows[Item].Percent))
                    {
                        RECT Row;

                        PkgqListRowRect(List, Item, &Row);
                        InvalidateRect(Window, &Row, FALSE);
                    }
                }
                return 0;
            }
            break;

        case WM_VSCROLL:
        {
            SCROLLINFO Info = { sizeof(Info), SIF_ALL };
            int Position = List->Scroll;

            GetScrollInfo(Window, SB_VERT, &Info);
            switch (LOWORD(WParam))
            {
                case SB_LINEUP: Position -= List->RowHeight / 2; break;
                case SB_LINEDOWN: Position += List->RowHeight / 2; break;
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
            if (List->Animating)
                KillTimer(Window, PKGQ_TIMER);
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
    PkgqListAnimate(List);
}
