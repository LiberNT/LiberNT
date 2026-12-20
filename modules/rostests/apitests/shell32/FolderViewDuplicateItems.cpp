/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify CDefView does not create duplicate items on SHChangeNotify rename/move/create
 * COPYRIGHT:   Copyright 2026 LiberNT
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
DispatchPendingMessages()
{
    MSG Message;
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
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

static BOOL
CreateTestDirectory(PCWSTR BaseDir, PWSTR Path)
{
    return GetTempFileNameW(BaseDir, L"fvd", 0, Path) && DeleteFileW(Path) && CreateDirectoryW(Path, NULL);
}

static BOOL
CreateTestFile(PCWSTR Path)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(File);
    return TRUE;
}

static void
NotifyReplacement(PCWSTR SourcePath, PCWSTR DestinationPath, PCIDLIST_ABSOLUTE SourcePidl = NULL)
{
    CComHeapPtr<ITEMIDLIST> Source(SourcePidl ? ILClone(SourcePidl) : ILCreateFromPathW(SourcePath));
    CComHeapPtr<ITEMIDLIST> Destination(ILCreateFromPathW(DestinationPath));
    ok(Source && Destination, "Could not resolve the replacement paths before moving the source\n");
    if (Source && Destination)
    {
        BOOL Moved = MoveFileExW(SourcePath, DestinationPath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED);
        ok(Moved, "MoveFileExW failed: %lu\n", GetLastError());
        if (Moved)
            SHChangeNotify(SHCNE_RENAMEITEM, SHCNF_IDLIST | SHCNF_FLUSH, Source, Destination);
    }
}

START_TEST(FolderViewDuplicateItems)
{
    WCHAR BaseDir[MAX_PATH], Dir[MAX_PATH], OutsideDir[MAX_PATH];
    WCHAR DesktopDir[MAX_PATH], Alias[MAX_PATH];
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
    DWORD Length;
    BOOL HaveDir = FALSE, HaveOutside = FALSE, HaveA = FALSE, HaveB = FALSE;
    BOOL HaveIncoming = FALSE, HaveSub = FALSE;
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    ok(SUCCEEDED(hr), "CoInitializeEx failed: %#lx\n", hr);
    if (FAILED(hr))
        return;

    const auto Cleanup = [&]()
    {
        if (HaveSub)
            RemoveDirectoryW(PathSub);
        if (HaveA)
            DeleteFileW(PathA);
        if (HaveB)
            DeleteFileW(PathB);
        if (HaveDir)
            RemoveDirectoryW(Dir);
        if (HaveIncoming)
            DeleteFileW(OutsideSrc);
        if (HaveOutside)
            RemoveDirectoryW(OutsideDir);
        CoUninitialize();
    };

    Length = GetTempPathW(_countof(BaseDir), BaseDir);
    HaveDir = Length && Length < _countof(BaseDir) && CreateTestDirectory(BaseDir, Dir);
    HaveOutside = HaveDir &&
                  SHGetSpecialFolderPathW(NULL, DesktopDir, CSIDL_DESKTOPDIRECTORY, FALSE) &&
                  CreateTestDirectory(DesktopDir, OutsideDir);
    if (!HaveOutside)
    {
        ok(0, "Could not create the test directories: %lu\n", GetLastError());
        Cleanup();
        return;
    }

    if (FAILED(StringCchPrintfW(PathA, _countof(PathA), L"%s\\a.txt", Dir)) ||
        FAILED(StringCchPrintfW(PathB, _countof(PathB), L"%s\\b.txt", Dir)) ||
        FAILED(StringCchPrintfW(PathSub, _countof(PathSub), L"%s\\sub", Dir)) ||
        FAILED(StringCchPrintfW(Alias, _countof(Alias), L"%s\\incoming.txt", PathFindFileNameW(OutsideDir))) ||
        FAILED(StringCchPrintfW(OutsideSrc, _countof(OutsideSrc), L"%s\\incoming.txt", OutsideDir)) ||
        FAILED(StringCchPrintfW(OutsideSub, _countof(OutsideSub), L"%s\\incomingsub", OutsideDir)))
    {
        ok(0, "The test paths are too long\n");
        Cleanup();
        return;
    }
    HaveA = CreateTestFile(PathA);
    HaveB = HaveA && CreateTestFile(PathB);
    HaveIncoming = HaveB && CreateTestFile(OutsideSrc);
    HaveSub = HaveIncoming && CreateDirectoryW(PathSub, NULL);
    if (!HaveSub)
    {
        ok(0, "Could not create the test items: %lu\n", GetLastError());
        Cleanup();
        return;
    }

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
        if (View && SUCCEEDED(View->ItemCount(SVGIO_ALLVIEW, &Count)) && Count < 3 && Cookie)
        {
            const ULONGLONG Deadline = GetTickCount64() + 10000;
            ULONGLONG Now;
            MSG Message;
            while (!Sink.m_Done && (Now = GetTickCount64()) < Deadline)
            {
                if (MsgWaitForMultipleObjectsEx(0, NULL, static_cast<DWORD>(Deadline - Now),
                                                QS_ALLINPUT, MWMO_INPUTAVAILABLE) != WAIT_OBJECT_0)
                    break;
                if (!PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                    continue;
                if (Message.message == WM_QUIT)
                {
                    PostQuitMessage(static_cast<int>(Message.wParam));
                    break;
                }
                TranslateMessage(&Message);
                DispatchMessageW(&Message);
            }
            ok(Sink.m_Done, "The view did not signal enumeration completion\n");
            Count = -1;
            ok_hex(View->ItemCount(SVGIO_ALLVIEW, &Count), S_OK);
        }
        ok_int(Count, 3);

        if (View && Folder && Count == 3)
        {
            /* 1. Duplicate SHCNE_CREATE for an existing item must not duplicate it. */
            SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW | SHCNF_FLUSH, PathA, NULL);
            DispatchPendingMessages();
            Count = -1;
            ok_hex(View->ItemCount(SVGIO_ALLVIEW, &Count), S_OK);
            ok_int(Count, 3);
            ok_int(CountMatchingItems(View, Folder, L"a.txt"), 1);

            /* 2. Move into the folder over an existing item using the desktop-relative source PIDL. */
            CComHeapPtr<ITEMIDLIST> SourceAlias;
            ok_hex(Desktop->ParseDisplayName(NULL, NULL, Alias, NULL, &SourceAlias, NULL), S_OK);
            ok(!!SourceAlias, "Could not resolve the desktop source alias\n");
            if (SourceAlias)
                NotifyReplacement(OutsideSrc, PathA, SourceAlias);
            DispatchPendingMessages();
            Count = -1;
            ok_hex(View->ItemCount(SVGIO_ALLVIEW, &Count), S_OK);
            ok_int(Count, 3);
            ok_int(CountMatchingItems(View, Folder, L"a.txt"), 1);

            /* 3. In-folder rename replacing an existing item (b.txt -> a.txt) must leave one a.txt, not two. */
            NotifyReplacement(PathB, PathA);
            DispatchPendingMessages();
            ok_int(CountMatchingItems(View, Folder, L"a.txt"), 1);

            /* 4. Duplicate SHCNE_MKDIR and external SHCNE_RENAMEFOLDER onto existing folder must not duplicate. */
            ok_int(CountMatchingItems(View, Folder, L"sub"), 1);
            SHChangeNotify(SHCNE_MKDIR, SHCNF_PATHW | SHCNF_FLUSH, PathSub, NULL);
            SHChangeNotify(SHCNE_MKDIR, SHCNF_PATHW | SHCNF_FLUSH, PathSub, NULL);
            SHChangeNotify(SHCNE_RENAMEFOLDER, SHCNF_PATHW | SHCNF_FLUSH, OutsideSub, PathSub);
            DispatchPendingMessages();
            Count = -1;
            ok_hex(View->ItemCount(SVGIO_ALLVIEW, &Count), S_OK);
            ok_int(Count, 2);
            ok_int(CountMatchingItems(View, Folder, L"a.txt"), 1);
            ok_int(CountMatchingItems(View, Folder, L"b.txt"), 0);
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

    Cleanup();
}
