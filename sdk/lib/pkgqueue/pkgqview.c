/*
 * PROJECT:     LiberNT package queue
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Report-view list of queue items whose status cell shows the item's progress
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include <commctrl.h>
#include <strsafe.h>
#include <assert.h>
#include <libernt/pkgqueue.h>

#define PKGQ_VIEW_PROP L"LiberNT.PkgqView"
#define PKGQ_VIEW_TIMER 0x504B
#define PKGQ_VIEW_FRAME_MS 60
#define PKGQ_STRIPE_SIZE 8
#define PKGQ_BAR_MIN 32

typedef struct _PKGQ_VIEW
{
    PKGQ_VIEW_TEXT Text;
    int StatusColumn;
    int Phase;
    BOOL Animating;
    HBRUSH Stripes;
    COLORREF StripeFore;
    COLORREF StripeBack;
} PKGQ_VIEW, *PPKGQ_VIEW;

static BOOLEAN
PkgqViewAnimated(
    _In_ PKGQ_STATE State,
    _In_ ULONG Percent)
{
    return State == PkgqInstalling || (State == PkgqDownloading && Percent > 100);
}

static PPKGQ_VIEW
PkgqViewGet(
    _In_ HWND List)
{
    return (PPKGQ_VIEW)GetPropW(List, PKGQ_VIEW_PROP);
}

static LPARAM
PkgqViewPack(
    _In_ PKGQ_STATE State,
    _In_ ULONG Percent)
{
    return (LPARAM)((ULONG)State | ((Percent > 100 ? 0xFFu : Percent) << 8));
}

static VOID
PkgqViewUnpack(
    _In_ LPARAM Packed,
    _Out_ PKGQ_STATE *State,
    _Out_ PULONG Percent)
{
    ULONG Value = (ULONG)Packed;

    *State = (PKGQ_STATE)(Value & 0xFF);
    *Percent = (Value >> 8) & 0xFF;
    if (*Percent == 0xFF)
        *Percent = (ULONG)-1;
}

static VOID
PkgqViewInvalidateStatus(
    _In_ HWND List,
    _In_ PPKGQ_VIEW View,
    _In_ int Item)
{
    RECT Cell;

    Cell.top = View->StatusColumn;
    Cell.left = LVIR_BOUNDS;
    if (SendMessageW(List, LVM_GETSUBITEMRECT, Item, (LPARAM)&Cell))
        InvalidateRect(List, &Cell, FALSE);
}

static VOID CALLBACK
PkgqViewTimer(
    _In_ HWND List,
    _In_ UINT Message,
    _In_ UINT_PTR Id,
    _In_ DWORD Time)
{
    PPKGQ_VIEW View = PkgqViewGet(List);
    int Count, Item;
    BOOL Any = FALSE;

    UNREFERENCED_PARAMETER(Message);
    UNREFERENCED_PARAMETER(Time);
    if (!View)
    {
        KillTimer(List, Id);
        return;
    }
    View->Phase = (View->Phase + 1) % PKGQ_STRIPE_SIZE;
    Count = (int)SendMessageW(List, LVM_GETITEMCOUNT, 0, 0);
    for (Item = 0; Item < Count; Item++)
    {
        LVITEMW Row = { 0 };
        PKGQ_STATE State;
        ULONG Percent;

        Row.mask = LVIF_PARAM;
        Row.iItem = Item;
        if (!SendMessageW(List, LVM_GETITEMW, 0, (LPARAM)&Row))
            continue;
        PkgqViewUnpack(Row.lParam, &State, &Percent);
        if (!PkgqViewAnimated(State, Percent))
            continue;
        Any = TRUE;
        PkgqViewInvalidateStatus(List, View, Item);
    }
    if (!Any)
    {
        KillTimer(List, Id);
        View->Animating = FALSE;
    }
}

/* An 8x8 tile of diagonal stripes; shifting the brush origin moves them. */
static HBRUSH
PkgqViewStripeBrush(
    _Inout_ PPKGQ_VIEW View,
    _In_ COLORREF Fore,
    _In_ COLORREF Back)
{
    BITMAPINFO Info = { 0 };
    DWORD Pixels[PKGQ_STRIPE_SIZE * PKGQ_STRIPE_SIZE];
    HBITMAP Bitmap;
    HDC Screen;
    int X, Y;

    if (View->Stripes && View->StripeFore == Fore && View->StripeBack == Back)
        return View->Stripes;
    if (View->Stripes)
        DeleteObject(View->Stripes);
    View->Stripes = NULL;

    for (Y = 0; Y < PKGQ_STRIPE_SIZE; Y++)
    {
        for (X = 0; X < PKGQ_STRIPE_SIZE; X++)
        {
            COLORREF Color = ((X + Y) % PKGQ_STRIPE_SIZE) < PKGQ_STRIPE_SIZE / 2 ? Fore : Back;

            Pixels[Y * PKGQ_STRIPE_SIZE + X] = RGB(GetBValue(Color), GetGValue(Color), GetRValue(Color));
        }
    }
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = PKGQ_STRIPE_SIZE;
    Info.bmiHeader.biHeight = -PKGQ_STRIPE_SIZE;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Screen = GetDC(NULL);
    Bitmap = CreateDIBitmap(Screen, &Info.bmiHeader, CBM_INIT, Pixels, &Info, DIB_RGB_COLORS);
    ReleaseDC(NULL, Screen);
    if (!Bitmap)
        return NULL;
    View->Stripes = CreatePatternBrush(Bitmap);
    DeleteObject(Bitmap);
    View->StripeFore = Fore;
    View->StripeBack = Back;
    return View->Stripes;
}

VOID
PkgqViewInit(
    _In_ HWND List,
    _In_ ULONG ColumnCount,
    _In_reads_(ColumnCount) PCWSTR const *Columns,
    _In_reads_(ColumnCount) const int *Widths,
    _In_ const PKGQ_VIEW_TEXT *Text)
{
    PPKGQ_VIEW View;
    LVCOLUMNW Column = { 0 };
    ULONG Index;

    assert(List != NULL && ColumnCount > 0 && Columns != NULL && Widths != NULL && Text != NULL);

    View = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*View));
    if (View)
    {
        View->Text = *Text;
        View->StatusColumn = (int)ColumnCount - 1;
        SetPropW(List, PKGQ_VIEW_PROP, View);
    }
    SendMessageW(List, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP,
                 LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    Column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
    for (Index = 0; Index < ColumnCount; Index++)
    {
        Column.pszText = (LPWSTR)Columns[Index];
        Column.cx = Widths[Index];
        Column.iSubItem = (int)Index;
        SendMessageW(List, LVM_INSERTCOLUMNW, Index, (LPARAM)&Column);
    }
}

int
PkgqViewAddItem(
    _In_ HWND List,
    _In_ ULONG ColumnCount,
    _In_reads_(ColumnCount) PCWSTR const *Cells)
{
    PPKGQ_VIEW View = PkgqViewGet(List);
    LVITEMW Item = { 0 };
    ULONG Column;
    int Row;

    assert(ColumnCount > 0 && Cells != NULL);

    Item.mask = LVIF_TEXT | LVIF_PARAM;
    Item.iItem = (int)SendMessageW(List, LVM_GETITEMCOUNT, 0, 0);
    Item.pszText = (LPWSTR)Cells[0];
    Item.lParam = PkgqViewPack(PkgqQueued, (ULONG)-1);
    Row = (int)SendMessageW(List, LVM_INSERTITEMW, 0, (LPARAM)&Item);
    if (Row < 0)
        return Row;
    for (Column = 1; Column < ColumnCount; Column++)
    {
        LVITEMW Cell = { 0 };

        Cell.iSubItem = (int)Column;
        Cell.pszText = (LPWSTR)Cells[Column];
        SendMessageW(List, LVM_SETITEMTEXTW, Row, (LPARAM)&Cell);
    }
    if (View && View->Text.State[PkgqQueued])
        PkgqViewSetState(List, Row, PkgqQueued, (ULONG)-1, NULL);
    return Row;
}

VOID
PkgqViewSetState(
    _In_ HWND List,
    _In_ int Item,
    _In_ PKGQ_STATE State,
    _In_ ULONG Percent,
    _In_opt_ PCWSTR Detail)
{
    PPKGQ_VIEW View = PkgqViewGet(List);
    WCHAR Status[256];
    LVITEMW Cell = { 0 };
    RECT Rect;

    assert(State < PkgqStateCount);
    if (!View)
        return;

    Cell.mask = LVIF_PARAM;
    Cell.iItem = Item;
    Cell.lParam = PkgqViewPack(State, Percent);
    SendMessageW(List, LVM_SETITEMW, 0, (LPARAM)&Cell);

    Status[0] = UNICODE_NULL;
    if (Detail)
        StringCchCopyW(Status, ARRAYSIZE(Status), Detail);
    else if (State == PkgqDownloading && Percent <= 100 && View->Text.PercentFormat)
        StringCchPrintfW(Status, ARRAYSIZE(Status), View->Text.PercentFormat, Percent);
    else if (View->Text.State[State])
        StringCchCopyW(Status, ARRAYSIZE(Status), View->Text.State[State]);
    Cell.mask = 0;
    Cell.iSubItem = View->StatusColumn;
    Cell.pszText = Status;
    SendMessageW(List, LVM_SETITEMTEXTW, Item, (LPARAM)&Cell);

    Rect.top = View->StatusColumn;
    Rect.left = LVIR_BOUNDS;
    if (SendMessageW(List, LVM_GETSUBITEMRECT, Item, (LPARAM)&Rect))
        InvalidateRect(List, &Rect, FALSE);
    if (PkgqViewAnimated(State, Percent) && !View->Animating &&
        SetTimer(List, PKGQ_VIEW_TIMER, PKGQ_VIEW_FRAME_MS, PkgqViewTimer))
    {
        View->Animating = TRUE;
    }
}

static COLORREF
PkgqViewBlend(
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
PkgqViewFill(
    _In_ HDC Dc,
    _In_ const RECT *Rect,
    _In_ COLORREF Color)
{
    COLORREF Old = SetBkColor(Dc, Color);

    ExtTextOutW(Dc, 0, 0, ETO_OPAQUE, Rect, NULL, 0, NULL);
    SetBkColor(Dc, Old);
}

/* The status text keeps the left lane; a slim bar of its own fills the right lane. */
static VOID
PkgqViewDrawStatus(
    _In_ HWND List,
    _In_ PPKGQ_VIEW View,
    _Inout_ LPNMLVCUSTOMDRAW Draw)
{
    HDC Dc = Draw->nmcd.hdc;
    int Item = (int)Draw->nmcd.dwItemSpec;
    PKGQ_STATE State;
    ULONG Percent;
    COLORREF Back, Text, Accent, Track;
    WCHAR Status[256];
    LVITEMW Cell = { 0 };
    RECT Rect, Label, Bar;
    int Height, Lane;

    PkgqViewUnpack(Draw->nmcd.lItemlParam, &State, &Percent);
    Rect.top = View->StatusColumn;
    Rect.left = LVIR_BOUNDS;
    if (!SendMessageW(List, LVM_GETSUBITEMRECT, Item, (LPARAM)&Rect))
        return;

    Back = Draw->clrTextBk == CLR_DEFAULT || Draw->clrTextBk == CLR_NONE ?
           (COLORREF)SendMessageW(List, LVM_GETTEXTBKCOLOR, 0, 0) : Draw->clrTextBk;
    if (Back == CLR_NONE || Back == CLR_DEFAULT)
        Back = GetSysColor(COLOR_WINDOW);
    Text = Draw->clrText == CLR_DEFAULT ? GetSysColor(COLOR_WINDOWTEXT) : Draw->clrText;
    Accent = GetSysColor(COLOR_HIGHLIGHT);
    Track = PkgqViewBlend(Accent, Back, 40);
    if (State == PkgqFailed)
        Text = RGB(196, 43, 28);
    else if (State == PkgqQueued || State == PkgqCancelled)
        Text = PkgqViewBlend(Text, Back, 160);

    Cell.iSubItem = View->StatusColumn;
    Cell.pszText = Status;
    Cell.cchTextMax = ARRAYSIZE(Status);
    Status[0] = UNICODE_NULL;
    SendMessageW(List, LVM_GETITEMTEXTW, Item, (LPARAM)&Cell);

    PkgqViewFill(Dc, &Rect, Back);
    Label = Rect;
    Label.left += 6;
    Label.right -= 6;
    if (State == PkgqDownloading || State == PkgqInstalling)
    {
        SIZE Extent = { 0 };

        GetTextExtentPoint32W(Dc, Status, (int)wcslen(Status), &Extent);
        /* The text keeps its width; the bar takes the rest of the cell, never less than its minimum */
        Lane = Label.right - (Label.left + Extent.cx + 8);
        if (Lane < PKGQ_BAR_MIN)
            Lane = PKGQ_BAR_MIN;
        Label.right = Rect.right - 6 - Lane - 8;
        Height = max(4, (Rect.bottom - Rect.top) / 3);
        Bar.left = Rect.right - 6 - Lane;
        Bar.right = Rect.right - 6;
        Bar.top = Rect.top + (Rect.bottom - Rect.top - Height) / 2;
        Bar.bottom = Bar.top + Height;
        if (Bar.right > Bar.left)
        {
            PkgqViewFill(Dc, &Bar, Track);
            if (PkgqViewAnimated(State, Percent))
            {
                HBRUSH Stripes = PkgqViewStripeBrush(View, Accent, Track);
                POINT Origin;

                if (Stripes)
                {
                    SetBrushOrgEx(Dc, Bar.left + View->Phase, Bar.top, &Origin);
                    FillRect(Dc, &Bar, Stripes);
                    SetBrushOrgEx(Dc, Origin.x, Origin.y, NULL);
                }
            }
            else
            {
                Bar.right = Bar.left + MulDiv(Bar.right - Bar.left, (int)Percent, 100);
                PkgqViewFill(Dc, &Bar, Accent);
            }
        }
    }

    SetBkMode(Dc, TRANSPARENT);
    SetTextColor(Dc, Text);
    DrawTextW(Dc, Status, -1, &Label, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
}

LRESULT
PkgqViewCustomDraw(
    _In_ HWND List,
    _Inout_ LPNMLVCUSTOMDRAW Draw)
{
    PPKGQ_VIEW View = PkgqViewGet(List);

    if (!View)
        return CDRF_DODEFAULT;
    switch (Draw->nmcd.dwDrawStage)
    {
        case CDDS_PREPAINT:
            return CDRF_NOTIFYITEMDRAW;
        case CDDS_ITEMPREPAINT:
            return CDRF_NOTIFYSUBITEMDRAW;
        case CDDS_ITEMPREPAINT | CDDS_SUBITEM:
            if (Draw->iSubItem != View->StatusColumn)
                return CDRF_DODEFAULT;
            PkgqViewDrawStatus(List, View, Draw);
            return CDRF_SKIPDEFAULT;
    }
    return CDRF_DODEFAULT;
}

VOID
PkgqViewDestroy(
    _In_ HWND List)
{
    PPKGQ_VIEW View = (PPKGQ_VIEW)RemovePropW(List, PKGQ_VIEW_PROP);

    KillTimer(List, PKGQ_VIEW_TIMER);
    if (!View)
        return;
    if (View->Stripes)
        DeleteObject(View->Stripes);
    HeapFree(GetProcessHeap(), 0, View);
}
