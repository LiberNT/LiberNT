/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests a static verb whose handler is registered as ExplorerCommandHandler
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <shlwapi.h>
#include <strsafe.h>

static CLSID g_CommandClsid;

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
    if (rclsid != g_CommandClsid)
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

struct VERB_FIXTURE
{
    HRESULT Init;
    DWORD Cookie;
    WCHAR Clsid[40];
    WCHAR Extension[32];
    WCHAR ClsidKey[80];
    WCHAR Path[MAX_PATH];
    BOOL ExtensionCreated;
    BOOL ClsidCreated;
    BOOL FileCreated;
};

static BOOL
CreateNewClassesKey(PCWSTR SubKey, HKEY *Key)
{
    DWORD Disposition = 0;

    *Key = NULL;
    if (RegCreateKeyExW(HKEY_CLASSES_ROOT, SubKey, 0, NULL, 0, KEY_WRITE, NULL, Key, &Disposition) != ERROR_SUCCESS)
        return FALSE;
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(*Key);
        *Key = NULL;
        return FALSE;
    }
    return TRUE;
}

static BOOL
SetVerb(PCWSTR Extension, PCWSTR Verb, PCWSTR ValueName, PCWSTR Value, PCWSTR Clsid)
{
    WCHAR KeyName[96];

    StringCchPrintfW(KeyName, _countof(KeyName), L"%s\\shell\\%s", Extension, Verb);
    return RegSetKeyValueW(HKEY_CLASSES_ROOT, KeyName, ValueName, REG_SZ, Value,
                           (lstrlenW(Value) + 1) * sizeof(WCHAR)) == ERROR_SUCCESS &&
           RegSetKeyValueW(HKEY_CLASSES_ROOT, KeyName, L"ExplorerCommandHandler", REG_SZ, Clsid,
                           (lstrlenW(Clsid) + 1) * sizeof(WCHAR)) == ERROR_SUCCESS;
}

static BOOL
SetUpFixture(VERB_FIXTURE *Fixture)
{
    WCHAR Module[MAX_PATH], Name[64], InprocKey[96];
    HANDLE File;
    HKEY Key;

    g_Command.Invoked = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!g_Command.Invoked || FAILED(CoCreateGuid(&g_CommandClsid)) ||
        !StringFromGUID2(g_CommandClsid, Fixture->Clsid, _countof(Fixture->Clsid)) ||
        !GetModuleFileNameW(NULL, Module, _countof(Module)))
    {
        return FALSE;
    }
    StringCchPrintfW(Fixture->Extension, _countof(Fixture->Extension), L".lntexp%08lx", g_CommandClsid.Data1);
    StringCchPrintfW(Fixture->ClsidKey, _countof(Fixture->ClsidKey), L"CLSID\\%s", Fixture->Clsid);

    if (FAILED(CoRegisterClassObject(g_CommandClsid, static_cast<IClassFactory *>(&g_Command), CLSCTX_INPROC_SERVER,
                                     REGCLS_MULTIPLEUSE, &Fixture->Cookie)))
    {
        Fixture->Cookie = 0;
        return FALSE;
    }

    Fixture->ClsidCreated = CreateNewClassesKey(Fixture->ClsidKey, &Key);
    if (!Fixture->ClsidCreated)
        return FALSE;
    RegCloseKey(Key);
    StringCchPrintfW(InprocKey, _countof(InprocKey), L"%s\\InprocServer32", Fixture->ClsidKey);
    if (RegSetKeyValueW(HKEY_CLASSES_ROOT, InprocKey, NULL, REG_SZ, Module,
                        (lstrlenW(Module) + 1) * sizeof(WCHAR)) != ERROR_SUCCESS ||
        RegSetKeyValueW(HKEY_CLASSES_ROOT, InprocKey, L"ThreadingModel", REG_SZ, L"Apartment",
                        sizeof(L"Apartment")) != ERROR_SUCCESS)
    {
        return FALSE;
    }

    Fixture->ExtensionCreated = CreateNewClassesKey(Fixture->Extension, &Key);
    if (!Fixture->ExtensionCreated)
        return FALSE;
    RegCloseKey(Key);
    if (!SetVerb(Fixture->Extension, TEST_VERB, NULL, TEST_PLACEHOLDER, Fixture->Clsid) ||
        !SetVerb(Fixture->Extension, TEST_MUI_VERB, L"MUIVerb", TEST_MUI_PLACEHOLDER, Fixture->Clsid))
    {
        return FALSE;
    }

    if (!GetTempPathW(_countof(Fixture->Path), Fixture->Path))
        return FALSE;
    StringCchPrintfW(Name, _countof(Name), L"command%s", Fixture->Extension);
    if (FAILED(StringCchCatW(Fixture->Path, _countof(Fixture->Path), Name)))
        return FALSE;
    File = CreateFileW(Fixture->Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Fixture->FileCreated = TRUE;
    CloseHandle(File);
    return GetLongPathNameW(Fixture->Path, Fixture->Path, _countof(Fixture->Path)) != 0;
}

static void
TearDownFixture(VERB_FIXTURE *Fixture)
{
    if (Fixture->FileCreated)
        ok(DeleteFileW(Fixture->Path), "DeleteFileW failed with %lu\n", GetLastError());
    if (Fixture->ExtensionCreated)
        ok_long(SHDeleteKeyW(HKEY_CLASSES_ROOT, Fixture->Extension), ERROR_SUCCESS);
    if (Fixture->ClsidCreated)
        ok_long(SHDeleteKeyW(HKEY_CLASSES_ROOT, Fixture->ClsidKey), ERROR_SUCCESS);
    if (Fixture->Cookie)
        CoRevokeClassObject(Fixture->Cookie);
    if (g_Command.Invoked)
        CloseHandle(g_Command.Invoked);
    g_Command.Invoked = NULL;
    if (SUCCEEDED(Fixture->Init))
        CoUninitialize();
}

START_TEST(ExplorerCommandVerb)
{
    VERB_FIXTURE Fixture = {};

    Fixture.Init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (SetUpFixture(&Fixture))
        TestVerb(Fixture.Path);
    else
        skip("Cannot set up the test verb, class or file\n");
    TearDownFixture(&Fixture);
}
