/*
 * PROJECT:     LiberNT Web Browser
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bookmarks, kept as shortcuts in the Favorites folder, and the bar that shows them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <windowsx.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdlib.h>
#include <strsafe.h>

#include "bookmarks.h"
#include "browser.h"
#include "glyph.h"
#include "resource.h"

#define BM_CLASS_NAME L"LiberNTWebBrowserBookmarks"
#define BM_SETTINGS_KEY L"Software\\LiberNT\\Web Browser"
#define BM_BAR_VALUE L"BookmarksBar"
#define BM_HEIGHT 32
#define BM_ITEM 26
#define BM_ICON 16
#define BM_PADDING 8
#define BM_TEXT_WIDTH 150
#define BM_URL_LENGTH 4096
#define BM_FILE_LENGTH (16 * 1024)
#define BM_LIMIT 500
#define BM_NONE (-1)
#define BM_MORE (-2)
#define BM_COLOR_TEXT RGB(33, 33, 33)
#define BM_COLOR_HOT RGB(222, 222, 222)
#define BM_COLOR_PRESSED RGB(204, 204, 204)

typedef struct _BOOKMARK
{
    FILETIME Created;
    PWSTR Url;
    RECT Rect;
    WCHAR Path[MAX_PATH];
    WCHAR Name[MAX_PATH];
} BOOKMARK;

static HINSTANCE Instance;
static HWND MainWindow, Bar;
static HFONT Font;
static HICON PageIcon, MoreIcon;
static BOOKMARKS_HOST Callbacks;
static int Dpi = 96;
static WCHAR Directory[MAX_PATH];
static BOOKMARK *Items;
static int Count, Visible, Hot = BM_NONE, Pressed = BM_NONE;
static RECT MoreRect;
static BOOL BarShown = TRUE;
static HANDLE Watch = INVALID_HANDLE_VALUE;

static int
Scale(int Value)
{
    return MulDiv(Value, Dpi, 96);
}

static PWSTR
ToWide(const char *Text)
{
    int Length = MultiByteToWideChar(CP_UTF8, 0, Text, -1, NULL, 0);
    PWSTR Wide = Length ? malloc(Length * sizeof(WCHAR)) : NULL;

    if (Wide)
        MultiByteToWideChar(CP_UTF8, 0, Text, -1, Wide, Length);
    return Wide;
}

static BOOL
ToUtf8(PCWSTR Wide, char *Text, int Size)
{
    return WideCharToMultiByte(CP_UTF8, 0, Wide, -1, Text, Size, NULL, NULL) != 0;
}

static void
Report(UINT Id)
{
    WCHAR Text[256], Title[256];

    if (!LoadStringW(Instance, Id, Text, ARRAYSIZE(Text)) || !LoadStringW(Instance, IDS_APP_TITLE, Title, ARRAYSIZE(Title)))
        return;
    MessageBoxW(MainWindow, Text, Title, MB_ICONERROR);
}

static PWSTR
ReadUrl(PCWSTR Path)
{
    char Data[BM_FILE_LENGTH], Url[BM_URL_LENGTH], Normalized[BM_URL_LENGTH];
    HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    DWORD Read = 0;
    BOOL Done;

    if (File == INVALID_HANDLE_VALUE)
        return NULL;
    Done = ReadFile(File, Data, sizeof(Data), &Read, NULL);
    CloseHandle(File);
    if (!Done || !BrowserShortcutUrl(Data, Read, Url, sizeof(Url)) || !BrowserNormalizeUrl(Url, Normalized, sizeof(Normalized)))
        return NULL;
    return ToWide(Normalized);
}

static int __cdecl
Compare(const void *Left, const void *Right)
{
    const BOOKMARK *First = Left, *Second = Right;
    LONG Order = CompareFileTime(&First->Created, &Second->Created);

    return Order ? Order : _wcsicmp(First->Name, Second->Name);
}

static void
Clear(void)
{
    for (int Index = 0; Index < Count; Index++)
        free(Items[Index].Url);
    free(Items);
    Items = NULL;
    Count = Visible = 0;
    Hot = Pressed = BM_NONE;
}

static void
Place(void)
{
    int Height = Scale(BM_ITEM), Top = Scale(BM_HEIGHT - BM_ITEM) / 2, X = Scale(BM_PADDING), Gap = Scale(4);
    HDC Dc = GetDC(Bar);
    HGDIOBJ Old = SelectObject(Dc, Font ? Font : GetStockObject(DEFAULT_GUI_FONT));
    RECT Client;

    GetClientRect(Bar, &Client);
    for (int Index = 0; Index < Count; Index++)
    {
        RECT Text = { 0 };

        DrawTextW(Dc, Items[Index].Name, -1, &Text, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        SetRect(&Items[Index].Rect, X, Top,
                X + Scale(BM_PADDING + BM_ICON + 6 + BM_PADDING) + min(Text.right, Scale(BM_TEXT_WIDTH)), Top + Height);
        X = Items[Index].Rect.right + Gap;
    }
    SelectObject(Dc, Old);
    ReleaseDC(Bar, Dc);
    SetRect(&MoreRect, max(Client.right - Scale(BM_PADDING) - Height, 0), Top, max(Client.right - Scale(BM_PADDING), 0), Top + Height);
    Visible = Count;
    if (Count && Items[Count - 1].Rect.right > Client.right - Scale(BM_PADDING))
    {
        while (Visible && Items[Visible - 1].Rect.right > MoreRect.left - Gap)
            Visible--;
    }
    InvalidateRect(Bar, NULL, FALSE);
}

static void
Load(void)
{
    WCHAR Pattern[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    int Size = 0;

    Clear();
    if (!Directory[0] || !PathCombineW(Pattern, Directory, L"*.url"))
        return;
    /* FIXME: bookmarks in subfolders are not listed */
    Find = FindFirstFileW(Pattern, &Data);
    if (Find != INVALID_HANDLE_VALUE)
    {
        do
        {
            BOOKMARK *Item;

            if ((Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || _wcsicmp(PathFindExtensionW(Data.cFileName), L".url"))
                continue;
            if (Count == Size)
            {
                BOOKMARK *Grown = realloc(Items, (Size + 32) * sizeof(*Items));
                if (!Grown)
                    break;
                Items = Grown;
                Size += 32;
            }
            Item = &Items[Count];
            ZeroMemory(Item, sizeof(*Item));
            if (!PathCombineW(Item->Path, Directory, Data.cFileName) || !(Item->Url = ReadUrl(Item->Path)))
                continue;
            Item->Created = Data.ftCreationTime;
            StringCchCopyW(Item->Name, ARRAYSIZE(Item->Name), Data.cFileName);
            PathRemoveExtensionW(Item->Name);
            Count++;
        } while (Count < BM_LIMIT && FindNextFileW(Find, &Data));
        FindClose(Find);
    }
    if (Count)
        qsort(Items, Count, sizeof(*Items), Compare);
    Place();
}

static int
FindUrl(PCWSTR Url)
{
    char Utf8[BM_URL_LENGTH], Clean[BM_URL_LENGTH];
    PWSTR Wide = NULL;
    int Index = 0;

    if (ToUtf8(Url, Utf8, sizeof(Utf8)) && BrowserWithoutLogin(Utf8, Clean, sizeof(Clean)))
        Wide = ToWide(Clean);
    while (Index < Count && wcscmp(Items[Index].Url, Url) && (!Wide || wcscmp(Items[Index].Url, Wide)))
        Index++;
    free(Wide);
    return Index < Count ? Index : BM_NONE;
}

static int
FindPath(PCWSTR Path)
{
    for (int Index = 0; Index < Count; Index++)
    {
        if (!_wcsicmp(Items[Index].Path, Path))
            return Index;
    }
    return BM_NONE;
}

BOOL
BookmarksContain(PCWSTR Url)
{
    return FindUrl(Url) != BM_NONE;
}

static void
Changed(void)
{
    Load();
    Callbacks.Changed();
}

void
BookmarksRefresh(void)
{
    if (Watch != INVALID_HANDLE_VALUE)
    {
        if (WaitForSingleObject(Watch, 0) != WAIT_OBJECT_0)
            return;
        FindNextChangeNotification(Watch);
    }
    Changed();
}

static BOOL
FreePath(const char *File, unsigned Number, PWSTR Path)
{
    char Name[MAX_PATH];
    PWSTR Wide;
    BOOL Fits;

    if (!BrowserNumberedName(File, Number, Name, sizeof(Name)) || !(Wide = ToWide(Name)))
        return FALSE;
    Fits = PathCombineW(Path, Directory, Wide) != NULL;
    free(Wide);
    return Fits;
}

BOOL
BookmarksAdd(PCWSTR Title, PCWSTR Url)
{
    char Name[MAX_PATH], Utf8Url[BM_URL_LENGTH], Utf8Title[1024 * 3], Text[BM_URL_LENGTH + 64];
    HANDLE File = INVALID_HANDLE_VALUE;
    WCHAR Path[MAX_PATH];
    DWORD Length, Written = 0;
    BOOL Saved = FALSE;

    if (Directory[0] && ToUtf8(Url, Utf8Url, sizeof(Utf8Url)) && ToUtf8(Title, Utf8Title, sizeof(Utf8Title)) &&
        BrowserBookmarkFile(Utf8Title, Utf8Url, Name, sizeof(Name)) && BrowserShortcutText(Utf8Url, Text, sizeof(Text)))
    {
        for (unsigned Number = 0; Number < BM_LIMIT && FreePath(Name, Number, Path); Number++)
        {
            File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
            if (File != INVALID_HANDLE_VALUE || GetLastError() != ERROR_FILE_EXISTS)
                break;
        }
    }
    if (File != INVALID_HANDLE_VALUE)
    {
        Length = (DWORD)strlen(Text);
        Saved = WriteFile(File, Text, Length, &Written, NULL) && Written == Length;
        CloseHandle(File);
        if (!Saved)
            DeleteFileW(Path);
    }
    if (!Saved)
        Report(IDS_BOOKMARK_FAILED);
    Changed();
    return Saved;
}

static INT_PTR CALLBACK
RenameProc(HWND Dialog, UINT Message, WPARAM WParam, LPARAM LParam)
{
    PWSTR Name = (PWSTR)GetWindowLongPtrW(Dialog, DWLP_USER);

    switch (Message)
    {
        case WM_INITDIALOG:
            SetWindowLongPtrW(Dialog, DWLP_USER, LParam);
            SendDlgItemMessageW(Dialog, IDC_BOOKMARK_NAME, EM_LIMITTEXT, 100, 0);
            SetDlgItemTextW(Dialog, IDC_BOOKMARK_NAME, (PCWSTR)LParam);
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(WParam) == IDOK)
            {
                GetDlgItemTextW(Dialog, IDC_BOOKMARK_NAME, Name, MAX_PATH);
                EndDialog(Dialog, IDOK);
                return TRUE;
            }
            if (LOWORD(WParam) == IDCANCEL)
            {
                EndDialog(Dialog, IDCANCEL);
                return TRUE;
            }
            break;
    }
    return FALSE;
}

static void
Rename(int Index)
{
    char Utf8Name[MAX_PATH * 3], Utf8Url[BM_URL_LENGTH], File[MAX_PATH];
    WCHAR Name[MAX_PATH], From[MAX_PATH], To[MAX_PATH];
    BOOL Moved = FALSE;

    StringCchCopyW(Name, ARRAYSIZE(Name), Items[Index].Name);
    StringCchCopyW(From, ARRAYSIZE(From), Items[Index].Path);
    if (!ToUtf8(Items[Index].Url, Utf8Url, sizeof(Utf8Url)) ||
        DialogBoxParamW(Instance, MAKEINTRESOURCEW(IDD_BOOKMARK), MainWindow, RenameProc, (LPARAM)Name) != IDOK)
    {
        return;
    }
    if (ToUtf8(Name, Utf8Name, sizeof(Utf8Name)) && BrowserBookmarkFile(Utf8Name, Utf8Url, File, sizeof(File)))
    {
        for (unsigned Number = 0; !Moved && Number < BM_LIMIT && FreePath(File, Number, To); Number++)
        {
            Moved = !wcscmp(From, To) || MoveFileExW(From, To, 0);
            if (!Moved && GetLastError() != ERROR_ALREADY_EXISTS && GetLastError() != ERROR_FILE_EXISTS)
                break;
        }
    }
    if (!Moved)
        Report(IDS_BOOKMARK_FAILED);
    Changed();
}

static void
Remove(int Index)
{
    if (!DeleteFileW(Items[Index].Path) && GetLastError() != ERROR_FILE_NOT_FOUND)
        Report(IDS_BOOKMARK_FAILED);
    Changed();
}

static void
ItemMenu(int Index, int X, int Y, BOOL Open)
{
    static const UINT Commands[] = { IDM_OPEN_BOOKMARK, IDS_OPEN_BOOKMARK, IDM_RENAME_BOOKMARK, IDS_RENAME_BOOKMARK,
                                     IDM_REMOVE_BOOKMARK, IDS_REMOVE_BOOKMARK };
    HMENU Menu = CreatePopupMenu();
    WCHAR Text[128], Path[MAX_PATH];
    UINT Command;

    if (!Menu)
        return;
    StringCchCopyW(Path, ARRAYSIZE(Path), Items[Index].Path);
    for (size_t Item = Open ? 0 : 2; Item < ARRAYSIZE(Commands); Item += 2)
    {
        if (LoadStringW(Instance, Commands[Item + 1], Text, ARRAYSIZE(Text)))
            AppendMenuW(Menu, MF_STRING, Commands[Item], Text);
    }
    Command = TrackPopupMenuEx(Menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, X, Y, MainWindow, NULL);
    DestroyMenu(Menu);
    Index = FindPath(Path);
    if (Index == BM_NONE)
        return;
    if (Command == IDM_OPEN_BOOKMARK)
        Callbacks.Open(Items[Index].Url);
    else if (Command == IDM_RENAME_BOOKMARK)
        Rename(Index);
    else if (Command == IDM_REMOVE_BOOKMARK)
        Remove(Index);
}

void
BookmarksEdit(PCWSTR Url, const RECT *Button)
{
    int Index = FindUrl(Url);

    if (Index != BM_NONE)
        ItemMenu(Index, Button->left, Button->bottom, FALSE);
}

static void
AppendItems(HMENU Menu, int First)
{
    for (int Index = First; Index < Count; Index++)
    {
        WCHAR Text[2 * MAX_PATH];
        int Length = 0;

        for (PCWSTR Name = Items[Index].Name; *Name; Name++)
        {
            if (*Name == L'&')
                Text[Length++] = L'&';
            Text[Length++] = *Name;
        }
        Text[Length] = 0;
        AppendMenuW(Menu, MF_STRING, IDM_BOOKMARK_FIRST + Index, Text);
    }
}

void
BookmarksFillMenu(HMENU Menu)
{
    WCHAR Text[128];

    if (LoadStringW(Instance, IDS_SHOW_BOOKMARKS, Text, ARRAYSIZE(Text)))
        AppendMenuW(Menu, MF_STRING | (BarShown ? MF_CHECKED : 0), IDM_SHOW_BOOKMARKS, Text);
    if (Count)
        AppendMenuW(Menu, MF_SEPARATOR, 0, NULL);
    AppendItems(Menu, 0);
}

BOOL
BookmarksCommand(UINT Command)
{
    if (Command < IDM_BOOKMARK_FIRST || Command >= IDM_BOOKMARK_FIRST + BM_LIMIT)
        return FALSE;
    if ((int)(Command - IDM_BOOKMARK_FIRST) < Count)
        Callbacks.Open(Items[Command - IDM_BOOKMARK_FIRST].Url);
    return TRUE;
}

int
BookmarksHeight(void)
{
    return BarShown && Count ? Scale(BM_HEIGHT) : 0;
}

void
BookmarksToggleBar(void)
{
    DWORD Value;

    BarShown = !BarShown;
    Value = BarShown;
    SHSetValueW(HKEY_CURRENT_USER, BM_SETTINGS_KEY, BM_BAR_VALUE, REG_DWORD, &Value, sizeof(Value));
    Callbacks.Changed();
}

static int
HitTest(int X, int Y)
{
    POINT Point = { X, Y };

    for (int Index = 0; Index < Visible; Index++)
    {
        if (PtInRect(&Items[Index].Rect, Point))
            return Index;
    }
    return Visible < Count && PtInRect(&MoreRect, Point) ? BM_MORE : BM_NONE;
}

static void
SetHot(int Index)
{
    if (Index == Hot)
        return;
    Hot = Index;
    Callbacks.Hover(Index >= 0 ? Items[Index].Url : NULL);
    InvalidateRect(Bar, NULL, FALSE);
}

static void
DrawHot(HDC Dc, const RECT *Rect, int Index)
{
    HGDIOBJ Pen, Brush;

    if (Hot != Index)
        return;
    Pen = SelectObject(Dc, GetStockObject(NULL_PEN));
    Brush = SelectObject(Dc, GetStockObject(DC_BRUSH));
    SetDCBrushColor(Dc, Pressed == Index ? BM_COLOR_PRESSED : BM_COLOR_HOT);
    RoundRect(Dc, Rect->left, Rect->top, Rect->right + 1, Rect->bottom + 1, Scale(8), Scale(8));
    SelectObject(Dc, Brush);
    SelectObject(Dc, Pen);
}

static void
Draw(HDC Target, const RECT *Client)
{
    HDC Dc = CreateCompatibleDC(Target);
    HBITMAP Bitmap = CreateCompatibleBitmap(Target, Client->right, Client->bottom);
    HGDIOBJ OldBitmap, OldFont;
    int Icon = Scale(BM_ICON);

    if (!Dc || !Bitmap)
    {
        if (Bitmap)
            DeleteObject(Bitmap);
        if (Dc)
            DeleteDC(Dc);
        FillRect(Target, Client, GetSysColorBrush(COLOR_BTNFACE));
        return;
    }
    OldBitmap = SelectObject(Dc, Bitmap);
    OldFont = SelectObject(Dc, Font ? Font : GetStockObject(DEFAULT_GUI_FONT));
    FillRect(Dc, Client, GetSysColorBrush(COLOR_BTNFACE));
    SetBkMode(Dc, TRANSPARENT);
    SetTextColor(Dc, BM_COLOR_TEXT);
    for (int Index = 0; Index < Visible; Index++)
    {
        RECT Rect = Items[Index].Rect;

        DrawHot(Dc, &Rect, Index);
        Rect.left += Scale(BM_PADDING);
        if (PageIcon)
            DrawIconEx(Dc, Rect.left, (Rect.top + Rect.bottom - Icon) / 2, PageIcon, Icon, Icon, 0, NULL, DI_NORMAL);
        Rect.left += Icon + Scale(6);
        Rect.right -= Scale(BM_PADDING);
        DrawTextW(Dc, Items[Index].Name, -1, &Rect, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    if (Visible < Count)
    {
        int Size = Scale(12);

        DrawHot(Dc, &MoreRect, BM_MORE);
        if (MoreIcon)
        {
            DrawIconEx(Dc, (MoreRect.left + MoreRect.right - Size) / 2, (MoreRect.top + MoreRect.bottom - Size) / 2, MoreIcon, Size,
                       Size, 0, NULL, DI_NORMAL);
        }
    }
    BitBlt(Target, 0, 0, Client->right, Client->bottom, Dc, 0, 0, SRCCOPY);
    SelectObject(Dc, OldFont);
    SelectObject(Dc, OldBitmap);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}

static void
ShowMore(void)
{
    HMENU Menu = CreatePopupMenu();
    POINT Point = { MoreRect.right, MoreRect.bottom };
    UINT Command;

    if (!Menu)
        return;
    AppendItems(Menu, Visible);
    ClientToScreen(Bar, &Point);
    Command = TrackPopupMenuEx(Menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTALIGN, Point.x, Point.y, MainWindow, NULL);
    DestroyMenu(Menu);
    BookmarksCommand(Command);
}

static LRESULT CALLBACK
BarProc(HWND Hwnd, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
        case WM_SIZE:
            if (Bar)
                Place();
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT:
        {
            PAINTSTRUCT Paint;
            HDC Dc = BeginPaint(Hwnd, &Paint);
            RECT Client;

            GetClientRect(Hwnd, &Client);
            if (Dc)
                Draw(Dc, &Client);
            EndPaint(Hwnd, &Paint);
            return 0;
        }

        case WM_MOUSEMOVE:
        {
            TRACKMOUSEEVENT Track = { sizeof(Track), TME_LEAVE, Hwnd, 0 };

            TrackMouseEvent(&Track);
            SetHot(HitTest(GET_X_LPARAM(LParam), GET_Y_LPARAM(LParam)));
            return 0;
        }

        case WM_MOUSELEAVE:
            Pressed = BM_NONE;
            SetHot(BM_NONE);
            return 0;

        case WM_LBUTTONDOWN:
            Pressed = HitTest(GET_X_LPARAM(LParam), GET_Y_LPARAM(LParam));
            InvalidateRect(Hwnd, NULL, FALSE);
            if (Pressed == BM_MORE)
            {
                ShowMore();
                Pressed = BM_NONE;
                InvalidateRect(Hwnd, NULL, FALSE);
            }
            return 0;

        case WM_LBUTTONUP:
        {
            int Index = HitTest(GET_X_LPARAM(LParam), GET_Y_LPARAM(LParam));
            BOOL Click = Index >= 0 && Index == Pressed;

            Pressed = BM_NONE;
            InvalidateRect(Hwnd, NULL, FALSE);
            if (Click)
                Callbacks.Open(Items[Index].Url);
            return 0;
        }

        case WM_RBUTTONUP:
        {
            POINT Point = { GET_X_LPARAM(LParam), GET_Y_LPARAM(LParam) };
            int Index = HitTest(Point.x, Point.y);

            ClientToScreen(Hwnd, &Point);
            if (Index >= 0)
                ItemMenu(Index, Point.x, Point.y, TRUE);
            return 0;
        }
    }
    return DefWindowProcW(Hwnd, Message, WParam, LParam);
}

HWND
BookmarksCreate(HINSTANCE Module, HWND Main, int Id, HFONT UiFont, int ScreenDpi, const BOOKMARKS_HOST *Host)
{
    WNDCLASSEXW Class = { sizeof(Class) };
    DWORD Type, Value, Size = sizeof(Value);

    Instance = Module;
    MainWindow = Main;
    Font = UiFont;
    Dpi = ScreenDpi;
    Callbacks = *Host;
    Class.lpfnWndProc = BarProc;
    Class.hInstance = Module;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = BM_CLASS_NAME;
    if (!RegisterClassExW(&Class))
        return NULL;
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_FAVORITES | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, Directory)))
        Directory[0] = 0;
    if (SHGetValueW(HKEY_CURRENT_USER, BM_SETTINGS_KEY, BM_BAR_VALUE, &Type, &Value, &Size) == ERROR_SUCCESS && Type == REG_DWORD)
        BarShown = Value != 0;
    PageIcon = GlyphCreate(L"document_16_regular", Scale(BM_ICON), BM_COLOR_TEXT);
    MoreIcon = GlyphCreate(L"chevron_down_12_regular", Scale(12), BM_COLOR_TEXT);
    Bar = CreateWindowExW(0, BM_CLASS_NAME, NULL, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, Main, (HMENU)(INT_PTR)Id, Module, NULL);
    if (Directory[0])
        Watch = FindFirstChangeNotificationW(Directory, FALSE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE);
    if (Bar)
        Load();
    return Bar;
}

void
BookmarksDestroy(void)
{
    Clear();
    if (Watch != INVALID_HANDLE_VALUE)
        FindCloseChangeNotification(Watch);
    Watch = INVALID_HANDLE_VALUE;
    if (PageIcon)
        DestroyIcon(PageIcon);
    if (MoreIcon)
        DestroyIcon(MoreIcon);
    PageIcon = MoreIcon = NULL;
}
