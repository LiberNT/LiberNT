/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows, a rebar, a button bar and menus that only exist in the test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "toolbarhost.h"

enum HOST_CLASS { HostPlain, HostRebar, HostButtons };

struct HOST_WINDOW
{
    HOST_CLASS Class;
    HWND Parent;
    UINT_PTR Id;
    DWORD Style;
    RECT Rect;
    BOOL Alive, Visible;
    WNDPROC Procedure;
    UINT Last;
    WPARAM LastParameter;
};

struct HOST_BAND
{
    REBARBANDINFOW Info;
    WCHAR Text[80];
    UINT Row;
    LONG Height;
};

static HOST_WINDOW HostWindows[64];
static UINT HostWindowCount;
static HOST_BAND HostBands[32];
static UINT HostBandCount, HostRowCount, HostSizings;
static BOOL HostInLayout;
static HWND HostRebarWindow, HostCapture;
static DWORD HostPosition;
static UINT HostCursors, HostReleases, HostPosts;
static UINT HostInvalid;
static BYTE HostButtonState[0x10000];
static UINT HostCustomize;

enum { HostRowHeight = 20 };

EXTERN_C int WINAPI lstrlenW(LPCWSTR Text) { return (int)wcslen(Text); }
EXTERN_C LPWSTR WINAPI lstrcpynW(LPWSTR Target, LPCWSTR Source, INT Count)
{
    INT i;

    for (i = 0; i < Count - 1 && Source[i]; i++)
        Target[i] = Source[i];
    if (Count > 0)
        Target[i] = UNICODE_NULL;
    return Target;
}

static HWND HostHandle(UINT Index) { return (HWND)(ULONG_PTR)((Index + 1) * 8); }

static HOST_WINDOW *HostWindow(HWND Window)
{
    UINT Index = (UINT)((ULONG_PTR)Window / 8) - 1;

    return Window && Index < HostWindowCount && HostWindows[Index].Alive ? &HostWindows[Index] : NULL;
}

static LRESULT CALLBACK HostProcedure(HWND, UINT, WPARAM, LPARAM) { return 0; }

static HWND HostCreate(HOST_CLASS Class, HWND Parent, UINT_PTR Id, DWORD Style, int Width, int Height)
{
    HOST_WINDOW *Window = &HostWindows[HostWindowCount];

    assert(HostWindowCount < _countof(HostWindows));
    *Window = { Class, Parent, Id, Style, { 0, 0, Width, Height }, TRUE, !!(Style & WS_VISIBLE), HostProcedure };
    return HostHandle(HostWindowCount++);
}

static UINT HostAliveWindows(HOST_CLASS Class)
{
    UINT Count = 0;

    for (UINT i = 0; i < HostWindowCount; i++)
        Count += HostWindows[i].Alive && HostWindows[i].Class == Class;
    return Count;
}

/* The thunk of ATL speaks the calling convention of the target: the object and the procedure are read out of it */
static LRESULT HostCall(WNDPROC Procedure, HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    const BYTE *Thunk = (const BYTE *)Procedure;
    HWND Object;

    if (Procedure == HostProcedure)
        return 0;
    HOST_CHECK(Thunk[0] == 0x48 && Thunk[1] == 0xB9 && Thunk[10] == 0x48 && Thunk[11] == 0xB8);
    memcpy(&Object, Thunk + 2, sizeof(Object));
    memcpy(&Procedure, Thunk + 12, sizeof(Procedure));
    return Procedure(Object, Message, wParam, lParam);
}

static LRESULT HostNotifyParent(HWND Window, UINT Code)
{
    NMHDR Header = { Window, HostWindow(Window)->Id, Code };

    return SendMessageW(HostWindow(Window)->Parent, WM_NOTIFY, Header.idFrom, (LPARAM)&Header);
}

/* A row is as high as its highest band */
static LONG HostHeightOfRow(UINT Row)
{
    LONG Height = HostRowHeight;

    for (UINT i = 0; i < HostBandCount; i++)
    {
        if (HostBands[i].Row == Row)
            Height = max(Height, HostBands[i].Height);
    }
    return Height;
}

/* Bands stand in one row until one asks for a new row or the row is full */
static void HostLayout()
{
    HOST_WINDOW *Rebar = HostWindow(HostRebarWindow);
    LONG Width = 0, Height = 0;

    HostRowCount = 0;
    for (UINT i = 0; i < HostBandCount; i++)
    {
        REBARBANDINFOW *Info = &HostBands[i].Info;

        HostBands[i].Row = ~0U;
        if (Info->fStyle & RBBS_HIDDEN)
            continue;
        if (!HostRowCount || (Info->fStyle & RBBS_BREAK) || Width + (LONG)Info->cxMinChild > Rebar->Rect.right - Rebar->Rect.left)
        {
            HostRowCount++;
            Width = 0;
        }
        Width += Info->cxMinChild;
        HostBands[i].Row = HostRowCount - 1;
    }
    for (UINT Row = 0; Row < HostRowCount; Row++)
        Height += HostHeightOfRow(Row);
    if (HostInLayout || Height == Rebar->Rect.bottom - Rebar->Rect.top)
        return;
    HostInLayout = TRUE;
    Rebar->Rect.bottom = Rebar->Rect.top + Height;
    HostInLayout = FALSE;
    HostNotifyParent(HostRebarWindow, RBN_HEIGHTCHANGE);
}

static UINT HostBreaks()
{
    UINT Breaks = 0;

    for (UINT i = 0; i < HostBandCount; i++)
        Breaks += !!(HostBands[i].Info.fStyle & RBBS_BREAK);
    return Breaks;
}

static HOST_BAND *HostFindBand(UINT Id)
{
    for (UINT i = 0; i < HostBandCount; i++)
    {
        if (HostBands[i].Info.wID == Id)
            return &HostBands[i];
    }
    return NULL;
}

static BOOL HostSetBand(HOST_BAND *Band, const REBARBANDINFOW *Info)
{
    REBARBANDINFOW *Own = &Band->Info;

    if (Info->fMask & RBBIM_STYLE)
        Own->fStyle = Info->fStyle;
    if (Info->fMask & RBBIM_TEXT)
    {
        /* The rebar reads the text up to its end */
        UINT Length = 0;

        while (Info->lpText[Length])
            Length++;
        HOST_CHECK(Length < _countof(Band->Text));
        memcpy(Band->Text, Info->lpText, min(Length + 1, _countof(Band->Text)) * sizeof(WCHAR));
    }
    if (Info->fMask & RBBIM_CHILD)
        Own->hwndChild = Info->hwndChild;
    if (Info->fMask & RBBIM_CHILDSIZE)
    {
        Own->cxMinChild = Info->cxMinChild;
        Own->cyMinChild = Info->cyMinChild;
        Own->cyChild = Info->cyChild;
        Own->cyMaxChild = Info->cyMaxChild;
        Own->cyIntegral = Info->cyIntegral;
    }
    if (Info->fMask & RBBIM_SIZE)
        Own->cx = Info->cx;
    if (Info->fMask & RBBIM_ID)
        Own->wID = Info->wID;
    if (Info->fMask & RBBIM_IDEALSIZE)
        Own->cxIdeal = Info->cxIdeal;
    if (Info->fMask & RBBIM_LPARAM)
        Own->lParam = Info->lParam;
    if (Info->fMask & RBBIM_COLORS)
        Own->clrBack = Info->clrBack;
    HostLayout();
    return TRUE;
}

static BOOL HostGetBand(const HOST_BAND *Band, REBARBANDINFOW *Info)
{
    REBARBANDINFOW Copy = Band->Info;

    if (Info->fMask & RBBIM_TEXT)
        lstrcpynW(Info->lpText, Band->Text, Info->cch);
    Copy.cbSize = Info->cbSize;
    Copy.fMask = Info->fMask;
    Copy.lpText = Info->lpText;
    Copy.cch = Info->cch;
    /* Only what the caller asks for is written */
    if (!(Info->fMask & RBBIM_STYLE))
        Copy.fStyle = Info->fStyle;
    if (!(Info->fMask & RBBIM_ID))
        Copy.wID = Info->wID;
    if (!(Info->fMask & RBBIM_CHILD))
        Copy.hwndChild = Info->hwndChild;
    if (!(Info->fMask & RBBIM_LPARAM))
        Copy.lParam = Info->lParam;
    if (!(Info->fMask & RBBIM_SIZE))
        Copy.cx = Info->cx;
    *Info = Copy;
    return TRUE;
}

/* A large height is filled with rows, a small one takes them back */
static BOOL HostSizeToRect(const RECT *Rect)
{
    LONG Rows = max((LONG)(Rect->bottom - Rect->top + HostRowHeight / 2) / HostRowHeight, 1);

    for (UINT i = 1; i < HostBandCount && (LONG)HostRowCount < Rows; i++)
    {
        if (HostBands[i].Row != ~0U && HostBands[i].Row == HostBands[i - 1].Row)
        {
            HostBands[i].Info.fStyle |= RBBS_BREAK;
            HostInLayout = TRUE;
            HostLayout();
            HostInLayout = FALSE;
        }
    }
    for (UINT i = HostBandCount; i-- > 1 && (LONG)HostRowCount > Rows; )
    {
        if (HostBands[i].Row != ~0U && (HostBands[i].Info.fStyle & RBBS_BREAK))
        {
            HostBands[i].Info.fStyle &= ~RBBS_BREAK;
            HostInLayout = TRUE;
            HostLayout();
            HostInLayout = FALSE;
        }
    }
    HostLayout();
    return TRUE;
}

static LRESULT HostRebarMessage(UINT Message, WPARAM wParam, LPARAM lParam)
{
    HOST_BAND Band;

    switch (Message)
    {
        case RB_GETBANDCOUNT:
            return HostBandCount;
        case RB_GETROWCOUNT:
            return HostRowCount;
        case RB_GETROWHEIGHT:
            /* The index is that of a band, the height that of its row */
            return wParam < HostBandCount ? HostHeightOfRow(HostBands[wParam].Row) : -1;
        case RB_IDTOINDEX:
            return HostFindBand((UINT)wParam) ? HostFindBand((UINT)wParam) - HostBands : -1;
        case RB_SIZETORECT:
            HostSizings++;
            return HostSizeToRect((const RECT *)lParam);
        case RB_INSERTBANDW:
            assert(HostBandCount < _countof(HostBands));
            memset(&HostBands[HostBandCount], 0, sizeof(HOST_BAND));
            return HostSetBand(&HostBands[HostBandCount++], (const REBARBANDINFOW *)lParam);
        case RB_HITTEST:
        {
            RBHITTESTINFO *Hit = (RBHITTESTINFO *)lParam;

            Hit->iBand = -1;
            for (UINT i = 0; i < HostBandCount; i++)
            {
                if (Hit->pt.y >= 0 && (UINT)Hit->pt.y / HostRowHeight == HostBands[i].Row && Hit->iBand < 0 && Hit->pt.x >= 0)
                    Hit->iBand = i;
            }
            return Hit->iBand;
        }
    }
    if (wParam >= HostBandCount)
        return FALSE;
    switch (Message)
    {
        case RB_GETBANDINFOW:
            return HostGetBand(&HostBands[wParam], (REBARBANDINFOW *)lParam);
        case RB_SETBANDINFOW:
            return HostSetBand(&HostBands[wParam], (const REBARBANDINFOW *)lParam);
        case RB_SHOWBAND:
            HostBands[wParam].Info.fStyle &= ~RBBS_HIDDEN;
            HostBands[wParam].Info.fStyle |= lParam ? 0 : RBBS_HIDDEN;
            HostLayout();
            return TRUE;
        case RB_DELETEBAND:
        case RB_MOVEBAND:
            Band = HostBands[wParam];
            for (UINT i = (UINT)wParam; i + 1 < HostBandCount; i++)
                HostBands[i] = HostBands[i + 1];
            if (Message == RB_DELETEBAND)
            {
                HostBandCount--;
                HostLayout();
                return TRUE;
            }
            for (UINT i = HostBandCount - 1; i > (UINT)lParam; i--)
                HostBands[i] = HostBands[i - 1];
            HostBands[lParam] = Band;
            HostLayout();
            return TRUE;
    }
    return 0;
}

static LRESULT HostButtonsMessage(UINT Message, WPARAM wParam, LPARAM lParam)
{
    static const RECT Button = { 10, 0, 40, HostRowHeight };

    switch (Message)
    {
        case TB_SETSTATE:
            HostButtonState[(WORD)wParam] = (BYTE)lParam;
            return TRUE;
        case TB_GETSTATE:
            return HostButtonState[(WORD)wParam];
        case TB_GETRECT:
            *(RECT *)lParam = Button;
            return TRUE;
        case TB_GETIMAGELIST:
            return 1;
        case TB_CUSTOMIZE:
            HostCustomize++;
            return 0;
        case TB_ADDSTRINGW:
            return 7;
    }
    return 0;
}

EXTERN_C LRESULT WINAPI SendMessageW(HWND Handle, UINT Message, WPARAM wParam, LPARAM lParam)
{
    HOST_WINDOW *Window = HostWindow(Handle);

    if (!Window)
        return 0;
    Window->Last = Message;
    Window->LastParameter = wParam;
    if (Window->Procedure != HostProcedure)
        return HostCall(Window->Procedure, Handle, Message, wParam, lParam);
    if (Window->Class == HostRebar)
        return HostRebarMessage(Message, wParam, lParam);
    return Window->Class == HostButtons ? HostButtonsMessage(Message, wParam, lParam) : 0;
}

EXTERN_C BOOL WINAPI PostMessageW(HWND Handle, UINT Message, WPARAM wParam, LPARAM lParam)
{
    HostPosts++;
    return HostWindow(Handle) != NULL;
}

EXTERN_C LRESULT WINAPI CallWindowProcW(WNDPROC Procedure, HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    return HostCall(Procedure, Window, Message, wParam, lParam);
}
EXTERN_C LRESULT WINAPI DefWindowProcW(HWND, UINT, WPARAM, LPARAM) { return 0; }

EXTERN_C LONG_PTR WINAPI SetWindowLongPtrW(HWND Handle, INT Index, LONG_PTR Value)
{
    HOST_WINDOW *Window = HostWindow(Handle);
    LONG_PTR Old = Window ? (LONG_PTR)Window->Procedure : 0;

    HOST_CHECK(Index == GWLP_WNDPROC);
    if (Window)
        Window->Procedure = Value == (LONG_PTR)DefWindowProcW ? HostProcedure : (WNDPROC)Value;
    return Old;
}
EXTERN_C LONG_PTR WINAPI GetWindowLongPtrW(HWND Handle, INT)
{
    return HostWindow(Handle) ? (LONG_PTR)HostWindow(Handle)->Procedure : 0;
}

EXTERN_C HWND WINAPI SHCreateWorkerWindowW(WNDPROC, HWND Parent, DWORD, DWORD Style, HMENU Id, LONG_PTR)
{
    return HostCreate(HostPlain, Parent, (UINT_PTR)Id, Style, 0, 0);
}

EXTERN_C HWND WINAPI CreateWindowExW(DWORD, LPCWSTR Class, LPCWSTR, DWORD Style, int, int, int Width, int Height, HWND Parent,
                                     HMENU Id, HINSTANCE, LPVOID)
{
    HOST_CHECK(!wcscmp(Class, REBARCLASSNAMEW));
    HostBandCount = HostRowCount = 0;
    return HostRebarWindow = HostCreate(HostRebar, Parent, (UINT_PTR)Id, Style, Width, Height);
}

EXTERN_C BOOL WINAPI DestroyWindow(HWND Handle)
{
    if (!HostWindow(Handle))
        return FALSE;
    SendMessageW(Handle, WM_DESTROY, 0, 0);
    for (UINT i = 0; i < HostWindowCount; i++)
    {
        if (HostWindows[i].Alive && HostWindows[i].Parent == Handle)
            DestroyWindow(HostHandle(i));
    }
    SendMessageW(Handle, WM_NCDESTROY, 0, 0);
    HostWindow(Handle)->Alive = FALSE;
    return TRUE;
}

EXTERN_C HWND WINAPI GetParent(HWND Handle) { return HostWindow(Handle) ? HostWindow(Handle)->Parent : NULL; }

EXTERN_C BOOL WINAPI IsChild(HWND Parent, HWND Window)
{
    while ((Window = GetParent(Window)))
    {
        if (Window == Parent)
            return TRUE;
    }
    return FALSE;
}

/* The place of a window on the screen */
static POINT HostOrigin(HWND Window)
{
    POINT Origin = {};

    for (; Window; Window = GetParent(Window))
    {
        Origin.x += HostWindow(Window)->Rect.left;
        Origin.y += HostWindow(Window)->Rect.top;
    }
    return Origin;
}

EXTERN_C BOOL WINAPI GetWindowRect(HWND Handle, LPRECT Rect)
{
    HOST_WINDOW *Window = HostWindow(Handle);
    POINT Origin;

    if (!Window)
        return FALSE;
    Origin = HostOrigin(Handle);
    *Rect = { Origin.x, Origin.y, Origin.x + Window->Rect.right - Window->Rect.left,
              Origin.y + Window->Rect.bottom - Window->Rect.top };
    return TRUE;
}

EXTERN_C BOOL WINAPI GetClientRect(HWND Handle, LPRECT Rect)
{
    if (!GetWindowRect(Handle, Rect))
        return FALSE;
    *Rect = { 0, 0, Rect->right - Rect->left, Rect->bottom - Rect->top };
    return TRUE;
}

EXTERN_C BOOL WINAPI ScreenToClient(HWND Window, LPPOINT Point)
{
    POINT Origin = HostOrigin(Window);

    Point->x -= Origin.x;
    Point->y -= Origin.y;
    return TRUE;
}

EXTERN_C int WINAPI MapWindowPoints(HWND From, HWND To, LPPOINT Points, UINT Count)
{
    POINT Origin = HostOrigin(From);

    for (UINT i = 0; i < Count; i++)
    {
        Points[i].x += Origin.x;
        Points[i].y += Origin.y;
    }
    return To ? 0 : 1;
}

EXTERN_C BOOL WINAPI SetWindowPos(HWND Handle, HWND, INT X, INT Y, INT Width, INT Height, UINT Flags)
{
    HOST_WINDOW *Window = HostWindow(Handle);
    RECT Old;

    if (!Window)
        return FALSE;
    Old = Window->Rect;
    if (Flags & SWP_NOMOVE)
        X = Old.left, Y = Old.top;
    if (Flags & SWP_NOSIZE)
        Width = Old.right - Old.left, Height = Old.bottom - Old.top;
    Window->Rect = { X, Y, X + Width, Y + Height };
    if (Width == Old.right - Old.left && Height == Old.bottom - Old.top)
        return TRUE;
    if (Window->Class == HostRebar)
        HostLayout();
    else
        SendMessageW(Handle, WM_SIZE, SIZE_RESTORED, MAKELPARAM(Width, Height));
    return TRUE;
}

EXTERN_C BOOL WINAPI ShowWindow(HWND Handle, INT Show)
{
    if (HostWindow(Handle))
        HostWindow(Handle)->Visible = Show != SW_HIDE;
    return TRUE;
}

EXTERN_C BOOL WINAPI InvalidateRect(HWND, const RECT *, BOOL) { HostInvalid++; return TRUE; }
EXTERN_C int WINAPI GetDlgCtrlID(HWND Handle) { return HostWindow(Handle) ? (int)HostWindow(Handle)->Id : 0; }
EXTERN_C DWORD WINAPI GetMessagePos() { return HostPosition; }
EXTERN_C HWND WINAPI SetCapture(HWND Window) { HWND Old = HostCapture; HostCapture = Window; return Old; }
EXTERN_C BOOL WINAPI ReleaseCapture()
{
    HWND Old = HostCapture;

    HostReleases++;
    HostCapture = NULL;
    SendMessageW(Old, WM_CAPTURECHANGED, 0, 0);
    return TRUE;
}
EXTERN_C HCURSOR WINAPI LoadCursorW(HINSTANCE, LPCWSTR) { return (HCURSOR)1; }
EXTERN_C HCURSOR WINAPI SetCursor(HCURSOR) { HostCursors++; return NULL; }
EXTERN_C int WINAPI GetSystemMetrics(int) { return 0; }

/* A menu keeps its items until they are deleted */
struct HOST_MENU
{
    struct
    {
        UINT Id, Checked, Disabled;
        HOST_MENU *Menu;
        WCHAR Text[80];
    } Items[24];
    UINT Count;
};

static UINT HostMenus, HostTracks;
static int HostChoice;
static POINT HostTrackPoint;
static HOST_MENU HostTracked;

static HOST_MENU *HostMenu(HMENU Menu) { return (HOST_MENU *)Menu; }

static HOST_MENU *HostNewMenu()
{
    HostMenus++;
    return (HOST_MENU *)calloc(1, sizeof(HOST_MENU));
}

static HOST_MENU *HostAddItem(HOST_MENU *Menu, UINT Id, HOST_MENU *Child = NULL, PCWSTR Text = L"")
{
    assert(Menu->Count < _countof(Menu->Items));
    Menu->Items[Menu->Count].Id = Id;
    Menu->Items[Menu->Count].Menu = Child;
    lstrcpynW(Menu->Items[Menu->Count++].Text, Text, 80);
    return Menu;
}

/* The place of a command in the menu and those below it */
static int HostFindItem(HOST_MENU **Menu, UINT Id)
{
    for (UINT i = 0; i < (*Menu)->Count; i++)
    {
        HOST_MENU *Child = (*Menu)->Items[i].Menu;
        int Index;

        if ((*Menu)->Items[i].Id == Id)
            return i;
        if (Child && (Index = HostFindItem(&Child, Id)) >= 0)
        {
            *Menu = Child;
            return Index;
        }
    }
    return -1;
}

EXTERN_C HMENU WINAPI CreatePopupMenu() { return (HMENU)HostNewMenu(); }

EXTERN_C HMENU WINAPI LoadMenuW(HINSTANCE, LPCWSTR Name)
{
    static const UINT Commands[] = { IDM_TOOLBARS_STANDARDBUTTONS, IDM_TOOLBARS_ADDRESSBAR, IDM_TOOLBARS_LINKSBAR,
                                     IDM_TOOLBARS_LOCKTOOLBARS, IDM_TOOLBARS_CUSTOMIZE, IDM_TOOLBARS_TEXTLABELS,
                                     IDM_TOOLBARS_GOBUTTON };
    HOST_MENU *Menu = HostNewMenu();

    HOST_CHECK(Name == MAKEINTRESOURCEW(IDM_CABINET_CONTEXTMENU));
    for (UINT i = 0; i < _countof(Commands); i++)
        HostAddItem(Menu, Commands[i]);
    return (HMENU)HostAddItem(HostNewMenu(), 0, Menu);
}

EXTERN_C BOOL WINAPI DestroyMenu(HMENU Handle)
{
    HOST_MENU *Menu = HostMenu(Handle);

    if (!Menu)
        return FALSE;
    for (UINT i = 0; i < Menu->Count; i++)
        DestroyMenu((HMENU)Menu->Items[i].Menu);
    HostMenus--;
    free(Menu);
    return TRUE;
}

EXTERN_C HMENU WINAPI GetSubMenu(HMENU Handle, INT Index)
{
    HOST_MENU *Menu = HostMenu(Handle);

    return Menu && (UINT)Index < Menu->Count ? (HMENU)Menu->Items[Index].Menu : NULL;
}

EXTERN_C BOOL WINAPI GetMenuItemInfoW(HMENU Handle, UINT Item, BOOL ByPosition, LPMENUITEMINFOW Info)
{
    HOST_MENU *Menu = HostMenu(Handle);
    int Index = Menu && !ByPosition ? HostFindItem(&Menu, Item) : -1;

    HOST_CHECK(Info->cbSize == sizeof(*Info) && Info->fMask == MIIM_SUBMENU);
    if (Index < 0)
        return FALSE;
    Info->hSubMenu = (HMENU)Menu->Items[Index].Menu;
    return TRUE;
}

EXTERN_C BOOL WINAPI DeleteMenu(HMENU Handle, UINT Item, UINT)
{
    HOST_MENU *Menu = HostMenu(Handle);
    int Index = Menu ? HostFindItem(&Menu, Item) : -1;

    if (Index < 0)
        return FALSE;
    Menu->Count--;
    memmove(&Menu->Items[Index], &Menu->Items[Index + 1], (Menu->Count - Index) * sizeof(Menu->Items[0]));
    return TRUE;
}

EXTERN_C BOOL WINAPI AppendMenuW(HMENU Menu, UINT Flags, UINT_PTR Id, LPCWSTR Text)
{
    HostAddItem(HostMenu(Menu), Flags & MF_SEPARATOR ? 0 : (UINT)Id, NULL, Text ? Text : L"");
    return TRUE;
}

EXTERN_C DWORD WINAPI SHCheckMenuItem(HMENU Handle, UINT Id, BOOL Check)
{
    HOST_MENU *Menu = HostMenu(Handle);
    int Index = HostFindItem(&Menu, Id);

    if (Index >= 0)
        Menu->Items[Index].Checked = !!Check;
    return 0;
}

EXTERN_C UINT WINAPI SHEnableMenuItem(HMENU Handle, UINT Id, BOOL Enable)
{
    HOST_MENU *Menu = HostMenu(Handle);
    int Index = HostFindItem(&Menu, Id);

    if (Index >= 0)
        Menu->Items[Index].Disabled = !Enable;
    return 0;
}

EXTERN_C BOOL WINAPI TrackPopupMenuEx(HMENU Menu, UINT Flags, INT X, INT Y, HWND Window, LPTPMPARAMS)
{
    HOST_CHECK((Flags & TPM_RETURNCMD) && HostWindow(Window));
    HostTracks++;
    HostTrackPoint = { X, Y };
    HostTracked = *HostMenu(Menu);
    return HostChoice;
}
EXTERN_C BOOL WINAPI TrackPopupMenu(HMENU Menu, UINT Flags, INT X, INT Y, INT, HWND Window, const RECT *)
{
    return TrackPopupMenuEx(Menu, Flags, X, Y, Window, NULL);
}

/* What the shown menu said of a command: -1 when it did not have it */
static int HostItemState(UINT Id)
{
    HOST_MENU *Menu = &HostTracked;
    int Index = HostFindItem(&Menu, Id);

    return Index < 0 ? -1 : (int)(Menu->Items[Index].Checked | Menu->Items[Index].Disabled << 1);
}

EXTERN_C int WINAPI LoadStringW(HINSTANCE, UINT, LPWSTR Text, INT Length)
{
    return lstrlenW(lstrcpynW(Text, L"History", Length));
}

/* What the views button is drawn with */
static UINT HostIcons, HostImages, HostTriangles, HostSaved;

EXTERN_C HANDLE WINAPI LoadImageW(HINSTANCE, LPCWSTR Name, UINT, int, int, UINT)
{
    HOST_CHECK(Name == MAKEINTRESOURCEW(IDI_TOOLBAR_IMAGE_11));
    HostIcons++;
    return (HANDLE)1;
}
EXTERN_C BOOL WINAPI DestroyIcon(HICON) { HostIcons--; return TRUE; }
EXTERN_C int WINAPI SaveDC(HDC) { return ++HostSaved; }
EXTERN_C BOOL WINAPI RestoreDC(HDC, int) { HostSaved--; return TRUE; }
EXTERN_C int WINAPI IntersectClipRect(HDC, int, int, int, int) { return 1; }
EXTERN_C HTHEME WINAPI GetWindowTheme(HWND) { return NULL; }
EXTERN_C BOOL WINAPI DrawEdge(HDC, LPRECT, UINT, UINT) { return TRUE; }
EXTERN_C HRESULT WINAPI DrawThemeBackground(HTHEME, HDC, int, int, const RECT *, const RECT *) { return S_OK; }
EXTERN_C BOOL WINAPI ImageList_GetIconSize(HIMAGELIST, int *Width, int *Height) { *Width = *Height = 16; return TRUE; }
EXTERN_C BOOL WINAPI ImageList_Draw(HIMAGELIST, INT, HDC, INT, INT, UINT) { HostImages++; return TRUE; }
EXTERN_C BOOL WINAPI DrawIconEx(HDC, INT, INT, HICON, INT, INT, UINT, HBRUSH, UINT) { HostTriangles++; return TRUE; }
EXTERN_C int WINAPI SetBkMode(HDC, int) { return 0; }
EXTERN_C COLORREF WINAPI SetTextColor(HDC, COLORREF) { return 0; }
EXTERN_C DWORD WINAPI GetSysColor(int) { return 0; }
EXTERN_C int WINAPI DrawTextW(HDC, LPCWSTR, int, LPRECT, UINT) { return 0; }

/* What the sources log goes nowhere */
EXTERN_C VOID WINAPI OutputDebugStringA(LPCSTR) {}
EXTERN_C int ros_dbg_log(enum __wine_debug_class, struct __wine_debug_channel *, const char *, const char *, const int,
                         const char *, ...) { return 0; }
EXTERN_C const char *wine_dbg_sprintf(const char *, ...) { return ""; }

EXTERN_C VOID WINAPI InitializeCriticalSection(CRITICAL_SECTION *) {}
EXTERN_C VOID WINAPI DeleteCriticalSection(CRITICAL_SECTION *) {}
EXTERN_C VOID WINAPI InitializeSListHead(PSLIST_HEADER) {}
EXTERN_C BOOL WINAPI FlushInstructionCache(HANDLE, LPCVOID, SIZE_T) { return TRUE; }
EXTERN_C HANDLE WINAPI GetCurrentProcess() { return (HANDLE)-1; }
EXTERN_C LPVOID WINAPI VirtualAlloc(LPVOID, SIZE_T Size, DWORD, DWORD) { return malloc(Size); }
EXTERN_C BOOL WINAPI VirtualFree(LPVOID Memory, SIZE_T, DWORD) { free(Memory); return TRUE; }
EXTERN_C BOOL WINAPI GetModuleHandleExW(DWORD, LPCWSTR, HMODULE *Module) { *Module = (HMODULE)1; return TRUE; }
