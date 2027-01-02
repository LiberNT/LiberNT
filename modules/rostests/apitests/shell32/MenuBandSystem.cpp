/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for menus of the system that open from a menu of the shell
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menuworld.h"

namespace
{

/* The owner wants every menu below an entry to be one of the system */
class CSystemMenuOwner : public CMenuOwner
{
public:
    STDMETHODIMP CallbackSM(LPSMDATA Menu, UINT Message, WPARAM wParam, LPARAM lParam) override
    {
        const HRESULT hr = CMenuOwner::CallbackSM(Menu, Message, wParam, lParam);
        SMINFO *Info = reinterpret_cast<SMINFO *>(lParam);

        if (Message == SMC_GETINFO && (Info->dwMask & SMIM_FLAGS) && (Info->dwFlags & SMIF_SUBMENU))
            Info->dwFlags |= SMIF_TRACKPOPUP;
        return hr;
    }
};

enum ACTION { Hover, Press, Away, Type };

/* One thing that the user does, and after a while: the first entry of the innermost menu of the system, the one that is lit in there, the marked
   entry of the menu of the shell, and what was heard */
struct STEP
{
    ACTION Action;
    int Value;
    PCWSTR Open;
    int Lit;
    int Mark;
    PCSTR Heard;
};

CMenuWorld *g_World;
const STEP *g_Steps;
UINT g_Count, g_Next;
WNDPROC g_Before;
BOOL g_IsOpen;

/* The command with number 1 that can follow such a menu belongs to no entry, and WM_CANCELMODE only says something about an open menu */
LRESULT CALLBACK Listen(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_CANCELMODE && g_IsOpen)
        Log("cancel ");
    else if (Message == WM_COMMAND && !lParam && LOWORD(wParam) != 1)
        Log("command(%u) ", LOWORD(wParam));
    else if (Message == WM_ENTERMENULOOP || Message == WM_EXITMENULOOP)
    {
        g_IsOpen = Message == WM_ENTERMENULOOP;
        Log("%s(%Iu) ", g_IsOpen ? "enter" : "leave", wParam);
    }
    return CallWindowProcW(g_Before, Window, Message, wParam, lParam);
}

BOOL CALLBACK FindSystemMenu(HWND Window, LPARAM Last)
{
    WCHAR Name[32];

    GetClassNameW(Window, Name, _countof(Name));
    if (!IsWindowVisible(Window) || wcscmp(Name, L"#32768"))
        return TRUE;
    *reinterpret_cast<HWND *>(Last) = Window;
    return FALSE;
}

/* The innermost menu comes first */
void CheckStep(UINT Index)
{
    const STEP &Step = g_Steps[Index];
    WCHAR Text[32] = L"";
    HWND Menu = NULL;
    HMENU Entries;
    int Lit = -1;

    EnumThreadWindows(GetCurrentThreadId(), FindSystemMenu, reinterpret_cast<LPARAM>(&Menu));
    Entries = Menu ? reinterpret_cast<HMENU>(SendMessageW(Menu, MN_GETHMENU, 0, 0)) : NULL;
    for (int i = 0; Entries && i < GetMenuItemCount(Entries); i++)
    {
        if (GetMenuState(Entries, i, MF_BYPOSITION) & MF_HILITE)
            Lit = i;
    }
    if (Entries)
        GetMenuStringW(Entries, 0, Text, _countof(Text), MF_BYPOSITION);
    ok(!wcscmp(Text, Step.Open), "step %u: '%S' is open, expected '%S'\n", Index, Text, Step.Open);
    ok(Lit == Step.Lit, "step %u: %d is lit, expected %d\n", Index, Lit, Step.Lit);
    if (IsWindowVisible(g_World->Around))
        ok_int(static_cast<int>(SendMessageW(CMenuWorld::ButtonsOf(g_World->Around), TB_GETHOTITEM, 0, 0)), Step.Mark);
    ok(!strcmp(g_Log, Step.Heard), "step %u: heard '%s', expected '%s'\n", Index, g_Log, Step.Heard);
    g_Log[0] = 0;
}

void Send(const STEP &Step)
{
    const BOOL IsKey = Step.Action == Type, Clicks = Step.Action == Press || Step.Action == Away;
    const POINT Place = Step.Action == Away ? POINT { 700, 500 } : IsKey ? POINT {} : g_World->PlaceOf(Step.Value);
    INPUT Input[2] = {};

    for (UINT i = 0; i < _countof(Input); i++)
    {
        Input[i].type = IsKey ? INPUT_KEYBOARD : INPUT_MOUSE;
        if (IsKey)
        {
            Input[i].ki.wVk = static_cast<WORD>(Step.Value);
            Input[i].ki.dwFlags = i ? KEYEVENTF_KEYUP : 0;
            continue;
        }
        Input[i].mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | (!Clicks ? 0 : i ? MOUSEEVENTF_LEFTUP : MOUSEEVENTF_LEFTDOWN);
        Input[i].mi.dx = (Place.x * 65536 + 32768) / GetSystemMetrics(SM_CXSCREEN);
        Input[i].mi.dy = (Place.y * 65536 + 32768) / GetSystemMetrics(SM_CYSCREEN);
    }
    SendInput(_countof(Input), Input, sizeof(*Input));
}

/* A menu of the system has a loop of its own, so only a timer gets a turn while it is open */
void CALLBACK OnTick(HWND, UINT, UINT_PTR Timer, DWORD)
{
    if (g_Next > g_Count)
        return;
    if (g_Next)
        CheckStep(g_Next - 1);
    if (g_Next < g_Count)
    {
        /* What the mouse opens takes its time, and a key works at once */
        SetTimer(NULL, Timer, g_Steps[g_Next].Action == Type ? 300 : g_World->Delay + 200, OnTick);
        Send(g_Steps[g_Next]);
    }
    g_Next++;
}

void Run(CMenuWorld &World, const STEP *Steps, UINT Count)
{
    UINT_PTR Timer;

    g_World = &World;
    g_Steps = Steps;
    g_Count = Count;
    g_Next = 0;
    g_Before = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(World.OwnerWindow, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(Listen)));
    Timer = SetTimer(NULL, 0, World.Delay + 200, OnTick);
    while (g_Next <= Count)
        World.Settle(20);
    KillTimer(NULL, Timer);
    SetWindowLongPtrW(World.OwnerWindow, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_Before));
}

/* The mark follows the mouse at once, and the menu that is open closes after the usual time. Escape and the left arrow only close that one */
void TestMouse()
{
    static const STEP Steps[] =
    {
        { Hover, 1, L"&One", -1, 1, "S.Select(5) enter(1) " },
        { Hover, 2, L"&One", -1, 1, "" },
        { Hover, 0, L"", -1, 0, "S.Select(5) cancel leave(1) " },
        { Hover, 1, L"&One", -1, 1, "S.Select(5) enter(1) " },
        { Hover, 5, L"", -1, -1, "S.Select(5) cancel leave(1) " },
        { Press, 1, L"&One", -1, 1, "S.Select(5) enter(1) " },
        { Type, VK_ESCAPE, L"", -1, 1, "leave(1) " },
        { Press, 1, L"&One", -1, 1, "enter(1) " },
        { Press, 0, L"", -1, 0, "S.Select(5) leave(1) exit S.SubMenu(0) S.Select(1) " },
    };
    CSystemMenuOwner Owner;
    COpenMenu Menu;

    Menu.Open(FALSE, NULL, NULL, &Owner);
    Run(Menu, Steps, _countof(Steps));
    Menu.Close();
}

/* Where the menu has nothing more to the right, the program hears of it. The chosen command ends all menus */
void TestKeys()
{
    static const STEP Steps[] =
    {
        { Type, VK_DOWN, L"", -1, 0, "S.Select(5) " },
        { Type, VK_DOWN, L"", -1, 1, "S.Select(5) " },
        { Type, VK_RIGHT, L"&One", 0, 1, "enter(1) " },
        { Type, VK_RIGHT, L"&One", 0, 1, "S.Select(4) " },
        { Type, VK_DOWN, L"&One", 1, 1, "" },
        { Type, VK_RIGHT, L"&Ping", 0, 1, "" },
        { Type, VK_RIGHT, L"&Ping", 0, 1, "S.Select(4) " },
        { Type, VK_LEFT, L"&One", 1, 1, "" },
        { Type, VK_LEFT, L"", -1, 1, "cancel leave(1) " },
        { Type, VK_RETURN, L"&One", 0, 1, "enter(1) " },
        { Type, VK_RETURN, L"", -1, 1, "leave(1) exit S.SubMenu(0) S.Select(1) command(21) " },
    };
    CSystemMenuOwner Owner;
    COpenMenu Menu;

    Menu.Open(FALSE, NULL, NULL, &Owner);
    Run(Menu, Steps, _countof(Steps));
    Menu.Close();
}

/* In a menu bar the menu closes when the mouse goes on, or with a press */
void TestBar()
{
    static const STEP Steps[] =
    {
        { Press, 1, L"&One", -1, 1, "enter(1) " },
        { Type, VK_ESCAPE, L"", -1, 1, "leave(1) " },
        { Press, 1, L"&One", -1, 1, "enter(1) " },
        { Away, 0, L"", -1, 1, "leave(1) " },
    };
    CSystemMenuOwner Owner;
    CMenuBar Bar;

    Bar.Open(NULL, &Owner);
    Run(Bar, Steps, _countof(Steps));
    Bar.Close();
}

}

START_TEST(MenuBandSystem)
{
    CoInitialize(NULL);
    TestMouse();
    TestKeys();
    TestBar();
    CoUninitialize();
}
