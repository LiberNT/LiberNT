/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the shell folders of a server and its shares
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "shelltest.h"
#include <atlbase.h>
#include <atlcom.h>
#include <atlstr.h>
#include <strsafe.h>
#include <winnetwk.h>
#include <debug.h>
#include <stdio.h>
#include <shellutils.h>
#include <propkey.h>
#include <libernt/netfolder.h>
#include <libernt/netrestore.h>
#include "../include/uncshare.h"
#include "../include/waitlimit.h"

/*
 * LNT_SMB_SERVER is a server that refuses the caller's own account and knows LNT_SMB_USER with LNT_SMB_PASSWORD. It
 * has the shares "data", with a file hello.txt in it, "ro", "guest", "enc", "Movies & TV" and "unc".
 */
#define VALIDATE_NOUI 2     /* VALIDATEUNC_NOUI */

typedef BOOL (WINAPI *VALIDATE_UNC)(HWND, PWSTR, UINT);

static WCHAR s_Server[128], s_User[128], s_Password[128];

static CStringW
Path(PCWSTR Rest)
{
    return CStringW(L"\\\\") + s_Server + Rest;
}

static UINT
Depth(PCIDLIST_ABSOLUTE Pidl)
{
    UINT Count = 0;

    for (PCUIDLIST_RELATIVE Item = Pidl; !ILIsEmpty(Item); Item = ILGetNext(Item))
        Count++;
    return Count;
}

static void
CheckName(int Line, PCIDLIST_ABSOLUTE Pidl, SIGDN Sigdn, PCWSTR Expected)
{
    PWSTR Text = NULL;
    HRESULT hr = SHGetNameFromIDList(Pidl, Sigdn, &Text);

    if (Expected)
        ok_(__FILE__, Line)(hr == S_OK && Text && !lstrcmpiW(Text, Expected), "name %08x: hr %08lx \"%ls\", expected \"%ls\"\n",
                            Sigdn, hr, Text ? Text : L"(null)", Expected);
    else
        ok_(__FILE__, Line)(hr == E_INVALIDARG, "name %08x: hr %08lx \"%ls\"\n", Sigdn, hr, Text ? Text : L"(null)");
    CoTaskMemFree(Text);
}

static void
CheckItem(int Line, PCWSTR Name, UINT ExpectedDepth, SFGAOF Attributes, PCWSTR Normal, PCWSTR Leaf, PCWSTR Parsing,
          PCWSTR Address, PCWSTR FileSystem, PCWSTR ParentName)
{
    CComHeapPtr<ITEMIDLIST> Pidl;
    WCHAR Buffer[MAX_PATH] = L"";
    HRESULT hr = SHParseDisplayName(Name, NULL, &Pidl, 0, NULL);

    ok_(__FILE__, Line)(hr == S_OK, "%ls: hr %08lx\n", Name, hr);
    if (hr != S_OK)
        return;
    ok_(__FILE__, Line)(Depth(Pidl) == ExpectedDepth, "%ls: %u items\n", Name, Depth(Pidl));
    CheckName(Line, Pidl, SIGDN_NORMALDISPLAY, Normal);
    CheckName(Line, Pidl, SIGDN_PARENTRELATIVE, Leaf);
    CheckName(Line, Pidl, SIGDN_PARENTRELATIVEPARSING, Parsing);
    CheckName(Line, Pidl, SIGDN_PARENTRELATIVEEDITING, Leaf);
    CheckName(Line, Pidl, SIGDN_PARENTRELATIVEFORADDRESSBAR, Address);
    CheckName(Line, Pidl, SIGDN_DESKTOPABSOLUTEPARSING, CStringW(Name).TrimRight(L'\\'));
    CheckName(Line, Pidl, SIGDN_DESKTOPABSOLUTEEDITING, CStringW(Name).TrimRight(L'\\'));
    CheckName(Line, Pidl, SIGDN_FILESYSPATH, FileSystem);
    BOOL Result = SHGetPathFromIDListW(Pidl, Buffer);
    ok_(__FILE__, Line)(Result == (FileSystem != NULL) && !lstrcmpiW(Buffer, FileSystem ? FileSystem : L""),
                        "%ls: path %d \"%ls\"\n", Name, Result, Buffer);

    CComPtr<IShellFolder> Parent;
    PCUITEMID_CHILD Child;
    hr = SHBindToParent(Pidl, IID_PPV_ARG(IShellFolder, &Parent), &Child);
    ok_(__FILE__, Line)(hr == S_OK, "%ls: hr %08lx\n", Name, hr);
    if (hr == S_OK)
    {
        SFGAOF Seen = 0xFFFFFFFF & ~SFGAO_VALIDATE;
        hr = Parent->GetAttributesOf(1, &Child, &Seen);
        ok_(__FILE__, Line)(hr == S_OK && Seen == Attributes, "%ls: hr %08lx attributes %08lx, expected %08lx\n",
                            Name, hr, Seen, Attributes);
    }

    CComPtr<IShellItem> Item, Up;
    hr = SHCreateItemFromIDList(Pidl, IID_PPV_ARG(IShellItem, &Item));
    ok_(__FILE__, Line)(hr == S_OK, "%ls: hr %08lx\n", Name, hr);
    if (hr == S_OK)
        hr = Item->GetParent(&Up);
    ok_(__FILE__, Line)(hr == S_OK, "%ls: hr %08lx\n", Name, hr);
    if (hr == S_OK)
    {
        CComHeapPtr<WCHAR> Text;
        hr = Up->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &Text);
        ok_(__FILE__, Line)(hr == S_OK && !lstrcmpiW(Text, ParentName), "%ls: hr %08lx parent \"%ls\"\n", Name, hr,
                            hr == S_OK ? (PCWSTR)Text : L"");
    }
}

static HRESULT
BindServer(CComHeapPtr<ITEMIDLIST> &Pidl, CComPtr<IShellFolder2> &Folder)
{
    HRESULT hr = SHParseDisplayName(Path(L""), NULL, &Pidl, 0, NULL);

    return hr == S_OK ? SHBindToObject(NULL, Pidl, NULL, IID_PPV_ARG(IShellFolder2, &Folder)) : hr;
}

static void
CheckShares(int Line, SHCONTF Flags, UINT Expected)
{
    static const PCWSTR Known[] = { L"data", L"ro", L"guest", L"enc", L"Movies & TV", L"unc" };
    CComHeapPtr<ITEMIDLIST> Pidl;
    CComPtr<IShellFolder2> Folder;
    CComPtr<IEnumIDList> Enum;
    PITEMID_CHILD Child;
    UINT Seen = 0, Count = 0;
    HRESULT hr = BindServer(Pidl, Folder);

    ok_(__FILE__, Line)(hr == S_OK, "hr %08lx\n", hr);
    if (hr != S_OK)
        return;
    hr = Folder->EnumObjects(NULL, Flags, &Enum);
    ok_(__FILE__, Line)(hr == S_OK, "hr %08lx\n", hr);
    while (hr == S_OK && Enum->Next(1, &Child, NULL) == S_OK)
    {
        CComHeapPtr<ITEMIDLIST> Whole(ILCombine(Pidl, Child)), Parsed;
        SHELLDETAILS Details = { 0 };
        WCHAR Name[MAX_PATH] = L"", Text[MAX_PATH] = L"x";
        STRRET Str;

        if (Folder->GetDisplayNameOf(Child, SHGDN_FORPARSING, &Str) == S_OK)
            StrRetToBufW(&Str, Child, Name, _countof(Name));
        for (UINT i = 0; i < _countof(Known); i++)
        {
            if (!lstrcmpW(Name, Path(L"\\") + Known[i]))
                Seen |= 1 << i;
        }
        ok_(__FILE__, Line)(Name[0] && Name[lstrlenW(Name) - 1] != L'$', "\"%ls\" is listed\n", Name);
        ok_(__FILE__, Line)(SHParseDisplayName(Name, NULL, &Parsed, 0, NULL) == S_OK && ILIsEqual(Whole, Parsed),
                            "\"%ls\" is not the item of its name\n", Name);
        if (Folder->GetDetailsOf(Child, 0, &Details) == S_OK)
            StrRetToBufW(&Details.str, Child, Text, _countof(Text));
        ok_(__FILE__, Line)(!lstrcmpW(Text, wcsrchr(Name, L'\\') + 1), "\"%ls\" has the name \"%ls\"\n", Name, Text);
        hr = Folder->GetDetailsOf(Child, 2, &Details);
        if (hr == S_OK)
            StrRetToBufW(&Details.str, Child, Text, _countof(Text));
        ok_(__FILE__, Line)(hr == S_OK && !Text[0], "\"%ls\": hr %08lx comment \"%ls\"\n", Name, hr, Text);
        hr = S_OK;
        ILFree(Child);
        Count++;
    }
    ok_(__FILE__, Line)(Seen == Expected && (Count != 0) == (Expected != 0), "flags %lx: %u shares, %x\n", Flags, Count,
                        Seen);
}

static LRESULT CALLBACK
NoticeProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_APP)
        PostMessageW(Window, WM_APP + 1, 0, 0);
    return DefWindowProcW(Window, Message, wParam, lParam);
}

/* the value is there at once, or once the shell says so */
static void
CheckValue(int Line, IShellFolder2 *Folder, PCUITEMID_CHILD Child, const PROPERTYKEY &Key, VARTYPE Type)
{
    const SHCOLUMNID Column = { Key.fmtid, Key.pid };
    SHChangeNotifyEntry Entry = { NULL, TRUE };
    VARIANT Value;
    HRESULT hr;
    ULONG Id;
    ULONGLONG End = GetTickCount64() + WAIT_LIMIT;
    DWORD Result = WAIT_OBJECT_0;
    HWND Window;
    MSG Message;

    Window = CreateWindowW(L"STATIC", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)NoticeProc);
    Id = SHChangeNotifyRegister(Window, SHCNRF_ShellLevel, SHCNE_FREESPACE, WM_APP, 1, &Entry);
    ok_(__FILE__, Line)(Id != 0, "no notices\n");
    VariantInit(&Value);
    hr = Folder->GetDetailsEx(Child, &Column, &Value);
    while (hr != S_OK && Id != 0 && Result == WAIT_OBJECT_0)
    {
        if (!PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            Result = WaitWithMessages(0, NULL, QS_ALLINPUT, End);
            continue;
        }
        DispatchMessageW(&Message);
        if (Message.message != WM_APP + 1)
            continue;
        VariantClear(&Value);
        hr = Folder->GetDetailsEx(Child, &Column, &Value);
    }
    SHChangeNotifyDeregister(Id);
    DestroyWindow(Window);
    ok_(__FILE__, Line)(hr == S_OK && V_VT(&Value) == Type, "hr %08lx, type %u\n", hr, V_VT(&Value));
    if (V_VT(&Value) == VT_UI8)
        ok_(__FILE__, Line)(V_UI8(&Value) != 0, "no size\n");
    else if (V_VT(&Value) == VT_BSTR)
        ok_(__FILE__, Line)(SysStringLen(V_BSTR(&Value)) != 0, "no text\n");
    VariantClear(&Value);
}

static void
TestFolder(void)
{
    static const CLSID ServerClass = { 0xC0542A90, 0x4BF0, 0x11D1, { 0x83, 0xEE, 0x00, 0xA0, 0xC9, 0x0D, 0xC8, 0x49 } };
    CComHeapPtr<ITEMIDLIST> Pidl;
    CComPtr<IShellFolder2> Folder;
    CComPtr<IPersistFolder2> Persist;
    CLSID Class;
    HRESULT hr = BindServer(Pidl, Folder);

    ok(hr == S_OK, "hr %08lx\n", hr);
    if (hr != S_OK)
        return;
    hr = Folder->QueryInterface(IID_PPV_ARG(IPersistFolder2, &Persist));
    ok(hr == S_OK && Persist->GetClassID(&Class) == S_OK && Class == ServerClass, "hr %08lx\n", hr);

    CComPtr<IShellFolder> ShareFolder;
    CComHeapPtr<ITEMIDLIST> Share, Other;
    WCHAR Data[] = L"data", Missing[] = L"nosuch";
    hr = Folder->ParseDisplayName(NULL, NULL, Data, NULL, &Share, NULL);
    ok(hr == S_OK, "hr %08lx\n", hr);
    if (hr == S_OK)
    {
        hr = Folder->BindToObject(Share, NULL, IID_PPV_ARG(IShellFolder, &ShareFolder));
        ok(hr == S_OK, "hr %08lx\n", hr);

        /* what the cards of the Network folder show, which Windows 11 does not have */
        if (is_reactos())
        {
            CComPtr<IShellFolder2> Network;
            PCUITEMID_CHILD Server;

            CheckValue(__LINE__, Folder, Share, PKEY_Capacity, VT_UI8);
            CheckValue(__LINE__, Folder, Share, PKEY_FreeSpace, VT_UI8);
            hr = SHBindToParent(Pidl, IID_PPV_ARG(IShellFolder2, &Network), &Server);
            ok(hr == S_OK, "hr %08lx\n", hr);
            if (hr == S_OK)
                CheckValue(__LINE__, Network, Server, PKEY_Status, VT_BSTR);
        }
    }
    hr = Folder->ParseDisplayName(NULL, NULL, Missing, NULL, &Other, NULL);
    ok(FAILED(hr), "hr %08lx\n", hr);
}

static DWORD
Validate(VALIDATE_UNC ValidateUnc, PCWSTR Name)
{
    WCHAR Buffer[MAX_PATH];

    StringCchCopyW(Buffer, _countof(Buffer), Name);
    SetLastError(0xdeadbeef);
    BOOL Result = ValidateUnc(NULL, Buffer, VALIDATE_NOUI);
    DWORD Error = GetLastError();
    ok(!lstrcmpW(Buffer, Name), "\"%ls\" became \"%ls\"\n", Name, Buffer);
    return Result ? NO_ERROR : Error;
}

static void
TestValidate(BOOL Session)
{
    VALIDATE_UNC ValidateUnc = (VALIDATE_UNC)GetProcAddress(GetModuleHandleW(L"shell32.dll"), MAKEINTRESOURCEA(173));

    ok(ValidateUnc != NULL, "no ordinal 173\n");
    if (!ValidateUnc)
        return;
    ok_long(Validate(ValidateUnc, Path(L"")), NO_ERROR);
    ok_long(Validate(ValidateUnc, Path(Session ? L"\\data" : L"\\ro")), Session ? NO_ERROR : ERROR_INVALID_PASSWORD);
    ok_long(Validate(ValidateUnc, L"\\\\nosuchhost\\data"), ERROR_BAD_NET_NAME);
    WCHAR Windows[MAX_PATH];
    GetWindowsDirectoryW(Windows, _countof(Windows));
    ok_long(Validate(ValidateUnc, Windows), NO_ERROR);
    ok(Validate(ValidateUnc, L"nonsense") != NO_ERROR, "a name that is no path is valid\n");
    if (Session)
    {
        ok_long(Validate(ValidateUnc, Path(L"\\data\\hello.txt")), NO_ERROR);
        ok_long(Validate(ValidateUnc, Path(L"\\data\\nosuch")), NO_ERROR);
        ok_long(Validate(ValidateUnc, Path(L"\\nosuch")), ERROR_BAD_NET_NAME);
        WNetCancelConnection2W(Path(L"\\data"), 0, TRUE);
    }
}

static void
CheckNoItem(int Line, PCWSTR Name, HRESULT Expected)
{
    CComHeapPtr<ITEMIDLIST> Pidl;
    HRESULT hr = SHParseDisplayName(Name, NULL, &Pidl, 0, NULL);

    ok_(__FILE__, Line)(hr == Expected && !Pidl, "%ls: hr %08lx, expected %08lx\n", Name, hr, Expected);
}

static void
TestWNetEnum(void)
{
    CStringW Remote = Path(L"");
    NETRESOURCEW Resource = { 0 };
    BYTE Buffer[4096];
    HANDLE Enum = NULL;
    BOOL Data = FALSE;
    DWORD Error;

    Resource.dwScope = RESOURCE_GLOBALNET;
    Resource.dwUsage = RESOURCEUSAGE_CONTAINER;
    Resource.lpRemoteName = Remote.GetBuffer();
    Error = WNetOpenEnumW(RESOURCE_GLOBALNET, RESOURCETYPE_ANY, 0, &Resource, &Enum);
    ok_long(Error, NO_ERROR);
    while (Error == NO_ERROR)
    {
        LPNETRESOURCEW Entry = (LPNETRESOURCEW)Buffer;
        DWORD Count = 1, Size = sizeof(Buffer);

        Error = WNetEnumResourceW(Enum, &Count, Buffer, &Size);
        if (Error != NO_ERROR)
            break;
        ok(Entry->dwScope == RESOURCE_GLOBALNET && Entry->dwType == RESOURCETYPE_DISK &&
           Entry->dwDisplayType == RESOURCEDISPLAYTYPE_SHARE && Entry->dwUsage == RESOURCEUSAGE_CONNECTABLE &&
           !Entry->lpLocalName && Entry->lpComment && !Entry->lpComment[0], "\"%ls\": scope %lu type %lu display %lu usage %lu\n",
           Entry->lpRemoteName, Entry->dwScope, Entry->dwType, Entry->dwDisplayType, Entry->dwUsage);
        ok(!lstrcmpW(Entry->lpProvider, L"Microsoft Windows Network"), "provider \"%ls\"\n", Entry->lpProvider);
        if (!lstrcmpW(Entry->lpRemoteName, Path(L"\\data")))
            Data = TRUE;
    }
    ok_long(Error, ERROR_NO_MORE_ITEMS);
    ok(Data, "\"data\" is not listed\n");
    WNetCloseEnum(Enum);
}

static UINT s_Windows;
static WCHAR s_Letter;
static HWND s_Owner;

/* gives up every window that opens */
static LRESULT CALLBACK
CancelWindow(int Code, WPARAM wParam, LPARAM lParam)
{
    if (Code == HCBT_ACTIVATE && (HWND)wParam != s_Owner && !GetPropW((HWND)wParam, L"LntTestSeen"))
    {
        SetPropW((HWND)wParam, L"LntTestSeen", (HANDLE)1);
        s_Windows++;
        PostMessageW((HWND)wParam, WM_COMMAND, IDCANCEL, 0);
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static void
CheckRefused(int Line, IShellFolder *Folder, HWND Owner, UINT Windows, HRESULT Expected)
{
    CComPtr<IEnumIDList> Enum;
    PITEMID_CHILD Child = NULL;
    HRESULT hr;

    s_Windows = 0;
    hr = Folder->EnumObjects(Owner, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &Enum);
    if (hr == S_OK)
        hr = Enum->Next(1, &Child, NULL);
    ILFree(Child);
    ok_(__FILE__, Line)(hr == Expected && s_Windows == Windows, "hr %08lx after %u windows, expected %08lx after %u\n", hr,
                        s_Windows, Expected, Windows);
}

/* a folder and a drive whose server wants an account: opening them in a window asks for one */
static void
TestPrompt(IShellFolder *ShareFolder)
{
    PLNT_RESTORE_CONNECTIONS Restore;
    WCHAR Letter[] = { s_Letter, L':', 0 }, Drive[] = { s_Letter, L':', L'\\', 0 };
    WCHAR Key[] = L"Network\\?";
    CComHeapPtr<ITEMIDLIST> Pidl;
    CComPtr<IShellFolder> DriveFolder;
    DWORD Error, Type = 1, ProviderType = WNNC_NET_LANMAN;
    HHOOK Hook;
    HRESULT hr;

    if (!GetProcAddress(GetModuleHandleW(L"shell32.dll"), LNT_CONNECT_NETWORK_FOLDER_ENTRY))
    {
        skip("the window of this system belongs to another process\n");
        return;
    }
    Key[ARRAYSIZE(Key) - 2] = s_Letter;
    Restore = (PLNT_RESTORE_CONNECTIONS)GetProcAddress(LoadLibraryW(L"mpr.dll"), LNT_RESTORE_CONNECTIONS_ENTRY);
    ok(Restore != NULL, "mpr brings no drives back\n");
    s_Owner = CreateWindowW(L"STATIC", L"owner", WS_OVERLAPPEDWINDOW, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    Hook = SetWindowsHookExW(WH_CBT, CancelWindow, NULL, GetCurrentThreadId());
    ok(s_Owner && Hook, "no window: %lu\n", GetLastError());
    if (!s_Owner || !Hook)
    {
        DestroyWindow(s_Owner);
        return;
    }

    CheckRefused(__LINE__, ShareFolder, NULL, 0, HRESULT_FROM_WIN32(ERROR_LOGON_FAILURE));
    CheckRefused(__LINE__, ShareFolder, s_Owner, 1, HRESULT_FROM_WIN32(ERROR_CANCELLED));

    CStringW Remote = Path(L"\\data");
    PCWSTR Provider = L"Microsoft Windows Network";
    SHSetValueW(HKEY_CURRENT_USER, Key, L"RemotePath", REG_SZ, (PCWSTR)Remote, (Remote.GetLength() + 1) * sizeof(WCHAR));
    SHSetValueW(HKEY_CURRENT_USER, Key, L"UserName", REG_SZ, s_User, (lstrlenW(s_User) + 1) * sizeof(WCHAR));
    SHSetValueW(HKEY_CURRENT_USER, Key, L"ProviderName", REG_SZ, Provider, (lstrlenW(Provider) + 1) * sizeof(WCHAR));
    SHSetValueW(HKEY_CURRENT_USER, Key, L"ProviderType", REG_DWORD, &ProviderType, sizeof(ProviderType));
    SHSetValueW(HKEY_CURRENT_USER, Key, L"ConnectionType", REG_DWORD, &Type, sizeof(Type));
    Error = Restore ? Restore() : ERROR_PROC_NOT_FOUND;
    ok_long(Error, NO_ERROR);
    ok((GetLogicalDrives() & (1 << (s_Letter - L'A'))) != 0 && GetDriveTypeW(Drive) == DRIVE_REMOTE, "drives %lx, type %u\n",
       GetLogicalDrives(), GetDriveTypeW(Drive));
    hr = SHParseDisplayName(Drive, NULL, &Pidl, 0, NULL);
    ok(hr == S_OK, "hr %08lx\n", hr);
    if (hr == S_OK)
        hr = SHBindToObject(NULL, Pidl, NULL, IID_PPV_ARG(IShellFolder, &DriveFolder));
    ok(hr == S_OK, "hr %08lx\n", hr);
    if (hr == S_OK)
    {
        CheckRefused(__LINE__, DriveFolder, NULL, 0, HRESULT_FROM_WIN32(ERROR_LOGON_FAILURE));
        CheckRefused(__LINE__, DriveFolder, s_Owner, 1, HRESULT_FROM_WIN32(ERROR_CANCELLED));
        /* with an account that the server knows nobody is asked */
        NETRESOURCEW Resource = { 0 };
        Resource.lpRemoteName = Remote.GetBuffer();
        Error = WNetAddConnection2W(&Resource, s_Password, s_User, CONNECT_TEMPORARY);
        ok_long(Error, NO_ERROR);
        CheckRefused(__LINE__, DriveFolder, s_Owner, 0, S_OK);
        WNetCancelConnection2W(Path(L"\\data"), 0, TRUE);
    }
    Error = WNetCancelConnection2W(Letter, CONNECT_UPDATE_PROFILE, TRUE);
    ok_long(Error, NO_ERROR);
    UnhookWindowsHookEx(Hook);
    DestroyWindow(s_Owner);
}

/* what "This PC" says of a drive on a share */
static void
TestDrive(void)
{
    WCHAR Letter[] = { s_Letter, L':', 0 }, Drive[] = { s_Letter, L':', L'\\', 0 };
    CStringW Remote = Path(L"\\data"), Name = CStringW(L"data (") + Path(L") (") + Letter + L")";
    CComHeapPtr<ITEMIDLIST> Pidl;
    CComPtr<IShellFolder2> Folder;
    NETRESOURCEW Resource = { 0 };
    PCUITEMID_CHILD Child;
    DWORD Error;
    HRESULT hr;

    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpLocalName = Letter;
    Resource.lpRemoteName = Remote.GetBuffer();
    Error = WNetAddConnection2W(&Resource, s_Password, s_User, CONNECT_TEMPORARY);
    ok_long(Error, NO_ERROR);
    hr = SHParseDisplayName(Drive, NULL, &Pidl, 0, NULL);
    ok(hr == S_OK, "hr %08lx\n", hr);
    if (hr == S_OK)
    {
        CheckName(__LINE__, Pidl, SIGDN_NORMALDISPLAY, Name);
        CheckName(__LINE__, Pidl, SIGDN_PARENTRELATIVE, Name);
        CheckName(__LINE__, Pidl, SIGDN_PARENTRELATIVEEDITING, CStringW(L"data (") + Path(L")"));
        CheckName(__LINE__, Pidl, SIGDN_FILESYSPATH, Drive);
        hr = SHBindToParent(Pidl, IID_PPV_ARG(IShellFolder2, &Folder), &Child);
        ok(hr == S_OK, "hr %08lx\n", hr);
        if (hr == S_OK)
        {
            CheckValue(__LINE__, Folder, Child, PKEY_Capacity, VT_UI8);
            CheckValue(__LINE__, Folder, Child, PKEY_FreeSpace, VT_UI8);
        }
    }
    Error = WNetCancelConnection2W(Letter, 0, TRUE);
    ok_long(Error, NO_ERROR);
}

START_TEST(NetworkFolder)
{
    const SFGAOF ServerAttributes = SFGAO_CANLINK | SFGAO_READONLY | SFGAO_FOLDER | SFGAO_HASSUBFOLDER |
                                    SFGAO_FILESYSANCESTOR | SFGAO_STORAGEANCESTOR;
    const SFGAOF ShareAttributes = SFGAO_CANCOPY | SFGAO_CANLINK | SFGAO_STORAGE | SFGAO_HASPROPSHEET | SFGAO_DROPTARGET |
                                   SFGAO_FILESYSTEM | SFGAO_FOLDER | SFGAO_HASSUBFOLDER | SFGAO_FILESYSANCESTOR |
                                   SFGAO_STORAGEANCESTOR;
    CComHeapPtr<ITEMIDLIST> NetworkPidl;
    CComHeapPtr<WCHAR> Network;
    CComHeapPtr<ITEMIDLIST> Pidl;
    CComPtr<IShellFolder2> Folder;
    CComPtr<IEnumIDList> Enum;
    NETRESOURCEW Resource = { 0 };
    DWORD Error;
    HRESULT hr;

    if (!GetEnvironmentVariableW(L"LNT_SMB_SERVER", s_Server, _countof(s_Server)) ||
        !GetEnvironmentVariableW(L"LNT_SMB_USER", s_User, _countof(s_User)) ||
        !GetEnvironmentVariableW(L"LNT_SMB_PASSWORD", s_Password, _countof(s_Password)))
    {
        skip("LNT_SMB_SERVER, LNT_SMB_USER and LNT_SMB_PASSWORD name no server\n");
        return;
    }
    s_Letter = UncFreeLetter();
    ok(s_Letter != 0, "no free drive letter\n");
    if (!s_Letter)
        return;
    CoInitialize(NULL);

    ok(SHGetSpecialFolderLocation(NULL, CSIDL_NETWORK, &NetworkPidl) == S_OK &&
       SHGetNameFromIDList(NetworkPidl, SIGDN_DESKTOPABSOLUTEPARSING, &Network) == S_OK, "no Network folder\n");

    /* a logon that is refused ends the one a test before this one left */
    CStringW Remote = Path(L"\\IPC$");
    Resource.lpRemoteName = Remote.GetBuffer();
    Error = WNetAddConnection2W(&Resource, L"wrong", L"nobody1", CONNECT_TEMPORARY);
    ok_long(Error, ERROR_LOGON_FAILURE);

    /* a server that wants another account has a folder, whose shares are refused */
    CheckItem(__LINE__, Path(L""), 2, ServerAttributes, s_Server, s_Server, Path(L""), Path(L""), NULL, Network);
    hr = BindServer(Pidl, Folder);
    ok(hr == S_OK, "hr %08lx\n", hr);
    if (hr == S_OK)
    {
        hr = Folder->EnumObjects(NULL, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &Enum);
        ok(hr == E_ACCESSDENIED, "hr %08lx\n", hr);
    }
    TestValidate(FALSE);

    Error = WNetAddConnection2W(&Resource, s_Password, s_User, CONNECT_TEMPORARY);
    ok_long(Error, NO_ERROR);
    CheckItem(__LINE__, Path(L""), 2, ServerAttributes, s_Server, s_Server, Path(L""), Path(L""), NULL, Network);
    CheckItem(__LINE__, Path(L"\\"), 2, ServerAttributes, s_Server, s_Server, Path(L""), Path(L""), NULL, Network);
    CheckItem(__LINE__, Path(L"\\data"), 3, ShareAttributes, CStringW(L"data (") + Path(L")"), L"data", L"data", L"data",
              Path(L"\\data"), Path(L""));
    CheckItem(__LINE__, Path(L"\\data\\"), 3, ShareAttributes, CStringW(L"data (") + Path(L")"), L"data", L"data", L"data",
              Path(L"\\data"), Path(L""));
    if (SUCCEEDED(SHParseDisplayName(Path(L"\\data\\hello.txt"), NULL, &(Pidl.Free(), Pidl), 0, NULL)))
    {
        ok(Depth(Pidl) == 4, "%u items\n", Depth(Pidl));
        CheckName(__LINE__, Pidl, SIGDN_FILESYSPATH, Path(L"\\data\\hello.txt"));
    }
    else
    {
        ok(0, "hello.txt is not there\n");
    }
    CheckNoItem(__LINE__, Path(L"\\nosuch"), HRESULT_FROM_WIN32(ERROR_BAD_NET_NAME));
    CheckNoItem(__LINE__, Path(L"\\data\\nosuch"), HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
    CheckNoItem(__LINE__, L"\\\\nosuchhost\\data", HRESULT_FROM_WIN32(ERROR_BAD_NET_NAME));
    CheckShares(__LINE__, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, 0x3F);
    CheckShares(__LINE__, SHCONTF_FOLDERS | SHCONTF_INCLUDEHIDDEN | SHCONTF_INCLUDESUPERHIDDEN, 0x3F);
    CheckShares(__LINE__, SHCONTF_NONFOLDERS, 0);
    TestFolder();
    TestWNetEnum();
    TestDrive();
    TestValidate(TRUE);
    CComHeapPtr<ITEMIDLIST> SharePidl;
    CComPtr<IShellFolder> ShareFolder;
    hr = SHParseDisplayName(Path(L"\\data"), NULL, &SharePidl, 0, NULL);
    if (hr == S_OK)
        hr = SHBindToObject(NULL, SharePidl, NULL, IID_PPV_ARG(IShellFolder, &ShareFolder));
    ok(hr == S_OK, "hr %08lx\n", hr);
    Error = WNetCancelConnection2W(Path(L"\\IPC$"), 0, TRUE);
    ok_long(Error, NO_ERROR);

    Remote = Path(L"\\IPC$");
    Resource.lpRemoteName = Remote.GetBuffer();
    Error = WNetAddConnection2W(&Resource, L"wrong", L"nobody1", CONNECT_TEMPORARY);
    ok_long(Error, ERROR_LOGON_FAILURE);
    if (ShareFolder)
        TestPrompt(ShareFolder);
}
