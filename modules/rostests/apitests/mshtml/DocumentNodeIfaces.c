/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     On a page in document mode 9 the document, its node (the document that the window gives) and a
 *              document fragment answer the interfaces dom.c asks of each of them: the node IMarkupServices,
 *              IMarkupContainer, IDisplayServices and IInternetHostSecurityManager (dom.c:8156); the document
 *              IMarkupContainer and IDisplayServices (dom.c:8160); the fragment IOleContainer, IMarkupServices,
 *              IDisplayServices, IDocumentRange, IInternetHostSecurityManager, IProvideClassInfo,
 *              IConnectionPointContainer and IObjectSafety (dom.c:15466-15468)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>
#include <mshtmhst.h>
#include <objsafe.h>

static const CHAR Page[] =
    "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=9\"></head><body></body></html>";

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

static VOID Check(IUnknown *Unknown, REFIID Iid, LPCSTR Object, LPCSTR Name)
{
    IUnknown *Found = NULL;
    HRESULT hr;

    hr = IUnknown_QueryInterface(Unknown, Iid, (VOID **)&Found);
    ok(hr == S_OK && Found, "the %s does not give %s: %08lx\n", Object, Name, hr);
    if (Found)
        IUnknown_Release(Found);
}

START_TEST(DocumentNodeIfaces)
{
    IHTMLDocument2 *Document = NULL, *Node = NULL, *Fragment = NULL;
    IHTMLDocument3 *Document3 = NULL;
    IHTMLWindow2 *Window = NULL;
    IPersistStreamInit *Persist = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Zero = { { 0 } };
    HRESULT hr;

    CoInitialize(NULL);
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (!Document)
        goto Done;
    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal returned %08lx\n", hr);
    if (Stream)
    {
        IStream_Write(Stream, Page, (ULONG)strlen(Page), NULL);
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

    /* the document node: the document that the window gives (dom.c:8151-8156) */
    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(hr == S_OK && Window, "get_parentWindow returned %08lx %p\n", hr, Window);
    if (Window)
    {
        hr = IHTMLWindow2_get_document(Window, &Node);
        ok(hr == S_OK && Node, "the window's get_document returned %08lx %p\n", hr, Node);
        if (Node)
        {
            Check((IUnknown *)Node, &IID_IMarkupServices, "document node", "IMarkupServices");
            Check((IUnknown *)Node, &IID_IMarkupContainer, "document node", "IMarkupContainer");
            Check((IUnknown *)Node, &IID_IDisplayServices, "document node", "IDisplayServices");
            Check((IUnknown *)Node, &IID_IInternetHostSecurityManager, "document node", "IInternetHostSecurityManager");
            IHTMLDocument2_Release(Node);
        }
        IHTMLWindow2_Release(Window);
    }

    /* the document itself (dom.c:8160) */
    Check((IUnknown *)Document, &IID_IMarkupContainer, "document", "IMarkupContainer");
    Check((IUnknown *)Document, &IID_IDisplayServices, "document", "IDisplayServices");

    /* a document fragment of it (dom.c:15430, 15464-15468) */
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument3, (VOID **)&Document3);
    ok(hr == S_OK && Document3, "QueryInterface(IID_IHTMLDocument3) returned %08lx\n", hr);
    if (Document3)
    {
        hr = IHTMLDocument3_createDocumentFragment(Document3, &Fragment);
        ok(hr == S_OK && Fragment, "createDocumentFragment returned %08lx %p\n", hr, Fragment);
        IHTMLDocument3_Release(Document3);
    }
    if (Fragment)
    {
        Check((IUnknown *)Fragment, &IID_IOleContainer, "document fragment", "IOleContainer");
        Check((IUnknown *)Fragment, &IID_IMarkupServices, "document fragment", "IMarkupServices");
        Check((IUnknown *)Fragment, &IID_IDisplayServices, "document fragment", "IDisplayServices");
        Check((IUnknown *)Fragment, &IID_IDocumentRange, "document fragment", "IDocumentRange");
        Check((IUnknown *)Fragment, &IID_IInternetHostSecurityManager, "document fragment", "IInternetHostSecurityManager");
        Check((IUnknown *)Fragment, &IID_IProvideClassInfo, "document fragment", "IProvideClassInfo");
        Check((IUnknown *)Fragment, &IID_IConnectionPointContainer, "document fragment", "IConnectionPointContainer");
        Check((IUnknown *)Fragment, &IID_IObjectSafety, "document fragment", "IObjectSafety");
        IHTMLDocument2_Release(Fragment);
    }

Done:
    if (Document)
        IHTMLDocument2_Release(Document);
    CoUninitialize();
}
