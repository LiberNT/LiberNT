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
};

struct HOST_WINDOW
{
    HOST_CLASS Class;
    HWND Parent;
    DWORD Style, ExStyle;
    RECT Rect;
    BOOL Alive, Visible;
    WNDPROC Procedure;
    HOST_BUTTON Buttons[32];
    UINT Count, StructSize;
    HIMAGELIST Images;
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
static UINT HostPostCount, HostCancels, HostPagerTimers;
static HWND HostForeground;
static DWORD HostPosition;
static BOOL HostFlat, HostThemed, HostFullBar, HostNoWindow;
static UINT HostMenuDelay = 400;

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

static LRESULT CALLBACK HostProcedure(HWND, UINT, WPARAM, LPARAM) { return 0; }

static UINT HostAliveWindows(HOST_CLASS Class)
{
    UINT Count = 0;

    for (UINT i = 0; i < HostWindowCount; i++)
        Count += HostWindows[i].Alive && HostWindows[i].Class == Class;
    return Count;
}

static LRESULT HostControlMessage(HWND Handle, UINT Message, WPARAM wParam, LPARAM lParam);

/* The thunk of ATL speaks the calling convention of the target: the object and the procedure are read out of it */
static LRESULT HostCall(WNDPROC Procedure, HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    const BYTE *Thunk = (const BYTE *)Procedure;
    HWND Object;

    if (Procedure == HostProcedure)
        return HostControlMessage(Window, Message, wParam, lParam);
    HOST_CHECK(Thunk[0] == 0x48 && Thunk[1] == 0xB9 && Thunk[10] == 0x48 && Thunk[11] == 0xB8);
    memcpy(&Object, Thunk + 2, sizeof(Object));
    memcpy(&Procedure, Thunk + 12, sizeof(Procedure));
    return Procedure(Object, Message, wParam, lParam);
}

EXTERN_C LRESULT WINAPI SendMessageW(HWND Handle, UINT Message, WPARAM wParam, LPARAM lParam)
{
    HOST_WINDOW *Window = HostWindow(Handle);

    return Window ? HostCall(Window->Procedure, Handle, Message, wParam, lParam) : 0;
}

/* The parent of a button bar is its pager, or the window of the site */
static LRESULT HostNotify(HWND Handle, NMHDR *Header, UINT Code)
{
    HWND Parent = HostWindow(Handle)->Parent;

    Header->hwndFrom = Handle;
    Header->idFrom = 0;
    Header->code = Code;
    if (HostWindow(Parent) && HostWindow(Parent)->Class == HostPager)
        return SendMessageW(Parent, WM_NOTIFY, 0, (LPARAM)Header);
    return HostNotifySite(Handle, WM_NOTIFY, 0, (LPARAM)Header);
}

/* Each button is 20 high and 100 wide, below one another in a menu and side by side in a menu bar */
static RECT HostButtonRect(const HOST_WINDOW *Window, UINT Index)
{
    if (Window->Style & CCS_VERT)
        return { 0, (LONG)Index * 20, 100, (LONG)Index * 20 + 20 };
    return { (LONG)Index * 100, 0, (LONG)Index * 100 + 100, 20 };
}

static int HostFindButton(const HOST_WINDOW *Window, int Id)
{
    for (UINT i = 0; i < Window->Count; i++)
    {
        if (Window->Buttons[i].Info.idCommand == Id && !(Window->Buttons[i].Info.fsStyle & BTNS_SEP))
            return i;
    }
    return -1;
}

static LRESULT HostButtonsMessage(HWND Handle, HOST_WINDOW *Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    TBBUTTONINFOW *Info = (TBBUTTONINFOW *)lParam;
    NMTOOLBARW Notice = {};
    HOST_BUTTON *Button;
    SIZE *Size = (SIZE *)lParam;
    int Index;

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
            assert(wParam == 1 && Window->Count < _countof(Window->Buttons));
            Button = &Window->Buttons[Window->Count++];
            Button->Info = *(const TBBUTTON *)lParam;
            Button->Text[0] = 0;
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
        case TB_BUTTONCOUNT:
            return Window->Count;
        case TB_GETBUTTON:
            if (wParam >= Window->Count)
                return FALSE;
            *(TBBUTTON *)lParam = Window->Buttons[wParam].Info;
            return TRUE;
        case TB_GETBUTTONINFOW:
            HOST_CHECK(Info->cbSize == sizeof(*Info));
            Index = HostFindButton(Window, (int)wParam);
            if (Index < 0)
                return -1;
            if (Info->dwMask & TBIF_COMMAND)
                Info->idCommand = Window->Buttons[Index].Info.idCommand;
            if (Info->dwMask & TBIF_LPARAM)
                Info->lParam = Window->Buttons[Index].Info.dwData;
            if (Info->dwMask & TBIF_STYLE)
                Info->fsStyle = Window->Buttons[Index].Info.fsStyle;
            return Index;
        case TB_CHECKBUTTON:
            Index = HostFindButton(Window, (int)wParam);
            if (Index < 0)
                return FALSE;
            Window->Buttons[Index].Info.fsState &= ~TBSTATE_CHECKED;
            Window->Buttons[Index].Info.fsState |= LOWORD(lParam) ? TBSTATE_CHECKED : 0;
            return TRUE;
        case TB_SETHOTITEM:
            Index = Window->Hot;
            Window->Hot = (INT)wParam;
            return Index;
        case TB_GETITEMRECT:
            if (wParam >= Window->Count)
                return FALSE;
            *(RECT *)lParam = HostButtonRect(Window, (UINT)wParam);
            return TRUE;
        case TB_GETMAXSIZE:
        case TB_GETIDEALSIZE:
            *Size = { 100, (LONG)Window->Count * 20 };
            return TRUE;
        case TB_GETBUTTONSIZE:
            return Window->ButtonSize;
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
    }
    return 0;
}

static LRESULT HostControlMessage(HWND Handle, UINT Message, WPARAM wParam, LPARAM lParam)
{
    HOST_WINDOW *Window = HostWindow(Handle);

    if (Message == WM_CANCELMODE)
        HostCancels++;
    if (!Window)
        return 0;
    if (Window->Class == HostPager && Message == PGM_SETCHILD)
        Window->Child = (HWND)lParam;
    if (Window->Class == HostPager && Message == WM_TIMER)
        HostPagerTimers++;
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
    Window->Procedure = HostProcedure;
    Window->Hot = -1;
    Window->ButtonSize = MAKELPARAM(100, 20);
    return HostHandle(HostWindowCount++);
}

EXTERN_C HWND WINAPI CreateWindowExW(DWORD ExStyle, LPCWSTR Class, LPCWSTR, DWORD Style, int X, int Y, int Width, int Height,
                                     HWND Parent, HMENU, HINSTANCE, LPVOID)
{
    BOOL Pager = !wcscmp(Class, WC_PAGESCROLLERW);

    HOST_CHECK(Pager || !wcscmp(Class, TOOLBARCLASSNAMEW));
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

EXTERN_C HWND WINAPI SetParent(HWND Handle, HWND Parent)
{
    HWND Old = HostWindow(Handle) ? HostWindow(Handle)->Parent : NULL;

    if (Old)
        HostWindow(Handle)->Parent = Parent;
    return Old;
}
EXTERN_C HWND WINAPI GetParent(HWND Handle) { return HostWindow(Handle) ? HostWindow(Handle)->Parent : NULL; }
EXTERN_C BOOL WINAPI IsWindow(HWND Handle) { return HostWindow(Handle) != NULL; }
EXTERN_C HWND WINAPI GetForegroundWindow() { return HostForeground; }
EXTERN_C DWORD WINAPI GetMessagePos() { return HostPosition; }
EXTERN_C SHORT WINAPI GetKeyState(INT) { return 0; }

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
EXTERN_C BOOL WINAPI SetWindowPos(HWND Handle, HWND, INT X, INT Y, INT Width, INT Height, UINT Flags)
{
    HOST_CHECK(!Flags);
    if (!HostWindow(Handle))
        return FALSE;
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

EXTERN_C BOOL WINAPI SystemParametersInfoW(UINT Action, UINT, PVOID Value, UINT)
{
    HOST_CHECK(Action == SPI_GETFLATMENU || Action == SPI_GETMENUSHOWDELAY);
    *(UINT *)Value = Action == SPI_GETFLATMENU ? (UINT)HostFlat : HostMenuDelay;
    return TRUE;
}
EXTERN_C HRESULT WINAPI SetWindowTheme(HWND, LPCWSTR, LPCWSTR) { return S_OK; }
EXTERN_C BOOL WINAPI IsAppThemed() { return HostThemed; }

/* A menu keeps its items until it is destroyed */
struct HOST_MENU
{
    struct
    {
        UINT Id, Type;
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

/* Drawing leaves a trace in the numbers of its colours */
static UINT HostFonts, HostFills, HostTexts, HostSelected;
static HBRUSH HostFillBrush;
static COLORREF HostTextColor;
static RECT HostTextRect;
static UINT HostTextFormat;

EXTERN_C HFONT WINAPI CreateFontW(int, int, int, int, int, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, LPCWSTR Name)
{
    HOST_CHECK(!wcscmp(Name, L"Marlett"));
    HostFonts++;
    return (HFONT)0x77;
}
EXTERN_C BOOL WINAPI DeleteObject(HGDIOBJ Object)
{
    HOST_CHECK(Object == (HGDIOBJ)0x77);
    HostFonts--;
    return TRUE;
}
EXTERN_C HGDIOBJ WINAPI SelectObject(HDC, HGDIOBJ Object)
{
    HostSelected += Object == (HGDIOBJ)0x77 ? 1 : -1;
    return (HGDIOBJ)0x11;
}
EXTERN_C int WINAPI SetBkMode(HDC, int) { return 0; }
EXTERN_C COLORREF WINAPI SetTextColor(HDC, COLORREF Color) { HostTextColor = Color; return 0; }
EXTERN_C DWORD WINAPI GetSysColor(int Index) { return 0x1000 + Index; }
EXTERN_C HBRUSH WINAPI GetSysColorBrush(int Index) { return (HBRUSH)(ULONG_PTR)(0x2000 + Index); }
EXTERN_C int WINAPI FillRect(HDC, const RECT *, HBRUSH Brush) { HostFills++; HostFillBrush = Brush; return 1; }
EXTERN_C int WINAPI DrawTextExW(HDC, LPWSTR Text, int Length, LPRECT Rect, UINT Format, LPDRAWTEXTPARAMS)
{
    HOST_CHECK(Length == 1 && *Text == L'8' && HostSelected == 1);
    HostTexts++;
    HostTextRect = *Rect;
    HostTextFormat = Format;
    return 1;
}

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
EXTERN_C HMODULE WINAPI GetModuleHandleW(LPCWSTR Name)
{
    HOST_CHECK(!wcscmp(Name, L"shell32.dll"));
    return (HMODULE)2;
}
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
