/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a folder window follows the Earzu Files structure
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <libernt/lnttheme.h>
#include <libernt/colorscheme.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <strsafe.h>
#include "../include/waitlimit.h"

#define IDC_CABINET_NAVBAR 103
#define IDC_CABINET_COMMANDS 107
#define IDC_CABINET_STATUS 108
#define IDC_CABINET_DETAILSBAR 110
#define IDC_CABINET_VIEWBAR 111
#define IDC_COMMAND_CUT 0x406
#define IDC_COMMAND_COPY 0x407
#define IDC_COMMAND_RENAME 0x409
#define IDC_COMMAND_DELETE 0x40A
#define WM_CABINET_STATUS (WM_APP + 1)

typedef HRESULT(WINAPI *PFN_APPLY)(PCWSTR);
typedef HRESULT(WINAPI *PFN_CLEAR)(VOID);
typedef HRESULT(WINAPI *PFN_VISUAL_STYLE)(PCWSTR, PCWSTR, PCWSTR, UINT);
typedef HRESULT(WINAPI *PFN_ATTRIBUTE)(HWND, DWORD, PVOID, DWORD);

static HWND ShownRoot;

static VOID CALLBACK
HeaderShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[32];
    HWND Root;

    UNREFERENCED_PARAMETER(Hook);
    UNREFERENCED_PARAMETER(Event);
    UNREFERENCED_PARAMETER(Child);
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(Time);
    if (ShownRoot || Object != OBJID_WINDOW || !GetClassNameW(Window, Class, _countof(Class)) ||
        lstrcmpiW(Class, L"SysHeader32"))
        return;
    Root = GetAncestor(Window, GA_ROOT);
    if (!Root || !GetClassNameW(Root, Class, _countof(Class)) || lstrcmpW(Class, L"CabinetWClass"))
        return;
    ShownRoot = Root;
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static HWND TitledRoot;
static WCHAR ExpectedTitle[MAX_PATH];

static BOOL
ExpectTitle(PCWSTR Target)
{
    PIDLIST_ABSOLUTE Pidl = NULL;
    PWSTR Name = NULL;
    BOOL Found = FALSE;

    TitledRoot = NULL;
    ExpectedTitle[0] = 0;
    if (SUCCEEDED(SHParseDisplayName(Target, NULL, &Pidl, 0, NULL)) &&
        SUCCEEDED(SHGetNameFromIDList(Pidl, SIGDN_NORMALDISPLAY, &Name)))
    {
        lstrcpynW(ExpectedTitle, Name, _countof(ExpectedTitle));
        Found = ExpectedTitle[0] != 0;
    }
    CoTaskMemFree(Name);
    CoTaskMemFree(Pidl);
    return Found;
}

static VOID CALLBACK
TitleChanged(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[32], Title[MAX_PATH];
    INT Length = lstrlenW(ExpectedTitle);

    UNREFERENCED_PARAMETER(Hook);
    UNREFERENCED_PARAMETER(Event);
    UNREFERENCED_PARAMETER(Child);
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(Time);
    if (TitledRoot || Object != OBJID_WINDOW || !Length || !GetClassNameW(Window, Class, _countof(Class)) ||
        lstrcmpW(Class, L"CabinetWClass") || !GetWindowTextW(Window, Title, _countof(Title)) ||
        CompareStringW(LOCALE_INVARIANT, 0, Title, min(Length, lstrlenW(Title)), ExpectedTitle, Length) != CSTR_EQUAL)
        return;
    TitledRoot = Window;
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static BOOL
ChildBox(HWND Root, HWND Child, RECT *Box)
{
    if (!Child || !IsWindowVisible(Child))
    {
        SetRectEmpty(Box);
        return FALSE;
    }
    GetWindowRect(Child, Box);
    MapWindowPoints(NULL, Root, (POINT *)Box, 2);
    return TRUE;
}

static VOID
DwmFlushPainted(VOID)
{
    typedef HRESULT(WINAPI * PFN_FLUSH)(VOID);
    PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");

    ok(pFlush && pFlush() == S_OK, "The painted frame could not be flushed\n");
}

static HWND
FindClass(HWND Root, PCWSTR Class)
{
    HWND Child = NULL;

    while ((Child = FindWindowExW(Root, Child, Class, NULL)) != NULL)
    {
        if (IsWindowVisible(Child))
            return Child;
    }
    return NULL;
}

static VOID
CheckBox(PCSTR Name, HWND Root, HWND Child, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    RECT Box;

    ok(ChildBox(Root, Child, &Box), "The %s is missing or hidden\n", Name);
    ok((Left < 0 || Box.left == Left) && (Top < 0 || Box.top == Top) && (Right < 0 || Box.right == Right) &&
           (Bottom < 0 || Box.bottom == Bottom),
       "The %s spans %ld,%ld-%ld,%ld instead of %ld,%ld-%ld,%ld (-1 = any)\n", Name, Box.left, Box.top, Box.right,
       Box.bottom, Left, Top, Right, Bottom);
}

START_TEST(FilesChrome)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    PFN_ATTRIBUTE pGet = (PFN_ATTRIBUTE)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmGetWindowAttribute");
    WCHAR Previous[MAX_PATH] = L"", Temp[MAX_PATH], Folder[MAX_PATH];
    DWORD Size = sizeof(Previous);
    HWINEVENTHOOK Hook, Focus = NULL;
    HWND Window = NULL, Search, Address;
    RECT Client, Box, Buttons, Frame;
    POINT Origin;
    MSG Message;

    if (!pApply || !pClear || !pGet)
    {
        skip("The theme engine or DWM is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    GetTempPathW(_countof(Temp), Temp);
    wsprintfW(Folder, L"%slntfiles", Temp);
    CreateDirectoryW(Folder, NULL);
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, HeaderShown, 0, 0, WINEVENT_OUTOFCONTEXT);
    Focus = SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, NULL, TitleChanged, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL && Focus != NULL, "The folder window could not be watched\n");
    if (!Hook || !Focus)
        goto Done;
    ShownRoot = NULL;
    ok(ExpectTitle(Folder), "The window title for %ls is unknown\n", Folder);
    ShellExecuteW(NULL, L"open", L"explorer.exe", Folder, NULL, SW_SHOWNORMAL);
    while (!TitledRoot && GetMessageW(&Message, NULL, 0, 0))
        DispatchMessageW(&Message);
    if (TitledRoot)
        SendMessageW(TitledRoot, WM_NULL, 0, 0);
    Window = TitledRoot;
    ok(Window != NULL, "The folder window did not open\n");
    if (!Window)
        goto Done;
    SetWindowPos(Window, NULL, 8, 8, 784, 436, SWP_NOZORDER | SWP_NOACTIVATE);
    GetClientRect(Window, &Client);
    SetWindowPos(Window, NULL, 0, 0, 784 + 784 - Client.right, 436 + 436 - Client.bottom,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    GetClientRect(Window, &Client);
    GetWindowRect(Window, &Frame);
    Origin.x = Origin.y = 0;
    ClientToScreen(Window, &Origin);
    ok(Client.right == 784 && Client.bottom == 436, "The Earzu folder window's client is %ldx%ld instead of 784x436\n",
       Client.right, Client.bottom);
    ok(!FindClass(Window, L"LiberNTExplorerTabBand"), "A window with one tab shows a tab strip\n");
    CheckBox("navigation pane", Window, FindClass(Window, L"ReactOS Namespace Tree Control"), 8, 48, 240,
             Client.bottom - 8);
    CheckBox("navigation buttons", Window, GetDlgItem(Window, IDC_CABINET_NAVBAR), 260, 8, -1, 40);
    Search = FindClass(Window, L"LiberNTExplorerSearchBox");
    Address = FindClass(Window, L"LiberNTExplorerAddressBand");
    CheckBox("search pill", Window, Search, Client.right - 140 - 2 - 190, 8, Client.right - 140 - 2, 40);
    CheckBox("address pill", Window, Address, 404, 8, Client.right - 140 - 2 - 190 - 2 - 8, 40);
    CheckBox("command bar", Window, GetDlgItem(Window, IDC_CABINET_COMMANDS), 260, 54, -1, 86);
    CheckBox("details pane toggle", Window, GetDlgItem(Window, IDC_CABINET_DETAILSBAR), Client.right - 12 - 32, 54,
             Client.right - 12, 86);
    CheckBox("status bar", Window, GetDlgItem(Window, IDC_CABINET_STATUS), 248, Client.bottom - 32, Client.right,
             Client.bottom);
    CheckBox("folder view", Window, FindClass(Window, L"ExplorerBrowserControl"), 248, 92, Client.right,
             Client.bottom - 32);
    ChildBox(Window, GetDlgItem(Window, IDC_CABINET_VIEWBAR), &Box);
    ok(Box.right == Client.right - 8 && (Box.top + Box.bottom) == 2 * (Client.bottom - 16),
       "The view toggles span %ld,%ld-%ld,%ld instead of ending 8 from the right in the middle of the status bar\n",
       Box.left, Box.top, Box.right, Box.bottom);
    ok(pGet(Window, DWMWA_CAPTION_BUTTON_BOUNDS, &Buttons, sizeof(Buttons)) == S_OK, "The caption bounds are unknown\n");
    OffsetRect(&Buttons, Frame.left - Origin.x, Frame.top - Origin.y);
    ok(Buttons.top == 8 && Buttons.bottom == 40 && Buttons.right == Client.right - 8 &&
           Buttons.right - Buttons.left == 3 * 40 + 2 * 2,
       "The caption buttons span %ld,%ld-%ld,%ld instead of three 40x32 buttons from 8 to 40 ending 8 from the edge\n",
       Buttons.left, Buttons.top, Buttons.right, Buttons.bottom);

Done:
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    if (Hook)
        UnhookWinEvent(Hook);
    if (Focus)
        UnhookWinEvent(Focus);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
    RemoveDirectoryW(Folder);
}

START_TEST(FilesDefaultChrome)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WCHAR Previous[MAX_PATH] = L"", Temp[MAX_PATH], Folder[MAX_PATH];
    DWORD Size = sizeof(Previous);
    HWINEVENTHOOK Hook, Focus = NULL;
    HWND Window = NULL, Tree;
    RECT Box;
    MSG Message;

    if (!pApply || !pClear || !IsThemeActive())
    {
        skip("The theme engine or a visual style is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    GetTempPathW(_countof(Temp), Temp);
    wsprintfW(Folder, L"%slntdefault", Temp);
    CreateDirectoryW(Folder, NULL);
    ok(pClear() == S_OK, "The theme selection could not be cleared\n");
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, HeaderShown, 0, 0, WINEVENT_OUTOFCONTEXT);
    Focus = SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, NULL, TitleChanged, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL && Focus != NULL, "The folder window could not be watched\n");
    if (!Hook || !Focus)
        goto Done;
    ShownRoot = NULL;
    TitledRoot = NULL;
    ok(ExpectTitle(Folder), "The window title for %ls is unknown\n", Folder);
    ShellExecuteW(NULL, L"open", L"explorer.exe", Folder, NULL, SW_SHOWNORMAL);
    while (!TitledRoot && GetMessageW(&Message, NULL, 0, 0))
        DispatchMessageW(&Message);
    if (TitledRoot)
        SendMessageW(TitledRoot, WM_NULL, 0, 0);
    Window = TitledRoot;
    ok(Window != NULL, "The folder window did not open\n");
    if (!Window)
        goto Done;
    SetWindowPos(Window, NULL, 8, 8, 784, 436, SWP_NOZORDER | SWP_NOACTIVATE);
    ok(FindClass(Window, L"LiberNTExplorerTabBand") != NULL,
       "The default theme's folder window shows no tab strip above its address row\n");
    ok(ChildBox(Window, GetDlgItem(Window, IDC_CABINET_NAVBAR), &Box) && Box.top >= 40,
       "The default theme's navigation buttons start at %ld, inside the tab strip\n", Box.top);
    Tree = FindClass(Window, L"ReactOS Namespace Tree Control");
    ok(ChildBox(Window, Tree, &Box) && Box.top >= 40 + 48 + 48,
       "The default theme's navigation pane starts at %ld instead of below the command bar\n", Box.top);

Done:
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    if (Hook)
        UnhookWinEvent(Hook);
    if (Focus)
        UnhookWinEvent(Focus);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
    RemoveDirectoryW(Folder);
}

typedef struct _COLOR_MODE
{
    PCWSTR Key;
    PCWSTR Value;
    BOOL Present;
    DWORD Data;
} COLOR_MODE;

static COLOR_MODE ColorModes[] = {
    { REACTOS_PERSONALIZE_KEY, L"AppsUseLightTheme" },
    { REACTOS_PERSONALIZE_KEY, L"SystemUsesLightTheme" },
    { REACTOS_DWM_SETTINGS_KEY, REACTOS_DWM_COLOR_SCHEME },
};

static VOID
BroadcastColorMode(VOID)
{
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet", SMTO_ABORTIFHUNG, 10000,
                        NULL);
}

static BOOL
SaveColorMode(VOID)
{
    for (UINT i = 0; i < _countof(ColorModes); i++)
    {
        COLOR_MODE *Mode = &ColorModes[i];
        DWORD Size = sizeof(Mode->Data);
        LONG Error = RegGetValueW(HKEY_CURRENT_USER, Mode->Key, Mode->Value, RRF_RT_REG_DWORD, NULL, &Mode->Data, &Size);

        if (Error != ERROR_SUCCESS && Error != ERROR_FILE_NOT_FOUND && Error != ERROR_PATH_NOT_FOUND)
            return FALSE;
        Mode->Present = Error == ERROR_SUCCESS;
    }
    return TRUE;
}

static VOID
RestoreColorMode(VOID)
{
    for (UINT i = 0; i < _countof(ColorModes); i++)
    {
        COLOR_MODE *Mode = &ColorModes[i];
        LONG Error;

        if (Mode->Present)
            Error = DwmSettingsSetDword(Mode->Key, Mode->Value, Mode->Data);
        else
        {
            Error = RegDeleteKeyValueW(HKEY_CURRENT_USER, Mode->Key, Mode->Value);
            if (Error == ERROR_FILE_NOT_FOUND || Error == ERROR_PATH_NOT_FOUND)
                Error = ERROR_SUCCESS;
        }
        ok(Error == ERROR_SUCCESS, "Could not restore %ls, error %ld\n", Mode->Value, Error);
    }
    BroadcastColorMode();
}

static VOID
CheckPixel(PCSTR Name, HDC Dc, LONG X, LONG Y, INT Index, const COLORREF *Colors)
{
    const COLORREF Pixel = GetPixel(Dc, X, Y), Expected = Colors[Index];

    ok(Pixel == Expected, "The %s is %06lx at %ld,%ld instead of the system color %d, %06lx\n", Name, Pixel, X, Y, Index,
       Expected);
}

static HWND
WaitForClassicWindow(VOID)
{
    DWORD Start = GetTickCount();
    MSG Message;

    while (!TitledRoot)
    {
        DWORD Elapsed = GetTickCount() - Start;
        if (Elapsed >= 5000 || MsgWaitForMultipleObjectsEx(0, NULL, 5000 - Elapsed, QS_ALLINPUT, MWMO_INPUTAVAILABLE) != WAIT_OBJECT_0)
            break;
        if (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            if (Message.message == WM_QUIT)
            {
                PostQuitMessage((INT)Message.wParam);
                break;
            }
            DispatchMessageW(&Message);
        }
    }
    return TitledRoot;
}

START_TEST(FilesClassicChrome)
{
    typedef BOOL(WINAPI * PFN_GET_TABLE)(BOOL, INT, COLORREF *);
    PFN_GET_TABLE pGet = (PFN_GET_TABLE)GetProcAddress(GetModuleHandleW(L"user32.dll"), "UserGetSysColorTable");
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    PFN_VISUAL_STYLE pSetStyle =
        (PFN_VISUAL_STYLE)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"), MAKEINTRESOURCEA(65));
    static const PCWSTR Fields[] = { L"LiberNTExplorerAddressBand", L"LiberNTExplorerSearchBox" };
    WCHAR Previous[MAX_PATH] = L"", Temp[MAX_PATH], Folder[MAX_PATH], Style[MAX_PATH] = L"", Color[64], Scheme[64];
    DWORD Size = sizeof(Previous);
    COLORREF Colors[COLOR_MENUBAR + 1];
    HWINEVENTHOOK Hook = NULL;
    HWND Window = NULL;
    BOOL Styled = IsThemeActive();
    RECT Box;
    LONG Error;
    HRESULT Result;
    BOOL Ready;
    HDC Dc;

    if (!pApply || !pClear || !pSetStyle)
    {
        skip("The theme engine is not available\n");
        goto Exit;
    }
    if (Styled && FAILED(GetCurrentThemeName(Style, _countof(Style), Color, _countof(Color), Scheme, _countof(Scheme))))
    {
        skip("The visual style is unknown\n");
        goto Exit;
    }
    Error = RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size);
    if ((Error != ERROR_SUCCESS && Error != ERROR_FILE_NOT_FOUND && Error != ERROR_PATH_NOT_FOUND) || !SaveColorMode())
    {
        skip("Cannot save the current theme and color settings\n");
        goto Exit;
    }
    Size = GetTempPathW(_countof(Temp), Temp);
    if (!Size || Size >= _countof(Temp) ||
        FAILED(StringCchPrintfW(Folder, _countof(Folder), L"%slntclassic-%lu", Temp, GetCurrentProcessId())) ||
        !CreateDirectoryW(Folder, NULL))
    {
        ok(FALSE, "Cannot create the test directory\n");
        goto Exit;
    }
    Result = pClear();
    ok(Result == S_OK, "The theme selection could not be cleared\n");
    if (Result != S_OK)
        goto Done;
    Error = DwmSettingsWriteColorScheme(DWM_COLOR_SCHEME_LIGHT);
    ok(Error == ERROR_SUCCESS, "Light mode could not be set, error %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        goto Done;
    BroadcastColorMode();
    Result = pSetStyle(NULL, NULL, NULL, 0);
    ok(Result == S_OK, "The visual style could not be turned off\n");
    if (Result != S_OK)
        goto Done;

    Ready = pGet && pGet(FALSE, _countof(Colors), Colors);
    ok(Ready, "Cannot read the live system color table\n");
    if (!Ready)
        goto Done;
    for (INT Index = COLOR_SCROLLBAR; Index <= COLOR_MENUBAR; Index++)
    {
        COLORREF Read = GetSysColor(Index);
        COLORREF Expected = Colors[Index];

        ok(Read == Expected, "This process reads color %d as %06lx instead of %06lx\n", Index, Read, Expected);
    }
    Hook = SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, NULL, TitleChanged, 0, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "The folder window could not be watched\n");
    if (!Hook)
        goto Done;
    Ready = ExpectTitle(Folder);
    ok(Ready, "The window title for %ls is unknown\n", Folder);
    if (!Ready)
        goto Done;
    if ((INT_PTR)ShellExecuteW(NULL, L"open", L"explorer.exe", Folder, NULL, SW_SHOWNORMAL) <= 32)
    {
        ok(FALSE, "Explorer could not be launched\n");
        goto Done;
    }
    Window = WaitForClassicWindow();
    ok(Window != NULL, "The folder window did not open\n");
    if (!Window)
        goto Done;
    SendMessageW(Window, WM_NULL, 0, 0);
    SetWindowPos(Window, HWND_TOPMOST, 8, 8, 784, 436, SWP_NOACTIVATE);
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    DwmFlushPainted();

    Dc = GetDC(Window);
    ok(ChildBox(Window, GetDlgItem(Window, IDC_CABINET_NAVBAR), &Box), "The navigation buttons are missing\n");
    CheckPixel("address row", Dc, 1, (Box.top + Box.bottom) / 2, COLOR_BTNFACE, Colors);
    ok(ChildBox(Window, GetDlgItem(Window, IDC_CABINET_COMMANDS), &Box), "The command bar is missing\n");
    CheckPixel("command row", Dc, 1, (Box.top + Box.bottom) / 2, COLOR_BTNFACE, Colors);
    ReleaseDC(Window, Dc);
    for (UINT i = 0; i < _countof(Fields); i++)
    {
        HWND Field = FindClass(Window, Fields[i]);

        ok(Field != NULL, "The %ls is missing\n", Fields[i]);
        if (!Field)
            continue;
        GetClientRect(Field, &Box);
        Dc = GetDC(Field);
        CheckPixel("field's corner", Dc, 0, 0, COLOR_BTNSHADOW, Colors);
        CheckPixel("field's left edge", Dc, 0, Box.bottom / 2, COLOR_BTNSHADOW, Colors);
        CheckPixel("field's inner left edge", Dc, 1, Box.bottom / 2, COLOR_3DDKSHADOW, Colors);
        CheckPixel("field's right edge", Dc, Box.right - 1, Box.bottom / 2, COLOR_BTNHIGHLIGHT, Colors);
        CheckPixel("field", Dc, 3, 3, COLOR_WINDOW, Colors);
        ReleaseDC(Field, Dc);
    }

Done:
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    if (Hook)
        UnhookWinEvent(Hook);
    if (Styled)
        ok(pSetStyle(Style, Color, Scheme, 0) == S_OK, "The visual style could not be restored\n");
    if (Previous[0])
        ok(pApply(Previous) == S_OK, "The previous theme could not be restored\n");
    RestoreColorMode();
    RemoveDirectoryW(Folder);

Exit:
    if (Engine)
        FreeLibrary(Engine);
}

START_TEST(FilesNavigationScroll)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    HDC Screen = GetDC(NULL);
    WCHAR Name[32], Previous[MAX_PATH] = L"", Root[MAX_PATH];
    WINDOWPLACEMENT Saved, Placement = { sizeof(Placement) };
    DWORD Size = sizeof(Saved), PreviousSize = sizeof(Previous);
    BOOL HadSaved;
    HWINEVENTHOOK Hook = NULL, Focus = NULL;
    HWND Window = NULL, Host, Tree;
    MSG Message;

    wsprintfW(Name, L"Placement%u", (UINT)GetDeviceCaps(Screen, LOGPIXELSX));
    ReleaseDC(NULL, Screen);
    if (!pApply || !pClear)
    {
        skip("The theme engine is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous,
                     &PreviousSize) != ERROR_SUCCESS)
        Previous[0] = 0;
    HadSaved = RegGetValueW(HKEY_CURRENT_USER, L"Software\\LiberNT\\Explorer", Name, RRF_RT_REG_BINARY, NULL, &Saved,
                            &Size) == ERROR_SUCCESS && Size == sizeof(Saved);
    Placement.showCmd = SW_SHOWNORMAL;
    SetRect(&Placement.rcNormalPosition, 0, 0, 800, 452);
    RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\LiberNT\\Explorer", Name, REG_BINARY, &Placement,
                    sizeof(Placement));
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    GetWindowsDirectoryW(Root, _countof(Root));
    Root[3] = 0;
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, HeaderShown, 0, 0, WINEVENT_OUTOFCONTEXT);
    Focus = SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, NULL, TitleChanged, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL && Focus != NULL, "The folder window could not be watched\n");
    if (!Hook || !Focus)
        goto Done;
    ShownRoot = NULL;
    ok(ExpectTitle(Root), "The window title for %ls is unknown\n", Root);
    ShellExecuteW(NULL, L"open", L"explorer.exe", Root, NULL, SW_SHOWNORMAL);
    while (!TitledRoot && GetMessageW(&Message, NULL, 0, 0))
        DispatchMessageW(&Message);
    if (TitledRoot)
        SendMessageW(TitledRoot, WM_NULL, 0, 0);
    Window = TitledRoot;
    ok(Window != NULL, "The %ls window did not open\n", Root);
    if (!Window)
        goto Done;
    Host = FindClass(Window, L"ReactOS Namespace Tree Control");
    Tree = Host ? FindWindowExW(Host, NULL, WC_TREEVIEWW, NULL) : NULL;
    ok(Tree != NULL, "The navigation list is missing\n");
    if (!Tree)
        goto Done;
    ok(SendMessageW(Tree, TVM_GETNEXTITEM, TVGN_CARET, 0) != 0, "The navigation selects nothing for %ls\n", Root);
    ok(SendMessageW(Tree, TVM_GETNEXTITEM, TVGN_FIRSTVISIBLE, 0) == SendMessageW(Tree, TVM_GETNEXTITEM, TVGN_ROOT, 0) &&
           GetScrollPos(Tree, SB_VERT) == 0,
       "The navigation opens scrolled to %d to show the selected drive instead of at the top\n",
       GetScrollPos(Tree, SB_VERT));

Done:
    if (Window)
        SendMessageW(Window, WM_CLOSE, 0, 0);
    if (Hook)
        UnhookWinEvent(Hook);
    if (Focus)
        UnhookWinEvent(Focus);
    if (HadSaved)
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\LiberNT\\Explorer", Name, REG_BINARY, &Saved, sizeof(Saved));
    else
        RegDeleteKeyValueW(HKEY_CURRENT_USER, L"Software\\LiberNT\\Explorer", Name);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}

START_TEST(FilesFirstOpen)
{
    HDC Screen = GetDC(NULL);
    WCHAR Name[32], Folder[MAX_PATH];
    WINDOWPLACEMENT Saved;
    DWORD Size = sizeof(Saved);
    BOOL HadSaved;
    HWINEVENTHOOK Hook, Focus = NULL;
    HWND Window = NULL, Status;
    RECT Box, Work, StatusBox;
    MSG Message;

    wsprintfW(Name, L"Placement%u", (UINT)GetDeviceCaps(Screen, LOGPIXELSX));
    ReleaseDC(NULL, Screen);
    HadSaved = RegGetValueW(HKEY_CURRENT_USER, L"Software\\LiberNT\\Explorer", Name, RRF_RT_REG_BINARY, NULL, &Saved,
                            &Size) == ERROR_SUCCESS && Size == sizeof(Saved);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, L"Software\\LiberNT\\Explorer", Name);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);
    GetTempPathW(_countof(Folder), Folder);
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, HeaderShown, 0, 0, WINEVENT_OUTOFCONTEXT);
    Focus = SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, NULL, TitleChanged, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL && Focus != NULL, "The folder window could not be watched\n");
    if (!Hook || !Focus)
        goto Done;
    ShownRoot = NULL;
    ok(ExpectTitle(Folder), "The window title for %ls is unknown\n", Folder);
    ShellExecuteW(NULL, L"open", L"explorer.exe", Folder, NULL, SW_SHOWNORMAL);
    while (!TitledRoot && GetMessageW(&Message, NULL, 0, 0))
        DispatchMessageW(&Message);
    if (TitledRoot)
        SendMessageW(TitledRoot, WM_NULL, 0, 0);
    Window = TitledRoot;
    ok(Window != NULL, "The folder window did not open\n");
    if (!Window)
        goto Done;
    GetWindowRect(Window, &Box);
    ok(Box.left >= Work.left && Box.top >= Work.top && Box.right <= Work.right && Box.bottom <= Work.bottom,
       "The first folder window spans %ld,%ld-%ld,%ld outside the work area %ld,%ld-%ld,%ld\n", Box.left, Box.top,
       Box.right, Box.bottom, Work.left, Work.top, Work.right, Work.bottom);
    Status = GetDlgItem(Window, IDC_CABINET_STATUS);
    ok(Status && IsWindowVisible(Status), "The first folder window has no status bar\n");
    if (Status)
    {
        GetWindowRect(Status, &StatusBox);
        ok(StatusBox.bottom <= Work.bottom && StatusBox.right <= Work.right,
           "The status bar ends at %ld,%ld, under the dock or past the screen (work area %ld,%ld)\n", StatusBox.right,
           StatusBox.bottom, Work.right, Work.bottom);
    }

Done:
    if (Window)
        SendMessageW(Window, WM_CLOSE, 0, 0);
    if (Hook)
        UnhookWinEvent(Hook);
    if (Focus)
        UnhookWinEvent(Focus);
    if (HadSaved)
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\LiberNT\\Explorer", Name, REG_BINARY, &Saved, sizeof(Saved));
}

static LONG
RowInk(HDC Dc, LONG Top, LONG Bottom, LONG Left, LONG Right)
{
    LONG Ink = 0;

    for (LONG Y = Top; Y < Bottom; Y++)
    {
        for (LONG X = Left; X < Right; X++)
            Ink += (GetPixel(Dc, X, Y) & 0xFFFFFF) != 0;
    }
    return Ink;
}

static VOID
CheckNavigationIcon(HDC Dc, PCSTR Name, LONG Top)
{
    const COLORREF Back = GetPixel(Dc, 4, Top + 2);
    LONG Left = 40, Right = -1;

    for (LONG Y = Top; Y < Top + 34; Y++)
    {
        for (LONG X = 4; X < 40; X++)
        {
            if (GetPixel(Dc, X, Y) != Back)
            {
                Left = min(Left, X);
                Right = max(Right, X);
            }
        }
    }
    ok(Right - Left + 1 > 16 && Left >= 10 && Right < 30,
       "The %s icon spans x %ld..%ld instead of a 20 pixel icon at 10\n", Name, Left, Right);
}

static LONG
NavInkDistance(COLORREF A, COLORREF B)
{
    return labs((LONG)GetRValue(A) - GetRValue(B)) + labs((LONG)GetGValue(A) - GetGValue(B)) +
           labs((LONG)GetBValue(A) - GetBValue(B));
}

static BOOL
RemoteItemRect(HWND Tree, HTREEITEM Item, RECT *Rect)
{
    DWORD Process = 0;
    HANDLE Handle;
    RECT *Remote;
    SIZE_T Done = 0;
    BOOL Found = FALSE;

    if (!Item || !GetWindowThreadProcessId(Tree, &Process))
        return FALSE;
    Handle = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE, FALSE, Process);
    if (!Handle)
        return FALSE;
    Remote = VirtualAllocEx(Handle, NULL, sizeof(*Rect), MEM_COMMIT, PAGE_READWRITE);
    if (Remote)
    {
        *(HTREEITEM *)Rect = Item;
        Found = WriteProcessMemory(Handle, Remote, Rect, sizeof(*Rect), &Done) && Done == sizeof(*Rect) &&
                SendMessageW(Tree, TVM_GETITEMRECT, FALSE, (LPARAM)Remote) &&
                ReadProcessMemory(Handle, Remote, Rect, sizeof(*Rect), &Done) && Done == sizeof(*Rect);
        VirtualFreeEx(Handle, Remote, 0, MEM_RELEASE);
    }
    CloseHandle(Handle);
    return Found;
}

static VOID
CheckFilesNavSelection(PFN_APPLY pApply, PCWSTR Theme, BOOL Highlight)
{
    typedef HRESULT(WINAPI * PFN_COLORS)(PLNT_SHELL_COLORS);
    PFN_COLORS pColors = (PFN_COLORS)GetProcAddress(GetModuleHandleW(L"lnttheme.dll"), "LntThemeGetShellColors");
    WCHAR Documents[MAX_PATH];
    LNT_SHELL_COLORS Colors;
    HWINEVENTHOOK Focus;
    HWND Window, Host, Tree;
    MSG Message;

    ZeroMemory(&Colors, sizeof(Colors));
    ok(pApply(Theme) == S_OK, "The global theme '%ls' could not be applied\n", Theme);
    ok(pColors && pColors(&Colors) == S_OK, "The shell colours of '%ls' could not be read\n", Theme);
    SHGetFolderPathW(NULL, CSIDL_PERSONAL | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, Documents);
    Focus = SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, NULL, TitleChanged, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Focus != NULL && ExpectTitle(Documents), "The folder window could not be watched\n");
    if (!Focus)
        return;
    ShellExecuteW(NULL, L"open", L"explorer.exe", Documents, NULL, SW_SHOWNORMAL);
    while (!TitledRoot && GetMessageW(&Message, NULL, 0, 0))
        DispatchMessageW(&Message);
    UnhookWinEvent(Focus);
    Window = TitledRoot;
    if (Window)
        SendMessageW(Window, WM_NULL, 0, 0);
    ok(Window != NULL, "Under %ls the Documents window did not open\n", Theme);
    if (!Window)
        return;
    SetWindowPos(Window, HWND_TOPMOST, 8, 8, 800, 700, SWP_NOACTIVATE);
    Host = FindClass(Window, L"ReactOS Namespace Tree Control");
    Tree = Host ? FindWindowExW(Host, NULL, WC_TREEVIEWW, NULL) : NULL;
    ok(Tree != NULL, "Under %ls the navigation list is missing\n", Theme);
    if (Tree)
    {
        COLORREF Fill, Ink = CLR_INVALID;
        LONG X, Y, Far = -1;
        HDC Dc;

        RECT Row = { 0 };
        LONG Top = -1, Bottom = -1;

        RedrawWindow(Tree, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
        ok(RemoteItemRect(Tree, TreeView_GetSelection(Tree), &Row), "Under %ls no navigation row is selected\n", Theme);
        if (Row.bottom > Row.top)
        {
            Top = Row.top;
            Bottom = Row.bottom;
        }
        Dc = GetDC(Tree);
        Fill = CLR_INVALID;
        if (Top >= 0)
        {
            COLORREF Line[512];
            LONG Count = min(Row.right - Row.left, (LONG)_countof(Line)), Best = 0, Votes, I, J;

            for (I = 0; I < Count; I++)
                Line[I] = GetPixel(Dc, Row.left + I, (Top + Bottom) / 2);
            for (I = 0; I < Count; I++)
            {
                for (J = 0, Votes = 0; J < Count; J++)
                    Votes += Line[J] == Line[I];
                if (Votes > Best)
                {
                    Best = Votes;
                    Fill = Line[I];
                }
            }
        }
        for (Y = max(Top, 0L); Y < Bottom && Top >= 0; Y++)
        {
            for (X = 40; X < 180; X++)
            {
                COLORREF Pixel = GetPixel(Dc, X, Y);

                if (Pixel != CLR_INVALID && NavInkDistance(Pixel, Fill) > Far)
                {
                    Far = NavInkDistance(Pixel, Fill);
                    Ink = Pixel;
                }
            }
        }
        ReleaseDC(Tree, Dc);
        if (Highlight)
        {
            ok(Fill == Colors.Accent,
               "Under %ls the selected Documents row is 0x%06lx instead of the colour scheme's selection 0x%06lx\n", Theme,
               Fill, Colors.Accent);
            ok(NavInkDistance(Ink, Colors.AccentText) <= 48,
               "Under %ls the selected Documents label is drawn in 0x%06lx instead of the selection text 0x%06lx\n", Theme,
               Ink, Colors.AccentText);
        }
        else
        {
            ok(Fill != Colors.Accent,
               "Under %ls the selected Documents row is filled with the selection colour 0x%06lx instead of the design's "
               "plate\n", Theme, Fill);
        }
    }
    {
        HWND Search = NULL;
        RECT Box;
        HDC Dc;
        COLORREF Back;
        LONG Row, Edge = 0;

        while ((Search = FindWindowExW(Window, Search, NULL, NULL)) != NULL)
        {
            HWND Found = FindWindowExW(Search, NULL, L"LiberNTExplorerSearchBox", NULL);

            if (Found)
            {
                Search = Found;
                break;
            }
        }
        if (!Search)
            Search = FindWindowExW(Window, NULL, L"LiberNTExplorerSearchBox", NULL);
        ok(Search != NULL, "Under %ls the search box is missing\n", Theme);
        if (Search)
        {
            GetClientRect(Search, &Box);
            RedrawWindow(Search, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
            Dc = GetDC(Search);
            Back = GetPixel(Dc, 0, 0);
            for (Row = 0; Row < Box.bottom; Row++)
            {
                if (NavInkDistance(GetPixel(Dc, 0, Row), Back) > 24 || NavInkDistance(GetPixel(Dc, 1, Row), Back) > 24 ||
                    NavInkDistance(GetPixel(Dc, 2, Row), Back) > 24)
                    Edge++;
            }
            ReleaseDC(Search, Dc);
            if (Highlight)
                ok(Edge >= Box.bottom - 8,
                   "Under %ls the search box edge is straight for %ld of its %ld rows instead of the theme's line edit with "
                   "small corners\n", Theme, Edge, Box.bottom);
            else
                ok(Edge < Box.bottom * 3 / 4,
                   "Under %ls the search box edge is straight for %ld of its %ld rows instead of the design's pill\n", Theme,
                   Edge, Box.bottom);
        }
    }
    PostMessageW(Window, WM_CLOSE, 0, 0);
}

START_TEST(FilesNavSelection)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);

    if (!pApply || !pClear)
    {
        skip("The theme engine is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    CheckFilesNavSelection(pApply, L"org.kde.breeze.desktop", TRUE);
    CheckFilesNavSelection(pApply, L"org.kde.oxygen", TRUE);
    CheckFilesNavSelection(pApply, L"org.libernt.earzu", FALSE);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}

START_TEST(FilesNavigation)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WCHAR Previous[MAX_PATH] = L"", Documents[MAX_PATH], Root[4] = L"A:\\";
    DWORD Size = sizeof(Previous), Drives;
    HWINEVENTHOOK Hook, Focus = NULL;
    HWND Window = NULL, Host, Tree = NULL;
    MSG Message;
    UINT Expected = 1 + 6 + 1 + 2, Count;
    HDC Dc;
    COLORREF Bar;

    if (!pApply || !pClear)
    {
        skip("The theme engine is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    for (Drives = GetLogicalDrives(); Drives; Drives &= Drives - 1)
    {
        UINT Type;

        Root[0] = (WCHAR)(L'A' + __builtin_ctz(Drives));
        Type = GetDriveTypeW(Root);
        Expected += Type == DRIVE_FIXED || Type == DRIVE_REMOVABLE || Type == DRIVE_CDROM;
    }
    SHGetFolderPathW(NULL, CSIDL_PERSONAL | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, Documents);
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, HeaderShown, 0, 0, WINEVENT_OUTOFCONTEXT);
    Focus = SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, NULL, TitleChanged, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL && Focus != NULL, "The folder window could not be watched\n");
    if (!Hook || !Focus)
        goto Done;
    ShownRoot = NULL;
    ok(ExpectTitle(Documents), "The window title for %ls is unknown\n", Documents);
    ShellExecuteW(NULL, L"open", L"explorer.exe", Documents, NULL, SW_SHOWNORMAL);
    while (!TitledRoot && GetMessageW(&Message, NULL, 0, 0))
        DispatchMessageW(&Message);
    if (TitledRoot)
        SendMessageW(TitledRoot, WM_NULL, 0, 0);
    Window = TitledRoot;
    ok(Window != NULL, "The Documents window did not open\n");
    if (!Window)
        goto Done;
    SetWindowPos(Window, HWND_TOPMOST, 8, 8, 800, 700, SWP_NOACTIVATE);
    Host = FindClass(Window, L"ReactOS Namespace Tree Control");
    Tree = Host ? FindWindowExW(Host, NULL, WC_TREEVIEWW, NULL) : NULL;
    ok(Tree != NULL, "The navigation list is missing\n");
    if (!Tree)
        goto Done;
    ok(SendMessageW(Tree, TVM_GETITEMHEIGHT, 0, 0) == 36, "Navigation items are %ld pixels apart instead of 34 plus 2\n",
       (LONG)SendMessageW(Tree, TVM_GETITEMHEIGHT, 0, 0));
    Count = (UINT)SendMessageW(Tree, TVM_GETCOUNT, 0, 0);
    ok(Count == Expected, "The navigation lists %u items instead of Home, 6 pinned folders, This PC, %u drives, Network and "
       "Recycle Bin\n", Count, Expected - 10);
    ok(!(GetWindowLongW(Tree, GWL_STYLE) & (TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT)),
       "The navigation still shows tree expanders or lines\n");
    RedrawWindow(Tree, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    Dc = GetDC(Tree);
    ok(RowInk(Dc, 0, 34, 10, 30) > 0, "The Home row has no icon at 10\n");
    CheckNavigationIcon(Dc, "Home", 0);
    CheckNavigationIcon(Dc, "Desktop", 36 + 36);
    ok(RowInk(Dc, 36 + 14, 36 + 30, 10, 80) > 0, "No \"Pinned\" title is drawn above the first pinned folder\n");
    ok(RowInk(Dc, 36, 36 + 14, 0, 200) == 0 && RowInk(Dc, 36 + 30, 72, 0, 200) == 0,
       "The \"Pinned\" title is not a caption line in a 34 pixel block\n");
    ok(RowInk(Dc, 72 + 34, 108, 0, 200) == 0, "The rows are not 34 pixels tall with a 2 pixel gap\n");
    Bar = GetPixel(Dc, 1, 144 + 17);
    ok(GetBValue(Bar) > GetRValue(Bar) + 60 && GetPixel(Dc, 1, 144 + 4) != Bar && GetPixel(Dc, 1, 144 + 9) == Bar &&
           GetPixel(Dc, 1, 144 + 25) != Bar && GetPixel(Dc, 4, 144 + 17) != Bar,
       "The selected Documents row shows 0x%06lx at its left edge instead of a 3x16 accent bar centred in the plate\n",
       Bar);
    ReleaseDC(Tree, Dc);

Done:
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    if (Hook)
        UnhookWinEvent(Hook);
    if (Focus)
        UnhookWinEvent(Focus);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}

#define IDC_COMMAND_NEW (0x400 + 5)
#define IDC_COMMAND_SORT (0x400 + 11)
#define IDC_COMMAND_VIEW (0x400 + 12)
#define IDC_COMMAND_MORE (0x400 + 13)

static LONG
ColumnInk(HDC Dc, LONG X, LONG Top, LONG Bottom, COLORREF Back)
{
    LONG Ink = 0;

    for (LONG Y = Top; Y < Bottom; Y++)
        Ink += GetPixel(Dc, X, Y) != Back;
    return Ink;
}

static BOOL
IsInk(COLORREF Color, COLORREF Back)
{
    return Color != CLR_INVALID && abs(GetRValue(Color) - GetRValue(Back)) + abs(GetGValue(Color) - GetGValue(Back)) +
                                       abs(GetBValue(Color) - GetBValue(Back)) > 60;
}

static VOID
CheckColumnHeader(HWND Header, COLORREF Pane)
{
    RECT Box;
    HDC Dc;
    LONG First = -1, Tallest = 0, Starts[4] = { -1, -1, -1, -1 }, Gap = 0, Name;
    UINT Titles = 0;

    ok(Header && IsWindowVisible(Header), "The folder list has no visible column header\n");
    if (!Header || !IsWindowVisible(Header))
        return;
    RedrawWindow(Header, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    DwmFlushPainted();
    GetClientRect(Header, &Box);
    Dc = GetDC(Header);
    for (LONG X = 0; X < Box.right; X++)
    {
        LONG Rows = 0;

        for (LONG Y = 0; Y < Box.bottom; Y++)
            Rows += IsInk(GetPixel(Dc, X, Y), Pane);
        if (Rows && First < 0)
            First = X;
        if (Rows && (Titles == 0 || Gap >= 12) && Titles < _countof(Starts))
            Starts[Titles++] = X;
        Gap = Rows ? 0 : Gap + 1;
        Tallest = max(Tallest, Rows);
    }
    Name = max(180, Box.right - 28 - 28 - 160 - 150 - 96);
    ok(Box.bottom == 32 + 6, "The column header is %ld pixels tall instead of the 32 pixel row and the 6 pixel padding\n",
       Box.bottom);
    ok(GetPixel(Dc, Box.right - 4, 2) == Pane && GetPixel(Dc, Box.right - 4, Box.bottom - 3) == Pane,
       "The column header is %06lx instead of the pane colour %06lx\n", GetPixel(Dc, Box.right - 4, 2), Pane);
    ok(Tallest < 14, "The column header draws a %ld pixel divider\n", Tallest);
    ok(First >= 28 && First < 30, "The first column title starts at %ld instead of after the 28 pixel padding\n", First);
    ok(Titles == 4 && Starts[1] >= 28 + Name && Starts[1] < 28 + Name + 3 && Starts[2] >= 28 + Name + 160 &&
           Starts[2] < 28 + Name + 160 + 3 && Starts[3] >= 28 + Name + 160 + 150 && Starts[3] < 28 + Name + 160 + 150 + 3,
       "The column titles start at %ld, %ld, %ld instead of the spec columns at %ld, %ld, %ld (%u titles)\n", Starts[1],
       Starts[2], Starts[3], 28 + Name, 28 + Name + 160, 28 + Name + 160 + 150, Titles);
    ReleaseDC(Header, Dc);
}

static VOID
CheckStatusBar(HWND Status, COLORREF Pane)
{
    RECT Box;
    HDC Dc;
    LONG First = -1;

    ok(Status != NULL, "The status bar is missing\n");
    if (!Status)
        return;
    RedrawWindow(Status, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    DwmFlushPainted();
    GetClientRect(Status, &Box);
    Dc = GetDC(Status);
    for (LONG X = 0; X < 60 && First < 0; X++)
    {
        for (LONG Y = 0; Y < Box.bottom; Y++)
        {
            if (IsInk(GetPixel(Dc, X, Y), Pane))
            {
                First = X;
                break;
            }
        }
    }
    ok(GetPixel(Dc, Box.right / 2, 2) == Pane && GetPixel(Dc, 4, Box.bottom - 3) == Pane,
       "The status bar is %06lx instead of the pane colour %06lx\n", GetPixel(Dc, Box.right / 2, 2), Pane);
    ok(First >= 18 && First < 20, "The status text starts at %ld instead of after the 18 pixel padding\n", First);
    ReleaseDC(Status, Dc);
}

static VOID
CheckViewToggles(HWND Bar, HWND Status)
{
    RECT BarBox, StatusBox;

    ok(Bar != NULL && Status != NULL, "The view toggles or the status bar are missing\n");
    if (!Bar || !Status)
        return;
    GetWindowRect(Bar, &BarBox);
    GetWindowRect(Status, &StatusBox);
    ok(BarBox.right - BarBox.left == 24 + 16 + 24,
       "The view toggles take %ld pixels instead of two 24 pixel buttons 16 apart\n", BarBox.right - BarBox.left);
    ok(BarBox.right == StatusBox.right - 8, "The view toggles end %ld pixels before the status bar end instead of 8\n",
       StatusBox.right - BarBox.right);
}

static VOID
CheckEmptyState(HWND List, COLORREF Pane)
{
    HWND Header = List ? (HWND)SendMessageW(List, LVM_GETHEADER, 0, 0) : NULL;
    RECT Box, Top = { 0 };
    HDC Dc;
    LONG Left = LONG_MAX, Right = -1, Upper = LONG_MAX, Lower = -1;

    if (!List)
        return;
    if (Header && IsWindowVisible(Header))
        GetClientRect(Header, &Top);
    GetClientRect(List, &Box);
    Dc = GetDC(List);
    for (LONG Y = Top.bottom; Y < Box.bottom; Y++)
    {
        for (LONG X = 0; X < Box.right; X++)
        {
            if (IsInk(GetPixel(Dc, X, Y), Pane))
            {
                Left = min(Left, X);
                Right = max(Right, X);
                Upper = min(Upper, Y);
                Lower = max(Lower, Y);
            }
        }
    }
    ReleaseDC(List, Dc);
    ok(Lower - Upper >= 72 + 12 && abs((Upper + Lower) / 2 - (Top.bottom + Box.bottom) / 2) <= 12 &&
           abs((Left + Right) / 2 - Box.right / 2) <= 8,
       "The empty folder shows ink at %ld,%ld-%ld,%ld instead of a 72 pixel icon over its text in the middle of "
       "%ld,%ld-%ld,%ld\n", Left, Upper, Right, Lower, 0L, Top.bottom, Box.right, Box.bottom);
}

START_TEST(FilesCommands)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WCHAR Previous[MAX_PATH] = L"", Temp[MAX_PATH], Folder[MAX_PATH], Pattern[MAX_PATH];
    DWORD Size = sizeof(Previous);
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    HWINEVENTHOOK Hook, Focus = NULL;
    HWND Window = NULL, Commands, Search;
    RECT Client, Box;
    MSG Message;
    HDC Dc;
    LONG Line = -1, Width;
    COLORREF Back, Pane;

    if (!pApply || !pClear)
    {
        skip("The theme engine is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    GetTempPathW(_countof(Temp), Temp);
    wsprintfW(Folder, L"%slntc", Temp);
    CreateDirectoryW(Folder, NULL);
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, HeaderShown, 0, 0, WINEVENT_OUTOFCONTEXT);
    Focus = SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, NULL, TitleChanged, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL && Focus != NULL, "The folder window could not be watched\n");
    if (!Hook || !Focus)
        goto Done;
    ShownRoot = NULL;
    ok(ExpectTitle(Folder), "The window title for %ls is unknown\n", Folder);
    ShellExecuteW(NULL, L"open", L"explorer.exe", Folder, NULL, SW_SHOWNORMAL);
    while (!TitledRoot && GetMessageW(&Message, NULL, 0, 0))
        DispatchMessageW(&Message);
    if (TitledRoot)
        SendMessageW(TitledRoot, WM_NULL, 0, 0);
    Window = TitledRoot;
    ok(Window != NULL, "The folder window did not open\n");
    if (!Window)
        goto Done;
    SetWindowPos(Window, HWND_TOPMOST, 8, 8, 784, 436, SWP_NOACTIVATE);
    GetClientRect(Window, &Client);
    SetWindowPos(Window, NULL, 0, 0, 784 + 784 - Client.right, 436 + 436 - Client.bottom,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    Commands = GetDlgItem(Window, IDC_CABINET_COMMANDS);
    ok(Commands != NULL, "The command bar is missing\n");
    if (!Commands)
        goto Done;
    ok(!SendMessageW(Commands, TB_ISBUTTONHIDDEN, IDC_COMMAND_VIEW, 0) &&
           SendMessageW(Commands, TB_ISBUTTONHIDDEN, IDC_COMMAND_MORE, 0),
       "At the spec width the command bar shows View %d and See more %d instead of View and no overflow button\n",
       !SendMessageW(Commands, TB_ISBUTTONHIDDEN, IDC_COMMAND_VIEW, 0),
       !SendMessageW(Commands, TB_ISBUTTONHIDDEN, IDC_COMMAND_MORE, 0));
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    Metrics.lfMessageFont.lfHeight = -14;
    {
        HDC Screen = GetDC(NULL);
        HFONT Font = CreateFontIndirectW(&Metrics.lfMessageFont);
        HGDIOBJ Old = SelectObject(Screen, Font);
        SIZE Text;

        GetTextExtentPoint32W(Screen, L"New folder", 10, &Text);
        Width = Text.cx;
        SelectObject(Screen, Old);
        DeleteObject(Font);
        ReleaseDC(NULL, Screen);
    }
    RedrawWindow(Commands, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    DwmFlushPainted();
    GetClientRect(Commands, &Box);
    Dc = GetDC(Commands);
    Back = GetPixel(Dc, 1, 1);
    Pane = Back;
    for (LONG X = Width + 40; X < Width + 80 && Line < 0; X++)
    {
        if (ColumnInk(Dc, X, 0, Box.bottom, Back) == 20 && ColumnInk(Dc, X - 1, 0, Box.bottom, Back) == 0)
            Line = X;
    }
    ok(Line == 1 + 12 + 16 + 8 + Width + 12 + 1 + 2 + 6,
       "The first separator is at %ld instead of after a 1+12+16+8+%ld+12+1 New folder button, the 2 pixel gap and 6 of "
       "margin\n", Line, Width);
    ok(ColumnInk(Dc, 1 + 12 + 16 + 8 + Width + 12 + 1 + 2 + 6 + 1 + 6 + 2 + 32 + 2 + 2, 0, Box.bottom, Back) == 0,
       "The icon buttons do not sit 34 pixels apart after the separator\n");
    ok(ColumnInk(Dc, 1 + 12 + 16 + 8 + Width + 7, 0, Box.bottom, Back) == 0, "The New folder button draws a chevron\n");
    ReleaseDC(Commands, Dc);
    Search = FindClass(Window, L"LiberNTExplorerSearchBox");
    GetClientRect(Search, &Box);
    Dc = GetDC(Search);
    Back = GetPixel(Dc, Box.right / 2, Box.bottom / 2 - 10);
    {
        LONG Left = 0, Right = 0;

        HWND Edit = FindWindowExW(Search, NULL, L"Edit", NULL);
        RECT Field;

        for (LONG X = 12; X < 28; X++)
            Left += ColumnInk(Dc, X, 8, Box.bottom - 8, Back);
        for (LONG X = 28; X < 36; X++)
            Right += ColumnInk(Dc, X, 8, Box.bottom - 8, Back);
        GetWindowRect(Edit, &Field);
        MapWindowPoints(NULL, Search, (POINT *)&Field, 2);
        ok(Left > 0 && Right == 0 && Field.left == 12 + 16 + 8 && Field.right == Box.right - 12,
           "The search field inks %ld pixels in its 16 pixel prefix and %ld in the gap, with the text box at %ld-%ld, "
           "instead of a magnifier after 12 of padding, an 8 pixel gap and the text from 36 to 12 before the end\n",
           Left, Right, Field.left, Field.right);
    }
    ok(GetPixel(Dc, 1, 1) != Back && GetPixel(Dc, Box.bottom / 2, 1) == GetPixel(Dc, Box.right / 2, 1),
       "The search field is not a pill\n");
    ReleaseDC(Search, Dc);
    {
        HWND Host = FindClass(Window, L"ExplorerBrowserControl");
        HWND View = Host ? FindClass(Host, L"SHELLDLL_DefView") : NULL;
        HWND List = View ? FindClass(View, WC_LISTVIEWW) : NULL;
        COLORREF Body = CLR_INVALID;

        if (List)
        {
            RECT ListBox;
            HDC ListDc = GetDC(List);

            RedrawWindow(List, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
            DwmFlushPainted();
            GetClientRect(List, &ListBox);
            Body = GetPixel(ListDc, ListBox.right - 8, ListBox.bottom - 8);
            ReleaseDC(List, ListDc);
        }
        ok(Body == Pane, "The folder list body is %06lx instead of the pane colour %06lx\n", Body, Pane);
        CheckColumnHeader(List ? (HWND)SendMessageW(List, LVM_GETHEADER, 0, 0) : NULL, Pane);
        ok(List && !(GetWindowLongW(List, GWL_STYLE) & WS_HSCROLL),
           "The folder list scrolls horizontally at the spec window width instead of clipping the last column\n");
        CheckEmptyState(List, Pane);
        CheckStatusBar(GetDlgItem(Window, IDC_CABINET_STATUS), Pane);
        CheckViewToggles(GetDlgItem(Window, IDC_CABINET_VIEWBAR), GetDlgItem(Window, IDC_CABINET_STATUS));
        ok(SendMessageW(Commands, TB_ISBUTTONENABLED, IDC_COMMAND_SORT, 0) &&
               SendMessageW(Commands, TB_ISBUTTONENABLED, IDC_COMMAND_VIEW, 0),
           "Sort and View are disabled in a folder\n");
    }
    fflush(stdout);
    FlushFileBuffers(GetStdHandle(STD_OUTPUT_HANDLE));
    SendMessageW(Window, WM_COMMAND, MAKEWPARAM(IDC_COMMAND_NEW, BN_CLICKED), (LPARAM)Commands);
    {
        WIN32_FIND_DATAW Data;
        HANDLE Find;
        UINT Folders = 0;

        wsprintfW(Pattern, L"%s\\*", Folder);
        Find = FindFirstFileW(Pattern, &Data);
        if (Find != INVALID_HANDLE_VALUE)
        {
            do
            {
                if ((Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && Data.cFileName[0] != L'.')
                {
                    WCHAR Child[MAX_PATH];

                    Folders++;
                    wsprintfW(Child, L"%s\\%s", Folder, Data.cFileName);
                    RemoveDirectoryW(Child);
                }
            } while (FindNextFileW(Find, &Data));
            FindClose(Find);
        }
        ok(Folders == 1, "The New folder command created %u folders instead of one\n", Folders);
    }

Done:
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    if (Hook)
        UnhookWinEvent(Hook);
    if (Focus)
        UnhookWinEvent(Focus);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
    RemoveDirectoryW(Folder);
}

static VOID CALLBACK
CabinetEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[32];
    HWND Root;

    UNREFERENCED_PARAMETER(Hook);
    UNREFERENCED_PARAMETER(Event);
    UNREFERENCED_PARAMETER(Child);
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(Time);
    Root = Object == OBJID_WINDOW && Window ? GetAncestor(Window, GA_ROOT) : NULL;
    if (!Root || !GetClassNameW(Root, Class, _countof(Class)) || lstrcmpW(Class, L"CabinetWClass"))
        return;
    if (!ShownRoot)
        ShownRoot = Root;
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

/* The names and attributes of what a folder holds */
typedef struct _FOLDER_ITEM
{
    WCHAR Name[MAX_PATH];
    SFGAOF Attributes;
} FOLDER_ITEM;

static UINT
ReadFolder(PCWSTR Path, FOLDER_ITEM *Items, UINT Limit)
{
    PIDLIST_ABSOLUTE Folder = NULL;
    IShellFolder *Shell = NULL;
    IEnumIDList *Enum = NULL;
    PITEMID_CHILD Child;
    STRRET Name;
    UINT Count = 0;

    if (SUCCEEDED(SHParseDisplayName(Path, NULL, &Folder, 0, NULL)) &&
        SUCCEEDED(SHBindToObject(NULL, Folder, NULL, &IID_IShellFolder, (void **)&Shell)) &&
        IShellFolder_EnumObjects(Shell, NULL, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &Enum) == S_OK)
    {
        while (Count < Limit && IEnumIDList_Next(Enum, 1, &Child, NULL) == S_OK)
        {
            Items[Count].Attributes = SFGAO_CANCOPY | SFGAO_CANMOVE | SFGAO_CANRENAME | SFGAO_CANDELETE;
            if (SUCCEEDED(IShellFolder_GetDisplayNameOf(Shell, Child, SHGDN_INFOLDER, &Name)) &&
                SUCCEEDED(StrRetToBufW(&Name, Child, Items[Count].Name, _countof(Items[Count].Name))) &&
                SUCCEEDED(IShellFolder_GetAttributesOf(Shell, 1, (PCUITEMID_CHILD *)&Child, &Items[Count].Attributes)))
                Count++;
            CoTaskMemFree(Child);
        }
    }
    if (Enum)
        IEnumIDList_Release(Enum);
    if (Shell)
        IShellFolder_Release(Shell);
    CoTaskMemFree(Folder);
    return Count;
}

static VOID CALLBACK
ItemAdded(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    UNREFERENCED_PARAMETER(Hook);
    UNREFERENCED_PARAMETER(Event);
    UNREFERENCED_PARAMETER(Window);
    UNREFERENCED_PARAMETER(Child);
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(Time);
    if (Object == OBJID_CLIENT)
        PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

/* Cut, Copy, Rename and Delete are on when every selected item allows them */
static void
CheckItemCommands(HWND Window, PCWSTR Path)
{
    static const struct
    {
        UINT Command;
        SFGAOF Attribute;
        PCSTR Name;
    } Buttons[] =
    {
        { IDC_COMMAND_CUT, SFGAO_CANMOVE, "Cut" }, { IDC_COMMAND_COPY, SFGAO_CANCOPY, "Copy" },
        { IDC_COMMAND_RENAME, SFGAO_CANRENAME, "Rename" }, { IDC_COMMAND_DELETE, SFGAO_CANDELETE, "Delete" },
    };
    struct
    {
        LVITEMW Item;
        WCHAR Text[MAX_PATH];
    } Local, *Remote = NULL;
    static FOLDER_ITEM Items[64];
    HWND Commands = GetDlgItem(Window, IDC_CABINET_COMMANDS), Host = FindClass(Window, L"ExplorerBrowserControl");
    HWND View = Host ? FindClass(Host, L"SHELLDLL_DefView") : NULL, List = View ? FindClass(View, WC_LISTVIEWW) : NULL;
    UINT Count = ReadFolder(Path, Items, _countof(Items)), Rows, Row, i, Checked = 0;
    SFGAOF All = ~0u;
    DWORD Process = 0;
    HANDLE Handle = NULL;
    SIZE_T Done;
    ULONGLONG End = GetTickCount64() + WAIT_LIMIT;
    HWINEVENTHOOK Hook;
    MSG Message;

    if (List && GetWindowThreadProcessId(List, &Process))
        Handle = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE, FALSE, Process);
    if (Handle)
        Remote = VirtualAllocEx(Handle, NULL, sizeof(*Remote), MEM_COMMIT, PAGE_READWRITE);
    ok(Remote != NULL && Count != 0, "The items of %ls could not be read\n", Path);
    /* the folder is read in the background */
    Hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_CREATE, NULL, ItemAdded, Process, 0, WINEVENT_OUTOFCONTEXT);
    while (Remote && Hook && (UINT)SendMessageW(List, LVM_GETITEMCOUNT, 0, 0) < Count)
    {
        if (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        else if (WaitWithMessages(0, NULL, QS_ALLINPUT, End) != WAIT_OBJECT_0)
        {
            ok(FALSE, "The list of %ls does not get its %u items\n", Path, Count);
            break;
        }
    }
    if (Hook)
        UnhookWinEvent(Hook);
    Rows = Remote ? (UINT)SendMessageW(List, LVM_GETITEMCOUNT, 0, 0) : 0;
    for (Row = 0; Row <= Rows && Rows != 0; Row++)
    {
        BOOL Everything = Row == Rows;

        ZeroMemory(&Local, sizeof(Local));
        Local.Item.stateMask = LVIS_SELECTED;
        WriteProcessMemory(Handle, Remote, &Local, sizeof(Local), &Done);
        SendMessageW(List, LVM_SETITEMSTATE, (WPARAM)-1, (LPARAM)&Remote->Item);
        Local.Item.state = LVIS_SELECTED;
        Local.Item.pszText = Remote->Text;
        Local.Item.cchTextMax = _countof(Local.Text);
        WriteProcessMemory(Handle, Remote, &Local, sizeof(Local), &Done);
        SendMessageW(List, LVM_SETITEMSTATE, Everything ? (WPARAM)-1 : Row, (LPARAM)&Remote->Item);
        if (!Everything)
        {
            SendMessageW(List, LVM_GETITEMTEXTW, Row, (LPARAM)&Remote->Item);
            ReadProcessMemory(Handle, Remote, &Local, sizeof(Local), &Done);
            Local.Text[_countof(Local.Text) - 1] = 0;
            for (i = 0; i < Count && lstrcmpW(Items[i].Name, Local.Text); i++)
                ;
            ok(i < Count, "%ls is not in %ls\n", Local.Text, Path);
            if (i == Count)
                continue;
            All &= Items[i].Attributes;
            Checked++;
        }
        SendMessageW(Window, WM_CABINET_STATUS, 0, 0);
        for (UINT b = 0; b < _countof(Buttons); b++)
        {
            BOOL Allowed = ((Everything ? All : Items[i].Attributes) & Buttons[b].Attribute) != 0;

            if (Buttons[b].Command == IDC_COMMAND_RENAME && Everything && Rows > 1)
                Allowed = FALSE;
            ok(!SendMessageW(Commands, TB_ISBUTTONENABLED, Buttons[b].Command, 0) == !Allowed, "%s is %s for %ls\n",
               Buttons[b].Name, Allowed ? "off" : "on", Everything ? L"all items" : Items[i].Name);
        }
    }
    ok(Checked != 0, "No item of %ls was checked\n", Path);
    if (Remote)
        VirtualFreeEx(Handle, Remote, 0, MEM_RELEASE);
    if (Handle)
        CloseHandle(Handle);
}

START_TEST(FilesComputer)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    HWINEVENTHOOK Hook, Focus = NULL;
    HWND Window = NULL, Commands;
    MSG Message;

    if (!pApply || !pClear)
    {
        skip("The theme engine is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    Hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_SHOW, NULL, CabinetEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
    Focus = SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, NULL, TitleChanged, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL && Focus != NULL, "The This PC window could not be watched\n");
    if (!Hook || !Focus)
        goto Done;
    ShownRoot = NULL;
    ok(ExpectTitle(L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}"), "The window title for %ls is unknown\n", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}");
    ShellExecuteW(NULL, L"open", L"explorer.exe", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", NULL, SW_SHOWNORMAL);
    while (!TitledRoot && GetMessageW(&Message, NULL, 0, 0))
        DispatchMessageW(&Message);
    if (TitledRoot)
        SendMessageW(TitledRoot, WM_NULL, 0, 0);
    Window = TitledRoot;
    ok(Window != NULL, "The This PC window did not open\n");
    if (!Window)
        goto Done;
    Commands = GetDlgItem(Window, IDC_CABINET_COMMANDS);
    ok(Commands && !SendMessageW(Commands, TB_ISBUTTONENABLED, IDC_COMMAND_SORT, 0) &&
           !SendMessageW(Commands, TB_ISBUTTONENABLED, IDC_COMMAND_VIEW, 0),
       "Sort and View stay enabled on This PC\n");
    ok(!IsWindowVisible(GetDlgItem(Window, IDC_CABINET_VIEWBAR)), "This PC shows the status bar view toggles\n");
    CheckItemCommands(Window, L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}");

Done:
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    if (Hook)
        UnhookWinEvent(Hook);
    if (Focus)
        UnhookWinEvent(Focus);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}

START_TEST(EarzuListHeader)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    INITCOMMONCONTROLSEX Init = { sizeof(Init), ICC_LISTVIEW_CLASSES };
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    HWND Parent, List, Header;
    HTHEME Theme;

    if (!pApply || !pClear)
    {
        skip("The theme engine is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    {
        typedef BOOL(WINAPI * PFN_INIT)(const INITCOMMONCONTROLSEX *);
        HMODULE Controls = LoadLibraryW(L"comctl32.dll");
        PFN_INIT pInit = Controls ? (PFN_INIT)GetProcAddress(Controls, "InitCommonControlsEx") : NULL;

        ok(pInit && pInit(&Init), "The list view class could not be registered\n");
    }
    Parent = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, NULL, NULL, NULL, NULL);
    List = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | LVS_REPORT, 0, 0, 300, 200, Parent, NULL, NULL,
                           NULL);
    Header = List ? (HWND)SendMessageW(List, LVM_GETHEADER, 0, 0) : NULL;
    Theme = Header ? OpenThemeData(Header, L"HEADER") : NULL;
    ok(Theme != NULL, "A list header has no theme under Earzu\n");
    if (Theme)
    {
        COLORREF Normal = CLR_INVALID, Hot = CLR_INVALID;
        HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
        HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 120, 32);
        HGDIOBJ Old = SelectObject(Memory, Bitmap);
        RECT Item = { 0, 0, 120, 32 };
        BOOL Flat = TRUE;

        ok(GetThemeColor(Theme, HP_HEADERITEM, HIS_NORMAL, TMT_TEXTCOLOR, &Normal) == S_OK &&
               Normal == RGB(0x5b, 0x5d, 0x60),
           "An Earzu list header title is %06lx instead of the spec's text-2 5b5d60\n", Normal);
        ok(GetThemeColor(Theme, HP_HEADERITEM, HIS_HOT, TMT_TEXTCOLOR, &Hot) == S_OK && Hot == RGB(0x17, 0x18, 0x19),
           "A hovered Earzu list header title is %06lx instead of the spec's text-1 171819\n", Hot);
        FillRect(Memory, &Item, GetStockObject(BLACK_BRUSH));
        DrawThemeBackground(Theme, Memory, HP_HEADERITEM, HIS_NORMAL, &Item, NULL);
        for (LONG Y = 4; Y < 28; Y++)
        {
            for (LONG X = 4; X < 120; X++)
                Flat = Flat && GetPixel(Memory, X, Y) == GetPixel(Memory, 60, 16);
        }
        ok(Flat, "An Earzu list header item draws a divider or an edge\n");
        SelectObject(Memory, Old);
        DeleteObject(Bitmap);
        DeleteDC(Memory);
        ReleaseDC(NULL, Screen);
        CloseThemeData(Theme);
    }
    DestroyWindow(Parent);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}


static DWORD
ChooseSetting(PCWSTR Title, PCWSTR Option)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DWORD Code = MAXDWORD;

    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest settings-choose personalization \"%s\" \"%s\"", Path, Title, Option);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
        return GetLastError();
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Code;
}

static LONG
Luma(COLORREF Color)
{
    return (GetRValue(Color) * 299 + GetGValue(Color) * 587 + GetBValue(Color) * 114) / 1000;
}

static VOID
CheckNavigationGlassText(PCWSTR Theme, PCWSTR Mode, PCWSTR Folder)
{
    typedef HRESULT(WINAPI * PFN_FLUSH)(VOID);
    PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    HWND Window, Host, Tree;
    MSG Message;

    ok(ChooseSetting(L"Theme", Theme) == 0, "The %ls theme could not be chosen\n", Theme);
    if (Mode)
        ok(ChooseSetting(L"Theme mode", Mode) == 0, "The %ls theme mode could not be chosen\n", Mode);
    ok(ExpectTitle(Folder), "The window title for %ls is unknown\n", Folder);
    ShellExecuteW(NULL, L"open", L"explorer.exe", Folder, NULL, SW_SHOWNORMAL);
    while (!TitledRoot && GetMessageW(&Message, NULL, 0, 0))
        DispatchMessageW(&Message);
    if (TitledRoot)
        SendMessageW(TitledRoot, WM_NULL, 0, 0);
    Window = TitledRoot;
    ok(Window != NULL, "Under %ls the folder window did not open\n", Theme);
    if (!Window)
        return;
    SetWindowPos(Window, HWND_TOPMOST, 8, 8, 784, 436, SWP_NOACTIVATE);
    Host = FindClass(Window, L"ReactOS Namespace Tree Control");
    Tree = Host ? FindWindowExW(Host, NULL, WC_TREEVIEWW, NULL) : NULL;
    ok(Tree != NULL, "Under %ls the navigation list is missing\n", Theme);
    if (Tree && pFlush)
    {
        LONG Worst = -1000, Darkest = 1000;
        POINT Origin = { 0, 0 }, Bad = { -1, -1 };
        COLORREF BadColor = 0, BadGlass = 0;
        RECT Client;
        HDC Dc;

        GetClientRect(Tree, &Client);
        ClientToScreen(Tree, &Origin);
        SetCursorPos(Origin.x + Client.right + 300, Origin.y + Client.bottom);
        RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        SendMessageW(Window, WM_NULL, 0, 0);
        pFlush();
        Dc = GetDC(NULL);
        for (LONG Y = 4; Y < 31; Y++)
        {
            for (LONG X = 40; X < Client.right - 16; X++)
            {
                COLORREF Color = GetPixel(Dc, Origin.x + X, Origin.y + Y), Under = GetPixel(Dc, Origin.x + X, Origin.y + 2);

                Darkest = min(Darkest, Luma(Color) - Luma(Under));
                if (Luma(Color) - Luma(Under) > Worst)
                {
                    Worst = Luma(Color) - Luma(Under);
                    Bad.x = X;
                    Bad.y = Y;
                    BadColor = Color;
                    BadGlass = Under;
                }
            }
        }
        ReleaseDC(NULL, Dc);
        ok(Darkest < -60, "Under %ls the Home label shows no dark text on the glass\n", Theme);
        ok(Worst <= 10, "Under %ls the Home label shows %06lx at %ld,%ld, lighter than the glass %06lx above it\n",
           Theme, BadColor, Bad.x, Bad.y, BadGlass);
    }
    PostMessageW(Window, WM_CLOSE, 0, 0);
    TitledRoot = NULL;
}

START_TEST(FilesGlassText)
{
    WCHAR Temp[MAX_PATH], Folder[MAX_PATH];
    DWORD Light = 0, Size = sizeof(Light);
    BOOL HadLight = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &Light, &Size) == ERROR_SUCCESS;
    HWINEVENTHOOK Focus = SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, NULL, TitleChanged, 0, 0,
                                          WINEVENT_OUTOFCONTEXT);

    ok(Focus != NULL, "The folder window could not be watched\n");
    if (!Focus)
        return;
    GetTempPathW(_countof(Temp), Temp);
    wsprintfW(Folder, L"%slntglass", Temp);
    CreateDirectoryW(Folder, NULL);
    CheckNavigationGlassText(L"Oxygen Light", NULL, Folder);
    CheckNavigationGlassText(L"LiberNT", L"Light", Folder);
    UnhookWinEvent(Focus);
    ChooseSetting(L"Theme", L"LiberNT");
    ChooseSetting(L"Theme mode", HadLight && Light ? L"Light" : L"Dark");
    RemoveDirectoryW(Folder);
}
