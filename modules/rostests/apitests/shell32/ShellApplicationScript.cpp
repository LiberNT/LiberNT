/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shell.Application used from script hosts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <activscp.h>
#include <dispex.h>
#include <objsafe.h>
#include <strsafe.h>

static const CLSID CLSID_TestVBScript = {0xb54f3741, 0x5b07, 0x11cf, {0xa4, 0xb0, 0x00, 0xaa, 0x00, 0x4a, 0x55, 0xe8}};
static const CLSID CLSID_TestJScript = {0xf414c260, 0x6ac0, 0x11cf, {0xb6, 0xd1, 0x00, 0xaa, 0x00, 0xbb, 0xbb, 0x58}};

#define BAD_POINTER ((void *)(ULONG_PTR)0xdeadbeef)

class CTestSite : public IUnknown
{
public:
    LONG m_Refs;
    LONG m_OtherQueries;

    CTestSite() : m_Refs(1), m_OtherQueries(0)
    {
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (IsEqualIID(riid, IID_IUnknown))
        {
            *ppv = static_cast<IUnknown *>(this);
            AddRef();
            return S_OK;
        }
        InterlockedIncrement(&m_OtherQueries);
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return InterlockedIncrement(&m_Refs);
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        return InterlockedDecrement(&m_Refs);
    }
};

class CTestScriptSite : public IActiveScriptSite, public IServiceProvider
{
public:
    BOOL m_ProvideServices;
    LONG m_Refs;
    ULONG m_Errors;
    HRESULT m_LastError;

    CTestScriptSite(BOOL ProvideServices) :
        m_ProvideServices(ProvideServices), m_Refs(1), m_Errors(0), m_LastError(S_OK)
    {
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IActiveScriptSite))
            *ppv = static_cast<IActiveScriptSite *>(this);
        else if (m_ProvideServices && IsEqualIID(riid, IID_IServiceProvider))
            *ppv = static_cast<IServiceProvider *>(this);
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
        return InterlockedDecrement(&m_Refs);
    }

    STDMETHODIMP QueryService(REFGUID guidService, REFIID riid, void **ppv) override
    {
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    STDMETHODIMP GetLCID(LCID *plcid) override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP GetItemInfo(LPCOLESTR pstrName, DWORD dwReturnMask, IUnknown **ppiunkItem, ITypeInfo **ppti) override
    {
        return TYPE_E_ELEMENTNOTFOUND;
    }

    STDMETHODIMP GetDocVersionString(BSTR *pbstrVersion) override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP OnScriptTerminate(const VARIANT *pvarResult, const EXCEPINFO *pexcepinfo) override
    {
        return S_OK;
    }

    STDMETHODIMP OnStateChange(SCRIPTSTATE ssScriptState) override
    {
        return S_OK;
    }

    STDMETHODIMP OnScriptError(IActiveScriptError *pscripterror) override
    {
        EXCEPINFO ei = { 0 };

        m_Errors++;
        if (SUCCEEDED(pscripterror->GetExceptionInfo(&ei)))
        {
            m_LastError = ei.scode;
            SysFreeString(ei.bstrSource);
            SysFreeString(ei.bstrDescription);
            SysFreeString(ei.bstrHelpFile);
        }
        return S_OK;
    }

    STDMETHODIMP OnEnterScript() override
    {
        return S_OK;
    }

    STDMETHODIMP OnLeaveScript() override
    {
        return S_OK;
    }
};

static void TestSite(void)
{
    IObjectWithSite *pObject;
    IUnknown *pSite;
    CTestSite Site;
    HRESULT hr;
    ULONG Refs;

    hr = CoCreateInstance(CLSID_Shell, NULL, CLSCTX_INPROC_SERVER, IID_IObjectWithSite, (void **)&pObject);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;

    pSite = (IUnknown *)BAD_POINTER;
    hr = pObject->GetSite(IID_IUnknown, (void **)&pSite);
    ok_hr(hr, E_FAIL);
    ok(pSite == NULL, "GetSite without a site gave %p\n", pSite);

    hr = pObject->SetSite(&Site);
    ok_hr(hr, S_OK);
    ok_long(Site.m_Refs, 2);
    ok_long(Site.m_OtherQueries, 0);

    pSite = (IUnknown *)BAD_POINTER;
    hr = pObject->GetSite(IID_IUnknown, (void **)&pSite);
    ok_hr(hr, S_OK);
    ok(pSite == static_cast<IUnknown *>(&Site), "GetSite gave %p instead of %p\n", pSite, &Site);
    if (pSite == static_cast<IUnknown *>(&Site))
        pSite->Release();
    ok_long(Site.m_Refs, 2);

    pSite = (IUnknown *)BAD_POINTER;
    hr = pObject->GetSite(IID_IServiceProvider, (void **)&pSite);
    ok_hr(hr, E_NOINTERFACE);
    ok(pSite == NULL, "GetSite for a missing interface gave %p\n", pSite);
    ok_long(Site.m_Refs, 2);
    ok_long(Site.m_OtherQueries, 1);

    hr = pObject->SetSite(NULL);
    ok_hr(hr, S_OK);
    ok_long(Site.m_Refs, 1);

    pSite = (IUnknown *)BAD_POINTER;
    hr = pObject->GetSite(IID_IUnknown, (void **)&pSite);
    ok_hr(hr, E_FAIL);
    ok(pSite == NULL, "GetSite after the site was cleared gave %p\n", pSite);

    hr = pObject->SetSite(&Site);
    ok_hr(hr, S_OK);
    hr = pObject->SetSite(&Site);
    ok_hr(hr, S_OK);
    ok_long(Site.m_Refs, 2);

    Refs = pObject->Release();
    ok_long(Refs, 0);
    ok_long(Site.m_Refs, 1);
    ok_long(Site.m_OtherQueries, 1);
}

#define SAFE_CALLER INTERFACESAFE_FOR_UNTRUSTED_CALLER
#define SAFE_DATA INTERFACESAFE_FOR_UNTRUSTED_DATA

static void CheckSafetyOptions(IObjectSafety *pSafety, REFIID riid, HRESULT ExpectedHr,
                               DWORD ExpectedSupported, DWORD ExpectedEnabled, int Line)
{
    DWORD Supported, Enabled;
    HRESULT hr;

    Supported = Enabled = 0xdeadbeef;
    hr = pSafety->GetInterfaceSafetyOptions(riid, &Supported, &Enabled);
    ok_(__FILE__, Line)(hr == ExpectedHr, "GetInterfaceSafetyOptions returned 0x%08lx\n", hr);
    ok_(__FILE__, Line)(Supported == ExpectedSupported, "supported options 0x%lx\n", Supported);
    ok_(__FILE__, Line)(Enabled == ExpectedEnabled, "enabled options 0x%lx\n", Enabled);
}

static void CheckSetSafety(IObjectSafety *pSafety, DWORD Mask, DWORD Options,
                           HRESULT ExpectedHr, DWORD ExpectedEnabled, int Line)
{
    HRESULT hr;

    hr = pSafety->SetInterfaceSafetyOptions(IID_IDispatch, Mask, Options);
    ok_(__FILE__, Line)(hr == ExpectedHr, "SetInterfaceSafetyOptions(0x%lx, 0x%lx) returned 0x%08lx\n", Mask, Options, hr);
    CheckSafetyOptions(pSafety, IID_IDispatch, S_OK, SAFE_CALLER | SAFE_DATA, ExpectedEnabled, Line);
}

static IObjectSafety *CreateSafety(void)
{
    IObjectSafety *pSafety;
    HRESULT hr;

    hr = CoCreateInstance(CLSID_Shell, NULL, CLSCTX_INPROC_SERVER, IID_IObjectSafety, (void **)&pSafety);
    ok_hr(hr, S_OK);
    return SUCCEEDED(hr) ? pSafety : NULL;
}

static void TestSafetyOptions(void)
{
    static const struct
    {
        const IID *riid;
        PCSTR Name;
    } Other[] =
    {
        { &IID_IUnknown, "IUnknown" },
        { &IID_IShellDispatch, "IShellDispatch" },
        { &IID_IShellDispatch6, "IShellDispatch6" },
        { &IID_IDispatchEx, "IDispatchEx" },
        { &IID_IPersist, "IPersist" },
    };
    IObjectSafety *pSafety, *pOther;
    HRESULT hr;
    SIZE_T i;

    pSafety = CreateSafety();
    if (!pSafety)
        return;

    CheckSafetyOptions(pSafety, IID_IDispatch, S_OK, SAFE_CALLER | SAFE_DATA, 0, __LINE__);
    CheckSetSafety(pSafety, SAFE_CALLER, SAFE_CALLER, S_OK, SAFE_CALLER, __LINE__);
    CheckSetSafety(pSafety, SAFE_DATA, SAFE_DATA, S_OK, SAFE_CALLER | SAFE_DATA, __LINE__);
    CheckSetSafety(pSafety, SAFE_CALLER, 0, S_OK, SAFE_DATA, __LINE__);
    CheckSetSafety(pSafety, SAFE_CALLER | SAFE_DATA, 0, S_OK, 0, __LINE__);
    CheckSetSafety(pSafety, SAFE_CALLER, SAFE_CALLER | SAFE_DATA, S_OK, SAFE_CALLER, __LINE__);
    CheckSetSafety(pSafety, 0, SAFE_DATA, S_OK, SAFE_CALLER, __LINE__);
    CheckSetSafety(pSafety, INTERFACE_USES_DISPEX, INTERFACE_USES_DISPEX, E_FAIL, SAFE_CALLER, __LINE__);
    CheckSetSafety(pSafety, SAFE_DATA | INTERFACE_USES_DISPEX, SAFE_DATA, E_FAIL, SAFE_CALLER, __LINE__);
    CheckSetSafety(pSafety, INTERFACE_USES_SECURITY_MANAGER, INTERFACE_USES_SECURITY_MANAGER, E_FAIL, SAFE_CALLER, __LINE__);
    CheckSetSafety(pSafety, SAFE_CALLER | SAFE_DATA, SAFE_CALLER | SAFE_DATA, S_OK, SAFE_CALLER | SAFE_DATA, __LINE__);

    pOther = CreateSafety();
    if (pOther)
    {
        CheckSafetyOptions(pOther, IID_IDispatch, S_OK, SAFE_CALLER | SAFE_DATA, 0, __LINE__);
        pOther->Release();
    }

    for (i = 0; i < _countof(Other); i++)
    {
        CheckSafetyOptions(pSafety, *Other[i].riid, E_NOINTERFACE, 0, 0, __LINE__);
        hr = pSafety->SetInterfaceSafetyOptions(*Other[i].riid, SAFE_CALLER, SAFE_CALLER);
        ok(hr == E_NOINTERFACE, "%s: SetInterfaceSafetyOptions returned 0x%08lx\n", Other[i].Name, hr);
    }
    CheckSafetyOptions(pSafety, IID_IDispatch, S_OK, SAFE_CALLER | SAFE_DATA, SAFE_CALLER | SAFE_DATA, __LINE__);

    pSafety->Release();
}

static void RunScript(REFCLSID EngineClsid, PCSTR Name, PCWSTR Setup, PCWSTR Expression, BOOL ProvideServices)
{
    IActiveScriptParse *pParse;
    IActiveScript *pScript;
    CTestScriptSite ScriptSite(ProvideServices);
    PCSTR Host = ProvideServices ? "host with services" : "host without services";
    EXCEPINFO ei = { 0 };
    VARIANT Result;
    HRESULT hr;

    hr = CoCreateInstance(EngineClsid, NULL, CLSCTX_INPROC_SERVER, IID_IActiveScript, (void **)&pScript);
    if (FAILED(hr))
    {
        skip("%s engine is not available: 0x%08lx\n", Name, hr);
        return;
    }

    hr = pScript->QueryInterface(IID_IActiveScriptParse, (void **)&pParse);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
    {
        pScript->Release();
        return;
    }

    hr = pParse->InitNew();
    ok_hr(hr, S_OK);
    hr = pScript->SetScriptSite(&ScriptSite);
    ok_hr(hr, S_OK);
    hr = pScript->SetScriptState(SCRIPTSTATE_STARTED);
    ok_hr(hr, S_OK);

    if (Setup)
    {
        hr = pParse->ParseScriptText(Setup, NULL, NULL, NULL, 0, 0, 0, NULL, &ei);
        ok(hr == S_OK, "%s, %s: setup returned 0x%08lx\n", Name, Host, hr);
    }

    VariantInit(&Result);
    hr = pParse->ParseScriptText(Expression, NULL, NULL, NULL, 0, 0, SCRIPTTEXT_ISEXPRESSION, &Result, &ei);
    ok(hr == S_OK, "%s, %s: %ls returned 0x%08lx\n", Name, Host, Expression, hr);
    ok(ScriptSite.m_Errors == 0, "%s, %s: %lu script errors, last 0x%08lx\n", Name, Host, ScriptSite.m_Errors, ScriptSite.m_LastError);
    ok(V_VT(&Result) == VT_BOOL && V_BOOL(&Result) == VARIANT_TRUE,
       "%s, %s: %ls has type %u and value %d\n", Name, Host, Expression, V_VT(&Result), V_BOOL(&Result));
    VariantClear(&Result);
    SysFreeString(ei.bstrSource);
    SysFreeString(ei.bstrDescription);
    SysFreeString(ei.bstrHelpFile);

    hr = pScript->Close();
    ok_hr(hr, S_OK);
    pParse->Release();
    pScript->Release();
    ok(ScriptSite.m_Refs == 1, "%s, %s: the engine kept %ld references to its host\n", Name, Host, ScriptSite.m_Refs - 1);
}

static void CheckNameSpace(IShellDispatch *pShell, VARIANT *pDir, HRESULT ExpectedHr, PCWSTR ExpectedPath, PCSTR Name)
{
    FolderItem *pSelf;
    Folder2 *pFolder2;
    Folder *pFolder;
    BSTR Path;
    HRESULT hr;

    pFolder = (Folder *)BAD_POINTER;
    hr = pShell->NameSpace(*pDir, &pFolder);
    ok(hr == ExpectedHr, "%s: NameSpace returned 0x%08lx\n", Name, hr);
    if (hr != S_OK)
    {
        ok(pFolder == NULL, "%s: NameSpace gave %p\n", Name, pFolder);
        return;
    }

    hr = pFolder->QueryInterface(IID_Folder2, (void **)&pFolder2);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        hr = pFolder2->get_Self(&pSelf);
        ok_hr(hr, S_OK);
        if (SUCCEEDED(hr))
        {
            Path = NULL;
            hr = pSelf->get_Path(&Path);
            ok_hr(hr, S_OK);
            ok(Path && !_wcsicmp(Path, ExpectedPath), "%s: folder path is %ls instead of %ls\n", Name, Path, ExpectedPath);
            SysFreeString(Path);
            pSelf->Release();
        }
        pFolder2->Release();
    }
    pFolder->Release();
}

static void TestNameSpaceByReference(void)
{
    IShellDispatch *pShell;
    WCHAR WindowsDir[MAX_PATH];
    VARIANT Inner, Dir;
    BSTR Path;
    LONG Csidl;
    HRESULT hr;

    hr = CoCreateInstance(CLSID_Shell, NULL, CLSCTX_INPROC_SERVER, IID_IShellDispatch, (void **)&pShell);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;

    GetWindowsDirectoryW(WindowsDir, _countof(WindowsDir));
    Path = SysAllocString(WindowsDir);

    V_VT(&Inner) = VT_BSTR;
    V_BSTR(&Inner) = Path;
    CheckNameSpace(pShell, &Inner, S_OK, WindowsDir, "path");

    V_VT(&Dir) = VT_BYREF | VT_VARIANT;
    V_VARIANTREF(&Dir) = &Inner;
    CheckNameSpace(pShell, &Dir, S_OK, WindowsDir, "path in a variant reference");

    V_VT(&Dir) = VT_BYREF | VT_BSTR;
    V_BSTRREF(&Dir) = &Path;
    CheckNameSpace(pShell, &Dir, S_FALSE, WindowsDir, "path reference");

    Csidl = ssfWINDOWS;
    V_VT(&Inner) = VT_I4;
    V_I4(&Inner) = Csidl;
    V_VT(&Dir) = VT_BYREF | VT_VARIANT;
    V_VARIANTREF(&Dir) = &Inner;
    CheckNameSpace(pShell, &Dir, S_OK, WindowsDir, "folder constant in a variant reference");

    V_VT(&Dir) = VT_BYREF | VT_I4;
    V_I4REF(&Dir) = &Csidl;
    CheckNameSpace(pShell, &Dir, S_FALSE, WindowsDir, "folder constant reference");

    SysFreeString(Path);
    pShell->Release();
}

static void TestScripts(void)
{
    WCHAR WindowsDir[MAX_PATH];
    WCHAR Setup[MAX_PATH + 32];
    SIZE_T i;

    for (i = 0; i < 2; i++)
    {
        BOOL ProvideServices = (i != 0);

        RunScript(CLSID_TestVBScript, "VBScript", NULL, L"IsObject(CreateObject(\"Shell.Application\"))", ProvideServices);
        RunScript(CLSID_TestJScript, "JScript", NULL, L"new ActiveXObject(\"Shell.Application\") !== null", ProvideServices);
    }

    GetWindowsDirectoryW(WindowsDir, _countof(WindowsDir));
    StringCchPrintfW(Setup, _countof(Setup), L"Dim p\np = \"%s\"\n", WindowsDir);
    RunScript(CLSID_TestVBScript, "VBScript", Setup,
              L"Not (CreateObject(\"Shell.Application\").NameSpace(p) Is Nothing)", FALSE);
}

START_TEST(ShellApplicationScript)
{
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok_hr(hr, S_OK);

    TestSite();
    TestSafetyOptions();
    TestNameSpaceByReference();
    TestScripts();

    CoUninitialize();
}
