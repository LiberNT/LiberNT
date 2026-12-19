/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a theme can mark each open window of a dock app with its own running dot
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <strsafe.h>
#include <uxtheme.h>
#include <libernt/lnttheme.h>

typedef HRESULT(WINAPI *PFN_APPLY)(PCWSTR);
typedef HRESULT(WINAPI *PFN_CLEAR)(VOID);
typedef HRESULT(WINAPI *PFN_FLUSH)(VOID);
typedef HRESULT(WINAPI *PFN_OPEN_STYLE)(DWORD, HLNTSTYLE *);
typedef VOID(WINAPI *PFN_CLOSE_STYLE)(HLNTSTYLE);
typedef HRESULT(WINAPI *PFN_RUNNING_DOTS)(HLNTSTYLE, PULONG);

static const WCHAR ClassName[] = L"ExplorerApiTestDockRunningDots";

static BOOL CALLBACK FindTaskToolbar(HWND Window, LPARAM Parameter)
{
    WCHAR Name[32];
    HWND *Toolbar = (HWND *)Parameter;

    if (GetClassNameW(Window, Name, ARRAYSIZE(Name)) && !lstrcmpW(Name, L"MSTaskSwWClass"))
    {
        *Toolbar = FindWindowExW(Window, NULL, TOOLBARCLASSNAMEW, NULL);
        if (*Toolbar)
            return FALSE;
    }
    return TRUE;
}

static HWND TaskToolbar(VOID)
{
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL), Toolbar = NULL;

    if (Tray)
        EnumChildWindows(Tray, FindTaskToolbar, (LPARAM)&Toolbar);
    return Toolbar;
}

static INT ButtonCount(HWND Toolbar)
{
    return (INT)SendMessageW(Toolbar, TB_BUTTONCOUNT, 0, 0);
}

/* Returns once the taskbar handled the messages posted to it so far, such as those about new windows */
static VOID FinishTaskbarUpdates(HWND Toolbar)
{
    const COLORREF Color = (COLORREF)SendMessageW(Toolbar, TB_GETINSERTMARKCOLOR, 0, 0);
    MSG Message;

    for (UINT i = 0; i < 2; i++)
    {
        const COLORREF Wanted = i ? Color : Color ^ 1;

        ok(PostMessageW(Toolbar, TB_SETINSERTMARKCOLOR, 0, Wanted), "The taskbar takes no message: %lu\n",
           GetLastError());
        while ((COLORREF)SendMessageW(Toolbar, TB_GETINSERTMARKCOLOR, 0, 0) != Wanted)
        {
            while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                DispatchMessageW(&Message);
        }
    }
}

static BOOL RemoteButtonRect(HWND Toolbar, INT Index, RECT *Rect)
{
    DWORD Process = 0;
    HANDLE Handle;
    RECT *Remote;
    SIZE_T Done = 0;
    BOOL Found = FALSE;

    if (!GetWindowThreadProcessId(Toolbar, &Process))
        return FALSE;
    Handle = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE, FALSE, Process);
    if (!Handle)
        return FALSE;
    Remote = VirtualAllocEx(Handle, NULL, sizeof(*Rect), MEM_COMMIT, PAGE_READWRITE);
    if (Remote)
    {
        Found = SendMessageW(Toolbar, TB_GETITEMRECT, Index, (LPARAM)Remote) &&
                ReadProcessMemory(Handle, Remote, Rect, sizeof(*Rect), &Done) && Done == sizeof(*Rect);
        VirtualFreeEx(Handle, Remote, 0, MEM_RELEASE);
    }
    CloseHandle(Handle);
    if (Found)
        MapWindowPoints(Toolbar, NULL, (POINT *)Rect, 2);
    return Found;
}

static LONG Distance(COLORREF A, COLORREF B)
{
    return labs((LONG)GetRValue(A) - GetRValue(B)) + labs((LONG)GetGValue(A) - GetGValue(B)) +
           labs((LONG)GetBValue(A) - GetBValue(B));
}

/* Separate marks drawn in the strip under the icon, each a run of columns that differ from the button's own edge */
static INT RunningMarks(const RECT *Button)
{
    HDC Screen = GetDC(NULL);
    INT Marks = 0;
    BOOL InMark = FALSE;

    for (LONG X = Button->left + 6; X < Button->right - 6; X++)
    {
        BOOL Ink = FALSE;

        for (LONG Y = Button->bottom - 7; Y < Button->bottom - 2; Y++)
        {
            if (Distance(GetPixel(Screen, X, Y), GetPixel(Screen, Button->left + 1, Y)) > 60)
            {
                Ink = TRUE;
                break;
            }
        }
        if (Ink && !InMark)
            Marks++;

        InMark = Ink;
    }
    ReleaseDC(NULL, Screen);
    return Marks;
}

static INT DrawnMarks(HWND Toolbar, const RECT *Button, PFN_FLUSH pFlush)
{
    RedrawWindow(Toolbar, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    SendMessageW(Toolbar, WM_NULL, 0, 0);
    pFlush();
    return RunningMarks(Button);
}

static HWND OpenWindow(INT Index)
{
    WCHAR Title[64];

    wsprintfW(Title, L"Dock running dots %d", Index);
    return CreateWindowExW(WS_EX_APPWINDOW, ClassName, Title, WS_OVERLAPPEDWINDOW, 40 + Index * 20, 40 + Index * 20,
                           300, 180, NULL, NULL, GetModuleHandleW(NULL), NULL);
}

static INT RemoteButtonId(HWND Toolbar, INT Index)
{
    DWORD Process = 0;
    HANDLE Handle;
    TBBUTTON *Remote, Button;
    SIZE_T Done = 0;
    INT Id = -1;

    if (!GetWindowThreadProcessId(Toolbar, &Process))
        return -1;
    Handle = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE, FALSE, Process);
    if (!Handle)
        return -1;
    Remote = VirtualAllocEx(Handle, NULL, sizeof(Button), MEM_COMMIT, PAGE_READWRITE);
    if (Remote)
    {
        if (SendMessageW(Toolbar, TB_GETBUTTON, Index, (LPARAM)Remote) &&
            ReadProcessMemory(Handle, Remote, &Button, sizeof(Button), &Done) && Done == sizeof(Button))
        {
            Id = Button.idCommand;
        }
        VirtualFreeEx(Handle, Remote, 0, MEM_RELEASE);
    }
    CloseHandle(Handle);
    return Id;
}

static BOOL InvokeVerb(PCWSTR Verb, PCWSTR Path)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info) };

    Info.fMask = SEE_MASK_INVOKEIDLIST | SEE_MASK_FLAG_NO_UI;
    Info.lpVerb = Verb;
    Info.lpFile = Path;
    Info.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&Info);
}

static VOID CheckPinnedWithoutWindow(HWND Toolbar, PFN_FLUSH pFlush)
{
    WCHAR App[MAX_PATH], Pin[MAX_PATH];
    INT Before[64], nBefore, Index, Found = -1;
    RECT Button;

    if (!GetSystemDirectoryW(App, ARRAYSIZE(App)) || FAILED(StringCchCatW(App, ARRAYSIZE(App), L"\\notepad.exe")) ||
        FAILED(SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, SHGFP_TYPE_CURRENT, Pin)) ||
        FAILED(StringCchCatW(Pin, ARRAYSIZE(Pin),
                             L"\\Microsoft\\Internet Explorer\\Quick Launch\\User Pinned\\TaskBar\\notepad.lnk")))
    {
        ok(0, "The Notepad or pin paths could not be built\n");
        return;
    }
    if (GetFileAttributesW(Pin) != INVALID_FILE_ATTRIBUTES)
    {
        skip("Notepad is already pinned to the taskbar\n");
        return;
    }

    nBefore = min(ButtonCount(Toolbar), (INT)ARRAYSIZE(Before));
    for (Index = 0; Index < nBefore; Index++)
        Before[Index] = RemoteButtonId(Toolbar, Index);
    if (!InvokeVerb(L"taskbarpin", App))
    {
        ok(0, "Notepad could not be pinned: %lu\n", GetLastError());
        return;
    }
    FinishTaskbarUpdates(Toolbar);
    ok(GetFileAttributesW(Pin) != INVALID_FILE_ATTRIBUTES, "Pinning Notepad created no %ls\n", Pin);
    ok(ButtonCount(Toolbar) == nBefore + 1, "Pinning Notepad added %d dock buttons instead of one\n",
       ButtonCount(Toolbar) - nBefore);
    for (Index = 0; Index < ButtonCount(Toolbar) && Found < 0; Index++)
    {
        INT Id = RemoteButtonId(Toolbar, Index), Old;

        for (Old = 0; Old < nBefore && Before[Old] != Id; Old++)
            ;
        if (Old == nBefore)
            Found = Index;
    }
    ok(Found >= 0, "The pinned Notepad has no dock button\n");
    if (Found >= 0)
    {
        if (RemoteButtonRect(Toolbar, Found, &Button))
        {
            INT Marks = DrawnMarks(Toolbar, &Button, pFlush);

            ok(Marks == 0, "Notepad is pinned and not running, but its dock icon shows %d running dots\n", Marks);
        }
        else
        {
            ok(0, "The pinned Notepad's dock button has no rectangle\n");
        }
    }
    ok(InvokeVerb(L"taskbarunpin", App), "Notepad could not be unpinned: %lu\n", GetLastError());
    FinishTaskbarUpdates(Toolbar);
    ok(ButtonCount(Toolbar) == nBefore, "Unpinning Notepad left %d dock buttons instead of %d\n",
       ButtonCount(Toolbar), nBefore);
    ok(GetFileAttributesW(Pin) == INVALID_FILE_ATTRIBUTES, "Unpinning Notepad left %ls\n", Pin);
}

static VOID CheckStyleDots(PFN_OPEN_STYLE pOpen, PFN_CLOSE_STYLE pClose, PFN_RUNNING_DOTS pDots, ULONG Expected,
                           PCSTR Theme)
{
    HLNTSTYLE Style = NULL;
    ULONG Dots = 0;

    if (pOpen(0, &Style) != S_OK || !Style)
    {
        ok(Expected == 1, "The %s Plasma style could not be opened\n", Theme);
        return;
    }
    ok(pDots(Style, &Dots) == S_OK && Dots == Expected, "The %s style asks for %lu running dots instead of %lu\n",
       Theme, Dots, Expected);
    pClose(Style);
}

START_TEST(DockRunningDots)
{
    static const INT Windows[] = { 1, 2, 4 }, Dots[] = { 1, 2, 3 };
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    PFN_OPEN_STYLE pOpen = Engine ? (PFN_OPEN_STYLE)GetProcAddress(Engine, "LntThemeOpenActiveStyle") : NULL;
    PFN_CLOSE_STYLE pClose = Engine ? (PFN_CLOSE_STYLE)GetProcAddress(Engine, "LntThemeCloseStyle") : NULL;
    PFN_RUNNING_DOTS pDots = Engine ? (PFN_RUNNING_DOTS)GetProcAddress(Engine, "LntThemeGetStyleRunningDots") : NULL;
    PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    ANIMATIONINFO Saved = { sizeof(Saved) }, Still = { sizeof(Still), 0 };
    WNDCLASSW Class = { 0 };
    HWND Open[4] = { NULL }, Toolbar;
    INT Initial, Created = 0;

    if (!pApply || !pClear || !pOpen || !pClose || !pFlush)
    {
        skip("The theme engine or DWM is not available\n");
        return;
    }
    if (!IsThemeActive())
    {
        skip("The Classic taskbar has no dock\n");
        return;
    }
    ok(pDots != NULL, "The theme engine does not tell how many running dots a style draws\n");
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    SystemParametersInfoW(SPI_GETANIMATION, sizeof(Saved), &Saved, 0);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Still), &Still, 0);
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hIcon = LoadIconW(NULL, (PCWSTR)IDI_APPLICATION);
    Class.lpszClassName = ClassName;
    RegisterClassW(&Class);

    ok(pClear() == S_OK, "The LiberNT theme could not be selected\n");
    if (pDots)
        CheckStyleDots(pOpen, pClose, pDots, 1, "LiberNT");
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    if (pDots)
        CheckStyleDots(pOpen, pClose, pDots, 3, "Earzu");
    Toolbar = TaskToolbar();
    ok(Toolbar != NULL, "The dock has no task buttons\n");
    if (!Toolbar)
        goto Done;
    FinishTaskbarUpdates(Toolbar);
    Initial = ButtonCount(Toolbar);
    for (UINT Step = 0; Step < ARRAYSIZE(Windows); Step++)
    {
        RECT Button;
        INT Marks;

        while (Created < Windows[Step])
        {
            Open[Created] = OpenWindow(Created);
            ShowWindow(Open[Created], SW_SHOWNOACTIVATE);
            Created++;
        }
        FinishTaskbarUpdates(Toolbar);
        ok(ButtonCount(Toolbar) == Initial + 1,
           "%d windows of one app take %d dock buttons instead of one\n", Windows[Step], ButtonCount(Toolbar) - Initial);
        if (!RemoteButtonRect(Toolbar, Initial, &Button))
        {
            ok(0, "The app's dock button has no rectangle\n");
            continue;
        }
        Marks = DrawnMarks(Toolbar, &Button, pFlush);
        ok(Marks == Dots[Step], "%d open windows show %d running dots under the dock icon instead of %d\n",
           Windows[Step], Marks, Dots[Step]);
    }
    CheckPinnedWithoutWindow(Toolbar, pFlush);

Done:
    for (INT i = 0; i < Created; i++)
        DestroyWindow(Open[i]);
    UnregisterClassW(ClassName, GetModuleHandleW(NULL));
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Saved), &Saved, 0);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}
