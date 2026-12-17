/*
 * PROJECT:     LiberNT System Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The display arrangement picture of the Display page
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <windows.h>
#include "arrangectl.h"

typedef struct _ARRANGE_CONTROL
{
    HWND Window;
    ARRANGE_LAYOUT Layout;
    ARRANGE_STYLE Style;
    ARRANGE_FIT Fit;
    BOOL Dragging;
    BOOL DragMoved;
    LONG DragIndex;
    LONG Pressed;
    POINT DragStart;
    POINT Grab;
    RECT DragTile;
} ARRANGE_CONTROL;

static LONG
ArrangeControlScale(const ARRANGE_CONTROL *Control, LONG Value)
{
    return MulDiv(Value, Control->Style.Dpi ? (int)Control->Style.Dpi : 96, 96);
}

static LONG
ArrangeControlSnap(const ARRANGE_CONTROL *Control)
{
    return ArrangeToDesktop(&Control->Fit, ArrangeControlScale(Control, ARRANGE_SNAP));
}

static VOID
ArrangeControlRefit(ARRANGE_CONTROL *Control)
{
    RECT Client;

    GetClientRect(Control->Window, &Client);
    ArrangeFit(Control->Layout.Rects, Control->Layout.Count, Client.right, Client.bottom,
               ArrangeControlScale(Control, ARRANGE_PICTURE_MARGIN), &Control->Fit);
}

ULONG
ArrangeControlLeader(const ARRANGE_LAYOUT *Layout, ULONG Index)
{
    ULONG i;

    for (i = 0; i < Index; i++)
    {
        if (MultiLayoutSame(&Layout->Rects[i], &Layout->Rects[Index]))
            return i;
    }
    return Index;
}

static VOID
ArrangeControlTile(const ARRANGE_CONTROL *Control, ULONG Index, RECT *Tile)
{
    RECTL Picture;

    if (Control->Dragging && (LONG)Index == Control->DragIndex)
    {
        *Tile = Control->DragTile;
        return;
    }
    ArrangeToPicture(&Control->Fit, &Control->Layout.Rects[Index], &Picture);
    SetRect(Tile, Picture.left, Picture.top, Picture.right, Picture.bottom);
}

static VOID
ArrangeControlLabel(const ARRANGE_LAYOUT *Layout, ULONG Index, PWSTR Label, int Length)
{
    WCHAR Number[16];
    ULONG i;

    Label[0] = UNICODE_NULL;
    for (i = Index; i < Layout->Count; i++)
    {
        if (!MultiLayoutSame(&Layout->Rects[i], &Layout->Rects[Index]))
            continue;
        wsprintfW(Number, Label[0] ? L" | %u" : L"%u", Layout->Numbers[i]);
        if (lstrlenW(Label) + lstrlenW(Number) < Length)
            lstrcatW(Label, Number);
    }
}

static BOOL
ArrangeControlName(const ARRANGE_CONTROL *Control, ULONG Index, PWSTR Name, int Length)
{
    const ARRANGE_LAYOUT *Layout = &Control->Layout;
    WCHAR Number[ARRAYSIZE(Control->Style.NameFormat) + 16];
    ULONG i;

    if (Index >= Layout->Count || Length < 1)
        return FALSE;
    Name[0] = UNICODE_NULL;
    for (i = Index; i < Layout->Count; i++)
    {
        if (!MultiLayoutSame(&Layout->Rects[i], &Layout->Rects[Index]))
            continue;
        wsprintfW(Number, Control->Style.NameFormat[0] ? Control->Style.NameFormat : L"%d", Layout->Numbers[i]);
        if (lstrlenW(Name) + lstrlenW(Number) + 2 >= Length)
            break;
        if (Name[0])
            lstrcatW(Name, L", ");
        lstrcatW(Name, Number);
    }
    return TRUE;
}

static VOID
ArrangeControlTellSelected(const ARRANGE_CONTROL *Control, DWORD Event)
{
    LONG Child = ArrangeAccessibleChild(&Control->Layout, Control->Layout.Selected);

    NotifyWinEvent(Event, Control->Window, OBJID_CLIENT, Child);
}

static VOID
ArrangeControlDrawTile(const ARRANGE_CONTROL *Control, HDC Dc, ULONG Index, BOOL Selected)
{
    LONG Gap = ArrangeControlScale(Control, 2), Radius = ArrangeControlScale(Control, 8);
    WCHAR Label[64];
    HGDIOBJ OldBrush, OldPen, OldFont;
    HBRUSH Brush;
    HPEN Pen;
    RECT Tile;

    ArrangeControlTile(Control, Index, &Tile);
    InflateRect(&Tile, -Gap, -Gap);
    Brush = CreateSolidBrush(Selected ? Control->Style.Selected : Control->Style.Tile);
    Pen = CreatePen(PS_INSIDEFRAME, Selected ? ArrangeControlScale(Control, 2) : 1,
                    Selected ? Control->Style.Accent : Control->Style.Border);
    OldBrush = SelectObject(Dc, Brush);
    OldPen = SelectObject(Dc, Pen);
    RoundRect(Dc, Tile.left, Tile.top, Tile.right, Tile.bottom, Radius, Radius);
    SelectObject(Dc, OldPen);
    SelectObject(Dc, OldBrush);
    DeleteObject(Pen);
    DeleteObject(Brush);

    ArrangeControlLabel(&Control->Layout, Index, Label, ARRAYSIZE(Label));
    OldFont = SelectObject(Dc, Control->Style.Font ? (HGDIOBJ)Control->Style.Font : GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(Dc, TRANSPARENT);
    SetTextColor(Dc, Selected ? Control->Style.SelectedText : Control->Style.TileText);
    DrawTextW(Dc, Label, -1, &Tile, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(Dc, OldFont);

    if (Selected && GetFocus() == Control->Window &&
        !(SendMessageW(Control->Window, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS))
    {
        InflateRect(&Tile, -ArrangeControlScale(Control, 4), -ArrangeControlScale(Control, 4));
        SetTextColor(Dc, Control->Style.SelectedText);
        DrawFocusRect(Dc, &Tile);
    }
}

static VOID
ArrangeControlPaint(const ARRANGE_CONTROL *Control, HDC Dc)
{
    LONG Selected = Control->Layout.Selected;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    HBRUSH Background;
    HDC Memory;
    RECT Client;
    ULONG i;

    GetClientRect(Control->Window, &Client);
    Memory = CreateCompatibleDC(Dc);
    Bitmap = Memory ? CreateCompatibleBitmap(Dc, max(Client.right, 1), max(Client.bottom, 1)) : NULL;
    if (Bitmap == NULL)
    {
        if (Memory)
            DeleteDC(Memory);
        Memory = Dc;
    }
    Old = Bitmap ? SelectObject(Memory, Bitmap) : NULL;
    Background = CreateSolidBrush(Control->Style.Background);
    FillRect(Memory, &Client, Background);
    DeleteObject(Background);
    for (i = 0; i < Control->Layout.Count; i++)
    {
        if (ArrangeControlLeader(&Control->Layout, i) == i && (LONG)i != Selected)
            ArrangeControlDrawTile(Control, Memory, i, FALSE);
    }
    if (Selected >= 0 && (ULONG)Selected < Control->Layout.Count)
        ArrangeControlDrawTile(Control, Memory, (ULONG)Selected, TRUE);
    if (Bitmap)
    {
        BitBlt(Dc, 0, 0, Client.right, Client.bottom, Memory, 0, 0, SRCCOPY);
        SelectObject(Memory, Old);
        DeleteObject(Bitmap);
        DeleteDC(Memory);
    }
}

static VOID
ArrangeControlNotify(const ARRANGE_CONTROL *Control, UINT Code)
{
    HWND Parent = GetParent(Control->Window);

    if (Parent)
        SendMessageW(Parent, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(Control->Window), Code), (LPARAM)Control->Window);
}

static BOOL
ArrangeControlSelect(ARRANGE_CONTROL *Control, LONG Index)
{
    if (Index < 0 || (ULONG)Index >= Control->Layout.Count)
        return FALSE;
    Index = (LONG)ArrangeControlLeader(&Control->Layout, (ULONG)Index);
    if (Index == Control->Layout.Selected)
        return FALSE;
    Control->Layout.Selected = Index;
    InvalidateRect(Control->Window, NULL, FALSE);
    ArrangeControlTellSelected(Control, EVENT_OBJECT_SELECTION);
    if (GetFocus() == Control->Window)
        ArrangeControlTellSelected(Control, EVENT_OBJECT_FOCUS);
    return TRUE;
}

static LONG
ArrangeControlOrder(const ARRANGE_LAYOUT *Layout, ULONG a, ULONG b)
{
    if (Layout->Rects[a].left != Layout->Rects[b].left)
        return Layout->Rects[a].left < Layout->Rects[b].left ? -1 : 1;
    if (Layout->Rects[a].top != Layout->Rects[b].top)
        return Layout->Rects[a].top < Layout->Rects[b].top ? -1 : 1;
    return a == b ? 0 : a < b ? -1 : 1;
}

static LONG
ArrangeControlNeighbor(const ARRANGE_LAYOUT *Layout, LONG Selected, LONG Direction)
{
    LONG Best = -1;
    ULONG i;

    if (Selected < 0 || (ULONG)Selected >= Layout->Count)
        return Layout->Count ? (LONG)ArrangeControlLeader(Layout, Layout->Main) : -1;
    for (i = 0; i < Layout->Count; i++)
    {
        if (ArrangeControlLeader(Layout, i) != i || ArrangeControlOrder(Layout, i, (ULONG)Selected) * Direction <= 0)
            continue;
        if (Best < 0 || ArrangeControlOrder(Layout, i, (ULONG)Best) * Direction < 0)
            Best = (LONG)i;
    }
    return Best;
}

static VOID
ArrangeControlEndDrag(ARRANGE_CONTROL *Control, BOOL Drop)
{
    ARRANGE_LAYOUT Layout;
    BOOL Moved = FALSE;
    LONG Left, Top;
    ULONG i;

    if (!Control->Dragging)
        return;
    if (Drop && Control->DragMoved)
    {
        Layout = Control->Layout;
        Left = Control->Fit.Origin.x + ArrangeScale(Control->DragTile.left - Control->Fit.Offset.x, Control->Fit.Den,
                                                    Control->Fit.Num);
        Top = Control->Fit.Origin.y + ArrangeScale(Control->DragTile.top - Control->Fit.Offset.y, Control->Fit.Den,
                                                   Control->Fit.Num);
        if (ArrangePlace(Layout.Rects, Layout.Count, (ULONG)Control->DragIndex, Layout.Main, Left, Top,
                         ArrangeControlSnap(Control)))
        {
            for (i = 0; i < Layout.Count; i++)
                Moved = Moved || !MultiLayoutSame(&Layout.Rects[i], &Control->Layout.Rects[i]);
            Control->Layout = Layout;
        }
    }
    if (!Drop)
        Control->Layout.Selected = Control->Pressed;
    Control->Dragging = FALSE;
    Control->DragIndex = -1;
    if (GetCapture() == Control->Window)
        ReleaseCapture();
    ArrangeControlRefit(Control);
    InvalidateRect(Control->Window, NULL, FALSE);
    if (Control->Layout.Selected != Control->Pressed)
        ArrangeControlNotify(Control, ACN_SELECT);
    if (Moved)
    {
        ArrangeControlTellSelected(Control, EVENT_OBJECT_LOCATIONCHANGE);
        ArrangeControlNotify(Control, ACN_MOVED);
    }
    ArrangeControlNotify(Control, ACN_DRAGDONE);
}

static VOID
ArrangeControlButtonDown(ARRANGE_CONTROL *Control, LONG x, LONG y)
{
    LONG Hit;
    RECT Tile;

    Hit = ArrangeHitTest(&Control->Fit, Control->Layout.Rects, Control->Layout.Count, Control->Layout.Selected, x, y);
    if (Hit < 0)
        return;
    Hit = (LONG)ArrangeControlLeader(&Control->Layout, (ULONG)Hit);
    Control->Pressed = Control->Layout.Selected;
    ArrangeControlSelect(Control, Hit);
    if (Control->Layout.Count < 2 || ArrangeDuplicated(Control->Layout.Rects, Control->Layout.Count, (ULONG)Hit))
    {
        if (Control->Layout.Selected != Control->Pressed)
            ArrangeControlNotify(Control, ACN_SELECT);
        return;
    }
    ArrangeControlTile(Control, (ULONG)Hit, &Tile);
    Control->Dragging = TRUE;
    Control->DragMoved = FALSE;
    Control->DragIndex = Hit;
    Control->DragStart.x = x;
    Control->DragStart.y = y;
    Control->Grab.x = x - Tile.left;
    Control->Grab.y = y - Tile.top;
    Control->DragTile = Tile;
    SetCapture(Control->Window);
}

static VOID
ArrangeControlDrag(ARRANGE_CONTROL *Control, LONG x, LONG y)
{
    if (!Control->DragMoved && labs(x - Control->DragStart.x) <= GetSystemMetrics(SM_CXDRAG) &&
        labs(y - Control->DragStart.y) <= GetSystemMetrics(SM_CYDRAG))
    {
        return;
    }
    Control->DragMoved = TRUE;
    OffsetRect(&Control->DragTile, x - Control->Grab.x - Control->DragTile.left, y - Control->Grab.y - Control->DragTile.top);
    InvalidateRect(Control->Window, NULL, FALSE);
}

static VOID
ArrangeControlKey(ARRANGE_CONTROL *Control, WPARAM Key)
{
    LONG StepX = Key == VK_LEFT ? -1 : Key == VK_RIGHT ? 1 : 0, StepY = Key == VK_UP ? -1 : Key == VK_DOWN ? 1 : 0;
    LONG Selected = Control->Layout.Selected;

    if (GetKeyState(VK_CONTROL) < 0)
    {
        if (Selected >= 0 &&
            ArrangeNudge(Control->Layout.Rects, Control->Layout.Count, (ULONG)Selected, Control->Layout.Main, StepX, StepY,
                         ArrangeControlSnap(Control)))
        {
            ArrangeControlRefit(Control);
            InvalidateRect(Control->Window, NULL, FALSE);
            ArrangeControlTellSelected(Control, EVENT_OBJECT_LOCATIONCHANGE);
            ArrangeControlNotify(Control, ACN_MOVED);
        }
        return;
    }
    if (StepX != 0 && ArrangeControlSelect(Control, ArrangeControlNeighbor(&Control->Layout, Selected, StepX)))
        ArrangeControlNotify(Control, ACN_SELECT);
}

static LRESULT
ArrangeControlSetLayout(ARRANGE_CONTROL *Control, const ARRANGE_LAYOUT *Layout)
{
    if (Layout == NULL || Layout->Count > ARRANGE_MAX_DISPLAYS || (Layout->Count && Layout->Main >= Layout->Count))
        return FALSE;
    if (Control->Dragging)
    {
        Control->Dragging = FALSE;
        Control->DragIndex = -1;
        if (GetCapture() == Control->Window)
            ReleaseCapture();
    }
    Control->Layout = *Layout;
    if (Control->Layout.Selected >= (LONG)Control->Layout.Count)
        Control->Layout.Selected = -1;
    if (Control->Layout.Selected >= 0)
        Control->Layout.Selected = (LONG)ArrangeControlLeader(&Control->Layout, (ULONG)Control->Layout.Selected);
    ArrangeControlRefit(Control);
    InvalidateRect(Control->Window, NULL, FALSE);
    NotifyWinEvent(EVENT_OBJECT_REORDER, Control->Window, OBJID_CLIENT, CHILDID_SELF);
    return TRUE;
}

static LRESULT
ArrangeControlTileCenter(const ARRANGE_CONTROL *Control, WPARAM Index)
{
    RECT Tile;

    if (Index >= Control->Layout.Count)
        return -1;
    ArrangeControlTile(Control, (ULONG)Index, &Tile);
    return MAKELRESULT((Tile.left + Tile.right) / 2, (Tile.top + Tile.bottom) / 2);
}

static LRESULT
ArrangeControlSelectTile(ARRANGE_CONTROL *Control, WPARAM Index, BOOL Focus)
{
    HWND Window = Control->Window;

    if (Control->Dragging || Index >= Control->Layout.Count)
        return FALSE;
    if (Focus)
        SetFocus(Window);
    if (ArrangeControlSelect(Control, (LONG)Index))
        ArrangeControlNotify(Control, ACN_SELECT);
    return TRUE;
}

static LRESULT CALLBACK
ArrangeControlProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    ARRANGE_CONTROL *Control = (ARRANGE_CONTROL *)GetWindowLongPtrW(Window, 0);
    PAINTSTRUCT Paint;
    HDC Dc;

    if (Control == NULL && Message != WM_NCCREATE)
        return DefWindowProcW(Window, Message, wParam, lParam);
    switch (Message)
    {
        case WM_NCCREATE:
            Control = (ARRANGE_CONTROL *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Control));
            if (Control == NULL)
                return FALSE;
            Control->Window = Window;
            Control->Layout.Selected = -1;
            Control->DragIndex = -1;
            Control->Pressed = -1;
            Control->Style.Background = GetSysColor(COLOR_WINDOW);
            Control->Style.Tile = GetSysColor(COLOR_BTNFACE);
            Control->Style.TileText = GetSysColor(COLOR_BTNTEXT);
            Control->Style.Border = GetSysColor(COLOR_BTNSHADOW);
            Control->Style.Selected = GetSysColor(COLOR_HIGHLIGHT);
            Control->Style.SelectedText = GetSysColor(COLOR_HIGHLIGHTTEXT);
            Control->Style.Accent = GetSysColor(COLOR_HOTLIGHT);
            SetWindowLongPtrW(Window, 0, (LONG_PTR)Control);
            break;
        case WM_NCDESTROY:
            SetWindowLongPtrW(Window, 0, 0);
            HeapFree(GetProcessHeap(), 0, Control);
            break;
        case WM_SIZE:
            if (!Control->Dragging)
                ArrangeControlRefit(Control);
            InvalidateRect(Window, NULL, FALSE);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            Dc = BeginPaint(Window, &Paint);
            if (Dc)
                ArrangeControlPaint(Control, Dc);
            EndPaint(Window, &Paint);
            return 0;
        case WM_SETFOCUS:
            ArrangeControlTellSelected(Control, EVENT_OBJECT_FOCUS);
            InvalidateRect(Window, NULL, FALSE);
            break;
        case WM_KILLFOCUS:
            InvalidateRect(Window, NULL, FALSE);
            break;
        case WM_GETDLGCODE:
            return DLGC_WANTARROWS | (Control->Dragging ? DLGC_WANTALLKEYS : 0);
        case WM_LBUTTONDOWN:
            SetFocus(Window);
            if (!Control->Dragging)
                ArrangeControlButtonDown(Control, (SHORT)LOWORD(lParam), (SHORT)HIWORD(lParam));
            return 0;
        case WM_MOUSEMOVE:
            if (Control->Dragging)
                ArrangeControlDrag(Control, (SHORT)LOWORD(lParam), (SHORT)HIWORD(lParam));
            return 0;
        case WM_LBUTTONUP:
            ArrangeControlEndDrag(Control, TRUE);
            return 0;
        case WM_CAPTURECHANGED:
            if ((HWND)lParam != Window)
                ArrangeControlEndDrag(Control, FALSE);
            return 0;
        case WM_CANCELMODE:
            ArrangeControlEndDrag(Control, FALSE);
            break;
        case WM_KEYDOWN:
            if (Control->Dragging)
            {
                if (wParam == VK_ESCAPE)
                    ArrangeControlEndDrag(Control, FALSE);
                return 0;
            }
            if (wParam == VK_LEFT || wParam == VK_RIGHT || wParam == VK_UP || wParam == VK_DOWN)
            {
                ArrangeControlKey(Control, wParam);
                return 0;
            }
            break;
        case ACM_SETLAYOUT:
            return ArrangeControlSetLayout(Control, (const ARRANGE_LAYOUT *)lParam);
        case ACM_GETLAYOUT:
            if (lParam == 0)
                return FALSE;
            *(ARRANGE_LAYOUT *)lParam = Control->Layout;
            return TRUE;
        case ACM_SETSTYLE:
            if (lParam == 0)
                return FALSE;
            Control->Style = *(const ARRANGE_STYLE *)lParam;
            if (!Control->Dragging)
                ArrangeControlRefit(Control);
            InvalidateRect(Window, NULL, FALSE);
            return TRUE;
        case ACM_GETCOUNT:
            return Control->Layout.Count;
        case ACM_GETNUMBER:
            return wParam < Control->Layout.Count ? Control->Layout.Numbers[wParam] : 0;
        case ACM_GETTILECENTER:
            return ArrangeControlTileCenter(Control, wParam);
        case ACM_ISDRAGGING:
            return Control->Dragging;
        case ACM_GETSELECTED:
            return Control->Layout.Selected;
        case ACM_GETTILENAME:
            return lParam != 0 && ArrangeControlName(Control, LOWORD(wParam), (PWSTR)lParam, HIWORD(wParam));
        case ACM_GETTILERECT:
            if (lParam == 0 || wParam >= Control->Layout.Count)
                return FALSE;
            ArrangeControlTile(Control, (ULONG)wParam, (RECT *)lParam);
            return TRUE;
        case ACM_HITTILE:
            if (lParam == 0)
                return -1;
            return ArrangeHitTest(&Control->Fit, Control->Layout.Rects, Control->Layout.Count, Control->Layout.Selected,
                                  ((const POINT *)lParam)->x, ((const POINT *)lParam)->y);
        case ACM_SELECTTILE:
            return ArrangeControlSelectTile(Control, wParam, lParam != 0);
        case WM_GETOBJECT:
            if ((LONG)lParam == OBJID_CLIENT)
                return ArrangeAccessibleObject(Window, wParam);
            break;
        default:
            break;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

BOOL
ArrangeControlRegister(HINSTANCE Instance)
{
    WNDCLASSW Class;

    ZeroMemory(&Class, sizeof(Class));
    Class.style = CS_HREDRAW | CS_VREDRAW;
    Class.lpfnWndProc = ArrangeControlProc;
    Class.cbWndExtra = sizeof(ARRANGE_CONTROL *);
    Class.hInstance = Instance;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = ARRANGE_CONTROL_CLASS;
    return RegisterClassW(&Class) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}
