/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     End-to-end Explorer theme-transition test
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <shlobj.h>
#include <mmsystem.h>
#include <tlhelp32.h>
#include <uxtheme.h>
#include <vssym32.h>

#define WM_APPLY_SHELL_THEME (WM_APP + 1)

typedef HRESULT (WINAPI *PSET_SYSTEM_VISUAL_STYLE)(PCWSTR, PCWSTR, PCWSTR, UINT);

static PSET_SYSTEM_VISUAL_STYLE g_SetSystemVisualStyle;
static PCWSTR g_ThemePath;
static PCWSTR g_ColorName;
static PCWSTR g_SizeName;
static HWND g_TrayWindow;
static HRESULT g_ApplyResult;
static LONG g_ThemeChangedCount;
static LONG g_ThemeChangedAtReturn;
static LONG_PTR g_TrayStyleAtReturn;

struct find_window_context
{
    PCWSTR ClassName;
    HWND Window;
};

struct find_start_menu_context
{
    DWORD ProcessId;
    HWND Classic;
    HWND Modern;
};

static void
pump_messages(DWORD Timeout)
{
    DWORD Deadline = GetTickCount() + Timeout;
    MSG Message;

    do
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }

        if ((LONG)(Deadline - GetTickCount()) <= 0)
            break;

        MsgWaitForMultipleObjects(0, NULL, FALSE, 25, QS_ALLINPUT);
    } while (TRUE);
}

static HWND
open_folder_window(void)
{
    DWORD Deadline = GetTickCount() + 6000;
    HWND Window;

    ShellExecuteW(NULL, L"open", L"explorer.exe", L"C:\\", NULL, SW_SHOWNORMAL);
    do
    {
        pump_messages(100);
        Window = FindWindowW(L"CabinetWClass", NULL);
    } while (!Window && (LONG)(Deadline - GetTickCount()) > 0);
    if (Window)
        pump_messages(500);
    return Window;
}

static BOOL CALLBACK
find_start_menu(HWND Window, LPARAM Context)
{
    struct find_start_menu_context *Find = (struct find_start_menu_context *)Context;
    WCHAR ClassName[64];
    DWORD ProcessId = 0;

    GetWindowThreadProcessId(Window, &ProcessId);
    if (ProcessId != Find->ProcessId || !IsWindowVisible(Window) || !GetClassNameW(Window, ClassName, ARRAY_SIZE(ClassName)))
        return TRUE;
    if (!lstrcmpW(ClassName, L"BaseBar"))
        Find->Classic = Window;
    else if (!lstrcmpW(ClassName, L"StartMenu2"))
        Find->Modern = Window;
    return TRUE;
}

static void
click_start_button(HWND StartButton)
{
    RECT Rect;
    POINT Cursor;
    LPARAM Point;

    GetClientRect(StartButton, &Rect);
    Cursor.x = Rect.right / 2;
    Cursor.y = Rect.bottom / 2;
    Point = MAKELPARAM(Cursor.x, Cursor.y);
    ClientToScreen(StartButton, &Cursor);
    SetCursorPos(Cursor.x, Cursor.y);
    PostMessageW(StartButton, WM_LBUTTONDOWN, MK_LBUTTON, Point);
    PostMessageW(StartButton, WM_LBUTTONUP, 0, Point);
    pump_messages(750);
}

static void
open_start_menu(HWND TrayWindow, HWND StartButton, BOOL *Classic, BOOL *Modern, RECT *MenuRect)
{
    struct find_start_menu_context Find = { 0 };

    GetWindowThreadProcessId(TrayWindow, &Find.ProcessId);
    click_start_button(StartButton);
    EnumWindows(find_start_menu, (LPARAM)&Find);
    *Classic = Find.Classic != NULL;
    *Modern = Find.Modern != NULL;
    SetRectEmpty(MenuRect);
    if (!Find.Classic && !Find.Modern)
        return;
    GetWindowRect(Find.Modern ? Find.Modern : Find.Classic, MenuRect);
    click_start_button(StartButton);
    Find.Classic = NULL;
    Find.Modern = NULL;
    EnumWindows(find_start_menu, (LPARAM)&Find);
    ok(!Find.Classic && !Find.Modern, "The Start menu stayed open after the second click (%p, %p)\n", Find.Classic, Find.Modern);
}

static void
count_item_menu_glyphs(HWND Window, UINT *Verbs, UINT *Glyphs)
{
    static const PCWSTR Known[] = { L"cut", L"copy", L"delete", L"properties" };
    WCHAR Path[MAX_PATH];
    PIDLIST_ABSOLUTE Item = NULL;
    PCUITEMID_CHILD Child = NULL;
    IShellFolder *Folder = NULL;
    IContextMenu *ContextMenu = NULL;
    HANDLE File;
    HMENU Menu;
    INT Index;

    *Verbs = 0;
    *Glyphs = 0;
    if (!GetTempPathW(ARRAY_SIZE(Path), Path) || lstrlenW(Path) + 24 > ARRAY_SIZE(Path))
        return;
    lstrcatW(Path, L"ThemeShellTransition.txt");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return;
    CloseHandle(File);

    Menu = CreatePopupMenu();
    if (Menu && SUCCEEDED(SHParseDisplayName(Path, NULL, &Item, 0, NULL)) &&
        SUCCEEDED(SHBindToParent(Item, &IID_IShellFolder, (void **)&Folder, &Child)) &&
        SUCCEEDED(IShellFolder_GetUIObjectOf(Folder, Window, 1, &Child, &IID_IContextMenu, NULL, (void **)&ContextMenu)) &&
        SUCCEEDED(IContextMenu_QueryContextMenu(ContextMenu, Menu, 0, 1, 0x7FFF, CMF_NORMAL)))
    {
        for (Index = 0; Index < GetMenuItemCount(Menu); Index++)
        {
            MENUITEMINFOW Info = { sizeof(Info) };
            WCHAR Verb[64] = L"";
            UINT Entry;

            Info.fMask = MIIM_FTYPE | MIIM_ID | MIIM_SUBMENU | MIIM_BITMAP;
            if (!GetMenuItemInfoW(Menu, Index, TRUE, &Info) || (Info.fType & MFT_SEPARATOR) || Info.hSubMenu || !Info.wID ||
                FAILED(IContextMenu_GetCommandString(ContextMenu, Info.wID - 1, GCS_VERBW, NULL, (LPSTR)Verb, ARRAY_SIZE(Verb))))
            {
                continue;
            }
            for (Entry = 0; Entry < ARRAY_SIZE(Known); Entry++)
            {
                if (lstrcmpiW(Verb, Known[Entry]))
                    continue;
                (*Verbs)++;
                if (Info.hbmpItem)
                    (*Glyphs)++;
            }
        }
    }
    if (ContextMenu)
        IContextMenu_Release(ContextMenu);
    if (Folder)
        IShellFolder_Release(Folder);
    if (Item)
        ILFree(Item);
    if (Menu)
        DestroyMenu(Menu);
    DeleteFileW(Path);
}

static DWORD *
get_icon_pixels_on(HICON Icon, INT Size, BYTE Fill)
{
    BITMAPINFO BitmapInfo;
    HBITMAP Bitmap;
    HBITMAP OldBitmap;
    DWORD *Pixels = NULL;
    PVOID Bits;
    HDC MemoryDc;

    ZeroMemory(&BitmapInfo, sizeof(BitmapInfo));
    BitmapInfo.bmiHeader.biSize = sizeof(BitmapInfo.bmiHeader);
    BitmapInfo.bmiHeader.biWidth = Size;
    BitmapInfo.bmiHeader.biHeight = -Size;
    BitmapInfo.bmiHeader.biPlanes = 1;
    BitmapInfo.bmiHeader.biBitCount = 32;
    BitmapInfo.bmiHeader.biCompression = BI_RGB;
    MemoryDc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(MemoryDc, &BitmapInfo, DIB_RGB_COLORS, &Bits, NULL, 0);
    if (MemoryDc && Bitmap)
    {
        OldBitmap = SelectObject(MemoryDc, Bitmap);
        FillMemory(Bits, Size * Size * sizeof(DWORD), Fill);
        if (DrawIconEx(MemoryDc, 0, 0, Icon, Size, Size, 0, NULL, DI_NORMAL))
        {
            GdiFlush();
            Pixels = HeapAlloc(GetProcessHeap(), 0, Size * Size * sizeof(DWORD));
            if (Pixels)
                CopyMemory(Pixels, Bits, Size * Size * sizeof(DWORD));
        }
        SelectObject(MemoryDc, OldBitmap);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (MemoryDc)
        DeleteDC(MemoryDc);
    return Pixels;
}

static DWORD *
get_icon_pixels(HICON Icon, INT Size)
{
    return get_icon_pixels_on(Icon, Size, 0xFF);
}

static DWORD *
get_window_pixels(HWND Window, INT *Width, INT *Height)
{
    BITMAPINFO BitmapInfo;
    RECT Rect;
    HBITMAP Bitmap;
    HBITMAP OldBitmap;
    DWORD *Pixels = NULL;
    PVOID Bits;
    HDC ScreenDc;
    HDC MemoryDc;

    if (!Window || !GetWindowRect(Window, &Rect) || Rect.right <= Rect.left || Rect.bottom <= Rect.top)
        return NULL;
    *Width = Rect.right - Rect.left;
    *Height = Rect.bottom - Rect.top;
    ZeroMemory(&BitmapInfo, sizeof(BitmapInfo));
    BitmapInfo.bmiHeader.biSize = sizeof(BitmapInfo.bmiHeader);
    BitmapInfo.bmiHeader.biWidth = *Width;
    BitmapInfo.bmiHeader.biHeight = -*Height;
    BitmapInfo.bmiHeader.biPlanes = 1;
    BitmapInfo.bmiHeader.biBitCount = 32;
    BitmapInfo.bmiHeader.biCompression = BI_RGB;
    ScreenDc = GetDC(NULL);
    MemoryDc = CreateCompatibleDC(ScreenDc);
    Bitmap = CreateDIBSection(ScreenDc, &BitmapInfo, DIB_RGB_COLORS, &Bits, NULL, 0);
    if (ScreenDc && MemoryDc && Bitmap)
    {
        OldBitmap = SelectObject(MemoryDc, Bitmap);
        if (BitBlt(MemoryDc, 0, 0, *Width, *Height, ScreenDc, Rect.left, Rect.top, SRCCOPY))
        {
            GdiFlush();
            Pixels = HeapAlloc(GetProcessHeap(), 0, *Width * *Height * sizeof(DWORD));
            if (Pixels)
                CopyMemory(Pixels, Bits, *Width * *Height * sizeof(DWORD));
        }
        SelectObject(MemoryDc, OldBitmap);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (MemoryDc)
        DeleteDC(MemoryDc);
    if (ScreenDc)
        ReleaseDC(NULL, ScreenDc);
    return Pixels;
}

/* Finds the icon on the window by the pixels the icon covers fully, which no background shows through */
static BOOL
find_icon_on_window(HWND Window, PCWSTR File, INT Icon, INT Size, POINT *Where)
{
    HICON Reference = NULL;
    DWORD *Black = NULL;
    DWORD *White = NULL;
    DWORD *Shown = NULL;
    BOOL Found = FALSE;
    INT Width = 0;
    INT Height = 0;
    INT Index;
    INT X, Y;

    PrivateExtractIconsW(File, -Icon, Size, Size, &Reference, NULL, 1, LR_COPYFROMRESOURCE);
    if (Reference)
    {
        Black = get_icon_pixels_on(Reference, Size, 0x00);
        White = get_icon_pixels_on(Reference, Size, 0xFF);
        Shown = get_window_pixels(Window, &Width, &Height);
        DestroyIcon(Reference);
    }
    for (Y = 0; Black && White && Shown && !Found && Y + Size <= Height; Y++)
    {
        for (X = 0; !Found && X + Size <= Width; X++)
        {
            UINT Covered = 0;
            UINT Total = 0;

            for (Index = 0; Index < Size * Size; Index++)
            {
                DWORD Pixel = Shown[(Y + Index / Size) * Width + X + Index % Size];

                if ((Black[Index] ^ White[Index]) & 0x00FFFFFF)
                    continue;
                Total += abs((INT)GetRValue(Pixel) - (INT)GetRValue(White[Index])) +
                         abs((INT)GetGValue(Pixel) - (INT)GetGValue(White[Index])) +
                         abs((INT)GetBValue(Pixel) - (INT)GetBValue(White[Index]));
                Covered++;
            }
            if (Covered >= (UINT)(Size * Size / 8) && Total / (Covered * 3) < 4)
            {
                RECT Rect;

                GetWindowRect(Window, &Rect);
                Where->x = Rect.left + X + Size / 2;
                Where->y = Rect.top + Y + Size / 2;
                Found = TRUE;
            }
        }
    }
    if (Black)
        HeapFree(GetProcessHeap(), 0, Black);
    if (White)
        HeapFree(GetProcessHeap(), 0, White);
    if (Shown)
        HeapFree(GetProcessHeap(), 0, Shown);
    return Found;
}

static void
click_screen_point(POINT Where)
{
    HWND Window = WindowFromPoint(Where);
    POINT Client = Where;

    if (!Window)
        return;
    ScreenToClient(Window, &Client);
    SetCursorPos(Where.x, Where.y);
    PostMessageW(Window, WM_MOUSEMOVE, 0, MAKELPARAM(Client.x, Client.y));
    PostMessageW(Window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(Client.x, Client.y));
    PostMessageW(Window, WM_LBUTTONUP, 0, MAKELPARAM(Client.x, Client.y));
    pump_messages(750);
}

/* The image list stores its own copy of an icon, so the pictures are compared by their mean color distance */
static UINT
get_icon_distance(const DWORD *First, const DWORD *Second, INT Size)
{
    UINT Total = 0;
    INT Index;

    for (Index = 0; Index < Size * Size; Index++)
    {
        Total += abs((INT)GetRValue(First[Index]) - (INT)GetRValue(Second[Index])) +
                 abs((INT)GetGValue(First[Index]) - (INT)GetGValue(Second[Index])) +
                 abs((INT)GetBValue(First[Index]) - (INT)GetBValue(Second[Index]));
    }
    return Total / (Size * Size * 3);
}

/* Tells which shell32 icon the picture is: 1 for First, 2 for Second, 0 for neither */
static UINT
match_icon(HICON Icon, INT First, INT Second)
{
    ICONINFO IconInfo;
    BITMAP Bitmap;
    DWORD *Shown;
    UINT Match = 0;
    UINT Index;

    ZeroMemory(&Bitmap, sizeof(Bitmap));
    if (Icon && GetIconInfo(Icon, &IconInfo))
    {
        GetObjectW(IconInfo.hbmColor ? IconInfo.hbmColor : IconInfo.hbmMask, sizeof(Bitmap), &Bitmap);
        if (IconInfo.hbmColor)
            DeleteObject(IconInfo.hbmColor);
        DeleteObject(IconInfo.hbmMask);
    }
    Shown = Bitmap.bmWidth ? get_icon_pixels(Icon, Bitmap.bmWidth) : NULL;
    for (Index = 0; Shown && !Match && Index < 2; Index++)
    {
        HICON Reference = NULL;
        DWORD *Expected;

        PrivateExtractIconsW(L"shell32.dll", Index ? -Second : -First, Bitmap.bmWidth, Bitmap.bmWidth, &Reference, NULL, 1, LR_COPYFROMRESOURCE);
        Expected = Reference ? get_icon_pixels(Reference, Bitmap.bmWidth) : NULL;
        if (Expected && get_icon_distance(Shown, Expected, Bitmap.bmWidth) < 4)
            Match = Index + 1;
        if (Expected)
            HeapFree(GetProcessHeap(), 0, Expected);
        if (Reference)
            DestroyIcon(Reference);
    }
    if (Shown)
        HeapFree(GetProcessHeap(), 0, Shown);
    return Match;
}

/* Tells which shell32 icon the system image list holds for the item */
static UINT
match_shell_icon(PCWSTR Name, INT First, INT Second)
{
    PIDLIST_ABSOLUTE Item = NULL;
    SHFILEINFOW Info;
    UINT Match = 0;

    ZeroMemory(&Info, sizeof(Info));
    if (SUCCEEDED(SHParseDisplayName(Name, NULL, &Item, 0, NULL)) &&
        SHGetFileInfoW((PCWSTR)Item, 0, &Info, sizeof(Info), SHGFI_PIDL | SHGFI_ICON | SHGFI_LARGEICON) && Info.hIcon)
    {
        Match = match_icon(Info.hIcon, First, Second);
        DestroyIcon(Info.hIcon);
    }
    if (Item)
        ILFree(Item);
    return Match;
}

/* Tells which shell32 icon the window shows in its title bar */
static UINT
match_window_icon(HWND Window, INT First, INT Second)
{
    DWORD_PTR Icon = 0;

    if (!Window || !SendMessageTimeoutW(Window, WM_GETICON, ICON_SMALL, 0, SMTO_ABORTIFHUNG, 2000, &Icon))
        return 0;
    return match_icon((HICON)Icon, First, Second);
}

/* Counts the Control Panel items that show the shell32 icon */
static UINT
count_control_panel_icons(INT Icon)
{
    PIDLIST_ABSOLUTE Root = NULL;
    PITEMID_CHILD Child;
    IShellFolder *Desktop = NULL;
    IShellFolder *Folder = NULL;
    IEnumIDList *Items = NULL;
    UINT Count = 0;

    if (SUCCEEDED(SHGetSpecialFolderLocation(NULL, CSIDL_CONTROLS, &Root)) && SUCCEEDED(SHGetDesktopFolder(&Desktop)) &&
        SUCCEEDED(IShellFolder_BindToObject(Desktop, Root, NULL, &IID_IShellFolder, (void **)&Folder)) &&
        IShellFolder_EnumObjects(Folder, NULL, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &Items) == S_OK)
    {
        while (IEnumIDList_Next(Items, 1, &Child, NULL) == S_OK)
        {
            PIDLIST_ABSOLUTE Item = ILCombine(Root, Child);
            SHFILEINFOW Info;

            ZeroMemory(&Info, sizeof(Info));
            if (Item && SHGetFileInfoW((PCWSTR)Item, 0, &Info, sizeof(Info), SHGFI_PIDL | SHGFI_ICON | SHGFI_LARGEICON) && Info.hIcon)
            {
                if (match_icon(Info.hIcon, Icon, Icon))
                    Count++;
                DestroyIcon(Info.hIcon);
            }
            if (Item)
                ILFree(Item);
            ILFree(Child);
        }
    }
    if (Items)
        IEnumIDList_Release(Items);
    if (Folder)
        IShellFolder_Release(Folder);
    if (Desktop)
        IShellFolder_Release(Desktop);
    if (Root)
        ILFree(Root);
    return Count;
}

struct find_process_window_context
{
    DWORD ProcessId;
    HWND Window;
};

static BOOL CALLBACK
find_process_window(HWND Window, LPARAM Context)
{
    struct find_process_window_context *Find = (struct find_process_window_context *)Context;
    DWORD ProcessId = 0;

    GetWindowThreadProcessId(Window, &ProcessId);
    if (ProcessId != Find->ProcessId || !IsWindowVisible(Window) || GetWindow(Window, GW_OWNER))
        return TRUE;
    Find->Window = Window;
    return FALSE;
}

static HWND
start_program(PCWSTR Program, HANDLE *Process)
{
    struct find_process_window_context Find = { 0, NULL };
    DWORD Deadline = GetTickCount() + 6000;
    PROCESS_INFORMATION Info;
    STARTUPINFOW Startup;

    *Process = NULL;
    ZeroMemory(&Startup, sizeof(Startup));
    Startup.cb = sizeof(Startup);
    if (!CreateProcessW(Program, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
        return NULL;
    CloseHandle(Info.hThread);
    *Process = Info.hProcess;
    Find.ProcessId = Info.dwProcessId;
    do
    {
        pump_messages(100);
        EnumWindows(find_process_window, (LPARAM)&Find);
    } while (!Find.Window && (LONG)(Deadline - GetTickCount()) > 0);
    return Find.Window;
}

static void
stop_program(HANDLE Process)
{
    if (!Process)
        return;
    TerminateProcess(Process, 0);
    CloseHandle(Process);
}

/* Counts the points of the caption row that hit the caption button */
static UINT
get_caption_button_width(HWND Window, LRESULT Button)
{
    RECT Rect;
    UINT Width = 0;
    LONG X, Y;

    GetWindowRect(Window, &Rect);
    Y = Rect.top + GetSystemMetrics(SM_CYSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER) + GetSystemMetrics(SM_CYCAPTION) / 2;
    for (X = Rect.left; X < Rect.right; X++)
    {
        if (SendMessageW(Window, WM_NCHITTEST, 0, MAKELPARAM(X, Y)) == Button)
            Width++;
    }
    return Width;
}

static BOOL CALLBACK
find_descendant(HWND Window, LPARAM Context)
{
    struct find_window_context *Find = (struct find_window_context *)Context;
    WCHAR ClassName[64];

    if (GetClassNameW(Window, ClassName, ARRAY_SIZE(ClassName)) && !lstrcmpW(ClassName, Find->ClassName))
    {
        Find->Window = Window;
        return FALSE;
    }

    return TRUE;
}

static HWND
find_shell_descendant(HWND Parent, PCWSTR ClassName)
{
    struct find_window_context Find = { ClassName, NULL };

    EnumChildWindows(Parent, find_descendant, (LPARAM)&Find);
    return Find.Window;
}

static HWND
find_shell_child(HWND Parent, PCWSTR ClassName)
{
    HWND Window;
    WCHAR CurrentClass[64];

    for (Window = GetWindow(Parent, GW_CHILD); Window; Window = GetWindow(Window, GW_HWNDNEXT))
    {
        if (GetClassNameW(Window, CurrentClass, ARRAY_SIZE(CurrentClass)) && !lstrcmpW(CurrentClass, ClassName))
            return Window;
    }

    return NULL;
}

static void
trace_shell_modules(HWND TrayWindow)
{
    MODULEENTRY32W Module;
    HANDLE Snapshot;
    DWORD ProcessId;
    BOOL More;

    GetWindowThreadProcessId(TrayWindow, &ProcessId);
    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, ProcessId);
    if (Snapshot == INVALID_HANDLE_VALUE)
    {
        trace("Explorer module snapshot for process %lu failed with %lu\n", ProcessId, GetLastError());
        return;
    }

    ZeroMemory(&Module, sizeof(Module));
    Module.dwSize = sizeof(Module);
    More = Module32FirstW(Snapshot, &Module);
    while (More)
    {
        if (!lstrcmpiW(Module.szModule, L"comctl32.dll") || !lstrcmpiW(Module.szModule, L"uxtheme.dll"))
            trace("Explorer module %ls=%ls base=%p size=%lu\n", Module.szModule, Module.szExePath, Module.modBaseAddr, Module.modBaseSize);
        More = Module32NextW(Snapshot, &Module);
    }
    CloseHandle(Snapshot);
}

static void
trace_shell_window(HWND Window)
{
    WCHAR ClassName[64];
    RECT Rect;

    if (!Window || !GetClassNameW(Window, ClassName, ARRAY_SIZE(ClassName)) || !GetWindowRect(Window, &Rect))
        return;

    trace("Explorer window class=%ls hwnd=%p rect=%ld,%ld-%ld,%ld style=%p exstyle=%p\n", ClassName, Window, Rect.left, Rect.top, Rect.right, Rect.bottom, (PVOID)GetWindowLongPtrW(Window, GWL_STYLE), (PVOID)GetWindowLongPtrW(Window, GWL_EXSTYLE));
}

static BOOL
rect_contains(const RECT *Outer, const RECT *Inner)
{
    return Inner->left >= Outer->left && Inner->top >= Outer->top && Inner->right <= Outer->right && Inner->bottom <= Outer->bottom && Inner->right > Inner->left && Inner->bottom > Inner->top;
}

static DWORD
capture_window_hash(HWND Window, UINT *PixelCount)
{
    BITMAPINFO BitmapInfo;
    RECT Rect;
    HBITMAP Bitmap;
    HBITMAP OldBitmap;
    HDC ScreenDc;
    HDC MemoryDc;
    DWORD *Pixels;
    DWORD Hash = 2166136261u;
    UINT Count;
    UINT Index;
    INT Width;
    INT Height;

    *PixelCount = 0;
    if (!GetWindowRect(Window, &Rect))
        return 0;

    Width = Rect.right - Rect.left;
    Height = Rect.bottom - Rect.top;
    if (Width <= 0 || Height <= 0)
        return 0;

    ScreenDc = GetDC(NULL);
    MemoryDc = CreateCompatibleDC(ScreenDc);
    ZeroMemory(&BitmapInfo, sizeof(BitmapInfo));
    BitmapInfo.bmiHeader.biSize = sizeof(BitmapInfo.bmiHeader);
    BitmapInfo.bmiHeader.biWidth = Width;
    BitmapInfo.bmiHeader.biHeight = -Height;
    BitmapInfo.bmiHeader.biPlanes = 1;
    BitmapInfo.bmiHeader.biBitCount = 32;
    BitmapInfo.bmiHeader.biCompression = BI_RGB;
    Bitmap = CreateDIBSection(ScreenDc, &BitmapInfo, DIB_RGB_COLORS, (PVOID *)&Pixels, NULL, 0);
    if (!ScreenDc || !MemoryDc || !Bitmap)
    {
        if (Bitmap)
            DeleteObject(Bitmap);
        if (MemoryDc)
            DeleteDC(MemoryDc);
        if (ScreenDc)
            ReleaseDC(NULL, ScreenDc);
        return 0;
    }

    OldBitmap = SelectObject(MemoryDc, Bitmap);
    if (!BitBlt(MemoryDc, 0, 0, Width, Height, ScreenDc, Rect.left, Rect.top, SRCCOPY))
        Count = 0;
    else
        Count = Width * Height;

    for (Index = 0; Index < Count; ++Index)
    {
        Hash ^= Pixels[Index] & 0x00ffffff;
        Hash *= 16777619u;
    }

    SelectObject(MemoryDc, OldBitmap);
    DeleteObject(Bitmap);
    DeleteDC(MemoryDc);
    ReleaseDC(NULL, ScreenDc);
    *PixelCount = Count;
    return Count ? Hash : 0;
}

static UINT
compare_taskbar_background(HWND Window, const RECT *TrayRect, const RECT *TaskSwitchRect, COLORREF *ExpectedColor, COLORREF *ActualColor)
{
    static const UINT Fractions[] = { 5, 7, 9 };
    BITMAPINFO BitmapInfo;
    RECT ReferenceRect;
    HBITMAP Bitmap;
    HBITMAP OldBitmap;
    HTHEME Theme;
    HDC ScreenDc;
    HDC MemoryDc;
    PVOID Bits;
    UINT Matches = 0;
    UINT Index;
    INT Width = TrayRect->right - TrayRect->left;
    INT Height = TrayRect->bottom - TrayRect->top;

    *ExpectedColor = CLR_INVALID;
    *ActualColor = CLR_INVALID;
    if (Width <= 0 || Height <= 0)
        return 0;

    Theme = OpenThemeData(Window, L"TaskBar");
    ScreenDc = GetDC(NULL);
    MemoryDc = CreateCompatibleDC(ScreenDc);
    ZeroMemory(&BitmapInfo, sizeof(BitmapInfo));
    BitmapInfo.bmiHeader.biSize = sizeof(BitmapInfo.bmiHeader);
    BitmapInfo.bmiHeader.biWidth = Width;
    BitmapInfo.bmiHeader.biHeight = -Height;
    BitmapInfo.bmiHeader.biPlanes = 1;
    BitmapInfo.bmiHeader.biBitCount = 32;
    BitmapInfo.bmiHeader.biCompression = BI_RGB;
    Bitmap = CreateDIBSection(ScreenDc, &BitmapInfo, DIB_RGB_COLORS, &Bits, NULL, 0);
    if (!Theme || !ScreenDc || !MemoryDc || !Bitmap)
    {
        if (Bitmap)
            DeleteObject(Bitmap);
        if (MemoryDc)
            DeleteDC(MemoryDc);
        if (ScreenDc)
            ReleaseDC(NULL, ScreenDc);
        if (Theme)
            CloseThemeData(Theme);
        return 0;
    }

    OldBitmap = SelectObject(MemoryDc, Bitmap);
    SetRect(&ReferenceRect, 0, 0, Width, Height);
    if (SUCCEEDED(DrawThemeBackground(Theme, MemoryDc, TBP_BACKGROUNDBOTTOM, 0, &ReferenceRect, NULL)))
    {
        INT SampleY = (TaskSwitchRect->top + TaskSwitchRect->bottom) / 2;

        GdiFlush();
        for (Index = 0; Index < ARRAY_SIZE(Fractions); ++Index)
        {
            INT SampleX = TaskSwitchRect->left + ((TaskSwitchRect->right - TaskSwitchRect->left) * Fractions[Index]) / 10;
            COLORREF Expected = GetPixel(MemoryDc, SampleX - TrayRect->left, SampleY - TrayRect->top);
            COLORREF Actual = GetPixel(ScreenDc, SampleX, SampleY);

            if (Index == 0)
            {
                *ExpectedColor = Expected;
                *ActualColor = Actual;
            }
            if (Expected != CLR_INVALID && Expected == Actual)
                ++Matches;
        }
    }

    SelectObject(MemoryDc, OldBitmap);
    DeleteObject(Bitmap);
    DeleteDC(MemoryDc);
    ReleaseDC(NULL, ScreenDc);
    CloseThemeData(Theme);
    return Matches;
}

static void
test_transparent_taskbar_rebar(HWND Parent)
{
    HTHEME Theme;
    HWND Window;
    HRESULT Result;
    INT BackgroundType = -1;

    Window = CreateWindowExW(0, L"STATIC", NULL, WS_CHILD, 0, 0, 1, 1, Parent, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "The taskbar rebar theme probe window could not be created\n");
    if (!Window)
        return;

    Result = SetWindowTheme(Window, L"TaskBar", NULL);
    ok(Result == S_OK, "SetWindowTheme(TaskBar) returned 0x%08lx\n", Result);
    Theme = OpenThemeData(Window, L"Rebar");
    ok(Theme != NULL, "OpenThemeData(TaskBar::Rebar) failed with 0x%08lx\n", GetLastError());
    if (Theme)
    {
        Result = GetThemeEnumValue(Theme, 0, 0, TMT_BGTYPE, &BackgroundType);
        ok(Result == S_OK, "GetThemeEnumValue(TaskBar::Rebar, BGTYPE) returned 0x%08lx\n", Result);
        ok(BackgroundType == BT_NONE, "TaskBar::Rebar background type is %d instead of BT_NONE\n", BackgroundType);
        ok(IsThemeBackgroundPartiallyTransparent(Theme, 0, 0), "A BT_NONE taskbar rebar did not request its parent background\n");
        CloseThemeData(Theme);
    }
    DestroyWindow(Window);
}

static void
test_start_theme_margins(HWND Parent)
{
    MARGINS Margins;
    HTHEME Theme;
    HWND Window;
    HRESULT Result;

    Window = CreateWindowExW(0, L"STATIC", NULL, WS_CHILD, 0, 0, 1, 1, Parent, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "The Start theme probe window could not be created\n");
    if (!Window)
        return;

    Result = SetWindowTheme(Window, L"Start", NULL);
    ok(Result == S_OK, "SetWindowTheme(Start) returned 0x%08lx\n", Result);
    Theme = OpenThemeData(Window, L"Button");
    ok(Theme != NULL, "OpenThemeData(Start::Button) failed with %lu\n", GetLastError());
    if (Theme)
    {
        ZeroMemory(&Margins, sizeof(Margins));
        Result = GetThemeMargins(Theme, NULL, BP_PUSHBUTTON, PBS_NORMAL, TMT_CONTENTMARGINS, NULL, &Margins);
        ok(Result == S_OK, "GetThemeMargins(Start::Button) returned 0x%08lx\n", Result);
        ok(Margins.cxLeftWidth == -30 && Margins.cxRightWidth == 52 && Margins.cyTopHeight == 1 && Margins.cyBottomHeight == 1, "Start::Button margins are %d,%d,%d,%d instead of -30,52,1,1\n", Margins.cxLeftWidth, Margins.cxRightWidth, Margins.cyTopHeight, Margins.cyBottomHeight);
        CloseThemeData(Theme);
    }
    DestroyWindow(Window);
}

static COLORREF
get_theme_text_color(HTHEME Theme)
{
    COLORREF Color = CLR_INVALID;

    if (!Theme || FAILED(GetThemeColor(Theme, 0, 0, TMT_TEXTCOLOR, &Color)))
        return CLR_INVALID;

    return Color;
}

static COLORREF
get_taskband_reference_text_color(HWND Parent)
{
    HTHEME Theme;
    HWND Window;
    HRESULT Result;
    COLORREF Color = CLR_INVALID;

    Window = CreateWindowExW(0, L"STATIC", NULL, WS_CHILD, 0, 0, 1, 1, Parent, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "The task-band theme probe window could not be created\n");
    if (!Window)
        return CLR_INVALID;

    Result = SetWindowTheme(Window, L"TaskBand", NULL);
    ok(Result == S_OK, "SetWindowTheme(TaskBand) returned 0x%08lx\n", Result);
    Theme = OpenThemeData(Window, L"Toolbar");
    ok(Theme != NULL, "OpenThemeData(TaskBand::Toolbar) failed with %lu\n", GetLastError());
    if (Theme)
    {
        Color = get_theme_text_color(Theme);
        ok(Color != CLR_INVALID, "TaskBand::Toolbar did not expose a text color\n");
        CloseThemeData(Theme);
    }

    DestroyWindow(Window);
    return Color;
}

static UINT
count_task_toolbar_text_pixels(HWND Toolbar, COLORREF Color)
{
    RECT Rect;
    DWORD ButtonSize;
    HDC ScreenDc;
    UINT Count = 0;
    INT ButtonWidth;
    INT Left;
    INT Right;
    INT X;
    INT Y;

    if (!Toolbar || Color == CLR_INVALID || !GetWindowRect(Toolbar, &Rect))
        return 0;

    ButtonSize = SendMessageW(Toolbar, TB_GETBUTTONSIZE, 0, 0);
    ButtonWidth = LOWORD(ButtonSize);
    if (ButtonWidth <= 0)
        return 0;

    Left = Rect.left;
    Right = min(Rect.left + ButtonWidth, Rect.right);
    Left += min(32, max(0, Right - Left));
    ScreenDc = GetDC(NULL);
    if (!ScreenDc)
        return 0;

    for (Y = Rect.top + 2; Y < Rect.bottom - 2; ++Y)
    {
        for (X = Left; X < Right - 3; ++X)
        {
            if (GetPixel(ScreenDc, X, Y) == Color)
                ++Count;
        }
    }

    ReleaseDC(NULL, ScreenDc);
    return Count;
}

static LRESULT CALLBACK
probe_window_proc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_THEMECHANGED)
        InterlockedIncrement(&g_ThemeChangedCount);
    else if (Message == WM_APPLY_SHELL_THEME)
    {
        g_ApplyResult = g_SetSystemVisualStyle(g_ThemePath, g_ColorName, g_SizeName, 0);
        g_ThemeChangedAtReturn = g_ThemeChangedCount;
        g_TrayStyleAtReturn = GetWindowLongPtrW(g_TrayWindow, GWL_STYLE);
        return 0;
    }

    return DefWindowProcW(Window, Message, wParam, lParam);
}

START_TEST(ThemeShellTransition)
{
    const WCHAR ProbeClass[] = L"ReactOSThemeShellTransitionProbe";
    WCHAR ThemePath[MAX_PATH];
    WCHAR ColorName[64] = L"ReactOS";
    WCHAR SizeName[64] = L"Normal Size";
    WCHAR CaptureValue[16];
    WNDCLASSW Class;
    RECT TrayRect;
    RECT TrayClientRect;
    RECT ClassicStartRect;
    RECT MenuRect;
    RECT StartRect;
    RECT TaskSwitchRect;
    RECT TrayNotifyRect;
    LONG FailuresBefore = winetest_get_failures();
    LONG_PTR ClassicStyle;
    LONG_PTR ThemedStyle;
    DWORD ClassicHash;
    DWORD ThemedHash;
    DWORD ProbeHashBeforeRedraw;
    DWORD ProbeHashAfterRedraw;
    DWORD CaptureMilliseconds = 0;
    COLORREF ExpectedTaskbarColor;
    COLORREF ActualTaskbarColor;
    COLORREF ExpectedTaskTextColor;
    UINT ClassicPixels;
    UINT ThemedPixels;
    UINT ProbePixelsBeforeRedraw;
    UINT ProbePixelsAfterRedraw;
    UINT TaskbarBackgroundMatches;
    UINT TaskToolbarTextPixels;
    UINT MenuVerbs;
    UINT MenuGlyphs;
    UINT ShellIcon;
    UINT ButtonWidth;
    UINT PanelIcons;
    INT TrayIconSize;
    POINT Speaker;
    HWND VolumeFlyout;
    HWND Clock;
    WCHAR ShellProgram[MAX_PATH];
    WCHAR SetupProgram[MAX_PATH];
    WCHAR SettingsProgram[MAX_PATH];
    WCHAR Architecture[32];
    HANDLE SetupProcess = NULL;
    HANDLE SettingsProcess = NULL;
    HWND SetupWindow = NULL;
    HWND SettingsWindow;
    HWND FolderWindow;
    HWND TabStrip;
    BOOL ClassicMenu;
    BOOL ModernMenu;
    HRESULT Result;
    HRESULT ComResult;
    HMODULE UxTheme;
    HWND ProbeWindow;
    HWND StartButton;
    HWND Rebar;
    HWND TaskSwitch;
    HWND TaskToolbar;
    HWND TrayNotify;
    HTHEME TaskToolbarTheme;
    HTHEME StartButtonTheme;

    if (!GetEnvironmentVariableW(L"UXTHEME_SHELL_THEME", ThemePath, ARRAY_SIZE(ThemePath)))
    {
        skip("UXTHEME_SHELL_THEME is not set; shell transition is an explicit end-to-end test\n");
        return;
    }
    GetEnvironmentVariableW(L"UXTHEME_SHELL_COLOR", ColorName, ARRAY_SIZE(ColorName));
    GetEnvironmentVariableW(L"UXTHEME_SHELL_SIZE", SizeName, ARRAY_SIZE(SizeName));

    g_TrayWindow = FindWindowW(L"Shell_TrayWnd", NULL);
    ok(g_TrayWindow != NULL, "Explorer Shell_TrayWnd was not found\n");
    if (!g_TrayWindow)
        return;
    trace_shell_modules(g_TrayWindow);

    UxTheme = LoadLibraryW(L"uxtheme.dll");
    g_SetSystemVisualStyle = (PSET_SYSTEM_VISUAL_STYLE)GetProcAddress(UxTheme, MAKEINTRESOURCEA(65));
    ok(g_SetSystemVisualStyle != NULL, "SetSystemVisualStyle ordinal 65 is missing\n");
    if (!g_SetSystemVisualStyle)
        return;

    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = probe_window_proc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    Class.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    Class.lpszClassName = ProbeClass;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());
    ProbeWindow = CreateWindowExW(0, ProbeClass, L"Explorer theme transition", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 80, 80, 420, 180, NULL, NULL, Class.hInstance, NULL);
    ok(ProbeWindow != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!ProbeWindow)
        return;
    pump_messages(250);

    SetupProgram[0] = 0;
    if (GetEnvironmentVariableW(L"PROCESSOR_ARCHITECTURE", Architecture, ARRAY_SIZE(Architecture)) &&
        ExpandEnvironmentStringsW(L"%SystemDrive%\\", SetupProgram, MAX_PATH - 48))
    {
        lstrcatW(SetupProgram, Architecture);
        lstrcatW(SetupProgram, L"\\libernt.exe");
        if (GetFileAttributesW(SetupProgram) == INVALID_FILE_ATTRIBUTES)
            SetupProgram[0] = 0;
    }
    if (!SetupProgram[0])
        skip("The setup program is not on this system\n");
    FolderWindow = open_folder_window();
    ok(FolderWindow != NULL, "No folder window opened\n");
    ExpandEnvironmentStringsW(L"%SystemRoot%\\ImmersiveControlPanel\\SystemSettings.exe", SettingsProgram, ARRAY_SIZE(SettingsProgram));
    SettingsWindow = start_program(SettingsProgram, &SettingsProcess);
    ok(SettingsWindow != NULL, "The Settings window did not open\n");
    if (SetupProgram[0])
    {
        SetupWindow = start_program(SetupProgram, &SetupProcess);
        ok(SetupWindow != NULL, "The setup window did not open\n");
    }
    Result = g_SetSystemVisualStyle(NULL, NULL, NULL, 0);
    ok(Result == S_OK, "Disabling the visual style returned 0x%08lx\n", Result);
    pump_messages(750);
    ok(!IsThemeActive(), "The visual style remained active after disabling it\n");
    ClassicStyle = GetWindowLongPtrW(g_TrayWindow, GWL_STYLE);
    ClassicHash = capture_window_hash(g_TrayWindow, &ClassicPixels);
    ok(ClassicPixels != 0, "The classic taskbar framebuffer could not be captured\n");
    StartButton = find_shell_child(g_TrayWindow, L"Button");
    ZeroMemory(&ClassicStartRect, sizeof(ClassicStartRect));
    if (StartButton)
        GetWindowRect(StartButton, &ClassicStartRect);
    ComResult = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    count_item_menu_glyphs(ProbeWindow, &MenuVerbs, &MenuGlyphs);
    ok(MenuVerbs == 4, "The item menu has %u of the 4 standard verbs without a visual style\n", MenuVerbs);
    ok(MenuGlyphs == 0, "%u standard verbs carry a glyph without a visual style\n", MenuGlyphs);
    TabStrip = FolderWindow ? find_shell_descendant(FolderWindow, L"LiberNTExplorerTabBand") : NULL;
    ok(TabStrip != NULL, "The folder window has no tab strip window\n");
    ok(!TabStrip || !IsWindowVisible(TabStrip), "Without a visual style the folder window shows its tab strip\n");
    if (SetupProgram[0])
    {
        ShellIcon = match_shell_icon(SetupProgram, 3, 20034);
        ok(ShellIcon == 2, "Without a visual style the setup program shows icon %u of shell32.dll,-3 and shell32.dll,-20034\n", ShellIcon);
    }
    ShellIcon = match_window_icon(FolderWindow, 4, 20003);
    ok(ShellIcon == 2, "Without a visual style the folder window shows icon %u of shell32.dll,-4 and shell32.dll,-20003\n", ShellIcon);
    ShellIcon = match_window_icon(SettingsWindow, 3, 20015);
    ok(ShellIcon == 2, "Without a visual style the Settings window shows icon %u of shell32.dll,-3 and shell32.dll,-20015\n", ShellIcon);
    if (SetupWindow)
    {
        ShellIcon = match_window_icon(SetupWindow, 3, 20034);
        ok(ShellIcon == 2, "Without a visual style the setup window shows icon %u of shell32.dll,-3 and shell32.dll,-20034\n", ShellIcon);
    }
    ShellIcon = match_shell_icon(SettingsProgram, 3, 20015);
    ok(ShellIcon == 2, "Without a visual style the Settings program shows icon %u of shell32.dll,-3 and shell32.dll,-20015\n", ShellIcon);
    PanelIcons = count_control_panel_icons(20035);
    ok(PanelIcons == 1, "Without a visual style %u Control Panel items show shell32.dll,-20035\n", PanelIcons);
    PanelIcons = count_control_panel_icons(20036);
    ok(PanelIcons == 1, "Without a visual style %u Control Panel items show shell32.dll,-20036\n", PanelIcons);
    PanelIcons = count_control_panel_icons(20037);
    ok(PanelIcons == 1, "Without a visual style %u Control Panel items show shell32.dll,-20037\n", PanelIcons);
    TrayIconSize = MulDiv(MulDiv(22, GetDeviceCaps(GetDC(NULL), LOGPIXELSY), 96), 4, 5);
    ExpandEnvironmentStringsW(L"%SystemRoot%\\explorer.exe", ShellProgram, ARRAY_SIZE(ShellProgram));
    if (!waveOutGetNumDevs())
    {
        skip("No audio device, so the notification area has no volume icon\n");
    }
    else
    {
        BOOL Shown = find_icon_on_window(g_TrayWindow, L"stobject.dll", 2230, TrayIconSize, &Speaker);

        ok(Shown, "Without a visual style the notification area does not show stobject.dll,-2230\n");
        if (Shown)
        {
            click_screen_point(Speaker);
            VolumeFlyout = FindWindowW(L"TrayVolumeFlyout", NULL);
            ok(VolumeFlyout && IsWindowVisible(VolumeFlyout), "The volume flyout did not open\n");
            ok(find_icon_on_window(VolumeFlyout, ShellProgram, 2311, 20, &Speaker),
               "Without a visual style the volume flyout does not show explorer.exe,-2311\n");
            SetForegroundWindow(ProbeWindow);
            pump_messages(250);
        }
    }
    ButtonWidth = get_caption_button_width(ProbeWindow, HTMAXBUTTON);
    ok(ButtonWidth == (UINT)GetSystemMetrics(SM_CYSIZE), "Without a visual style the maximize button is %u wide for a caption button height of %d\n", ButtonWidth, GetSystemMetrics(SM_CYSIZE));
    ButtonWidth = get_caption_button_width(ProbeWindow, HTMINBUTTON);
    ok(ButtonWidth == (UINT)GetSystemMetrics(SM_CYSIZE), "Without a visual style the minimize button is %u wide for a caption button height of %d\n", ButtonWidth, GetSystemMetrics(SM_CYSIZE));
    ShellIcon = match_shell_icon(L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", 16, 20010);
    ok(ShellIcon == 2, "Without a visual style My Computer shows icon %u of shell32.dll,-16 and shell32.dll,-20010\n", ShellIcon);
    ShellIcon = match_shell_icon(L"::{208D2C60-3AEA-1069-A2D7-08002B30309D}", 18, 20038);
    ok(ShellIcon == 2, "Without a visual style Network shows icon %u of shell32.dll,-18 and shell32.dll,-20038\n", ShellIcon);
    if (StartButton)
    {
        open_start_menu(g_TrayWindow, StartButton, &ClassicMenu, &ModernMenu, &MenuRect);
        ok(ClassicMenu && !ModernMenu, "Without a visual style the Start button opened classic=%d modern=%d\n", ClassicMenu, ModernMenu);
    }

    g_ThemePath = ThemePath;
    g_ColorName = ColorName;
    g_SizeName = SizeName;
    g_ThemeChangedCount = 0;
    g_ThemeChangedAtReturn = 0;
    g_TrayStyleAtReturn = 0;
    SendMessageW(ProbeWindow, WM_APPLY_SHELL_THEME, 0, 0);

    ok(g_ApplyResult == S_OK, "Applying %ls returned 0x%08lx\n", ThemePath, g_ApplyResult);
    ok(g_ThemeChangedAtReturn > 0, "ApplyTheme returned before synchronously delivering WM_THEMECHANGED\n");
    ok((g_TrayStyleAtReturn & (WS_THICKFRAME | WS_BORDER)) == 0, "Explorer was still using classic tray styles when ApplyTheme returned (style %p)\n", (PVOID)g_TrayStyleAtReturn);

    pump_messages(1250);
    ThemedStyle = GetWindowLongPtrW(g_TrayWindow, GWL_STYLE);
    ThemedHash = capture_window_hash(g_TrayWindow, &ThemedPixels);
    Rebar = find_shell_descendant(g_TrayWindow, L"ReBarWindow32");
    TaskSwitch = find_shell_descendant(g_TrayWindow, L"MSTaskSwWClass");
    TrayNotify = find_shell_descendant(g_TrayWindow, L"TrayNotifyWnd");
    StartButton = find_shell_child(g_TrayWindow, L"Button");
    TaskToolbar = TaskSwitch ? find_shell_descendant(TaskSwitch, TOOLBARCLASSNAMEW) : NULL;

    trace_shell_window(g_TrayWindow);
    trace_shell_window(StartButton);
    trace_shell_window(Rebar);
    trace_shell_window(TaskSwitch);
    trace_shell_window(TaskToolbar);
    trace_shell_window(TrayNotify);

    test_transparent_taskbar_rebar(ProbeWindow);
    test_start_theme_margins(ProbeWindow);
    ProbeHashBeforeRedraw = capture_window_hash(ProbeWindow, &ProbePixelsBeforeRedraw);
    RedrawWindow(ProbeWindow, NULL, NULL, RDW_ERASE | RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
    ProbeHashAfterRedraw = capture_window_hash(ProbeWindow, &ProbePixelsAfterRedraw);
    ExpectedTaskbarColor = CLR_INVALID;
    ActualTaskbarColor = CLR_INVALID;
    if (GetWindowRect(g_TrayWindow, &TrayRect) && TaskSwitch && GetWindowRect(TaskSwitch, &TaskSwitchRect))
        TaskbarBackgroundMatches = compare_taskbar_background(ProbeWindow, &TrayRect, &TaskSwitchRect, &ExpectedTaskbarColor, &ActualTaskbarColor);
    else
        TaskbarBackgroundMatches = 0;
    ExpectedTaskTextColor = get_taskband_reference_text_color(ProbeWindow);
    TaskToolbarTheme = TaskToolbar ? GetWindowTheme(TaskToolbar) : NULL;
    StartButtonTheme = StartButton ? GetWindowTheme(StartButton) : NULL;
    TaskToolbarTextPixels = count_task_toolbar_text_pixels(TaskToolbar, ExpectedTaskTextColor);
    ZeroMemory(&StartRect, sizeof(StartRect));

    ok(IsThemeActive(), "The visual style is not active after the transition\n");
    ok(g_ThemeChangedCount > 0, "The probe window did not receive WM_THEMECHANGED\n");
    ok((ThemedStyle & (WS_THICKFRAME | WS_BORDER)) == 0, "Explorer retained classic tray styles after settling (style %p)\n", (PVOID)ThemedStyle);
    ok(ClassicStyle != ThemedStyle, "Explorer tray styles did not change across the transition (%p)\n", (PVOID)ThemedStyle);
    count_item_menu_glyphs(ProbeWindow, &MenuVerbs, &MenuGlyphs);
    ok(MenuVerbs == 4, "The item menu has %u of the 4 standard verbs with a visual style\n", MenuVerbs);
    ok(MenuGlyphs == 4, "%u of the 4 standard verbs carry a glyph with a visual style\n", MenuGlyphs);
    ok(!TabStrip || IsWindowVisible(TabStrip), "With a visual style the folder window hides its tab strip\n");
    if (SetupProgram[0])
    {
        ShellIcon = match_shell_icon(SetupProgram, 3, 20034);
        ok(ShellIcon != 2, "With a visual style the setup program shows the classic installer icon\n");
    }
    ShellIcon = match_window_icon(FolderWindow, 4, 20003);
    ok(ShellIcon == 1, "With a visual style the folder window shows icon %u of shell32.dll,-4 and shell32.dll,-20003\n", ShellIcon);
    ShellIcon = match_window_icon(SettingsWindow, 3, 20015);
    ok(ShellIcon != 2, "With a visual style the Settings window shows the classic Control Panel icon\n");
    if (SetupWindow)
    {
        ShellIcon = match_window_icon(SetupWindow, 3, 20034);
        ok(ShellIcon != 2, "With a visual style the setup window shows the classic installer icon\n");
    }
    ShellIcon = match_shell_icon(SettingsProgram, 3, 20015);
    ok(ShellIcon != 2, "With a visual style the Settings program shows the classic Control Panel icon\n");
    PanelIcons = count_control_panel_icons(20035) + count_control_panel_icons(20036) + count_control_panel_icons(20037);
    ok(PanelIcons == 0, "With a visual style %u Control Panel items show a classic icon\n", PanelIcons);
    ok(!find_icon_on_window(g_TrayWindow, L"stobject.dll", 2230, TrayIconSize, &Speaker),
       "With a visual style the notification area shows the classic speaker\n");
    stop_program(SettingsProcess);
    stop_program(SetupProcess);
    if (FolderWindow)
        PostMessageW(FolderWindow, WM_CLOSE, 0, 0);
    ShellIcon = match_shell_icon(L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", 16, 20010);
    ok(ShellIcon == 1, "With a visual style My Computer shows icon %u of shell32.dll,-16 and shell32.dll,-20010\n", ShellIcon);
    ShellIcon = match_shell_icon(L"::{208D2C60-3AEA-1069-A2D7-08002B30309D}", 18, 20038);
    ok(ShellIcon == 1, "With a visual style Network shows icon %u of shell32.dll,-18 and shell32.dll,-20038\n", ShellIcon);
    if (StartButton)
    {
        MONITORINFO Monitor = { sizeof(Monitor) };
        LONG Gap = MulDiv(6, GetDeviceCaps(GetDC(NULL), LOGPIXELSY), 96);

        open_start_menu(g_TrayWindow, StartButton, &ClassicMenu, &ModernMenu, &MenuRect);
        ok(!ClassicMenu && ModernMenu, "With a visual style the Start button opened classic=%d modern=%d\n", ClassicMenu, ModernMenu);
        GetMonitorInfoW(MonitorFromWindow(g_TrayWindow, MONITOR_DEFAULTTONEAREST), &Monitor);
        GetWindowRect(g_TrayWindow, &TrayRect);
        ok(MenuRect.left - Monitor.rcMonitor.left == Gap, "With a visual style the Start menu is %ld pixels from the screen edge instead of %ld\n", MenuRect.left - Monitor.rcMonitor.left, Gap);
        if (MenuRect.bottom - MenuRect.top + 2 * Gap <= Monitor.rcWork.bottom - Monitor.rcWork.top)
            ok(TrayRect.top - MenuRect.bottom == Gap, "With a visual style the Start menu is %ld pixels above the taskbar instead of %ld\n", TrayRect.top - MenuRect.bottom, Gap);
        Clock = find_shell_descendant(g_TrayWindow, L"TrayClockWClass");
        ok(Clock != NULL, "The taskbar has no clock\n");
        if (Clock && GetWindowRect(Clock, &MenuRect))
        {
            POINT Point = { (MenuRect.left + MenuRect.right) / 2, (MenuRect.top + MenuRect.bottom) / 2 };
            HWND Calendar;

            click_screen_point(Point);
            Calendar = FindWindowW(L"TrayCalendar", NULL);
            ok(Calendar && IsWindowVisible(Calendar), "The calendar did not open\n");
            if (Calendar && GetWindowRect(Calendar, &MenuRect))
            {
                ok(TrayRect.top - MenuRect.bottom == Gap, "With a visual style the calendar is %ld pixels above the taskbar instead of %ld\n", TrayRect.top - MenuRect.bottom, Gap);
                ok(Monitor.rcMonitor.right - MenuRect.right == Gap, "With a visual style the calendar is %ld pixels from the screen edge instead of %ld\n", Monitor.rcMonitor.right - MenuRect.right, Gap);
            }
            click_screen_point(Point);
        }
    }
    if (SUCCEEDED(ComResult))
        CoUninitialize();
    ok(ThemedPixels != 0, "The themed taskbar framebuffer could not be captured\n");
    ok(ClassicHash != ThemedHash, "The taskbar framebuffer did not change across the theme transition (0x%08lx)\n", ThemedHash);
    ok(ProbePixelsBeforeRedraw != 0 && ProbePixelsAfterRedraw != 0, "The probe window framebuffer could not be captured around its forced redraw\n");
    ok(ProbeHashBeforeRedraw == ProbeHashAfterRedraw, "The probe nonclient frame was stale until a forced redraw (0x%08lx != 0x%08lx)\n", ProbeHashBeforeRedraw, ProbeHashAfterRedraw);
    ok(Rebar != NULL, "Explorer rebar window was not found\n");
    ok(TaskSwitch != NULL, "Explorer task switch window was not found\n");
    ok(TaskToolbar != NULL, "Explorer task toolbar window was not found\n");
    ok(TrayNotify != NULL, "Explorer notification area window was not found\n");
    ok(StartButton != NULL, "Explorer Start button was not found\n");
    ok(TaskbarBackgroundMatches >= 2, "Only %u/3 blank task-switch pixels matched the rendered taskbar background (expected 0x%08lx, actual 0x%08lx)\n", TaskbarBackgroundMatches, ExpectedTaskbarColor, ActualTaskbarColor);
    ok(TaskToolbarTheme != NULL, "Explorer task toolbar is not bound to its TaskBand window theme\n");
    ok(ExpectedTaskTextColor != CLR_INVALID, "The TaskBand::Toolbar reference text color is unavailable\n");
    ok(TaskToolbarTextPixels != 0, "Explorer task toolbar rendered no TaskBand text-color pixels\n");
    ok(StartButtonTheme != NULL, "Explorer Start button is not bound to its Start window theme\n");

    if (GetClientRect(g_TrayWindow, &TrayClientRect))
    {
        MapWindowPoints(g_TrayWindow, NULL, (POINT *)&TrayClientRect, 2);
        if (StartButton && GetWindowRect(StartButton, &StartRect))
        {
            ok(StartRect.left == TrayClientRect.left, "Start button left edge %ld does not meet the tray client edge %ld\n", StartRect.left, TrayClientRect.left);
            ok(StartRect.top == TrayClientRect.top, "Start button top edge %ld does not meet the tray client edge %ld\n", StartRect.top, TrayClientRect.top);
            ok(ClassicStartRect.right - ClassicStartRect.left == 58, "Classic Start button width is %ld instead of 58 pixels\n", ClassicStartRect.right - ClassicStartRect.left);
            ok(StartRect.right - StartRect.left == 51, "Themed Start button width is %ld instead of 51 pixels\n", StartRect.right - StartRect.left);
            if (Rebar && GetWindowRect(Rebar, &TrayRect))
                ok(TrayRect.left - StartRect.right == GetSystemMetrics(SM_CXSIZEFRAME), "Start-to-rebar gap is %ld instead of %d pixels\n", TrayRect.left - StartRect.right, GetSystemMetrics(SM_CXSIZEFRAME));
        }
    }

    if (GetWindowRect(g_TrayWindow, &TrayRect) && TaskSwitch && GetWindowRect(TaskSwitch, &TaskSwitchRect))
        ok(rect_contains(&TrayRect, &TaskSwitchRect), "Task switch rect %ld,%ld-%ld,%ld is outside tray rect %ld,%ld-%ld,%ld\n", TaskSwitchRect.left, TaskSwitchRect.top, TaskSwitchRect.right, TaskSwitchRect.bottom, TrayRect.left, TrayRect.top, TrayRect.right, TrayRect.bottom);
    if (GetWindowRect(g_TrayWindow, &TrayRect) && TrayNotify && GetWindowRect(TrayNotify, &TrayNotifyRect))
        ok(rect_contains(&TrayRect, &TrayNotifyRect), "Notification rect %ld,%ld-%ld,%ld is outside tray rect %ld,%ld-%ld,%ld\n", TrayNotifyRect.left, TrayNotifyRect.top, TrayNotifyRect.right, TrayNotifyRect.bottom, TrayRect.left, TrayRect.top, TrayRect.right, TrayRect.bottom);

    SetForegroundWindow(ProbeWindow);
    trace("THEME_SHELL_READY sync_messages=%ld total_messages=%ld classic_style=%p immediate_style=%p themed_style=%p classic_hash=0x%08lx themed_hash=0x%08lx probe_hash=0x%08lx/0x%08lx taskbar_matches=%u/3 taskbar_color=0x%08lx/0x%08lx task_text=0x%08lx/%u start_width=%ld/%ld pixels=%u/%u theme=%ls failures=%ld\n", g_ThemeChangedAtReturn, g_ThemeChangedCount, (PVOID)ClassicStyle, (PVOID)g_TrayStyleAtReturn, (PVOID)ThemedStyle, ClassicHash, ThemedHash, ProbeHashBeforeRedraw, ProbeHashAfterRedraw, TaskbarBackgroundMatches, ExpectedTaskbarColor, ActualTaskbarColor, ExpectedTaskTextColor, TaskToolbarTextPixels, ClassicStartRect.right - ClassicStartRect.left, StartRect.right - StartRect.left, ClassicPixels, ThemedPixels, ThemePath, winetest_get_failures() - FailuresBefore);

    if (GetEnvironmentVariableW(L"UXTHEME_SHELL_CAPTURE_MS", CaptureValue, ARRAY_SIZE(CaptureValue)))
        CaptureMilliseconds = wcstoul(CaptureValue, NULL, 10);
    if (CaptureMilliseconds)
        pump_messages(CaptureMilliseconds);

    DestroyWindow(ProbeWindow);
    UnregisterClassW(ProbeClass, Class.hInstance);
    FreeLibrary(UxTheme);
    trace("THEME_SHELL_DONE failures=%ld\n", winetest_get_failures() - FailuresBefore);
}
