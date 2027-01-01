/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the helpers for sites and services answer for an object that lacks them
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#define WIN32_NO_STATUS
#define COBJMACROS
#include <apitest.h>

#include <initguid.h>
#include <objbase.h>
#include <docobj.h>
#include <ocidl.h>
#include <servprov.h>
#include <shlguid.h>
#include <shobjidl.h>
#include <shlwapi.h>

typedef HRESULT (WINAPI *QUERY_SERVICE)(IUnknown *, REFGUID, REFIID, void **);
typedef HRESULT (WINAPI *QUERY_SERVICE_EXEC)(IUnknown *, REFGUID, const GUID *, DWORD, DWORD, VARIANT *, VARIANT *);
typedef HRESULT (WINAPI *PROFFER)(IUnknown *, REFGUID, IServiceProvider *, DWORD *);
typedef HRESULT (WINAPI *BROWSER)(IUnknown *, REFIID, void **);
typedef HRESULT (WINAPI *GET_SITE)(IUnknown *, REFIID, void **);
typedef HRESULT (WINAPI *SET_SITE)(IUnknown *, IUnknown *);
typedef HRESULT (WINAPI *TRANSLATE_KEY)(IUnknown *, MSG *);
typedef HRESULT (WINAPI *ACTIVATE)(IUnknown *, BOOL, MSG *);
typedef HRESULT (WINAPI *HAS_FOCUS)(IUnknown *);

#define ANSWER ((HRESULT)0x80041234)

/* An object with a method table for the one interface that it has */
static const IID *Offered;
static HRESULT Refusal;
static LONG References;
static const GUID *Wanted = &IID_IStream;
static UINT Asked;
static BOOL ReturnObject;
static LONG ResultReferences;

static ULONG WINAPI ResultAddRef(IUnknown *Object) { return ++ResultReferences; }
static ULONG WINAPI ResultRelease(IUnknown *Object) { return --ResultReferences; }

static HRESULT WINAPI ResultQueryInterface(IUnknown *Object, REFIID Interface, void **Result)
{
    *Result = NULL;
    if (!IsEqualIID(Interface, &IID_IUnknown))
        return E_NOINTERFACE;
    *Result = Object;
    IUnknown_AddRef(Object);
    return S_OK;
}

static IUnknownVtbl ResultTable = { ResultQueryInterface, ResultAddRef, ResultRelease };
static IUnknown ResultObject = { &ResultTable };

static HRESULT Reply(REFIID Interface, void **Result)
{
    *Result = NULL;
    if (!ReturnObject)
        return ANSWER;
    ok(Interface && IsEqualIID(Interface, &IID_IUnknown), "Unexpected result interface\n");
    if (!Interface)
        return E_NOINTERFACE;
    return IUnknown_QueryInterface(&ResultObject, Interface, Result);
}

static HRESULT WINAPI QueryInterface(IUnknown *Object, REFIID Interface, void **Result)
{
    *Result = NULL;
    if (!Offered || !IsEqualIID(Interface, Offered))
        return Refusal;
    *Result = Object;
    References++;
    return S_OK;
}
static ULONG WINAPI AddRef(IUnknown *Object) { return ++References; }
static ULONG WINAPI Release(IUnknown *Object) { return --References; }

static HRESULT WINAPI QueryService(IServiceProvider *Object, REFGUID Service, REFIID Interface, void **Result)
{
    Asked++;
    ok(Service && IsEqualGUID(Service, Wanted), "%u: another service\n", Asked);
    return Reply(Interface, Result);
}
static HRESULT WINAPI SetSite(IObjectWithSite *Object, IUnknown *Site)
{
    Asked++;
    return ANSWER;
}
static HRESULT WINAPI GetSite(IObjectWithSite *Object, REFIID Interface, void **Result)
{
    Asked++;
    return Reply(Interface, Result);
}

static HRESULT WINAPI UIActivateIO(IInputObject *Object, BOOL Activate, MSG *Message)
{
    Asked++;
    ok(Activate == TRUE && !Message, "%u: activation %d, %p\n", Asked, Activate, Message);
    return ANSWER;
}
static HRESULT WINAPI HasFocusIO(IInputObject *Object)
{
    Asked++;
    return ANSWER;
}
static HRESULT WINAPI TranslateAcceleratorIO(IInputObject *Object, MSG *Message)
{
    Asked++;
    ok(Message && Message->message == WM_KEYDOWN, "%u: another key\n", Asked);
    return ANSWER;
}

static IInputObjectVtbl InputTable = { (void *)QueryInterface, (void *)AddRef, (void *)Release, UIActivateIO, HasFocusIO, TranslateAcceleratorIO };
static IServiceProviderVtbl ProviderTable = { (void *)QueryInterface, (void *)AddRef, (void *)Release, QueryService };
static IObjectWithSiteVtbl SiteTable = { (void *)QueryInterface, (void *)AddRef, (void *)Release, SetSite, GetSite };
static struct { const void *Table; } Provider = { &ProviderTable }, Sited = { &SiteTable }, Input = { &InputTable };

static void Offer(const IID *Interface, HRESULT Error)
{
    Offered = Interface;
    Refusal = Error;
    References = 1;
    Asked = 0;
}

static void TestInput(HMODULE Module)
{
    static const HRESULT Errors[] = { E_NOINTERFACE, E_ACCESSDENIED };
    TRANSLATE_KEY Translate = (TRANSLATE_KEY)(PVOID)GetProcAddress(Module, MAKEINTRESOURCEA(478));
    ACTIVATE Activate = (ACTIVATE)(PVOID)GetProcAddress(Module, MAKEINTRESOURCEA(479));
    HAS_FOCUS HasFocus = (HAS_FOCUS)(PVOID)GetProcAddress(Module, MAKEINTRESOURCEA(481));
    IUnknown *Object = (IUnknown *)&Input;
    MSG Key = { NULL, WM_KEYDOWN, VK_TAB };
    UINT i;

    ok(Translate != NULL, "Missing IUnknown_TranslateAcceleratorIO (478)\n");
    ok(Activate != NULL, "Missing IUnknown_UIActivateIO (479)\n");
    ok(HasFocus != NULL, "Missing IUnknown_HasFocusIO (481)\n");
    if (!Translate || !Activate || !HasFocus)
        return;

    ok_hex(Translate(NULL, &Key), E_FAIL);
    ok_hex(Activate(NULL, TRUE, NULL), E_FAIL);
    ok_hex(HasFocus(NULL), E_FAIL);
    for (i = 0; i < _countof(Errors); i++)
    {
        Offer(NULL, Errors[i]);
        ok_hex(Translate(Object, &Key), Errors[i]);
        ok_hex(Activate(Object, TRUE, NULL), Errors[i]);
        ok_hex(HasFocus(Object), Errors[i]);
    }

    Offer(&IID_IInputObject, E_NOINTERFACE);
    ok_hex(Translate(Object, &Key), ANSWER);
    ok_hex(Activate(Object, TRUE, NULL), ANSWER);
    ok_hex(HasFocus(Object), ANSWER);
    ok(Asked == 3, "%u calls\n", Asked);
    ok(References == 1, "%ld references\n", References);
}

static void CheckResult(HRESULT hr, void *Result)
{
    ok_hex(hr, S_OK);
    ok(Asked == 1, "%u calls\n", Asked);
    ok(Result == &ResultObject, "Got %p, expected %p\n", Result, &ResultObject);
    ok(References == 1, "Source has %ld references\n", References);
    ok(ResultReferences == 2, "Result has %ld references\n", ResultReferences);
    if (Result == &ResultObject)
        IUnknown_Release((IUnknown *)Result);
    ok(ResultReferences == 1, "Result has %ld references after release\n", ResultReferences);
}

static void TestServices(HMODULE Module)
{
    static const HRESULT Errors[] = { E_NOINTERFACE, E_ACCESSDENIED, E_NOTIMPL };
    QUERY_SERVICE Service = (QUERY_SERVICE)(PVOID)GetProcAddress(Module, MAKEINTRESOURCEA(176));
    QUERY_SERVICE_EXEC Exec = (QUERY_SERVICE_EXEC)(PVOID)GetProcAddress(Module, MAKEINTRESOURCEA(484));
    PROFFER Proffer = (PROFFER)(PVOID)GetProcAddress(Module, MAKEINTRESOURCEA(514));
    BROWSER Browser = (BROWSER)(PVOID)GetProcAddress(Module, MAKEINTRESOURCEA(538));
    SET_SITE Set = (SET_SITE)(PVOID)GetProcAddress(Module, MAKEINTRESOURCEA(174));
    GET_SITE Get = (GET_SITE)(PVOID)GetProcAddress(Module, "IUnknown_GetSite");
    IUnknown *Object = (IUnknown *)&Provider, *WithSite = (IUnknown *)&Sited;
    DWORD Cookie = 5;
    void *Result;
    HRESULT hr;
    UINT i;

    ok(Service != NULL, "Missing IUnknown_QueryService (176)\n");
    ok(Exec != NULL, "Missing IUnknown_QueryServiceExec (484)\n");
    ok(Proffer != NULL, "Missing IUnknown_ProfferService (514)\n");
    ok(Browser != NULL, "Missing IUnknown_QueryServiceForWebBrowserApp (538)\n");
    ok(Set != NULL, "Missing IUnknown_SetSite (174)\n");
    ok(Get != NULL, "Missing IUnknown_GetSite\n");
    if (!Service || !Exec || !Proffer || !Browser || !Set || !Get)
        return;

    Result = (void *)1;
    hr = Service(NULL, &IID_IStream, &IID_IUnknown, &Result);
    ok(hr == E_NOTIMPL && !Result, "service of nothing: %#lx, %p\n", hr, Result);
    hr = Exec(NULL, &IID_IStream, NULL, 1, 0, NULL, NULL);
    ok(hr == E_NOTIMPL, "command to nothing: %#lx\n", hr);
    Result = (void *)1;
    hr = Get(NULL, &IID_IUnknown, &Result);
    ok(hr == E_FAIL && !Result, "site of nothing: %#lx, %p\n", hr, Result);
    hr = Proffer(NULL, &IID_IStream, (IServiceProvider *)Object, &Cookie);
    ok(hr == E_NOTIMPL && Cookie == 5, "service for nothing: %#lx\n", hr);
    Result = (void *)1;
    hr = Browser(NULL, &IID_IUnknown, &Result);
    ok(hr == E_NOTIMPL && !Result, "browser of nothing: %#lx, %p\n", hr, Result);
    hr = Set(NULL, NULL);
    ok(hr == E_FAIL, "site for nothing: %#lx\n", hr);

    for (i = 0; i < _countof(Errors); i++)
    {
        Offer(NULL, Errors[i]);
        Result = (void *)1;
        hr = Service(Object, &IID_IStream, &IID_IUnknown, &Result);
        ok(hr == E_NOTIMPL && !Result, "%u: service: %#lx, %p\n", i, hr, Result);
        hr = Exec(Object, &IID_IStream, NULL, 1, 0, NULL, NULL);
        ok(hr == E_NOTIMPL, "%u: command: %#lx\n", i, hr);
        hr = Proffer(Object, &IID_IStream, (IServiceProvider *)Object, &Cookie);
        ok(hr == E_NOTIMPL && Cookie == 5, "%u: proffer: %#lx\n", i, hr);
        Result = (void *)1;
        hr = Browser(Object, &IID_IUnknown, &Result);
        ok(hr == E_NOTIMPL && !Result, "%u: browser: %#lx, %p\n", i, hr, Result);
        Result = (void *)1;
        hr = Get(WithSite, &IID_IUnknown, &Result);
        ok(hr == Errors[i] && !Result, "%u: site: %#lx, %p\n", i, hr, Result);
        hr = Set(WithSite, NULL);
        ok(hr == Errors[i], "%u: new site: %#lx\n", i, hr);
        ok(References == 1, "%u: %ld references\n", i, References);
    }

    Offer(&IID_IServiceProvider, E_NOINTERFACE);
    Result = (void *)1;
    hr = Service(Object, &IID_IStream, &IID_IUnknown, &Result);
    ok(hr == ANSWER && !Result && Asked == 1, "provider: %#lx, %p, %u calls\n", hr, Result, Asked);
    hr = Exec(Object, &IID_IStream, NULL, 1, 0, NULL, NULL);
    ok(hr == ANSWER && Asked == 2, "command to the provider: %#lx, %u calls\n", hr, Asked);
    Wanted = &IID_IProfferService;
    hr = Proffer(Object, &IID_IStream, (IServiceProvider *)Object, &Cookie);
    ok(hr == ANSWER && Asked == 3 && Cookie == 5, "proffer to the provider: %#lx, %u calls\n", hr, Asked);
    Wanted = &SID_STopLevelBrowser;
    Result = (void *)1;
    hr = Browser(Object, &IID_IUnknown, &Result);
    ok(hr == ANSWER && Asked == 4 && !Result, "browser of the provider: %#lx, %u calls, %p\n", hr, Asked, Result);
    ok(References == 1, "%ld references\n", References);

    Offer(&IID_IObjectWithSite, E_NOINTERFACE);
    Result = (void *)1;
    hr = Get(WithSite, &IID_IUnknown, &Result);
    ok(hr == ANSWER && !Result && Asked == 1, "site: %#lx, %p, %u calls\n", hr, Result, Asked);
    hr = Set(WithSite, NULL);
    ok(hr == ANSWER && Asked == 2, "new site: %#lx, %u calls\n", hr, Asked);
    ok(References == 1, "%ld references\n", References);

    ReturnObject = TRUE;
    ResultReferences = 1;
    Wanted = &IID_IStream;
    Offer(&IID_IServiceProvider, E_NOINTERFACE);
    Result = NULL;
    hr = Service(Object, Wanted, &IID_IUnknown, &Result);
    CheckResult(hr, Result);

    Offer(&IID_IObjectWithSite, E_NOINTERFACE);
    Result = NULL;
    hr = Get(WithSite, &IID_IUnknown, &Result);
    CheckResult(hr, Result);
    ReturnObject = FALSE;
}

START_TEST(SiteServices)
{
    HMODULE Module = LoadLibraryW(L"shlwapi.dll");

    ok(Module != NULL, "Cannot load shlwapi.dll, error %lu\n", GetLastError());
    if (!Module)
        return;
    TestServices(Module);
    TestInput(Module);
    FreeLibrary(Module);
}
