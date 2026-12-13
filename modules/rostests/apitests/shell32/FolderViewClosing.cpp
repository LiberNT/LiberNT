/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for system messages that reach a folder view while it closes
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "shelltest.h"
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
        wc.lpszClassName = L"FolderViewClosingHost";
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

static HWND ClosingView;
static IFolderView *ClosingFolderView;
static PCSTR Step;
static UINT Reached, Dialogs;

static VOID
CheckNoItems(UINT Flags)
{
    int Count = -1;
    HRESULT hr = ClosingFolderView->ItemCount(Flags, &Count);

    ok(hr == E_FAIL, "ItemCount(%#x) gave %#lx\n", Flags, hr);
    ok(Count == 0, "ItemCount(%#x) counted %d items\n", Flags, Count);
}

static LRESULT CALLBACK
CbtProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    WCHAR Class[32];

    if (nCode == HCBT_CREATEWND && Step && GetClassNameW((HWND)wParam, Class, _countof(Class)) &&
        !wcscmp(Class, L"#32770"))
    {
        Dialogs++;
        ok(FALSE, "%s made the closing view show an error\n", Step);
        return 1;
    }
    if (nCode == HCBT_DESTROYWND && ClosingView && (HWND)wParam == ClosingView)
    {
        ClosingView = NULL;
        Reached++;
        Step = "WM_SETTINGCHANGE";
        SendMessageW((HWND)wParam, WM_SETTINGCHANGE, 0, 0);
        Step = "WM_SYSCOLORCHANGE";
        SendMessageW((HWND)wParam, WM_SYSCOLORCHANGE, 0, 0);
        Step = "WM_THEMECHANGED";
        SendMessageW((HWND)wParam, WM_THEMECHANGED, 0, 0);
        Step = "IFolderView::ItemCount";
        CheckNoItems(SVGIO_ALLVIEW);
        CheckNoItems(SVGIO_SELECTION);
        Step = NULL;
    }
    return CallNextHookEx(NULL, nCode, wParam, lParam);
}

START_TEST(FolderViewClosing)
{
    WCHAR Dir[MAX_PATH];
    CComPtr<IShellFolder> Desktop, Folder;
    CComPtr<IShellView> ShellView;
    CComPtr<IFolderView> View;
    PIDLIST_RELATIVE Pidl = NULL;
    FOLDERSETTINGS Settings = { FVM_DETAILS, 0 };
    RECT rc = { 0, 0, 300, 200 };
    HWND ViewWindow = NULL;
    HHOOK Hook;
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
            hr = ShellView->QueryInterface(IID_PPV_ARG(IFolderView, &View));
            ok_hex(hr, S_OK);
        }
        Hook = SetWindowsHookExW(WH_CBT, CbtProc, NULL, GetCurrentThreadId());
        ok(Hook != NULL, "SetWindowsHookExW failed: %lu\n", GetLastError());
        if (View && Hook)
        {
            ClosingView = ViewWindow;
            ClosingFolderView = View;
            hr = ShellView->DestroyViewWindow();
            ok_hex(hr, S_OK);
            if (SUCCEEDED(hr))
            {
                ok_int(Reached, 1);
                ok_int(Dialogs, 0);
            }
        }
        else if (ViewWindow)
        {
            ShellView->DestroyViewWindow();
        }
        if (Hook)
            UnhookWindowsHookEx(Hook);
        View.Release();
        ShellView.Release();
        Folder.Release();
        Desktop.Release();
        ILFree(Pidl);
    }
    CoUninitialize();
}
