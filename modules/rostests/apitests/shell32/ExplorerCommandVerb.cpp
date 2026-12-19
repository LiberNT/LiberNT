/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests a static verb whose handler is registered as ExplorerCommandHandler
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <shlwapi.h>
#include <strsafe.h>

static const CLSID CLSID_LntTestExplorerCommand =
    { 0x6f3d2a81, 0x5c4b, 0x4e1a, { 0x9b, 0x7d, 0x2c, 0x8e, 0x5f, 0x1a, 0x0b, 0x47 } };

#define TEST_VERB L"lntexpcmd"
#define TEST_MUI_VERB L"lntexpcmdmui"
#define TEST_TITLE L"Explorer command title"
#define TEST_PLACEHOLDER L"Registry placeholder"
#define TEST_MUI_PLACEHOLDER L"MUIVerb placeholder"

class CTestExplorerCommand : public IExplorerCommand, public IClassFactory
{
public:
    LONG TitleCalls;
    LONG InvokeCalls;
    DWORD InvokeItems;
    WCHAR InvokePath[MAX_PATH];
    HANDLE Invoked;

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (riid == IID_IUnknown || riid == IID_IExplorerCommand)
            *ppv = static_cast<IExplorerCommand *>(this);
        else if (riid == IID_IClassFactory)
            *ppv = static_cast<IClassFactory *>(this);
        else
        {
            *ppv = NULL;
            return E_NOINTERFACE;
        }
        return S_OK;
    }
    STDMETHOD_(ULONG, AddRef)() override
    {
        return 2;
    }
    STDMETHOD_(ULONG, Release)() override
    {
        return 1;
    }

    STDMETHOD(CreateInstance)(IUnknown *pUnkOuter, REFIID riid, void **ppv) override
    {
        if (pUnkOuter)
            return CLASS_E_NOAGGREGATION;
        return QueryInterface(riid, ppv);
    }
    STDMETHOD(LockServer)(BOOL fLock) override
    {
        return S_OK;
    }

    STDMETHOD(GetTitle)(IShellItemArray *psiItemArray, LPWSTR *ppszName) override
    {
        InterlockedIncrement(&TitleCalls);
        return SHStrDupW(TEST_TITLE, ppszName);
    }
    STDMETHOD(GetIcon)(IShellItemArray *psiItemArray, LPWSTR *ppszIcon) override
    {
        *ppszIcon = NULL;
        return E_NOTIMPL;
    }
    STDMETHOD(GetToolTip)(IShellItemArray *psiItemArray, LPWSTR *ppszInfotip) override
    {
        *ppszInfotip = NULL;
        return E_NOTIMPL;
    }
    STDMETHOD(GetCanonicalName)(GUID *pguidCommandName) override
    {
        *pguidCommandName = GUID_NULL;
        return E_NOTIMPL;
    }
    STDMETHOD(GetState)(IShellItemArray *psiItemArray, BOOL fOkToBeSlow, EXPCMDSTATE *pCmdState) override
    {
        *pCmdState = ECS_ENABLED;
        return S_OK;
    }
    STDMETHOD(Invoke)(IShellItemArray *psiItemArray, IBindCtx *pbc) override
    {
        CComPtr<IShellItem> Item;
        CComHeapPtr<WCHAR> Path;

        InvokeItems = 0;
        InvokePath[0] = UNICODE_NULL;
        if (psiItemArray)
        {
            psiItemArray->GetCount(&InvokeItems);
            if (SUCCEEDED(psiItemArray->GetItemAt(0, &Item)) && SUCCEEDED(Item->GetDisplayName(SIGDN_FILESYSPATH, &Path)))
                StringCchCopyW(InvokePath, _countof(InvokePath), Path);
        }
        InterlockedIncrement(&InvokeCalls);
        SetEvent(Invoked);
        return S_OK;
    }
    STDMETHOD(GetFlags)(EXPCMDFLAGS *pFlags) override
    {
        *pFlags = ECF_DEFAULT;
        return S_OK;
    }
    STDMETHOD(EnumSubCommands)(IEnumExplorerCommand **ppEnum) override
    {
        *ppEnum = NULL;
        return E_NOTIMPL;
    }
};

static CTestExplorerCommand g_Command;

extern "C" HRESULT WINAPI
DllGetClassObject(REFCLSID rclsid, REFIID riid, void **ppv)
{
    *ppv = NULL;
    if (rclsid != CLSID_LntTestExplorerCommand)
        return CLASS_E_CLASSNOTAVAILABLE;
    return static_cast<IClassFactory *>(&g_Command)->QueryInterface(riid, ppv);
}

static void
WaitForInvoke(void)
{
    DWORD Start = GetTickCount();
    MSG Message;

    while (WaitForSingleObject(g_Command.Invoked, 0) != WAIT_OBJECT_0 && GetTickCount() - Start < 10000)
    {
        MsgWaitForMultipleObjects(1, &g_Command.Invoked, FALSE, 10000, QS_ALLINPUT);
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
}

static UINT
FindVerb(IContextMenu *ContextMenu, HMENU Menu, PCWSTR VerbName, PWSTR Text, UINT cchText)
{
    for (int i = 0; i < GetMenuItemCount(Menu); i++)
    {
        MENUITEMINFOW Item = { sizeof(Item), MIIM_ID | MIIM_FTYPE | MIIM_STRING };
        WCHAR Verb[64] = L"";

        Text[0] = UNICODE_NULL;
        Item.dwTypeData = Text;
        Item.cch = cchText;
        if (!GetMenuItemInfoW(Menu, i, TRUE, &Item) || (Item.fType & MFT_SEPARATOR) || Item.wID < 1 ||
            FAILED(ContextMenu->GetCommandString(Item.wID - 1, GCS_VERBW, NULL, (LPSTR)Verb, _countof(Verb))) ||
            lstrcmpiW(Verb, VerbName))
        {
            continue;
        }
        return Item.wID;
    }
    Text[0] = UNICODE_NULL;
    return 0;
}

static void
TestVerb(PCWSTR FilePath)
{
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> Pidl;
    CComPtr<IShellFolder> Folder;
    CComPtr<IContextMenu> ContextMenu;
    PCUITEMID_CHILD Child = NULL;
    HMENU Menu = CreatePopupMenu();
    WCHAR Text[MAX_PATH] = L"", MuiText[MAX_PATH] = L"";
    UINT VerbId, MuiVerbId;
    HRESULT hr;

    ok_hr(SHParseDisplayName(FilePath, NULL, &Pidl, 0, NULL), S_OK);
    ok_hr(SHBindToParent(Pidl, IID_IShellFolder, (void **)&Folder, &Child), S_OK);
    if (Folder)
        ok_hr(Folder->GetUIObjectOf(NULL, 1, &Child, IID_IContextMenu, NULL, (void **)&ContextMenu), S_OK);
    if (!ContextMenu)
    {
        DestroyMenu(Menu);
        return;
    }

    hr = ContextMenu->QueryContextMenu(Menu, 0, 1, 0x7FFF, CMF_NORMAL);
    ok(SUCCEEDED(hr), "QueryContextMenu returned 0x%lx\n", hr);
    VerbId = FindVerb(ContextMenu, Menu, TEST_VERB, Text, _countof(Text));
    MuiVerbId = FindVerb(ContextMenu, Menu, TEST_MUI_VERB, MuiText, _countof(MuiText));
    ok(VerbId != 0, "The test verb is not in the menu\n");
    ok(g_Command.TitleCalls > 0, "GetTitle was never called\n");
    ok(!lstrcmpW(Text, TEST_TITLE), "The verb reads '%ls' instead of the command title\n", Text);
    ok(MuiVerbId != 0, "The MUIVerb test verb is not in the menu\n");
    ok(!lstrcmpW(MuiText, TEST_TITLE), "The verb with a MUIVerb reads '%ls' instead of the command title\n", MuiText);

    if (VerbId)
    {
        CMINVOKECOMMANDINFOEX Invoke = { sizeof(Invoke) };

        Invoke.fMask = CMIC_MASK_UNICODE | CMIC_MASK_FLAG_NO_UI;
        Invoke.lpVerb = MAKEINTRESOURCEA(VerbId - 1);
        Invoke.lpVerbW = MAKEINTRESOURCEW(VerbId - 1);
        Invoke.nShow = SW_SHOWNORMAL;
        hr = ContextMenu->InvokeCommand((LPCMINVOKECOMMANDINFO)&Invoke);
        ok_hr(hr, S_OK);
        WaitForInvoke();
        ok_long(g_Command.InvokeCalls, 1);
        ok_long(g_Command.InvokeItems, 1);
        ok(!lstrcmpiW(g_Command.InvokePath, FilePath), "Invoke received '%ls'\n", g_Command.InvokePath);
    }
    DestroyMenu(Menu);
}

START_TEST(ExplorerCommandVerb)
{
    static const WCHAR VerbKey[] = L".lntexpcmd\\shell\\" TEST_VERB;
    static const WCHAR MuiVerbKey[] = L".lntexpcmd\\shell\\" TEST_MUI_VERB;
    WCHAR Clsid[40], ClsidKey[80], Module[MAX_PATH], Path[MAX_PATH];
    DWORD Cookie = 0;
    HANDLE File;
    HKEY Key;
    HRESULT hr, Init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    g_Command.Invoked = CreateEventW(NULL, TRUE, FALSE, NULL);
    hr = CoRegisterClassObject(CLSID_LntTestExplorerCommand, static_cast<IClassFactory *>(&g_Command),
                               CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE, &Cookie);
    ok_hr(hr, S_OK);
    if (RegCreateKeyExW(HKEY_CLASSES_ROOT, VerbKey, 0, NULL, 0, KEY_WRITE, NULL, &Key, NULL) != ERROR_SUCCESS)
    {
        skip("Cannot register the test class\n");
        if (Cookie)
            CoRevokeClassObject(Cookie);
        return;
    }
    StringFromGUID2(CLSID_LntTestExplorerCommand, Clsid, _countof(Clsid));
    StringCchPrintfW(ClsidKey, _countof(ClsidKey), L"CLSID\\%s\\InprocServer32", Clsid);
    GetModuleFileNameW(NULL, Module, _countof(Module));
    ok_long(RegSetKeyValueW(HKEY_CLASSES_ROOT, ClsidKey, NULL, REG_SZ, Module, (lstrlenW(Module) + 1) * sizeof(WCHAR)),
            ERROR_SUCCESS);
    ok_long(RegSetKeyValueW(HKEY_CLASSES_ROOT, ClsidKey, L"ThreadingModel", REG_SZ, L"Apartment", sizeof(L"Apartment")),
            ERROR_SUCCESS);
    ok_long(RegSetValueExW(Key, NULL, 0, REG_SZ, (const BYTE *)TEST_PLACEHOLDER, sizeof(TEST_PLACEHOLDER)),
            ERROR_SUCCESS);
    ok_long(RegSetValueExW(Key, L"ExplorerCommandHandler", 0, REG_SZ, (const BYTE *)Clsid,
                           (lstrlenW(Clsid) + 1) * sizeof(WCHAR)),
            ERROR_SUCCESS);
    RegCloseKey(Key);
    ok_long(RegSetKeyValueW(HKEY_CLASSES_ROOT, MuiVerbKey, L"MUIVerb", REG_SZ, TEST_MUI_PLACEHOLDER,
                            sizeof(TEST_MUI_PLACEHOLDER)),
            ERROR_SUCCESS);
    ok_long(RegSetKeyValueW(HKEY_CLASSES_ROOT, MuiVerbKey, L"ExplorerCommandHandler", REG_SZ, Clsid,
                            (lstrlenW(Clsid) + 1) * sizeof(WCHAR)),
            ERROR_SUCCESS);

    GetTempPathW(_countof(Path), Path);
    lstrcatW(Path, L"command.lntexpcmd");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed\n");
    CloseHandle(File);
    ok(GetLongPathNameW(Path, Path, _countof(Path)) != 0, "GetLongPathNameW failed\n");

    TestVerb(Path);

    DeleteFileW(Path);
    SHDeleteKeyW(HKEY_CLASSES_ROOT, L".lntexpcmd");
    ClsidKey[lstrlenW(ClsidKey) - lstrlenW(L"\\InprocServer32")] = UNICODE_NULL;
    SHDeleteKeyW(HKEY_CLASSES_ROOT, ClsidKey);
    if (Cookie)
        CoRevokeClassObject(Cookie);
    CloseHandle(g_Command.Invoked);
    if (SUCCEEDED(Init))
        CoUninitialize();
}
