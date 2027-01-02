/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the menu extensions that copy and move items to a folder of the user's choice
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <strsafe.h>
#include <shlguid_undoc.h>
#include <undocshell.h>

#define FIRST 100
#define LAST_FOLDER L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\CopyMoveTo"

/* No dialog may stay open longer than this */
#define PATIENCE 20000

/* What the user does in the dialog, and what the dialog looked like. The user looks at the first folder and takes the second one */
struct USER
{
    PCWSTR Folders[2];
    BOOL Expected[2], Enabled[2];
    BOOL Seen, TooLate;
    WCHAR Caption[100], Button[100];
    HWND Dialog;
    UINT Step;
    WPARAM Changes, Needed;
};

static WCHAR Root[MAX_PATH], From[MAX_PATH], To[MAX_PATH], Other[MAX_PATH];
static USER *User;
static UINT LookMessage;

static BOOL CALLBACK FindTree(HWND Window, LPARAM Found)
{
    WCHAR Class[40];

    if (!GetClassNameW(Window, Class, _countof(Class)) || _wcsicmp(Class, WC_TREEVIEWW))
        return TRUE;
    *(HWND *)Found = Window;
    return FALSE;
}

static BOOL IsSelected(PCWSTR Folder)
{
    WCHAR Text[MAX_PATH] = L"";
    TVITEMW Item = { TVIF_TEXT };
    HWND Tree = NULL;

    EnumChildWindows(User->Dialog, FindTree, (LPARAM)&Tree);
    Item.hItem = Tree ? TreeView_GetSelection(Tree) : NULL;
    Item.pszText = Text;
    Item.cchTextMax = _countof(Text);
    return Item.hItem && SendMessageW(Tree, TVM_GETITEMW, 0, (LPARAM)&Item) && !_wcsicmp(Text, PathFindFileNameW(Folder));
}

static void GoOn(void)
{
    while (User->Step < _countof(User->Folders) && !User->Folders[User->Step])
        User->Step++;
    if (User->Step < _countof(User->Folders))
    {
        User->Needed = User->Changes + !IsSelected(User->Folders[User->Step]);
        SendMessageW(User->Dialog, BFFM_SETSELECTIONW, TRUE, (LPARAM)User->Folders[User->Step]);
        PostMessageW(User->Dialog, LookMessage, User->Changes, 1);
        return;
    }
    PostMessageW(User->Dialog, WM_COMMAND, User->Folders[1] && User->Enabled[1] ? IDOK : IDCANCEL, 0);
}

/*
 * The dialog posts the state of its button after another selection. What it had posted when the first look was asked for is there
 * at the second one, so the state counts when nothing came in between. Another state is waited for until the time is over.
 */
static void Look(WPARAM Changes, LPARAM Round)
{
    if (!Round)
    {
        User->Seen = TRUE;
        GetWindowTextW(User->Dialog, User->Caption, _countof(User->Caption));
        SendDlgItemMessageW(User->Dialog, IDOK, WM_GETTEXT, _countof(User->Button), (LPARAM)User->Button);
        GoOn();
        return;
    }
    if (User->Step >= _countof(User->Folders) || Changes != User->Changes || Changes < User->Needed ||
        !IsSelected(User->Folders[User->Step]))
        return;
    if (Round == 1)
    {
        PostMessageW(User->Dialog, LookMessage, Changes, 2);
        return;
    }
    User->Enabled[User->Step] = IsWindowEnabled(GetDlgItem(User->Dialog, IDOK));
    if (User->Enabled[User->Step] == User->Expected[User->Step])
    {
        User->Step++;
        GoOn();
    }
}

static LRESULT CALLBACK UserProc(HWND Dialog, UINT Message, WPARAM Wide, LPARAM Long, UINT_PTR Id, DWORD_PTR Context)
{
    LRESULT Result;

    if (Message == LookMessage)
    {
        Look(Wide, Long);
        return 0;
    }
    Result = DefSubclassProc(Dialog, Message, Wide, Long);
    if (Message == BFFM_ENABLEOK)
        PostMessageW(Dialog, LookMessage, ++User->Changes, 1);
    else if (Message == WM_NCDESTROY)
        RemoveWindowSubclass(Dialog, UserProc, Id);
    return Result;
}

static LRESULT CALLBACK OnActivate(int Code, WPARAM Wide, LPARAM Long)
{
    HWND Window = (HWND)Wide;
    WCHAR Class[20];

    if (Code == HCBT_ACTIVATE && !User->Dialog && GetClassNameW(Window, Class, _countof(Class)) && !wcscmp(Class, L"#32770") &&
        GetDlgItem(Window, IDOK) && SetWindowSubclass(Window, UserProc, 1, 0))
    {
        User->Dialog = Window;
        PostMessageW(Window, LookMessage, 0, 0);
    }
    return CallNextHookEx(NULL, Code, Wide, Long);
}

static BOOL CALLBACK CancelDialog(HWND Window, LPARAM Unused)
{
    WCHAR Class[20];

    if (IsWindowVisible(Window) && GetClassNameW(Window, Class, _countof(Class)) && !wcscmp(Class, L"#32770"))
        PostMessageW(Window, WM_COMMAND, IDCANCEL, 0);
    return TRUE;
}

/* The loop of every dialog of this thread comes here, whatever the user above does */
static void CALLBACK OnTooLate(HWND Window, UINT Message, UINT_PTR Id, DWORD Time)
{
    User->TooLate = TRUE;
    EnumThreadWindows(GetCurrentThreadId(), CancelDialog, 0);
}

static HRESULT Invoke(IContextMenu *Menu, void *Info, USER *Acting)
{
    HRESULT hr = E_ABORT;
    UINT_PTR Timer;
    HHOOK Hook;

    User = Acting;
    LookMessage = RegisterWindowMessageW(L"CopyMoveToMenuLook");
    Hook = SetWindowsHookExW(WH_CBT, OnActivate, NULL, GetCurrentThreadId());
    Timer = SetTimer(NULL, 0, PATIENCE, OnTooLate);
    ok(LookMessage && Hook && Timer, "message %u, hook %p, timer %Iu\n", LookMessage, Hook, (size_t)Timer);
    if (LookMessage && Hook && Timer)
        hr = Menu->InvokeCommand((LPCMINVOKECOMMANDINFO)Info);
    if (Timer)
        KillTimer(NULL, Timer);
    if (Hook)
        UnhookWindowsHookEx(Hook);
    ok(!User->TooLate, "a dialog was closed because the time was over, step %u\n", User->Step);
    return hr;
}

static void MakeFile(PCWSTR Folder, PCWSTR Name)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;

    PathCombineW(Path, Folder, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%S: error %lu\n", Path, GetLastError());
    CloseHandle(File);
}

/* A folder can do its work on a thread of its own */
static BOOL HasFile(PCWSTR Folder, PCWSTR Name, BOOL Expected)
{
    HANDLE Change = FindFirstChangeNotificationW(Folder, FALSE, FILE_NOTIFY_CHANGE_FILE_NAME);
    WCHAR Path[MAX_PATH];

    ok(Change != INVALID_HANDLE_VALUE, "%S: error %lu\n", Folder, GetLastError());
    PathCombineW(Path, Folder, Name);
    while (!PathFileExistsW(Path) != !Expected && Change != INVALID_HANDLE_VALUE)
    {
        if (WaitForSingleObject(Change, PATIENCE) != WAIT_OBJECT_0 || !FindNextChangeNotification(Change))
            break;
    }
    if (Change != INVALID_HANDLE_VALUE)
        FindCloseChangeNotification(Change);
    return PathFileExistsW(Path);
}

static HRESULT GetFiles(PCWSTR Folder, PCWSTR const *Names, UINT Count, IDataObject **Object)
{
    CComHeapPtr<ITEMIDLIST> Parent, Items[2];
    PCUITEMID_CHILD Children[2];
    WCHAR Path[MAX_PATH];
    HRESULT hr = SHParseDisplayName(Folder, NULL, &Parent, 0, NULL);

    for (UINT i = 0; i < Count && SUCCEEDED(hr); i++)
    {
        PathCombineW(Path, Folder, Names[i]);
        hr = SHParseDisplayName(Path, NULL, &Items[i], 0, NULL);
        if (SUCCEEDED(hr))
            Children[i] = (PCUITEMID_CHILD)ILFindLastID(Items[i]);
    }
    return SUCCEEDED(hr) ? SHCreateDataObject(Parent, Count, Children, NULL, IID_IDataObject, (void **)Object) : hr;
}

static HRESULT CreateMenuExtension(UINT Command, IContextMenu **Menu)
{
    HRESULT hr = CoCreateInstance(Command ? CLSID_MoveToMenu : CLSID_CopyToMenu, NULL, CLSCTX_INPROC_SERVER, IID_IContextMenu, (void **)Menu);

    ok(hr == S_OK, "command %u: %lx\n", Command, hr);
    return hr;
}

static void TestInterfaces(UINT Command)
{
    static const struct { const IID *Id; HRESULT Result; } Tests[] =
    {
        { &IID_IShellExtInit, S_OK }, { &IID_IObjectWithSite, S_OK }, { &IID_IFolderFilter, S_OK },
        { &IID_IContextMenu2, E_NOINTERFACE }, { &IID_IContextMenu3, E_NOINTERFACE }, { &IID_IPersist, E_NOINTERFACE },
    };
    CComPtr<IContextMenu> Menu;

    if (FAILED(CreateMenuExtension(Command, &Menu)))
        return;
    for (UINT i = 0; i < _countof(Tests); i++)
    {
        CComPtr<IUnknown> Unknown;
        HRESULT hr = Menu->QueryInterface(*Tests[i].Id, (void **)&Unknown);

        ok(hr == Tests[i].Result, "command %u, interface %u: %lx\n", Command, i, hr);
    }
}

static void TestQuery(UINT Command)
{
    /* CMF_DEFAULTONLY and CMF_VERBSONLY leave nothing, and every other flag alone changes nothing */
    static const UINT Mixed[] = { CMF_NORMAL, CMF_DEFAULTONLY | CMF_EXPLORE, CMF_VERBSONLY | CMF_CANRENAME, CMF_NOVERBS | CMF_VERBSONLY, ~3U, ~0U };
    static const struct { UINT Index, First, Last, Position; } Places[] =
    {
        { 0, FIRST, 0x7FFF, 0 }, { 1, FIRST, 0x7FFF, 1 }, { 3, FIRST, 0x7FFF, 3 }, { 9, FIRST, 0x7FFF, 3 }, { ~0U, FIRST, 0x7FFF, 3 },
        { 1, FIRST, FIRST + 1, 1 }, { 1, FIRST, FIRST, 1 }, { 1, FIRST, FIRST - 1, 1 }, { 1, 0, 0, 1 }, { 1, 0x7FFF, 0x7FFF, 1 },
    };
    CComPtr<IContextMenu> Menu;

    if (FAILED(CreateMenuExtension(Command, &Menu)))
        return;
    for (UINT i = 0; i < 32 + _countof(Mixed) + _countof(Places); i++)
    {
        BOOL Moved = i >= 32 + _countof(Mixed);
        UINT Flags = i < 32 ? 1U << i : Moved ? CMF_NORMAL : Mixed[i - 32], Place = Moved ? i - 32 - _countof(Mixed) : 1;
        int Expected = Flags & (CMF_DEFAULTONLY | CMF_VERBSONLY) ? 0 : 2;
        MENUITEMINFOW Item = { sizeof(Item), MIIM_ID | MIIM_FTYPE | MIIM_STATE | MIIM_STRING | MIIM_SUBMENU };
        HMENU Commands = CreatePopupMenu();
        WCHAR Text[100] = L"";
        HRESULT hr;

        AppendMenuW(Commands, MF_STRING, 1, L"one");
        AppendMenuW(Commands, MF_STRING, 2, L"two");
        AppendMenuW(Commands, MF_STRING, 3, L"three");
        hr = Menu->QueryContextMenu(Commands, Places[Place].Index, Places[Place].First, Places[Place].Last, Flags);
        ok(hr == Expected, "command %u, case %u: result %lx\n", Command, i, hr);
        ok(GetMenuItemCount(Commands) == (Expected ? 4 : 3), "command %u, case %u: %d items\n", Command, i, GetMenuItemCount(Commands));
        ok(GetMenuDefaultItem(Commands, TRUE, 0) == ~0U, "command %u, case %u: default %d\n", Command, i, GetMenuDefaultItem(Commands, TRUE, 0));
        if (Expected)
        {
            Item.dwTypeData = Text;
            Item.cch = _countof(Text);
            ok(GetMenuItemInfoW(Commands, Places[Place].Position, TRUE, &Item), "command %u, case %u: error %lu\n", Command, i, GetLastError());
            ok(Item.wID == Places[Place].First + Command, "command %u, case %u: number %u\n", Command, i, Item.wID);
            ok(Item.fType == MFT_STRING && !Item.fState && !Item.hSubMenu && Text[0], "command %u, case %u: type %x, state %x, menu %p, \"%S\"\n",
               Command, i, Item.fType, Item.fState, Item.hSubMenu, Text);
        }
        DestroyMenu(Commands);
    }
    ok_hr(Menu->QueryContextMenu(NULL, 0, FIRST, 0x7FFF, CMF_NORMAL), 2);
    ok_hr(Menu->QueryContextMenu(NULL, 0, FIRST, 0x7FFF, CMF_DEFAULTONLY), S_OK);
}

static void TestCommandString(UINT Command)
{
    static const UINT Types[] = { GCS_VERBA, GCS_HELPTEXTA, GCS_VALIDATEA, GCS_VERBW, GCS_HELPTEXTW, GCS_VALIDATEW, 0x14 };
    CComPtr<IContextMenu> Menu;

    if (FAILED(CreateMenuExtension(Command, &Menu)))
        return;
    for (UINT i = 0; i < _countof(Types) * 3; i++)
    {
        WCHAR Text[40] = L"??";
        HRESULT hr = Menu->GetCommandString(i % 3, Types[i / 3], NULL, (LPSTR)Text, _countof(Text));

        ok(hr == E_NOTIMPL && !wcscmp(Text, L"??"), "command %u, number %u, type %x: %lx, \"%S\"\n", Command, i % 3, Types[i / 3], hr, Text);
    }
}

static void TestInitialize(UINT Command)
{
    static const PCWSTR Names[] = { L"a.txt", L"b.txt" };
    static const ITEMIDLIST Desktop = {};
    CComHeapPtr<ITEMIDLIST> Folder;
    CComPtr<IDataObject> Files, Nothing, Top;
    CComPtr<IObjectWithSite> Site;
    CComPtr<IShellExtInit> Init;
    CComPtr<IContextMenu> Menu;
    CComPtr<IUnknown> Unknown;
    PCUITEMID_CHILD Child = (PCUITEMID_CHILD)&Desktop;

    if (FAILED(CreateMenuExtension(Command, &Menu)))
        return;
    ok_hr(Menu->QueryInterface(IID_IShellExtInit, (void **)&Init), S_OK);
    ok_hr(Menu->QueryInterface(IID_IObjectWithSite, (void **)&Site), S_OK);
    ok_hr(GetFiles(From, Names, 2, &Files), S_OK);
    ok_hr(SHParseDisplayName(From, NULL, &Folder, 0, NULL), S_OK);
    ok_hr(Init->Initialize(NULL, NULL, NULL), E_INVALIDARG);
    ok_hr(Init->Initialize(Folder, NULL, NULL), E_INVALIDARG);
    ok_hr(Init->Initialize(NULL, Files, NULL), S_OK);
    ok_hr(Init->Initialize(Folder, Files, NULL), S_OK);
    ok_hr(Init->Initialize(NULL, Files, HKEY_CLASSES_ROOT), S_OK);
    if (SUCCEEDED(SHCreateDataObject(Folder, 0, NULL, NULL, IID_IDataObject, (void **)&Nothing)))
    {
        HRESULT hr = Init->Initialize(NULL, Nothing, NULL);

        ok(FAILED(hr), "result %lx\n", hr);
        ok_hr(Init->Initialize(Folder, Nothing, NULL), S_OK);
    }
    /* The desktop is in no folder */
    if (SUCCEEDED(SHCreateDataObject(NULL, 1, &Child, NULL, IID_IDataObject, (void **)&Top)))
    {
        HRESULT hr = Init->Initialize(NULL, Top, NULL);

        ok(FAILED(hr), "result %lx\n", hr);
    }

    ok_hr(Site->GetSite(IID_IUnknown, (void **)&Unknown), E_FAIL);
    ok_hr(Site->SetSite(Files), S_OK);
    ok_hr(Site->GetSite(IID_IUnknown, (void **)&Unknown), S_OK);
    ok_hr(Site->SetSite(NULL), S_OK);
}

static void TestFilter(UINT Command)
{
    static const struct { PCWSTR Name; HRESULT Result[2]; } Tests[] =
    {
        { L"::{645FF040-5081-101B-9F08-00AA002F954E}", { S_FALSE, S_OK } },
        { L"::{21EC2020-3AEA-1069-A2DD-08002B30309D}", { S_FALSE, S_FALSE } },
        { L"::{26EE0668-A00A-44D7-9371-BEB064C98683}", { S_FALSE, S_FALSE } },
        { L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", { S_OK, S_OK } },
        { From, { S_OK, S_OK } }, { To, { S_OK, S_OK } },
    };
    CComPtr<IFolderFilter> Filter;
    CComPtr<IContextMenu> Menu;
    DWORD Flags = 0x12345678;
    HWND Window = NULL;

    if (FAILED(CreateMenuExtension(Command, &Menu)))
        return;
    ok_hr(Menu->QueryInterface(IID_IFolderFilter, (void **)&Filter), S_OK);
    for (UINT i = 0; i < _countof(Tests); i++)
    {
        CComHeapPtr<ITEMIDLIST> Item;
        CComPtr<IShellFolder> Folder;
        PCUITEMID_CHILD Child;
        HRESULT hr = SHParseDisplayName(Tests[i].Name, NULL, &Item, 0, NULL);

        if (SUCCEEDED(hr))
            hr = SHBindToParent(Item, IID_IShellFolder, (void **)&Folder, &Child);
        if (FAILED(hr))
        {
            skip("%S: %lx\n", Tests[i].Name, hr);
            continue;
        }
        hr = Filter->ShouldShow(Folder, NULL, Child);
        ok(hr == Tests[i].Result[Command], "command %u, %S: %lx\n", Command, Tests[i].Name, hr);
        ok_hr(Filter->GetEnumFlags(Folder, NULL, &Window, &Flags), E_NOTIMPL);
        ok(Flags == 0x12345678, "flags %lx\n", Flags);
    }
}

/* Only a verb of its own opens the dialog of an extension. The user cancels every dialog here */
static void TestInvoke(UINT Command, BOOL Dialogs)
{
    static const PCWSTR Names[] = { L"a.txt" };
    static const struct { PCSTR Verb; PCWSTR Wide; DWORD Size, Mask; int Command; } Tests[] =
    {
        { MAKEINTRESOURCEA(0), NULL, sizeof(CMINVOKECOMMANDINFO), 0, 0 }, { MAKEINTRESOURCEA(1), NULL, sizeof(CMINVOKECOMMANDINFO), 0, 1 },
        { MAKEINTRESOURCEA(2), NULL, sizeof(CMINVOKECOMMANDINFO), 0, -1 }, { MAKEINTRESOURCEA(0xFFFF), NULL, sizeof(CMINVOKECOMMANDINFO), 0, -1 },
        { "copyto", NULL, sizeof(CMINVOKECOMMANDINFO), 0, 0 }, { "moveto", NULL, sizeof(CMINVOKECOMMANDINFO), 0, 1 },
        { "CopyTo", NULL, sizeof(CMINVOKECOMMANDINFO), 0, 0 }, { "MOVETO", NULL, sizeof(CMINVOKECOMMANDINFO), 0, 1 },
        { "open", NULL, sizeof(CMINVOKECOMMANDINFO), 0, -1 }, { "copy", NULL, sizeof(CMINVOKECOMMANDINFO), 0, -1 },
        { "", NULL, sizeof(CMINVOKECOMMANDINFO), 0, -1 }, { "copyto ", NULL, sizeof(CMINVOKECOMMANDINFO), 0, -1 },
        { "open", L"copyto", sizeof(CMINVOKECOMMANDINFOEX), CMIC_MASK_UNICODE, 0 }, { "copyto", L"moveto", sizeof(CMINVOKECOMMANDINFOEX), CMIC_MASK_UNICODE, 1 },
        { "copyto", L"open", sizeof(CMINVOKECOMMANDINFOEX), CMIC_MASK_UNICODE, -1 }, { "copyto", L"open", sizeof(CMINVOKECOMMANDINFOEX), 0, 0 },
        { "moveto", L"open", sizeof(CMINVOKECOMMANDINFO), CMIC_MASK_UNICODE, 1 }, { "moveto", NULL, sizeof(CMINVOKECOMMANDINFOEX), CMIC_MASK_UNICODE, 1 },
        { MAKEINTRESOURCEA(0), L"moveto", sizeof(CMINVOKECOMMANDINFOEX), CMIC_MASK_UNICODE, 0 },
    };
    CComPtr<IDataObject> Files;
    CComPtr<IShellExtInit> Init;
    CComPtr<IContextMenu> Menu;

    if (FAILED(CreateMenuExtension(Command, &Menu)))
        return;
    ok_hr(Menu->QueryInterface(IID_IShellExtInit, (void **)&Init), S_OK);
    ok_hr(GetFiles(From, Names, 1, &Files), S_OK);
    for (UINT i = 0; i < 2 * _countof(Tests); i++)
    {
        CMINVOKECOMMANDINFOEX Info = {};
        UINT Case = i % _countof(Tests);
        BOOL Opens = i >= _countof(Tests) && Tests[Case].Command == (int)Command;
        USER Acting = {};
        HRESULT hr;

        /* There are no items in the first round */
        if (i == _countof(Tests))
            ok_hr(Init->Initialize(NULL, Files, NULL), S_OK);
        if (Opens != Dialogs)
            continue;
        Info.cbSize = Tests[Case].Size;
        Info.fMask = Tests[Case].Mask;
        Info.lpVerb = Tests[Case].Verb;
        Info.lpVerbW = Tests[Case].Wide;
        Info.nShow = SW_SHOW;
        hr = Invoke(Menu, &Info, &Acting);
        ok(hr == (Opens ? E_FAIL : E_INVALIDARG), "command %u, case %u: %lx\n", Command, i, hr);
        ok(Acting.Seen == Opens, "command %u, case %u: dialog %d\n", Command, i, Acting.Seen);
        ok(HasFile(From, L"a.txt", TRUE), "command %u, case %u: no file\n", Command, i);
    }
}

static void GetLastFolder(PWSTR Path)
{
    HRESULT (WINAPI *Load)(IStream *, LPITEMIDLIST *) = (HRESULT (WINAPI *)(IStream *, LPITEMIDLIST *))GetProcAddress(GetModuleHandleW(L"shell32.dll"), "ILLoadFromStreamEx");
    IStream *Stream = SHOpenRegStream2W(HKEY_CURRENT_USER, LAST_FOLDER, L"LastFolder", STGM_READ);
    CComHeapPtr<ITEMIDLIST> Folder;

    Path[0] = UNICODE_NULL;
    if (Stream && Load && SUCCEEDED(Load(Stream, &Folder)) && Folder)
        SHGetPathFromIDListW(Folder, Path);
    if (Stream)
        Stream->Release();
}

static void TestDialog(void)
{
    static const PCWSTR Names[] = { L"a.txt", L"b.txt" };
    static BYTE Kept[0x4000];
    DWORD Size = sizeof(Kept), Type;
    LSTATUS Status = SHGetValueW(HKEY_CURRENT_USER, LAST_FOLDER, L"LastFolder", &Type, Kept, &Size);
    USER Users[2] = {};

    for (UINT Command = 0; Command < 2; Command++)
    {
        PCWSTR Target = Command ? Other : To;
        CMINVOKECOMMANDINFO Info = { sizeof(Info) };
        USER &Acting = Users[Command];
        CComPtr<IDataObject> Files;
        CComPtr<IShellExtInit> Init;
        CComPtr<IContextMenu> Menu;
        WCHAR Last[MAX_PATH];
        HRESULT hr;

        if (FAILED(CreateMenuExtension(Command, &Menu)))
            return;
        ok_hr(Menu->QueryInterface(IID_IShellExtInit, (void **)&Init), S_OK);
        ok_hr(GetFiles(From, Names, 2, &Files), S_OK);
        ok_hr(Init->Initialize(NULL, Files, NULL), S_OK);
        Info.lpVerb = MAKEINTRESOURCEA(Command);
        Info.nShow = SW_SHOW;
        /* The files of a folder can be copied to the same folder, but not moved */
        Acting.Folders[0] = From;
        Acting.Expected[0] = !Command;
        Acting.Folders[1] = Target;
        Acting.Expected[1] = TRUE;
        hr = Invoke(Menu, &Info, &Acting);
        ok_hr(hr, S_OK);
        ok(Acting.Seen && Acting.Caption[0] && Acting.Button[0], "command %u: dialog %d, \"%S\", \"%S\"\n", Command, Acting.Seen, Acting.Caption, Acting.Button);
        ok(Acting.Enabled[0] == Acting.Expected[0], "command %u: button %d for the same folder\n", Command, Acting.Enabled[0]);
        ok(Acting.Enabled[1], "command %u: no button\n", Command);
        if (hr != S_OK)
            continue;
        for (UINT i = 0; i < _countof(Names); i++)
        {
            ok(HasFile(Target, Names[i], TRUE), "command %u: %S did not arrive\n", Command, Names[i]);
            ok(HasFile(From, Names[i], !Command) == !Command, "command %u: %S\n", Command, Names[i]);
        }
        GetLastFolder(Last);
        ok(!_wcsicmp(Last, Target), "command %u: last folder %S\n", Command, Last);
    }
    ok(wcscmp(Users[0].Caption, Users[1].Caption) && wcscmp(Users[0].Button, Users[1].Button), "\"%S\", \"%S\"\n", Users[1].Caption, Users[1].Button);

    if (Status == ERROR_SUCCESS)
        SHSetValueW(HKEY_CURRENT_USER, LAST_FOLDER, L"LastFolder", Type, Kept, Size);
    else
        SHDeleteValueW(HKEY_CURRENT_USER, LAST_FOLDER, L"LastFolder");
}

static PCWSTR CreateFolders(PCWSTR const *Folders, UINT Count)
{
    for (UINT i = 0; i < Count; ++i)
    {
        if (CreateDirectoryW(Folders[i], NULL))
            continue;

        DWORD Error = GetLastError();
        PCWSTR Failed = Folders[i];
        while (i)
        {
            PCWSTR Folder = Folders[--i];
            BOOL Removed = RemoveDirectoryW(Folder);
            ok(Removed, "%S: error %lu\n", Folder, GetLastError());
        }
        SetLastError(Error);
        return Failed;
    }
    return NULL;
}

static void TestFolderCleanup(void)
{
    WCHAR Scratch[MAX_PATH], Child[MAX_PATH];
    PCWSTR const Folders[] = { Scratch, Child, To };
    PCWSTR Failed;
    DWORD Error;

    PathCombineW(Scratch, Root, L"scratch");
    PathCombineW(Child, Scratch, L"child");
    Failed = CreateFolders(Folders, _countof(Folders));
    Error = GetLastError();
    ok(Failed == To && Error == ERROR_ALREADY_EXISTS, "failed at %S, error %lu\n", Failed ? Failed : L"(none)", Error);
    ok(GetFileAttributesW(Scratch) == INVALID_FILE_ATTRIBUTES, "left %S behind\n", Scratch);
    ok(PathIsDirectoryW(To), "removed %S\n", To);
}

static BOOL MakeFolders(void)
{
    PCWSTR const Folders[] = { Root, From, To, Other };
    WCHAR Path[MAX_PATH];
    PCWSTR Failed;
    DWORD Error;

    /* The shell knows a folder of the profile by another name than its path */
    GetWindowsDirectoryW(Path, _countof(Path));
    PathStripToRootW(Path);
    StringCchPrintfW(Root, _countof(Root), L"%sCopyMoveToMenu%lx", Path, GetCurrentProcessId());
    PathCombineW(From, Root, L"from");
    PathCombineW(To, Root, L"to");
    PathCombineW(Other, Root, L"other");
    Failed = CreateFolders(Folders, _countof(Folders));
    Error = GetLastError();
    ok(!Failed, "%S: error %lu\n", Failed ? Failed : Root, Error);
    if (Failed)
        return FALSE;
    MakeFile(From, L"a.txt");
    MakeFile(From, L"b.txt");
    return TRUE;
}

static void RemoveFolders(void)
{
    static const PCWSTR Names[] = { L"a.txt", L"b.txt" };
    PWSTR const Folders[] = { From, To, Other };
    WCHAR Path[MAX_PATH];

    for (UINT i = 0; i < _countof(Folders); i++)
    {
        for (UINT k = 0; k < _countof(Names); k++)
        {
            PathCombineW(Path, Folders[i], Names[k]);
            DeleteFileW(Path);
        }
        RemoveDirectoryW(Folders[i]);
    }
    ok(RemoveDirectoryW(Root), "%S: error %lu\n", Root, GetLastError());
}

/* What the extensions do without a dialog */
START_TEST(CopyMoveToMenu)
{
    ok_hr(OleInitialize(NULL), S_OK);
    for (UINT Command = 0; Command < 2; Command++)
    {
        TestInterfaces(Command);
        TestQuery(Command);
        TestCommandString(Command);
    }
    if (MakeFolders())
    {
        TestFolderCleanup();
        for (UINT Command = 0; Command < 2; Command++)
        {
            TestInitialize(Command);
            TestFilter(Command);
            TestInvoke(Command, FALSE);
        }
        RemoveFolders();
    }
    OleUninitialize();
}

START_TEST(CopyMoveToDialog)
{
    ok_hr(OleInitialize(NULL), S_OK);
    if (MakeFolders())
    {
        for (UINT Command = 0; Command < 2; Command++)
            TestInvoke(Command, TRUE);
        TestDialog();
        RemoveFolders();
    }
    OleUninitialize();
}
