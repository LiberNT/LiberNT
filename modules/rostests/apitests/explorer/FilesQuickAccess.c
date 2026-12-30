/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the navigation pane rows and the navigation buttons of a folder window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <libernt/lnttheme.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <libernt/shlguid_undoc.h>
#include <ntddstor.h>

#define IDC_CABINET_NAVBAR 103
#define QUICK_ACCESS L"shell:::{679F85CB-0220-4080-B29B-5540CC05AAB6}"

typedef HRESULT(WINAPI *PFN_APPLY)(PCWSTR);
typedef HRESULT(WINAPI *PFN_CLEAR)(VOID);

typedef struct _PANE_ROOT
{
    WCHAR Text[MAX_PATH];
    int Children;
    HTREEITEM Item;
    BOOL Expanded;
} PANE_ROOT;

static HWND PaneRoot;
static WCHAR PaneTitle[MAX_PATH];
static HWND WatchedWindow;

static BOOL CALLBACK
FindTreeChild(HWND Window, LPARAM Param)
{
    WCHAR Class[32];

    if (IsWindowVisible(Window) && GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpW(Class, WC_TREEVIEWW))
    {
        *(HWND *)Param = Window;
        return FALSE;
    }
    return TRUE;
}

static HWND
PaneTree(HWND Root)
{
    HWND Tree = NULL;

    if (Root)
        EnumChildWindows(Root, FindTreeChild, (LPARAM)&Tree);
    return Tree;
}

static VOID CALLBACK
PaneEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[32], Title[MAX_PATH];
    INT Length = lstrlenW(PaneTitle);

    UNREFERENCED_PARAMETER(Hook);
    UNREFERENCED_PARAMETER(Child);
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(Time);
    if (!Window)
        return;
    if (PaneRoot)
    {
        if (GetAncestor(Window, GA_ROOT) == PaneRoot)
            PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
        return;
    }
    if (Event != EVENT_OBJECT_NAMECHANGE || Object != OBJID_WINDOW || !Length || !GetClassNameW(Window, Class, _countof(Class)) ||
        lstrcmpW(Class, L"CabinetWClass") || !GetWindowTextW(Window, Title, _countof(Title)) ||
        CompareStringW(LOCALE_INVARIANT, 0, Title, min(Length, lstrlenW(Title)), PaneTitle, Length) != CSTR_EQUAL)
        return;
    PaneRoot = Window;
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static BOOL
PaneName(PCWSTR Parsing, PWSTR Name, UINT Length)
{
    PIDLIST_ABSOLUTE Pidl = NULL;
    PWSTR Text = NULL;
    BOOL Found = FALSE;

    Name[0] = UNICODE_NULL;
    if (SUCCEEDED(SHParseDisplayName(Parsing, NULL, &Pidl, 0, NULL)) &&
        SUCCEEDED(SHGetNameFromIDList(Pidl, SIGDN_NORMALDISPLAY, &Text)))
    {
        lstrcpynW(Name, Text, Length);
        Found = Name[0] != UNICODE_NULL;
    }
    CoTaskMemFree(Text);
    CoTaskMemFree(Pidl);
    return Found;
}

static BOOL
KnownName(REFKNOWNFOLDERID Id, PWSTR Name, UINT Length)
{
    PIDLIST_ABSOLUTE Pidl = NULL;
    PWSTR Text = NULL;
    BOOL Found = FALSE;

    Name[0] = UNICODE_NULL;
    if (SUCCEEDED(SHGetKnownFolderIDList(Id, 0, NULL, &Pidl)) &&
        SUCCEEDED(SHGetNameFromIDList(Pidl, SIGDN_NORMALDISPLAY, &Text)))
    {
        lstrcpynW(Name, Text, Length);
        Found = Name[0] != UNICODE_NULL;
    }
    CoTaskMemFree(Text);
    CoTaskMemFree(Pidl);
    return Found;
}

static UINT
ReadRoots(HWND Tree, PANE_ROOT *Roots, UINT Limit, BOOL RequireComplete)
{
    struct
    {
        TVITEMW Item;
        WCHAR Text[MAX_PATH];
    } Local, *Remote;
    DWORD Process = 0;
    HANDLE Handle;
    HTREEITEM Item, Parent;
    SIZE_T Done;
    UINT Count = 0;

    if (!GetWindowThreadProcessId(Tree, &Process))
        return 0;
    Handle = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE, FALSE, Process);
    if (!Handle)
        return 0;
    Remote = VirtualAllocEx(Handle, NULL, sizeof(*Remote), MEM_COMMIT, PAGE_READWRITE);
    Item = TreeView_GetFirstVisible(Tree);
    Parent = Item ? TreeView_GetParent(Tree, Item) : NULL;
    Item = Parent ? TreeView_GetChild(Tree, Parent) : TreeView_GetRoot(Tree);
    for (; Remote && Item && Count < Limit; Item = TreeView_GetNextSibling(Tree, Item))
    {
        ZeroMemory(&Local, sizeof(Local));
        Local.Item.mask = TVIF_TEXT | TVIF_CHILDREN | TVIF_STATE;
        Local.Item.stateMask = TVIS_EXPANDED;
        Local.Item.hItem = Item;
        Local.Item.pszText = Remote->Text;
        Local.Item.cchTextMax = _countof(Local.Text);
        if (!WriteProcessMemory(Handle, Remote, &Local, sizeof(Local), &Done) || Done != sizeof(Local) ||
            !SendMessageW(Tree, TVM_GETITEMW, 0, (LPARAM)&Remote->Item) ||
            !ReadProcessMemory(Handle, Remote, &Local, sizeof(Local), &Done) || Done != sizeof(Local))
            break;
        Local.Text[_countof(Local.Text) - 1] = UNICODE_NULL;
        lstrcpynW(Roots[Count].Text, Local.Text, _countof(Roots[Count].Text));
        Roots[Count].Children = Local.Item.cChildren;
        Roots[Count].Item = Item;
        Roots[Count].Expanded = (Local.Item.state & TVIS_EXPANDED) != 0;
        Count++;
    }
    if (Remote)
        VirtualFreeEx(Handle, Remote, 0, MEM_RELEASE);
    CloseHandle(Handle);
    /* A non-NULL item means that a read failed or the rows did not fit. */
    return RequireComplete && (Item || !IsWindow(Tree)) ? 0 : Count;
}

typedef struct _ROOT_SNAPSHOT
{
    LONG References;
    HWND Tree;
    UINT Count;
    PANE_ROOT Rows[48];
} ROOT_SNAPSHOT;

static void
ReleaseSnapshot(ROOT_SNAPSHOT *Snapshot)
{
    if (!InterlockedDecrement(&Snapshot->References))
        HeapFree(GetProcessHeap(), 0, Snapshot);
}

static DWORD WINAPI
ReadSnapshot(void *Parameter)
{
    ROOT_SNAPSHOT *Snapshot = Parameter;

    Snapshot->Count = ReadRoots(Snapshot->Tree, Snapshot->Rows, _countof(Snapshot->Rows), TRUE);
    ReleaseSnapshot(Snapshot);
    return 0;
}

/* Let the sender retain the remote TVITEM until the tree finishes with it,
 * even when the drive test has to leave the wait and restore the letter. */
static UINT
ReadRootsBounded(HWND Tree, PANE_ROOT *Rows, UINT Limit, DWORD Timeout)
{
    ROOT_SNAPSHOT *Snapshot;
    HANDLE Thread;
    UINT Count = 0;

    Snapshot = HeapAlloc(GetProcessHeap(), 0, sizeof(*Snapshot));
    if (!Snapshot)
        return 0;
    Snapshot->References = 2;
    Snapshot->Tree = Tree;
    Snapshot->Count = 0;
    Thread = CreateThread(NULL, 0, ReadSnapshot, Snapshot, 0, NULL);
    if (!Thread)
    {
        HeapFree(GetProcessHeap(), 0, Snapshot);
        return 0;
    }
    if (WaitForSingleObject(Thread, Timeout) == WAIT_OBJECT_0 && Snapshot->Count <= Limit)
    {
        Count = Snapshot->Count;
        CopyMemory(Rows, Snapshot->Rows, Count * sizeof(*Rows));
    }
    CloseHandle(Thread);
    ReleaseSnapshot(Snapshot);
    return Count;
}

static int
FindRoot(const PANE_ROOT *Roots, UINT Count, PCWSTR Name, UINT Start)
{
    for (UINT i = Start; Name[0] && i < Count; i++)
    {
        if (!lstrcmpW(Roots[i].Text, Name))
            return (int)i;
    }
    return -1;
}

static BOOL
PaneComplete(HWND Root, PCWSTR Home, PCWSTR Network)
{
    static PANE_ROOT Rows[48];
    HWND Tree = PaneTree(Root);
    UINT Count = Tree ? ReadRoots(Tree, Rows, _countof(Rows), FALSE) : 0;

    return Count && (!Network[0] || FindRoot(Rows, Count, Network, 0) >= 0) &&
           (!Home[0] || FindRoot(Rows, Count, Home, 0) >= 0);
}

static HWND
OpenPaneWindow(PCWSTR Folder)
{
    WCHAR Home[MAX_PATH], Network[MAX_PATH];
    HWINEVENTHOOK Hook;
    MSG Message;

    PaneRoot = NULL;
    if (!PaneName(Folder, PaneTitle, _countof(PaneTitle)))
        return NULL;
    PaneName(QUICK_ACCESS, Home, _countof(Home));
    KnownName(&FOLDERID_NetworkFolder, Network, _countof(Network));
    Hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_NAMECHANGE, NULL, PaneEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "The folder window could not be watched\n");
    if (!Hook)
        return NULL;
    ShellExecuteW(NULL, L"open", L"explorer.exe", Folder, NULL, SW_SHOWNORMAL);
    while (!(PaneRoot && PaneComplete(PaneRoot, Home, Network)) && GetMessageW(&Message, NULL, 0, 0))
        DispatchMessageW(&Message);
    UnhookWinEvent(Hook);
    if (PaneRoot)
        SendMessageW(PaneRoot, WM_NULL, 0, 0);
    return PaneRoot;
}

static BOOL
RemoteItemRect(HWND Control, UINT Index, HTREEITEM Item, RECT *Rect)
{
    DWORD Process = 0;
    HANDLE Handle;
    RECT *Remote;
    SIZE_T Done = 0;
    BOOL Found = FALSE;

    if (!GetWindowThreadProcessId(Control, &Process))
        return FALSE;
    Handle = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | (Item ? PROCESS_VM_WRITE : 0), FALSE, Process);
    if (!Handle)
        return FALSE;
    Remote = VirtualAllocEx(Handle, NULL, sizeof(*Rect), MEM_COMMIT, PAGE_READWRITE);
    if (Remote)
    {
        Found = (!Item || WriteProcessMemory(Handle, Remote, &Item, sizeof(Item), &Done)) &&
                SendMessageW(Control, Item ? TVM_GETITEMRECT : TB_GETITEMRECT, Index, (LPARAM)Remote) &&
                ReadProcessMemory(Handle, Remote, Rect, sizeof(*Rect), &Done) && Done == sizeof(*Rect);
        VirtualFreeEx(Handle, Remote, 0, MEM_RELEASE);
    }
    CloseHandle(Handle);
    if (Found && !Item)
        MapWindowPoints(Control, GetAncestor(Control, GA_ROOT), (POINT *)Rect, 2);
    return Found;
}

static HWND
OpenDefaultWindow(PWSTR Folder, PWSTR Previous, UINT PreviousLength, PFN_APPLY *pApply, PFN_CLEAR *pClear)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    DWORD Size = PreviousLength * sizeof(WCHAR);
    WCHAR Temp[MAX_PATH];

    *pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    *pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    Previous[0] = UNICODE_NULL;
    if (*pApply && *pClear)
    {
        if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous,
                         &Size) != ERROR_SUCCESS)
            Previous[0] = UNICODE_NULL;
        ok((*pClear)() == S_OK, "The theme selection could not be cleared\n");
    }
    GetTempPathW(_countof(Temp), Temp);
    wsprintfW(Folder, L"%slntquickpane", Temp);
    CreateDirectoryW(Folder, NULL);
    return OpenPaneWindow(Folder);
}

static VOID
CloseDefaultWindow(HWND Window, PCWSTR Folder, PCWSTR Previous, PFN_APPLY pApply, PFN_CLEAR pClear)
{
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    if (pApply && pClear)
    {
        if (Previous[0])
            pApply(Previous);
        else
            pClear();
    }
    RemoveDirectoryW(Folder);
}

START_TEST(FilesQuickAccessPane)
{
    static const KNOWNFOLDERID *const Pins[] =
    {
        &FOLDERID_Desktop, &FOLDERID_Downloads, &FOLDERID_Documents, &FOLDERID_Pictures, &FOLDERID_Music,
        &FOLDERID_Videos
    };
    WCHAR Folder[MAX_PATH], Previous[MAX_PATH], Name[MAX_PATH], Drive[MAX_PATH];
    PANE_ROOT Roots[48];
    PFN_APPLY pApply;
    PFN_CLEAR pClear;
    HWND Window, Tree = NULL;
    UINT Count, Height;
    int Index, Last = 0;
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok(hr == S_OK, "CoInitialize failed (0x%lx)\n", hr);
    Window = OpenDefaultWindow(Folder, Previous, _countof(Previous), &pApply, &pClear);
    ok(Window != NULL, "The folder window did not open\n");
    Tree = PaneTree(Window);
    ok(Tree != NULL, "The navigation pane has no tree\n");
    if (!Tree)
        goto Done;
    Height = (UINT)SendMessageW(Tree, TVM_GETITEMHEIGHT, 0, 0);
    ok(Height == (UINT)MulDiv(32, GetDpiForWindow(Tree), 96), "Navigation rows are %u pixels tall instead of 32\n",
       Height);
    Count = ReadRoots(Tree, Roots, _countof(Roots), FALSE);
    ok(Count > 0, "The navigation pane lists no rows\n");
    ok(PaneName(QUICK_ACCESS, Name, _countof(Name)), "Quick access has no name\n");
    ok(Count > 0 && !lstrcmpW(Roots[0].Text, Name), "The first navigation row is '%S' instead of '%S'\n",
       Count ? Roots[0].Text : L"(none)", Name);
    for (UINT i = 0; i < _countof(Pins); i++)
    {
        KnownName(Pins[i], Name, _countof(Name));
        Index = FindRoot(Roots, Count, Name, Last + 1);
        ok(Index > Last, "The pinned folder '%S' is not a navigation row after row %d\n", Name, Last);
        if (Index > Last)
            Last = Index;
    }
    KnownName(&FOLDERID_ComputerFolder, Name, _countof(Name));
    Index = FindRoot(Roots, Count, Name, Last + 1);
    ok(Index > Last, "'%S' does not follow the pinned folders\n", Name);
    ok(Index < 0 || Roots[Index].Children, "'%S' cannot be expanded\n", Name);
    KnownName(&FOLDERID_RecycleBinFolder, Name, _countof(Name));
    ok(FindRoot(Roots, Count, Name, 0) < 0, "'%S' is a navigation row\n", Name);
    ok(GetSystemWindowsDirectoryW(Drive, _countof(Drive)) >= 3, "The system drive is unknown\n");
    Drive[3] = UNICODE_NULL;
    ok(PaneName(Drive, Name, _countof(Name)), "The system drive '%S' has no name\n", Drive);
    ok(FindRoot(Roots, Count, Name, 0) < 0, "The system drive '%S' is a navigation row\n", Name);
    for (UINT i = 0; i < Count; i++)
        trace("Navigation row %u: '%S' children %d\n", i, Roots[i].Text, Roots[i].Children);

Done:
    CloseDefaultWindow(Window, Folder, Previous, pApply, pClear);
    CoUninitialize();
}

static BOOL
PinFolder(PCWSTR Path, BOOL Pin)
{
    IShellItem *Item = NULL;
    IShellItemArray *Items = NULL;
    IExecuteCommand *Command = NULL;
    IObjectWithSelection *Selection = NULL;
    HRESULT hr = SHCreateItemFromParsingName(Path, NULL, &IID_IShellItem, (void **)&Item);

    if (SUCCEEDED(hr))
        hr = SHCreateShellItemArrayFromShellItem(Item, &IID_IShellItemArray, (void **)&Items);
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(Pin ? &CLSID_PinToFrequentCommand : &CLSID_UnpinFromFrequentCommand, NULL,
                              CLSCTX_INPROC_SERVER, &IID_IExecuteCommand, (void **)&Command);
    if (SUCCEEDED(hr))
        hr = IExecuteCommand_QueryInterface(Command, &IID_IObjectWithSelection, (void **)&Selection);
    if (SUCCEEDED(hr))
        hr = IObjectWithSelection_SetSelection(Selection, Items);
    if (SUCCEEDED(hr))
        hr = IExecuteCommand_Execute(Command);
    if (Selection)
        IObjectWithSelection_Release(Selection);
    if (Command)
        IExecuteCommand_Release(Command);
    if (Items)
        IShellItemArray_Release(Items);
    if (Item)
        IShellItem_Release(Item);
    ok(hr == S_OK, "Pin command (%d) for '%S' failed with %#lx\n", Pin, Path, hr);
    return hr == S_OK;
}

static BOOL
CheckPinOrder(HWND Tree, PCWSTR First, PCWSTR Second, RECT *Rows)
{
    PANE_ROOT Roots[48];
    UINT Count = ReadRoots(Tree, Roots, _countof(Roots), TRUE);
    int A = FindRoot(Roots, Count, First, 0), B = FindRoot(Roots, Count, Second, 0);
    BOOL Ordered = A >= 0 && (Rows ? B == A + 1 : B == -1);

    ok(Ordered, "Pins '%S' and '%S' at %d and %d (%u roots), expected %s\n",
       First, Second, A, B, Count, Rows ? "adjacent in order" : "only the first");
    if (!Ordered || !Rows)
        return Ordered;
    TreeView_EnsureVisible(Tree, Roots[B].Item);
    BOOL Found = RemoteItemRect(Tree, 0, Roots[A].Item, &Rows[0]) && RemoteItemRect(Tree, 0, Roots[B].Item, &Rows[1]);
    ok(Found, "Could not read the pinned row rectangles\n");
    return Found;
}

static HWND
ReopenPane(HWND *Window, PCWSTR Folder)
{
    SendMessageW(*Window, WM_CLOSE, 0, 0);
    *Window = OpenPaneWindow(Folder);
    return PaneTree(*Window);
}

static VOID
PinGesture(HWND Tree, int X, int From, int To, BOOL Cancel)
{
    SendMessageW(Tree, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(X, From));
    if (From != To)
        SendMessageW(Tree, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(X, To));
    if (Cancel)
        SendMessageW(Tree, WM_KEYDOWN, VK_ESCAPE, 0);
    SendMessageW(Tree, WM_LBUTTONUP, 0, MAKELPARAM(X, To));
}

START_TEST(FilesNavPins)
{
    WCHAR Temp[MAX_PATH], Paths[2][MAX_PATH], Names[2][MAX_PATH], Folder[MAX_PATH], Previous[MAX_PATH];
    PFN_APPLY pApply;
    PFN_CLEAR pClear;
    HWND Window = NULL, Tree;
    RECT Rows[2], Client;
    int Height, Label, Pin, Top, Bottom;
    UINT Created = 0;
    HRESULT hr = CoInitialize(NULL);

    ok(SUCCEEDED(hr), "CoInitialize failed with %#lx\n", hr);
    if (FAILED(hr))
        return;
    if (!GetTempPathW(_countof(Temp), Temp))
        goto Cleanup;
    for (UINT i = 0; i < 2; ++i)
    {
        if (!GetTempFileNameW(Temp, L"nav", 0, Paths[i]) || !DeleteFileW(Paths[i]) || !CreateDirectoryW(Paths[i], NULL))
            goto Cleanup;
        ++Created;
        if (!PaneName(Paths[i], Names[i], MAX_PATH) || !PinFolder(Paths[i], TRUE))
            goto Cleanup;
    }
    Window = OpenDefaultWindow(Folder, Previous, _countof(Previous), &pApply, &pClear);
    Tree = PaneTree(Window);
    ok(Tree != NULL, "No navigation tree\n");
    if (!Tree || !CheckPinOrder(Tree, Names[0], Names[1], Rows))
        goto Close;
    GetClientRect(Tree, &Client);
    Height = TreeView_GetItemHeight(Tree);
    Pin = Client.right - Height / 4;
    Label = Client.right / 2;
    Top = Rows[0].bottom - Height / 2;
    Bottom = Rows[1].bottom - Height / 2;
    ok(Top >= 0 && Bottom < Client.bottom, "Test pins outside the pane (%d, %d)\n", Top, Bottom);
    if (Top < 0 || Bottom >= Client.bottom)
        goto Close;

    PinGesture(Tree, Pin, Bottom, Top, TRUE);
    CheckPinOrder(Tree, Names[0], Names[1], Rows);
    PinGesture(Tree, Label, Bottom, Top, FALSE);
    Tree = ReopenPane(&Window, Folder);
    if (CheckPinOrder(Tree, Names[1], Names[0], Rows))
    {
        PinGesture(Tree, Pin, Top, Bottom, FALSE);
        Tree = ReopenPane(&Window, Folder);
    }
    if (CheckPinOrder(Tree, Names[0], Names[1], Rows))
    {
        PinGesture(Tree, Pin, Bottom, Bottom, FALSE);
        Tree = ReopenPane(&Window, Folder);
        CheckPinOrder(Tree, Names[0], Names[1], NULL);
    }
Close:
    CloseDefaultWindow(Window, Folder, Previous, pApply, pClear);
Cleanup:
    ok(Window != NULL, "Could not set up test pins, error %lu\n", GetLastError());
    while (Created)
    {
        --Created;
        PinFolder(Paths[Created], FALSE);
        ok(RemoveDirectoryW(Paths[Created]), "Could not remove '%S'\n", Paths[Created]);
    }
    CoUninitialize();
}

START_TEST(FilesNavButtons)
{
    WCHAR Folder[MAX_PATH], Previous[MAX_PATH];
    PFN_APPLY pApply;
    PFN_CLEAR pClear;
    HWND Window, Bar, Address = NULL;
    RECT Button[4], Box;
    BOOL Found = TRUE;
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok(hr == S_OK, "CoInitialize failed (0x%lx)\n", hr);
    if (!IsThemeActive())
    {
        skip("No visual style is active\n");
        CoUninitialize();
        return;
    }
    Window = OpenDefaultWindow(Folder, Previous, _countof(Previous), &pApply, &pClear);
    ok(Window != NULL, "The folder window did not open\n");
    Bar = Window ? GetDlgItem(Window, IDC_CABINET_NAVBAR) : NULL;
    if (!Bar || !pApply)
    {
        skip("The navigation buttons are not a toolbar of this folder window\n");
        goto Done;
    }
    SetWindowPos(Window, NULL, 8, 8, 800, 600, SWP_NOZORDER | SWP_NOACTIVATE);
    for (UINT i = 0; i < _countof(Button); i++)
        Found = Found && RemoteItemRect(Bar, i, NULL, &Button[i]);
    ok(Found, "The navigation buttons could not be measured\n");
    if (Found)
    {
        for (UINT i = 0; i < _countof(Button); i++)
            ok(Button[i].right - Button[i].left == 32, "Navigation button %u is %ld pixels wide instead of 32\n", i,
               Button[i].right - Button[i].left);
        for (UINT i = 1; i < _countof(Button); i++)
            ok(Button[i].left - Button[i - 1].left == 48,
               "Navigation button %u starts %ld pixels after the previous one instead of 48\n", i,
               Button[i].left - Button[i - 1].left);
        ok(Button[0].left == 11, "The back button starts at %ld instead of 11\n", Button[0].left);
    }
    Address = FindWindowExW(Window, NULL, L"LiberNTExplorerAddressBand", NULL);
    ok(Address != NULL, "The address box is missing\n");
    if (Address && Found)
    {
        GetWindowRect(Address, &Box);
        MapWindowPoints(NULL, Window, (POINT *)&Box, 2);
        ok(Box.left == Button[3].right + 14,
           "The address box starts at %ld instead of 14 after the refresh button at %ld\n", Box.left,
           Button[3].right);
        for (UINT i = 0; i < _countof(Button); i++)
        {
            ok(Button[i].top == Box.top && Button[i].bottom == Box.bottom,
               "Navigation button %u spans %ld-%ld instead of the address box %ld-%ld\n", i, Button[i].top,
               Button[i].bottom, Box.top, Box.bottom);
        }
    }

Done:
    CloseDefaultWindow(Window, Folder, Previous, pApply, pClear);
    CoUninitialize();
}

static VOID CALLBACK
PaneChange(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    UNREFERENCED_PARAMETER(Hook);
    UNREFERENCED_PARAMETER(Event);
    UNREFERENCED_PARAMETER(Object);
    UNREFERENCED_PARAMETER(Child);
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(Time);
    if (Window && (Window == WatchedWindow || GetAncestor(Window, GA_ROOT) == WatchedWindow))
        PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static BOOL
WaitForRow(HWND Window, HWND Tree, PCWSTR Name, BOOL Present, PCWSTR Computer)
{
    PANE_ROOT Rows[48];
    HWINEVENTHOOK Hook;
    DWORD Process = 0;
    MSG Message;
    UINT Count = 0;
    const DWORD Timeout = 5000;
    DWORD Start = GetTickCount(), Elapsed;
    BOOL Done = FALSE;

    GetWindowThreadProcessId(Window, &Process);
    WatchedWindow = Window;
    Hook = SetWinEventHook(EVENT_MIN, EVENT_MAX, NULL, PaneChange, Process, 0, WINEVENT_OUTOFCONTEXT);
    if (!Hook)
    {
        WatchedWindow = NULL;
        return FALSE;
    }
    for (;;)
    {
        Elapsed = GetTickCount() - Start;
        if (Elapsed >= Timeout)
            break;
        Count = ReadRootsBounded(Tree, Rows, _countof(Rows), Timeout - Elapsed);
        if (!Count)
        {
            trace("Could not read a complete navigation tree while waiting for '%S'\n", Name);
            break;
        }
        Done = (FindRoot(Rows, Count, Name, 0) >= 0) == Present;
        Elapsed = GetTickCount() - Start;
        if (Done || Elapsed >= Timeout)
            break;
        if (MsgWaitForMultipleObjectsEx(0, NULL, Timeout - Elapsed, QS_ALLINPUT, MWMO_INPUTAVAILABLE) != WAIT_OBJECT_0)
            break;
        if (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            if (Message.message == WM_QUIT)
                break;
            DispatchMessageW(&Message);
        }
    }
    if (Count && Computer)
        ok(FindRoot(Rows, Count, Computer, 0) >= 0, "'%S' left the navigation pane\n", Computer);
    UnhookWinEvent(Hook);
    WatchedWindow = NULL;
    return Done;
}

static BOOL
GetDiskNumber(PCWSTR Path, DWORD *Number)
{
    STORAGE_DEVICE_NUMBER Storage;
    DWORD Returned;
    BOOL Success;
    HANDLE Handle = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);

    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = DeviceIoControl(Handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &Storage, sizeof(Storage), &Returned, NULL);
    CloseHandle(Handle);
    if (!Success || Returned != sizeof(Storage) || Storage.DeviceType != FILE_DEVICE_DISK)
        return FALSE;
    *Number = Storage.DeviceNumber;
    return TRUE;
}

static BOOL
StickVolume(PCWSTR Root, DWORD Disk)
{
    WCHAR Path[16];
    DWORD Number, Attributes;

    if (GetDriveTypeW(Root) != DRIVE_REMOVABLE)
        return FALSE;
    wsprintfW(Path, L"\\\\.\\%c:", Root[0]);
    if (!GetDiskNumber(Path, &Number) || Number != Disk)
        return FALSE;
    wsprintfW(Path, L"%c:\\HELLO.TXT", Root[0]);
    Attributes = GetFileAttributesW(Path);
    return Attributes != INVALID_FILE_ATTRIBUTES && !(Attributes & FILE_ATTRIBUTE_DIRECTORY);
}

static BOOL
FindStick(PWSTR Root, DWORD *Disk, WCHAR Index)
{
    WCHAR StickId[] = L"USB\\VID_46F4&PID_0001\\STICK01";
    WCHAR Id[MAX_DEVICE_ID_LEN], Interfaces[MAX_PATH], Candidate[] = L"D:\\";
    GUID DiskClass = GUID_DEVINTERFACE_DISK;
    DEVINST Device, Child;

    StickId[_countof(StickId) - 2] = Index;
    if (CM_Locate_DevNodeW(&Device, StickId, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS)
    {
        skip("No %S\n", StickId);
        return FALSE;
    }
    if (CM_Get_Child(&Child, Device, 0) != CR_SUCCESS ||
        CM_Get_Device_IDW(Child, Id, _countof(Id), 0) != CR_SUCCESS ||
        CM_Get_Device_Interface_ListW(&DiskClass, Id, Interfaces, _countof(Interfaces),
                                      CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS ||
        !Interfaces[0] || !GetDiskNumber(Interfaces, Disk))
    {
        ok(0, "Cannot identify the disk for %S\n", StickId);
        return FALSE;
    }

    Root[0] = 0;
    for (; Candidate[0] <= L'Z'; Candidate[0]++)
    {
        if (!StickVolume(Candidate, *Disk))
            continue;
        if (Root[0])
        {
            ok(0, "Multiple marked roots for %S on disk %lu\n", StickId, *Disk);
            return FALSE;
        }
        Root[0] = Candidate[0];
    }
    if (!Root[0])
    {
        skip("No removable root with HELLO.TXT for %S on disk %lu\n", StickId, *Disk);
        return FALSE;
    }
    trace("Selected %S on disk %lu at %S\n", StickId, *Disk, Root);
    return TRUE;
}

START_TEST(FilesNavDriveRemoved)
{
    WCHAR Folder[MAX_PATH], Previous[MAX_PATH], Name[MAX_PATH], Computer[MAX_PATH], Volume[MAX_PATH];
    WCHAR File[] = L"D:\\";
    PANE_ROOT Roots[48];
    PFN_APPLY pApply;
    PFN_CLEAR pClear;
    HWND Window = NULL, Tree;
    BOOL Removed = FALSE;
    DWORD Disk;
    BOOL Present, Valid, Gone;
    UINT Count;
    HRESULT hr;

    if (!FindStick(File, &Disk, L'1'))
        return;

    hr = CoInitialize(NULL);
    ok(hr == S_OK, "CoInitialize failed (0x%lx)\n", hr);
    ok(PaneName(File, Name, _countof(Name)), "The stick '%S' has no name\n", File);
    ok(KnownName(&FOLDERID_ComputerFolder, Computer, _countof(Computer)), "This PC has no name\n");
    Window = OpenDefaultWindow(Folder, Previous, _countof(Previous), &pApply, &pClear);
    ok(Window != NULL, "The folder window did not open\n");
    Tree = PaneTree(Window);
    ok(Tree != NULL, "The navigation pane has no tree\n");
    if (!Tree)
        goto Done;
    Count = ReadRootsBounded(Tree, Roots, _countof(Roots), 5000);
    Present = FindRoot(Roots, Count, Name, 0) >= 0;
    ok(Present, "The stick '%S' is not a navigation row\n", Name);
    if (!Present)
        goto Done;
    Valid = StickVolume(File, Disk);
    ok(Valid, "%S is not the expected removable volume on disk %lu\n", File, Disk);
    if (!Valid)
        goto Done;
    if (!GetVolumeNameForVolumeMountPointW(File, Volume, _countof(Volume)))
    {
        ok(0, "%S has no volume name: %lu\n", File, GetLastError());
        goto Done;
    }

    Removed = DeleteVolumeMountPointW(File);
    ok(Removed, "The letter of %S could not be removed: %lu\n", File, GetLastError());
    if (!Removed)
        goto Done;
    ok(!(GetLogicalDrives() & (1u << (File[0] - L'A'))), "The drive %S is still there\n", File);
    SHChangeNotify(SHCNE_DRIVEREMOVED, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, File, NULL);
    Gone = WaitForRow(Window, Tree, Name, FALSE, Computer);
    ok(Gone, "The navigation pane did not drop '%S' at %S\n", Name, File);

    Removed = !SetVolumeMountPointW(File, Volume);
    ok(!Removed, "The letter of %S could not be restored: %lu\n", File, GetLastError());
    if (Removed)
        goto Done;
    SHChangeNotify(SHCNE_DRIVEADD, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, File, NULL);
    ok(StickVolume(File, Disk), "%S did not return on disk %lu\n", File, Disk);
    if (Gone)
        ok(WaitForRow(Window, Tree, Name, TRUE, NULL), "The drive '%S' did not come back as a navigation row\n", Name);

Done:
    if (Removed)
    {
        Removed = !SetVolumeMountPointW(File, Volume);
        ok(!Removed, "Cleanup failed to restore %S: %lu\n", File, GetLastError());
        if (!Removed)
            SHChangeNotify(SHCNE_DRIVEADD, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, File, NULL);
    }
    CloseDefaultWindow(Window, Folder, Previous, pApply, pClear);
    CoUninitialize();
}

typedef struct _NAV_STICK
{
    WCHAR Root[4];
    DWORD Disk;
    WCHAR Volume[MAX_PATH];
    WCHAR Name[MAX_PATH];
    WCHAR Replacement[MAX_PATH];
} NAV_STICK;

static BOOL
IsMountedStick(PCWSTR Root, const NAV_STICK *Stick)
{
    WCHAR Volume[MAX_PATH];

    return StickVolume(Root, Stick->Disk) &&
           GetVolumeNameForVolumeMountPointW(Root, Volume, _countof(Volume)) &&
           !lstrcmpiW(Volume, Stick->Volume);
}

static void
NotifyReplacement(PCWSTR Root)
{
    SHChangeNotify(SHCNE_DRIVEREMOVED, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, Root, NULL);
    SHChangeNotify(SHCNE_DRIVEADD, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, Root, NULL);
}

static void
TestDriveReplacement(BOOL CheckExpanded)
{
    NAV_STICK Stick[2] = { { L"D:\\" }, { L"D:\\" } };
    WCHAR Folder[MAX_PATH], Previous[MAX_PATH], Computer[MAX_PATH];
    WCHAR Label[2][MAX_PATH], OtherRoot[] = L"D:\\", OtherName[MAX_PATH];
    DWORD OtherDisk;
    INT OtherIndex;
    BOOL Removed[2] = { FALSE, FALSE }, Swapped[2] = { FALSE, FALSE };
    PANE_ROOT Rows[48];
    PFN_APPLY pApply;
    PFN_CLEAR pClear;
    HWND Window, Tree;
    HRESULT hr;
    UINT Count, i;

    for (i = 0; i < 2; ++i)
    {
        if (!FindStick(Stick[i].Root, &Stick[i].Disk, L'1' + i))
            return;
        if (!GetVolumeNameForVolumeMountPointW(Stick[i].Root, Stick[i].Volume, _countof(Stick[i].Volume)) ||
            !GetVolumeInformationW(Stick[i].Root, Label[i], _countof(Label[i]), NULL, NULL, NULL, NULL, 0))
        {
            ok(0, "Cannot identify %S: %lu\n", Stick[i].Root, GetLastError());
            return;
        }
    }
    if (Stick[0].Disk == Stick[1].Disk || !lstrcmpiW(Stick[0].Volume, Stick[1].Volume) ||
        !Label[0][0] || !Label[1][0] || !lstrcmpiW(Label[0], Label[1]))
    {
        skip("Requires STICK01 and STICK02 with different disks, volumes and labels\n");
        return;
    }

    if (CheckExpanded && !FindStick(OtherRoot, &OtherDisk, L'3'))
        return;
    if (CheckExpanded && (OtherDisk == Stick[0].Disk || OtherDisk == Stick[1].Disk))
    {
        skip("STICK03 needs its own disk\n");
        return;
    }

    hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize failed (0x%lx)\n", hr);
    if (FAILED(hr))
        return;
    Window = OpenDefaultWindow(Folder, Previous, _countof(Previous), &pApply, &pClear);
    Tree = Window ? PaneTree(Window) : NULL;
    ok(Tree != NULL, "The navigation pane has no tree\n");
    if (!Tree)
        goto Done;
    if (!KnownName(&FOLDERID_ComputerFolder, Computer, _countof(Computer)))
    {
        ok(0, "This PC has no name\n");
        goto Done;
    }
    Count = ReadRootsBounded(Tree, Rows, _countof(Rows), 5000);
    for (i = 0; i < 2; ++i)
    {
        if (!PaneName(Stick[i].Root, Stick[i].Name, _countof(Stick[i].Name)) ||
            FindRoot(Rows, Count, Stick[i].Name, 0) < 0)
        {
            ok(0, "Missing initial row for %S\n", Stick[i].Root);
            goto Done;
        }
    }

    if (CheckExpanded)
    {
        DWORD_PTR Result;

        OtherIndex = PaneName(OtherRoot, OtherName, _countof(OtherName))
                         ? FindRoot(Rows, Count, OtherName, 0) : -1;
        if (OtherIndex < 0)
        {
            ok(0, "Missing control row for %S\n", OtherRoot);
            goto Done;
        }
        if (!Rows[OtherIndex].Expanded &&
            !SendMessageTimeoutW(Tree, TVM_EXPAND, TVE_EXPAND, (LPARAM)Rows[OtherIndex].Item,
                                 SMTO_ABORTIFHUNG, 5000, &Result))
        {
            ok(0, "Cannot expand %S\n", OtherName);
            goto Done;
        }
        Count = ReadRootsBounded(Tree, Rows, _countof(Rows), 5000);
        OtherIndex = FindRoot(Rows, Count, OtherName, 0);
        ok(OtherIndex >= 0 && Rows[OtherIndex].Expanded, "Control row '%S' did not expand\n", OtherName);
        if (OtherIndex < 0 || !Rows[OtherIndex].Expanded)
            goto Done;
    }

    /* The Shell can still return the old display name just after the exchange. */
    for (i = 0; i < 2; ++i)
    {
        WCHAR Letter[] = L"X:";
        PWSTR Position;

        Letter[0] = Stick[1 - i].Root[0];
        lstrcpyW(Stick[i].Replacement, Stick[1 - i].Name);
        Position = wcsstr(Stick[i].Replacement, Letter);
        if (!Position || !wcsstr(Stick[i].Replacement, Label[1 - i]))
        {
            skip("The drive row '%S' does not show both label and letter\n", Stick[i].Replacement);
            goto Done;
        }
        *Position = Stick[i].Root[0];
    }

    for (i = 0; i < 2; ++i)
    {
        if (!IsMountedStick(Stick[i].Root, &Stick[i]))
        {
            ok(0, "Unexpected volume at %S\n", Stick[i].Root);
            goto Done;
        }
        Removed[i] = DeleteVolumeMountPointW(Stick[i].Root);
        ok(Removed[i], "Cannot remove %S: %lu\n", Stick[i].Root, GetLastError());
        if (!Removed[i])
            goto Done;
    }
    for (i = 0; i < 2; ++i)
    {
        Swapped[i] = SetVolumeMountPointW(Stick[i].Root, Stick[1 - i].Volume);
        ok(Swapped[i], "Cannot replace %S: %lu\n", Stick[i].Root, GetLastError());
        if (!Swapped[i])
            goto Done;
    }

    /* Deliver both changes after the original set of letters is back. */
    for (i = 0; i < 2; ++i)
        NotifyReplacement(Stick[i].Root);
    for (i = 0; i < 2; ++i)
    {
        PCWSTR Name = Stick[i].Replacement;

        if (!IsMountedStick(Stick[i].Root, &Stick[1 - i]))
        {
            ok(0, "No distinct replacement for '%S' at %S\n", Stick[i].Name, Stick[i].Root);
            goto Done;
        }
        trace("Replaced '%S' with '%S'\n", Stick[i].Name, Name);
        if (!WaitForRow(Window, Tree, Name, TRUE, Computer))
        {
            ok(0, "The navigation pane did not replace '%S' with '%S'\n", Stick[i].Name, Name);
            goto Done;
        }
        Count = ReadRootsBounded(Tree, Rows, _countof(Rows), 5000);
        ok(FindRoot(Rows, Count, Name, 0) >= 0 && FindRoot(Rows, Count, Stick[i].Name, 0) < 0,
           "Expected '%S' instead of '%S'\n", Name, Stick[i].Name);
    }
    if (CheckExpanded)
    {
        OtherIndex = FindRoot(Rows, Count, OtherName, 0);
        ok(OtherIndex >= 0 && Rows[OtherIndex].Expanded, "Unchanged row '%S' lost its expansion\n", OtherName);
    }

Done:
    for (i = 0; i < 2; ++i)
    {
        if (Swapped[i])
            ok(IsMountedStick(Stick[i].Root, &Stick[1 - i]) && DeleteVolumeMountPointW(Stick[i].Root),
               "Cannot detach the replacement at %S\n", Stick[i].Root);
    }
    for (i = 0; i < 2; ++i)
    {
        if (!Removed[i])
            continue;
        ok(SetVolumeMountPointW(Stick[i].Root, Stick[i].Volume), "Cannot restore %S: %lu\n",
           Stick[i].Root, GetLastError());
        ok(IsMountedStick(Stick[i].Root, &Stick[i]), "Wrong disk after restoring %S\n", Stick[i].Root);
        NotifyReplacement(Stick[i].Root);
    }
    CloseDefaultWindow(Window, Folder, Previous, pApply, pClear);
    CoUninitialize();
}

START_TEST(FilesNavDriveReplaced)
{
    TestDriveReplacement(FALSE);
}

START_TEST(FilesNavDriveExpanded)
{
    TestDriveReplacement(TRUE);
}
