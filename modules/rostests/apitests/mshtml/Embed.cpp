/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for embedding the HTML document and the WebBrowser control in an OLE host
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <ole2.h>
#include <ocidl.h>
#include <exdisp.h>
#include <exdispid.h>
#include <mshtml.h>
#include <mshtmhst.h>
#include <mshtmdid.h>
#include <servprov.h>
#include <dispex.h>
#include <objsafe.h>
#include <hlink.h>
#include <urlmon.h>
#include <olectl.h>
#include <idispids.h>
#include <perhist.h>
#include <stdio.h>

static const char g_Page[] =
    "<html><head><title>probe page</title>\r\n"
    "<script type=\"text/javascript\">\r\n"
    "function pageFunc(a) { return a * 2; }\r\n"
    "function onLoaded() { document.getElementById('x').innerHTML = 'ext=' + window.external.Ping('onload'); }\r\n"
    "</script></head>\r\n"
    "<body onload=\"onLoaded()\"><div id=\"x\">static</div><p>hello</p></body></html>\r\n";

struct HOST_STATE
{
    HWND Window;
    LONG HostInfoCalls;
    LONG ExternalRequests;
    LONG InPlaceActivations;
    LONG UIActivations;
    LONG ShowUICalls;
    LONG ExternalCalls;
    WCHAR ExternalArgs[2][16];
    LONG Order;
    LONG BeforeNavigate;
    LONG NavigateComplete;
    LONG DocumentComplete;
    LONG NavigateError;
    LONG ReadyLoading;
    LONG ReadyInteractive;
    LONG ReadyComplete;
    BOOL OnloadCalled;
    WCHAR Inspected[16];
    IHTMLDocument2 *Document;
};

static HOST_STATE g_State;

static LONG
NextOrder(VOID)
{
    return ++g_State.Order;
}

static IDispatch *HostDataObject(VOID);

enum
{
    REENTRY_PROPERTY_NOTIFY,
    REENTRY_DOCUMENT_EVENTS,
    REENTRY_WINDOW_LOAD,
    REENTRY_EXTERNAL,
    REENTRY_CONTEXTS
};

struct REENTRY_STATE
{
    LONG Calls[REENTRY_CONTEXTS];
    LONG Bodies[REENTRY_CONTEXTS];
    LONG Scripts[REENTRY_CONTEXTS];
    LONG ScriptTotal;
    BOOL Complete;
    BOOL WindowLoad;
};

static REENTRY_STATE g_Reentry;

static VOID TouchDom(ULONG Context);

class CExternal : public IDispatch
{
    static HRESULT Inspect(DISPPARAMS *Params)
    {
        IHTMLElement *Element = NULL;
        BSTR Tag = NULL;
        HRESULT hr;

        if (!Params || Params->cArgs != 1 || V_VT(&Params->rgvarg[0]) != VT_DISPATCH || !V_DISPATCH(&Params->rgvarg[0]))
            return E_INVALIDARG;
        hr = V_DISPATCH(&Params->rgvarg[0])->QueryInterface(IID_IHTMLElement, (void **)&Element);
        if (FAILED(hr))
            return hr;
        hr = Element->get_tagName(&Tag);
        if (SUCCEEDED(hr) && Tag)
            wcsncpy(g_State.Inspected, Tag, 15);
        SysFreeString(Tag);
        Element->Release();
        return hr;
    }

public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv)
    {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDispatch))
        {
            *ppv = static_cast<IDispatch *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP GetTypeInfoCount(UINT *Count) { *Count = 0; return S_OK; }
    STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo **Info) { *Info = NULL; return E_NOTIMPL; }
    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *Names, UINT Count, LCID, DISPID *Ids)
    {
        ok(Count == 1, "GetIDsOfNames: Count = %u\n", Count);
        if (Count == 1 && !_wcsicmp(Names[0], L"Ping"))
        {
            Ids[0] = 1;
            return S_OK;
        }
        if (Count == 1 && !_wcsicmp(Names[0], L"Data"))
        {
            Ids[0] = 2;
            return S_OK;
        }
        if (Count == 1 && !_wcsicmp(Names[0], L"Inspect"))
        {
            Ids[0] = 3;
            return S_OK;
        }
        if (Count == 1 && !_wcsicmp(Names[0], L"Touch"))
        {
            Ids[0] = 4;
            return S_OK;
        }
        Ids[0] = DISPID_UNKNOWN;
        return DISP_E_UNKNOWNNAME;
    }
    STDMETHODIMP Invoke(DISPID Id, REFIID, LCID, WORD, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *, UINT *)
    {
        if (Id == 2 && Result)
        {
            V_VT(Result) = VT_DISPATCH;
            V_DISPATCH(Result) = HostDataObject();
            return S_OK;
        }
        if (Id == 3)
            return Inspect(Params);
        if (Id == 4)
        {
            TouchDom(REENTRY_EXTERNAL);
            return S_OK;
        }
        if (Id != 1)
            return DISP_E_MEMBERNOTFOUND;
        ok(Params && Params->cArgs == 1, "Ping: cArgs = %u\n", Params ? Params->cArgs : 0);
        if (Params && Params->cArgs == 1 && V_VT(&Params->rgvarg[0]) == VT_BSTR)
        {
            if (g_State.ExternalCalls < 2)
                wcsncpy(g_State.ExternalArgs[g_State.ExternalCalls], V_BSTR(&Params->rgvarg[0]), 15);
            if (!wcscmp(V_BSTR(&Params->rgvarg[0]), L"onload"))
                g_State.OnloadCalled = TRUE;
        }
        g_State.ExternalCalls++;
        if (Result)
        {
            V_VT(Result) = VT_I4;
            V_I4(Result) = 42;
        }
        return S_OK;
    }
};

static CExternal g_External;
static VOID (*g_TranslateHook)(PCWSTR Url);

class CSite : public IOleClientSite, public IOleInPlaceSite, public IOleInPlaceFrame, public IDocHostUIHandler
{
public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv)
    {
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IOleClientSite))
            *ppv = static_cast<IOleClientSite *>(this);
        else if (IsEqualIID(riid, IID_IOleInPlaceSite) || IsEqualIID(riid, IID_IOleWindow))
            *ppv = static_cast<IOleInPlaceSite *>(this);
        else if (IsEqualIID(riid, IID_IOleInPlaceFrame) || IsEqualIID(riid, IID_IOleInPlaceUIWindow))
            *ppv = static_cast<IOleInPlaceFrame *>(this);
        else if (IsEqualIID(riid, IID_IDocHostUIHandler))
            *ppv = static_cast<IDocHostUIHandler *>(this);
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }
    STDMETHODIMP_(ULONG) Release() { return 1; }

    STDMETHODIMP SaveObject() { return E_NOTIMPL; }
    STDMETHODIMP GetMoniker(DWORD, DWORD, IMoniker **Moniker) { *Moniker = NULL; return E_NOTIMPL; }
    STDMETHODIMP GetContainer(IOleContainer **Container) { *Container = NULL; return E_NOINTERFACE; }
    STDMETHODIMP ShowObject() { return S_OK; }
    STDMETHODIMP OnShowWindow(BOOL) { return S_OK; }
    STDMETHODIMP RequestNewObjectLayout() { return E_NOTIMPL; }

    STDMETHODIMP GetWindow(HWND *Window) { *Window = g_State.Window; return S_OK; }
    STDMETHODIMP ContextSensitiveHelp(BOOL) { return E_NOTIMPL; }

    STDMETHODIMP CanInPlaceActivate() { return S_OK; }
    STDMETHODIMP OnInPlaceActivate() { g_State.InPlaceActivations++; return S_OK; }
    STDMETHODIMP OnUIActivate() { g_State.UIActivations++; return S_OK; }
    STDMETHODIMP GetWindowContext(IOleInPlaceFrame **Frame, IOleInPlaceUIWindow **Doc, LPRECT Pos, LPRECT Clip, LPOLEINPLACEFRAMEINFO Info)
    {
        *Frame = static_cast<IOleInPlaceFrame *>(this);
        *Doc = NULL;
        GetClientRect(g_State.Window, Pos);
        *Clip = *Pos;
        Info->fMDIApp = FALSE;
        Info->hwndFrame = g_State.Window;
        Info->haccel = NULL;
        Info->cAccelEntries = 0;
        return S_OK;
    }
    STDMETHODIMP Scroll(SIZE) { return E_NOTIMPL; }
    STDMETHODIMP OnUIDeactivate(BOOL) { return S_OK; }
    STDMETHODIMP OnInPlaceDeactivate() { return S_OK; }
    STDMETHODIMP DiscardUndoState() { return E_NOTIMPL; }
    STDMETHODIMP DeactivateAndUndo() { return E_NOTIMPL; }
    STDMETHODIMP OnPosRectChange(LPCRECT) { return S_OK; }

    STDMETHODIMP GetBorder(LPRECT) { return INPLACE_E_NOTOOLSPACE; }
    STDMETHODIMP RequestBorderSpace(LPCBORDERWIDTHS) { return INPLACE_E_NOTOOLSPACE; }
    STDMETHODIMP SetBorderSpace(LPCBORDERWIDTHS) { return S_OK; }
    STDMETHODIMP SetActiveObject(IOleInPlaceActiveObject *, LPCOLESTR) { return S_OK; }
    STDMETHODIMP InsertMenus(HMENU, LPOLEMENUGROUPWIDTHS) { return E_NOTIMPL; }
    STDMETHODIMP SetMenu(HMENU, HOLEMENU, HWND) { return S_OK; }
    STDMETHODIMP RemoveMenus(HMENU) { return E_NOTIMPL; }
    STDMETHODIMP SetStatusText(LPCOLESTR) { return S_OK; }
    STDMETHODIMP EnableModeless(BOOL) { return S_OK; }
    STDMETHODIMP TranslateAccelerator(LPMSG, WORD) { return S_FALSE; }

    STDMETHODIMP ShowContextMenu(DWORD, POINT *, IUnknown *, IDispatch *) { return S_OK; }
    STDMETHODIMP GetHostInfo(DOCHOSTUIINFO *Info)
    {
        g_State.HostInfoCalls++;
        Info->dwFlags = DOCHOSTUIFLAG_NO3DBORDER | DOCHOSTUIFLAG_SCROLL_NO;
        Info->dwDoubleClick = DOCHOSTUIDBLCLK_DEFAULT;
        return S_OK;
    }
    STDMETHODIMP ShowUI(DWORD, IOleInPlaceActiveObject *, IOleCommandTarget *, IOleInPlaceFrame *, IOleInPlaceUIWindow *)
    {
        g_State.ShowUICalls++;
        return S_OK;
    }
    STDMETHODIMP HideUI() { return S_OK; }
    STDMETHODIMP UpdateUI() { return S_OK; }
    STDMETHODIMP OnDocWindowActivate(BOOL) { return S_OK; }
    STDMETHODIMP OnFrameWindowActivate(BOOL) { return S_OK; }
    STDMETHODIMP ResizeBorder(LPCRECT, IOleInPlaceUIWindow *, BOOL) { return S_OK; }
    STDMETHODIMP TranslateAccelerator(LPMSG, const GUID *, DWORD) { return S_FALSE; }
    STDMETHODIMP GetOptionKeyPath(LPOLESTR *Path, DWORD) { *Path = NULL; return S_FALSE; }
    STDMETHODIMP GetDropTarget(IDropTarget *, IDropTarget **Target) { *Target = NULL; return E_NOTIMPL; }
    STDMETHODIMP GetExternal(IDispatch **Dispatch)
    {
        g_State.ExternalRequests++;
        *Dispatch = &g_External;
        return S_OK;
    }
    STDMETHODIMP TranslateUrl(DWORD, LPWSTR Url, LPWSTR *Out)
    {
        *Out = NULL;
        if (g_TranslateHook)
            g_TranslateHook(Url);
        return S_FALSE;
    }
    STDMETHODIMP FilterDataObject(IDataObject *, IDataObject **Out) { *Out = NULL; return S_FALSE; }
};

static CSite g_Site;

class CSink : public IDispatch, public IPropertyNotifySink
{
public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv)
    {
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDispatch) || IsEqualIID(riid, DIID_DWebBrowserEvents2))
            *ppv = static_cast<IDispatch *>(this);
        else if (IsEqualIID(riid, IID_IPropertyNotifySink))
            *ppv = static_cast<IPropertyNotifySink *>(this);
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP GetTypeInfoCount(UINT *Count) { *Count = 0; return S_OK; }
    STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo **Info) { *Info = NULL; return E_NOTIMPL; }
    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *, UINT, LCID, DISPID *) { return E_NOTIMPL; }
    STDMETHODIMP Invoke(DISPID Id, REFIID, LCID, WORD, DISPPARAMS *, VARIANT *, EXCEPINFO *, UINT *)
    {
        switch (Id)
        {
            case DISPID_BEFORENAVIGATE2:
                if (!g_State.BeforeNavigate)
                    g_State.BeforeNavigate = NextOrder();
                break;
            case DISPID_NAVIGATECOMPLETE2:
                if (!g_State.NavigateComplete)
                    g_State.NavigateComplete = NextOrder();
                break;
            case DISPID_DOCUMENTCOMPLETE:
                if (!g_State.DocumentComplete)
                    g_State.DocumentComplete = NextOrder();
                break;
            case DISPID_NAVIGATEERROR:
                g_State.NavigateError = NextOrder();
                break;
        }
        return S_OK;
    }
    STDMETHODIMP OnChanged(DISPID Id)
    {
        BSTR State = NULL;

        if (Id != DISPID_READYSTATE || !g_State.Document)
            return S_OK;
        if (FAILED(g_State.Document->get_readyState(&State)) || !State)
            return S_OK;
        if (!wcscmp(State, L"loading") && !g_State.ReadyLoading)
            g_State.ReadyLoading = NextOrder();
        else if (!wcscmp(State, L"interactive") && !g_State.ReadyInteractive)
            g_State.ReadyInteractive = NextOrder();
        else if (!wcscmp(State, L"complete") && !g_State.ReadyComplete)
            g_State.ReadyComplete = NextOrder();
        SysFreeString(State);
        return S_OK;
    }
    STDMETHODIMP OnRequestEdit(DISPID) { return S_OK; }
};

static CSink g_Sink;

static BOOL
WebBrowserDone(VOID)
{
    return g_State.NavigateError || (g_State.DocumentComplete && g_State.OnloadCalled);
}

static BOOL
DocumentDone(VOID)
{
    return g_State.ReadyComplete && g_State.OnloadCalled;
}

static VOID
PumpUntil(BOOL (*Done)(VOID))
{
    MSG Msg;

    while (!Done() && GetMessageW(&Msg, NULL, 0, 0) > 0)
    {
        TranslateMessage(&Msg);
        DispatchMessageW(&Msg);
    }
}

static HRESULT
Advise(IUnknown *Object, REFIID Iid, IUnknown *Sink)
{
    IConnectionPointContainer *Container = NULL;
    IConnectionPoint *Point = NULL;
    DWORD Cookie = 0;
    HRESULT hr;

    hr = Object->QueryInterface(IID_IConnectionPointContainer, (void **)&Container);
    if (SUCCEEDED(hr))
        hr = Container->FindConnectionPoint(Iid, &Point);
    if (SUCCEEDED(hr))
        hr = Point->Advise(Sink, &Cookie);
    if (Point)
        Point->Release();
    if (Container)
        Container->Release();
    return hr;
}

static VOID
CheckBstr(BSTR Value, PCWSTR Expected, PCSTR What)
{
    ok(Value && !wcscmp(Value, Expected), "%s = %s, expected %s\n", What, wine_dbgstr_w(Value), wine_dbgstr_w(Expected));
}

static VOID
CheckMarkup(IHTMLElement *Element, BOOL Outer, PCWSTR Expected, PCSTR What)
{
    WCHAR Normalized[256];
    BSTR Value = NULL;
    SIZE_T Length = 0;
    HRESULT hr;

    hr = Outer ? Element->get_outerHTML(&Value) : Element->get_innerHTML(&Value);
    ok(hr == S_OK && Value, "%s: hr = 0x%08lx\n", What, hr);
    if (!Value)
        return;
    for (PCWSTR p = Value; *p && Length < _countof(Normalized) - 1; p++)
    {
        if (*p != L'"' && *p != L'\r' && *p != L'\n')
            Normalized[Length++] = towlower(*p);
    }
    Normalized[Length] = UNICODE_NULL;
    ok(!wcscmp(Normalized, Expected), "%s = %s, expected %s\n", What, wine_dbgstr_w(Value), wine_dbgstr_w(Expected));
    SysFreeString(Value);
}

static VOID
CheckDocument(IHTMLDocument2 *Document)
{
    BSTR Value = NULL;
    HRESULT hr;

    hr = Document->get_title(&Value);
    ok(hr == S_OK, "get_title: hr = 0x%08lx\n", hr);
    CheckBstr(Value, L"probe page", "title");
    SysFreeString(Value);
    Value = NULL;

    hr = Document->get_readyState(&Value);
    ok(hr == S_OK, "get_readyState: hr = 0x%08lx\n", hr);
    CheckBstr(Value, L"complete", "readyState");
    SysFreeString(Value);
    Value = NULL;

    IHTMLElement *Body = NULL;
    hr = Document->get_body(&Body);
    ok(hr == S_OK && Body, "get_body: hr = 0x%08lx, Body = %p\n", hr, Body);
    if (Body)
    {
        CheckMarkup(Body, FALSE, L"<div id=x>ext=42</div><p>hello</p>", "body.innerHTML");
        Body->Release();
    }

    IHTMLDocument3 *Document3 = NULL;
    hr = Document->QueryInterface(IID_IHTMLDocument3, (void **)&Document3);
    ok(hr == S_OK, "QueryInterface(IHTMLDocument3): hr = 0x%08lx\n", hr);
    if (Document3)
    {
        IHTMLElement *Element = NULL;
        BSTR Id = SysAllocString(L"x");
        hr = Document3->getElementById(Id, &Element);
        SysFreeString(Id);
        ok(hr == S_OK && Element, "getElementById: hr = 0x%08lx, Element = %p\n", hr, Element);
        if (Element)
        {
            hr = Element->get_innerHTML(&Value);
            ok(hr == S_OK, "get_innerHTML: hr = 0x%08lx\n", hr);
            CheckBstr(Value, L"ext=42", "x.innerHTML after onload");
            SysFreeString(Value);
            Value = NULL;
            CheckMarkup(Element, TRUE, L"<div id=x>ext=42</div>", "x.outerHTML");
            Element->Release();
        }
        Document3->Release();
    }

    IDispatch *Script = NULL;
    hr = Document->get_Script(&Script);
    ok(hr == S_OK && Script, "get_Script: hr = 0x%08lx, Script = %p\n", hr, Script);
    if (Script)
    {
        LPOLESTR Name = (LPOLESTR)L"pageFunc";
        DISPID Id = DISPID_UNKNOWN;
        hr = Script->GetIDsOfNames(IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &Id);
        ok(hr == S_OK, "GetIDsOfNames(pageFunc): hr = 0x%08lx\n", hr);
        if (hr == S_OK)
        {
            VARIANT Arg, Result;
            DISPPARAMS Params = { &Arg, NULL, 1, 0 };
            V_VT(&Arg) = VT_I4;
            V_I4(&Arg) = 21;
            VariantInit(&Result);
            hr = Script->Invoke(Id, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD, &Params, &Result, NULL, NULL);
            ok(hr == S_OK, "Invoke(pageFunc): hr = 0x%08lx\n", hr);
            ok(V_VT(&Result) == VT_I4 && V_I4(&Result) == 42, "pageFunc(21): vt %d, value %ld\n",
               V_VT(&Result), V_VT(&Result) == VT_I4 ? V_I4(&Result) : -1);
            VariantClear(&Result);
        }
        Script->Release();
    }

    IHTMLWindow2 *Window = NULL;
    hr = Document->get_parentWindow(&Window);
    ok(hr == S_OK && Window, "get_parentWindow: hr = 0x%08lx, Window = %p\n", hr, Window);
    if (Window)
    {
        VARIANT Result;
        BSTR Code = SysAllocString(L"document.title = 'exec ' + window.external.Ping('exec');");
        BSTR Language = SysAllocString(L"JScript");
        VariantInit(&Result);
        hr = Window->execScript(Code, Language, &Result);
        ok(hr == S_OK, "execScript: hr = 0x%08lx\n", hr);
        VariantClear(&Result);
        SysFreeString(Code);
        SysFreeString(Language);
        Window->Release();
    }

    hr = Document->get_title(&Value);
    ok(hr == S_OK, "get_title after execScript: hr = 0x%08lx\n", hr);
    CheckBstr(Value, L"exec 42", "title after execScript");
    SysFreeString(Value);

    ok(g_State.ExternalCalls == 2, "external calls = %ld\n", g_State.ExternalCalls);
    ok(!wcscmp(g_State.ExternalArgs[0], L"onload"), "first external call = %s\n", wine_dbgstr_w(g_State.ExternalArgs[0]));
    ok(!wcscmp(g_State.ExternalArgs[1], L"exec"), "second external call = %s\n", wine_dbgstr_w(g_State.ExternalArgs[1]));
    ok(g_State.ExternalRequests >= 2, "GetExternal calls = %ld\n", g_State.ExternalRequests);
    ok(g_State.HostInfoCalls >= 1, "GetHostInfo calls = %ld\n", g_State.HostInfoCalls);
}

class CAdviseSink : public IAdviseSink
{
public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv)
    {
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IAdviseSink))
            *ppv = static_cast<IAdviseSink *>(this);
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP_(void) OnDataChange(FORMATETC *, STGMEDIUM *) {}
    STDMETHODIMP_(void) OnViewChange(DWORD, LONG) {}
    STDMETHODIMP_(void) OnRename(IMoniker *) {}
    STDMETHODIMP_(void) OnSave() {}
    STDMETHODIMP_(void) OnClose() {}
};

static CAdviseSink g_AdviseSink;

static LRESULT CALLBACK
HostWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static BOOL
CreateHost(VOID)
{
    WNDCLASSW Class = { 0 };

    ZeroMemory(&g_State, sizeof(g_State));
    Class.lpfnWndProc = HostWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MshtmlEmbedHost";
    RegisterClassW(&Class);
    g_State.Window = CreateWindowExW(0, Class.lpszClassName, L"mshtml_apitest", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                     0, 0, 640, 480, NULL, NULL, Class.hInstance, NULL);
    ok(g_State.Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    return g_State.Window != NULL;
}

static VOID
DestroyHost(VOID)
{
    DestroyWindow(g_State.Window);
    UnregisterClassW(L"MshtmlEmbedHost", GetModuleHandleW(NULL));
}

START_TEST(WebBrowserEmbed)
{
    WCHAR Path[MAX_PATH], Url[MAX_PATH + 16];
    IOleObject *OleObject = NULL;
    IWebBrowser2 *Browser = NULL;
    IDispatch *DocumentDispatch = NULL;
    READYSTATE ReadyState = READYSTATE_UNINITIALIZED;
    HANDLE File;
    DWORD Written;
    RECT Rect;
    HRESULT hr;

    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize: hr = 0x%08lx\n", hr);
    if (!CreateHost())
        goto Uninit;

    GetTempPathW(MAX_PATH, Path);
    wcscat(Path, L"mshtml_apitest.html");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        goto Destroy;
    WriteFile(File, g_Page, sizeof(g_Page) - 1, &Written, NULL);
    CloseHandle(File);
    _snwprintf(Url, _countof(Url), L"file:///%s", Path);
    for (PWSTR p = Url; *p; p++)
        if (*p == L'\\')
            *p = L'/';

    hr = CoCreateInstance(CLSID_WebBrowser, NULL, CLSCTX_INPROC_SERVER, IID_IOleObject, (void **)&OleObject);
    ok(hr == S_OK, "CoCreateInstance(CLSID_WebBrowser): hr = 0x%08lx\n", hr);
    if (FAILED(hr))
        goto Delete;

    hr = OleObject->SetClientSite(&g_Site);
    ok(hr == S_OK, "SetClientSite: hr = 0x%08lx\n", hr);
    GetClientRect(g_State.Window, &Rect);
    hr = OleObject->DoVerb(OLEIVERB_INPLACEACTIVATE, NULL, &g_Site, 0, g_State.Window, &Rect);
    ok(hr == S_OK, "DoVerb(OLEIVERB_INPLACEACTIVATE): hr = 0x%08lx\n", hr);
    ok(g_State.InPlaceActivations == 1, "OnInPlaceActivate calls = %ld\n", g_State.InPlaceActivations);

    hr = OleObject->QueryInterface(IID_IWebBrowser2, (void **)&Browser);
    ok(hr == S_OK, "QueryInterface(IWebBrowser2): hr = 0x%08lx\n", hr);
    if (FAILED(hr))
        goto Close;
    hr = Advise(Browser, DIID_DWebBrowserEvents2, static_cast<IDispatch *>(&g_Sink));
    ok(hr == S_OK, "Advise(DWebBrowserEvents2): hr = 0x%08lx\n", hr);

    {
        VARIANT Target, Empty;
        V_VT(&Target) = VT_BSTR;
        V_BSTR(&Target) = SysAllocString(Url);
        VariantInit(&Empty);
        hr = Browser->Navigate2(&Target, &Empty, &Empty, &Empty, &Empty);
        ok(hr == S_OK, "Navigate2: hr = 0x%08lx\n", hr);
        VariantClear(&Target);
    }
    PumpUntil(WebBrowserDone);

    ok(!g_State.NavigateError, "NavigateError fired\n");
    ok(g_State.BeforeNavigate != 0, "BeforeNavigate2 not fired\n");
    ok(g_State.NavigateComplete > g_State.BeforeNavigate, "NavigateComplete2 order %ld, BeforeNavigate2 %ld\n",
       g_State.NavigateComplete, g_State.BeforeNavigate);
    ok(g_State.DocumentComplete > g_State.NavigateComplete, "DocumentComplete order %ld, NavigateComplete2 %ld\n",
       g_State.DocumentComplete, g_State.NavigateComplete);
    if (!g_State.DocumentComplete)
        goto Close;

    hr = Browser->get_ReadyState(&ReadyState);
    ok(hr == S_OK && ReadyState == READYSTATE_COMPLETE, "get_ReadyState: hr = 0x%08lx, state %d\n", hr, ReadyState);
    hr = Browser->get_Document(&DocumentDispatch);
    ok(hr == S_OK && DocumentDispatch, "get_Document: hr = 0x%08lx, %p\n", hr, DocumentDispatch);
    if (DocumentDispatch)
    {
        IHTMLDocument2 *Document = NULL;
        hr = DocumentDispatch->QueryInterface(IID_IHTMLDocument2, (void **)&Document);
        ok(hr == S_OK, "QueryInterface(IHTMLDocument2): hr = 0x%08lx\n", hr);
        if (Document)
        {
            CheckDocument(Document);
            Document->Release();
        }
        DocumentDispatch->Release();
    }

Close:
    hr = OleObject->Close(OLECLOSE_NOSAVE);
    ok(hr == S_OK, "Close: hr = 0x%08lx\n", hr);
    OleObject->SetClientSite(NULL);
    if (Browser)
        Browser->Release();
    OleObject->Release();
Delete:
    DeleteFileW(Path);
Destroy:
    DestroyHost();
Uninit:
    OleUninitialize();
}

START_TEST(HTMLDocumentEmbed)
{
    IUnknown *Unknown = NULL;
    IOleObject *OleObject = NULL;
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = NULL;
    HGLOBAL Memory;
    RECT Rect;
    HRESULT hr;

    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize: hr = 0x%08lx\n", hr);
    if (!CreateHost())
        goto Uninit;

    hr = CoCreateInstance(CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, IID_IUnknown, (void **)&Unknown);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument): hr = 0x%08lx\n", hr);
    if (FAILED(hr))
        goto Destroy;

    hr = Unknown->QueryInterface(IID_IOleObject, (void **)&OleObject);
    ok(hr == S_OK, "QueryInterface(IOleObject): hr = 0x%08lx\n", hr);
    hr = Unknown->QueryInterface(IID_IHTMLDocument2, (void **)&g_State.Document);
    ok(hr == S_OK, "QueryInterface(IHTMLDocument2): hr = 0x%08lx\n", hr);
    hr = Unknown->QueryInterface(IID_IPersistStreamInit, (void **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit): hr = 0x%08lx\n", hr);
    if (!OleObject || !g_State.Document || !Persist)
        goto Release;

    hr = OleObject->SetClientSite(&g_Site);
    ok(hr == S_OK, "SetClientSite: hr = 0x%08lx\n", hr);
    ok(g_State.HostInfoCalls >= 1, "GetHostInfo not called by SetClientSite\n");
    hr = Advise(Unknown, IID_IPropertyNotifySink, static_cast<IPropertyNotifySink *>(&g_Sink));
    ok(hr == S_OK, "Advise(IPropertyNotifySink): hr = 0x%08lx\n", hr);

    hr = Persist->InitNew();
    ok(hr == S_OK, "InitNew: hr = 0x%08lx\n", hr);
    Memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(g_Page) - 1);
    memcpy(GlobalLock(Memory), g_Page, sizeof(g_Page) - 1);
    GlobalUnlock(Memory);
    hr = CreateStreamOnHGlobal(Memory, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal: hr = 0x%08lx\n", hr);
    hr = Persist->Load(Stream);
    ok(hr == S_OK, "Load: hr = 0x%08lx\n", hr);
    Stream->Release();

    GetClientRect(g_State.Window, &Rect);
    hr = OleObject->DoVerb(OLEIVERB_SHOW, NULL, &g_Site, 0, g_State.Window, &Rect);
    ok(hr == S_OK, "DoVerb(OLEIVERB_SHOW): hr = 0x%08lx\n", hr);
    ok(g_State.InPlaceActivations == 1, "OnInPlaceActivate calls = %ld\n", g_State.InPlaceActivations);
    ok(g_State.UIActivations == 1, "OnUIActivate calls = %ld\n", g_State.UIActivations);
    ok(g_State.ShowUICalls == 1, "ShowUI calls = %ld\n", g_State.ShowUICalls);

    PumpUntil(DocumentDone);

    ok(g_State.ReadyLoading != 0, "readyState \"loading\" not notified\n");
    ok(g_State.ReadyInteractive > g_State.ReadyLoading, "\"interactive\" order %ld, \"loading\" %ld\n",
       g_State.ReadyInteractive, g_State.ReadyLoading);
    ok(g_State.ReadyComplete > g_State.ReadyInteractive, "\"complete\" order %ld, \"interactive\" %ld\n",
       g_State.ReadyComplete, g_State.ReadyInteractive);
    CheckDocument(g_State.Document);

    hr = OleObject->Close(OLECLOSE_NOSAVE);
    ok(hr == S_OK, "Close: hr = 0x%08lx\n", hr);
    OleObject->SetClientSite(NULL);
Release:
    if (Persist)
        Persist->Release();
    if (g_State.Document)
        g_State.Document->Release();
    g_State.Document = NULL;
    if (OleObject)
        OleObject->Release();
    Unknown->Release();
Destroy:
    DestroyHost();
Uninit:
    OleUninitialize();
}

static const char g_ScrollPage[] =
    "<html><body style=\"background-color: #ff0000\"><p>x</p><script type=\"text/javascript\">\r\n"
    "window.scrollTo(0, 0);\r\n"
    "document.body.style.backgroundColor = '#00ff00';\r\n"
    "setTimeout(function () { window.external.Ping('ready'); }, 0);\r\n"
    "</script></body></html>\r\n";

static const char g_FramePage[] =
    "<html><head><title>first</title></head><body><iframe src=\"http://www.lntweb.test/frame.html\"></iframe></body></html>\r\n";

static const char g_MovedFramePage[] =
    "<html><head><title>moved</title></head><body onload=\"window.external.Ping('ready')\">"
    "<iframe id=\"f\" src=\"http://www.lntweb.test/frame.html\"></iframe></body></html>\r\n";

static const char g_BlankFramePage[] =
    "<html><head><title>blank</title></head><body onload=\"window.external.Ping('ready')\">"
    "<iframe id=\"f\" src=\"about:blank\"></iframe></body></html>\r\n";

static const char g_AfterFramePage[] =
    "<html><head><title>second</title></head><body><p>x</p><script type=\"text/javascript\">\r\n"
    "setTimeout(function () { window.external.Ping('ready'); }, 0);\r\n"
    "</script></body></html>\r\n";

static const char g_ColorPage[] =
    "<html><body bgcolor=\"#00ff00\"><p>x</p><script type=\"text/javascript\">\r\n"
    "setTimeout(function () { window.external.Ping('ready'); }, 0);\r\n"
    "</script></body></html>\r\n";

static const char g_OwnPage[] =
    "<html><body><p id=\"own1\">a</p><p id=\"own2\">b</p><script type=\"text/javascript\">\r\n"
    "setTimeout(function () { window.external.Ping('ready'); }, 0);\r\n"
    "</script></body></html>\r\n";

static const char g_ForeignPage[] =
    "<html><body><p id=\"foreign\">c</p><script type=\"text/javascript\">\r\n"
    "setTimeout(function () { window.external.Ping('ready'); }, 0);\r\n"
    "</script></body></html>\r\n";

struct PAGE
{
    IHTMLDocument2 *Document;
    IOleObject *OleObject;
    IHTMLWindow2 *Window;
};

static BOOL
PageCalledBack(VOID)
{
    return g_State.ExternalCalls != 0;
}

static VOID
ClosePage(PAGE *Page)
{
    if (Page->Window)
        Page->Window->Release();
    if (Page->OleObject)
    {
        Page->OleObject->Close(OLECLOSE_NOSAVE);
        Page->OleObject->SetClientSite(NULL);
        Page->OleObject->Release();
    }
    if (Page->Document)
        Page->Document->Release();
    ZeroMemory(Page, sizeof(*Page));
}

/* Returns once the page has called window.external.Ping from its first timer */
static BOOL
OpenPage(PAGE *Page, PCSTR Html)
{
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero = {};
    RECT Rect;
    HRESULT hr;

    ZeroMemory(Page, sizeof(*Page));
    hr = CoCreateInstance(CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, IID_IHTMLDocument2, (void **)&Page->Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument): hr = 0x%08lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = Page->Document->QueryInterface(IID_IOleObject, (void **)&Page->OleObject);
    ok(hr == S_OK, "QueryInterface(IOleObject): hr = 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
        hr = Page->OleObject->SetClientSite(&g_Site);
    ok(hr == S_OK, "SetClientSite: hr = 0x%08lx\n", hr);
    GetClientRect(g_State.Window, &Rect);
    if (SUCCEEDED(hr))
        hr = Page->OleObject->DoVerb(OLEIVERB_SHOW, NULL, &g_Site, 0, g_State.Window, &Rect);
    ok(hr == S_OK, "DoVerb(OLEIVERB_SHOW): hr = 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
        hr = Page->Document->QueryInterface(IID_IPersistStreamInit, (void **)&Persist);
    if (SUCCEEDED(hr))
        hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    if (SUCCEEDED(hr))
    {
        Stream->Write(Html, (ULONG)strlen(Html), NULL);
        Stream->Seek(Zero, STREAM_SEEK_SET, NULL);
        g_State.ExternalCalls = 0;
        hr = Persist->Load(Stream);
        Stream->Release();
    }
    ok(hr == S_OK, "Load: hr = 0x%08lx\n", hr);
    if (Persist)
        Persist->Release();
    if (FAILED(hr))
    {
        ClosePage(Page);
        return FALSE;
    }
    PumpUntil(PageCalledBack);
    hr = Page->Document->get_parentWindow(&Page->Window);
    ok(hr == S_OK && Page->Window, "get_parentWindow: hr = 0x%08lx\n", hr);
    if (FAILED(hr))
        ClosePage(Page);
    return SUCCEEDED(hr);
}

static VOID
RunCode(PAGE *Page, PCWSTR Text)
{
    BSTR Code = SysAllocString(Text), Language = SysAllocString(L"JScript");
    VARIANT Result;
    HRESULT hr;

    VariantInit(&Result);
    hr = Page->Window->execScript(Code, Language, &Result);
    ok(hr == S_OK, "execScript(%s): hr = 0x%08lx\n", wine_dbgstr_w(Text), hr);
    VariantClear(&Result);
    SysFreeString(Code);
    SysFreeString(Language);
}

static VOID
CheckTitle(PAGE *Page, PCWSTR Expected, PCSTR What)
{
    BSTR Title = NULL;
    HRESULT hr;

    hr = Page->Document->get_title(&Title);
    ok(hr == S_OK, "get_title: hr = 0x%08lx\n", hr);
    CheckBstr(Title, Expected, What);
    SysFreeString(Title);
}

static COLORREF
DrawnColor(IViewObject *View)
{
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 64, 64);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    RECTL Bounds = { 0, 0, 64, 64 };
    COLORREF Pixel;
    HRESULT hr;

    ReleaseDC(NULL, Screen);
    PatBlt(Memory, 0, 0, 64, 64, BLACKNESS);
    hr = View->Draw(DVASPECT_CONTENT, -1, NULL, NULL, NULL, Memory, &Bounds, NULL, NULL, 0);
    ok(hr == S_OK, "Draw: hr = 0x%08lx\n", hr);
    Pixel = GetPixel(Memory, 32, 48);
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    return Pixel;
}

START_TEST(DocumentScrollRender)
{
    const COLORREF Green = RGB(0, 255, 0);
    IViewObject *View = NULL;
    COLORREF Pixel;
    PAGE Page;
    MSG Msg;
    HRESULT hr;

    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize: hr = 0x%08lx\n", hr);
    if (!CreateHost())
        goto Uninit;
    if (!OpenPage(&Page, g_ScrollPage))
        goto Destroy;
    hr = Page.Document->QueryInterface(IID_IViewObject, (void **)&View);
    ok(hr == S_OK, "QueryInterface(IViewObject): hr = 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Msg);
            DispatchMessageW(&Msg);
        }
        Pixel = DrawnColor(View);
        ok(Pixel == Green, "page drawn as 0x%06lx after a scroll and a change\n", Pixel);
        if (Pixel == Green)
        {
            RunCode(&Page, L"document.body.style.backgroundColor = '#ff0000'; window.scrollTo(0, 0); "
                           L"document.body.style.backgroundColor = '#00ff00';");
            while (DrawnColor(View) != Green && GetMessageW(&Msg, NULL, 0, 0) > 0)
            {
                TranslateMessage(&Msg);
                DispatchMessageW(&Msg);
            }
            Pixel = DrawnColor(View);
            ok(Pixel == Green, "page drawn as 0x%06lx after it went back to its first state\n", Pixel);
        }
        View->Release();
    }
    ClosePage(&Page);
Destroy:
    DestroyHost();
Uninit:
    OleUninitialize();
}

START_TEST(DocumentBodyColor)
{
    IViewObject *View = NULL;
    COLORREF Pixel;
    PAGE Page;
    HRESULT hr;

    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize: hr = 0x%08lx\n", hr);
    if (CreateHost())
    {
        if (OpenPage(&Page, g_ColorPage))
        {
            hr = Page.Document->QueryInterface(IID_IViewObject, (void **)&View);
            ok(hr == S_OK, "QueryInterface(IViewObject): hr = 0x%08lx\n", hr);
            if (SUCCEEDED(hr))
            {
                Pixel = DrawnColor(View);
                ok(Pixel == RGB(0, 255, 0), "page with a bgcolor drawn as 0x%06lx\n", Pixel);
                View->Release();
            }
            ClosePage(&Page);
        }
        DestroyHost();
    }
    OleUninitialize();
}

/* Before and After stand where a caller that takes the object for its own class would read */
static PAGE g_FrameHost;
static LONG g_FrameRequests;

static VOID
LoadInsteadOfFrame(PCWSTR Url)
{
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero = {};
    HRESULT hr;

    if (!wcsstr(Url, L"frame.html") || g_FrameRequests++)
        return;
    hr = g_FrameHost.Document->QueryInterface(IID_IPersistStreamInit, (void **)&Persist);
    if (SUCCEEDED(hr))
        hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    if (SUCCEEDED(hr))
    {
        Stream->Write(g_AfterFramePage, sizeof(g_AfterFramePage) - 1, NULL);
        Stream->Seek(Zero, STREAM_SEEK_SET, NULL);
        hr = Persist->Load(Stream);
        Stream->Release();
    }
    ok(hr == S_OK, "Load inside TranslateUrl: hr = 0x%08lx\n", hr);
    if (Persist)
        Persist->Release();
}

static BOOL CALLBACK
CountWindow(HWND, LPARAM Count)
{
    ++*(LONG *)Count;
    return TRUE;
}

START_TEST(DocumentFrameReentry)
{
    LONG Expected = 0, Windows = 0;
    HRESULT hr;

    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize: hr = 0x%08lx\n", hr);
    if (CreateHost())
    {
        if (OpenPage(&g_FrameHost, g_AfterFramePage))
        {
            EnumChildWindows(g_State.Window, CountWindow, (LPARAM)&Expected);
            ClosePage(&g_FrameHost);
        }
        g_TranslateHook = LoadInsteadOfFrame;
        if (OpenPage(&g_FrameHost, g_FramePage))
        {
            ok(g_FrameRequests == 1, "the host was asked %ld times about the address of the frame\n", g_FrameRequests);
            CheckTitle(&g_FrameHost, L"second", "title of the page loaded while the frame was made");
            EnumChildWindows(g_State.Window, CountWindow, (LPARAM)&Windows);
            ok(Windows == Expected, "%ld windows in the host, expected %ld: the frame of the first page is still there\n",
               Windows, Expected);
            ClosePage(&g_FrameHost);
        }
        g_TranslateHook = NULL;
        DestroyHost();
    }
    OleUninitialize();
}

static IHTMLWindow2 *g_EarlyWindow;

static IHTMLElement *
FrameElement(PAGE *Page)
{
    IHTMLDocument3 *Document = NULL;
    IHTMLElement *Element = NULL;
    BSTR Id = SysAllocString(L"f");
    HRESULT hr;

    hr = Page->Document->QueryInterface(IID_IHTMLDocument3, (void **)&Document);
    if (SUCCEEDED(hr))
        hr = Document->getElementById(Id, &Element);
    ok(hr == S_OK && Element, "no frame element: hr = 0x%08lx\n", hr);
    if (Document)
        Document->Release();
    SysFreeString(Id);
    return Element;
}

static VOID
MoveFrame(PCWSTR Url)
{
    IHTMLElement *Element;
    IHTMLFrameBase *Frame = NULL;
    IHTMLFrameBase2 *Frame2 = NULL;
    BSTR Source = SysAllocString(L"about:blank");
    HRESULT hr;

    if (wcsstr(Url, L"frame.html") && !g_FrameRequests++ && (Element = FrameElement(&g_FrameHost)))
    {
        hr = Element->QueryInterface(IID_IHTMLFrameBase, (void **)&Frame);
        if (SUCCEEDED(hr))
            hr = Frame->put_src(Source);
        ok(hr == S_OK, "put_src inside TranslateUrl: hr = 0x%08lx\n", hr);
        hr = Element->QueryInterface(IID_IHTMLFrameBase2, (void **)&Frame2);
        if (SUCCEEDED(hr))
            hr = Frame2->get_contentWindow(&g_EarlyWindow);
        ok(hr == S_OK && g_EarlyWindow, "get_contentWindow inside TranslateUrl: hr = 0x%08lx\n", hr);
        if (Frame2)
            Frame2->Release();
        if (Frame)
            Frame->Release();
        Element->Release();
    }
    SysFreeString(Source);
}

static VOID
CheckWindowUrl(IHTMLWindow2 *Window, PCWSTR Expected, PCSTR What)
{
    IHTMLLocation *Location = NULL;
    BSTR Address = NULL;
    HRESULT hr;

    hr = Window->get_location(&Location);
    if (SUCCEEDED(hr))
        hr = Location->get_href(&Address);
    ok(hr == S_OK, "%s: hr = 0x%08lx\n", What, hr);
    CheckBstr(Address, Expected, What);
    SysFreeString(Address);
    if (Location)
        Location->Release();
}

START_TEST(FrameSourceReentry)
{
    LONG Expected = 0, Windows = 0;
    IHTMLFrameBase2 *Frame = NULL;
    IHTMLElement *Element;
    IHTMLWindow2 *Window = NULL;
    HRESULT hr;

    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize: hr = 0x%08lx\n", hr);
    if (CreateHost())
    {
        if (OpenPage(&g_FrameHost, g_BlankFramePage))
        {
            EnumChildWindows(g_State.Window, CountWindow, (LPARAM)&Expected);
            ClosePage(&g_FrameHost);
        }
        g_FrameRequests = 0;
        g_TranslateHook = MoveFrame;
        if (OpenPage(&g_FrameHost, g_MovedFramePage))
        {
            ok(g_FrameRequests == 1, "the host was asked %ld times about the address of the frame\n", g_FrameRequests);
            EnumChildWindows(g_State.Window, CountWindow, (LPARAM)&Windows);
            ok(Windows == Expected, "%ld windows in the host, expected %ld: the frame was made twice\n", Windows, Expected);
            Element = FrameElement(&g_FrameHost);
            if (Element)
            {
                hr = Element->QueryInterface(IID_IHTMLFrameBase2, (void **)&Frame);
                if (SUCCEEDED(hr))
                    hr = Frame->get_contentWindow(&Window);
                ok(hr == S_OK && Window, "get_contentWindow: hr = 0x%08lx\n", hr);
                if (Window)
                {
                    CheckWindowUrl(Window, L"about:blank", "address of the frame");
                    Window->Release();
                }
                if (Frame)
                    Frame->Release();
                Element->Release();
            }
            if (g_EarlyWindow)
            {
                CheckWindowUrl(g_EarlyWindow, L"about:blank", "address of the window read while the frame was made");
                g_EarlyWindow->Release();
                g_EarlyWindow = NULL;
            }
            ClosePage(&g_FrameHost);
        }
        g_TranslateHook = NULL;
        DestroyHost();
    }
    OleUninitialize();
}

class CHostObject
{
public:
    ULONG_PTR Before[64] = {};
    class CDispatch : public IDispatch
    {
    public:
        STDMETHODIMP QueryInterface(REFIID riid, void **ppv)
        {
            *ppv = NULL;
            if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDispatch) ||
                (AsWindow && IsEqualIID(riid, IID_IHTMLWindow2)))
            {
                *ppv = this;
            }
            return *ppv ? S_OK : E_NOINTERFACE;
        }
        STDMETHODIMP_(ULONG) AddRef() { return 2; }
        STDMETHODIMP_(ULONG) Release() { return 1; }
        STDMETHODIMP GetTypeInfoCount(UINT *Count) { *Count = 0; return S_OK; }
        STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo **Info) { *Info = NULL; return E_NOTIMPL; }
        STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *Names, UINT, LCID, DISPID *Ids)
        {
            Ids[0] = _wcsicmp(Names[0], L"value") ? DISPID_UNKNOWN : 1;
            return Ids[0] == 1 ? S_OK : DISP_E_UNKNOWNNAME;
        }
        STDMETHODIMP Invoke(DISPID Id, REFIID, LCID, WORD, DISPPARAMS *, VARIANT *Result, EXCEPINFO *, UINT *)
        {
            if (Id != 1 || !Result)
                return DISP_E_MEMBERNOTFOUND;
            VariantInit(Result);
            return VariantCopy(Result, &Value);
        }

        VARIANT Value = {};
        BOOL AsWindow = FALSE;
    } Dispatch;
    ULONG_PTR After[256] = {};
};

static CHostObject g_HostObject;

/* A node of the host whose IDispatch is an object of its own, gone with its last reference */
class CHostNode : public IUnknown
{
public:
    class CTearOff : public IDispatch
    {
    public:
        STDMETHODIMP QueryInterface(REFIID riid, void **ppv)
        {
            Used();
            *ppv = NULL;
            if (!IsEqualIID(riid, IID_IDispatch) && !IsEqualIID(riid, IID_IUnknown))
                return E_NOINTERFACE;
            Refs++;
            *ppv = static_cast<IDispatch *>(this);
            return S_OK;
        }
        STDMETHODIMP_(ULONG) AddRef() { Used(); return ++Refs; }
        STDMETHODIMP_(ULONG) Release() { Used(); return --Refs; }
        STDMETHODIMP GetTypeInfoCount(UINT *Count) { Used(); *Count = 0; return S_OK; }
        STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo **Info) { Used(); *Info = NULL; return E_NOTIMPL; }
        STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *, UINT, LCID, DISPID *) { Used(); return DISP_E_UNKNOWNNAME; }
        STDMETHODIMP Invoke(DISPID, REFIID, LCID, WORD, DISPPARAMS *, VARIANT *, EXCEPINFO *, UINT *)
        {
            Used();
            return DISP_E_MEMBERNOTFOUND;
        }
        VOID Used()
        {
            if (!Refs)
                UsedAfterRelease++;
        }

        LONG Refs = 0;
        LONG UsedAfterRelease = 0;
    } TearOff;

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv)
    {
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IDispatch))
        {
            TearOff.Refs++;
            *ppv = static_cast<IDispatch *>(&TearOff);
        }
        else if (IsEqualIID(riid, IID_IUnknown))
            *ppv = static_cast<IUnknown *>(this);
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
};

static CHostNode g_HostNode;

static VOID
PutWindowMember(PAGE *Page, PCWSTR Text, IDispatch *Value)
{
    DISPID Id = DISPID_UNKNOWN, Named = DISPID_PROPERTYPUT;
    BSTR Name = SysAllocString(Text);
    IDispatchEx *Members = NULL;
    VARIANT Argument;
    DISPPARAMS Params = { &Argument, &Named, 1, 1 };
    HRESULT hr;

    V_VT(&Argument) = VT_DISPATCH;
    V_DISPATCH(&Argument) = Value;
    hr = Page->Window->QueryInterface(IID_IDispatchEx, (void **)&Members);
    if (SUCCEEDED(hr))
        hr = Members->GetDispID(Name, fdexNameCaseSensitive | fdexNameEnsure, &Id);
    if (SUCCEEDED(hr))
        hr = Members->InvokeEx(Id, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYPUT, &Params, NULL, NULL, NULL);
    ok(hr == S_OK, "window.%s was not set: hr = 0x%08lx\n", wine_dbgstr_w(Text), hr);
    if (Members)
        Members->Release();
    SysFreeString(Name);
}

START_TEST(DocumentForeignObject)
{
    IHTMLDocument3 *Document3 = NULL;
    IHTMLElement *Element = NULL, *Body = NULL;
    IHTMLDOMNode *Node = NULL, *Added = NULL;
    BSTR Id = SysAllocString(L"foreign");
    PAGE Own, Foreign;
    HRESULT hr;

    for (ULONG_PTR &Word : g_HostObject.Before)
        Word = 0x10;
    for (ULONG_PTR &Word : g_HostObject.After)
        Word = 0x10;
    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize: hr = 0x%08lx\n", hr);
    if (!CreateHost())
        goto Uninit;
    if (!OpenPage(&Own, g_OwnPage))
        goto Destroy;
    PutWindowMember(&Own, L"host", &g_HostObject.Dispatch);

    if (OpenPage(&Foreign, g_ForeignPage))
    {
        hr = Foreign.Document->QueryInterface(IID_IHTMLDocument3, (void **)&Document3);
        if (SUCCEEDED(hr))
            hr = Document3->getElementById(Id, &Element);
        ok(hr == S_OK && Element, "getElementById(foreign): hr = 0x%08lx\n", hr);
        if (Element)
        {
            V_VT(&g_HostObject.Dispatch.Value) = VT_DISPATCH;
            V_DISPATCH(&g_HostObject.Dispatch.Value) = Element;
            RunCode(&Own, L"document.title = 'id ' + host.value.id;");
            CheckTitle(&Own, L"id foreign", "id of an element of another document");
            VariantInit(&g_HostObject.Dispatch.Value);
            Element->Release();
        }
        if (Document3)
            Document3->Release();
        ClosePage(&Foreign);
    }

    hr = Own.Document->get_body(&Body);
    ok(hr == S_OK && Body, "get_body: hr = 0x%08lx\n", hr);
    if (Body)
    {
        hr = Body->QueryInterface(IID_IHTMLDOMNode, (void **)&Node);
        ok(hr == S_OK, "QueryInterface(IHTMLDOMNode): hr = 0x%08lx\n", hr);
        if (Node)
        {
            hr = Node->appendChild((IHTMLDOMNode *)static_cast<IUnknown *>(&g_HostNode), &Added);
            ok(FAILED(hr) && !Added, "appendChild of a node of the host: hr = 0x%08lx, %p\n", hr, Added);
            ok(!g_HostNode.TearOff.UsedAfterRelease, "%ld calls on the released IDispatch of a node of the host\n",
               g_HostNode.TearOff.UsedAfterRelease);
            Node->Release();
        }
        Body->Release();
    }

    V_VT(&g_HostObject.Dispatch.Value) = VT_I4;
    V_I4(&g_HostObject.Dispatch.Value) = 7;
    g_HostObject.Dispatch.AsWindow = TRUE;
    RunCode(&Own, L"document.title = 'value ' + host.value;");
    CheckTitle(&Own, L"value 7", "member of a window of the host");
    ClosePage(&Own);
Destroy:
    DestroyHost();
Uninit:
    SysFreeString(Id);
    OleUninitialize();
}

START_TEST(HTMLDocumentControlHost)
{
    IUnknown *Unknown = NULL;
    IOleObject *OleObject = NULL;
    IPersistStreamInit *Persist = NULL;
    IViewObjectEx *ViewEx = NULL;
    IViewObject2 *View2 = NULL;
    IViewObject *View = NULL;
    IObjectWithSite *WithSite = NULL;
    IOleDocument *OleDocument = NULL;
    IOleDocumentView *DocumentView = NULL;
    IAdviseSink *Sink;
    IEnumSTATDATA *Enum;
    IOleClientSite *Site;
    DWORD Status, Aspects, Flags, Cookie, Hit;
    SIZEL Extent;
    RECTL Bounds;
    RECT Rect;
    POINT Point;
    HDC Screen, Memory;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    COLORREF Pixel;
    HRESULT hr;

    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize: hr = 0x%08lx\n", hr);
    if (!CreateHost())
        goto Uninit;

    hr = CoCreateInstance(CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, IID_IUnknown, (void **)&Unknown);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument): hr = 0x%08lx\n", hr);
    if (FAILED(hr))
        goto Destroy;

    hr = Unknown->QueryInterface(IID_IOleObject, (void **)&OleObject);
    ok(hr == S_OK, "QueryInterface(IOleObject): hr = 0x%08lx\n", hr);
    hr = Unknown->QueryInterface(IID_IPersistStreamInit, (void **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit): hr = 0x%08lx\n", hr);
    if (!OleObject || !Persist)
        goto Release;

    Status = 0xdeadbeef;
    hr = OleObject->GetMiscStatus(DVASPECT_CONTENT, &Status);
    ok(hr == S_OK, "GetMiscStatus: hr = 0x%08lx\n", hr);
    hr = Persist->InitNew();
    ok(hr == S_OK, "InitNew: hr = 0x%08lx\n", hr);
    hr = OleObject->SetClientSite(&g_Site);
    ok(hr == S_OK, "SetClientSite: hr = 0x%08lx\n", hr);

    hr = Unknown->QueryInterface(IID_IViewObjectEx, (void **)&ViewEx);
    ok(hr == S_OK, "QueryInterface(IViewObjectEx): hr = 0x%08lx\n", hr);
    hr = Unknown->QueryInterface(IID_IViewObject2, (void **)&View2);
    ok(hr == S_OK, "QueryInterface(IViewObject2): hr = 0x%08lx\n", hr);
    hr = Unknown->QueryInterface(IID_IViewObject, (void **)&View);
    ok(hr == S_OK, "QueryInterface(IViewObject): hr = 0x%08lx\n", hr);

    hr = Unknown->QueryInterface(IID_IOleDocument, (void **)&OleDocument);
    ok(hr == S_OK, "QueryInterface(IOleDocument): hr = 0x%08lx\n", hr);
    if (OleDocument)
    {
        hr = OleDocument->CreateView(static_cast<IOleInPlaceSite *>(&g_Site), NULL, 0, &DocumentView);
        ok(hr == S_OK, "CreateView: hr = 0x%08lx\n", hr);
        ok(DocumentView != NULL, "CreateView returned no view\n");
        if (DocumentView)
        {
            hr = DocumentView->SetInPlaceSite(NULL);
            ok(hr == S_OK, "SetInPlaceSite(NULL): hr = 0x%08lx\n", hr);
            DocumentView->Release();
        }
        OleDocument->Release();
    }

    hr = OleObject->Unadvise(0);
    ok(hr == OLE_E_NOCONNECTION, "Unadvise(0): hr = 0x%08lx\n", hr);
    Enum = (IEnumSTATDATA *)0xdeadbeef;
    hr = OleObject->EnumAdvise(&Enum);
    ok(hr == S_OK, "EnumAdvise: hr = 0x%08lx\n", hr);
    ok(Enum == NULL, "EnumAdvise returned %p\n", Enum);
    Cookie = 0xdeadbeef;
    hr = OleObject->Advise(NULL, &Cookie);
    ok(hr == E_INVALIDARG, "Advise(NULL): hr = 0x%08lx\n", hr);
    ok(Cookie == 0, "Advise(NULL) cookie = %lu\n", Cookie);
    hr = OleObject->Advise(&g_AdviseSink, NULL);
    ok(hr == E_INVALIDARG, "Advise(cookie NULL): hr = 0x%08lx\n", hr);
    hr = OleObject->Advise(&g_AdviseSink, &Cookie);
    ok(hr == S_OK, "Advise: hr = 0x%08lx\n", hr);
    ok(Cookie == 1, "Advise cookie = %lu\n", Cookie);
    hr = OleObject->Advise(&g_AdviseSink, &Cookie);
    ok(hr == S_OK, "second Advise: hr = 0x%08lx\n", hr);
    ok(Cookie == 2, "second Advise cookie = %lu\n", Cookie);
    hr = OleObject->Unadvise(1);
    ok(hr == S_OK, "Unadvise(1): hr = 0x%08lx\n", hr);
    hr = OleObject->Unadvise(1);
    ok(hr == OLE_E_NOCONNECTION, "second Unadvise(1): hr = 0x%08lx\n", hr);
    hr = OleObject->Unadvise(2);
    ok(hr == S_OK, "Unadvise(2): hr = 0x%08lx\n", hr);
    hr = OleObject->Advise(&g_AdviseSink, &Cookie);
    ok(hr == S_OK, "host Advise: hr = 0x%08lx\n", hr);

    if (View)
    {
        hr = View->SetAdvise(DVASPECT_CONTENT, 0, &g_AdviseSink);
        ok(hr == S_OK, "SetAdvise: hr = 0x%08lx\n", hr);
        Sink = NULL;
        Aspects = Flags = 0xdeadbeef;
        hr = View->GetAdvise(&Aspects, &Flags, &Sink);
        ok(hr == S_OK, "GetAdvise: hr = 0x%08lx\n", hr);
        ok(Aspects == DVASPECT_CONTENT, "GetAdvise aspects = %lu\n", Aspects);
        ok(Flags == 0, "GetAdvise flags = %lu\n", Flags);
        ok(Sink == &g_AdviseSink, "GetAdvise sink = %p\n", Sink);
    }

    hr = OleObject->SetHostNames(L"AXWIN", NULL);
    ok(hr == S_OK, "SetHostNames: hr = 0x%08lx\n", hr);

    Extent.cx = Extent.cy = 0xdeadbeef;
    hr = OleObject->GetExtent(DVASPECT_CONTENT, &Extent);
    ok(hr == S_OK, "GetExtent: hr = 0x%08lx\n", hr);
    ok(Extent.cx == 1 && Extent.cy == 1, "initial extent = {%ld %ld}\n", Extent.cx, Extent.cy);
    Extent.cx = Extent.cy = 0xdeadbeef;
    hr = OleObject->GetExtent(0, &Extent);
    ok(hr == E_INVALIDARG, "GetExtent(0): hr = 0x%08lx\n", hr);
    ok(Extent.cx == (LONG)0xdeadbeef, "GetExtent(0) wrote the extent\n");
    Extent.cx = 800;
    Extent.cy = 700;
    hr = OleObject->SetExtent(7, &Extent);
    ok(hr == E_INVALIDARG, "SetExtent(7): hr = 0x%08lx\n", hr);
    Extent.cx = Extent.cy = 0xdeadbeef;
    hr = OleObject->SetExtent(DVASPECT_CONTENT, &Extent);
    ok(hr == E_FAIL, "SetExtent(negative): hr = 0x%08lx\n", hr);
    Extent.cx = 16933;
    Extent.cy = 12700;
    hr = OleObject->SetExtent(DVASPECT_CONTENT, &Extent);
    ok(hr == S_OK, "SetExtent: hr = 0x%08lx\n", hr);
    Extent.cx = Extent.cy = 0;
    hr = OleObject->GetExtent(DVASPECT_CONTENT, &Extent);
    ok(hr == S_OK, "GetExtent after SetExtent: hr = 0x%08lx\n", hr);
    ok(Extent.cx == 16933 && Extent.cy == 12700, "extent = {%ld %ld}\n", Extent.cx, Extent.cy);
    if (View2)
    {
        Extent.cx = Extent.cy = 0;
        hr = View2->GetExtent(DVASPECT_CONTENT, -1, NULL, &Extent);
        ok(hr == S_OK, "IViewObject2::GetExtent: hr = 0x%08lx\n", hr);
        ok(Extent.cx == 16933 && Extent.cy == 12700, "view extent = {%ld %ld}\n", Extent.cx, Extent.cy);
    }

    GetClientRect(g_State.Window, &Rect);
    hr = OleObject->DoVerb(OLEIVERB_INPLACEACTIVATE, NULL, &g_Site, 0, g_State.Window, &Rect);
    ok(hr == S_OK, "DoVerb(OLEIVERB_INPLACEACTIVATE): hr = 0x%08lx\n", hr);
    ok(g_State.InPlaceActivations == 1, "OnInPlaceActivate calls = %ld\n", g_State.InPlaceActivations);
    ok(g_State.UIActivations == 0, "OnUIActivate calls = %ld\n", g_State.UIActivations);

    hr = Unknown->QueryInterface(IID_IObjectWithSite, (void **)&WithSite);
    ok(hr == S_OK, "QueryInterface(IObjectWithSite): hr = 0x%08lx\n", hr);
    if (WithSite)
    {
        Site = (IOleClientSite *)0xdeadbeef;
        hr = WithSite->GetSite(IID_IOleClientSite, (void **)&Site);
        ok(hr == E_FAIL, "GetSite before SetSite: hr = 0x%08lx\n", hr);
        ok(Site == NULL, "GetSite before SetSite returned %p\n", Site);
        hr = WithSite->SetSite(static_cast<IOleClientSite *>(&g_Site));
        ok(hr == S_OK, "SetSite: hr = 0x%08lx\n", hr);
        Site = NULL;
        hr = WithSite->GetSite(IID_IOleClientSite, (void **)&Site);
        ok(hr == S_OK, "GetSite: hr = 0x%08lx\n", hr);
        ok(Site == static_cast<IOleClientSite *>(&g_Site), "GetSite returned %p\n", Site);
    }

    if (ViewEx)
    {
        Status = 0xdeadbeef;
        hr = ViewEx->GetViewStatus(&Status);
        ok(hr == S_OK, "GetViewStatus: hr = 0x%08lx\n", hr);
        SetRect(&Rect, 0, 0, 100, 100);
        Point.x = 50;
        Point.y = 50;
        Hit = 0xdeadbeef;
        hr = ViewEx->QueryHitPoint(DVASPECT_CONTENT, &Rect, Point, 0, &Hit);
        ok(hr == S_OK, "QueryHitPoint: hr = 0x%08lx\n", hr);
        ok(Hit == HITRESULT_HIT, "QueryHitPoint inside = %lu\n", Hit);
        Point.x = 150;
        hr = ViewEx->QueryHitPoint(DVASPECT_CONTENT, &Rect, Point, 0, &Hit);
        ok(hr == S_OK, "QueryHitPoint outside: hr = 0x%08lx\n", hr);
        ok(Hit == HITRESULT_OUTSIDE, "QueryHitPoint outside = %lu\n", Hit);
    }

    if (View)
    {
        Screen = GetDC(NULL);
        Memory = CreateCompatibleDC(Screen);
        Bitmap = CreateCompatibleBitmap(Screen, 64, 64);
        ReleaseDC(NULL, Screen);
        Old = SelectObject(Memory, Bitmap);
        PatBlt(Memory, 0, 0, 64, 64, BLACKNESS);
        Bounds.left = 0;
        Bounds.top = 0;
        Bounds.right = 64;
        Bounds.bottom = 64;
        hr = View->Draw(DVASPECT_CONTENT, -1, NULL, NULL, NULL, Memory, &Bounds, NULL, NULL, 0);
        ok(hr == S_OK, "Draw: hr = 0x%08lx\n", hr);
        Pixel = GetPixel(Memory, 32, 32);
        ok(Pixel == RGB(255, 255, 255), "Draw left pixel 0x%06lx in the blank document\n", Pixel);
        SelectObject(Memory, Old);
        DeleteObject(Bitmap);
        DeleteDC(Memory);
    }

    if (WithSite)
    {
        hr = WithSite->SetSite(NULL);
        ok(hr == S_OK, "SetSite(NULL): hr = 0x%08lx\n", hr);
        WithSite->Release();
    }
    hr = OleObject->Close(OLECLOSE_NOSAVE);
    ok(hr == S_OK, "Close: hr = 0x%08lx\n", hr);
    hr = OleObject->Unadvise(Cookie);
    ok(hr == S_OK, "host Unadvise: hr = 0x%08lx\n", hr);
    if (View)
    {
        hr = View->SetAdvise(DVASPECT_CONTENT, 0, NULL);
        ok(hr == S_OK, "SetAdvise(NULL): hr = 0x%08lx\n", hr);
    }
    OleObject->SetClientSite(NULL);
Release:
    if (View)
        View->Release();
    if (View2)
        View2->Release();
    if (ViewEx)
        ViewEx->Release();
    if (Persist)
        Persist->Release();
    if (OleObject)
        OleObject->Release();
    Unknown->Release();
Destroy:
    DestroyHost();
Uninit:
    OleUninitialize();
}

struct EVENT_STATE
{
    LONG DocEvents2ReadyState;
    LONG DocEvents2TypeMatches;
    LONG DocEventsReadyState;
    LONG DocEventsArgs;
    LONG WindowEvents2Load;
    LONG WindowEvents2TypeMatches;
    LONG WindowEventsLoad;
    BOOL WindowAdvised;
};

static EVENT_STATE g_Events;

class CEventSink : public IDispatch
{
public:
    VOID SetIid(REFIID Iid) { m_Iid = Iid; }
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv)
    {
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDispatch) || IsEqualIID(riid, m_Iid))
            *ppv = static_cast<IDispatch *>(this);
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP GetTypeInfoCount(UINT *Count) { *Count = 0; return S_OK; }
    STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo **Info) { *Info = NULL; return E_NOTIMPL; }
    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *, UINT, LCID, DISPID *) { return E_NOTIMPL; }
    STDMETHODIMP Invoke(DISPID Id, REFIID, LCID, WORD, DISPPARAMS *Params, VARIANT *, EXCEPINFO *, UINT *)
    {
        if (IsEqualIID(m_Iid, DIID_HTMLDocumentEvents2) && Id == DISPID_HTMLDOCUMENTEVENTS2_ONREADYSTATECHANGE)
        {
            InterlockedIncrement(&g_Events.DocEvents2ReadyState);
            if (HasType(Params, L"readystatechange"))
                InterlockedIncrement(&g_Events.DocEvents2TypeMatches);
        }
        else if (IsEqualIID(m_Iid, DIID_HTMLDocumentEvents) && Id == DISPID_HTMLDOCUMENTEVENTS_ONREADYSTATECHANGE)
        {
            InterlockedIncrement(&g_Events.DocEventsReadyState);
            if (Params && Params->cArgs)
                InterlockedIncrement(&g_Events.DocEventsArgs);
        }
        else if (IsEqualIID(m_Iid, DIID_HTMLWindowEvents2) && Id == DISPID_HTMLWINDOWEVENTS2_ONLOAD)
        {
            InterlockedIncrement(&g_Events.WindowEvents2Load);
            if (HasType(Params, L"load"))
                InterlockedIncrement(&g_Events.WindowEvents2TypeMatches);
        }
        else if (IsEqualIID(m_Iid, DIID_HTMLWindowEvents) && Id == DISPID_HTMLWINDOWEVENTS_ONLOAD)
        {
            InterlockedIncrement(&g_Events.WindowEventsLoad);
        }
        return S_OK;
    }

private:
    static BOOL HasType(DISPPARAMS *Params, PCWSTR Expected)
    {
        IHTMLEventObj *Event = NULL;
        BSTR Type = NULL;
        BOOL Match = FALSE;

        if (!Params || Params->cArgs != 1 || V_VT(&Params->rgvarg[0]) != VT_DISPATCH || !V_DISPATCH(&Params->rgvarg[0]))
            return FALSE;
        if (FAILED(V_DISPATCH(&Params->rgvarg[0])->QueryInterface(IID_IHTMLEventObj, (void **)&Event)))
            return FALSE;
        if (SUCCEEDED(Event->get_type(&Type)) && Type)
            Match = !wcscmp(Type, Expected);
        SysFreeString(Type);
        Event->Release();
        return Match;
    }

    IID m_Iid = {};
};

static CEventSink g_DocEvents2Sink;
static CEventSink g_DocEventsSink;
static CEventSink g_WindowEvents2Sink;
static CEventSink g_WindowEventsSink;
static CEventSink g_PlainSink;

static VOID
CheckConnectionPoint(IConnectionPointContainer *Container, REFIID Iid, IUnknown *Sink, PCSTR Name)
{
    IConnectionPointContainer *Owner = NULL;
    IConnectionPoint *Point = NULL;
    IEnumConnections *Enum = NULL;
    CONNECTDATA Data;
    ULONG Fetched;
    DWORD Cookie = 0;
    IID Found;
    HRESULT hr;

    hr = Container->FindConnectionPoint(Iid, &Point);
    ok(hr == S_OK, "%s: FindConnectionPoint: hr = 0x%08lx\n", Name, hr);
    if (FAILED(hr))
        return;

    hr = Point->GetConnectionInterface(&Found);
    ok(hr == S_OK, "%s: GetConnectionInterface: hr = 0x%08lx\n", Name, hr);
    ok(IsEqualIID(Found, Iid), "%s: wrong connection interface\n", Name);
    hr = Point->GetConnectionInterface(NULL);
    ok(hr == E_POINTER, "%s: GetConnectionInterface(NULL): hr = 0x%08lx\n", Name, hr);
    hr = Point->GetConnectionPointContainer(&Owner);
    ok(hr == S_OK, "%s: GetConnectionPointContainer: hr = 0x%08lx\n", Name, hr);
    ok(Owner == Container, "%s: container %p, expected %p\n", Name, Owner, Container);
    if (Owner)
        Owner->Release();
    hr = Point->GetConnectionPointContainer(NULL);
    ok(hr == E_POINTER, "%s: GetConnectionPointContainer(NULL): hr = 0x%08lx\n", Name, hr);

    hr = Point->Advise(Sink, &Cookie);
    ok(hr == S_OK, "%s: Advise: hr = 0x%08lx\n", Name, hr);
    hr = Point->EnumConnections(&Enum);
    ok(hr == S_OK, "%s: EnumConnections: hr = 0x%08lx\n", Name, hr);
    if (Enum)
    {
        Fetched = 0;
        ZeroMemory(&Data, sizeof(Data));
        hr = Enum->Next(1, &Data, &Fetched);
        ok(hr == S_OK && Fetched == 1, "%s: Next: hr = 0x%08lx, fetched %lu\n", Name, hr, Fetched);
        ok(Data.pUnk == Sink, "%s: Next returned %p, expected %p\n", Name, Data.pUnk, Sink);
        ok(Data.dwCookie == Cookie, "%s: Next cookie %lu, expected %lu\n", Name, Data.dwCookie, Cookie);
        if (Data.pUnk)
            Data.pUnk->Release();
        Fetched = 0xdeadbeef;
        hr = Enum->Next(1, &Data, &Fetched);
        ok(hr == S_FALSE && Fetched == 0, "%s: second Next: hr = 0x%08lx, fetched %lu\n", Name, hr, Fetched);
        Enum->Release();
    }
    hr = Point->Unadvise(Cookie);
    ok(hr == S_OK, "%s: Unadvise: hr = 0x%08lx\n", Name, hr);
    hr = Point->Unadvise(Cookie);
    ok(hr == CONNECT_E_NOCONNECTION, "%s: second Unadvise: hr = 0x%08lx\n", Name, hr);
    hr = Point->Advise(Sink, NULL);
    ok(hr == S_OK, "%s: Advise(cookie NULL): hr = 0x%08lx\n", Name, hr);
    Point->Release();
}

static VOID
CheckQueryInterface(IUnknown *Unknown, REFIID Iid, BOOL Expected, PCSTR Name)
{
    IUnknown *Interface = (IUnknown *)0xdeadbeef;
    HRESULT hr;

    hr = Unknown->QueryInterface(Iid, (void **)&Interface);
    if (Expected)
    {
        ok(hr == S_OK && Interface, "QueryInterface(%s): hr = 0x%08lx\n", Name, hr);
        if (SUCCEEDED(hr) && Interface)
            Interface->Release();
    }
    else
    {
        ok(hr == E_NOINTERFACE, "QueryInterface(%s): hr = 0x%08lx, expected E_NOINTERFACE\n", Name, hr);
        ok(Interface == NULL, "QueryInterface(%s) returned %p\n", Name, Interface);
    }
}

static BOOL
SameObject(IUnknown *First, IUnknown *Second)
{
    IUnknown *A = NULL, *B = NULL;
    BOOL Same;

    if (!First || !Second)
        return FALSE;
    First->QueryInterface(IID_IUnknown, (void **)&A);
    Second->QueryInterface(IID_IUnknown, (void **)&B);
    Same = A && A == B;
    if (A)
        A->Release();
    if (B)
        B->Release();
    return Same;
}

START_TEST(HTMLDocumentInterfaces)
{
    IUnknown *Unknown = NULL;
    IOleObject *OleObject = NULL;
    IPersistStreamInit *Persist = NULL;
    IOleControl *Control = NULL;
    IOleCommandTarget *Command = NULL;
    IServiceProvider *Provider = NULL;
    ICustomDoc *Custom = NULL;
    IObjectSafety *Safety = NULL;
    IOleContainer *Container = NULL;
    IEnumUnknown *Objects = NULL;
    ISupportErrorInfo *ErrorInfo = NULL;
    IProvideClassInfo2 *ClassInfo = NULL;
    IProvideMultipleClassInfo *MultipleInfo = NULL;
    IPersistFile *PersistFile = NULL;
    IPersistHistory *History = NULL;
    IMonikerProp *MonikerProp = NULL;
    IHlinkTarget *Hlink = NULL;
    IDispatchEx *DispatchEx = NULL;
    IHTMLDocument2 *Document = NULL;
    IHTMLDocument3 *Document3 = NULL;
    IUnknown *Service = NULL;
    IUnknown *Buffer[4] = { (IUnknown *)0xdeadbeef };
    ITypeInfo *TypeInfo = NULL;
    TYPEATTR *Attributes = NULL;
    OLECMD Commands[2];
    BSTR Name;
    DISPID Id;
    DISPPARAMS NoArgs;
    VARIANT Value;
    ULONG Fetched, Count;
    CLSID Class;
    GUID Guid;
    HRESULT hr;

    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize: hr = 0x%08lx\n", hr);
    if (!CreateHost())
        goto Uninit;

    hr = CoCreateInstance(CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, IID_IUnknown, (void **)&Unknown);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument): hr = 0x%08lx\n", hr);
    if (FAILED(hr))
        goto Destroy;

    CheckQueryInterface(Unknown, IID_IRunnableObject, FALSE, "IRunnableObject");
    CheckQueryInterface(Unknown, IID_IHTMLDOMNode, FALSE, "IHTMLDOMNode");
    CheckQueryInterface(Unknown, IID_IPersistPropertyBag, FALSE, "IPersistPropertyBag");
    CheckQueryInterface(Unknown, IID_IMarshal, FALSE, "IMarshal");
    CheckQueryInterface(Unknown, IID_IExternalConnection, FALSE, "IExternalConnection");
    CheckQueryInterface(Unknown, IID_IStdMarshalInfo, FALSE, "IStdMarshalInfo");
    CheckQueryInterface(Unknown, IID_IOleInPlaceObjectWindowless, TRUE, "IOleInPlaceObjectWindowless");
    CheckQueryInterface(Unknown, IID_IPersistHistory, TRUE, "IPersistHistory");

    Unknown->QueryInterface(IID_IOleObject, (void **)&OleObject);
    Unknown->QueryInterface(IID_IPersistStreamInit, (void **)&Persist);
    Unknown->QueryInterface(IID_IHTMLDocument2, (void **)&Document);
    ok(OleObject && Persist && Document, "basic interfaces missing\n");
    if (!OleObject || !Persist || !Document)
        goto Release;

    hr = Unknown->QueryInterface(IID_IOleControl, (void **)&Control);
    ok(hr == S_OK, "QueryInterface(IOleControl): hr = 0x%08lx\n", hr);
    if (Control)
    {
        hr = Control->OnAmbientPropertyChange(DISPID_AMBIENT_USERMODE);
        ok(hr == S_OK, "OnAmbientPropertyChange(USERMODE) without a site: hr = 0x%08lx\n", hr);
        hr = OleObject->SetClientSite(&g_Site);
        ok(hr == S_OK, "SetClientSite: hr = 0x%08lx\n", hr);
        hr = Control->OnAmbientPropertyChange(DISPID_AMBIENT_USERMODE);
        ok(hr == S_OK, "OnAmbientPropertyChange(USERMODE): hr = 0x%08lx\n", hr);
        hr = Control->OnAmbientPropertyChange(DISPID_AMBIENT_DLCONTROL);
        ok(hr == S_OK, "OnAmbientPropertyChange(DLCONTROL): hr = 0x%08lx\n", hr);
        hr = Control->OnAmbientPropertyChange(DISPID_AMBIENT_OFFLINEIFNOTCONNECTED);
        ok(hr == S_OK, "OnAmbientPropertyChange(OFFLINEIFNOTCONNECTED): hr = 0x%08lx\n", hr);
        hr = Control->OnAmbientPropertyChange(DISPID_AMBIENT_SILENT);
        ok(hr == S_OK, "OnAmbientPropertyChange(SILENT): hr = 0x%08lx\n", hr);
        hr = Control->OnAmbientPropertyChange(DISPID_AMBIENT_USERAGENT);
        ok(hr == S_OK, "OnAmbientPropertyChange(USERAGENT): hr = 0x%08lx\n", hr);
        hr = Control->OnAmbientPropertyChange(DISPID_AMBIENT_PALETTE);
        ok(hr == S_OK, "OnAmbientPropertyChange(PALETTE): hr = 0x%08lx\n", hr);
        Control->Release();
    }
    else
    {
        hr = OleObject->SetClientSite(&g_Site);
        ok(hr == S_OK, "SetClientSite: hr = 0x%08lx\n", hr);
    }
    hr = Persist->InitNew();
    ok(hr == S_OK, "InitNew: hr = 0x%08lx\n", hr);

    hr = Unknown->QueryInterface(IID_IOleCommandTarget, (void **)&Command);
    ok(hr == S_OK, "QueryInterface(IOleCommandTarget): hr = 0x%08lx\n", hr);
    if (Command)
    {
        hr = Command->QueryStatus(NULL, 0, NULL, NULL);
        ok(hr == S_OK, "QueryStatus(0): hr = 0x%08lx\n", hr);
        Commands[0].cmdID = OLECMDID_OPEN;
        Commands[0].cmdf = 0xf0f0;
        Commands[1].cmdID = OLECMDID_GETPRINTTEMPLATE + 1;
        Commands[1].cmdf = 0xf0f0;
        hr = Command->QueryStatus(NULL, 2, Commands, NULL);
        ok(hr == OLECMDERR_E_NOTSUPPORTED, "QueryStatus: hr = 0x%08lx\n", hr);
        ok(Commands[0].cmdf == OLECMDF_SUPPORTED, "OLECMDID_OPEN cmdf = 0x%lx\n", Commands[0].cmdf);
        ok(Commands[1].cmdf == 0, "unknown command cmdf = 0x%lx\n", Commands[1].cmdf);
        Commands[0].cmdID = OLECMDID_SELECTALL;
        Commands[0].cmdf = 0;
        hr = Command->QueryStatus(NULL, 1, Commands, NULL);
        ok(hr == S_OK, "QueryStatus(SELECTALL): hr = 0x%08lx\n", hr);
        ok(Commands[0].cmdf == (OLECMDF_SUPPORTED | OLECMDF_ENABLED), "OLECMDID_SELECTALL cmdf = 0x%lx\n", Commands[0].cmdf);
        hr = Command->QueryStatus(&IID_IHTMLDocument2, 2, Commands, NULL);
        ok(hr == OLECMDERR_E_UNKNOWNGROUP, "QueryStatus(unknown group): hr = 0x%08lx\n", hr);
        hr = Command->Exec(NULL, OLECMDID_GETPRINTTEMPLATE + 1, OLECMDEXECOPT_DODEFAULT, NULL, NULL);
        ok(hr == OLECMDERR_E_NOTSUPPORTED, "Exec(unknown): hr = 0x%08lx\n", hr);
        hr = Command->Exec(&IID_IHTMLDocument2, OLECMDID_OPEN, OLECMDEXECOPT_DODEFAULT, NULL, NULL);
        ok(hr == OLECMDERR_E_UNKNOWNGROUP, "Exec(unknown group): hr = 0x%08lx\n", hr);
        Command->Release();
    }

    hr = Unknown->QueryInterface(IID_IServiceProvider, (void **)&Provider);
    ok(hr == S_OK, "QueryInterface(IServiceProvider): hr = 0x%08lx\n", hr);
    if (Provider)
    {
        hr = Provider->QueryService(SID_SContainerDispatch, IID_IHTMLDocument2, (void **)&Service);
        ok(hr == S_OK, "QueryService(SContainerDispatch, IHTMLDocument2): hr = 0x%08lx\n", hr);
        ok(SameObject(Service, Document), "QueryService returned %p, expected %p\n", Service, Document);
        if (Service)
            Service->Release();
        Service = NULL;
        hr = Provider->QueryService(SID_SContainerDispatch, IID_IHTMLDocument3, (void **)&Service);
        ok(hr == S_OK, "QueryService(SContainerDispatch, IHTMLDocument3): hr = 0x%08lx\n", hr);
        Unknown->QueryInterface(IID_IHTMLDocument3, (void **)&Document3);
        ok(SameObject(Service, Document3), "QueryService returned %p, expected %p\n", Service, Document3);
        if (Document3)
            Document3->Release();
        if (Service)
            Service->Release();
        Service = NULL;
        hr = Provider->QueryService(SID_SContainerDispatch, IID_IUnknown, (void **)&Service);
        ok(hr == S_OK, "QueryService(SContainerDispatch, IUnknown): hr = 0x%08lx\n", hr);
        ok(SameObject(Service, Unknown), "QueryService returned %p, expected %p\n", Service, Unknown);
        if (Service)
            Service->Release();
        Provider->Release();
    }

    hr = Unknown->QueryInterface(IID_ICustomDoc, (void **)&Custom);
    ok(hr == S_OK, "QueryInterface(ICustomDoc): hr = 0x%08lx\n", hr);
    if (Custom)
    {
        hr = Custom->SetUIHandler(static_cast<IDocHostUIHandler *>(&g_Site));
        ok(hr == S_OK, "SetUIHandler: hr = 0x%08lx\n", hr);
        hr = Custom->SetUIHandler(NULL);
        ok(hr == S_OK, "SetUIHandler(NULL): hr = 0x%08lx\n", hr);
        Custom->Release();
    }

    hr = Unknown->QueryInterface(IID_IObjectSafety, (void **)&Safety);
    ok(hr == S_OK, "QueryInterface(IObjectSafety): hr = 0x%08lx\n", hr);
    if (Safety)
    {
        hr = Safety->SetInterfaceSafetyOptions(IID_IPersistMoniker, INTERFACESAFE_FOR_UNTRUSTED_DATA,
                                               INTERFACESAFE_FOR_UNTRUSTED_DATA);
        ok(hr == S_OK, "SetInterfaceSafetyOptions(IPersistMoniker): hr = 0x%08lx\n", hr);
        Safety->Release();
    }

    hr = Unknown->QueryInterface(IID_IOleContainer, (void **)&Container);
    ok(hr == S_OK, "QueryInterface(IOleContainer): hr = 0x%08lx\n", hr);
    if (Container)
    {
        hr = Container->EnumObjects(OLECONTF_EMBEDDINGS, &Objects);
        ok(hr == S_OK && Objects, "EnumObjects: hr = 0x%08lx, %p\n", hr, Objects);
        if (Objects)
        {
            Fetched = 0xdeadbeef;
            hr = Objects->Next(_countof(Buffer), Buffer, &Fetched);
            ok(hr == S_FALSE && Fetched == 0, "EnumObjects Next: hr = 0x%08lx, fetched %lu\n", hr, Fetched);
            ok(Buffer[0] == (IUnknown *)0xdeadbeef, "EnumObjects Next wrote %p\n", Buffer[0]);
            hr = Objects->Next(1, Buffer, NULL);
            ok(hr == S_FALSE, "EnumObjects Next(NULL): hr = 0x%08lx\n", hr);
            Objects->Release();
        }
        Container->Release();
    }

    hr = Unknown->QueryInterface(IID_ISupportErrorInfo, (void **)&ErrorInfo);
    ok(hr == S_OK, "QueryInterface(ISupportErrorInfo): hr = 0x%08lx\n", hr);
    if (ErrorInfo)
    {
        hr = ErrorInfo->InterfaceSupportsErrorInfo(IID_IErrorInfo);
        ok(hr == S_FALSE, "InterfaceSupportsErrorInfo: hr = 0x%08lx\n", hr);
        ErrorInfo->Release();
    }

    hr = Unknown->QueryInterface(IID_IProvideClassInfo2, (void **)&ClassInfo);
    ok(hr == S_OK, "QueryInterface(IProvideClassInfo2): hr = 0x%08lx\n", hr);
    if (ClassInfo)
    {
        hr = ClassInfo->GetClassInfo(&TypeInfo);
        ok(hr == S_OK && TypeInfo, "GetClassInfo: hr = 0x%08lx\n", hr);
        if (TypeInfo)
        {
            hr = TypeInfo->GetTypeAttr(&Attributes);
            ok(hr == S_OK, "GetTypeAttr: hr = 0x%08lx\n", hr);
            if (Attributes)
            {
                ok(IsEqualGUID(Attributes->guid, CLSID_HTMLDocument), "class info is not CLSID_HTMLDocument\n");
                TypeInfo->ReleaseTypeAttr(Attributes);
            }
            TypeInfo->Release();
        }
        hr = ClassInfo->GetGUID(GUIDKIND_DEFAULT_SOURCE_DISP_IID, &Guid);
        ok(hr == S_OK, "GetGUID: hr = 0x%08lx\n", hr);
        ok(IsEqualGUID(Guid, DIID_HTMLDocumentEvents), "GetGUID returned the wrong source interface\n");
        ClassInfo->Release();
    }
    hr = Unknown->QueryInterface(IID_IProvideMultipleClassInfo, (void **)&MultipleInfo);
    ok(hr == S_OK, "QueryInterface(IProvideMultipleClassInfo): hr = 0x%08lx\n", hr);
    if (MultipleInfo)
    {
        Count = 0;
        hr = MultipleInfo->GetMultiTypeInfoCount(&Count);
        ok(hr == S_OK && Count == 1, "GetMultiTypeInfoCount: hr = 0x%08lx, count %lu\n", hr, Count);
        MultipleInfo->Release();
    }

    hr = Unknown->QueryInterface(IID_IPersistFile, (void **)&PersistFile);
    ok(hr == S_OK, "QueryInterface(IPersistFile): hr = 0x%08lx\n", hr);
    if (PersistFile)
    {
        hr = PersistFile->GetClassID(NULL);
        ok(hr == E_INVALIDARG, "IPersistFile::GetClassID(NULL): hr = 0x%08lx\n", hr);
        hr = PersistFile->GetClassID(&Class);
        ok(hr == S_OK && IsEqualCLSID(Class, CLSID_HTMLDocument), "IPersistFile::GetClassID: hr = 0x%08lx\n", hr);
        hr = PersistFile->IsDirty();
        ok(hr == S_FALSE, "IPersistFile::IsDirty: hr = 0x%08lx\n", hr);
        PersistFile->Release();
    }
    hr = Unknown->QueryInterface(IID_IPersistHistory, (void **)&History);
    if (History)
    {
        hr = History->GetClassID(&Class);
        ok(hr == S_OK && IsEqualCLSID(Class, CLSID_HTMLDocument), "IPersistHistory::GetClassID: hr = 0x%08lx\n", hr);
        History->Release();
    }

    hr = Unknown->QueryInterface(IID_IMonikerProp, (void **)&MonikerProp);
    ok(hr == S_OK, "QueryInterface(IMonikerProp): hr = 0x%08lx\n", hr);
    if (MonikerProp)
    {
        hr = MonikerProp->PutProperty(MIMETYPEPROP, L"text/html");
        ok(hr == S_OK, "PutProperty(MIMETYPEPROP): hr = 0x%08lx\n", hr);
        hr = MonikerProp->PutProperty(CLASSIDPROP, L"{25336920-03F9-11cf-8FD0-00AA00686F13}");
        ok(hr == S_OK, "PutProperty(CLASSIDPROP): hr = 0x%08lx\n", hr);
        MonikerProp->Release();
    }

    hr = Unknown->QueryInterface(IID_IHlinkTarget, (void **)&Hlink);
    ok(hr == S_OK, "QueryInterface(IHlinkTarget): hr = 0x%08lx\n", hr);
    if (Hlink)
        Hlink->Release();

    hr = Unknown->QueryInterface(IID_IDispatchEx, (void **)&DispatchEx);
    ok(hr == S_OK, "QueryInterface(IDispatchEx): hr = 0x%08lx\n", hr);
    if (DispatchEx)
    {
        Name = SysAllocString(L"title");
        Id = DISPID_UNKNOWN;
        hr = DispatchEx->GetDispID(Name, fdexNameCaseSensitive, &Id);
        ok(hr == S_OK && Id != DISPID_UNKNOWN, "GetDispID(title): hr = 0x%08lx, id %ld\n", hr, Id);
        hr = Document->put_title(Name);
        ok(hr == S_OK, "put_title: hr = 0x%08lx\n", hr);
        VariantInit(&Value);
        ZeroMemory(&NoArgs, sizeof(NoArgs));
        hr = DispatchEx->InvokeEx(Id, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET, &NoArgs, &Value, NULL, NULL);
        ok(hr == S_OK, "InvokeEx(title): hr = 0x%08lx\n", hr);
        ok(V_VT(&Value) == VT_BSTR && V_BSTR(&Value) && !wcscmp(V_BSTR(&Value), L"title"),
           "InvokeEx(title) = %s\n", V_VT(&Value) == VT_BSTR ? wine_dbgstr_w(V_BSTR(&Value)) : "(not a string)");
        VariantClear(&Value);
        SysFreeString(Name);
        DispatchEx->Release();
    }

    hr = OleObject->Close(OLECLOSE_NOSAVE);
    ok(hr == S_OK, "Close: hr = 0x%08lx\n", hr);
    OleObject->SetClientSite(NULL);
Release:
    if (Document)
        Document->Release();
    if (Persist)
        Persist->Release();
    if (OleObject)
        OleObject->Release();
    Unknown->Release();
Destroy:
    DestroyHost();
Uninit:
    OleUninitialize();
}

static BOOL
EventsDone(VOID)
{
    return g_State.ReadyComplete && g_State.OnloadCalled && (!g_Events.WindowAdvised || g_Events.WindowEvents2Load);
}

START_TEST(HTMLDocumentEvents)
{
    IUnknown *Unknown = NULL;
    IOleObject *OleObject = NULL;
    IPersistStreamInit *Persist = NULL;
    IConnectionPointContainer *Container = NULL;
    IConnectionPointContainer *WindowContainer = NULL;
    IConnectionPoint *Point = NULL;
    IEnumConnectionPoints *Points = NULL;
    IHTMLWindow2 *Window = NULL;
    IStream *Stream = NULL;
    HGLOBAL Memory;
    ULONG Fetched;
    RECT Rect;
    HRESULT hr;

    ZeroMemory(&g_Events, sizeof(g_Events));
    g_DocEvents2Sink.SetIid(DIID_HTMLDocumentEvents2);
    g_DocEventsSink.SetIid(DIID_HTMLDocumentEvents);
    g_WindowEvents2Sink.SetIid(DIID_HTMLWindowEvents2);
    g_WindowEventsSink.SetIid(DIID_HTMLWindowEvents);
    g_PlainSink.SetIid(IID_IDispatch);
    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize: hr = 0x%08lx\n", hr);
    if (!CreateHost())
        goto Uninit;

    hr = CoCreateInstance(CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, IID_IUnknown, (void **)&Unknown);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument): hr = 0x%08lx\n", hr);
    if (FAILED(hr))
        goto Destroy;
    Unknown->QueryInterface(IID_IOleObject, (void **)&OleObject);
    Unknown->QueryInterface(IID_IHTMLDocument2, (void **)&g_State.Document);
    Unknown->QueryInterface(IID_IPersistStreamInit, (void **)&Persist);
    hr = Unknown->QueryInterface(IID_IConnectionPointContainer, (void **)&Container);
    ok(hr == S_OK, "QueryInterface(IConnectionPointContainer): hr = 0x%08lx\n", hr);
    if (!OleObject || !g_State.Document || !Persist || !Container)
        goto Release;

    CheckConnectionPoint(Container, IID_IDispatch, static_cast<IDispatch *>(&g_PlainSink), "IDispatch");
    CheckConnectionPoint(Container, IID_IPropertyNotifySink, static_cast<IPropertyNotifySink *>(&g_Sink), "IPropertyNotifySink");
    CheckConnectionPoint(Container, DIID_HTMLDocumentEvents, &g_DocEventsSink, "HTMLDocumentEvents");
    CheckConnectionPoint(Container, DIID_HTMLDocumentEvents2, &g_DocEvents2Sink, "HTMLDocumentEvents2");
    Point = (IConnectionPoint *)0xdeadbeef;
    hr = Container->FindConnectionPoint(IID_IOleObject, &Point);
    ok(hr == CONNECT_E_NOCONNECTION, "FindConnectionPoint(IOleObject): hr = 0x%08lx\n", hr);
    ok(Point == NULL, "FindConnectionPoint(IOleObject) returned %p\n", Point);
    hr = Container->EnumConnectionPoints(&Points);
    ok(hr == S_OK && Points, "EnumConnectionPoints: hr = 0x%08lx\n", hr);
    if (Points)
    {
        Point = NULL;
        Fetched = 0;
        hr = Points->Next(1, &Point, &Fetched);
        ok(hr == S_OK && Fetched == 1 && Point, "EnumConnectionPoints Next: hr = 0x%08lx, fetched %lu\n", hr, Fetched);
        if (Point)
            Point->Release();
        Points->Release();
    }

    hr = g_State.Document->get_parentWindow(&Window);
    ok(hr == S_OK && Window, "get_parentWindow: hr = 0x%08lx\n", hr);
    if (Window)
    {
        hr = Window->QueryInterface(IID_IConnectionPointContainer, (void **)&WindowContainer);
        ok(hr == S_OK, "window QueryInterface(IConnectionPointContainer): hr = 0x%08lx\n", hr);
        if (WindowContainer)
        {
            CheckConnectionPoint(WindowContainer, DIID_HTMLWindowEvents, &g_WindowEventsSink, "HTMLWindowEvents");
            CheckConnectionPoint(WindowContainer, DIID_HTMLWindowEvents2, &g_WindowEvents2Sink, "HTMLWindowEvents2");
            g_Events.WindowAdvised = TRUE;
        }
    }

    hr = OleObject->SetClientSite(&g_Site);
    ok(hr == S_OK, "SetClientSite: hr = 0x%08lx\n", hr);
    hr = Persist->InitNew();
    ok(hr == S_OK, "InitNew: hr = 0x%08lx\n", hr);
    Memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(g_Page) - 1);
    memcpy(GlobalLock(Memory), g_Page, sizeof(g_Page) - 1);
    GlobalUnlock(Memory);
    hr = CreateStreamOnHGlobal(Memory, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal: hr = 0x%08lx\n", hr);
    hr = Persist->Load(Stream);
    ok(hr == S_OK, "Load: hr = 0x%08lx\n", hr);
    Stream->Release();
    GetClientRect(g_State.Window, &Rect);
    hr = OleObject->DoVerb(OLEIVERB_SHOW, NULL, &g_Site, 0, g_State.Window, &Rect);
    ok(hr == S_OK, "DoVerb(OLEIVERB_SHOW): hr = 0x%08lx\n", hr);

    PumpUntil(EventsDone);

    ok(g_Events.DocEvents2ReadyState >= 1, "HTMLDocumentEvents2 onreadystatechange calls = %ld\n", g_Events.DocEvents2ReadyState);
    ok(g_Events.DocEvents2TypeMatches == g_Events.DocEvents2ReadyState,
       "HTMLDocumentEvents2 event objects of type readystatechange = %ld of %ld\n",
       g_Events.DocEvents2TypeMatches, g_Events.DocEvents2ReadyState);
    ok(g_Events.DocEventsReadyState >= 1, "HTMLDocumentEvents onreadystatechange calls = %ld\n", g_Events.DocEventsReadyState);
    ok(g_Events.DocEventsArgs == 0, "HTMLDocumentEvents passed arguments %ld times\n", g_Events.DocEventsArgs);
    ok(g_Events.WindowEvents2Load == 1, "HTMLWindowEvents2 onload calls = %ld\n", g_Events.WindowEvents2Load);
    ok(g_Events.WindowEvents2TypeMatches == 1, "HTMLWindowEvents2 load event objects = %ld\n", g_Events.WindowEvents2TypeMatches);
    ok(g_Events.WindowEventsLoad == 1, "HTMLWindowEvents onload calls = %ld\n", g_Events.WindowEventsLoad);

    hr = OleObject->Close(OLECLOSE_NOSAVE);
    ok(hr == S_OK, "Close: hr = 0x%08lx\n", hr);
    OleObject->SetClientSite(NULL);
Release:
    if (WindowContainer)
        WindowContainer->Release();
    if (Window)
        Window->Release();
    if (Container)
        Container->Release();
    if (Persist)
        Persist->Release();
    if (g_State.Document)
        g_State.Document->Release();
    g_State.Document = NULL;
    if (OleObject)
        OleObject->Release();
    Unknown->Release();
Destroy:
    DestroyHost();
Uninit:
    OleUninitialize();
}

static const char g_HostPage[] =
    "<html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\"><title>host objects</title>\r\n"
    "<script type=\"text/javascript\">\r\n"
    "function onLoaded() {\r\n"
    "  var d = window.external.Data;\r\n"
    "  var ids = [];\r\n"
    "  for (var e = new Enumerator(d.ids); !e.atEnd(); e.moveNext()) ids.push(e.item());\r\n"
    "  d.read(function (code, text) { document.getElementById('cb').innerHTML = code + ':' + text; return code + 1; }, 'GET', 'x');\r\n"
    "  document.getElementById('btn').attachEvent('onclick', function () {\r\n"
    "    document.getElementById('ae').innerHTML = window.event.type + ':' + (this === window ? 'w' : 'e'); });\r\n"
    "  document.getElementById('x').innerHTML = 'name=' + d.name + ';ids=' + ids.join(',') + ';json=' +\r\n"
    "    (JSON.stringify({ n: d.name }) === '{\"n\":\"nvidia\"}');\r\n"
    "  window.external.Ping('onload');\r\n"
    "}\r\n"
    "</script></head>\r\n"
    "<body onload=\"onLoaded()\"><div id=\"x\">static</div><div id=\"cb\">none</div><div id=\"ae\">none</div>"
    "<button id=\"btn\">b</button></body></html>\r\n";

#define HOSTDATA_NAME 1
#define HOSTDATA_IDS 2
#define HOSTDATA_READ 3

class CIdEnum : public IEnumVARIANT
{
public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv)
    {
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IEnumVARIANT))
            *ppv = static_cast<IEnumVARIANT *>(this);
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP Next(ULONG Count, VARIANT *Items, ULONG *Fetched)
    {
        static PCWSTR const Ids[] = { L"a", L"b", L"c" };
        ULONG Done = 0;

        while (Done < Count && m_Position < _countof(Ids))
        {
            V_VT(&Items[Done]) = VT_BSTR;
            V_BSTR(&Items[Done]) = SysAllocString(Ids[m_Position++]);
            Done++;
        }
        if (Fetched)
            *Fetched = Done;
        return Done == Count ? S_OK : S_FALSE;
    }
    STDMETHODIMP Skip(ULONG Count) { m_Position += Count; return S_OK; }
    STDMETHODIMP Reset() { m_Position = 0; return S_OK; }
    STDMETHODIMP Clone(IEnumVARIANT **Clone) { *Clone = NULL; return E_NOTIMPL; }

    ULONG m_Position = 0;
};

static CIdEnum g_IdEnum;

class CIdList : public IDispatch
{
public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv)
    {
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDispatch))
            *ppv = static_cast<IDispatch *>(this);
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP GetTypeInfoCount(UINT *Count) { *Count = 0; return S_OK; }
    STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo **Info) { *Info = NULL; return DISP_E_BADINDEX; }
    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *, UINT, LCID, DISPID *Ids) { Ids[0] = DISPID_UNKNOWN; return DISP_E_UNKNOWNNAME; }
    STDMETHODIMP Invoke(DISPID Id, REFIID, LCID, WORD, DISPPARAMS *, VARIANT *Result, EXCEPINFO *, UINT *)
    {
        if (Id != DISPID_NEWENUM || !Result)
            return DISP_E_MEMBERNOTFOUND;
        g_IdEnum.m_Position = 0;
        V_VT(Result) = VT_UNKNOWN;
        V_UNKNOWN(Result) = static_cast<IEnumVARIANT *>(&g_IdEnum);
        return S_OK;
    }
};

static CIdList g_IdList;

struct HOSTDATA_STATE
{
    LONG Reads;
    LONG BadFlags;
    IDispatch *Callback;
    HRESULT CallbackResult;
};

static HOSTDATA_STATE g_HostData;

class CHostData : public IDispatch
{
public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv)
    {
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDispatch))
            *ppv = static_cast<IDispatch *>(this);
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP GetTypeInfoCount(UINT *Count) { *Count = 1; return S_OK; }
    STDMETHODIMP GetTypeInfo(UINT Index, LCID, ITypeInfo **Info)
    {
        static PARAMDATA ReadParams[] = {
            { (OLECHAR *)L"callback", VT_DISPATCH }, { (OLECHAR *)L"method", VT_BSTR }, { (OLECHAR *)L"url", VT_BSTR }
        };
        static METHODDATA Methods[] = {
            { (OLECHAR *)L"name", NULL, HOSTDATA_NAME, 7, CC_STDCALL, 0, DISPATCH_PROPERTYGET, VT_BSTR },
            { (OLECHAR *)L"ids", NULL, HOSTDATA_IDS, 8, CC_STDCALL, 0, DISPATCH_PROPERTYGET, VT_DISPATCH },
            { (OLECHAR *)L"read", ReadParams, HOSTDATA_READ, 9, CC_STDCALL, 3, DISPATCH_METHOD, VT_EMPTY },
        };
        static INTERFACEDATA Data = { Methods, _countof(Methods) };
        HRESULT hr;

        *Info = NULL;
        if (Index)
            return DISP_E_BADINDEX;
        if (!m_Info)
        {
            hr = CreateDispTypeInfo(&Data, LOCALE_SYSTEM_DEFAULT, &m_Info);
            if (FAILED(hr))
                return hr;
        }
        m_Info->AddRef();
        *Info = m_Info;
        return S_OK;
    }
    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *Names, UINT Count, LCID, DISPID *Ids)
    {
        if (Count != 1)
            return E_INVALIDARG;
        if (!_wcsicmp(Names[0], L"name"))
            Ids[0] = HOSTDATA_NAME;
        else if (!_wcsicmp(Names[0], L"ids"))
            Ids[0] = HOSTDATA_IDS;
        else if (!_wcsicmp(Names[0], L"read"))
            Ids[0] = HOSTDATA_READ;
        else
        {
            Ids[0] = DISPID_UNKNOWN;
            return DISP_E_UNKNOWNNAME;
        }
        return S_OK;
    }
    STDMETHODIMP Invoke(DISPID Id, REFIID, LCID, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *, UINT *)
    {
        DISPPARAMS Args;
        VARIANT Arguments[2];

        switch (Id)
        {
            case HOSTDATA_NAME:
            case HOSTDATA_IDS:
                if (!(Flags & DISPATCH_PROPERTYGET) || !Result)
                {
                    g_HostData.BadFlags++;
                    return DISP_E_MEMBERNOTFOUND;
                }
                if (Id == HOSTDATA_NAME)
                {
                    V_VT(Result) = VT_BSTR;
                    V_BSTR(Result) = SysAllocString(L"nvidia");
                }
                else
                {
                    V_VT(Result) = VT_DISPATCH;
                    V_DISPATCH(Result) = &g_IdList;
                }
                return S_OK;
            case HOSTDATA_READ:
                if (!(Flags & DISPATCH_METHOD))
                {
                    g_HostData.BadFlags++;
                    return DISP_E_MEMBERNOTFOUND;
                }
                if (!Params || Params->cArgs != 3 || V_VT(&Params->rgvarg[2]) != VT_DISPATCH || !V_DISPATCH(&Params->rgvarg[2]))
                    return DISP_E_TYPEMISMATCH;
                g_HostData.Reads++;
                if (!g_HostData.Callback)
                {
                    g_HostData.Callback = V_DISPATCH(&Params->rgvarg[2]);
                    g_HostData.Callback->AddRef();
                }
                V_VT(&Arguments[1]) = VT_I4;
                V_I4(&Arguments[1]) = 200;
                V_VT(&Arguments[0]) = VT_BSTR;
                V_BSTR(&Arguments[0]) = SysAllocString(L"body");
                Args.rgvarg = Arguments;
                Args.rgdispidNamedArgs = NULL;
                Args.cArgs = 2;
                Args.cNamedArgs = 0;
                g_HostData.CallbackResult = V_DISPATCH(&Params->rgvarg[2])->Invoke(
                    DISPID_VALUE, IID_NULL, LOCALE_SYSTEM_DEFAULT, DISPATCH_METHOD, &Args, NULL, NULL, NULL);
                VariantClear(&Arguments[0]);
                if (Result)
                    VariantInit(Result);
                return S_OK;
        }
        return DISP_E_MEMBERNOTFOUND;
    }

private:
    ITypeInfo *m_Info = NULL;
};

static CHostData g_HostDataObject;

static VOID
CheckElementText(IHTMLDocument3 *Document, PCWSTR Id, PCWSTR Expected)
{
    IHTMLElement *Element = NULL;
    BSTR Name = SysAllocString(Id);
    BSTR Value = NULL;
    HRESULT hr;

    hr = Document->getElementById(Name, &Element);
    ok(hr == S_OK && Element, "getElementById(%s): hr = 0x%08lx\n", wine_dbgstr_w(Id), hr);
    if (Element)
    {
        hr = Element->get_innerHTML(&Value);
        ok(hr == S_OK, "get_innerHTML(%s): hr = 0x%08lx\n", wine_dbgstr_w(Id), hr);
        ok(Value && !wcscmp(Value, Expected), "%s = %s, expected %s\n", wine_dbgstr_w(Id), wine_dbgstr_w(Value),
           wine_dbgstr_w(Expected));
        SysFreeString(Value);
        Element->Release();
    }
    SysFreeString(Name);
}

START_TEST(HTMLDocumentExternalObjects)
{
    IUnknown *Unknown = NULL;
    IOleObject *OleObject = NULL;
    IPersistStreamInit *Persist = NULL;
    IHTMLDocument3 *Document3 = NULL;
    IHTMLElement *Button = NULL;
    IStream *Stream = NULL;
    HGLOBAL Memory;
    DISPPARAMS Args;
    VARIANT Arguments[2], Result;
    BSTR Name;
    RECT Rect;
    HRESULT hr;

    ZeroMemory(&g_HostData, sizeof(g_HostData));
    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize: hr = 0x%08lx\n", hr);
    if (!CreateHost())
        goto Uninit;

    hr = CoCreateInstance(CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, IID_IUnknown, (void **)&Unknown);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument): hr = 0x%08lx\n", hr);
    if (FAILED(hr))
        goto Destroy;
    Unknown->QueryInterface(IID_IOleObject, (void **)&OleObject);
    Unknown->QueryInterface(IID_IHTMLDocument2, (void **)&g_State.Document);
    Unknown->QueryInterface(IID_IHTMLDocument3, (void **)&Document3);
    Unknown->QueryInterface(IID_IPersistStreamInit, (void **)&Persist);
    if (!OleObject || !g_State.Document || !Document3 || !Persist)
        goto Release;

    hr = OleObject->SetClientSite(&g_Site);
    ok(hr == S_OK, "SetClientSite: hr = 0x%08lx\n", hr);
    hr = Advise(Unknown, IID_IPropertyNotifySink, static_cast<IPropertyNotifySink *>(&g_Sink));
    ok(hr == S_OK, "Advise(IPropertyNotifySink): hr = 0x%08lx\n", hr);
    hr = Persist->InitNew();
    ok(hr == S_OK, "InitNew: hr = 0x%08lx\n", hr);
    Memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(g_HostPage) - 1);
    memcpy(GlobalLock(Memory), g_HostPage, sizeof(g_HostPage) - 1);
    GlobalUnlock(Memory);
    hr = CreateStreamOnHGlobal(Memory, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal: hr = 0x%08lx\n", hr);
    hr = Persist->Load(Stream);
    ok(hr == S_OK, "Load: hr = 0x%08lx\n", hr);
    Stream->Release();
    GetClientRect(g_State.Window, &Rect);
    hr = OleObject->DoVerb(OLEIVERB_SHOW, NULL, &g_Site, 0, g_State.Window, &Rect);
    ok(hr == S_OK, "DoVerb(OLEIVERB_SHOW): hr = 0x%08lx\n", hr);

    PumpUntil(DocumentDone);

    ok(g_HostData.Reads == 1, "read calls = %ld\n", g_HostData.Reads);
    ok(g_HostData.BadFlags == 0, "host members invoked with the wrong flags %ld times\n", g_HostData.BadFlags);
    ok(g_HostData.CallbackResult == S_OK, "callback during read: hr = 0x%08lx\n", g_HostData.CallbackResult);
    CheckElementText(Document3, L"x", L"name=nvidia;ids=a,b,c;json=true");
    CheckElementText(Document3, L"cb", L"200:body");

    ok(g_HostData.Callback != NULL, "read kept no callback\n");
    if (g_HostData.Callback)
    {
        V_VT(&Arguments[1]) = VT_I4;
        V_I4(&Arguments[1]) = 201;
        V_VT(&Arguments[0]) = VT_BSTR;
        V_BSTR(&Arguments[0]) = SysAllocString(L"late");
        Args.rgvarg = Arguments;
        Args.rgdispidNamedArgs = NULL;
        Args.cArgs = 2;
        Args.cNamedArgs = 0;
        VariantInit(&Result);
        hr = g_HostData.Callback->Invoke(DISPID_VALUE, IID_NULL, LOCALE_SYSTEM_DEFAULT, DISPATCH_METHOD, &Args, &Result,
                                         NULL, NULL);
        ok(hr == S_OK, "callback Invoke: hr = 0x%08lx\n", hr);
        hr = VariantChangeType(&Result, &Result, 0, VT_I4);
        ok(hr == S_OK && V_I4(&Result) == 202, "callback returned %ld\n", V_I4(&Result));
        VariantClear(&Arguments[0]);
        VariantClear(&Result);
        CheckElementText(Document3, L"cb", L"201:late");
        g_HostData.Callback->Release();
        g_HostData.Callback = NULL;
    }

    Name = SysAllocString(L"btn");
    hr = Document3->getElementById(Name, &Button);
    SysFreeString(Name);
    ok(hr == S_OK && Button, "getElementById(btn): hr = 0x%08lx\n", hr);
    if (Button)
    {
        hr = Button->click();
        ok(hr == S_OK, "click: hr = 0x%08lx\n", hr);
        Button->Release();
        CheckElementText(Document3, L"ae", L"click:w");
    }

    hr = OleObject->Close(OLECLOSE_NOSAVE);
    ok(hr == S_OK, "Close: hr = 0x%08lx\n", hr);
    OleObject->SetClientSite(NULL);
Release:
    if (Persist)
        Persist->Release();
    if (Document3)
        Document3->Release();
    if (g_State.Document)
        g_State.Document->Release();
    g_State.Document = NULL;
    if (OleObject)
        OleObject->Release();
    if (Unknown)
        Unknown->Release();
Destroy:
    DestroyHost();
Uninit:
    OleUninitialize();
}

static IDispatch *
HostDataObject(VOID)
{
    return &g_HostDataObject;
}

static const char g_DomPage[] =
    "<html><head><title>dom page</title></head>\r\n"
    "<body onload=\"window.external.Inspect(document.getElementById('d1')); window.external.Ping('onload')\"><div id=\"d1\" class=\"c1\">one<span id=\"s1\">two</span></div>"
    "<a id=\"a1\" href=\"http://example.invalid/x\">link</a><input id=\"i1\" value=\"v\"></body></html>\r\n";

static IHTMLElement *
FindElement(IHTMLDocument3 *Document, PCWSTR Id)
{
    IHTMLElement *Element = NULL;
    BSTR Name = SysAllocString(Id);
    HRESULT hr;

    hr = Document->getElementById(Name, &Element);
    ok(hr == S_OK && Element, "getElementById(%s): hr = 0x%08lx\n", wine_dbgstr_w(Id), hr);
    SysFreeString(Name);
    return Element;
}

static VOID
CheckString(HRESULT hr, BSTR Value, PCWSTR Expected, PCSTR What)
{
    ok(hr == S_OK, "%s: hr = 0x%08lx\n", What, hr);
    ok(Value && !wcscmp(Value, Expected), "%s = %s, expected %s\n", What, wine_dbgstr_w(Value), wine_dbgstr_w(Expected));
    SysFreeString(Value);
}

static VOID
CheckDomDocument(IHTMLDocument2 *Document)
{
    IHTMLDocument5 *Document5 = NULL;
    IHTMLDocument7 *Document7 = NULL;
    IHTMLWindow2 *Window = NULL;
    IHTMLWindow2 *View = NULL;
    IHTMLElementCollection *All = NULL;
    BSTR Value = NULL;
    LONG Length = -1;
    HRESULT hr;

    CheckQueryInterface(Document, IID_IHTMLDocument4, TRUE, "IHTMLDocument4");
    CheckQueryInterface(Document, IID_IHTMLDocument5, TRUE, "IHTMLDocument5");
    CheckQueryInterface(Document, IID_IHTMLDocument6, TRUE, "IHTMLDocument6");
    CheckQueryInterface(Document, IID_IHTMLDocument7, TRUE, "IHTMLDocument7");

    hr = Document->QueryInterface(IID_IHTMLDocument5, (void **)&Document5);
    if (SUCCEEDED(hr))
    {
        hr = Document5->get_compatMode(&Value);
        CheckString(hr, Value, L"BackCompat", "IHTMLDocument5::get_compatMode");
        Document5->Release();
    }

    hr = Document->get_parentWindow(&Window);
    ok(hr == S_OK && Window, "get_parentWindow: hr = 0x%08lx\n", hr);
    hr = Document->QueryInterface(IID_IHTMLDocument7, (void **)&Document7);
    if (SUCCEEDED(hr))
    {
        hr = Document7->get_defaultView(&View);
        ok(hr == S_OK && View, "IHTMLDocument7::get_defaultView: hr = 0x%08lx\n", hr);
        ok(SameObject(View, Window), "defaultView is not the parent window\n");
        if (View)
            View->Release();
        Document7->Release();
    }
    if (Window)
    {
        CheckQueryInterface(Window, IID_IHTMLWindow3, TRUE, "IHTMLWindow3");
        CheckQueryInterface(Window, IID_IHTMLWindow4, TRUE, "IHTMLWindow4");
        CheckQueryInterface(Window, IID_IHTMLWindow5, TRUE, "IHTMLWindow5");
        CheckQueryInterface(Window, IID_IHTMLWindow6, TRUE, "IHTMLWindow6");
        CheckQueryInterface(Window, IID_IHTMLWindow7, TRUE, "IHTMLWindow7");
        Window->Release();
    }

    hr = Document->get_all(&All);
    ok(hr == S_OK && All, "get_all: hr = 0x%08lx\n", hr);
    if (All)
    {
        hr = All->get_length(&Length);
        ok(hr == S_OK && Length == 8, "all.length = %ld, hr = 0x%08lx\n", Length, hr);
        All->Release();
    }
}

static VOID
CheckDomElements(IHTMLDocument3 *Document)
{
    IHTMLElement *Div = FindElement(Document, L"d1");
    IHTMLElement *Again = FindElement(Document, L"d1");
    IHTMLElement *Anchor = FindElement(Document, L"a1");
    IHTMLElement *Input = FindElement(Document, L"i1");
    IHTMLElement2 *Div2 = NULL;
    IHTMLDOMNode *Node = NULL;
    IDispatch *Children = NULL;
    IHTMLDOMChildrenCollection *ChildList = NULL;
    IHTMLElementCollection *Spans = NULL;
    IHTMLAnchorElement *Link = NULL;
    IHTMLInputElement *Field = NULL;
    IDispatch *Item = NULL;
    IHTMLElement *Span = NULL;
    VARIANT Name, Index, Result;
    DISPPARAMS NoArgs = { NULL, NULL, 0, 0 };
    LPOLESTR Member = (LPOLESTR)L"innerText";
    DISPID Id = DISPID_UNKNOWN;
    BSTR Value = NULL;
    LONG Number = -1;
    HRESULT hr;

    ok(SameObject(Div, Again), "getElementById returned two objects for one element\n");
    if (Div)
    {
        hr = Div->get_tagName(&Value);
        CheckString(hr, Value, L"DIV", "IHTMLElement::get_tagName");
        hr = Div->get_innerText(&Value);
        CheckString(hr, Value, L"onetwo", "IHTMLElement::get_innerText");

        hr = Div->QueryInterface(IID_IHTMLDOMNode, (void **)&Node);
        ok(hr == S_OK, "QI(IHTMLDOMNode): hr = 0x%08lx\n", hr);
        if (Node)
        {
            hr = Node->get_nodeType(&Number);
            ok(hr == S_OK && Number == 1, "nodeType = %ld, hr = 0x%08lx\n", Number, hr);
            hr = Node->get_childNodes(&Children);
            ok(hr == S_OK && Children, "get_childNodes: hr = 0x%08lx\n", hr);
            if (Children)
            {
                hr = Children->QueryInterface(IID_IHTMLDOMChildrenCollection, (void **)&ChildList);
                ok(hr == S_OK, "QI(IHTMLDOMChildrenCollection): hr = 0x%08lx\n", hr);
                if (ChildList)
                {
                    Number = -1;
                    hr = ChildList->get_length(&Number);
                    ok(hr == S_OK && Number == 2, "childNodes.length = %ld, hr = 0x%08lx\n", Number, hr);
                    ChildList->Release();
                }
                Children->Release();
            }
            Node->Release();
        }

        hr = Div->QueryInterface(IID_IHTMLElement2, (void **)&Div2);
        ok(hr == S_OK, "QI(IHTMLElement2): hr = 0x%08lx\n", hr);
        if (Div2)
        {
            Value = SysAllocString(L"span");
            hr = Div2->getElementsByTagName(Value, &Spans);
            SysFreeString(Value);
            ok(hr == S_OK && Spans, "getElementsByTagName(span): hr = 0x%08lx\n", hr);
            if (Spans)
            {
                Number = -1;
                hr = Spans->get_length(&Number);
                ok(hr == S_OK && Number == 1, "span count = %ld, hr = 0x%08lx\n", Number, hr);
                V_VT(&Name) = VT_I4;
                V_I4(&Name) = 0;
                V_VT(&Index) = VT_EMPTY;
                hr = Spans->item(Name, Index, &Item);
                ok(hr == S_OK && Item, "item(0): hr = 0x%08lx\n", hr);
                if (Item)
                {
                    Item->QueryInterface(IID_IHTMLElement, (void **)&Span);
                    ok(Span != NULL, "item(0) is not an element\n");
                    if (Span)
                    {
                        hr = Span->get_id(&Value);
                        CheckString(hr, Value, L"s1", "item(0).id");
                        Span->Release();
                    }
                    Item->Release();
                }
                Spans->Release();
            }
            Div2->Release();
        }

        hr = Div->GetIDsOfNames(IID_NULL, &Member, 1, LOCALE_SYSTEM_DEFAULT, &Id);
        ok(hr == S_OK, "GetIDsOfNames(innerText): hr = 0x%08lx\n", hr);
        VariantInit(&Result);
        hr = Div->Invoke(Id, IID_NULL, LOCALE_SYSTEM_DEFAULT, DISPATCH_PROPERTYGET, &NoArgs, &Result, NULL, NULL);
        ok(hr == S_OK && V_VT(&Result) == VT_BSTR && !wcscmp(V_BSTR(&Result), L"onetwo"),
           "Invoke(innerText): hr = 0x%08lx, vt %u\n", hr, V_VT(&Result));
        VariantClear(&Result);
    }
    if (Anchor)
    {
        hr = Anchor->QueryInterface(IID_IHTMLAnchorElement, (void **)&Link);
        ok(hr == S_OK, "QI(IHTMLAnchorElement): hr = 0x%08lx\n", hr);
        if (Link)
        {
            hr = Link->get_href(&Value);
            CheckString(hr, Value, L"http://example.invalid/x", "IHTMLAnchorElement::get_href");
            Link->Release();
        }
    }
    if (Input)
    {
        hr = Input->QueryInterface(IID_IHTMLInputElement, (void **)&Field);
        ok(hr == S_OK, "QI(IHTMLInputElement): hr = 0x%08lx\n", hr);
        if (Field)
        {
            hr = Field->get_value(&Value);
            CheckString(hr, Value, L"v", "IHTMLInputElement::get_value");
            Field->Release();
        }
    }
    if (Div)
        Div->Release();
    if (Again)
        Again->Release();
    if (Anchor)
        Anchor->Release();
    if (Input)
        Input->Release();
}

START_TEST(HTMLDocumentDom)
{
    IUnknown *Unknown = NULL;
    IOleObject *OleObject = NULL;
    IPersistStreamInit *Persist = NULL;
    IHTMLDocument3 *Document3 = NULL;
    IStream *Stream = NULL;
    HGLOBAL Memory;
    RECT Rect;
    HRESULT hr;

    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize: hr = 0x%08lx\n", hr);
    if (!CreateHost())
        goto Uninit;

    hr = CoCreateInstance(CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, IID_IUnknown, (void **)&Unknown);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument): hr = 0x%08lx\n", hr);
    if (FAILED(hr))
        goto Destroy;
    Unknown->QueryInterface(IID_IOleObject, (void **)&OleObject);
    Unknown->QueryInterface(IID_IHTMLDocument2, (void **)&g_State.Document);
    Unknown->QueryInterface(IID_IHTMLDocument3, (void **)&Document3);
    Unknown->QueryInterface(IID_IPersistStreamInit, (void **)&Persist);
    if (!OleObject || !g_State.Document || !Document3 || !Persist)
        goto Release;

    hr = OleObject->SetClientSite(&g_Site);
    ok(hr == S_OK, "SetClientSite: hr = 0x%08lx\n", hr);
    hr = Advise(Unknown, IID_IPropertyNotifySink, static_cast<IPropertyNotifySink *>(&g_Sink));
    ok(hr == S_OK, "Advise(IPropertyNotifySink): hr = 0x%08lx\n", hr);
    hr = Persist->InitNew();
    ok(hr == S_OK, "InitNew: hr = 0x%08lx\n", hr);
    Memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(g_DomPage) - 1);
    memcpy(GlobalLock(Memory), g_DomPage, sizeof(g_DomPage) - 1);
    GlobalUnlock(Memory);
    hr = CreateStreamOnHGlobal(Memory, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal: hr = 0x%08lx\n", hr);
    hr = Persist->Load(Stream);
    ok(hr == S_OK, "Load: hr = 0x%08lx\n", hr);
    Stream->Release();
    GetClientRect(g_State.Window, &Rect);
    hr = OleObject->DoVerb(OLEIVERB_SHOW, NULL, &g_Site, 0, g_State.Window, &Rect);
    ok(hr == S_OK, "DoVerb(OLEIVERB_SHOW): hr = 0x%08lx\n", hr);

    PumpUntil(DocumentDone);

    ok(!wcscmp(g_State.Inspected, L"DIV"), "host saw tag %s during an external call\n", wine_dbgstr_w(g_State.Inspected));
    CheckDomDocument(g_State.Document);
    CheckDomElements(Document3);

    hr = OleObject->Close(OLECLOSE_NOSAVE);
    ok(hr == S_OK, "Close: hr = 0x%08lx\n", hr);
    OleObject->SetClientSite(NULL);
Release:
    if (Persist)
        Persist->Release();
    if (Document3)
        Document3->Release();
    if (g_State.Document)
        g_State.Document->Release();
    g_State.Document = NULL;
    if (OleObject)
        OleObject->Release();
    if (Unknown)
        Unknown->Release();
Destroy:
    DestroyHost();
Uninit:
    OleUninitialize();
}

static const char g_ReentryPage[] =
    "<html><head><title>reentry</title></head>\r\n"
    "<body onload=\"window.external.Touch(); window.external.Ping('onload')\"><div id=\"x\">static</div></body></html>\r\n";


static BOOL
DocumentComplete(VOID)
{
    BSTR State = NULL;
    BOOL Complete;

    if (FAILED(g_State.Document->get_readyState(&State)) || !State)
        return FALSE;
    Complete = !wcscmp(State, L"complete");
    SysFreeString(State);
    return Complete;
}

static VOID
TouchDom(ULONG Context)
{
    IHTMLElement *Body = NULL;
    IHTMLWindow2 *Window = NULL;
    BSTR Tag = NULL, Code, Language;
    VARIANT Result;

    if (!g_State.Document)
        return;
    g_Reentry.Calls[Context]++;
    if (SUCCEEDED(g_State.Document->get_body(&Body)) && Body)
    {
        if (SUCCEEDED(Body->get_tagName(&Tag)) && Tag && !wcscmp(Tag, L"BODY"))
            g_Reentry.Bodies[Context]++;
        SysFreeString(Tag);
        Body->Release();
    }
    if (SUCCEEDED(g_State.Document->get_parentWindow(&Window)) && Window)
    {
        Code = SysAllocString(L"window.__touched = (window.__touched || 0) + 1;");
        Language = SysAllocString(L"JavaScript");
        VariantInit(&Result);
        if (Window->execScript(Code, Language, &Result) == S_OK)
        {
            g_Reentry.Scripts[Context]++;
            g_Reentry.ScriptTotal++;
        }
        VariantClear(&Result);
        SysFreeString(Language);
        SysFreeString(Code);
        Window->Release();
    }
}

class CReentrySink : public IDispatch, public IPropertyNotifySink
{
public:
    VOID SetIid(REFIID Iid) { m_Iid = Iid; }
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv)
    {
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IPropertyNotifySink))
            *ppv = static_cast<IPropertyNotifySink *>(this);
        else if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDispatch) || IsEqualIID(riid, m_Iid))
            *ppv = static_cast<IDispatch *>(this);
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP GetTypeInfoCount(UINT *Count) { *Count = 0; return S_OK; }
    STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo **Info) { *Info = NULL; return E_NOTIMPL; }
    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *, UINT, LCID, DISPID *) { return E_NOTIMPL; }
    STDMETHODIMP Invoke(DISPID Id, REFIID, LCID, WORD, DISPPARAMS *, VARIANT *, EXCEPINFO *, UINT *)
    {
        if (IsEqualIID(m_Iid, DIID_HTMLDocumentEvents2) && Id == DISPID_HTMLDOCUMENTEVENTS2_ONREADYSTATECHANGE)
        {
            if (DocumentComplete())
                TouchDom(REENTRY_DOCUMENT_EVENTS);
        }
        else if (IsEqualIID(m_Iid, DIID_HTMLWindowEvents2) && Id == DISPID_HTMLWINDOWEVENTS2_ONLOAD)
        {
            TouchDom(REENTRY_WINDOW_LOAD);
            g_Reentry.WindowLoad = TRUE;
        }
        return S_OK;
    }
    STDMETHODIMP OnChanged(DISPID Id)
    {
        if (Id == DISPID_READYSTATE && g_State.Document && DocumentComplete())
        {
            TouchDom(REENTRY_PROPERTY_NOTIFY);
            g_Reentry.Complete = TRUE;
        }
        return S_OK;
    }
    STDMETHODIMP OnRequestEdit(DISPID) { return S_OK; }

private:
    IID m_Iid = {};
};

static CReentrySink g_ReentryNotify;
static CReentrySink g_ReentryDocument;
static CReentrySink g_ReentryWindow;

static BOOL
ReentryDone(VOID)
{
    return g_Reentry.Complete && g_Reentry.WindowLoad && g_State.OnloadCalled;
}

START_TEST(HTMLDocumentReentry)
{
    static const PCSTR Names[REENTRY_CONTEXTS] = { "IPropertyNotifySink::OnChanged", "HTMLDocumentEvents2 onreadystatechange",
                                                   "HTMLWindowEvents2 onload", "window.external" };
    IUnknown *Unknown = NULL;
    IOleObject *OleObject = NULL;
    IPersistStreamInit *Persist = NULL;
    IHTMLWindow2 *Window = NULL;
    IStream *Stream = NULL;
    HGLOBAL Memory;
    WCHAR Expected[32];
    BSTR Title = NULL, Code, Language;
    VARIANT Result;
    RECT Rect;
    ULONG Context;
    HRESULT hr;

    ZeroMemory(&g_Reentry, sizeof(g_Reentry));
    g_ReentryNotify.SetIid(IID_IPropertyNotifySink);
    g_ReentryDocument.SetIid(DIID_HTMLDocumentEvents2);
    g_ReentryWindow.SetIid(DIID_HTMLWindowEvents2);
    hr = OleInitialize(NULL);
    ok(hr == S_OK, "OleInitialize: hr = 0x%08lx\n", hr);
    if (!CreateHost())
        goto Uninit;

    hr = CoCreateInstance(CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, IID_IUnknown, (void **)&Unknown);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument): hr = 0x%08lx\n", hr);
    if (FAILED(hr))
        goto Destroy;
    Unknown->QueryInterface(IID_IOleObject, (void **)&OleObject);
    Unknown->QueryInterface(IID_IHTMLDocument2, (void **)&g_State.Document);
    Unknown->QueryInterface(IID_IPersistStreamInit, (void **)&Persist);
    if (!OleObject || !g_State.Document || !Persist)
        goto Release;

    hr = OleObject->SetClientSite(&g_Site);
    ok(hr == S_OK, "SetClientSite: hr = 0x%08lx\n", hr);
    hr = Advise(Unknown, IID_IPropertyNotifySink, static_cast<IPropertyNotifySink *>(&g_ReentryNotify));
    ok(hr == S_OK, "Advise(IPropertyNotifySink): hr = 0x%08lx\n", hr);
    hr = Advise(Unknown, DIID_HTMLDocumentEvents2, static_cast<IDispatch *>(&g_ReentryDocument));
    ok(hr == S_OK, "Advise(HTMLDocumentEvents2): hr = 0x%08lx\n", hr);
    hr = g_State.Document->get_parentWindow(&Window);
    ok(hr == S_OK && Window, "get_parentWindow: hr = 0x%08lx\n", hr);
    if (Window)
    {
        hr = Advise(Window, DIID_HTMLWindowEvents2, static_cast<IDispatch *>(&g_ReentryWindow));
        ok(hr == S_OK, "Advise(HTMLWindowEvents2): hr = 0x%08lx\n", hr);
    }
    hr = Persist->InitNew();
    ok(hr == S_OK, "InitNew: hr = 0x%08lx\n", hr);
    Memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(g_ReentryPage) - 1);
    memcpy(GlobalLock(Memory), g_ReentryPage, sizeof(g_ReentryPage) - 1);
    GlobalUnlock(Memory);
    hr = CreateStreamOnHGlobal(Memory, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal: hr = 0x%08lx\n", hr);
    hr = Persist->Load(Stream);
    ok(hr == S_OK, "Load: hr = 0x%08lx\n", hr);
    Stream->Release();
    GetClientRect(g_State.Window, &Rect);
    hr = OleObject->DoVerb(OLEIVERB_SHOW, NULL, &g_Site, 0, g_State.Window, &Rect);
    ok(hr == S_OK, "DoVerb(OLEIVERB_SHOW): hr = 0x%08lx\n", hr);

    PumpUntil(ReentryDone);

    for (Context = 0; Context < REENTRY_CONTEXTS; Context++)
    {
        ok(g_Reentry.Calls[Context] >= 1, "%s: host never called back into the document\n", Names[Context]);
        ok(g_Reentry.Bodies[Context] == g_Reentry.Calls[Context], "%s: body read %ld of %ld times\n",
           Names[Context], g_Reentry.Bodies[Context], g_Reentry.Calls[Context]);
        ok(g_Reentry.Scripts[Context] == g_Reentry.Calls[Context], "%s: execScript ran %ld of %ld times\n",
           Names[Context], g_Reentry.Scripts[Context], g_Reentry.Calls[Context]);
    }
    if (Window)
    {
        Code = SysAllocString(L"document.title = 'touched ' + window.__touched;");
        Language = SysAllocString(L"JavaScript");
        VariantInit(&Result);
        hr = Window->execScript(Code, Language, &Result);
        ok(hr == S_OK, "execScript: hr = 0x%08lx\n", hr);
        VariantClear(&Result);
        SysFreeString(Language);
        SysFreeString(Code);
        hr = g_State.Document->get_title(&Title);
        ok(hr == S_OK, "get_title: hr = 0x%08lx\n", hr);
        _snwprintf(Expected, 32, L"touched %ld", g_Reentry.ScriptTotal);
        CheckBstr(Title, Expected, "title after the nested scripts");
        SysFreeString(Title);
    }

    hr = OleObject->Close(OLECLOSE_NOSAVE);
    ok(hr == S_OK, "Close: hr = 0x%08lx\n", hr);
    OleObject->SetClientSite(NULL);
Release:
    if (Window)
        Window->Release();
    if (Persist)
        Persist->Release();
    if (g_State.Document)
        g_State.Document->Release();
    g_State.Document = NULL;
    if (OleObject)
        OleObject->Release();
    Unknown->Release();
Destroy:
    DestroyHost();
Uninit:
    OleUninitialize();
}
