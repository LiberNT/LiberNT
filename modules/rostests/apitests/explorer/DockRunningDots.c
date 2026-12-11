/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a theme can mark each open window of a dock app with its own running dot
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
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
    DWORD_PTR Count;

    if (!SendMessageTimeoutW(Toolbar, TB_BUTTONCOUNT, 0, 0, SMTO_ABORTIFHUNG, 500, &Count))
        return -1;
    return (INT)Count;
}

/* Polls for state the shell reaches on its own, up to the given bound */
static INT WaitForButtonCount(HWND Toolbar, INT Expected)
{
    ULONGLONG Start = GetTickCount64();
    INT Count;
    MSG Message;

    do
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        Count = ButtonCount(Toolbar);
        if (Count == Expected)
            break;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLINPUT);
    } while (GetTickCount64() - Start < 3000);
    return Count;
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

/* Polls for state the shell reaches on its own, up to the given bound */
static INT WaitForMarks(HWND Toolbar, const RECT *Button, INT Expected, PFN_FLUSH pFlush)
{
    ULONGLONG Start = GetTickCount64();
    INT Marks;
    MSG Message;

    do
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        RedrawWindow(Toolbar, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
        pFlush();
        Marks = RunningMarks(Button);
        if (Marks == Expected)
            break;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLINPUT);
    } while (GetTickCount64() - Start < 3000);
    return Marks;
}

static HWND OpenWindow(INT Index)
{
    WCHAR Title[64];

    wsprintfW(Title, L"Dock running dots %d", Index);
    return CreateWindowExW(WS_EX_APPWINDOW, ClassName, Title, WS_OVERLAPPEDWINDOW, 40 + Index * 20, 40 + Index * 20,
                           300, 180, NULL, NULL, GetModuleHandleW(NULL), NULL);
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
        ok(WaitForButtonCount(Toolbar, Initial + 1) == Initial + 1,
           "%d windows of one app take %d dock buttons instead of one\n", Windows[Step], ButtonCount(Toolbar) - Initial);
        if (!RemoteButtonRect(Toolbar, Initial, &Button))
        {
            ok(0, "The app's dock button has no rectangle\n");
            continue;
        }
        Marks = WaitForMarks(Toolbar, &Button, Dots[Step], pFlush);
        ok(Marks == Dots[Step], "%d open windows show %d running dots under the dock icon instead of %d\n",
           Windows[Step], Marks, Dots[Step]);
    }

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
