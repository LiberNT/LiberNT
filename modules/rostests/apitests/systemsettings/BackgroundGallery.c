/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Background page: preview panel with its controls and the wallpaper tile grid
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <ntstatus.h>
#include <shlwapi.h>
#include <shobjidl.h>

#define DIP(x) MulDiv((x), (int)Dpi, 96)
#define GALLERY L"LiberNT wallpapers"
#define CELL 121
#define MAX_IMAGES 48

typedef struct _IMAGES
{
    WCHAR Path[MAX_IMAGES][MAX_PATH];
    WCHAR Name[MAX_IMAGES][MAX_PATH];
    WCHAR File[MAX_IMAGES][MAX_PATH];
    UINT Count;
} IMAGES;

static IMAGES Images;
static WCHAR Dump[8192];

static VOID
CollectImages(PCWSTR Folder, INT Depth)
{
    WCHAR Pattern[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    wsprintfW(Pattern, L"%s\\*", Folder);
    Find = FindFirstFileW(Pattern, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        WCHAR Path[MAX_PATH];
        PCWSTR Extension = PathFindExtensionW(Data.cFileName);

        if (Data.cFileName[0] == L'.')
            continue;
        wsprintfW(Path, L"%s\\%s", Folder, Data.cFileName);
        if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            if (Depth > 0)
                CollectImages(Path, Depth - 1);
            continue;
        }
        if (lstrcmpiW(Extension, L".jpg") && lstrcmpiW(Extension, L".jpeg") && lstrcmpiW(Extension, L".png") &&
            lstrcmpiW(Extension, L".bmp"))
            continue;
        lstrcpyW(Images.Path[Images.Count], Path);
        lstrcpyW(Images.File[Images.Count], Data.cFileName);
        lstrcpyW(Images.Name[Images.Count], Data.cFileName);
        PathRemoveExtensionW(Images.Name[Images.Count]);
        Images.Count++;
    } while (FindNextFileW(Find, &Data) && Images.Count < MAX_IMAGES);
    FindClose(Find);
}

static VOID
SwapImages(UINT a, UINT b)
{
    WCHAR Swap[MAX_PATH];

    lstrcpyW(Swap, Images.Path[a]); lstrcpyW(Images.Path[a], Images.Path[b]); lstrcpyW(Images.Path[b], Swap);
    lstrcpyW(Swap, Images.Name[a]); lstrcpyW(Images.Name[a], Images.Name[b]); lstrcpyW(Images.Name[b], Swap);
    lstrcpyW(Swap, Images.File[a]); lstrcpyW(Images.File[a], Images.File[b]); lstrcpyW(Images.File[b], Swap);
}

static VOID
NameImages(VOID)
{
    UINT i, j, Kept = 0;

    for (i = 1; i < Images.Count; i++)
    {
        for (j = i; j > 0 && lstrcmpiW(Images.File[j - 1], Images.File[j]) > 0; j--)
            SwapImages(j - 1, j);
    }
    for (i = 0; i < Images.Count; i++)
    {
        for (j = 0; j < Kept && lstrcmpiW(Images.Name[j], Images.Name[i]); j++)
            ;
        if (j < Kept)
            continue;
        if (Kept != i)
            SwapImages(Kept, i);
        Kept++;
    }
    Images.Count = Kept;
}

static VOID
SettingsPath(PWSTR Path)
{
    GetWindowsDirectoryW(Path, MAX_PATH);
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
}

static BOOL
ReadDebugText(HANDLE Process, const OUTPUT_DEBUG_STRING_INFO *Info, PWSTR Text, SIZE_T Count)
{
    SIZE_T Length = min((SIZE_T)Info->nDebugStringLength, Count - 1), Read = 0;

    if (!Length)
        return FALSE;
    if (Info->fUnicode)
    {
        if (!ReadProcessMemory(Process, Info->lpDebugStringData, Text, Length * sizeof(WCHAR), &Read))
            return FALSE;
        Text[Read / sizeof(WCHAR)] = 0;
    }
    else
    {
        CHAR Ansi[1024];

        Length = min(Length, sizeof(Ansi) - 1);
        if (!ReadProcessMemory(Process, Info->lpDebugStringData, Ansi, Length, &Read))
            return FALSE;
        Ansi[Read] = 0;
        MultiByteToWideChar(CP_ACP, 0, Ansi, -1, Text, (int)Count);
    }
    return TRUE;
}

static BOOL
DumpBackground(VOID)
{
    static const WCHAR Prefix[] = L"SETDUMP: personalization-background | ";
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2], Text[1024];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DEBUG_EVENT Event;
    BOOL Exited = FALSE;

    lstrcpyW(Dump, L"\n");
    SettingsPath(Path);
    wsprintfW(Command, L"\"%s\" /selftest settings-dump", Path);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, DEBUG_ONLY_THIS_PROCESS, NULL, NULL, &Startup, &Info))
        return FALSE;
    while (!Exited && WaitForDebugEvent(&Event, INFINITE))
    {
        DWORD Status = DBG_CONTINUE;

        if (Event.dwDebugEventCode == OUTPUT_DEBUG_STRING_EVENT && Event.dwProcessId == Info.dwProcessId &&
            ReadDebugText(Info.hProcess, &Event.u.DebugString, Text, _countof(Text)) &&
            !wcsncmp(Text, Prefix, _countof(Prefix) - 1))
        {
            PWSTR End = Text + lstrlenW(Text);

            while (End > Text && (End[-1] == L'\r' || End[-1] == L'\n'))
                *--End = 0;
            if (lstrlenW(Dump) + lstrlenW(Text) + 2 < (int)_countof(Dump))
            {
                lstrcatW(Dump, Text + _countof(Prefix) - 1);
                lstrcatW(Dump, L"\n");
            }
        }
        else if (Event.dwDebugEventCode == EXCEPTION_DEBUG_EVENT &&
                 Event.u.Exception.ExceptionRecord.ExceptionCode != EXCEPTION_BREAKPOINT)
            Status = DBG_EXCEPTION_NOT_HANDLED;
        else if (Event.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT && Event.dwProcessId == Info.dwProcessId)
            Exited = TRUE;
        if (Event.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT && Event.u.CreateProcessInfo.hFile)
            CloseHandle(Event.u.CreateProcessInfo.hFile);
        if (Event.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT && Event.u.LoadDll.hFile)
            CloseHandle(Event.u.LoadDll.hFile);
        ContinueDebugEvent(Event.dwProcessId, Event.dwThreadId, Status);
    }
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Exited;
}

static DWORD
Choose(PCWSTR Title, PCWSTR Option)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 3];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DWORD Code = MAXDWORD;

    SettingsPath(Path);
    wsprintfW(Command, L"\"%s\" /selftest settings-choose personalization-background \"%s\" \"%s\"", Path, Title,
              Option);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
        return GetLastError();
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Code;
}

static VOID
CurrentWallpaper(PWSTR Path)
{
    Path[0] = 0;
    SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, Path, 0);
}

static VOID
ReadStyle(PWSTR Style, PWSTR Tile)
{
    DWORD Size = 16 * sizeof(WCHAR);

    Style[0] = Tile[0] = 0;
    RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"WallpaperStyle", RRF_RT_REG_SZ, NULL, Style, &Size);
    Size = 16 * sizeof(WCHAR);
    RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"TileWallpaper", RRF_RT_REG_SZ, NULL, Tile, &Size);
}

static DWORD
SlideshowState(VOID)
{
    IDesktopWallpaper *Wallpaper = NULL;
    DESKTOP_SLIDESHOW_STATE State = 0;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_DesktopWallpaper, NULL, CLSCTX_ALL, &IID_IDesktopWallpaper, (void **)&Wallpaper);
    ok(hr == S_OK, "CoCreateInstance(CLSID_DesktopWallpaper) returned 0x%lx\n", hr);
    if (FAILED(hr))
        return MAXDWORD;
    hr = IDesktopWallpaper_GetStatus(Wallpaper, &State);
    ok(hr == S_OK, "GetStatus returned 0x%lx\n", hr);
    IDesktopWallpaper_Release(Wallpaper);
    return (DWORD)State;
}

static VOID
FirstTopLevelImage(PCWSTR Folder, PWSTR First)
{
    WCHAR Pattern[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    First[0] = 0;
    wsprintfW(Pattern, L"%s\\*", Folder);
    Find = FindFirstFileW(Pattern, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        PCWSTR Extension = PathFindExtensionW(Data.cFileName);
        WCHAR Path[MAX_PATH];

        if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;
        if (lstrcmpiW(Extension, L".jpg") && lstrcmpiW(Extension, L".jpeg") && lstrcmpiW(Extension, L".png") &&
            lstrcmpiW(Extension, L".bmp"))
            continue;
        wsprintfW(Path, L"%s\\%s", Folder, Data.cFileName);
        if (!First[0] || lstrcmpiW(Path, First) < 0)
            lstrcpyW(First, Path);
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
}

static VOID
TestChoices(PCWSTR Folder)
{
    WCHAR Wanted[MAX_PATH + 64], Wallpaper[MAX_PATH], Style[16], Tile[16], First[MAX_PATH];
    DWORD State;
    UINT i;

    ok(DumpBackground(), "The Settings dump did not run\n");
    ok(wcsstr(Dump, L"\n | Show as | Picture\n") != NULL, "The panel has no 'Show as' choice set to Picture; it shows:%ls\n", Dump);
    ok(wcsstr(Dump, L"\n | Fit | Fill\n") != NULL, "The panel has no 'Fit' choice set to Fill; it shows:%ls\n", Dump);
    ok(wcsstr(Dump, L"\n | Use on the lock screen too | ") != NULL, "The panel has no lock screen checkbox; it shows:%ls\n", Dump);
    wsprintfW(Wanted, L"\nPick a wallpaper | " GALLERY L" | %s\n", Images.Name[0]);
    ok(wcsstr(Dump, Wanted) != NULL, "The 'Pick a wallpaper' grid is not set to '%ls'; it shows:%ls\n", Images.Name[0], Dump);
    for (i = 0; i < Images.Count; i++)
    {
        UINT j, Same = 0;

        for (j = 0; j < Images.Count; j++)
            Same += !lstrcmpiW(Images.Name[i], Images.Name[j]);
        ok(Same == 1, "'%ls' is listed %u times\n", Images.Name[i], Same);
    }

    ok(Choose(GALLERY, Images.Name[1]) == 0, "Picking '%ls' in the wallpaper grid failed\n", Images.Name[1]);
    CurrentWallpaper(Wallpaper);
    ok(!lstrcmpiW(Wallpaper, Images.Path[1]), "Picking '%ls' set the wallpaper to '%ls' instead of '%ls'\n",
       Images.Name[1], Wallpaper, Images.Path[1]);
    ok(Choose(GALLERY, Images.Name[0]) == 0, "Picking '%ls' back failed\n", Images.Name[0]);
    CurrentWallpaper(Wallpaper);
    ok(!lstrcmpiW(Wallpaper, Images.Path[0]), "The wallpaper is '%ls' instead of '%ls'\n", Wallpaper, Images.Path[0]);

    ok(Choose(L"Fit", L"Span") == 0, "Choosing the Span fit failed\n");
    ReadStyle(Style, Tile);
    ok(!lstrcmpW(Style, L"22") && !lstrcmpW(Tile, L"0"), "Span wrote WallpaperStyle '%ls' TileWallpaper '%ls'\n", Style, Tile);
    ok(Choose(L"Fit", L"Fill") == 0, "Choosing the Fill fit failed\n");
    ReadStyle(Style, Tile);
    ok(!lstrcmpW(Style, L"10") && !lstrcmpW(Tile, L"0"), "Fill wrote WallpaperStyle '%ls' TileWallpaper '%ls'\n", Style, Tile);

    FirstTopLevelImage(Folder, First);
    ok(Choose(L"Show as", L"Slideshow") == 0, "Choosing Slideshow failed\n");
    State = SlideshowState();
    ok(State != MAXDWORD && (State & DSS_SLIDESHOW), "Slideshow did not start a slideshow: state 0x%lx\n", State);
    CurrentWallpaper(Wallpaper);
    ok(!lstrcmpiW(Wallpaper, First), "The slideshow shows '%ls' instead of its first picture '%ls'\n", Wallpaper, First);
    ok(DumpBackground() && wcsstr(Dump, L"\n | Show as | Slideshow\n") != NULL, "'Show as' does not read Slideshow; it shows:%ls\n", Dump);
    ok(Choose(L"Show as", L"Picture") == 0, "Choosing Picture failed\n");
    State = SlideshowState();
    ok(State != MAXDWORD && !(State & DSS_SLIDESHOW), "Picture did not stop the slideshow: state 0x%lx\n", State);
    SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Images.Path[0], SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
}

typedef struct _FOUND
{
    HWND Parent;
    PCWSTR Text;
    LONG Type;
    HWND Window;
    RECT Box;
} FOUND;

static BOOL CALLBACK
FindButton(HWND Window, LPARAM Param)
{
    FOUND *Found = (FOUND *)Param;
    WCHAR Class[32], Text[MAX_PATH];

    if (GetParent(Window) != Found->Parent || !GetClassNameW(Window, Class, _countof(Class)) || lstrcmpiW(Class, L"Button") ||
        (GetWindowLongW(Window, GWL_STYLE) & BS_TYPEMASK) != Found->Type || !GetWindowTextW(Window, Text, _countof(Text)) ||
        lstrcmpW(Text, Found->Text))
        return TRUE;
    Found->Window = Window;
    GetWindowRect(Window, &Found->Box);
    MapWindowPoints(NULL, Found->Parent, (POINT *)&Found->Box, 2);
    return FALSE;
}

static BOOL
Button(HWND Parent, PCWSTR Text, LONG Type, RECT *Box, HWND *Window)
{
    FOUND Found = { Parent, Text, Type, NULL };

    EnumChildWindows(Parent, FindButton, (LPARAM)&Found);
    if (Box)
        *Box = Found.Box;
    if (Window)
        *Window = Found.Window;
    return Found.Window != NULL;
}

static VOID
CheckBox(PCWSTR What, const RECT *Got, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    ok(Got->left == Left && Got->top == Top && (Right < 0 || Got->right == Right) && Got->bottom == Bottom,
       "%ls is (%ld,%ld)-(%ld,%ld) instead of (%ld,%ld)-(%ld,%ld)\n", What, Got->left, Got->top, Got->right, Got->bottom,
       Left, Top, Right, Bottom);
}

static LONG
ContentSpace(HWND Window, UINT Dpi)
{
    RECT Client, Box;
    LONG Gutter = 0;
    HWND Bar = NULL;

    GetClientRect(Window, &Client);
    while ((Bar = FindWindowExW(Window, Bar, L"ScrollBar", NULL)) != NULL)
    {
        if (!IsWindowVisible(Bar))
            continue;
        GetWindowRect(Bar, &Box);
        MapWindowPoints(NULL, Window, (POINT *)&Box, 2);
        if (Box.top > Client.top && Box.right > Client.right - 24)
            Gutter = Client.right - Box.left;
    }
    return max(0, Client.right - DIP(248) - 2 * DIP(44) - Gutter);
}

static LONG
GridColumns(HWND Window, UINT Dpi)
{
    LONG Space = ContentSpace(Window, Dpi);

    return max(1, (min(Space, DIP(1032)) + DIP(12)) / (DIP(162) + DIP(12)));
}

static LONG
TileButtons(HWND Window)
{
    LONG Count = 0;
    UINT i;

    for (i = 0; i < Images.Count; i++)
        Count += Button(Window, Images.Name[i], BS_OWNERDRAW, NULL, NULL);
    return Count;
}

static VOID
TestResize(HWND Window, UINT Dpi)
{
    LONG Before = GridColumns(Window, Dpi), After, Tiles, Narrow;
    RECT Frame, Picture, Tall;

    ShowWindow(Window, SW_MAXIMIZE);
    SendMessageW(Window, WM_NULL, 0, 0);
    After = GridColumns(Window, Dpi);
    Tiles = TileButtons(Window);
    ok(Tiles == min((LONG)Images.Count + 1, 2 * After) - 1,
       "Maximized from %ld to %ld columns, the grid has %ld wallpaper tiles instead of two rows (%ld)\n", Before, After,
       Tiles, min((LONG)Images.Count + 1, 2 * After) - 1);
    ShowWindow(Window, SW_RESTORE);
    SendMessageW(Window, WM_NULL, 0, 0);
    ok(IsWindow(Window), "Settings closed when restored from maximized\n");
    if (!IsWindow(Window))
        return;
    Tiles = TileButtons(Window);
    ok(GridColumns(Window, Dpi) == Before && Tiles == min((LONG)Images.Count + 1, 2 * Before) - 1,
       "Restored to %ld columns, the grid has %ld wallpaper tiles instead of %ld\n", GridColumns(Window, Dpi), Tiles,
       min((LONG)Images.Count + 1, 2 * Before) - 1);
    if (Before == After)
        skip("Maximizing keeps %ld grid columns on this screen\n", Before);

    GetWindowRect(Window, &Frame);
    SetWindowPos(Window, NULL, 0, 0, DIP(800), Frame.bottom - Frame.top, SWP_NOMOVE | SWP_NOZORDER);
    Narrow = ContentSpace(Window, Dpi);
    ok(Button(Window, L"Picture", BS_OWNERDRAW, &Picture, NULL), "Missing Picture at narrow width\n");
    ok(Picture.left == DIP(248) + DIP(44) + DIP(20) + DIP(4) && Picture.top > DIP(300),
       "Narrow window did not move the controls below the preview (%ld,%ld)\n", Picture.left, Picture.top);
    SetWindowPos(Window, NULL, 0, 0, DIP(800), DIP(1100), SWP_NOMOVE | SWP_NOZORDER);
    GetWindowRect(Window, &Tall);
    if (Tall.bottom - Tall.top < DIP(1100))
    {
        skip("The screen has no room for a window without a scrollbar\n");
    }
    else
    {
        ok(ContentSpace(Window, Dpi) > Narrow, "The tall window did not hide the scrollbar\n");
        ok(Button(Window, L"Picture", BS_OWNERDRAW, &Tall, NULL), "Missing Picture in the tall window\n");
        ok(Tall.top == Picture.top, "Hiding the scrollbar moved the stacked controls from %ld to %ld\n", Picture.top, Tall.top);
    }
    SetWindowPos(Window, NULL, 0, 0, Frame.right - Frame.left, Frame.bottom - Frame.top, SWP_NOMOVE | SWP_NOZORDER);
    ok(Button(Window, L"Picture", BS_OWNERDRAW, &Picture, NULL), "Missing Picture after widening\n");
    ok(Picture.left > DIP(248 + 44 + 20 + 210) && Picture.top < DIP(250),
       "Widening did not return the controls beside the preview (%ld,%ld)\n", Picture.left, Picture.top);
}

static PCWSTR Awaited;
static BOOL Rebuilt;

static VOID CALLBACK
ControlCreated(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Text[64];

    if (Object == OBJID_WINDOW && InternalGetWindowText(Window, Text, _countof(Text)) &&
        !lstrcmpW(Text, Awaited))
    {
        Rebuilt = TRUE;
        PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
    }
}

static VOID
ClickAndRebuild(HWND Button, DWORD Process, PCWSTR Next)
{
    HWND Window = GetAncestor(Button, GA_ROOT);
    HWINEVENTHOOK Hook;
    MSG Message;

    Awaited = Next;
    Rebuilt = FALSE;
    Hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_CREATE, NULL, ControlCreated, Process, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "The Settings controls could not be watched\n");
    if (!Hook)
        return;
    SendMessageW(Button, BM_CLICK, 0, 0);
    while (!Rebuilt && GetMessageW(&Message, NULL, 0, 0))
        DispatchMessageW(&Message);
    UnhookWinEvent(Hook);
    SendMessageW(Window, WM_NULL, 0, 0);
}

static DWORD
LockScreenValue(VOID)
{
    DWORD Value = 1, Size = sizeof(Value);

    RegGetValueW(HKEY_CURRENT_USER, L"Software\\LiberNT\\Personalization", L"LockScreenUsesWallpaper", RRF_RT_REG_DWORD,
                 NULL, &Value, &Size);
    return Value;
}

static VOID
TestPanelAndGrid(VOID)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2], Text[64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    HWND Window, Check;
    RECT Client, Box, Picture, Slideshow, Fill, Span, Browse;
    LONG Space, Width, Left, Monitor, MonitorHeight, X, Y, ColumnWidth, ColumnLeft, ColumnTop, Row1, Row2, Row3;
    LONG CardTop, CardBottom, GridTop, Columns, TileWidth, Visible;
    UINT Dpi, i, Found;
    HDC Dc;

    SettingsPath(Path);
    wsprintfW(Command, L"\"%s\" ms-settings:personalization-background", Path);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        ok(0, "systemsettings.exe did not start: %lu\n", GetLastError());
        return;
    }
    WaitForInputIdle(Info.hProcess, INFINITE);
    Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
    ok(Window != NULL, "The Settings window is missing\n");
    if (!Window)
        goto Done;
    Dpi = GetDpiForWindow(Window);
    GetWindowRect(Window, &Box);
    SetWindowPos(Window, NULL, 0, 0, DIP(1080), Box.bottom - Box.top, SWP_NOMOVE | SWP_NOZORDER);
    GetClientRect(Window, &Client);
    Space = ContentSpace(Window, Dpi);
    Width = min(Space, DIP(1032));
    Left = DIP(248) + DIP(44) + (Space - Width) / 2;

    ok(Button(Window, L"Picture", BS_OWNERDRAW, &Picture, NULL), "The 'Show as' Picture segment is missing\n");
    ok(Button(Window, L"Fill", BS_OWNERDRAW, &Fill, NULL), "The Fit Fill segment is missing\n");
    ok(Button(Window, L"Browse photos", BS_OWNERDRAW, &Browse, NULL), "The Browse photos button is missing\n");
    ok(Button(Window, L"Use on the lock screen too", BS_CHECKBOX, &Box, &Check), "The lock screen checkbox is missing\n");
    ok(Button(Window, L"Solid color", BS_OWNERDRAW, NULL, NULL), "The 'Show as' Solid color segment is missing\n");
    ok(Button(Window, L"Slideshow", BS_OWNERDRAW, &Slideshow, NULL), "The 'Show as' Slideshow segment is missing\n");
    ok(Button(Window, L"Span", BS_OWNERDRAW, &Span, NULL), "The Fit segments have no Span\n");
    if (!Check)
        goto Done;

    X = Left + DIP(20);
    ColumnWidth = max(Slideshow.right - Picture.left, Span.right - Fill.left) + DIP(8);
    ColumnLeft = Left + Width - DIP(20) - max(Box.right - Browse.left, ColumnWidth);
    Monitor = ColumnLeft - DIP(24) - X;
    ok(Monitor >= DIP(210) && Monitor < DIP(418) && Picture.left == ColumnLeft + DIP(4),
       "Expected the controls beside a %ld pixel preview at x=%ld, got x=%ld\n", Monitor, ColumnLeft + DIP(4), Picture.left);
    ok(Span.right + DIP(4) <= Left + Width - DIP(20) && Box.right <= Left + Width - DIP(20),
       "The Fit choices or lock screen checkbox exceed the panel (%ld, %ld)\n", Span.right, Box.right);
    MonitorHeight = (Monitor - 2 * DIP(9)) * 9 / 16 + 2 * DIP(9);
    CardTop = DIP(112);
    ColumnTop = CardTop + DIP(20);
    Row1 = ColumnTop + DIP(47) + DIP(12);
    Row2 = Row1 + DIP(62) + DIP(12);
    Row3 = Row2 + DIP(62) + DIP(16);
    CheckBox(L"The Picture segment", &Picture, ColumnLeft + DIP(4), Row1 + DIP(24) + DIP(4), -1, Row1 + DIP(62) - DIP(4));
    CheckBox(L"The Fill segment", &Fill, ColumnLeft + DIP(4), Row2 + DIP(24) + DIP(4), -1, Row2 + DIP(62) - DIP(4));
    CheckBox(L"The Browse photos button", &Browse, ColumnLeft, Row3, -1, Row3 + DIP(37));
    CheckBox(L"The lock screen checkbox", &Box, Browse.right + DIP(16), Row3 + DIP(37) / 2 - DIP(10), -1, Row3 + DIP(37) / 2 + DIP(10));
    CardBottom = Row3 + DIP(37) + DIP(20);
    Y = CardTop + (CardBottom - CardTop - MonitorHeight) / 2;

    ok((SendMessageW(Check, BM_GETCHECK, 0, 0) == BST_CHECKED) == (LockScreenValue() != 0),
       "The lock screen checkbox does not show the stored choice %lu\n", LockScreenValue());
    ClickAndRebuild(Check, Info.dwProcessId, L"Use on the lock screen too");
    ok(LockScreenValue() == 0, "Unchecking the lock screen checkbox stored %lu\n", LockScreenValue());
    ok(Button(Window, L"Use on the lock screen too", BS_CHECKBOX, NULL, &Check) && SendMessageW(Check, BM_GETCHECK, 0, 0) == BST_UNCHECKED,
       "The lock screen checkbox is still checked\n");
    ClickAndRebuild(Check, Info.dwProcessId, L"Use on the lock screen too");
    ok(LockScreenValue() == 1, "Checking the lock screen checkbox stored %lu\n", LockScreenValue());

    GridTop = CardBottom + DIP(24) + DIP(21) + DIP(12);
    Columns = max(1, (Width + DIP(12)) / (DIP(162) + DIP(12)));
    TileWidth = (Width - DIP(12) * (Columns - 1)) / Columns;
    Visible = min((LONG)Images.Count + 1, 2 * Columns) - 1;
    ok(Button(Window, L"Add photo", BS_OWNERDRAW, &Box, NULL), "The Add photo tile is missing\n");
    CheckBox(L"The Add photo tile", &Box, Left, GridTop, Left + TileWidth, GridTop + DIP(CELL));
    for (i = 0, Found = 0; i < Images.Count; i++)
    {
        LONG Cell = (LONG)i + 1, CellLeft = Left + (Cell % Columns) * (TileWidth + DIP(12));
        LONG CellTop = GridTop + (Cell / Columns) * DIP(CELL + 14);
        WCHAR What[MAX_PATH + 16];

        if (!Button(Window, Images.Name[i], BS_OWNERDRAW, &Box, NULL))
            continue;
        Found++;
        wsprintfW(What, L"Tile '%s'", Images.Name[i]);
        CheckBox(What, &Box, CellLeft, CellTop, CellLeft + TileWidth, CellTop + DIP(CELL));
    }
    ok((LONG)Found == Visible, "%u wallpaper tiles are shown before 'Show all' instead of %ld (two rows of %ld)\n", Found,
       Visible, Columns);
    wsprintfW(Text, L"Show all %u", Images.Count);
    if ((LONG)Images.Count + 1 > 2 * Columns)
    {
        HWND Link;

        ok(Button(Window, Text, BS_OWNERDRAW, &Box, &Link), "The '%ls' link is missing\n", Text);
        if (Link)
        {
            ok(Box.right == Left + Width && Box.top == CardBottom + DIP(24) && Box.bottom == CardBottom + DIP(24 + 21),
               "The '%ls' link is (%ld,%ld)-(%ld,%ld), not right aligned on the heading line\n", Text, Box.left, Box.top,
               Box.right, Box.bottom);
            ClickAndRebuild(Link, Info.dwProcessId, L"Show less");
            for (i = 0, Found = 0; i < Images.Count; i++)
                Found += Button(Window, Images.Name[i], BS_OWNERDRAW, NULL, NULL);
            ok(Found == Images.Count, "'%ls' shows %u of the %u wallpapers\n", Text, Found, Images.Count);
            ok(Button(Window, L"Show less", BS_OWNERDRAW, NULL, &Link), "The link does not read 'Show less' once expanded\n");
            if (Link)
                ClickAndRebuild(Link, Info.dwProcessId, Text);
        }
    }

    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    Dc = GetDC(Window);
    ok(GetPixel(Dc, X + DIP(5), Y + DIP(30)) == RGB(0x0E, 0x0D, 0x0C), "The preview has no left bezel\n");
    ok(GetPixel(Dc, X + Monitor - DIP(5), Y + DIP(30)) == RGB(0x0E, 0x0D, 0x0C), "The preview has no right bezel\n");
    X += Monitor / 2;
    Y += MonitorHeight;
    ok(GetPixel(Dc, X, Y - DIP(5)) == RGB(0x0E, 0x0D, 0x0C), "The preview has no bottom bezel\n");
    if (Y + DIP(19) < Client.bottom)
    {
        COLORREF Card = GetPixel(Dc, X - DIP(64), Y + DIP(8));

        ok(Card != CLR_INVALID && GetPixel(Dc, X, Y + DIP(8)) == Card && GetPixel(Dc, X, Y + DIP(19)) == Card,
           "The monitor stand is still visible below the preview\n");
    }
    ReleaseDC(Window, Dc);
    TestResize(Window, Dpi);
Done:
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    WaitForSingleObject(Info.hProcess, INFINITE);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

START_TEST(BackgroundGallery)
{
    WCHAR Windows[MAX_PATH], Folder[MAX_PATH], Saved[MAX_PATH], Style[16], Tile[16];

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    GetWindowsDirectoryW(Windows, _countof(Windows));
    wsprintfW(Folder, L"%s\\Web\\Wallpaper", Windows);
    CollectImages(Folder, 2);
    NameImages();
    if (Images.Count < 2)
    {
        skip("%u wallpapers in %ls\n", Images.Count, Folder);
        return;
    }
    CurrentWallpaper(Saved);
    ReadStyle(Style, Tile);
    RegSetKeyValueW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"WallpaperStyle", REG_SZ, L"10", sizeof(L"10"));
    RegSetKeyValueW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"TileWallpaper", REG_SZ, L"0", sizeof(L"0"));
    ok(SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Images.Path[0], SPIF_UPDATEINIFILE | SPIF_SENDCHANGE),
       "Setting the wallpaper to '%ls' failed: %lu\n", Images.Path[0], GetLastError());
    TestChoices(Folder);
    TestPanelAndGrid();
    if (Style[0])
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"WallpaperStyle", REG_SZ, Style,
                        (lstrlenW(Style) + 1) * sizeof(WCHAR));
    if (Tile[0])
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"TileWallpaper", REG_SZ, Tile,
                        (lstrlenW(Tile) + 1) * sizeof(WCHAR));
    SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Saved, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    CoUninitialize();
}
