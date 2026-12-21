/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a folder window keeps the selection and scroll position across Up and Back
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <exdisp.h>
#include <strsafe.h>

#define FOLDER_NAME L"lntnav"
#define SUBFOLDERS 60
#define WAIT_TRIES 1000

typedef struct _VIEW_STATE
{
    HWND List;
    int Count;
    int Focused;
    int Selected;
    int Top;
    int PerPage;
} VIEW_STATE;

static WCHAR Root[MAX_PATH];

static BOOL CALLBACK FindFolderWindow(HWND Window, LPARAM Parameter)
{
    WCHAR Class[32], Title[MAX_PATH];

    if (IsWindowVisible(Window) && GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !wcscmp(Class, L"CabinetWClass") &&
        GetWindowTextW(Window, Title, ARRAYSIZE(Title)) && wcsstr(Title, FOLDER_NAME))
    {
        *(HWND *)Parameter = Window;
        return FALSE;
    }
    return TRUE;
}

static BOOL CALLBACK FindList(HWND Window, LPARAM Parameter)
{
    WCHAR Class[32];

    if (IsWindowVisible(Window) && GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !wcscmp(Class, WC_LISTVIEWW))
    {
        *(HWND *)Parameter = Window;
        return FALSE;
    }
    return TRUE;
}

static void ReadView(HWND Window, VIEW_STATE *State)
{
    ZeroMemory(State, sizeof(*State));
    State->Focused = State->Selected = -1;
    EnumChildWindows(Window, FindList, (LPARAM)&State->List);
    if (!State->List)
        return;
    State->Count = (int)SendMessageW(State->List, LVM_GETITEMCOUNT, 0, 0);
    State->Focused = (int)SendMessageW(State->List, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_FOCUSED);
    State->Selected = (int)SendMessageW(State->List, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
    State->Top = (int)SendMessageW(State->List, LVM_GETTOPINDEX, 0, 0);
    State->PerPage = (int)SendMessageW(State->List, LVM_GETCOUNTPERPAGE, 0, 0);
}

static BOOL WaitTitle(HWND Window, PCWSTR Name)
{
    WCHAR Title[MAX_PATH] = L"";
    size_t Length = wcslen(Name);
    int Try;

    for (Try = 0; Try < WAIT_TRIES; Try++)
    {
        if (GetWindowTextW(Window, Title, ARRAYSIZE(Title)) && !_wcsnicmp(Title, Name, Length) &&
            (!Title[Length] || Title[Length] == L' '))
            return TRUE;
        Sleep(20);
    }
    trace("window title \"%S\"\n", Title);
    return FALSE;
}

static BOOL WaitView(HWND Window, int Count, int Focused, VIEW_STATE *State)
{
    int Try;

    for (Try = 0; Try < WAIT_TRIES; Try++)
    {
        ReadView(Window, State);
        if (State->List && State->Count == Count && (Focused < 0 || State->Focused == Focused))
            return TRUE;
        Sleep(20);
    }
    return FALSE;
}

/* Keys go to whatever has the focus, so the next one is sent only once the list of the new folder holds it */
static BOOL WaitListFocus(HWND Window, int Count, VIEW_STATE *State)
{
    GUITHREADINFO Info;
    int Try;

    for (Try = 0; Try < WAIT_TRIES; Try++)
    {
        ReadView(Window, State);
        Info.cbSize = sizeof(Info);
        if (State->List && State->Count == Count &&
            GetGUIThreadInfo(GetWindowThreadProcessId(Window, NULL), &Info) && Info.hwndFocus == State->List)
            return TRUE;
        Sleep(20);
    }
    return FALSE;
}

static BOOL WaitFocusMoved(HWND Window, int Count, int From, VIEW_STATE *State)
{
    int Try;

    for (Try = 0; Try < WAIT_TRIES; Try++)
    {
        ReadView(Window, State);
        if (State->List && State->Count == Count && State->Focused >= 0 && State->Focused != From)
            return TRUE;
        Sleep(20);
    }
    return FALSE;
}

static void Press(WORD Key, WORD Modifier1, WORD Modifier2)
{
    INPUT Input[6] = { 0 };
    UINT Count = 0;

    if (Modifier1)
        Input[Count++].ki.wVk = Modifier1;
    if (Modifier2)
        Input[Count++].ki.wVk = Modifier2;
    Input[Count++].ki.wVk = Key;
    Input[Count].ki.wVk = Key;
    Input[Count++].ki.dwFlags = KEYEVENTF_KEYUP;
    if (Modifier2)
    {
        Input[Count].ki.wVk = Modifier2;
        Input[Count++].ki.dwFlags = KEYEVENTF_KEYUP;
    }
    if (Modifier1)
    {
        Input[Count].ki.wVk = Modifier1;
        Input[Count++].ki.dwFlags = KEYEVENTF_KEYUP;
    }
    for (UINT i = 0; i < Count; i++)
        Input[i].type = INPUT_KEYBOARD;
    SendInput(Count, Input, sizeof(INPUT));
}

static void Cleanup(void)
{
    WCHAR Path[MAX_PATH];
    int i;

    for (i = 0; i < SUBFOLDERS; i++)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\d%02d", Root, i);
        RemoveDirectoryW(Path);
    }
    RemoveDirectoryW(Root);
}

START_TEST(FolderNavigation)
{
    WCHAR Path[MAX_PATH];
    VIEW_STATE State, Left;
    HWND Window = NULL;
    int i, Try;

    GetTempPathW(ARRAYSIZE(Path), Path);
    StringCchPrintfW(Root, ARRAYSIZE(Root), L"%s%s", Path, FOLDER_NAME);
    Cleanup();
    ok(CreateDirectoryW(Root, NULL), "CreateDirectoryW failed with error %lu\n", GetLastError());
    for (i = 0; i < SUBFOLDERS; i++)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\d%02d", Root, i);
        CreateDirectoryW(Path, NULL);
    }

    ok((INT_PTR)ShellExecuteW(NULL, L"open", Root, NULL, NULL, SW_SHOWNORMAL) > 32, "ShellExecuteW failed\n");
    for (Try = 0; Try < WAIT_TRIES && !Window; Try++)
    {
        EnumWindows(FindFolderWindow, (LPARAM)&Window);
        if (!Window)
            Sleep(20);
    }
    ok(Window != NULL, "The folder window did not open\n");
    if (!Window)
    {
        Cleanup();
        return;
    }
    SetForegroundWindow(Window);
    ok(WaitView(Window, SUBFOLDERS, -1, &State), "The folder view did not list %d items, %d listed\n", SUBFOLDERS,
       State.Count);
    if (GetForegroundWindow() != Window)
    {
        skip("The folder window has no keyboard focus\n");
        PostMessageW(Window, WM_CLOSE, 0, 0);
        Cleanup();
        return;
    }

    Press('6', VK_CONTROL, VK_SHIFT);
    Press(VK_END, 0, 0);
    ok(WaitView(Window, SUBFOLDERS, SUBFOLDERS - 1, &Left), "End focused item %d\n", Left.Focused);
    trace("before: focused %d, selected %d, top %d, %d per page\n", Left.Focused, Left.Selected, Left.Top, Left.PerPage);
    ok(Left.Top > 0, "The view did not scroll to the last item, top %d\n", Left.Top);

    Press(VK_RETURN, 0, 0);
    ok(WaitTitle(Window, L"d59"), "Enter did not open d59\n");
    ok(WaitListFocus(Window, 0, &State), "The view of d59 did not take the focus\n");
    Press(VK_UP, VK_MENU, 0);
    ok(WaitTitle(Window, FOLDER_NAME), "Alt+Up did not return to the parent folder\n");
    WaitView(Window, SUBFOLDERS, SUBFOLDERS - 1, &State);
    ok(WaitListFocus(Window, SUBFOLDERS, &State), "The view of the parent folder did not take the focus\n");
    trace("after up: focused %d, selected %d, top %d, %d per page\n", State.Focused, State.Selected, State.Top,
          State.PerPage);
    ok(State.Focused == SUBFOLDERS - 1, "Up: focused item %d, expected the folder it came from\n", State.Focused);
    ok(State.Selected == SUBFOLDERS - 1, "Up: selected item %d, expected the folder it came from\n", State.Selected);
    ok(State.Top <= SUBFOLDERS - 1 && SUBFOLDERS - 1 < State.Top + max(State.PerPage, 1),
       "Up: the folder it came from is not visible, top %d, %d per page\n", State.Top, State.PerPage);

    for (i = 0; i < 20; i++)
        Press(VK_UP, 0, 0);
    ok(WaitView(Window, SUBFOLDERS, SUBFOLDERS - 21, &Left), "Up arrow focused item %d\n", Left.Focused);
    Press(VK_PRIOR, 0, 0);
    ok(WaitFocusMoved(Window, SUBFOLDERS, SUBFOLDERS - 21, &Left), "Page Up left the focus on item %d\n", Left.Focused);
    trace("before back: focused %d, selected %d, top %d\n", Left.Focused, Left.Selected, Left.Top);
    Press(VK_RETURN, 0, 0);
    ok(Left.Focused >= 0 && Left.Focused < SUBFOLDERS, "No focused item to open, %d\n", Left.Focused);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"d%02d", max(Left.Focused, 0));
    ok(WaitTitle(Window, Path), "Enter did not open %S\n", Path);
    ok(WaitListFocus(Window, 0, &State), "The view of %S did not take the focus\n", Path);
    Press(VK_BACK, 0, 0);
    ok(WaitTitle(Window, FOLDER_NAME), "Backspace did not return to the folder\n");
    WaitView(Window, SUBFOLDERS, Left.Focused, &State);
    trace("after back: focused %d, selected %d, top %d\n", State.Focused, State.Selected, State.Top);
    ok(State.Focused == Left.Focused, "Back: focused item %d, expected %d\n", State.Focused, Left.Focused);
    ok(State.Selected == Left.Selected, "Back: selected item %d, expected %d\n", State.Selected, Left.Selected);
    ok(State.Top == Left.Top, "Back: top item %d, expected %d\n", State.Top, Left.Top);

    PostMessageW(Window, WM_CLOSE, 0, 0);
    for (Try = 0; Try < 100 && IsWindow(Window); Try++)
        Sleep(20);
    Cleanup();
}

static BOOL
IsLiveIcon(HICON Icon)
{
    ICONINFO Info;

    if (!Icon || !GetIconInfo(Icon, &Info))
        return FALSE;
    DeleteObject(Info.hbmMask);
    if (Info.hbmColor)
        DeleteObject(Info.hbmColor);
    return TRUE;
}

static HICON
GetFolderIcon(HWND Window, WPARAM Kind)
{
    DWORD_PTR Result;
    BOOL Sent = SendMessageTimeoutW(Window, WM_GETICON, Kind, 0, SMTO_ABORTIFHUNG, 3000, &Result) != 0;
    ok(Sent, "WM_GETICON timed out for kind %u\n", (UINT)Kind);
    if (!Sent)
        return NULL;
    return (HICON)Result;
}

static BOOL
FolderNavigationComplete(IShellWindows *Windows, HWND Window)
{
    LONG Count, Index;
    VARIANT Item;

    if (FAILED(IShellWindows_get_Count(Windows, &Count)))
        return FALSE;
    VariantInit(&Item);
    V_VT(&Item) = VT_I4;
    for (Index = 0; Index < Count; ++Index)
    {
        IDispatch *Dispatch = NULL;
        IWebBrowser2 *Browser;
        SHANDLE_PTR Handle;
        READYSTATE State;
        BOOL Ready;

        V_I4(&Item) = Index;
        if (FAILED(IShellWindows_Item(Windows, Item, &Dispatch)) || !Dispatch)
            continue;
        if (FAILED(IDispatch_QueryInterface(Dispatch, &IID_IWebBrowser2, (void **)&Browser)))
        {
            IDispatch_Release(Dispatch);
            continue;
        }
        IDispatch_Release(Dispatch);
        Ready = IWebBrowser2_get_HWND(Browser, &Handle) == S_OK && (HWND)Handle == Window &&
                IWebBrowser2_get_ReadyState(Browser, &State) == S_OK && State == READYSTATE_COMPLETE;
        IWebBrowser2_Release(Browser);
        if (Ready)
            return TRUE;
    }
    return FALSE;
}

static BOOL
WaitForFolderNavigation(HWND Window)
{
    IShellWindows *Windows;
    BOOL Ready = FALSE;
    DWORD Start = GetTickCount();

    /* On LiberNT the caption is assigned after OnCreate has set both icons.
     * Windows can publish the caption before the initial navigation finishes. */
    if (is_reactos())
        return TRUE;
    if (FAILED(CoInitialize(NULL)))
        return FALSE;
    if (SUCCEEDED(CoCreateInstance(&CLSID_ShellWindows, NULL, CLSCTX_LOCAL_SERVER,
                                   &IID_IShellWindows, (void **)&Windows)))
    {
        do
        {
            Ready = FolderNavigationComplete(Windows, Window);
            if (!Ready)
                Sleep(20);
        } while (!Ready && GetTickCount() - Start < 5000);
        IShellWindows_Release(Windows);
    }
    CoUninitialize();
    return Ready;
}

static HICON
WaitForFolderIcon(HWND Window)
{
    DWORD Start = GetTickCount();
    DWORD Elapsed;
    DWORD_PTR Result;

    /* UpdateWindowIcon sets ICON_BIG last. Windows 11 can leave ICON_SMALL
     * unset, so wait for a usable large icon before changing either slot. */
    while ((Elapsed = GetTickCount() - Start) < 3000)
    {
        if (!SendMessageTimeoutW(Window, WM_GETICON, ICON_BIG, 0,
                                 SMTO_ABORTIFHUNG, 3000 - Elapsed, &Result))
            break;
        if (IsLiveIcon((HICON)Result))
            return (HICON)Result;
        Sleep(10);
    }
    return NULL;
}

static BOOL
DetachCallerIcon(HWND Window, DWORD ThreadId, HICON Caller)
{
    DWORD_PTR Result;

    if (GetWindowThreadProcessId(Window, NULL) != ThreadId)
        return TRUE;

    /* A timed-out query is not evidence that the icon slot is empty. */
    if (!SendMessageTimeoutW(Window, WM_GETICON, ICON_SMALL, 0,
                             SMTO_ABORTIFHUNG, 3000, &Result))
        return FALSE;
    if ((HICON)Result != Caller)
        return TRUE;

    if (!SendMessageTimeoutW(Window, WM_SETICON, ICON_SMALL, 0,
                             SMTO_ABORTIFHUNG, 3000, &Result))
        return FALSE;
    return SendMessageTimeoutW(Window, WM_GETICON, ICON_SMALL, 0,
                               SMTO_ABORTIFHUNG, 3000, &Result) && (HICON)Result != Caller;
}

START_TEST(FolderIcons)
{
    WCHAR Temp[MAX_PATH], Folder[MAX_PATH], Name[64], Title[MAX_PATH];
    HWND Window = NULL;
    HICON Small = NULL, Large = NULL, Caller = NULL;
    DWORD_PTR Result;
    HANDLE Thread;
    DWORD Wait, Length, ThreadId;
    BOOL Posted;
    INT Try;

    StringCchPrintfW(Name, ARRAYSIZE(Name), L"FolderIcons-%lu-%lu", GetCurrentProcessId(), GetTickCount());
    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Length || Length >= ARRAYSIZE(Temp) ||
        FAILED(StringCchPrintfW(Folder, ARRAYSIZE(Folder), L"%s%s", Temp, Name)) ||
        !CreateDirectoryW(Folder, NULL))
    {
        skip("Cannot create the test folder\n");
        return;
    }

    ShellExecuteW(NULL, L"open", Folder, NULL, NULL, SW_SHOWNORMAL);
    for (Try = 0; Try < WAIT_TRIES && !Window; Try++)
    {
        while ((Window = FindWindowExW(NULL, Window, L"CabinetWClass", NULL)) != NULL)
        {
            if (IsWindowVisible(Window) && GetWindowTextW(Window, Title, ARRAYSIZE(Title)) && wcsstr(Title, Name))
                break;
        }
        if (!Window)
            Sleep(20);
    }
    ok(Window != NULL, "The test folder did not open\n");
    if (Window)
    {
        ThreadId = GetWindowThreadProcessId(Window, NULL);
        Thread = OpenThread(SYNCHRONIZE, FALSE, ThreadId);
        if (!WaitForFolderNavigation(Window))
        {
            ok(FALSE, "Initial folder navigation did not complete\n");
            goto CloseFolder;
        }
        Large = WaitForFolderIcon(Window);
        ok(Large != NULL, "Initial folder icon setup timed out\n");
        if (!Large)
            goto CloseFolder;
        Small = GetFolderIcon(Window, ICON_SMALL);
        /* Windows 11 can return a non-icon value for ICON_SMALL. */
        if (!IsLiveIcon(Small))
            trace("No live initial small icon (%p)\n", Small);

        Caller = CopyIcon(LoadIcon(NULL, IDI_INFORMATION));
        ok(Caller != NULL, "Cannot copy the caller icon\n");
        if (Caller)
        {
            BOOL Installed = SendMessageTimeoutW(Window, WM_SETICON, ICON_SMALL, (LPARAM)Caller,
                                                 SMTO_ABORTIFHUNG, 3000, &Result) != 0;
            if (Installed)
                Installed = GetFolderIcon(Window, ICON_SMALL) == Caller;
            ok(Installed, "Could not install the caller icon\n");
            if (Installed)
            {
                BOOL Refreshed = SendMessageTimeoutW(Window, WM_THEMECHANGED, 0, 0,
                                                     SMTO_ABORTIFHUNG, 3000, &Result) != 0;
                ok(Refreshed, "Folder icon refresh timed out\n");
                Small = GetFolderIcon(Window, ICON_SMALL);
                Large = GetFolderIcon(Window, ICON_BIG);
                /* Windows can keep the caller icon across a theme change. */
                if (Small == Caller || !IsLiveIcon(Small))
                {
                    trace("No replacement small icon (%p, caller %p)\n", Small, Caller);
                    Small = NULL;
                }
                ok(IsLiveIcon(Large), "Missing large icon after refresh\n");
                ok(IsLiveIcon(Caller), "Folder destroyed the caller icon during refresh\n");
            }
        }

CloseFolder:
        /* The folder object is released after the window's message loop exits. */
        Posted = PostMessageW(Window, WM_CLOSE, 0, 0);
        ok(Posted, "Cannot post WM_CLOSE, error %lu\n", GetLastError());
        Wait = Posted && Thread ? WaitForSingleObject(Thread, 10000) : WAIT_FAILED;
        if (Thread)
            CloseHandle(Thread);
        if (Posted)
            ok(Wait == WAIT_OBJECT_0, "Folder thread wait returned %#lx\n", Wait);
        if (Wait != WAIT_OBJECT_0)
        {
            if (Caller)
            {
                BOOL Detached = DetachCallerIcon(Window, ThreadId, Caller);
                ok(Detached, "Cannot confirm caller icon removal\n");
                if (Detached)
                    DestroyIcon(Caller);
            }
            goto Cleanup;
        }

        if (Caller)
        {
            ok(IsLiveIcon(Caller), "Folder destroyed the caller icon on close\n");
            DestroyIcon(Caller);
        }
        if (Small && Small != Caller)
            ok(!IsLiveIcon(Small), "Small folder icon %p survived close\n", Small);
        ok(!IsLiveIcon(Large), "Large folder icon %p survived close\n", Large);
    }

Cleanup:
    RemoveDirectoryW(Folder);
}
