/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The legacy event object of the onstorage handler of a document: it answers IHTMLEventObj and
 *              IHTMLEventObj5 and no IDOMStorageEvent, its url is the address of the page and takes a new one
 *              (events.c test_storage_event, which reads the url after get_url answered S_OK)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <dispex.h>
#include <mshtml.h>
#include <urlmon.h>

static const CLSID CLSID_FakeHttp = { 0x51c2a7e9, 0x3d64, 0x4b1a, { 0x8c, 0x25, 0x7e, 0x91, 0xf4, 0x30, 0xaa, 0x62 } };
static const CHAR Page[] =
    "<html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=9\"></head><body>storage</body></html>";
static const WCHAR PageUrl[] = L"http://www.lntweb.test/storage.html";

static VOID Pump(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static LONG ReadyState(IUnknown *Document)
{
    DISPPARAMS NoArgs = { NULL, NULL, 0, 0 };
    IDispatch *Dispatch = NULL;
    VARIANT Value;
    LONG State = -1;

    if (FAILED(IUnknown_QueryInterface(Document, &IID_IDispatch, (VOID **)&Dispatch)))
        return -1;
    VariantInit(&Value);
    if (SUCCEEDED(IDispatch_Invoke(Dispatch, DISPID_READYSTATE, &IID_NULL, LOCALE_SYSTEM_DEFAULT, DISPATCH_PROPERTYGET,
                                   &NoArgs, &Value, NULL, NULL)) && V_VT(&Value) == VT_I4)
        State = V_I4(&Value);
    VariantClear(&Value);
    IDispatch_Release(Dispatch);
    return State;
}

static VOID WaitComplete(IUnknown *Document)
{
    for (;;)
    {
        Pump();
        if (ReadyState(Document) == READYSTATE_COMPLETE)
            return;
        MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
}

static VOID LoadUrl(IHTMLDocument2 *Document, LPCWSTR Url)
{
    IPersistMoniker *Persist = NULL;
    IMoniker *Moniker = NULL;
    HRESULT hr;

    hr = CreateURLMoniker(NULL, Url, &Moniker);
    ok(hr == S_OK, "CreateURLMoniker(%ls) returned %08lx\n", Url, hr);
    IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&Persist);
    if (Persist && Moniker)
    {
        hr = IPersistMoniker_Load(Persist, FALSE, Moniker, NULL, 0);
        ok(hr == S_OK, "IPersistMoniker::Load(%ls) returned %08lx\n", Url, hr);
    }
    if (Moniker)
        IMoniker_Release(Moniker);
    if (Persist)
        IPersistMoniker_Release(Persist);
    WaitComplete((IUnknown *)Document);
}

/* ---------------- a fake http: protocol, so the documents have an http origin ---------------- */

typedef struct
{
    IInternetProtocol IInternetProtocol;
    LONG Refs;
    ULONG Offset;
} FAKE_PROTOCOL;

static HRESULT WINAPI ProtocolQI(IInternetProtocol *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IInternetProtocolRoot) || IsEqualIID(Iid, &IID_IInternetProtocol))
    {
        *Object = iface;
        IInternetProtocol_AddRef(iface);
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI ProtocolAddRef(IInternetProtocol *iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocol)->Refs);
}
static ULONG WINAPI ProtocolRelease(IInternetProtocol *iface)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocol);
    LONG Refs = InterlockedDecrement(&This->Refs);

    if (!Refs)
        HeapFree(GetProcessHeap(), 0, This);
    return Refs;
}
static HRESULT WINAPI ProtocolStart(IInternetProtocol *iface, LPCWSTR Url, IInternetProtocolSink *Sink,
                                    IInternetBindInfo *BindInfo, DWORD Flags, HANDLE_PTR Reserved)
{
    IInternetProtocolSink_ReportProgress(Sink, BINDSTATUS_MIMETYPEAVAILABLE, L"text/html");
    IInternetProtocolSink_ReportData(Sink, BSCF_FIRSTDATANOTIFICATION | BSCF_LASTDATANOTIFICATION | BSCF_DATAFULLYAVAILABLE,
                                     sizeof(Page) - 1, sizeof(Page) - 1);
    IInternetProtocolSink_ReportResult(Sink, S_OK, 0, NULL);
    return S_OK;
}
static HRESULT WINAPI ProtocolContinue(IInternetProtocol *iface, PROTOCOLDATA *Data) { return S_OK; }
static HRESULT WINAPI ProtocolAbort(IInternetProtocol *iface, HRESULT Reason, DWORD Options) { return S_OK; }
static HRESULT WINAPI ProtocolTerminate(IInternetProtocol *iface, DWORD Options) { return S_OK; }
static HRESULT WINAPI ProtocolSuspend(IInternetProtocol *iface) { return E_NOTIMPL; }
static HRESULT WINAPI ProtocolResume(IInternetProtocol *iface) { return E_NOTIMPL; }
static HRESULT WINAPI ProtocolRead(IInternetProtocol *iface, VOID *Buffer, ULONG Size, ULONG *Read)
{
    FAKE_PROTOCOL *This = CONTAINING_RECORD(iface, FAKE_PROTOCOL, IInternetProtocol);
    ULONG Count = min(Size, sizeof(Page) - 1 - This->Offset);

    memcpy(Buffer, Page + This->Offset, Count);
    This->Offset += Count;
    if (Read)
        *Read = Count;
    return Count ? S_OK : S_FALSE;
}
static HRESULT WINAPI ProtocolSeek(IInternetProtocol *iface, LARGE_INTEGER Move, DWORD Origin, ULARGE_INTEGER *New) { return E_NOTIMPL; }
static HRESULT WINAPI ProtocolLock(IInternetProtocol *iface, DWORD Options) { return S_OK; }
static HRESULT WINAPI ProtocolUnlock(IInternetProtocol *iface) { return S_OK; }

static const IInternetProtocolVtbl ProtocolVtbl = {
    ProtocolQI, ProtocolAddRef, ProtocolRelease, ProtocolStart, ProtocolContinue, ProtocolAbort, ProtocolTerminate,
    ProtocolSuspend, ProtocolResume, ProtocolRead, ProtocolSeek, ProtocolLock, ProtocolUnlock
};

static HRESULT WINAPI FactoryQI(IClassFactory *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IClassFactory))
    {
        *Object = iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI FactoryAddRef(IClassFactory *iface) { return 2; }
static ULONG WINAPI FactoryRelease(IClassFactory *iface) { return 1; }
static HRESULT WINAPI FactoryCreate(IClassFactory *iface, IUnknown *Outer, REFIID Iid, VOID **Object)
{
    FAKE_PROTOCOL *Protocol;
    HRESULT hr;

    *Object = NULL;
    if (Outer)
        return CLASS_E_NOAGGREGATION;
    Protocol = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Protocol));
    if (!Protocol)
        return E_OUTOFMEMORY;
    Protocol->IInternetProtocol.lpVtbl = &ProtocolVtbl;
    Protocol->Refs = 1;
    hr = IInternetProtocol_QueryInterface(&Protocol->IInternetProtocol, Iid, Object);
    IInternetProtocol_Release(&Protocol->IInternetProtocol);
    return hr;
}
static HRESULT WINAPI FactoryLock(IClassFactory *iface, BOOL Lock) { return S_OK; }

static const IClassFactoryVtbl FactoryVtbl = { FactoryQI, FactoryAddRef, FactoryRelease, FactoryCreate, FactoryLock };
static IClassFactory g_Factory = { &FactoryVtbl };

/* ---------------- the onstorage handler of the document ---------------- */

static INT g_Calls;

static HRESULT WINAPI HandlerQI(IDispatchEx *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IDispatch) || IsEqualIID(Iid, &IID_IDispatchEx))
    {
        *Object = iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI HandlerAddRef(IDispatchEx *iface) { return 2; }
static ULONG WINAPI HandlerRelease(IDispatchEx *iface) { return 1; }
static HRESULT WINAPI HandlerTypeInfoCount(IDispatchEx *iface, UINT *Count) { *Count = 0; return S_OK; }
static HRESULT WINAPI HandlerTypeInfo(IDispatchEx *iface, UINT Index, LCID Lcid, ITypeInfo **Info) { return E_NOTIMPL; }
static HRESULT WINAPI HandlerIds(IDispatchEx *iface, REFIID Iid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids) { return E_NOTIMPL; }
static HRESULT WINAPI HandlerInvoke(IDispatchEx *iface, DISPID Member, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params,
                                   VARIANT *Result, EXCEPINFO *Excep, UINT *ArgErr) { return E_NOTIMPL; }
static HRESULT WINAPI HandlerGetDispID(IDispatchEx *iface, BSTR Name, DWORD Flags, DISPID *Id)
{
    *Id = DISPID_VALUE;
    return S_OK;
}

/* From events.c test_storage_event, up to the url */
static HRESULT WINAPI HandlerInvokeEx(IDispatchEx *iface, DISPID Member, LCID Lcid, WORD Flags, DISPPARAMS *Params,
                                      VARIANT *Result, EXCEPINFO *Excep, IServiceProvider *Provider)
{
    static const WCHAR *Props[] = { L"key", L"oldValue", L"newValue", L"storageArea" };
    DISPPARAMS NoArgs = { NULL, NULL, 0, 0 };
    IHTMLEventObj *Event = NULL;
    IHTMLEventObj5 *Event5 = NULL;
    IDispatchEx *Dispex = NULL;
    IDispatch *Storage = NULL, *Source = NULL;
    BSTR Text = NULL, Value;
    VARIANT ResultValue;
    DISPID Id = DISPID_UNKNOWN;
    HRESULT hr;
    UINT i;

    g_Calls++;
    ok(Params && Params->cArgs == 2 && V_VT(&Params->rgvarg[1]) == VT_DISPATCH && V_DISPATCH(&Params->rgvarg[1]),
       "the onstorage handler got %u arguments, expected the object and the event\n", Params ? Params->cArgs : 0);
    if (!Params || Params->cArgs != 2 || V_VT(&Params->rgvarg[1]) != VT_DISPATCH || !V_DISPATCH(&Params->rgvarg[1]))
        return S_OK;

    hr = IDispatch_QueryInterface(V_DISPATCH(&Params->rgvarg[1]), &IID_IDispatchEx, (VOID **)&Dispex);
    ok(hr == S_OK, "Could not get IDispatchEx of the event: %08lx\n", hr);
    hr = IDispatch_QueryInterface(V_DISPATCH(&Params->rgvarg[1]), &IID_IDOMStorageEvent, (VOID **)&Storage);
    ok(hr != S_OK, "the event of the document's onstorage handler answers IDOMStorageEvent\n");
    hr = IDispatch_QueryInterface(V_DISPATCH(&Params->rgvarg[1]), &IID_IHTMLEventObj, (VOID **)&Event);
    ok(hr == S_OK, "Could not get IHTMLEventObj of the event: %08lx\n", hr);
    if (Event)
        hr = IHTMLEventObj_QueryInterface(Event, &IID_IHTMLEventObj5, (VOID **)&Event5);
    ok(hr == S_OK, "Could not get IHTMLEventObj5 of the event: %08lx\n", hr);

    if (Dispex)
    {
        Value = SysAllocString(L"toString");
        hr = IDispatchEx_GetDispID(Dispex, Value, 0, &Id);
        ok(hr == S_OK, "GetDispID(toString) failed: %08lx\n", hr);
        SysFreeString(Value);
        VariantInit(&ResultValue);
        hr = IDispatchEx_InvokeEx(Dispex, Id, LOCALE_NEUTRAL, INVOKE_FUNC, &NoArgs, &ResultValue, NULL, NULL);
        ok(hr == S_OK, "InvokeEx(toString) failed: %08lx\n", hr);
        ok(V_VT(&ResultValue) == VT_BSTR && V_BSTR(&ResultValue) && !wcscmp(V_BSTR(&ResultValue), L"[object MSEventObj]"),
           "toString of the event is %s\n", wine_dbgstr_w(V_BSTR(&ResultValue)));
        VariantClear(&ResultValue);
        for (i = 0; i < ARRAY_SIZE(Props); i++)
        {
            Value = SysAllocString(Props[i]);
            hr = IDispatchEx_GetDispID(Dispex, Value, 0, &Id);
            ok(hr == DISP_E_UNKNOWNNAME, "GetDispID(%ls) failed: %08lx\n", Props[i], hr);
            SysFreeString(Value);
        }
    }

    if (Event5)
    {
        hr = IHTMLEventObj5_get_data(Event5, &Text);
        ok(hr == S_OK, "get_data failed: %08lx\n", hr);
        ok(!Text, "data of the storage event is %s\n", wine_dbgstr_w(Text));
        SysFreeString(Text);
        Text = NULL;
        hr = IHTMLEventObj5_get_origin(Event5, &Text);
        ok(hr == S_OK, "get_origin failed: %08lx\n", hr);
        ok(!Text, "origin of the storage event is %s\n", wine_dbgstr_w(Text));
        SysFreeString(Text);
        Text = NULL;
        hr = IHTMLEventObj5_get_source(Event5, &Source);
        ok(hr == S_OK, "get_source failed: %08lx\n", hr);
        ok(!Source, "source of the storage event is not NULL\n");
        if (Source)
            IDispatch_Release(Source);

        hr = IHTMLEventObj5_get_url(Event5, &Text);
        ok(hr == S_OK, "get_url failed: %08lx\n", hr);
        ok(Text && !wcscmp(Text, PageUrl), "get_url gave %s, expected %s\n", wine_dbgstr_w(Text), wine_dbgstr_w(PageUrl));
        SysFreeString(Text);
        Text = NULL;

        Value = SysAllocString(L"barfoo");
        hr = IHTMLEventObj5_put_url(Event5, Value);
        ok(hr == S_OK, "put_url(barfoo) failed: %08lx\n", hr);
        SysFreeString(Value);
        hr = IHTMLEventObj5_get_url(Event5, &Text);
        ok(hr == S_OK, "get_url after put failed: %08lx\n", hr);
        ok(Text && !wcscmp(Text, L"barfoo"), "get_url after put gave %s\n", wine_dbgstr_w(Text));
        SysFreeString(Text);
        hr = IHTMLEventObj5_put_url(Event5, NULL);
        ok(hr == E_POINTER, "put_url(NULL) returned %08lx\n", hr);
    }

    if (Event5)
        IHTMLEventObj5_Release(Event5);
    if (Event)
        IHTMLEventObj_Release(Event);
    if (Storage)
        IDispatch_Release(Storage);
    if (Dispex)
        IDispatchEx_Release(Dispex);
    return S_OK;
}
static HRESULT WINAPI HandlerDelete(IDispatchEx *iface, BSTR Name, DWORD Flags) { return E_NOTIMPL; }
static HRESULT WINAPI HandlerDeleteId(IDispatchEx *iface, DISPID Id) { return E_NOTIMPL; }
static HRESULT WINAPI HandlerNext(IDispatchEx *iface, DWORD Flags, DISPID Start, DISPID *Id) { return S_FALSE; }
static HRESULT WINAPI HandlerProperties(IDispatchEx *iface, DISPID Id, DWORD Flags, DWORD *Properties) { return E_NOTIMPL; }
static HRESULT WINAPI HandlerName(IDispatchEx *iface, DISPID Id, BSTR *Name) { return E_NOTIMPL; }

static const IDispatchExVtbl HandlerVtbl = {
    HandlerQI, HandlerAddRef, HandlerRelease, HandlerTypeInfoCount, HandlerTypeInfo, HandlerIds, HandlerInvoke, HandlerGetDispID,
    HandlerInvokeEx, HandlerDelete, HandlerDeleteId, HandlerProperties, HandlerName, HandlerNext
};
static IDispatchEx g_Handler = { &HandlerVtbl };

START_TEST(StorageEvent)
{
    IInternetSession *Session = NULL;
    IHTMLDocument2 *Document = NULL, *Other = NULL;
    IHTMLDocument6 *Document6 = NULL;
    IHTMLWindow2 *Window = NULL;
    IHTMLWindow6 *Window6 = NULL;
    BSTR Title = NULL, Name, Data;
    VARIANT Mode, Value;
    IHTMLStorage *Storage = NULL;
    HRESULT hr;
    INT i;

    CoInitialize(NULL);
    VariantInit(&Mode);
    hr = CoInternetGetSession(0, &Session, 0);
    ok(hr == S_OK && Session, "CoInternetGetSession returned %08lx\n", hr);
    if (Session)
    {
        hr = IInternetSession_RegisterNameSpace(Session, &g_Factory, &CLSID_FakeHttp, L"http", 0, NULL, 0);
        ok(hr == S_OK, "RegisterNameSpace(http) returned %08lx\n", hr);
    }
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (Document)
        hr = IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument6, (VOID **)&Document6);
    ok(hr == S_OK, "QueryInterface(IID_IHTMLDocument6) returned %08lx\n", hr);
    if (Document)
        hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Other);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (!Session || !Document || !Document6 || !Other)
        goto Done;
    LoadUrl(Document, PageUrl);
    LoadUrl(Other, PageUrl);

    V_VT(&Value) = VT_DISPATCH;
    V_DISPATCH(&Value) = (IDispatch *)&g_Handler;
    hr = IHTMLDocument6_put_onstorage(Document6, Value);
    ok(hr == S_OK, "put_onstorage returned %08lx\n", hr);

    /* a session storage change of the document itself reaches its onstorage handler (events.c) */
    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(hr == S_OK && Window, "get_parentWindow returned %08lx %p\n", hr, Window);
    if (Window)
        hr = IHTMLWindow2_QueryInterface(Window, &IID_IHTMLWindow6, (VOID **)&Window6);
    ok(hr == S_OK && Window6, "no IHTMLWindow6 of the document: %08lx\n", hr);
    if (Window6)
    {
        hr = IHTMLWindow6_get_sessionStorage(Window6, &Storage);
        ok(hr == S_OK && Storage, "get_sessionStorage returned %08lx %p\n", hr, Storage);
    }
    Name = SysAllocString(L"key");
    Data = SysAllocString(L"value");
    if (Storage)
    {
        hr = IHTMLStorage_setItem(Storage, Name, Data);
        ok(hr == S_OK, "setItem returned %08lx\n", hr);
    }
    SysFreeString(Name);
    SysFreeString(Data);

    /* A timer set after the storage change fires after it, whether or not a handler was called */
    if (Window)
    {
        BSTR Code = SysAllocString(L"setTimeout(function () { document.title = 'done'; }, 0)");
        BSTR Language = SysAllocString(L"javascript");

        hr = IHTMLWindow2_execScript(Window, Code, Language, &Value);
        ok(hr == S_OK, "execScript(timer) returned %08lx\n", hr);
        SysFreeString(Code);
        SysFreeString(Language);
    }
    for (i = 0; i < 256; i++)
    {
        Pump();
        hr = IHTMLDocument2_get_title(Document, &Title);
        if (SUCCEEDED(hr) && Title && !wcscmp(Title, L"done"))
            break;
        SysFreeString(Title);
        Title = NULL;
        MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    Pump();
    ok(Title != NULL, "the timer set after the storage change did not run: the title is not 'done'\n");
    SysFreeString(Title);
    hr = IHTMLDocument6_get_documentMode(Document6, &Mode);
    ok(hr == S_OK && V_VT(&Mode) == VT_R4 && V_R4(&Mode) >= 9, "the document is in mode %d, expected 9 or later\n",
       V_VT(&Mode) == VT_R4 ? (INT)V_R4(&Mode) : -1);
    VariantClear(&Mode);
    ok(g_Calls == 1, "the onstorage handler of the document was called %d times, expected 1\n", g_Calls);

    if (Window)
    {
        BSTR Code = SysAllocString(L"sessionStorage.clear(); sessionStorage.setItem('a\\u0000b', 'c\\u0000de');"
                                   L"document.title = [sessionStorage.key(0).length, sessionStorage.getItem('a\\u0000b').length].join();");
        BSTR Language = SysAllocString(L"javascript");

        VariantInit(&Value);
        hr = IHTMLWindow2_execScript(Window, Code, Language, &Value);
        ok(hr == S_OK, "execScript(storage) returned %08lx\n", hr);
        SysFreeString(Code);
        SysFreeString(Language);
        Title = NULL;
        IHTMLDocument2_get_title(Document, &Title);
        ok(Title && !wcscmp(Title, L"3,4"), "lengths of a key and a value that hold a NUL: %s, expected 3,4\n",
           wine_dbgstr_w(Title));
        SysFreeString(Title);
    }

    if (Storage)
        IHTMLStorage_Release(Storage);
    if (Window6)
        IHTMLWindow6_Release(Window6);
Done:
    if (Document6)
        IHTMLDocument6_Release(Document6);
    if (Window)
        IHTMLWindow2_Release(Window);
    if (Other)
        IHTMLDocument2_Release(Other);
    if (Document)
        IHTMLDocument2_Release(Document);
    if (Session)
    {
        IInternetSession_UnregisterNameSpace(Session, &g_Factory, L"http");
        IInternetSession_Release(Session);
    }
    CoUninitialize();
}
