/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for a folder view and a folder tree that are resized again while they resize their control
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "shelltest.h"
#include <commctrl.h>
#include <shellutils.h>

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
        wc.lpszClassName = L"FolderViewResizeHost";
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

#define MAX_NESTED 100

static HWND ViewWindow;
static UINT NestedMessage, Nested;
static BOOL Repeat, Inside;

static LRESULT CALLBACK
WatchProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    if (msg == NestedMessage)
    {
        NestedMessage = 0;
        Nested++;
        SetWindowPos(ViewWindow, NULL, 0, 0, 220, 260, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    else if (Repeat && msg == WM_WINDOWPOSCHANGING && !Inside && Nested < MAX_NESTED)
    {
        Inside = TRUE;
        Nested++;
        SetWindowPos(ViewWindow, NULL, 0, 0, 220 + (Nested & 1), 260, SWP_NOZORDER | SWP_NOACTIVATE);
        Inside = FALSE;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

static void
CheckFilled(HWND Child, PCSTR When, LONG Width, LONG Height, BOOL KeepsFirstSize)
{
    const RECT First = { 0, 0, 340, 180 };
    RECT View, Box;

    GetClientRect(ViewWindow, &View);
    GetWindowRect(Child, &Box);
    MapWindowPoints(NULL, ViewWindow, (POINT *)&Box, 2);
    ok(View.right == Width && View.bottom == Height, "%s: the view is %ldx%ld instead of %ldx%ld\n", When, View.right,
       View.bottom, Width, Height);
    ok(EqualRect(&View, &Box) || broken(KeepsFirstSize && EqualRect(&First, &Box)) /* Windows 11 */,
       "%s: the control is at %ld,%ld-%ld,%ld in a view of %ldx%ld\n", When, Box.left, Box.top, Box.right,
       Box.bottom, View.right, View.bottom);
}

static void
CheckNested(HWND Child, HWND Watched, UINT Message, PCSTR When, BOOL KeepsFirstSize)
{
    SetWindowPos(ViewWindow, NULL, 0, 0, 300, 200, SWP_NOZORDER | SWP_NOACTIVATE);
    CheckFilled(Child, "Before", 300, 200, FALSE);
    Nested = 0;
    NestedMessage = Message;
    ok(SetWindowSubclass(Watched, WatchProc, 1, 0), "%s: SetWindowSubclass failed\n", When);
    SetWindowPos(ViewWindow, NULL, 0, 0, 340, 180, SWP_NOZORDER | SWP_NOACTIVATE);
    RemoveWindowSubclass(Watched, WatchProc, 1);
    ok(Nested == 1, "%s: the view was resized again %u times\n", When, Nested);
    NestedMessage = 0;
    CheckFilled(Child, When, 220, 260, KeepsFirstSize);
}

static void
CheckEnds(HWND Child)
{
    Nested = 0;
    Repeat = TRUE;
    ok(SetWindowSubclass(Child, WatchProc, 1, 0), "SetWindowSubclass failed\n");
    SetWindowPos(ViewWindow, NULL, 0, 0, 300, 200, SWP_NOZORDER | SWP_NOACTIVATE);
    RemoveWindowSubclass(Child, WatchProc, 1);
    Repeat = FALSE;
    ok(Nested != 0 && Nested < MAX_NESTED, "The control was moved %u times for one resize\n", Nested);
}

static void
CheckControl(HWND Child, BOOL IsTree)
{
    CheckNested(Child, ViewWindow, WM_SIZE, "Resized again before the view handles WM_SIZE", IsTree);
    CheckNested(Child, Child, WM_WINDOWPOSCHANGING, "Resized again while the control is moved", TRUE);
    CheckNested(Child, Child, WM_SIZE, "Resized again while the control handles WM_SIZE", FALSE);
    CheckEnds(Child);
}

static void
TestTree(HWND Host)
{
    CComPtr<INameSpaceTreeControl> Control;
    CComPtr<IOleWindow> Window;
    RECT rc = { 0, 0, 300, 200 };
    HWND Tree;
    HRESULT hr;

    hr = CoCreateInstance(CLSID_NamespaceTreeControl, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(INameSpaceTreeControl, &Control));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = Control->Initialize(Host, &rc, NSTCS_HASEXPANDOS);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = Control->QueryInterface(IID_PPV_ARG(IOleWindow, &Window));
    ok_hex(hr, S_OK);
    if (Window)
        hr = Window->GetWindow(&ViewWindow);
    ok_hex(hr, S_OK);
    Tree = SUCCEEDED(hr) ? FindWindowExW(ViewWindow, NULL, WC_TREEVIEWW, NULL) : NULL;
    if (Tree)
        CheckControl(Tree, TRUE);
    else
        skip("The folder tree has no tree view control\n");
    if (ViewWindow)
        DestroyWindow(ViewWindow);
    ViewWindow = NULL;
}

START_TEST(FolderViewResize)
{
    WCHAR Dir[MAX_PATH];
    CComPtr<IShellFolder> Desktop, Folder;
    CComPtr<IShellView> ShellView;
    PIDLIST_RELATIVE Pidl = NULL;
    FOLDERSETTINGS Settings = { FVM_DETAILS, 0 };
    RECT rc = { 0, 0, 300, 200 };
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    GetWindowsDirectoryW(Dir, _countof(Dir));
    {
        CHostBrowser Browser;

        ok(Browser.m_hwnd != NULL, "The host window could not be created: %lu\n", GetLastError());
        hr = Browser.m_hwnd ? SHGetDesktopFolder(&Desktop) : E_FAIL;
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
            HWND List = FindWindowExW(ViewWindow, NULL, WC_LISTVIEWW, NULL);

            if (List)
                CheckControl(List, FALSE);
            else
                skip("The view has no list view control\n");
            ShellView->DestroyViewWindow();
            ViewWindow = NULL;
        }
        if (Browser.m_hwnd)
            TestTree(Browser.m_hwnd);
        ShellView.Release();
        Folder.Release();
        Desktop.Release();
    }
    ILFree(Pidl);
    CoUninitialize();
}
