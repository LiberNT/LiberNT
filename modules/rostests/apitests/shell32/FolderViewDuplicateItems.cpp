/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify CDefView does not create duplicate items on SHChangeNotify rename/move/create
 */

#include "shelltest.h"
#include <shldisp.h>
#include <shdispid.h>
#include <strsafe.h>
#include <shellutils.h>

static LRESULT CALLBACK
DupHostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

class CDupHostBrowser : public IShellBrowser
{
public:
    HWND m_hwnd;

    CDupHostBrowser() : m_hwnd(NULL)
    {
        WNDCLASSW wc = { 0 };
        wc.lpfnWndProc = DupHostWndProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"FolderViewDuplicateItemsHost";
        RegisterClassW(&wc);
        m_hwnd = CreateWindowExW(0, wc.lpszClassName, L"host", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                 0, 0, 400, 300, NULL, NULL, wc.hInstance, NULL);
    }

    ~CDupHostBrowser()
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

class CDupEnumDoneSink : public IDispatch
{
public:
    BOOL m_Done;

    CDupEnumDoneSink() : m_Done(FALSE)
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

static void
PumpMessages(DWORD Ms)
{
    DWORD End = GetTickCount() + Ms;
    MSG msg;

    while ((LONG)(End - GetTickCount()) > 0)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    }
}

static int
CountMatchingItems(IFolderView *View, IShellFolder *Folder, PCWSTR Name)
{
    int Count = 0, Matches = 0;

    if (FAILED(View->ItemCount(SVGIO_ALLVIEW, &Count)))
        return -1;
    for (int i = 0; i < Count; i++)
    {
        PITEMID_CHILD Child = NULL;
        STRRET Str;
        WCHAR Text[MAX_PATH];

        if (SUCCEEDED(View->Item(i, &Child)) &&
            SUCCEEDED(Folder->GetDisplayNameOf(Child, SHGDN_INFOLDER | SHGDN_FORPARSING, &Str)) &&
            SUCCEEDED(StrRetToBufW(&Str, Child, Text, _countof(Text))) &&
            lstrcmpiW(Text, Name) == 0)
        {
            Matches++;
        }
        ILFree(Child);
    }
    return Matches;
}

START_TEST(FolderViewDuplicateItems)
{
    WCHAR BaseDir[MAX_PATH], Dir[MAX_PATH], OutsideDir[MAX_PATH];
    WCHAR PathA[MAX_PATH], PathB[MAX_PATH], PathSub[MAX_PATH], OutsideSrc[MAX_PATH], OutsideSub[MAX_PATH];
    CComPtr<IShellFolder> Desktop, Folder;
    CComPtr<IShellView> ShellView;
    CComPtr<IFolderView> View;
    CComPtr<IDispatch> Background;
    CComPtr<IConnectionPointContainer> Container;
    CComPtr<IConnectionPoint> Point;
    PIDLIST_RELATIVE Pidl = NULL;
    CDupEnumDoneSink Sink;
    DWORD Cookie = 0;
    FOLDERSETTINGS Settings = { FVM_DETAILS, 0 };
    RECT rc = { 0, 0, 300, 200 };
    HWND ViewWindow = NULL;
    int Count = 0;
    HRESULT hr;
    HANDLE File;

    hr = CoInitialize(NULL);
    ok_hex(hr, S_OK);

    GetTempPathW(_countof(BaseDir), BaseDir);
    StringCchPrintfW(Dir, _countof(Dir), L"%sFolderViewDup_%lu", BaseDir, GetCurrentProcessId());
    StringCchPrintfW(OutsideDir, _countof(OutsideDir), L"%sFolderViewDupOut_%lu", BaseDir, GetCurrentProcessId());
    CreateDirectoryW(Dir, NULL);
    CreateDirectoryW(OutsideDir, NULL);

    StringCchPrintfW(PathA, _countof(PathA), L"%s\\a.txt", Dir);
    StringCchPrintfW(PathB, _countof(PathB), L"%s\\b.txt", Dir);
    StringCchPrintfW(PathSub, _countof(PathSub), L"%s\\sub", Dir);
    StringCchPrintfW(OutsideSrc, _countof(OutsideSrc), L"%s\\incoming.txt", OutsideDir);
    StringCchPrintfW(OutsideSub, _countof(OutsideSub), L"%s\\incomingsub", OutsideDir);

    File = CreateFileW(PathA, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File != INVALID_HANDLE_VALUE) CloseHandle(File);
    File = CreateFileW(PathB, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File != INVALID_HANDLE_VALUE) CloseHandle(File);

    {
        CDupHostBrowser Browser;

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
        }
        if (View && SUCCEEDED(View->ItemCount(SVGIO_ALLVIEW, &Count)) && Count < 2 && Cookie)
        {
            DWORD End = GetTickCount() + 5000;
            MSG msg;
            while (!Sink.m_Done && (LONG)(End - GetTickCount()) > 0)
            {
                while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
                {
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
                Sleep(10);
            }
            View->ItemCount(SVGIO_ALLVIEW, &Count);
        }
        ok_int(Count, 2);

        if (View && Folder && Count == 2)
        {
            /* 1. Duplicate SHCNE_CREATE for an existing item must not duplicate it. */
            SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW | SHCNF_FLUSH, PathA, NULL);
            PumpMessages(150);
            View->ItemCount(SVGIO_ALLVIEW, &Count);
            ok_int(Count, 2);
            ok_int(CountMatchingItems(View, Folder, L"a.txt"), 1);

            /* 2. Move-into-folder (SHCNE_RENAMEITEM with external source onto existing item) must not duplicate. */
            SHChangeNotify(SHCNE_RENAMEITEM, SHCNF_PATHW | SHCNF_FLUSH, OutsideSrc, PathA);
            PumpMessages(150);
            View->ItemCount(SVGIO_ALLVIEW, &Count);
            ok_int(Count, 2);
            ok_int(CountMatchingItems(View, Folder, L"a.txt"), 1);

            /* 3. In-folder rename replacing an existing item (b.txt -> a.txt) must leave one a.txt, not two. */
            ok(MoveFileExW(PathB, PathA, MOVEFILE_REPLACE_EXISTING) != FALSE, "MoveFileExW failed: %lu\n", GetLastError());
            SHChangeNotify(SHCNE_RENAMEITEM, SHCNF_PATHW | SHCNF_FLUSH, PathB, PathA);
            PumpMessages(150);
            View->ItemCount(SVGIO_ALLVIEW, &Count);
            ok_int(Count, 1);
            ok_int(CountMatchingItems(View, Folder, L"a.txt"), 1);
            ok_int(CountMatchingItems(View, Folder, L"b.txt"), 0);

            /* 4. Duplicate SHCNE_MKDIR and external SHCNE_RENAMEFOLDER onto existing folder must not duplicate. */
            ok(CreateDirectoryW(PathSub, NULL) != FALSE, "CreateDirectoryW failed: %lu\n", GetLastError());
            SHChangeNotify(SHCNE_MKDIR, SHCNF_PATHW | SHCNF_FLUSH, PathSub, NULL);
            SHChangeNotify(SHCNE_MKDIR, SHCNF_PATHW | SHCNF_FLUSH, PathSub, NULL);
            SHChangeNotify(SHCNE_RENAMEFOLDER, SHCNF_PATHW | SHCNF_FLUSH, OutsideSub, PathSub);
            PumpMessages(150);
            View->ItemCount(SVGIO_ALLVIEW, &Count);
            ok_int(Count, 2);
            ok_int(CountMatchingItems(View, Folder, L"sub"), 1);
        }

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

    RemoveDirectoryW(PathSub);
    DeleteFileW(PathA);
    DeleteFileW(PathB);
    RemoveDirectoryW(Dir);
    RemoveDirectoryW(OutsideDir);
    CoUninitialize();
}
