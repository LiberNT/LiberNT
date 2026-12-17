/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An event sink of an element stays connected when the host releases the element, for the element stays in
 *              its page: the sink is called until Unadvise, and is released with the page at the latest
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <ocidl.h>
#include <oleauto.h>
#include <mshtml.h>
#include <mshtmdid.h>

static const CHAR Page[] = "<html><body><div id=\"target\">text</div></body></html>";

static LONG g_SinkRefs = 1;
static INT g_Clicks;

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

static VOID LoadText(IHTMLDocument2 *Document, const CHAR *Text)
{
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero = { { 0 } };
    HRESULT hr;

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
}

static HRESULT WINAPI SinkQI(IDispatch *iface, REFIID Iid, VOID **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IDispatch) || IsEqualIID(Iid, &DIID_HTMLElementEvents2))
    {
        *Object = iface;
        IDispatch_AddRef(iface);
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI SinkAddRef(IDispatch *iface) { return InterlockedIncrement(&g_SinkRefs); }
static ULONG WINAPI SinkRelease(IDispatch *iface) { return InterlockedDecrement(&g_SinkRefs); }
static HRESULT WINAPI SinkCount(IDispatch *iface, UINT *Count) { return E_NOTIMPL; }
static HRESULT WINAPI SinkInfo(IDispatch *iface, UINT Index, LCID Lcid, ITypeInfo **Info) { return E_NOTIMPL; }
static HRESULT WINAPI SinkNames(IDispatch *iface, REFIID Iid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids) { return E_NOTIMPL; }
static HRESULT WINAPI SinkInvoke(IDispatch *iface, DISPID Id, REFIID Iid, LCID Lcid, WORD Flags, DISPPARAMS *Params,
                                 VARIANT *Result, EXCEPINFO *Exception, UINT *ArgError)
{
    if (Id == DISPID_HTMLELEMENTEVENTS2_ONCLICK)
        g_Clicks++;
    return S_OK;
}

static const IDispatchVtbl SinkVtbl = { SinkQI, SinkAddRef, SinkRelease, SinkCount, SinkInfo, SinkNames, SinkInvoke };
static IDispatch g_Sink = { &SinkVtbl };

static IHTMLElement *Target(IHTMLDocument2 *Document)
{
    IHTMLDocument3 *Document3 = NULL;
    IHTMLElement *Element = NULL;
    BSTR Id = SysAllocString(L"target");
    HRESULT hr = IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument3, (VOID **)&Document3);

    ok(hr == S_OK, "QueryInterface(IID_IHTMLDocument3) returned %08lx\n", hr);
    if (Document3)
    {
        hr = IHTMLDocument3_getElementById(Document3, Id, &Element);
        ok(hr == S_OK && Element != NULL, "getElementById returned %08lx %p\n", hr, Element);
        IHTMLDocument3_Release(Document3);
    }
    SysFreeString(Id);
    return Element;
}

static IConnectionPoint *TargetPoint(IHTMLDocument2 *Document)
{
    IConnectionPointContainer *Container = NULL;
    IConnectionPoint *Point = NULL;
    IHTMLElement *Element = Target(Document);
    HRESULT hr;

    if (!Element)
        return NULL;
    hr = IHTMLElement_QueryInterface(Element, &IID_IConnectionPointContainer, (VOID **)&Container);
    ok(hr == S_OK, "QueryInterface(IID_IConnectionPointContainer) returned %08lx\n", hr);
    if (Container)
    {
        hr = IConnectionPointContainer_FindConnectionPoint(Container, &DIID_HTMLElementEvents2, &Point);
        ok(hr == S_OK && Point != NULL, "FindConnectionPoint returned %08lx %p\n", hr, Point);
        IConnectionPointContainer_Release(Container);
    }
    IHTMLElement_Release(Element);
    return Point;
}

static VOID Click(IHTMLDocument2 *Document)
{
    IHTMLElement *Element = Target(Document);
    HRESULT hr;

    if (!Element)
        return;
    hr = IHTMLElement_click(Element);
    ok(hr == S_OK, "click returned %08lx\n", hr);
    IHTMLElement_Release(Element);
    Pump();
}

static DWORD Connect(IHTMLDocument2 *Document)
{
    IConnectionPoint *Point = TargetPoint(Document);
    DWORD Cookie = 0;
    HRESULT hr;

    if (!Point)
        return 0;
    hr = IConnectionPoint_Advise(Point, (IUnknown *)&g_Sink, &Cookie);
    ok(hr == S_OK && Cookie != 0, "Advise returned %08lx, cookie %lu\n", hr, Cookie);
    IConnectionPoint_Release(Point);
    return Cookie;
}

START_TEST(ElementSinks)
{
    IHTMLDocument2 *Document = NULL;
    IConnectionPoint *Point;
    DWORD Cookie;
    HRESULT hr;

    CoInitialize(NULL);
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (!Document)
    {
        CoUninitialize();
        return;
    }
    LoadText(Document, Page);

    /* nothing of the host holds the element after this: the page does */
    Cookie = Connect(Document);
    Click(Document);
    ok(g_Clicks == 1, "the sink of the released element was called %d times, expected 1\n", g_Clicks);
    Click(Document);
    ok(g_Clicks == 2, "the sink was called %d times after the second click, expected 2\n", g_Clicks);

    Point = TargetPoint(Document);
    if (Point)
    {
        hr = IConnectionPoint_Unadvise(Point, Cookie);
        ok(hr == S_OK, "Unadvise with the cookie of the released element returned %08lx\n", hr);
        IConnectionPoint_Release(Point);
    }
    ok(g_SinkRefs == 1, "the sink has %ld references after Unadvise, expected 1\n", g_SinkRefs);
    Click(Document);
    ok(g_Clicks == 2, "the sink was called %d times after Unadvise, expected 2\n", g_Clicks);

    /* a page that is replaced lets its sinks go */
    Connect(Document);
    LoadText(Document, Page);
    ok(g_SinkRefs == 1, "the sink has %ld references after another page was loaded, expected 1\n", g_SinkRefs);
    Click(Document);
    ok(g_Clicks == 2, "the sink of the old page was called by the new one: %d calls, expected 2\n", g_Clicks);

    /* a connected sink does not keep the document */
    Connect(Document);
    IHTMLDocument2_Release(Document);
    Pump();
    ok(g_SinkRefs == 1, "the sink has %ld references after the document is gone, expected 1\n", g_SinkRefs);
    CoUninitialize();
}
