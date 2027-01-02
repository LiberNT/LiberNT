/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows, button bars, pagers, timers and menus that only exist in the test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "menuhost.h"

enum HOST_CLASS { HostPlain, HostButtons, HostPager };

struct HOST_BUTTON
{
    TBBUTTON Info;
    WCHAR Text[80];
    LONG Width;
};

struct HOST_WINDOW
{
    HOST_CLASS Class;
    HWND Parent;
    DWORD Style, ExStyle;
    RECT Rect;
    BOOL Alive, Visible;
    SUBCLASSPROC Procedure;
    UINT_PTR ProcedureId;
    DWORD_PTR ProcedureData;
    HOST_BUTTON Buttons[32];
    UINT Count, StructSize, Extended;
    HIMAGELIST Images;
    HFONT Font;
    INT Hot;
    LPARAM ButtonSize, Padding;
    HWND Child;
    UINT_PTR Timer;
    UINT Delay;
    UINT Invalid;
};

struct HOST_POST
{
    HWND Window;
    UINT Message;
    WPARAM wParam;
    LPARAM lParam;
};

static HOST_WINDOW HostWindows[16];
static UINT HostWindowCount;
static HOST_POST HostPosts[8];
static UINT HostPostCount, HostCancels, HostLeaves;
static HWND HostForeground;

/* The module that holds the code of the menus */
#define HOST_MODULE ((HINSTANCE)2)
EXTERN_C BOOL WINAPI GetModuleHandleExW(DWORD, LPCWSTR, HMODULE *Module) { *Module = HOST_MODULE; return TRUE; }
static DWORD HostPosition;
static BOOL HostFlat, HostFullBar, HostNoWindow, HostHidesSigns;
static UINT HostMenuDelay = 400;
static POINT HostCursor;
static HWND HostCapture;

/* What a button bar tells its parent */
static LRESULT HostNotifySite(HWND From, UINT Message, WPARAM wParam, LPARAM lParam);

EXTERN_C int WINAPI lstrlenW(LPCWSTR Text) { return (int)wcslen(Text); }
EXTERN_C int WINAPI lstrcmpiW(LPCWSTR First, LPCWSTR Second)
{
    while (*First && towlower(*First) == towlower(*Second))
        First++, Second++;
    return (int)towlower(*First) - (int)towlower(*Second);
}

EXTERN_C BOOL WINAPI IsRectEmpty(const RECT *Rect) { return Rect->right <= Rect->left || Rect->bottom <= Rect->top; }
EXTERN_C BOOL WINAPI SetRect(LPRECT Rect, int Left, int Top, int Right, int Bottom)
{
    *Rect = { Left, Top, Right, Bottom };
    return TRUE;
}

static HWND HostHandle(UINT Index) { return (HWND)(ULONG_PTR)((Index + 1) * 8); }

static HOST_WINDOW *HostWindow(HWND Window)
{
    UINT Index = (UINT)((ULONG_PTR)Window / 8) - 1;

    return Window && Index < HostWindowCount && HostWindows[Index].Alive ? &HostWindows[Index] : NULL;
}

static UINT HostAliveWindows(HOST_CLASS Class)
{
    UINT Count = 0;

    for (UINT i = 0; i < HostWindowCount; i++)
        Count += HostWindows[i].Alive && HostWindows[i].Class == Class;
    return Count;
}

static LRESULT HostControlMessage(HWND Handle, UINT Message, WPARAM wParam, LPARAM lParam);

EXTERN_C LRESULT WINAPI SendMessageW(HWND Handle, UINT Message, WPARAM wParam, LPARAM lParam)
{
    HOST_WINDOW *Window = HostWindow(Handle);

    if (!Window || !Window->Procedure)
        return HostControlMessage(Handle, Message, wParam, lParam);
    return Window->Procedure(Handle, Message, wParam, lParam, Window->ProcedureId, Window->ProcedureData);
}
EXTERN_C LRESULT WINAPI DefSubclassProc(HWND Handle, UINT Message, WPARAM wParam, LPARAM lParam)
{
    return HostControlMessage(Handle, Message, wParam, lParam);
}
EXTERN_C BOOL WINAPI SetWindowSubclass(HWND Handle, SUBCLASSPROC Procedure, UINT_PTR Id, DWORD_PTR Data)
{
    HOST_WINDOW *Window = HostWindow(Handle);

    HOST_CHECK(Window && !Window->Procedure);
    Window->Procedure = Procedure;
    Window->ProcedureId = Id;
    Window->ProcedureData = Data;
    return TRUE;
}
EXTERN_C BOOL WINAPI RemoveWindowSubclass(HWND Handle, SUBCLASSPROC Procedure, UINT_PTR Id)
{
    HOST_CHECK(HostWindow(Handle)->Procedure == Procedure && HostWindow(Handle)->ProcedureId == Id);
    HostWindow(Handle)->Procedure = NULL;
    return TRUE;
}

/* A pager hands on to the site what its button bar says */
static LRESULT HostNotify(HWND Handle, NMHDR *Header, UINT Code)
{
    Header->hwndFrom = Handle;
    Header->idFrom = 0;
    Header->code = Code;
    return HostNotifySite(Handle, WM_NOTIFY, 0, (LPARAM)Header);
}

/* In a menu a line has its own height, in a menu bar every button its own width */
static RECT HostButtonRect(const HOST_WINDOW *Window, UINT Index)
{
    const LONG Width = LOWORD(Window->ButtonSize), Height = HIWORD(Window->ButtonSize);
    RECT Rect = {};

    for (UINT i = 0; i <= Index; i++)
    {
        const HOST_BUTTON &Button = Window->Buttons[i];

        if (Window->Style & CCS_VERT)
            Rect = { 0, Rect.bottom, Width, Rect.bottom + (Button.Info.fsStyle & BTNS_SEP ? Button.Info.iBitmap : Height) };
        else
            Rect = { Rect.right, 0, Rect.right + (Button.Width ? Button.Width : Width), Height };
        if (Button.Info.fsState & TBSTATE_HIDDEN)
            Rect.right = Rect.left, Rect.bottom = Rect.top;
    }
    return Rect;
}

/* A line has a negative number, and so has what lies outside */
static LRESULT HostHitButton(const HOST_WINDOW *Window, const POINT *Point)
{
    for (UINT i = 0; i < Window->Count; i++)
    {
        const RECT Rect = HostButtonRect(Window, i);

        if (Point->x >= Rect.left && Point->x < Rect.right && Point->y >= Rect.top && Point->y < Rect.bottom)
            return Window->Buttons[i].Info.fsStyle & BTNS_SEP ? -(LRESULT)i : (LRESULT)i;
    }
    return -(LRESULT)Window->Count - 1;
}

static LRESULT HostButtonsMessage(HWND Handle, HOST_WINDOW *Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    const TBBUTTONINFOW *Info = (const TBBUTTONINFOW *)lParam;
    NMTOOLBARW Notice = {};
    HOST_BUTTON *Button;
    INT Index;

    if (Message != TB_BUTTONSTRUCTSIZE && Message > WM_USER && Message < WM_USER + 200)
        HOST_CHECK(Window->StructSize == sizeof(TBBUTTON));
    switch (Message)
    {
        case TB_BUTTONSTRUCTSIZE:
            Window->StructSize = (UINT)wParam;
            return 0;
        case TB_ADDBUTTONSW:
            if (HostFullBar)
            {
                SetLastError(ERROR_NOT_ENOUGH_MEMORY);
                return FALSE;
            }
            for (UINT i = 0; i < wParam; i++)
                HostButtonsMessage(Handle, Window, TB_INSERTBUTTONW, Window->Count, (LPARAM)((const TBBUTTON *)lParam + i));
            return TRUE;
        case TB_INSERTBUTTONW:
            assert(Window->Count < _countof(Window->Buttons) && wParam <= Window->Count);
            Button = &Window->Buttons[wParam];
            memmove(Button + 1, Button, (Window->Count++ - wParam) * sizeof(*Button));
            Button->Info = *(const TBBUTTON *)lParam;
            Button->Text[0] = 0;
            Button->Width = 0;
            /* The bar has its own copy of the text */
            if (Button->Info.iString > 0xFFFF)
                StringCchCopyW(Button->Text, _countof(Button->Text), (PCWSTR)Button->Info.iString);
            return TRUE;
        case TB_DELETEBUTTON:
            if (wParam >= Window->Count)
                return FALSE;
            Notice.iItem = Window->Buttons[wParam].Info.idCommand;
            Notice.tbButton = Window->Buttons[wParam].Info;
            HostNotify(Handle, &Notice.hdr, TBN_DELETINGBUTTON);
            Window->Count--;
            memmove(&Window->Buttons[wParam], &Window->Buttons[wParam + 1], (Window->Count - wParam) * sizeof(HOST_BUTTON));
            return TRUE;
        case TB_HITTEST:
            return HostHitButton(Window, (const POINT *)lParam);
        case TB_SETBUTTONINFOW:
            HOST_CHECK(Info->cbSize == sizeof(*Info) && (Info->dwMask & TBIF_BYINDEX) && wParam < Window->Count);
            HOST_CHECK(!(Info->dwMask & ~(DWORD)(TBIF_BYINDEX | TBIF_SIZE | TBIF_STATE)));
            if (Info->dwMask & TBIF_SIZE)
                Window->Buttons[wParam].Width = Info->cx;
            if (Info->dwMask & TBIF_STATE)
                Window->Buttons[wParam].Info.fsState = Info->fsState;
            return TRUE;
        case TB_SETEXTENDEDSTYLE:
            Window->Extended = (UINT)lParam;
            return 0;
        case TB_SETHOTITEM:
            Index = Window->Hot;
            Window->Hot = (INT)wParam;
            return Index;
        case TB_GETITEMRECT:
            if (wParam >= Window->Count)
                return FALSE;
            *(RECT *)lParam = HostButtonRect(Window, (UINT)wParam);
            return TRUE;
        case TB_SETBUTTONSIZE:
            Window->ButtonSize = lParam;
            return TRUE;
        case TB_SETPADDING:
            Window->Padding = lParam;
            return 0;
        case TB_SETIMAGELIST:
            /* The bar does not own the list */
            Window->Images = (HIMAGELIST)lParam;
            return 0;
        case WM_SETFONT:
            Window->Font = (HFONT)wParam;
            return 0;
        case WM_QUERYUISTATE:
            return HostHidesSigns ? UISF_HIDEACCEL | UISF_HIDEFOCUS : 0;
    }
    return 0;
}

/* What of a window lies below the mouse */
static LRESULT HostPart = HTCLIENT;

static LRESULT HostControlMessage(HWND Handle, UINT Message, WPARAM wParam, LPARAM lParam)
{
    HOST_WINDOW *Window = HostWindow(Handle);

    if (Message == WM_CANCELMODE)
        HostCancels++;
    if (Message == WM_NCHITTEST)
        return HostPart;
    if (!Window)
        return 0;
    if (Window->Class == HostPager && Message == PGM_SETCHILD)
        Window->Child = (HWND)lParam;
    return Window->Class == HostButtons ? HostButtonsMessage(Handle, Window, Message, wParam, lParam) : 0;
}

EXTERN_C BOOL WINAPI PostMessageW(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    assert(HostPostCount < _countof(HostPosts));
    HostPosts[HostPostCount++] = { Window, Message, wParam, lParam };
    return HostWindow(Window) != NULL;
}

/* Delivers what was posted */
static void HostPump()
{
    for (UINT i = 0; i < HostPostCount; i++)
        SendMessageW(HostPosts[i].Window, HostPosts[i].Message, HostPosts[i].wParam, HostPosts[i].lParam);
    HostPostCount = 0;
}

static HWND HostCreate(HOST_CLASS Class, HWND Parent, DWORD Style, DWORD ExStyle, int X, int Y, int Width, int Height)
{
    HOST_WINDOW *Window = &HostWindows[HostWindowCount];

    assert(HostWindowCount < _countof(HostWindows));
    memset(Window, 0, sizeof(*Window));
    Window->Class = Class;
    Window->Parent = Parent;
    Window->Style = Style;
    Window->ExStyle = ExStyle;
    Window->Rect = { X, Y, X + Width, Y + Height };
    Window->Alive = TRUE;
    Window->Visible = !!(Style & WS_VISIBLE);
    Window->Hot = -1;
    Window->ButtonSize = MAKELPARAM(100, 20);
    return HostHandle(HostWindowCount++);
}

EXTERN_C HWND WINAPI CreateWindowExW(DWORD ExStyle, LPCWSTR Class, LPCWSTR, DWORD Style, int X, int Y, int Width, int Height,
                                     HWND Parent, HMENU, HINSTANCE Module, LPVOID)
{
    BOOL Pager = !wcscmp(Class, WC_PAGESCROLLERW);

    HOST_CHECK(Pager || !wcscmp(Class, TOOLBARCLASSNAMEW));
    HOST_CHECK(Module == HOST_MODULE && !X && !Y && !Width && !Height);
    HOST_CHECK(HostWindow(Parent) && (Style & WS_CHILD));
    if (HostNoWindow)
        return NULL;
    return HostCreate(Pager ? HostPager : HostButtons, Parent, Style, ExStyle, X, Y, Width, Height);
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
EXTERN_C HWND WINAPI GetAncestor(HWND Handle, UINT Kind)
{
    HOST_CHECK(Kind == GA_ROOT);
    while (GetParent(Handle))
        Handle = GetParent(Handle);
    return Handle;
}
EXTERN_C BOOL WINAPI IsWindow(HWND Handle) { return HostWindow(Handle) != NULL; }
EXTERN_C HWND WINAPI GetForegroundWindow() { return HostForeground; }
EXTERN_C DWORD WINAPI GetMessagePos() { return HostPosition; }
static INT HostKeyDown;
EXTERN_C SHORT WINAPI GetKeyState(INT Key) { return Key == HostKeyDown ? -128 : 0; }
EXTERN_C DWORD WINAPI GetCurrentThreadId();

EXTERN_C BOOL WINAPI GetClientRect(HWND Handle, LPRECT Rect)
{
    HOST_WINDOW *Window = HostWindow(Handle);

    if (!Window)
        return FALSE;
    *Rect = { 0, 0, Window->Rect.right - Window->Rect.left, Window->Rect.bottom - Window->Rect.top };
    return TRUE;
}
EXTERN_C BOOL WINAPI ClientToScreen(HWND Window, LPPOINT Point)
{
    for (; HostWindow(Window); Window = GetParent(Window))
    {
        Point->x += HostWindow(Window)->Rect.left;
        Point->y += HostWindow(Window)->Rect.top;
    }
    return TRUE;
}
EXTERN_C BOOL WINAPI ScreenToClient(HWND Window, LPPOINT Point)
{
    POINT Origin = {};

    ClientToScreen(Window, &Origin);
    Point->x -= Origin.x;
    Point->y -= Origin.y;
    return TRUE;
}

EXTERN_C int WINAPI MapWindowPoints(HWND From, HWND To, LPPOINT Points, UINT Count)
{
    HOST_CHECK(!To && Count == 2);
    for (UINT i = 0; i < Count; i++)
        ClientToScreen(From, &Points[i]);
    return 1;
}
EXTERN_C BOOL WINAPI OffsetRect(LPRECT Rect, int X, int Y)
{
    *Rect = { Rect->left + X, Rect->top + Y, Rect->right + X, Rect->bottom + Y };
    return TRUE;
}
EXTERN_C BOOL WINAPI TrackMouseEvent(LPTRACKMOUSEEVENT Event)
{
    HOST_CHECK(Event->cbSize == sizeof(*Event) && Event->dwFlags == TME_LEAVE && HostWindow(Event->hwndTrack));
    HostLeaves++;
    return TRUE;
}

/* The newest window lies on top */
EXTERN_C HWND WINAPI WindowFromPoint(POINT Point)
{
    for (UINT i = HostWindowCount; i-- > 0;)
    {
        POINT Place = Point;
        RECT Rect;

        if (!HostWindows[i].Alive || !GetClientRect(HostHandle(i), &Rect))
            continue;
        ScreenToClient(HostHandle(i), &Place);
        if (Place.x >= 0 && Place.y >= 0 && Place.x < Rect.right && Place.y < Rect.bottom)
            return HostHandle(i);
    }
    return NULL;
}
EXTERN_C BOOL WINAPI GetCursorPos(LPPOINT Point) { *Point = HostCursor; return TRUE; }
EXTERN_C HWND WINAPI GetCapture() { return HostCapture; }
EXTERN_C HWND WINAPI SetCapture(HWND Window)
{
    HWND Last = HostCapture;

    HostCapture = Window;
    return Last;
}
EXTERN_C BOOL WINAPI ReleaseCapture() { HostCapture = NULL; return TRUE; }

/* One hook of a kind at most */
struct HOST_HOOK
{
    INT Kind;
    HOOKPROC Procedure;
};
static HOST_HOOK HostHooks[2];

EXTERN_C HHOOK WINAPI SetWindowsHookExW(INT Kind, HOOKPROC Procedure, HINSTANCE Module, DWORD Thread)
{
    HOST_HOOK *Hook = &HostHooks[Kind == WH_MSGFILTER];

    HOST_CHECK(!Hook->Procedure && !Module && Thread == GetCurrentThreadId());
    *Hook = { Kind, Procedure };
    return (HHOOK)Hook;
}
EXTERN_C BOOL WINAPI UnhookWindowsHookEx(HHOOK Hook)
{
    HOST_CHECK(((HOST_HOOK *)Hook)->Procedure);
    *(HOST_HOOK *)Hook = {};
    return TRUE;
}
EXTERN_C LRESULT WINAPI CallNextHookEx(HHOOK, INT, WPARAM, LPARAM) { return 0; }

/* One thread is enough */
static LPVOID HostSlot;
EXTERN_C DWORD WINAPI GetCurrentThreadId() { return 9; }
EXTERN_C DWORD WINAPI TlsAlloc() { return 4; }
EXTERN_C LPVOID WINAPI TlsGetValue(DWORD Slot) { HOST_CHECK(Slot == 4); return HostSlot; }
EXTERN_C BOOL WINAPI TlsSetValue(DWORD Slot, LPVOID Value) { HOST_CHECK(Slot == 4); HostSlot = Value; return TRUE; }
EXTERN_C BOOL WINAPI InitOnceExecuteOnce(PINIT_ONCE Once, PINIT_ONCE_FN Function, PVOID Parameter, LPVOID *Context)
{
    if (!Once->Ptr)
        Once->Ptr = Function(Once, Parameter, Context) ? Once : NULL;
    return Once->Ptr != NULL;
}

EXTERN_C LPWSTR WINAPI CharUpperW(LPWSTR Text)
{
    HOST_CHECK(!((ULONG_PTR)Text >> 16));
    return (LPWSTR)(ULONG_PTR)towupper((wint_t)(ULONG_PTR)Text);
}
static UINT HostTranslated;
EXTERN_C BOOL WINAPI TranslateMessage(const MSG *) { HostTranslated++; return TRUE; }
EXTERN_C LRESULT WINAPI DispatchMessageW(const MSG *Message)
{
    return SendMessageW(Message->hwnd, Message->message, Message->wParam, Message->lParam);
}

EXTERN_C BOOL WINAPI SetWindowPos(HWND Handle, HWND, INT X, INT Y, INT Width, INT Height, UINT Flags)
{
    HOST_CHECK((Flags & ~SWP_NOMOVE) == (SWP_NOZORDER | SWP_NOACTIVATE));
    if (!HostWindow(Handle))
        return FALSE;
    HOST_CHECK(!(Flags & SWP_NOMOVE) || (!X && !Y));
    HostWindow(Handle)->Rect = { X, Y, X + Width, Y + Height };
    return TRUE;
}
EXTERN_C BOOL WINAPI ShowWindow(HWND Handle, INT Show)
{
    if (HostWindow(Handle))
        HostWindow(Handle)->Visible = Show != SW_HIDE;
    return TRUE;
}
EXTERN_C BOOL WINAPI InvalidateRect(HWND Handle, const RECT *, BOOL)
{
    if (HostWindow(Handle))
        HostWindow(Handle)->Invalid++;
    return TRUE;
}

/* A window has one timer at most */
EXTERN_C UINT_PTR WINAPI SetTimer(HWND Handle, UINT_PTR Id, UINT Delay, TIMERPROC)
{
    if (!HostWindow(Handle))
        return 0;
    HostWindow(Handle)->Timer = Id;
    HostWindow(Handle)->Delay = Delay;
    return Id;
}
EXTERN_C BOOL WINAPI KillTimer(HWND Handle, UINT_PTR Id)
{
    if (!HostWindow(Handle) || HostWindow(Handle)->Timer != Id)
        return FALSE;
    HostWindow(Handle)->Timer = 0;
    return TRUE;
}

static LONG HostFontHeight = -12;
EXTERN_C BOOL WINAPI SystemParametersInfoW(UINT Action, UINT Size, PVOID Value, UINT)
{
    NONCLIENTMETRICSW *Metrics = (NONCLIENTMETRICSW *)Value;

    HOST_CHECK(Action == SPI_GETFLATMENU || Action == SPI_GETMENUSHOWDELAY || Action == SPI_GETNONCLIENTMETRICS);
    if (Action == SPI_GETNONCLIENTMETRICS)
    {
        HOST_CHECK(Size == sizeof(*Metrics) && Metrics->cbSize == Size);
        Metrics->lfMenuFont.lfHeight = HostFontHeight;
        return TRUE;
    }
    *(UINT *)Value = Action == SPI_GETFLATMENU ? (UINT)HostFlat : HostMenuDelay;
    return TRUE;
}
EXTERN_C HRESULT WINAPI SetWindowTheme(HWND, LPCWSTR, LPCWSTR) { return S_OK; }

/* A menu keeps its items until it is destroyed */
struct HOST_MENU
{
    struct
    {
        UINT Id, Type, State;
        HOST_MENU *Menu;
        WCHAR Text[80];
    } Items[24];
    UINT Count;
};

static UINT HostMenus, HostTracks;
static UINT HostChoice;
static HMENU HostTrackedMenu;
static POINT HostTrackPoint;
static RECT HostTrackExclude;

static HOST_MENU *HostNewMenu()
{
    HostMenus++;
    return (HOST_MENU *)calloc(1, sizeof(HOST_MENU));
}

static HOST_MENU *HostAddItem(HOST_MENU *Menu, UINT Id, PCWSTR Text, HOST_MENU *Child = NULL, UINT Type = MFT_STRING)
{
    assert(Menu->Count < _countof(Menu->Items));
    Menu->Items[Menu->Count].Id = Id;
    Menu->Items[Menu->Count].Type = Type;
    Menu->Items[Menu->Count].Menu = Child;
    StringCchCopyW(Menu->Items[Menu->Count++].Text, 80, Text);
    return Menu;
}

EXTERN_C HMENU WINAPI CreatePopupMenu() { return (HMENU)HostNewMenu(); }
EXTERN_C BOOL WINAPI DestroyMenu(HMENU Handle)
{
    HOST_MENU *Menu = (HOST_MENU *)Handle;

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
    HOST_MENU *Menu = (HOST_MENU *)Handle;

    return Menu && Index >= 0 && (UINT)Index < Menu->Count ? (HMENU)Menu->Items[Index].Menu : NULL;
}
EXTERN_C INT WINAPI GetMenuItemCount(HMENU Handle) { return Handle ? ((HOST_MENU *)Handle)->Count : -1; }

EXTERN_C UINT WINAPI GetMenuState(HMENU Handle, UINT Item, UINT Flags)
{
    HOST_MENU *Menu = (HOST_MENU *)Handle;

    HOST_CHECK(Flags == MF_BYPOSITION);
    if (!Menu || Item >= Menu->Count)
        return ~0U;
    return Menu->Items[Item].State | (Menu->Items[Item].Menu ? MF_POPUP | Menu->Items[Item].Menu->Count << 8 : 0);
}

/* The number of an item for which the menu gives no information */
static UINT HostLostItem = ~0U;

EXTERN_C BOOL WINAPI GetMenuItemInfoW(HMENU Handle, UINT Item, BOOL ByPosition, LPMENUITEMINFOW Info)
{
    HOST_MENU *Menu = (HOST_MENU *)Handle;
    UINT Length;

    HOST_CHECK(Info->cbSize == sizeof(*Info) && ByPosition);
    if (!Menu || Item >= Menu->Count || Item == HostLostItem)
        return FALSE;
    if (Info->fMask & MIIM_FTYPE)
        Info->fType = Menu->Items[Item].Type;
    if (Info->fMask & MIIM_ID)
        Info->wID = Menu->Items[Item].Id;
    if (Info->fMask & MIIM_STATE)
        Info->fState = Menu->Items[Item].State;
    if (Info->fMask & MIIM_SUBMENU)
        Info->hSubMenu = (HMENU)Menu->Items[Item].Menu;
    if (Info->fMask & MIIM_STRING)
    {
        Length = lstrlenW(Menu->Items[Item].Text);
        if (Info->dwTypeData && Info->cch)
            StringCchCopyW(Info->dwTypeData, Info->cch, Menu->Items[Item].Text);
        Info->cch = Length;
    }
    return TRUE;
}

/* The menus of the system that are open have windows of their own */
#define HOST_SYSTEM_MENU 0x7000
static UINT HostSystemMenus = 1;

static BOOL HostIsSystemMenu(HWND Window) { return (ULONG_PTR)Window >= HOST_SYSTEM_MENU && (ULONG_PTR)Window < HOST_SYSTEM_MENU + HostSystemMenus; }

EXTERN_C BOOL WINAPI EnumThreadWindows(DWORD Thread, WNDENUMPROC Look, LPARAM Parameter)
{
    HOST_CHECK(Thread == GetCurrentThreadId());
    for (UINT i = 0; i < HostSystemMenus; i++)
    {
        if (!Look((HWND)(ULONG_PTR)(HOST_SYSTEM_MENU + i), Parameter))
            return FALSE;
    }
    return TRUE;
}

EXTERN_C BOOL WINAPI IsWindowVisible(HWND Window) { return HostIsSystemMenu(Window); }
EXTERN_C INT WINAPI GetClassNameW(HWND Window, LPWSTR Name, INT Length)
{
    HOST_CHECK(Length > 6);
    StringCchCopyW(Name, Length, HostIsSystemMenu(Window) ? L"#32768" : L"Other");
    return lstrlenW(Name);
}

/* The character of the key that opens a menu */
static UINT HostTakenCharacters;
EXTERN_C BOOL WINAPI PeekMessageW(LPMSG, HWND Window, UINT First, UINT Last, UINT Remove)
{
    HOST_CHECK(!Window && First == WM_CHAR && Last == WM_CHAR && Remove == PM_REMOVE);
    HostTakenCharacters++;
    return FALSE;
}

static void (*HostWhileTracked)();

EXTERN_C BOOL WINAPI TrackPopupMenuEx(HMENU Menu, UINT, INT X, INT Y, HWND, LPTPMPARAMS Parameters)
{
    HostTracks++;
    HostTrackedMenu = Menu;
    HostTrackPoint = { X, Y };
    HostTrackExclude = Parameters ? Parameters->rcExclude : RECT();
    if (HostWhileTracked)
        HostWhileTracked();
    return HostChoice;
}

/* Each point of the canvas holds the number of its colour, or that of an edge */
#define HOST_EDGE 0x40
#define HOST_LOW_EDGE 0x41
#define HOST_CANVAS ((HDC)0x33)
static BYTE HostCanvas[32][160];
static UINT HostFonts, HostSelected;
static COLORREF HostTextColor;

struct HOST_TEXT
{
    WCHAR Text[40];
    RECT Rect;
    INT Color;
    UINT Format;
};
static HOST_TEXT HostTexts[4];
static UINT HostTextCount;

struct HOST_PICTURE
{
    INT Image, X, Y;
    DWORD State;
};
static HOST_PICTURE HostPicture;

static void HostPaint(LONG Left, LONG Top, LONG Right, LONG Bottom, BYTE Value)
{
    for (LONG y = Top < 0 ? 0 : Top; y < Bottom && y < (LONG)_countof(HostCanvas); y++)
    {
        for (LONG x = Left < 0 ? 0 : Left; x < Right && x < (LONG)_countof(HostCanvas[0]); x++)
            HostCanvas[y][x] = Value;
    }
}
static void HostPaintFrame(const RECT *Rect, BYTE Value)
{
    HostPaint(Rect->left, Rect->top, Rect->right, Rect->top + 1, Value);
    HostPaint(Rect->left, Rect->bottom - 1, Rect->right, Rect->bottom, Value);
    HostPaint(Rect->left, Rect->top, Rect->left + 1, Rect->bottom, Value);
    HostPaint(Rect->right - 1, Rect->top, Rect->right, Rect->bottom, Value);
}

EXTERN_C HFONT WINAPI CreateFontIndirectW(const LOGFONTW *Font)
{
    HOST_CHECK(Font->lfHeight == HostFontHeight);
    HostFonts++;
    return (HFONT)(ULONG_PTR)(0x7000 - HostFontHeight);
}
static BOOL HostIsFont(HGDIOBJ Object) { return (ULONG_PTR)Object > 0x7000 && (ULONG_PTR)Object < 0x7100; }
EXTERN_C BOOL WINAPI DeleteObject(HGDIOBJ Object)
{
    HOST_CHECK(HostIsFont(Object));
    HostFonts--;
    return TRUE;
}
EXTERN_C HGDIOBJ WINAPI SelectObject(HDC, HGDIOBJ Object)
{
    HostSelected += HostIsFont(Object) ? 1 : -1;
    return (HGDIOBJ)0x11;
}
EXTERN_C HDC WINAPI GetDC(HWND Window) { HOST_CHECK(!Window); return (HDC)0x34; }
EXTERN_C int WINAPI ReleaseDC(HWND, HDC Target) { HOST_CHECK(Target == (HDC)0x34 && !HostSelected); return 1; }
EXTERN_C BOOL WINAPI GetTextMetricsW(HDC, LPTEXTMETRICW Metrics)
{
    HOST_CHECK(HostSelected == 1);
    Metrics->tmHeight = -HostFontHeight + 2;
    return TRUE;
}
EXTERN_C int WINAPI GetSystemMetrics(int Index) { HOST_CHECK(Index == SM_CXMENUCHECK); return 13; }
EXTERN_C int WINAPI SetBkMode(HDC, int Mode) { HOST_CHECK(Mode == TRANSPARENT); return 0; }
EXTERN_C COLORREF WINAPI SetTextColor(HDC, COLORREF Color) { HostTextColor = Color; return 0; }
EXTERN_C DWORD WINAPI GetSysColor(int Index) { return 0x1000 + Index; }
EXTERN_C HBRUSH WINAPI GetSysColorBrush(int Index) { return (HBRUSH)(ULONG_PTR)(0x2000 + Index); }
EXTERN_C int WINAPI FillRect(HDC Target, const RECT *Rect, HBRUSH Brush)
{
    HOST_CHECK(Target == HOST_CANVAS);
    HostPaint(Rect->left, Rect->top, Rect->right, Rect->bottom, (BYTE)((ULONG_PTR)Brush - 0x2000));
    return 1;
}
EXTERN_C int WINAPI FrameRect(HDC, const RECT *Rect, HBRUSH Brush)
{
    HostPaintFrame(Rect, (BYTE)((ULONG_PTR)Brush - 0x2000));
    return 1;
}
EXTERN_C BOOL WINAPI DrawEdge(HDC, LPRECT Rect, UINT Edge, UINT Flags)
{
    HOST_CHECK((Edge == BDR_RAISEDINNER || Edge == BDR_SUNKENOUTER) && Flags == BF_RECT);
    HostPaintFrame(Rect, Edge == BDR_RAISEDINNER ? HOST_EDGE : HOST_LOW_EDGE);
    return TRUE;
}

/* Every text is 50 wide */
EXTERN_C int WINAPI DrawTextW(HDC, LPCWSTR Text, int Length, LPRECT Rect, UINT Format)
{
    HOST_CHECK(Length == -1 && HostSelected == 1);
    if (Format & DT_CALCRECT)
    {
        Rect->right = Rect->left + 50;
        return 14;
    }
    assert(HostTextCount < _countof(HostTexts));
    StringCchCopyW(HostTexts[HostTextCount].Text, _countof(HostTexts[0].Text), Text);
    HostTexts[HostTextCount].Rect = *Rect;
    HostTexts[HostTextCount].Color = (INT)HostTextColor - 0x1000;
    HostTexts[HostTextCount++].Format = Format;
    return 14;
}
EXTERN_C BOOL WINAPI ImageList_DrawIndirect(IMAGELISTDRAWPARAMS *Draw)
{
    HOST_CHECK(Draw->cbSize == sizeof(*Draw) && Draw->himl && Draw->hdcDst == HOST_CANVAS && !Draw->cx && !Draw->cy);
    HOST_CHECK(Draw->fStyle == ILD_TRANSPARENT && Draw->rgbBk == CLR_NONE && Draw->rgbFg == CLR_NONE);
    HostPicture = { Draw->i, Draw->x, Draw->y, Draw->fState };
    return TRUE;
}

EXTERN_C VOID WINAPI InitializeCriticalSection(CRITICAL_SECTION *) {}
EXTERN_C VOID WINAPI DeleteCriticalSection(CRITICAL_SECTION *) {}
EXTERN_C HANDLE WINAPI GetProcessHeap() { return (HANDLE)3; }

static UINT HostBlocks;
EXTERN_C LPVOID WINAPI HeapAlloc(HANDLE, DWORD Flags, SIZE_T Size)
{
    HostBlocks++;
    return memset(malloc(Size), Flags & HEAP_ZERO_MEMORY ? 0 : 0xCD, Size);
}
EXTERN_C BOOL WINAPI HeapFree(HANDLE, DWORD, LPVOID Memory)
{
    HostBlocks -= Memory != NULL;
    free(Memory);
    return TRUE;
}
