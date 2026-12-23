/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A folder window does not wait for the icons of its items
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <shlwapi.h>
#include <strsafe.h>
#include <shellutils.h>

#define TEST_ICON (-17)

/* A handler for files whose names start with "held" answers only once g_Release is set */
static CLSID g_HandlerClsid;
static DWORD g_WindowThread;
static HANDLE g_Held, g_Other, g_Release, g_Idle;
static LONG g_Lookups, g_WindowLookups, g_Handlers;
static WCHAR g_IconFile[MAX_PATH];

class CTestIconHandler final : public IPersistFile, public IExtractIconW
{
public:
    CTestIconHandler() : m_Refs(1), m_Hold(FALSE)
    {
        if (InterlockedIncrement(&g_Handlers) == 1)
            ResetEvent(g_Idle);
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (riid == IID_IUnknown || riid == IID_IPersist || riid == IID_IPersistFile)
            *ppv = static_cast<IPersistFile *>(this);
        else if (riid == IID_IExtractIconW)
            *ppv = static_cast<IExtractIconW *>(this);
        else
        {
            *ppv = NULL;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override
    {
        return InterlockedIncrement(&m_Refs);
    }
    STDMETHODIMP_(ULONG) Release() override
    {
        const LONG Refs = InterlockedDecrement(&m_Refs);

        if (!Refs)
        {
            delete this;
            if (!InterlockedDecrement(&g_Handlers))
                SetEvent(g_Idle);
        }
        return Refs;
    }

    STDMETHODIMP GetClassID(CLSID *pClassID) override
    {
        *pClassID = g_HandlerClsid;
        return S_OK;
    }
    STDMETHODIMP IsDirty() override
    {
        return S_FALSE;
    }
    STDMETHODIMP Load(LPCOLESTR pszFileName, DWORD) override
    {
        m_Hold = !StrCmpNIW(PathFindFileNameW(pszFileName), L"held", 4);
        return S_OK;
    }
    STDMETHODIMP Save(LPCOLESTR, BOOL) override
    {
        return E_NOTIMPL;
    }
    STDMETHODIMP SaveCompleted(LPCOLESTR) override
    {
        return E_NOTIMPL;
    }
    STDMETHODIMP GetCurFile(LPOLESTR *ppszFileName) override
    {
        *ppszFileName = NULL;
        return E_NOTIMPL;
    }

    STDMETHODIMP GetIconLocation(UINT, PWSTR pszIconFile, UINT cchMax, int *piIndex, UINT *pwFlags) override
    {
        InterlockedIncrement(&g_Lookups);
        if (GetCurrentThreadId() == g_WindowThread)
        {
            InterlockedIncrement(&g_WindowLookups);
            SetEvent(g_Held);
            SetEvent(g_Other);
        }
        else if (m_Hold)
        {
            SetEvent(g_Held);
            WaitForSingleObject(g_Release, INFINITE);
        }
        else
        {
            SetEvent(g_Other);
        }
        *piIndex = TEST_ICON;
        *pwFlags = GIL_PERINSTANCE;
        return StringCchCopyW(pszIconFile, cchMax, g_IconFile);
    }
    STDMETHODIMP Extract(PCWSTR, UINT, HICON *, HICON *, UINT) override
    {
        return S_FALSE;
    }

private:
    LONG m_Refs;
    BOOL m_Hold;
};

static class CTestIconHandlerFactory : public IClassFactory
{
public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        *ppv = riid == IID_IUnknown || riid == IID_IClassFactory ? static_cast<IClassFactory *>(this) : NULL;
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override
    {
        return 2;
    }
    STDMETHODIMP_(ULONG) Release() override
    {
        return 1;
    }
    STDMETHODIMP CreateInstance(IUnknown *pUnkOuter, REFIID riid, void **ppv) override
    {
        CTestIconHandler *Handler;
        HRESULT hr;

        *ppv = NULL;
        if (pUnkOuter)
            return CLASS_E_NOAGGREGATION;
        Handler = new CTestIconHandler;
        hr = Handler->QueryInterface(riid, ppv);
        Handler->Release();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL) override
    {
        return S_OK;
    }
} g_HandlerFactory;

HRESULT
GetTestIconHandlerClass(REFCLSID rclsid, REFIID riid, void **ppv)
{
    if (rclsid != g_HandlerClsid)
        return CLASS_E_CLASSNOTAVAILABLE;
    return g_HandlerFactory.QueryInterface(riid, ppv);
}

class CIconHostBrowser : public IShellBrowser
{
public:
    HWND m_hwnd;

    CIconHostBrowser()
    {
        m_hwnd = CreateWindowExW(0, WC_STATICW, L"host", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 400, 300, NULL, NULL,
                                 GetModuleHandleW(NULL), NULL);
    }
    ~CIconHostBrowser()
    {
        DestroyWindow(m_hwnd);
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        const BOOL Known = riid == IID_IUnknown || riid == IID_IOleWindow || riid == IID_IShellBrowser;

        *ppv = Known ? static_cast<IShellBrowser *>(this) : NULL;
        return Known ? S_OK : E_NOINTERFACE;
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

struct TEST_FOLDER
{
    WCHAR Path[MAX_PATH];
    WCHAR File[MAX_PATH];
    CIconHostBrowser Browser;
    CComPtr<IShellView> View;
    HWND ViewWindow;
    HWND List;
};

static BOOL
OpenTestFolder(TEST_FOLDER *Folder, PCWSTR FileName)
{
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> Pidl;
    CComPtr<IShellFolder> ShellFolder;
    FOLDERSETTINGS Settings = { FVM_ICON, 0 };
    RECT Rect = { 0, 0, 380, 250 };
    WCHAR Temp[MAX_PATH];
    HANDLE File;
    HRESULT hr;

    Folder->ViewWindow = Folder->List = NULL;
    Folder->File[0] = UNICODE_NULL;
    if (!GetTempPathW(_countof(Temp), Temp) || !GetTempFileNameW(Temp, L"ico", 0, Folder->Path) ||
        !DeleteFileW(Folder->Path) || !CreateDirectoryW(Folder->Path, NULL))
    {
        return FALSE;
    }
    StringCchPrintfW(Folder->File, _countof(Folder->File), L"%s\\%s", Folder->Path, FileName);
    File = CreateFileW(Folder->File, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(File);

    ok_hr(SHParseDisplayName(Folder->Path, NULL, &Pidl, 0, NULL), S_OK);
    hr = SHBindToObject(NULL, Pidl, NULL, IID_PPV_ARG(IShellFolder, &ShellFolder));
    ok_hr(hr, S_OK);
    if (ShellFolder)
        hr = ShellFolder->CreateViewObject(Folder->Browser.m_hwnd, IID_PPV_ARG(IShellView, &Folder->View));
    ok_hr(hr, S_OK);
    if (Folder->View)
        ok_hr(Folder->View->CreateViewWindow(NULL, &Settings, &Folder->Browser, &Rect, &Folder->ViewWindow), S_OK);
    if (!Folder->ViewWindow)
        return FALSE;
    Folder->View->UIActivate(SVUIA_ACTIVATE_NOFOCUS);
    Folder->List = FindWindowExW(Folder->ViewWindow, NULL, WC_LISTVIEWW, NULL);
    return TRUE;
}

static void
CloseTestFolder(TEST_FOLDER *Folder)
{
    if (Folder->ViewWindow)
        ok_hr(Folder->View->DestroyViewWindow(), S_OK);
    Folder->ViewWindow = NULL;
}

static void
RemoveTestFolder(TEST_FOLDER *Folder)
{
    if (Folder->File[0])
        DeleteFileW(Folder->File);
    RemoveDirectoryW(Folder->Path);
}

static void
DispatchUntil(HANDLE Event)
{
    MSG Message;

    while (MsgWaitForMultipleObjectsEx(1, &Event, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE) != WAIT_OBJECT_0)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
    }
}

static INT
GetItemImage(HWND List)
{
    LVITEMW Item = { LVIF_IMAGE };

    return SendMessageW(List, LVM_GETITEMW, 0, (LPARAM)&Item) ? Item.iImage : -2;
}

static void
DispatchUntilOtherImage(HWND List, INT Image)
{
    MSG Message;
    INT Current;

    while ((Current = GetItemImage(List)) < 0 || Current == Image)
    {
        if (GetMessageW(&Message, NULL, 0, 0) <= 0)
            break;
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static void
TestFolders(void)
{
    TEST_FOLDER Held, Other;
    INT First = -1, Later = -1;

    if (OpenTestFolder(&Held, L"held.lntico"))
    {
        DispatchUntil(g_Held);
        ok(g_Lookups > 0, "Nobody asked for the icon\n");
        ok(!g_WindowLookups, "The window's thread looked up the icon itself\n");
        ok(Held.List != NULL, "The folder has no list\n");
        First = GetItemImage(Held.List);

        /* The icon is still being looked up. Another folder looks up its icons, this one refreshes and closes.
           Windows 11 can show a new icon long after its lookup */
        if (OpenTestFolder(&Other, L"other.lntico"))
        {
            DispatchUntil(g_Other);
            if (!g_WindowLookups && is_reactos())
            {
                DispatchUntilOtherImage(Other.List, First);
                Later = GetItemImage(Other.List);
            }
        }
        else
        {
            ok(FALSE, "Could not open the other folder: %lu\n", GetLastError());
        }
        ok_hr(Held.View->Refresh(), S_OK);
        CloseTestFolder(&Held);
        CloseTestFolder(&Other);
        RemoveTestFolder(&Other);
        SetEvent(g_Release);
    }
    else
    {
        ok(FALSE, "Could not open the folder: %lu\n", GetLastError());
    }
    CloseTestFolder(&Held);
    RemoveTestFolder(&Held);

    /* An icon that comes later replaces the first one */
    ResetEvent(g_Held);
    ResetEvent(g_Release);
    if (OpenTestFolder(&Held, L"held2.lntico"))
    {
        DispatchUntil(g_Held);
        SetEvent(g_Release);
        if (!g_WindowLookups && is_reactos())
        {
            DispatchUntilOtherImage(Held.List, First);
            ok_int(GetItemImage(Held.List), Later);
        }
        CloseTestFolder(&Held);
    }
    RemoveTestFolder(&Held);
    ok(!g_WindowLookups, "The window's thread looked up %ld icons itself\n", g_WindowLookups);
}

START_TEST(FolderViewIconLoading)
{
    WCHAR Clsid[64], ClsidKey[128], Module[MAX_PATH];
    HRESULT hrInit = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    static const WCHAR ClassKey[] = L"Software\\Classes\\lnticofile\\shellex\\IconHandler";

    ok(SUCCEEDED(hrInit), "CoInitializeEx failed with 0x%lx\n", hrInit);
    g_WindowThread = GetCurrentThreadId();
    g_Held = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_Other = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_Release = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_Idle = CreateEventW(NULL, TRUE, TRUE, NULL);
    GetSystemDirectoryW(g_IconFile, _countof(g_IconFile));
    StringCchCatW(g_IconFile, _countof(g_IconFile), L"\\shell32.dll");
    GetModuleFileNameW(NULL, Module, _countof(Module));
    ok_hr(CoCreateGuid(&g_HandlerClsid), S_OK);
    StringFromGUID2(g_HandlerClsid, Clsid, _countof(Clsid));
    StringCchPrintfW(ClsidKey, _countof(ClsidKey), L"Software\\Classes\\CLSID\\%s\\InprocServer32", Clsid);

    if (RegSetKeyValueW(HKEY_CURRENT_USER, ClsidKey, NULL, REG_SZ, Module, (lstrlenW(Module) + 1) * sizeof(WCHAR)) ||
        RegSetKeyValueW(HKEY_CURRENT_USER, ClsidKey, L"ThreadingModel", REG_SZ, L"Apartment", sizeof(L"Apartment")) ||
        RegSetKeyValueW(HKEY_CURRENT_USER, ClassKey, NULL, REG_SZ, Clsid, (lstrlenW(Clsid) + 1) * sizeof(WCHAR)) ||
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Classes\\.lntico", NULL, REG_SZ, L"lnticofile", sizeof(L"lnticofile")))
    {
        skip("Cannot register the icon handler\n");
    }
    else
    {
        SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSH, NULL, NULL);
        TestFolders();
        DispatchUntil(g_Idle);
    }

    SHDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\.lntico");
    SHDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\lnticofile");
    StringCchPrintfW(ClsidKey, _countof(ClsidKey), L"Software\\Classes\\CLSID\\%s", Clsid);
    SHDeleteKeyW(HKEY_CURRENT_USER, ClsidKey);
    if (SUCCEEDED(hrInit))
        CoUninitialize();
}
