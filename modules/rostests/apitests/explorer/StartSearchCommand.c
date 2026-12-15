/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Start menu search finds a program by its command name and runs it with Enter
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#include <windows.h>
#include <libernt/lnttheme.h>

typedef struct _FOUND { HWND Window; DWORD ProcessId; } FOUND;

static BOOL CALLBACK FindWinver(HWND Window, LPARAM Param)
{
    FOUND *Found = (FOUND *)Param;
    WCHAR Image[MAX_PATH];
    DWORD ProcessId = 0, Size = _countof(Image);
    HANDLE Process;
    if (!IsWindowVisible(Window))
        return TRUE;
    GetWindowThreadProcessId(Window, &ProcessId);
    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, ProcessId);
    if (!Process)
        return TRUE;
    if (QueryFullProcessImageNameW(Process, 0, Image, &Size) && !lstrcmpiW(wcsrchr(Image, L'\\') ? wcsrchr(Image, L'\\') + 1 : Image, L"winver.exe"))
    {
        Found->Window = Window;
        Found->ProcessId = ProcessId;
    }
    CloseHandle(Process);
    return Found->Window == NULL;
}

static void Key(WORD VirtualKey, BOOL Up)
{
    INPUT Input = { INPUT_KEYBOARD };
    Input.ki.wVk = VirtualKey;
    Input.ki.dwFlags = (Up ? KEYEVENTF_KEYUP : 0) | (VirtualKey == VK_LWIN ? KEYEVENTF_EXTENDEDKEY : 0);
    ok(SendInput(1, &Input, sizeof(Input)) == 1, "SendInput of key %u failed: %lu\n", VirtualKey, GetLastError());
}

static HWND VisibleStartMenu(void)
{
    HWND Menu = FindWindowW(L"StartMenu2", NULL);

    return Menu && IsWindowVisible(Menu) ? Menu : NULL;
}

/* Polls for state the shell reaches on its own, up to the given bound */
static BOOL WaitFor(BOOL (*Condition)(PVOID), PVOID Context, DWORD Timeout)
{
    DWORD Start = GetTickCount();

    while (!Condition(Context))
    {
        if (GetTickCount() - Start >= Timeout)
            return FALSE;
        Sleep(50);
    }
    return TRUE;
}

static BOOL StartMenuShown(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    return VisibleStartMenu() != NULL;
}

static BOOL SearchBoxFocused(PVOID Context)
{
    HWND Menu = VisibleStartMenu();
    GUITHREADINFO Info = { sizeof(Info) };

    UNREFERENCED_PARAMETER(Context);
    if (!Menu || GetForegroundWindow() != Menu || !GetGUIThreadInfo(GetWindowThreadProcessId(Menu, NULL), &Info))
        return FALSE;
    return Info.hwndFocus && Info.hwndFocus == FindWindowExW(Menu, NULL, L"EDIT", NULL);
}

static BOOL SearchTextIs(PVOID Context)
{
    HWND Menu = VisibleStartMenu();
    HWND Edit = Menu ? FindWindowExW(Menu, NULL, L"EDIT", NULL) : NULL;
    WCHAR Text[32];

    if (!Edit)
        return FALSE;
    Text[0] = UNICODE_NULL;
    SendMessageTimeoutW(Edit, WM_GETTEXT, _countof(Text), (LPARAM)Text, SMTO_ABORTIFHUNG, 1000, NULL);
    return !lstrcmpiW(Text, (PCWSTR)Context);
}

static BOOL WinverShown(PVOID Context)
{
    FOUND *Found = Context;

    EnumWindows(FindWinver, (LPARAM)Found);
    return Found->Window != NULL;
}

START_TEST(StartSearchCommand)
{
    static const char Command[] = "winver";
    FOUND Found = { NULL, 0 };
    BOOL Shown = FALSE;
    int i;

    for (i = 0; i < 100 && !FindWindowW(L"Shell_TrayWnd", NULL); i++)
        Sleep(200);
    ok(FindWindowW(L"Shell_TrayWnd", NULL) != NULL, "the taskbar is not running\n");
    EnumWindows(FindWinver, (LPARAM)&Found);
    ok(Found.Window == NULL, "winver is already running\n");
    if (Found.Window)
        return;

    /* The Windows key is pressed again only while the menu stays hidden, so it never closes an open menu */
    for (i = 0; i < 5 && !Shown; i++)
    {
        Key(VK_LWIN, FALSE);
        Key(VK_LWIN, TRUE);
        Shown = WaitFor(StartMenuShown, NULL, 4000);
    }
    ok(Shown, "the Windows key did not open the Start menu\n");
    if (!Shown)
        return;
    ok(WaitFor(SearchBoxFocused, NULL, 10000), "the Start menu did not focus its search box\n");

    for (i = 0; Command[i]; i++)
    {
        Key((WORD)(Command[i] & ~0x20), FALSE);
        Key((WORD)(Command[i] & ~0x20), TRUE);
    }
    ok(WaitFor(SearchTextIs, (PVOID)L"winver", 10000), "the Start search box did not get the typed command\n");
    Key(VK_RETURN, FALSE);
    Key(VK_RETURN, TRUE);

    WaitFor(WinverShown, &Found, 30000);
    ok(Found.Window != NULL, "typing winver in the Start search and pressing Enter did not start winver.exe\n");
    if (Found.Window)
    {
        HANDLE Process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, Found.ProcessId);
        PostMessageW(Found.Window, WM_CLOSE, 0, 0);
        if (Process)
        {
            if (WaitForSingleObject(Process, 5000) != WAIT_OBJECT_0)
                TerminateProcess(Process, 0);
            CloseHandle(Process);
        }
    }
}

static HWND OpenStartMenu(void)
{
    BOOL Shown = FALSE;
    int i;

    for (i = 0; i < 5 && !Shown; i++)
    {
        Key(VK_LWIN, FALSE);
        Key(VK_LWIN, TRUE);
        Shown = WaitFor(StartMenuShown, NULL, 4000);
    }
    return Shown ? VisibleStartMenu() : NULL;
}

/* The search field's empty area shows the field's own fill, never the menu's glass behind it */
START_TEST(StartSearchField)
{
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    typedef HRESULT(WINAPI * PFN_CLEAR)(VOID);
    typedef HRESULT(WINAPI * PFN_FLUSH)(VOID);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    ANIMATIONINFO Saved = { sizeof(Saved) }, Still = { sizeof(Still), 0 };
    HWND Menu, Edit;
    RECT Box;
    POINT Origin;
    HDC Screen, Memory;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    LONG Darkest = 255, X, Y;

    if (!pApply || !pClear || !pFlush)
    {
        skip("The theme engine or DWM is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    SystemParametersInfoW(SPI_GETANIMATION, sizeof(Saved), &Saved, 0);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Still), &Still, 0);
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    Menu = OpenStartMenu();
    ok(Menu != NULL, "the Windows key did not open the Start menu\n");
    if (!Menu)
        goto Done;
    ok(WaitFor(SearchBoxFocused, NULL, 10000), "the Start menu did not focus its search box\n");
    Edit = FindWindowExW(Menu, NULL, L"EDIT", NULL);
    ok(Edit != NULL && GetWindowRect(Edit, &Box), "the Start search box is missing\n");
    if (!Edit)
        goto Close;
    RedrawWindow(Edit, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    SendMessageW(Edit, WM_NULL, 0, 0);
    ok(pFlush() == S_OK, "The painted frame could not be flushed\n");
    Origin.x = Box.left;
    Origin.y = Box.top;
    OffsetRect(&Box, -Box.left, -Box.top);
    Screen = GetDC(NULL);
    Memory = CreateCompatibleDC(Screen);
    Bitmap = CreateCompatibleBitmap(Screen, Box.right, Box.bottom);
    ok(Memory != NULL && Bitmap != NULL, "The screen copy could not be created\n");
    Old = SelectObject(Memory, Bitmap);
    ok(BitBlt(Memory, 0, 0, Box.right, Box.bottom, Screen, Origin.x, Origin.y, SRCCOPY), "The screen could not be read\n");
    for (Y = 0; Y < Box.bottom; Y++)
    {
        for (X = Box.right / 2; X < Box.right - 2; X += 7)
        {
            COLORREF Pixel = GetPixel(Memory, X, Y);

            Darkest = min(Darkest, min(GetRValue(Pixel), min(GetGValue(Pixel), GetBValue(Pixel))));
        }
    }
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    ok(Darkest >= 250, "The empty Start search field shows %ld at its darkest instead of its white fill\n", Darkest);
Close:
    Key(VK_ESCAPE, FALSE);
    Key(VK_ESCAPE, TRUE);
Done:
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Saved), &Saved, 0);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}
