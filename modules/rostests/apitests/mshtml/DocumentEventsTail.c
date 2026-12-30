/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CLSID_HTMLDocument script expandos, MessageEvent defaults and unload event order
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>
#include <mshtmdid.h>
#include <strsafe.h>
#include <urlmon.h>

static const CHAR QuirksPropPage[] = "<html>\n<script type=\"text/javascript\">document.prop = 137;</script>\n</html>\n";
static const CHAR Ie9PropPage[] =
    "<html><head>\n<meta http-equiv=\"x-ua-compatible\" content=\"IE=9\" />\n"
    "<script type=\"text/javascript\">document.prop = 137;</script>\n</head></html>\n";
static const CHAR Ie9Page[] =
    "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=9\" /></head><body></body></html>";
static const CHAR Ie11Page[] =
    "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=11\" /></head><body></body></html>";
static const CHAR Ie11FramePage[] =
    "<html>\n<head><meta http-equiv=\"x-ua-compatible\" content=\"IE=11\" /></head>\n"
    "<body><iframe src=\"about:blank\" id=\"ifr\"></iframe></body>\n</html>\n";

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

static IHTMLDocument2 *LoadPage(const CHAR *Text)
{
    IHTMLDocument2 *Document = NULL;
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero = { { 0 } };
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (!Document)
        return NULL;
    if (SUCCEEDED(CreateStreamOnHGlobal(NULL, TRUE, &Stream)))
    {
        IStream_Write(Stream, Text, (ULONG)strlen(Text), NULL);
        IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    }
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    if (Persist && Stream)
    {
        hr = IPersistStreamInit_Load(Persist, Stream);
        ok(hr == S_OK, "IPersistStreamInit::Load returned %08lx\n", hr);
    }
    if (Stream)
        IStream_Release(Stream);
    if (Persist)
        IPersistStreamInit_Release(Persist);
    WaitComplete((IUnknown *)Document);
    return Document;
}

static VOID TestScriptExpando(const CHAR *Page, BOOL Standards)
{
    IHTMLDocument2 *Document = LoadPage(Page);
    DISPPARAMS NoArgs = { NULL, NULL, 0, 0 }, OneArg;
    DISPID Id = DISPID_UNKNOWN, HasOwn = DISPID_UNKNOWN;
    VARIANT Result, Arg;
    BSTR Name;
    HRESULT hr;

    if (!Document)
        return;
    Name = SysAllocString(L"prop");
    hr = IHTMLDocument2_GetIDsOfNames(Document, &IID_NULL, &Name, 1, 0, &Id);
    ok(hr == S_OK, "mode %s: GetIDsOfNames(prop) returned %08lx\n", Standards ? "9" : "quirks", hr);
    SysFreeString(Name);
    VariantInit(&Result);
    hr = IHTMLDocument2_Invoke(Document, Id, &IID_NULL, 0, DISPATCH_PROPERTYGET, &NoArgs, &Result, NULL, NULL);
    ok(hr == S_OK, "mode %s: Invoke(prop) returned %08lx\n", Standards ? "9" : "quirks", hr);
    ok(V_VT(&Result) == VT_I4 && V_I4(&Result) == 137, "mode %s: prop is vt %d\n", Standards ? "9" : "quirks", V_VT(&Result));
    VariantClear(&Result);

    Name = SysAllocString(L"hasOwnProperty");
    hr = IHTMLDocument2_GetIDsOfNames(Document, &IID_NULL, &Name, 1, 0, &HasOwn);
    SysFreeString(Name);
    ok(hr == (Standards ? S_OK : DISP_E_UNKNOWNNAME), "mode %s: GetIDsOfNames(hasOwnProperty) returned %08lx\n",
       Standards ? "9" : "quirks", hr);
    if (hr == S_OK)
    {
        OneArg.cArgs = 1;
        OneArg.cNamedArgs = 0;
        OneArg.rgdispidNamedArgs = NULL;
        OneArg.rgvarg = &Arg;
        V_VT(&Arg) = VT_BSTR;
        V_BSTR(&Arg) = SysAllocString(L"prop");
        VariantInit(&Result);
        hr = IHTMLDocument2_Invoke(Document, HasOwn, &IID_NULL, 0, DISPATCH_METHOD, &OneArg, &Result, NULL, NULL);
        ok(hr == S_OK, "Invoke(hasOwnProperty(\"prop\")) returned %08lx\n", hr);
        ok(V_VT(&Result) == VT_BOOL && V_BOOL(&Result) == VARIANT_TRUE, "hasOwnProperty(\"prop\") is vt %d %d\n",
           V_VT(&Result), V_BOOL(&Result));
        SysFreeString(V_BSTR(&Arg));
    }
    IHTMLDocument2_Release(Document);
}

static VOID TestMessageEvent(const CHAR *Page, LONG Mode)
{
    IHTMLDocument2 *Document = LoadPage(Page);
    IDOMMessageEvent *Message = NULL;
    IDocumentEvent *Events = NULL;
    IHTMLWindow2 *Window = NULL, *Source = (IHTMLWindow2 *)0xdeadbeef;
    IDOMEvent *Event = NULL;
    DISPPARAMS NoArgs = { NULL, NULL, 0, 0 };
    DISPID Id = DISPID_UNKNOWN;
    VARIANT Result;
    BSTR Text = (BSTR)0xdeadbeef;
    HRESULT hr;

    if (!Document)
        return;
    IHTMLDocument2_get_parentWindow(Document, &Window);
    IHTMLDocument2_QueryInterface(Document, &IID_IDocumentEvent, (VOID **)&Events);
    ok(Events != NULL, "mode %ld: no IDocumentEvent\n", Mode);
    if (!Events || !Window)
        goto Done;
    Text = SysAllocString(L"MessageEvent");
    hr = IDocumentEvent_createEvent(Events, Text, &Event);
    SysFreeString(Text);
    ok(hr == S_OK && Event, "mode %ld: createEvent(MessageEvent) returned %08lx\n", Mode, hr);
    if (Event)
        IDOMEvent_QueryInterface(Event, &IID_IDOMMessageEvent, (VOID **)&Message);
    ok(Message != NULL, "mode %ld: no IDOMMessageEvent\n", Mode);
    if (!Message)
        goto Done;

    hr = IDOMMessageEvent_get_source(Message, &Source);
    ok(hr == S_OK && Source == NULL, "mode %ld: uninitialized source %08lx %p\n", Mode, hr, Source);
    Text = (BSTR)0xdeadbeef;
    hr = IDOMMessageEvent_get_origin(Message, &Text);
    ok(hr == S_OK && Text == NULL, "mode %ld: uninitialized origin %08lx \"%ls\"\n", Mode, hr,
       Text && Text != (BSTR)0xdeadbeef ? Text : L"(none)");
    if (Text != (BSTR)0xdeadbeef)
        SysFreeString(Text);

    if (Mode < 10)
    {
        Text = SysAllocString(L"foobar");
        hr = IDOMMessageEvent_initMessageEvent(Message, Text, VARIANT_FALSE, VARIANT_FALSE, Text, Text, NULL, Window);
        ok(hr == S_OK, "mode %ld: initMessageEvent returned %08lx\n", Mode, hr);
        SysFreeString(Text);
        Source = NULL;
        hr = IDOMMessageEvent_get_source(Message, &Source);
        ok(hr == S_OK && Source == Window, "mode %ld: source %08lx %p, window %p\n", Mode, hr, Source, Window);
        if (Source)
            IHTMLWindow2_Release(Source);
        Text = NULL;
        hr = IDOMMessageEvent_get_origin(Message, &Text);
        ok(hr == S_OK && Text && !wcscmp(Text, L"foobar"), "mode %ld: origin %08lx \"%ls\"\n", Mode, hr,
           Text ? Text : L"(null)");
        SysFreeString(Text);
    }
    else
    {
        Text = SysAllocString(L"data");
        hr = IDOMMessageEvent_GetIDsOfNames(Message, &IID_NULL, &Text, 1, 0, &Id);
        SysFreeString(Text);
        ok(hr == S_OK, "mode %ld: GetIDsOfNames(data) returned %08lx\n", Mode, hr);
        VariantInit(&Result);
        V_VT(&Result) = VT_ERROR;
        hr = IDOMMessageEvent_Invoke(Message, Id, &IID_NULL, 0, DISPATCH_PROPERTYGET, &NoArgs, &Result, NULL, NULL);
        ok(hr == S_OK && V_VT(&Result) == VT_EMPTY, "mode %ld: uninitialized data %08lx vt %d\n", Mode, hr, V_VT(&Result));
        VariantClear(&Result);
    }

Done:
    if (Message)
        IDOMMessageEvent_Release(Message);
    if (Event)
        IDOMEvent_Release(Event);
    if (Events)
        IDocumentEvent_Release(Events);
    if (Window)
        IHTMLWindow2_Release(Window);
    IHTMLDocument2_Release(Document);
}

typedef struct
{
    IDispatch IDispatch_iface;
    WCHAR Tag;
} TAG_SINK;

static WCHAR g_Order[32];
/* what the page's beforeunload event says about its target */
static IHTMLWindow2 *g_PageWindow;
static HRESULT g_TargetStatus = E_PENDING;
static BOOL g_TargetIsWindow;

static HRESULT WINAPI SinkQI(IDispatch *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IDispatch))
    {
        *Object = iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI SinkAddRef(IDispatch *iface) { return 2; }
static ULONG WINAPI SinkRelease(IDispatch *iface) { return 1; }
static HRESULT WINAPI SinkTypeInfoCount(IDispatch *iface, UINT *Count) { *Count = 0; return S_OK; }
static HRESULT WINAPI SinkTypeInfo(IDispatch *iface, UINT Index, LCID Lcid, ITypeInfo **Info) { return E_NOTIMPL; }
static HRESULT WINAPI SinkIds(IDispatch *iface, REFIID Iid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids) { return E_NOTIMPL; }

static HRESULT WINAPI SinkInvoke(IDispatch *iface, DISPID Id, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params,
                                 VARIANT *Result, EXCEPINFO *Exception, UINT *ArgError)
{
    TAG_SINK *Sink = CONTAINING_RECORD(iface, TAG_SINK, IDispatch_iface);
    size_t Length = wcslen(g_Order);

    if (Length + 1 < ARRAYSIZE(g_Order))
    {
        g_Order[Length] = Sink->Tag;
        g_Order[Length + 1] = 0;
    }
    /* events.c onbeforeunload: the event the sink gets answers IDOMEvent::get_target with the window */
    if (Sink->Tag == L'B')
    {
        UINT Index;

        for (Index = 0; Params && Index < Params->cArgs && g_TargetStatus != S_OK; Index++)
        {
            IDOMEvent *Event = NULL;
            IEventTarget *Target = NULL;
            IHTMLWindow2 *Window = NULL;

            if (V_VT(&Params->rgvarg[Index]) != VT_DISPATCH ||
                FAILED(IDispatch_QueryInterface(V_DISPATCH(&Params->rgvarg[Index]), &IID_IDOMEvent, (VOID **)&Event)))
                continue;
            g_TargetStatus = IDOMEvent_get_target(Event, &Target);
            if (Target)
            {
                g_TargetIsWindow = SUCCEEDED(IEventTarget_QueryInterface(Target, &IID_IHTMLWindow2, (VOID **)&Window)) &&
                                   Window == g_PageWindow;
                if (Window)
                    IHTMLWindow2_Release(Window);
                IEventTarget_Release(Target);
            }
            IDOMEvent_Release(Event);
        }
    }
    return S_OK;
}

static const IDispatchVtbl SinkVtbl = { SinkQI, SinkAddRef, SinkRelease, SinkTypeInfoCount, SinkTypeInfo, SinkIds, SinkInvoke };

static TAG_SINK g_Sinks[6] = {
    { { &SinkVtbl }, L'B' }, { { &SinkVtbl }, L'U' }, { { &SinkVtbl }, L'P' },
    { { &SinkVtbl }, L'b' }, { { &SinkVtbl }, L'u' }, { { &SinkVtbl }, L'p' } };

static VOID Watch(IHTMLWindow2 *Window, TAG_SINK *Sinks)
{
    IEventTarget *Target = NULL;
    VARIANT Handler;
    BSTR Type;
    HRESULT hr;

    V_VT(&Handler) = VT_DISPATCH;
    V_DISPATCH(&Handler) = &Sinks[0].IDispatch_iface;
    hr = IHTMLWindow2_put_onbeforeunload(Window, Handler);
    ok(hr == S_OK, "put_onbeforeunload returned %08lx\n", hr);
    V_DISPATCH(&Handler) = &Sinks[1].IDispatch_iface;
    hr = IHTMLWindow2_put_onunload(Window, Handler);
    ok(hr == S_OK, "put_onunload returned %08lx\n", hr);
    hr = IHTMLWindow2_QueryInterface(Window, &IID_IEventTarget, (VOID **)&Target);
    ok(hr == S_OK && Target, "the window has no IEventTarget: %08lx\n", hr);
    if (!Target)
        return;
    Type = SysAllocString(L"pagehide");
    hr = IEventTarget_addEventListener(Target, Type, &Sinks[2].IDispatch_iface, VARIANT_TRUE);
    ok(hr == S_OK, "addEventListener(pagehide) returned %08lx\n", hr);
    SysFreeString(Type);
    IEventTarget_Release(Target);
}

static VOID TestUnloadOrder(BOOL Moniker)
{
    IHTMLDocument2 *Document = LoadPage(Ie11FramePage), *ChildDocument = NULL;
    IHTMLWindow2 *Window = NULL, *Child = NULL;
    IHTMLLocation *Location = NULL;
    IPersistMoniker *Persist = NULL;
    IBindCtx *Context = NULL;
    IMoniker *Target = NULL;
    const CHAR *How = Moniker ? "IPersistMoniker::Load" : "location.replace";
    VARIANT Index, Item;
    BSTR Url;
    HRESULT hr;

    if (!Document)
        return;
    IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(Window != NULL, "no window\n");
    if (!Window)
        goto Done;
    V_VT(&Index) = VT_I4;
    V_I4(&Index) = 0;
    VariantInit(&Item);
    hr = IHTMLWindow2_item(Window, &Index, &Item);
    ok(hr == S_OK && V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item), "item(0) returned %08lx vt %d\n", hr, V_VT(&Item));
    if (V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item))
        IDispatch_QueryInterface(V_DISPATCH(&Item), &IID_IHTMLWindow2, (VOID **)&Child);
    VariantClear(&Item);
    ok(Child != NULL, "the frame has no IHTMLWindow2\n");
    if (!Child)
        goto Done;
    IHTMLWindow2_get_document(Child, &ChildDocument);
    if (ChildDocument)
        WaitComplete((IUnknown *)ChildDocument);
    Watch(Window, &g_Sinks[0]);
    Watch(Child, &g_Sinks[3]);
    g_Order[0] = 0;
    g_PageWindow = Window;
    g_TargetStatus = E_PENDING;
    g_TargetIsWindow = FALSE;

    if (!Moniker)
    {
        hr = IHTMLDocument2_get_location(Document, &Location);
        ok(hr == S_OK && Location, "get_location returned %08lx\n", hr);
        if (!Location)
            goto Done;
        Url = SysAllocString(L"about:blank");
        hr = IHTMLLocation_replace(Location, Url);
        SysFreeString(Url);
        IHTMLLocation_Release(Location);
    }
    else
    {
        /* the way a host navigates its document: IPersistMoniker::Load with a bind context */
        Url = SysAllocString(L"about:blank");
        hr = CreateURLMoniker(NULL, Url, &Target);
        SysFreeString(Url);
        ok(hr == S_OK, "CreateURLMoniker returned %08lx\n", hr);
        if (SUCCEEDED(hr))
            hr = CreateBindCtx(0, &Context);
        if (SUCCEEDED(hr))
            hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&Persist);
        if (SUCCEEDED(hr))
            hr = IPersistMoniker_Load(Persist, TRUE, Target, Context, STGM_READ);
        if (Persist)
            IPersistMoniker_Release(Persist);
        if (Context)
            IBindCtx_Release(Context);
        if (Target)
            IMoniker_Release(Target);
    }
    ok(hr == S_OK, "%s returned %08lx\n", How, hr);
    WaitComplete((IUnknown *)Document);
    /* A navigation of the page asks beforeunload; a load by the host only replaces the page (Windows 11) */
    ok(!wcscmp(g_Order, Moniker ? L"PUpu" : L"BbPUpu"), "%s: unload events fired in the order \"%ls\"\n", How, g_Order);
    if (!Moniker)
        ok(g_TargetStatus == S_OK && g_TargetIsWindow,
           "the target of the page's beforeunload event is the page's window: get_target %08lx, is the window %d\n",
           g_TargetStatus, g_TargetIsWindow);

Done:
    if (ChildDocument)
        IHTMLDocument2_Release(ChildDocument);
    if (Child)
        IHTMLWindow2_Release(Child);
    if (Window)
        IHTMLWindow2_Release(Window);
    IHTMLDocument2_Release(Document);
}

/* Sinks advised on a page do not outlive it: once the page was replaced they are not called again. */
static VOID TestSinksDropped(VOID)
{
    IHTMLDocument2 *Document = LoadPage(Ie11Page);
    IHTMLWindow2 *Window = NULL;
    IPersistMoniker *Persist = NULL;
    IBindCtx *Context = NULL;
    IMoniker *Target = NULL;
    BSTR Url;
    HRESULT hr;

    if (!Document)
        return;
    IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(Window != NULL, "no window\n");
    if (!Window)
        goto Done;
    g_Order[0] = 0;
    Watch(Window, &g_Sinks[0]);
    Url = SysAllocString(L"about:blank");
    hr = CreateURLMoniker(NULL, Url, &Target);
    SysFreeString(Url);
    if (SUCCEEDED(hr))
        hr = CreateBindCtx(0, &Context);
    if (SUCCEEDED(hr))
        hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&Persist);
    if (SUCCEEDED(hr))
        hr = IPersistMoniker_Load(Persist, TRUE, Target, Context, STGM_READ);
    ok(hr == S_OK, "Load returned %08lx\n", hr);
    WaitComplete((IUnknown *)Document);
    ok(!wcscmp(g_Order, L"PU"), "the replaced page fired \"%ls\"\n", g_Order);
    g_Order[0] = 0;
    if (Persist)
        hr = IPersistMoniker_Load(Persist, TRUE, Target, Context, STGM_READ);
    ok(hr == S_OK, "second Load returned %08lx\n", hr);
    WaitComplete((IUnknown *)Document);
    ok(!g_Order[0], "sinks of the replaced page were called again: \"%ls\"\n", g_Order);

Done:
    if (Persist)
        IPersistMoniker_Release(Persist);
    if (Context)
        IBindCtx_Release(Context);
    if (Target)
        IMoniker_Release(Target);
    if (Window)
        IHTMLWindow2_Release(Window);
    IHTMLDocument2_Release(Document);
}

START_TEST(DocumentEventsTail)
{
    OleInitialize(NULL);
    TestScriptExpando(QuirksPropPage, FALSE);
    TestScriptExpando(Ie9PropPage, TRUE);
    TestMessageEvent(Ie9Page, 9);
    TestMessageEvent(Ie11Page, 11);
    /* replace only on LiberNT: a document without a host cannot navigate itself on Windows (E_FAIL) */
    if (GetModuleHandleW(L"lntweb.dll"))
        TestUnloadOrder(FALSE);
    TestUnloadOrder(TRUE);
    TestSinksDropped();
    OleUninitialize();
}
