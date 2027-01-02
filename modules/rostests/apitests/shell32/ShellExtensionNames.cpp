/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which class the key of a shell extension stands for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <prsht.h>
#include <shellutils.h>
#include <strsafe.h>

#define CLASS_A   L"{5A1F0001-1111-4222-8333-010203040506}"
#define CLASS_B   L"{5A1F0002-1111-4222-8333-010203040506}"
#define NAME_A    L"LiberNTExtensionA"
#define NAME_B    L"LiberNTExtensionB"
#define TEST_KEY  L"LiberNTExtensionTest"
#define CLASSES   L"Software\\Classes\\"

typedef HPSXA (WINAPI *PFN_CREATE_ARRAY)(HKEY, LPCWSTR, UINT);
typedef void (WINAPI *PFN_DESTROY_ARRAY)(HPSXA);
typedef BOOL (WINAPI *PFN_OPEN_SHEET)(LPCWSTR, const HKEY *, UINT, const CLSID *, IDataObject *, IShellBrowser *, LPCWSTR);

static const CLSID s_Classes[] =
{
    { 0x5a1f0001, 0x1111, 0x4222, { 0x83, 0x33, 1, 2, 3, 4, 5, 6 } },
    { 0x5a1f0002, 0x1111, 0x4222, { 0x83, 0x33, 1, 2, 3, 4, 5, 6 } },
    { 0x5a1f0003, 0x1111, 0x4222, { 0x83, 0x33, 1, 2, 3, 4, 5, 6 } },
};
static LONG s_Created[_countof(s_Classes)];

static INT_PTR CALLBACK PageProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_NOTIFY && ((NMHDR *)lParam)->code == PSN_SETACTIVE)
        PostMessageW(GetParent(hwnd), PSM_PRESSBUTTON, PSBTN_CANCEL, 0);
    return FALSE;
}

class CTestExtension : public IShellExtInit, public IContextMenu, public IShellPropSheetExt
{
    LONG m_Refs;
    BOOL m_HasPage;

public:
    CTestExtension(BOOL HasPage) : m_Refs(1), m_HasPage(HasPage) { }
    virtual ~CTestExtension() { }

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (riid == IID_IUnknown || riid == IID_IShellExtInit)
            *ppv = static_cast<IShellExtInit *>(this);
        else if (riid == IID_IContextMenu)
            *ppv = static_cast<IContextMenu *>(this);
        else if (riid == IID_IShellPropSheetExt)
            *ppv = static_cast<IShellPropSheetExt *>(this);
        else
        {
            *ppv = NULL;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    STDMETHOD_(ULONG, AddRef)() override
    {
        return InterlockedIncrement(&m_Refs);
    }
    STDMETHOD_(ULONG, Release)() override
    {
        ULONG Refs = InterlockedDecrement(&m_Refs);
        if (!Refs)
            delete this;
        return Refs;
    }
    STDMETHOD(Initialize)(PCIDLIST_ABSOLUTE, IDataObject *, HKEY) override
    {
        return S_OK;
    }
    STDMETHOD(QueryContextMenu)(HMENU, UINT, UINT, UINT, UINT) override
    {
        return S_OK;
    }
    STDMETHOD(InvokeCommand)(CMINVOKECOMMANDINFO *) override
    {
        return E_FAIL;
    }
    STDMETHOD(GetCommandString)(UINT_PTR, UINT, UINT *, LPSTR, UINT) override
    {
        return E_NOTIMPL;
    }
    STDMETHOD(AddPages)(LPFNSVADDPROPSHEETPAGE AddPage, LPARAM lParam) override
    {
        static struct { DLGTEMPLATE Template; WORD Menu, Class, Title; } Page = { { WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, 100, 50 } };
        PROPSHEETPAGEW psp = { sizeof(psp), PSP_DLGINDIRECT | PSP_USETITLE };

        if (!m_HasPage)
            return S_OK;
        psp.pResource = &Page.Template;
        psp.pszTitle = L"Test";
        psp.pfnDlgProc = PageProc;
        HPROPSHEETPAGE Handle = CreatePropertySheetPageW(&psp);
        if (Handle && !AddPage(Handle, lParam))
            DestroyPropertySheetPage(Handle);
        return S_OK;
    }
    STDMETHOD(ReplacePage)(UINT, LPFNSVADDPROPSHEETPAGE, LPARAM) override
    {
        return E_NOTIMPL;
    }
};

class CTestExtensionFactory : public IClassFactory
{
public:
    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        *ppv = riid == IID_IUnknown || riid == IID_IClassFactory ? static_cast<IClassFactory *>(this) : NULL;
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override
    {
        return 2;
    }
    STDMETHOD_(ULONG, Release)() override
    {
        return 1;
    }
    STDMETHOD(CreateInstance)(IUnknown *pUnkOuter, REFIID riid, void **ppv) override;
    STDMETHOD(LockServer)(BOOL) override
    {
        return S_OK;
    }
};

static CTestExtensionFactory s_Factories[_countof(s_Classes)];

STDMETHODIMP CTestExtensionFactory::CreateInstance(IUnknown *pUnkOuter, REFIID riid, void **ppv)
{
    size_t Index = this - s_Factories;

    *ppv = NULL;
    if (pUnkOuter)
        return CLASS_E_NOAGGREGATION;
    InterlockedIncrement(&s_Created[Index]);
    CTestExtension *Extension = new CTestExtension(Index == 2);
    if (!Extension)
        return E_OUTOFMEMORY;
    HRESULT hr = Extension->QueryInterface(riid, ppv);
    Extension->Release();
    return hr;
}

HRESULT GetTestExtensionClass(REFCLSID rclsid, REFIID riid, void **ppv)
{
    for (UINT i = 0; i < _countof(s_Classes); i++)
    {
        if (rclsid == s_Classes[i])
            return s_Factories[i].QueryInterface(riid, ppv);
    }
    return CLASS_E_CLASSNOTAVAILABLE;
}

static void SetValue(PCWSTR Key, PCWSTR Name, PCWSTR Value)
{
    LONG Error = RegSetKeyValueW(HKEY_CURRENT_USER, Key, Name, REG_SZ, Value, (lstrlenW(Value) + 1) * sizeof(WCHAR));
    ok(Error == ERROR_SUCCESS, "%ls could not be written: %ld\n", Key, Error);
}

static void QueryMenu(HKEY hKey, IShellFolder *Folder, PCIDLIST_ABSOLUTE Pidl)
{
    CComPtr<IContextMenu> Menu;
    DEFCONTEXTMENU dcm = { NULL, NULL, Pidl, Folder, 0, NULL, NULL, 1, &hKey };

    ok_hex(SHCreateDefaultContextMenu(&dcm, IID_PPV_ARG(IContextMenu, &Menu)), S_OK);
    if (!Menu)
        return;
    HMENU hMenu = CreatePopupMenu();
    HRESULT hr = Menu->QueryContextMenu(hMenu, 0, 1, 0x7FFF, CMF_NORMAL);
    ok(SUCCEEDED(hr), "QueryContextMenu returned 0x%lx\n", hr);
    DestroyMenu(hMenu);
}

START_TEST(ShellExtensionNames)
{
    static const struct
    {
        PCWSTR Name, Value;
        LONG Menu[2], Array[2], Sheet[2];
    } Tests[] =
    {
        { L"Friendly", CLASS_A,  { 1, 0 }, { 1, 0 }, { 1, 0 } },
        { NAME_B,      CLASS_A,  { 1, 0 }, { 1, 0 }, { 1, 0 } },
        { NAME_B,      L"",      { 0, 0 }, { 0, 0 }, { 0, 0 } },
        { L"Friendly", NAME_A,   { 0, 0 }, { 0, 0 }, { 0, 0 } },
        { CLASS_A,     L"",      { 1, 0 }, { 0, 0 }, { 1, 0 } },
        { CLASS_A,     CLASS_B,  { 1, 0 }, { 0, 1 }, { 1, 0 } },
    };
    HMODULE Shell32 = GetModuleHandleW(L"shell32.dll");
    PFN_CREATE_ARRAY CreateArray = (PFN_CREATE_ARRAY)GetProcAddress(Shell32, MAKEINTRESOURCEA(168));
    PFN_DESTROY_ARRAY DestroyArray = (PFN_DESTROY_ARRAY)GetProcAddress(Shell32, MAKEINTRESOURCEA(169));
    PFN_OPEN_SHEET OpenSheet = (PFN_OPEN_SHEET)GetProcAddress(Shell32, MAKEINTRESOURCEA(80));
    CComHeapPtr<ITEMIDLIST> Pidl;
    CComPtr<IShellFolder> Folder;
    CComPtr<IDataObject> Data;
    WCHAR Module[MAX_PATH], Dir[MAX_PATH], Key[MAX_PATH], Clsid[40];
    DWORD Cookies[_countof(s_Classes)] = {};
    HKEY hClasses = NULL;
    CLSID Found;
    HRESULT hr;

    hr = OleInitialize(NULL);
    ok(SUCCEEDED(hr), "OleInitialize returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    GetModuleFileNameW(NULL, Module, _countof(Module));
    GetWindowsDirectoryW(Dir, _countof(Dir));
    for (UINT i = 0; i < _countof(s_Classes); i++)
    {
        StringFromGUID2(s_Classes[i], Clsid, _countof(Clsid));
        StringCchPrintfW(Key, _countof(Key), CLASSES L"CLSID\\%s\\InprocServer32", Clsid);
        SetValue(Key, NULL, Module);
        SetValue(Key, L"ThreadingModel", L"Apartment");
        ok_hex(CoRegisterClassObject(s_Classes[i], &s_Factories[i], CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE, &Cookies[i]), S_OK);
    }
    SetValue(CLASSES NAME_A L"\\CLSID", NULL, CLASS_A);
    SetValue(CLASSES NAME_B L"\\CLSID", NULL, CLASS_B);
    hr = CLSIDFromString(NAME_B, &Found);
    ok(hr == S_OK && Found == s_Classes[1], "The name of the second class is not registered: 0x%lx\n", hr);

    hr = SHParseDisplayName(Dir, NULL, &Pidl, 0, NULL);
    if (SUCCEEDED(hr))
        hr = SHBindToObject(NULL, Pidl, NULL, IID_PPV_ARG(IShellFolder, &Folder));
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = SHCreateDataObject(NULL, 1, (PCUITEMID_CHILD_ARRAY)&Pidl.m_pData, NULL, IID_PPV_ARG(IDataObject, &Data));
    ok_hex(hr, S_OK);
    ok_long(RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes", 0, KEY_READ, &hClasses), ERROR_SUCCESS);
    ok(CreateArray && DestroyArray && OpenSheet, "shell32 lacks a property sheet function\n");

    for (UINT i = 0; Folder && Data && hClasses && CreateArray && DestroyArray && OpenSheet && i < _countof(Tests); i++)
    {
        HKEY hKey = NULL;

        winetest_push_context("Key '%ls' value '%ls'", Tests[i].Name, Tests[i].Value);
        StringCchPrintfW(Key, _countof(Key), CLASSES TEST_KEY L"\\shellex\\ContextMenuHandlers\\%s", Tests[i].Name);
        SetValue(Key, NULL, Tests[i].Value);
        StringCchPrintfW(Key, _countof(Key), CLASSES TEST_KEY L"\\shellex\\PropertySheetHandlers\\%s", Tests[i].Name);
        SetValue(Key, NULL, Tests[i].Value);
        ok_long(RegOpenKeyExW(hClasses, TEST_KEY, 0, KEY_READ, &hKey), ERROR_SUCCESS);

        ZeroMemory(s_Created, sizeof(s_Created));
        QueryMenu(hKey, Folder, Pidl);
        ok(s_Created[0] == Tests[i].Menu[0] && s_Created[1] == Tests[i].Menu[1],
           "The menu created A %ld and B %ld times\n", s_Created[0], s_Created[1]);

        ZeroMemory(s_Created, sizeof(s_Created));
        HPSXA Array = CreateArray(hClasses, TEST_KEY, 8);
        ok(s_Created[0] == Tests[i].Array[0] && s_Created[1] == Tests[i].Array[1],
           "The array of sheet extensions created A %ld and B %ld times\n", s_Created[0], s_Created[1]);
        if (Array)
            DestroyArray(Array);

        /* This one adds a page that closes the sheet, which would show an error without any page */
        SetValue(CLASSES TEST_KEY L"\\shellex\\PropertySheetHandlers\\Page", NULL, L"{5A1F0003-1111-4222-8333-010203040506}");
        ZeroMemory(s_Created, sizeof(s_Created));
        ok(OpenSheet(L"Test", &hKey, 1, NULL, Data, NULL, NULL), "The property sheet was not opened\n");
        ok(s_Created[2] == 1, "The page was created %ld times\n", s_Created[2]);
        ok(s_Created[0] == Tests[i].Sheet[0] && s_Created[1] == Tests[i].Sheet[1],
           "The property sheet created A %ld and B %ld times\n", s_Created[0], s_Created[1]);

        RegCloseKey(hKey);
        ok_long(RegDeleteTreeW(HKEY_CURRENT_USER, CLASSES TEST_KEY), ERROR_SUCCESS);
        winetest_pop_context();
    }

    if (hClasses)
        RegCloseKey(hClasses);
    RegDeleteTreeW(HKEY_CURRENT_USER, CLASSES NAME_A);
    RegDeleteTreeW(HKEY_CURRENT_USER, CLASSES NAME_B);
    for (UINT i = 0; i < _countof(s_Classes); i++)
    {
        CoRevokeClassObject(Cookies[i]);
        StringFromGUID2(s_Classes[i], Clsid, _countof(Clsid));
        StringCchPrintfW(Key, _countof(Key), CLASSES L"CLSID\\%s", Clsid);
        RegDeleteTreeW(HKEY_CURRENT_USER, Key);
    }
    Data.Release();
    Folder.Release();
    OleUninitialize();
}
