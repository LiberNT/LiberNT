/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Adds an account to the permissions of a file or a folder and removes it again, through the windows
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <apitest.h>
#define COBJMACROS
#include <ole2.h>
#include <shlobj.h>
#include <commctrl.h>
#include <aclapi.h>
#include <sddl.h>
#include <strsafe.h>

#define ID_LIST         1000
#define ID_ADD          1001
#define ID_REMOVE       1002
#define ID_EDIT         1003
#define ID_PICK_NAMES   214
#define ID_PICK_CHECK   235

#define WM_START        (WM_APP + 1)
#define WM_WINDOW       (WM_APP + 2)

/* a folder on a share can be given to look at the files of a server: a file and a folder are made in it */
#define PLACE_VARIABLE  L"LNT_SECURITY_PLACE"
#define ACCOUNT_VARIABLE L"LNT_SECURITY_ACCOUNT"

static const CLSID CLSID_FileSecurity = { 0x1f2e5c40, 0x9550, 0x11ce, { 0x99, 0xd2, 0x00, 0xaa, 0x00, 0x6e, 0x08, 0x6c } };

static HWND Helper, Sheet, Picker;
static HPROPSHEETPAGE Added;
static BOOL Removing;
static ULONG Editors, Pickers, Others;
static BYTE AccountSid[SECURITY_MAX_SID_SIZE];
static WCHAR AccountName[100] = L"Guest";

static BOOL CALLBACK FindPage(HWND Window, LPARAM lParam)
{
    HWND *Page = (HWND *)lParam;

    if (GetDlgItem(Window, ID_LIST) == NULL || GetDlgItem(Window, ID_ADD) == NULL)
        return TRUE;
    *Page = Window;
    return FALSE;
}

static HWND PageOf(HWND Window)
{
    HWND Page = NULL;

    EnumChildWindows(Window, FindPage, (LPARAM)&Page);
    return Page;
}

static INT FindAccount(HWND Page)
{
    WCHAR Text[200];
    LVITEMW Item = { LVIF_TEXT };
    INT i, Count = (INT)SendDlgItemMessageW(Page, ID_LIST, LVM_GETITEMCOUNT, 0, 0);

    for (i = 0; i < Count; i++)
    {
        Text[0] = 0;
        Item.pszText = Text;
        Item.cchTextMax = ARRAYSIZE(Text);
        SendDlgItemMessageW(Page, ID_LIST, LVM_GETITEMTEXTW, i, (LPARAM)&Item);
        if (!_wcsnicmp(Text, AccountName, wcslen(AccountName)) && !wcsncmp(Text + wcslen(AccountName), L" (", 2))
            return i;
    }
    return -1;
}

/* a line shows the number of its account until the name is known */
static BOOL AllNamed(HWND Page)
{
    WCHAR Text[200];
    INT i, Count = (INT)SendDlgItemMessageW(Page, ID_LIST, LVM_GETITEMCOUNT, 0, 0);

    for (i = 0; i < Count; i++)
    {
        LVITEMW Item = { LVIF_TEXT };

        Text[0] = 0;
        Item.pszText = Text;
        Item.cchTextMax = ARRAYSIZE(Text);
        SendDlgItemMessageW(Page, ID_LIST, LVM_GETITEMTEXTW, i, (LPARAM)&Item);
        if (!wcsncmp(Text, L"S-1-", 4))
            return FALSE;
    }
    return TRUE;
}

static ULONGLONG WaitMs = 300000;  /* only a test that fails waits this long, and only once */

static INT WaitForAccount(HWND Page)
{
    ULONGLONG End = GetTickCount64() + WaitMs, Now;
    MSG Message;
    INT Item;

    if (!GetDlgItem(Page, ID_LIST))
    {
        ok(FALSE, "the page has no list\n");
        return -1;
    }
    while ((Item = FindAccount(Page)) < 0)
    {
        if (AllNamed(Page))
        {
            ok(FALSE, "%s is not in the list\n", wine_dbgstr_w(AccountName));
            break;
        }
        Now = GetTickCount64();
        if (Now >= End ||
            MsgWaitForMultipleObjectsEx(0, NULL, (DWORD)(End - Now), QS_ALLINPUT, MWMO_INPUTAVAILABLE) != WAIT_OBJECT_0)
        {
            ok(FALSE, "the names do not come\n");
            WaitMs = 0;
            break;
        }
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    return Item;
}

static void UseEditor(HWND Editor, HWND Page)
{
    LVITEMW State = { 0 };
    INT Item;

    Editors++;
    if (Removing)
    {
        Item = WaitForAccount(Page);
        if (Item < 0)
        {
            SendMessageW(Editor, PSM_PRESSBUTTON, PSBTN_CANCEL, 0);
            return;
        }
        State.state = State.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
        SendDlgItemMessageW(Page, ID_LIST, LVM_SETITEMSTATE, Item, (LPARAM)&State);
        SendDlgItemMessageW(Page, ID_REMOVE, BM_CLICK, 0, 0);
    }
    else
    {
        SendDlgItemMessageW(Page, ID_ADD, BM_CLICK, 0, 0);
        Picker = NULL;
        if (Pickers == 0 || Others != 0)
        {
            SendMessageW(Editor, PSM_PRESSBUTTON, PSBTN_CANCEL, 0);
            return;
        }
        WaitForAccount(Page);
    }
    SendMessageW(Editor, PSM_PRESSBUTTON, PSBTN_OK, 0);
}

static LRESULT CALLBACK HelperProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    HWND Page, Box = (HWND)lParam;
    WCHAR Text[300] = L"";

    if (Message == WM_START)
    {
        Page = PageOf(Sheet);
        ok(Page != NULL, "The sheet has no page\n");
        if (Page != NULL)
            SendDlgItemMessageW(Page, ID_EDIT, BM_CLICK, 0, 0);
        SendMessageW(Sheet, PSM_PRESSBUTTON, PSBTN_CANCEL, 0);
        return 0;
    }
    if (Message == WM_WINDOW && Box != Sheet && IsWindow(Box) && GetWindow(Box, GW_CHILD) != NULL)
    {
        Page = PageOf(Box);
        if (Page != NULL)
        {
            UseEditor(Box, Page);
        }
        else if (GetDlgItem(Box, ID_PICK_NAMES) != NULL && GetDlgItem(Box, ID_PICK_CHECK) != NULL)
        {
            Pickers++;
            Picker = Box;
            SetDlgItemTextW(Box, ID_PICK_NAMES, AccountName);
            PostMessageW(Box, WM_COMMAND, IDOK, 0);
        }
        else
        {
            Others++;
            GetWindowTextW(Box, Text, ARRAYSIZE(Text));
            ok(FALSE, "Another window came up: %s\n", wine_dbgstr_w(Text));
            PostMessageW(Box, WM_COMMAND, IDCANCEL, 0);
            if (Picker != NULL)
                PostMessageW(Picker, WM_COMMAND, IDCANCEL, 0);
        }
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static LRESULT CALLBACK CreateHook(int Code, WPARAM wParam, LPARAM lParam)
{
    WCHAR Class[16];

    if (Code == HCBT_CREATEWND && !(((CBT_CREATEWNDW *)lParam)->lpcs->style & WS_CHILD) &&
        GetClassNameW((HWND)wParam, Class, ARRAYSIZE(Class)) && !wcscmp(Class, L"#32770"))
        PostMessageW(Helper, WM_WINDOW, 0, wParam);
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static int CALLBACK SheetProc(HWND Window, UINT Message, LPARAM lParam)
{
    if (Message == PSCB_INITIALIZED)
    {
        Sheet = Window;
        PostMessageW(Helper, WM_START, 0, 0);
    }
    return 0;
}

static BOOL CALLBACK TakePage(HPROPSHEETPAGE Page, LPARAM lParam)
{
    ok(Added == NULL, "There is more than one page\n");
    Added = Page;
    return TRUE;
}

static void ShowSecurity(PCWSTR Path)
{
    PROPSHEETHEADERW Header = { sizeof(Header) };
    IShellPropSheetExt *Pages = NULL;
    IDataObject *Data = NULL;
    IShellExtInit *Init;
    IShellFolder *Folder;
    LPITEMIDLIST Full = NULL;
    LPCITEMIDLIST Child;
    HRESULT hr;

    Added = NULL;
    Sheet = NULL;
    hr = SHParseDisplayName(Path, NULL, &Full, 0, NULL);
    ok(hr == S_OK, "SHParseDisplayName gives 0x%08lx\n", hr);
    if (hr != S_OK)
        return;
    hr = SHBindToParent(Full, &IID_IShellFolder, (void **)&Folder, &Child);
    ok(hr == S_OK, "SHBindToParent gives 0x%08lx\n", hr);
    if (hr == S_OK)
    {
        hr = IShellFolder_GetUIObjectOf(Folder, NULL, 1, &Child, &IID_IDataObject, NULL, (void **)&Data);
        ok(hr == S_OK, "GetUIObjectOf gives 0x%08lx\n", hr);
        IShellFolder_Release(Folder);
    }
    CoTaskMemFree(Full);
    hr = CoCreateInstance(&CLSID_FileSecurity, NULL, CLSCTX_INPROC_SERVER, &IID_IShellExtInit, (void **)&Init);
    ok(hr == S_OK, "CoCreateInstance gives 0x%08lx\n", hr);
    if (hr == S_OK && Data != NULL)
    {
        hr = IShellExtInit_Initialize(Init, NULL, Data, NULL);
        ok(hr == S_OK, "Initialize gives 0x%08lx\n", hr);
        hr = IShellExtInit_QueryInterface(Init, &IID_IShellPropSheetExt, (void **)&Pages);
        ok(hr == S_OK, "QueryInterface gives 0x%08lx\n", hr);
        if (Pages != NULL)
            Pages->lpVtbl->AddPages(Pages, TakePage, 0);
        ok(Added != NULL, "There is no page\n");
    }
    if (Added != NULL)
    {
        Header.dwFlags = PSH_USECALLBACK | PSH_NOCONTEXTHELP;
        Header.pszCaption = L"Test";
        Header.nPages = 1;
        Header.phpage = &Added;
        Header.pfnCallback = SheetProc;
        PropertySheetW(&Header);
    }
    if (Pages != NULL)
        Pages->lpVtbl->Release(Pages);
    if (Init != NULL)
        IShellExtInit_Release(Init);
    if (Data != NULL)
        IDataObject_Release(Data);
}

/* the list as text; the entries of the account itself are counted and can be left out */
/* Files that are selected together have no page, whatever their permissions are */
static void TestSeveral(PCWSTR First, PCWSTR Second)
{
    LPITEMIDLIST Full[2] = { NULL, NULL };
    IShellPropSheetExt *Pages = NULL;
    IDataObject *Data = NULL;
    IShellExtInit *Init = NULL;
    LPCITEMIDLIST Child[2];
    IShellFolder *Folder;
    HRESULT hr;

    hr = SHParseDisplayName(First, NULL, &Full[0], 0, NULL);
    ok(hr == S_OK, "SHParseDisplayName gives 0x%08lx\n", hr);
    hr = SHParseDisplayName(Second, NULL, &Full[1], 0, NULL);
    ok(hr == S_OK, "SHParseDisplayName gives 0x%08lx\n", hr);
    if (Full[0] != NULL && Full[1] != NULL && SHBindToParent(Full[0], &IID_IShellFolder, (void **)&Folder, &Child[0]) == S_OK)
    {
        Child[1] = ILFindLastID(Full[1]);
        hr = IShellFolder_GetUIObjectOf(Folder, NULL, 2, Child, &IID_IDataObject, NULL, (void **)&Data);
        ok(hr == S_OK, "GetUIObjectOf gives 0x%08lx\n", hr);
        IShellFolder_Release(Folder);
    }
    hr = CoCreateInstance(&CLSID_FileSecurity, NULL, CLSCTX_INPROC_SERVER, &IID_IShellExtInit, (void **)&Init);
    ok(hr == S_OK, "CoCreateInstance gives 0x%08lx\n", hr);
    ok(Data != NULL, "There are no files\n");
    if (hr == S_OK && Data != NULL)
    {
        hr = IShellExtInit_Initialize(Init, NULL, Data, NULL);
        ok(hr == S_OK, "Initialize gives 0x%08lx\n", hr);
        hr = IShellExtInit_QueryInterface(Init, &IID_IShellPropSheetExt, (void **)&Pages);
        ok(hr == S_OK, "QueryInterface gives 0x%08lx\n", hr);
    }
    if (Pages != NULL)
    {
        Added = NULL;
        hr = Pages->lpVtbl->AddPages(Pages, TakePage, 0);
        ok(hr == S_OK, "AddPages gives 0x%08lx\n", hr);
        ok(Added == NULL, "There is a page\n");
        if (Added != NULL)
            DestroyPropertySheetPage(Added);
        Pages->lpVtbl->Release(Pages);
    }
    if (Init != NULL)
        IShellExtInit_Release(Init);
    if (Data != NULL)
        IDataObject_Release(Data);
    CoTaskMemFree(Full[0]);
    CoTaskMemFree(Full[1]);
}

static void ReadPermissions(PCWSTR Path, BOOL LeaveOut, PWSTR Text, size_t Length, ULONG *Own, ULONG *Flags, ACCESS_MASK *Mask)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    PACCESS_ALLOWED_ACE Ace;
    PACL Acl = NULL;
    size_t Used = 0;
    LPWSTR Sid;
    DWORD Error, i;

    Text[0] = 0;
    *Own = 0;
    Error = GetNamedSecurityInfoW((LPWSTR)Path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &Acl, NULL, &Descriptor);
    ok(Error == ERROR_SUCCESS, "GetNamedSecurityInfo gives %lu\n", Error);
    for (i = 0; Error == ERROR_SUCCESS && Acl != NULL && GetAce(Acl, i, (void **)&Ace); i++)
    {
        if (EqualSid(&Ace->SidStart, AccountSid))
        {
            ++*Own;
            *Flags = Ace->Header.AceFlags;
            *Mask = Ace->Mask;
            if (LeaveOut)
                continue;
        }
        ConvertSidToStringSidW(&Ace->SidStart, &Sid);
        StringCchPrintfW(Text + Used, Length - Used, L"(%u %x %lx %s)", Ace->Header.AceType, Ace->Header.AceFlags, Ace->Mask, Sid);
        Used = wcslen(Text);
        LocalFree(Sid);
    }
    LocalFree(Descriptor);
}

static void TestObject(PCSTR What, PCWSTR Path, ULONG ExpectedFlags)
{
    WCHAR Before[1500], After[1500];
    ACCESS_MASK Mask = 0;
    ULONG Own = 0, Flags = 0;

    winetest_push_context("%s", What);
    Editors = Pickers = Others = 0;
    ReadPermissions(Path, FALSE, Before, ARRAYSIZE(Before), &Own, &Flags, &Mask);
    ok(Own == 0 && Before[0], "The account is there already, or the list is empty\n");

    Removing = FALSE;
    ShowSecurity(Path);
    ok(Editors == 1 && Pickers == 1 && Others == 0, "%lu editors, %lu windows to choose from, %lu others\n", Editors, Pickers, Others);
    ReadPermissions(Path, TRUE, After, ARRAYSIZE(After), &Own, &Flags, &Mask);
    ok(Own == 1, "The account has %lu entries\n", Own);
    ok(Flags == ExpectedFlags && Mask == 0x1200a9, "The entry has the flags %lx and the rights %lx\n", Flags, Mask);
    ok(!wcscmp(Before, After), "The other entries are %s and not %s\n", wine_dbgstr_w(After), wine_dbgstr_w(Before));

    if (Own == 1)
    {
        Removing = TRUE;
        ShowSecurity(Path);
        ok(Editors == 2 && Pickers == 1 && Others == 0, "%lu editors, %lu windows to choose from, %lu others\n", Editors, Pickers, Others);
        ReadPermissions(Path, FALSE, After, ARRAYSIZE(After), &Own, &Flags, &Mask);
        ok(Own == 0, "The account still has %lu entries\n", Own);
        ok(!wcscmp(Before, After), "The entries are %s and not %s\n", wine_dbgstr_w(After), wine_dbgstr_w(Before));
    }
    winetest_pop_context();
}

START_TEST(FileSecurity)
{
    WCHAR Place[MAX_PATH], Folder[MAX_PATH], File[MAX_PATH], Second[MAX_PATH], Server[MAX_PATH] = L"", Domain[100];
    DWORD Size = sizeof(AccountSid), Length = ARRAYSIZE(Domain);
    WNDCLASSW Class = { 0 };
    SID_NAME_USE Use;
    HANDLE Handle;
    HHOOK Hook;
    BOOL Found;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    InitCommonControls();
    if (!GetEnvironmentVariableW(PLACE_VARIABLE, Place, ARRAYSIZE(Place)))
        GetTempPathW(ARRAYSIZE(Place), Place);
    if (Place[wcslen(Place) - 1] == '\\')
        Place[wcslen(Place) - 1] = 0;
    if (Place[0] == '\\')
    {
        StringCchCopyW(Server, ARRAYSIZE(Server), Place);
        *wcschr(Server + 2, '\\') = 0;
    }
    GetEnvironmentVariableW(ACCOUNT_VARIABLE, AccountName, ARRAYSIZE(AccountName));
    Found = LookupAccountNameW(Server[0] ? Server : NULL, AccountName, AccountSid, &Size, Domain, &Length, &Use);
    ok(Found, "LookupAccountName fails with error %lu\n", GetLastError());
    if (!Found)
    {
        CoUninitialize();
        return;
    }

    StringCchPrintfW(Folder, ARRAYSIZE(Folder), L"%s\\lntsec-%lu", Place, GetCurrentProcessId());
    StringCchPrintfW(File, ARRAYSIZE(File), L"%s\\file.txt", Folder);
    if (!CreateDirectoryW(Folder, NULL))
    {
        ok(FALSE, "CreateDirectory fails with error %lu\n", GetLastError());
        CoUninitialize();
        return;
    }
    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "CreateFile fails with error %lu\n", GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
    {
        RemoveDirectoryW(Folder);
        CoUninitialize();
        return;
    }
    CloseHandle(Handle);

    Class.lpfnWndProc = HelperProc;
    Class.lpszClassName = L"FileSecurityTest";
    RegisterClassW(&Class);
    Helper = CreateWindowW(Class.lpszClassName, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    Hook = SetWindowsHookExW(WH_CBT, CreateHook, NULL, GetCurrentThreadId());
    ok(Helper != NULL && Hook != NULL, "error %lu\n", GetLastError());

    if (Helper != NULL && Hook != NULL)
    {
        TestObject("file", File, 0);
        TestObject("folder", Folder, OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE);
    }
    StringCchPrintfW(Second, ARRAYSIZE(Second), L"%s\\second.txt", Folder);
    ok(CopyFileW(File, Second, TRUE), "CopyFile fails with error %lu\n", GetLastError());
    TestSeveral(File, Second);
    ok(DeleteFileW(Second), "DeleteFile fails with error %lu\n", GetLastError());

    UnhookWindowsHookEx(Hook);
    DestroyWindow(Helper);
    ok(DeleteFileW(File), "DeleteFile fails with error %lu\n", GetLastError());
    ok(RemoveDirectoryW(Folder), "RemoveDirectory fails with error %lu\n", GetLastError());
    CoUninitialize();
}
