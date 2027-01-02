/*
 * PROJECT:     LiberNT Keyboard Layout Indicator
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hooks that tell the indicator when the focus or the keyboard layout changes
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "../kbswitch.h"

#define INDICATOR_DATA_NAME  L"InternatSHData"
#define INDICATOR_MUTEX_NAME L"INDICDLL_PROTECTED"
#define PEN_MENU_TIMEOUT_MS  4000

/* One for each session: the indicator writes it, the programs that its hooks run in read it */
typedef struct _INDICATOR_DATA
{
    HWND Window;
    UINT PenMenuId;
    DWORD_PTR PenMenuItemData;
} INDICATOR_DATA;

static HINSTANCE Instance;
static HANDLE Section;
/* NULL in a program that may not open the data of the session; its hooks then tell nothing */
static INDICATOR_DATA *Data;
static HHOOK CbtHook, ShellHook, KeyboardHook;

static void
TellIndicator(UINT Message, WPARAM wParam, LPARAM lParam)
{
    HWND Window = Data ? Data->Window : NULL;

    if (Window)
        PostMessageW(Window, Message, wParam, lParam);
}

static LRESULT CALLBACK
CbtProc(INT Code, WPARAM wParam, LPARAM lParam)
{
    if ((Code == HCBT_ACTIVATE || Code == HCBT_SETFOCUS) && wParam && Data && (HWND)wParam != Data->Window)
        TellIndicator(WM_WINDOW_ACTIVATE, wParam, 0);
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static LRESULT CALLBACK
ShellProc(INT Code, WPARAM wParam, LPARAM lParam)
{
    if (Code == HSHELL_WINDOWACTIVATED)
        TellIndicator(WM_WINDOW_ACTIVATE, wParam, 0);
    else if (Code == HSHELL_LANGUAGE)
        TellIndicator(WM_LANG_CHANGED, wParam, lParam);
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static BOOL
IsKey(UINT Key, UINT Either, UINT Left, UINT Right)
{
    return Key == Either || Key == Left || Key == Right;
}

/* Alt+Shift and Ctrl+Shift, whichever of the two goes down last */
static BOOL
IsLayoutHotkey(UINT Key, WORD Flags)
{
    BOOL Shift = GetKeyState(VK_SHIFT) < 0;
    BOOL Menu = (Flags & KF_ALTDOWN) || GetKeyState(VK_MENU) < 0;
    BOOL Control = GetKeyState(VK_CONTROL) < 0;

    if (IsKey(Key, VK_SHIFT, VK_LSHIFT, VK_RSHIFT))
        return Menu || Control;
    return Shift && (IsKey(Key, VK_MENU, VK_LMENU, VK_RMENU) || IsKey(Key, VK_CONTROL, VK_LCONTROL, VK_RCONTROL));
}

static LRESULT CALLBACK
KeyboardProc(INT Code, WPARAM wParam, LPARAM lParam)
{
    if (Code == HC_ACTION && !(HIWORD(lParam) & (KF_UP | KF_REPEAT)) && IsLayoutHotkey((UINT)wParam, HIWORD(lParam)))
        TellIndicator(WM_LANG_CHANGED, 0, 0);
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static void
RemoveHook(HHOOK *Hook)
{
    if (*Hook)
        UnhookWindowsHookEx(*Hook);
    *Hook = NULL;
}

/* indicdll.1 */
BOOL APIENTRY
KbSwitchSetHooks(BOOL Set)
{
    RemoveHook(&KeyboardHook);
    RemoveHook(&ShellHook);
    RemoveHook(&CbtHook);
    if (!Set)
        return TRUE;
    if (!Data)
        return FALSE;

    Data->Window = FindWindowW(INDICATOR_CLASS, NULL);
    CbtHook = SetWindowsHookExW(WH_CBT, CbtProc, Instance, 0);
    ShellHook = SetWindowsHookExW(WH_SHELL, ShellProc, Instance, 0);
    KeyboardHook = SetWindowsHookExW(WH_KEYBOARD, KeyboardProc, Instance, 0);
    if (CbtHook && ShellHook && KeyboardHook)
        return TRUE;
    KbSwitchSetHooks(FALSE);
    return FALSE;
}

/* The identifier and the data of a pen menu item belong together */
static HANDLE
LockPenMenu(void)
{
    HANDLE Mutex = Data ? CreateMutexW(NULL, FALSE, INDICATOR_MUTEX_NAME) : NULL;
    DWORD Wait;

    if (!Mutex)
        return NULL;
    Wait = WaitForSingleObject(Mutex, PEN_MENU_TIMEOUT_MS);
    if (Wait == WAIT_OBJECT_0 || Wait == WAIT_ABANDONED)
        return Mutex;
    CloseHandle(Mutex);
    return NULL;
}

static void
UnlockPenMenu(HANDLE Mutex)
{
    ReleaseMutex(Mutex);
    CloseHandle(Mutex);
}

/* indicdll.12 */
VOID APIENTRY
GetPenMenuData(UINT *Id, DWORD_PTR *ItemData)
{
    HANDLE Mutex = LockPenMenu();

    *Id = Mutex ? Data->PenMenuId : 0;
    *ItemData = Mutex ? Data->PenMenuItemData : 0;
    if (Mutex)
        UnlockPenMenu(Mutex);
}

/* indicdll.14 */
VOID APIENTRY
SetPenMenuData(UINT Id, DWORD_PTR ItemData)
{
    HANDLE Mutex = LockPenMenu();

    if (!Mutex)
        return;
    Data->PenMenuId = Id;
    Data->PenMenuItemData = ItemData;
    UnlockPenMenu(Mutex);
}

BOOL WINAPI
DllMain(HINSTANCE Module, DWORD Reason, LPVOID Terminating)
{
    if (Reason == DLL_PROCESS_ATTACH)
    {
        Instance = Module;
        DisableThreadLibraryCalls(Module);
        Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*Data), INDICATOR_DATA_NAME);
        if (Section)
            Data = MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, sizeof(*Data));
    }
    /* In a program that ends, libraries that are detached later still destroy windows, which runs the hooks */
    else if (Reason == DLL_PROCESS_DETACH && !Terminating)
    {
        if (Data)
            UnmapViewOfFile(Data);
        if (Section)
            CloseHandle(Section);
    }
    return TRUE;
}
