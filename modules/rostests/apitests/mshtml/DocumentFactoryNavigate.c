/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CLSID_HTMLDocument window factories keep creating objects after the document navigates
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>
#include <mshtmdid.h>

static const CHAR FirstPage[] = "<html><head><title>first</title><script>var first = 1;</script></head><body>first</body></html>";
static const CHAR SecondPage[] = "<html><head><title>second</title><script>var second = 2;</script></head><body>second</body></html>";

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

START_TEST(DocumentFactoryNavigate)
{
    IHTMLOptionElementFactory *OptionFactory = NULL;
    IHTMLXMLHttpRequestFactory *XhrFactory = NULL;
    IHTMLImageElementFactory *ImageFactory = NULL;
    IHTMLOptionElement *Option = NULL;
    IHTMLXMLHttpRequest *Xhr = NULL;
    IHTMLImgElement *Image = NULL;
    IHTMLDocument2 *Document = NULL;
    IHTMLWindow2 *Window = NULL;
    IHTMLWindow5 *Window5 = NULL;
    VARIANT Empty, Value;
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok(hr == S_OK, "CoInitialize returned %08lx\n", hr);
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (!Document)
    {
        CoUninitialize();
        return;
    }
    LoadText(Document, FirstPage);

    hr = IHTMLDocument2_get_parentWindow(Document, &Window);
    ok(hr == S_OK && Window, "get_parentWindow returned %08lx\n", hr);
    if (!Window)
    {
        IHTMLDocument2_Release(Document);
        CoUninitialize();
        return;
    }
    hr = IHTMLWindow2_get_Image(Window, &ImageFactory);
    ok(hr == S_OK && ImageFactory, "get_Image returned %08lx\n", hr);
    hr = IHTMLWindow2_get_Option(Window, &OptionFactory);
    ok(hr == S_OK && OptionFactory, "get_Option returned %08lx\n", hr);
    hr = IHTMLWindow2_QueryInterface(Window, &IID_IHTMLWindow5, (VOID **)&Window5);
    ok(hr == S_OK, "QueryInterface(IHTMLWindow5) returned %08lx\n", hr);
    if (Window5)
    {
        VariantInit(&Value);
        hr = IHTMLWindow5_get_XMLHttpRequest(Window5, &Value);
        ok(hr == S_OK, "get_XMLHttpRequest returned %08lx\n", hr);
        ok(V_VT(&Value) == VT_DISPATCH && V_DISPATCH(&Value), "V_VT(XMLHttpRequest) = %d\n", V_VT(&Value));
        if (V_VT(&Value) == VT_DISPATCH && V_DISPATCH(&Value))
        {
            hr = IDispatch_QueryInterface(V_DISPATCH(&Value), &IID_IHTMLXMLHttpRequestFactory, (VOID **)&XhrFactory);
            ok(hr == S_OK, "QueryInterface(IHTMLXMLHttpRequestFactory) returned %08lx\n", hr);
        }
        VariantClear(&Value);
        IHTMLWindow5_Release(Window5);
    }

    LoadText(Document, SecondPage);

    V_VT(&Empty) = VT_EMPTY;
    if (ImageFactory)
    {
        hr = IHTMLImageElementFactory_create(ImageFactory, Empty, Empty, &Image);
        ok(hr == S_OK, "IHTMLImageElementFactory::create returned %08lx\n", hr);
        ok(Image != NULL, "IHTMLImageElementFactory::create returned no element\n");
        if (Image)
            IHTMLImgElement_Release(Image);
        IHTMLImageElementFactory_Release(ImageFactory);
    }
    if (OptionFactory)
    {
        hr = IHTMLOptionElementFactory_create(OptionFactory, Empty, Empty, Empty, Empty, &Option);
        ok(hr == S_OK, "IHTMLOptionElementFactory::create returned %08lx\n", hr);
        ok(Option != NULL, "IHTMLOptionElementFactory::create returned no element\n");
        if (Option)
            IHTMLOptionElement_Release(Option);
        IHTMLOptionElementFactory_Release(OptionFactory);
    }
    if (XhrFactory)
    {
        hr = IHTMLXMLHttpRequestFactory_create(XhrFactory, &Xhr);
        ok(hr == S_OK, "IHTMLXMLHttpRequestFactory::create returned %08lx\n", hr);
        ok(Xhr != NULL, "IHTMLXMLHttpRequestFactory::create returned no object\n");
        if (Xhr)
            IHTMLXMLHttpRequest_Release(Xhr);
        IHTMLXMLHttpRequestFactory_Release(XhrFactory);
    }

    IHTMLWindow2_Release(Window);
    IHTMLDocument2_Release(Document);
    CoUninitialize();
}
