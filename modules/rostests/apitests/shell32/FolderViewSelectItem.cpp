/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for IFolderView::SelectItem on the default folder view
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "shelltest.h"
#include <shldisp.h>
#include <shdispid.h>
#include <strsafe.h>
#include <shellutils.h>
#include <versionhelpers.h>

static const PCWSTR FileNames[] = { L"a.txt", L"b.txt", L"c.txt" };

static LRESULT CALLBACK
HostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

class CHostBrowser : public IShellBrowser
{
public:
    HWND m_hwnd;

    CHostBrowser() : m_hwnd(NULL)
    {
        WNDCLASSW wc = { 0 };
        wc.lpfnWndProc = HostWndProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"FolderViewSelectItemHost";
        RegisterClassW(&wc);
        m_hwnd = CreateWindowExW(0, wc.lpszClassName, L"host", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                 0, 0, 400, 300, NULL, NULL, wc.hInstance, NULL);
    }

    ~CHostBrowser()
    {
        if (m_hwnd)
            DestroyWindow(m_hwnd);
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IOleWindow) || IsEqualIID(riid, IID_IShellBrowser))
        {
            *ppv = static_cast<IShellBrowser *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP GetWindow(HWND *phwnd) override { *phwnd = m_hwnd; return S_OK; }
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP InsertMenusSB(HMENU, LPOLEMENUGROUPWIDTHS) override { return E_NOTIMPL; }
    STDMETHODIMP SetMenuSB(HMENU, HOLEMENU, HWND) override { return E_NOTIMPL; }
    STDMETHODIMP RemoveMenusSB(HMENU) override { return E_NOTIMPL; }
    STDMETHODIMP SetStatusTextSB(LPCOLESTR) override { return E_NOTIMPL; }
    STDMETHODIMP EnableModelessSB(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP TranslateAcceleratorSB(MSG *, WORD) override { return E_NOTIMPL; }
    STDMETHODIMP BrowseObject(PCUIDLIST_RELATIVE, UINT) override { return E_NOTIMPL; }
    STDMETHODIMP GetViewStateStream(DWORD, IStream **) override { return E_NOTIMPL; }
    STDMETHODIMP GetControlWindow(UINT, HWND *) override { return E_NOTIMPL; }
    STDMETHODIMP SendControlMsg(UINT, UINT, WPARAM, LPARAM, LRESULT *) override { return E_NOTIMPL; }
    STDMETHODIMP QueryActiveShellView(IShellView **) override { return E_NOTIMPL; }
    STDMETHODIMP OnViewWindowActive(IShellView *) override { return E_NOTIMPL; }
    STDMETHODIMP SetToolbarItems(LPTBBUTTONSB, UINT, UINT) override { return E_NOTIMPL; }
};

class CEnumDoneSink : public IDispatch
{
public:
    BOOL m_Done;

    CEnumDoneSink() : m_Done(FALSE)
    {
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDispatch) ||
            IsEqualIID(riid, DIID_DShellFolderViewEvents))
        {
            *ppv = static_cast<IDispatch *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP GetTypeInfoCount(UINT *pctinfo) override { *pctinfo = 0; return S_OK; }
    STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo **) override { return E_NOTIMPL; }
    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *, UINT, LCID, DISPID *) override { return E_NOTIMPL; }
    STDMETHODIMP Invoke(DISPID dispid, REFIID, LCID, WORD, DISPPARAMS *, VARIANT *, EXCEPINFO *, UINT *) override
    {
        if (dispid == DISPID_FILELISTENUMDONE)
            m_Done = TRUE;
        return S_OK;
    }
};

static int
FindItem(IFolderView *View, IShellFolder *Folder, PCWSTR Name)
{
    int Count = 0;

    if (FAILED(View->ItemCount(SVGIO_ALLVIEW, &Count)))
        return -1;
    for (int i = 0; i < Count; i++)
    {
        PITEMID_CHILD Child = NULL;
        STRRET Str;
        WCHAR Text[MAX_PATH];
        BOOL Match = FALSE;

        if (SUCCEEDED(View->Item(i, &Child)) &&
            SUCCEEDED(Folder->GetDisplayNameOf(Child, SHGDN_INFOLDER | SHGDN_FORPARSING, &Str)) &&
            SUCCEEDED(StrRetToBufW(&Str, Child, Text, _countof(Text))))
            Match = !_wcsicmp(Text, Name);
        ILFree(Child);
        if (Match)
            return i;
    }
    return -1;
}

static UINT
SelectedCount(IFolderView *View)
{
    int Count = 0;

    return SUCCEEDED(View->ItemCount(SVGIO_SELECTION, &Count)) ? (UINT)Count : (UINT)-1;
}

static VOID
TestSelectItem(IFolderView *View, IShellFolder *Folder)
{
    int Item0 = FindItem(View, Folder, L"a.txt");
    int Item1 = FindItem(View, Folder, L"b.txt");
    int Focused = -1;
    HRESULT hr;

    ok(Item0 >= 0 && Item1 >= 0, "items %d %d\n", Item0, Item1);
    if (Item0 < 0 || Item1 < 0)
        return;

    hr = View->SelectItem(Item1, SVSI_SELECT | SVSI_FOCUSED | SVSI_DESELECTOTHERS);
    ok_hex(hr, S_OK);
    hr = View->GetFocusedItem(&Focused);
    ok_hex(hr, S_OK);
    ok_int(Focused, Item1);
    ok_int(SelectedCount(View), 1);

    hr = View->SelectItem(Item0, SVSI_FOCUSED);
    ok_hex(hr, S_OK);
    Focused = -1;
    hr = View->GetFocusedItem(&Focused);
    ok_hex(hr, S_OK);
    ok_int(Focused, Item0);
    ok_int(SelectedCount(View), 1);

    hr = View->SelectItem(Item0, SVSI_SELECT);
    ok_hex(hr, S_OK);
    ok_int(SelectedCount(View), 2);
    Focused = -1;
    hr = View->GetFocusedItem(&Focused);
    ok_hex(hr, S_OK);
    ok_int(Focused, Item0);

    hr = View->SelectItem(Item1, SVSI_DESELECT);
    ok_hex(hr, S_OK);
    ok_int(SelectedCount(View), 1);
}

static VOID
TestProfileChanges(IFolderView *View, PCWSTR Directory)
{
    WCHAR Name[64], Path[MAX_PATH];
    GUID Id;
    CComPtr<IShellFolder> Folder;
    HRESULT hr = View->GetFolder(IID_PPV_ARG(IShellFolder, &Folder));
    ok_hex(hr, S_OK);
    if (!Folder)
        return;

    hr = CoCreateGuid(&Id);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    StringFromGUID2(Id, Name, _countof(Name));
    StringCchCatW(Name, _countof(Name), L".txt");
    hr = StringCchPrintfW(Path, _countof(Path), L"%s\\%s", Directory, Name);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Profile file creation failed, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    CloseHandle(File);

    PIDLIST_ABSOLUTE Item = ILCreateFromPathW(Path);
    ok(Item != NULL, "No PIDL for the profile file\n");
    if (Item)
    {
        SHChangeNotify(SHCNE_CREATE, SHCNF_IDLIST | SHCNF_FLUSH, Item, NULL);
        int Index = FindItem(View, Folder, Name);
        if (IsReactOS())
            ok(Index >= 0, "Profile file missing after create notification\n");
        else
            trace("Profile file index immediately after create: %d\n", Index);
    }

    BOOL Deleted = DeleteFileW(Path);
    ok(Deleted, "Profile file deletion failed, error %lu\n", GetLastError());
    if (Item && Deleted)
    {
        SHChangeNotify(SHCNE_DELETE, SHCNF_IDLIST | SHCNF_FLUSH, Item, NULL);
        int Count = 0;
        ok_hex(View->ItemCount(SVGIO_ALLVIEW, &Count), S_OK);
        int Index = FindItem(View, Folder, Name);
        if (IsReactOS())
            ok_int(Index, -1);
        else
            trace("Profile file index immediately after delete: %d\n", Index);
    }
    ILFree(Item);
}

static VOID
TestProfileView()
{
    CHostBrowser Browser;
    PIDLIST_ABSOLUTE Root = NULL, Profile = NULL, Parent = NULL;
    IShellFolder *Folder = NULL;
    IShellView *ShellView = NULL;
    IFolderView *View = NULL;
    IPersistFolder2 *Persist = NULL;
    FOLDERSETTINGS Settings = { FVM_DETAILS, 0 };
    RECT rc = { 0, 0, 300, 200 };
    HWND Window = NULL;

    WCHAR Path[MAX_PATH];
    HRESULT hr = SHParseDisplayName(L"::{59031a47-3f72-44a7-89c5-5595fe6b30ee}", NULL, &Root, 0, NULL);
    if (SUCCEEDED(hr))
        hr = SHGetFolderPathW(NULL, CSIDL_PROFILE, NULL, SHGFP_TYPE_CURRENT, Path);
    if (SUCCEEDED(hr))
        hr = SHParseDisplayName(Path, NULL, &Profile, 0, NULL);
    if (SUCCEEDED(hr))
        hr = SHBindToObject(NULL, Root, NULL, IID_PPV_ARGS(&Folder));
    if (SUCCEEDED(hr))
    {
        CComPtr<IPersistFolder2> Outer;
        PIDLIST_ABSOLUTE Current = NULL;
        HRESULT Result = Folder->QueryInterface(IID_PPV_ARG(IPersistFolder2, &Outer));
        if (SUCCEEDED(Result))
            Result = Outer->GetCurFolder(&Current);
        ok_hex(Result, S_OK);
        ok(Current && ILIsEqual(Current, Root), "Outer folder lost its namespace root\n");
        ILFree(Current);
        hr = Folder->CreateViewObject(Browser.m_hwnd, IID_PPV_ARGS(&ShellView));
    }
    if (SUCCEEDED(hr))
        hr = ShellView->CreateViewWindow(NULL, &Settings, &Browser, &rc, &Window);
    if (SUCCEEDED(hr))
        hr = ShellView->QueryInterface(IID_PPV_ARGS(&View));
    if (SUCCEEDED(hr))
        hr = View->GetFolder(IID_PPV_ARGS(&Persist));
    if (SUCCEEDED(hr))
        hr = Persist->GetCurFolder(&Parent);
    ok_hex(hr, S_OK);
    ok(Parent != NULL, "View returned a null parent\n");
    if (Parent)
        ok(ILIsEqual(Parent, Profile), "View uses a different parent from profile notifications\n");
    if (SUCCEEDED(hr) && View && Parent)
        TestProfileChanges(View, Path);
    ILFree(Parent);
    if (Persist)
        Persist->Release();
    if (View)
        View->Release();
    if (Window)
        ShellView->DestroyViewWindow();
    if (ShellView)
        ShellView->Release();
    if (Folder)
        Folder->Release();
    ILFree(Profile);
    ILFree(Root);
}


START_TEST(FolderViewSelectItem)
{
    WCHAR Dir[MAX_PATH], Path[MAX_PATH];
    CComPtr<IShellFolder> Desktop, Folder;
    CComPtr<IShellView> ShellView;
    CComPtr<IFolderView> View;
    CComPtr<IDispatch> Background;
    CComPtr<IConnectionPointContainer> Container;
    CComPtr<IConnectionPoint> Point;
    PIDLIST_RELATIVE Pidl = NULL;
    CEnumDoneSink Sink;
    DWORD Cookie = 0;
    FOLDERSETTINGS Settings = { FVM_DETAILS, 0 };
    RECT rc = { 0, 0, 300, 200 };
    HWND ViewWindow = NULL;
    int Count = 0;
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok_hex(hr, S_OK);

    GetTempPathW(_countof(Dir), Dir);
    StringCchCatW(Dir, _countof(Dir), L"FolderViewSelectItem");
    CreateDirectoryW(Dir, NULL);
    for (UINT i = 0; i < _countof(FileNames); i++)
    {
        HANDLE File;

        StringCchPrintfW(Path, _countof(Path), L"%s\\%s", Dir, FileNames[i]);
        File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        ok(File != INVALID_HANDLE_VALUE, "%ls: %lu\n", Path, GetLastError());
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
    }

    {
        CHostBrowser Browser;

        hr = SHGetDesktopFolder(&Desktop);
        ok_hex(hr, S_OK);
        if (Desktop)
            hr = Desktop->ParseDisplayName(NULL, NULL, Dir, NULL, &Pidl, NULL);
        ok_hex(hr, S_OK);
        if (Pidl)
            hr = Desktop->BindToObject(Pidl, NULL, IID_PPV_ARG(IShellFolder, &Folder));
        ok_hex(hr, S_OK);
        if (Folder)
            hr = Folder->CreateViewObject(Browser.m_hwnd, IID_PPV_ARG(IShellView, &ShellView));
        ok_hex(hr, S_OK);
        if (ShellView)
            hr = ShellView->CreateViewWindow(NULL, &Settings, &Browser, &rc, &ViewWindow);
        ok_hex(hr, S_OK);
        if (ViewWindow)
        {
            ShellView->UIActivate(SVUIA_ACTIVATE_NOFOCUS);
            hr = ShellView->QueryInterface(IID_PPV_ARG(IFolderView, &View));
            ok_hex(hr, S_OK);
            hr = ShellView->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARG(IDispatch, &Background));
            ok_hex(hr, S_OK);
            if (Background && SUCCEEDED(Background->QueryInterface(IID_PPV_ARG(IConnectionPointContainer, &Container))) &&
                SUCCEEDED(Container->FindConnectionPoint(DIID_DShellFolderViewEvents, &Point)))
            {
                hr = Point->Advise(&Sink, &Cookie);
                ok_hex(hr, S_OK);
            }
            ok(Cookie != 0, "no DShellFolderViewEvents connection\n");
        }
        if (View && SUCCEEDED(View->ItemCount(SVGIO_ALLVIEW, &Count)) && Count < 3 && Cookie)
        {
            MSG msg;

            while (!Sink.m_Done && GetMessageW(&msg, NULL, 0, 0) > 0)
            {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            View->ItemCount(SVGIO_ALLVIEW, &Count);
        }
        ok_int(Count, 3);
        if (View && Count == 3)
            TestSelectItem(View, Folder);

        if (Point && Cookie)
            Point->Unadvise(Cookie);
        Point.Release();
        Container.Release();
        Background.Release();
        View.Release();
        if (ShellView)
        {
            ShellView->DestroyViewWindow();
            ShellView.Release();
        }
        Folder.Release();
        Desktop.Release();
        ILFree(Pidl);
    }

    for (UINT i = 0; i < _countof(FileNames); i++)
    {
        StringCchPrintfW(Path, _countof(Path), L"%s\\%s", Dir, FileNames[i]);
        DeleteFileW(Path);
    }
    RemoveDirectoryW(Dir);
    TestProfileView();
    CoUninitialize();
}
