/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An attribute node set on an element of another document with IHTMLElement4::setAttributeNode
 *              is the element's attribute, the nodes keep their own values, and the attribute's name is a
 *              named member of the element (dom.c test_attribute_node_across_modes, dom.c:16843-16881)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <dispex.h>
#include <mshtml.h>

static const CHAR Page[] = "<html></html>";

/* the second document, in document mode 9 */
static const CHAR Page9[] =
    "<html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=9\"></head><body></body></html>";

static const WCHAR Name[] = L"testattr";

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
    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(hr == S_OK, "CreateStreamOnHGlobal returned %08lx\n", hr);
    if (Stream)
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

/* IHTMLDocument5::createAttribute and IHTMLDOMAttribute2::put_value (dom.c:16849-16854) */
static IHTMLDOMAttribute *CreateAttribute(IHTMLDocument2 *Document, LPCWSTR Value)
{
    IHTMLDocument5 *Document5 = NULL;
    IHTMLDOMAttribute *Attribute = NULL;
    IHTMLDOMAttribute2 *Attribute2 = NULL;
    BSTR Text;
    HRESULT hr;

    hr = IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument5, (VOID **)&Document5);
    ok(hr == S_OK, "QueryInterface(IID_IHTMLDocument5) returned %08lx\n", hr);
    if (!Document5)
        return NULL;
    Text = SysAllocString(Name);
    hr = IHTMLDocument5_createAttribute(Document5, Text, &Attribute);
    ok(hr == S_OK, "createAttribute returned %08lx\n", hr);
    SysFreeString(Text);
    IHTMLDocument5_Release(Document5);
    if (!Attribute)
        return NULL;
    hr = IHTMLDOMAttribute_QueryInterface(Attribute, &IID_IHTMLDOMAttribute2, (VOID **)&Attribute2);
    ok(hr == S_OK, "QueryInterface(IID_IHTMLDOMAttribute2) returned %08lx\n", hr);
    if (Attribute2)
    {
        Text = SysAllocString(Value);
        hr = IHTMLDOMAttribute2_put_value(Attribute2, Text);
        ok(hr == S_OK, "put_value returned %08lx\n", hr);
        SysFreeString(Text);
        IHTMLDOMAttribute2_Release(Attribute2);
    }
    return Attribute;
}

/* the value of the attribute node (dom.c:16855-16856 and 16870-16871: test_attr_value) */
static VOID CheckAttributeValue(IHTMLDOMAttribute *Attribute, LPCWSTR Expected)
{
    IHTMLDOMAttribute2 *Attribute2 = NULL;
    BSTR Value = NULL;
    HRESULT hr;

    hr = IHTMLDOMAttribute_QueryInterface(Attribute, &IID_IHTMLDOMAttribute2, (VOID **)&Attribute2);
    ok(hr == S_OK, "QueryInterface(IID_IHTMLDOMAttribute2) returned %08lx\n", hr);
    if (!Attribute2)
        return;
    hr = IHTMLDOMAttribute2_get_value(Attribute2, &Value);
    ok(hr == S_OK, "get_value returned %08lx\n", hr);
    ok(Value && !wcscmp(Value, Expected), "the attribute node created with %s has the value %s\n",
       wine_dbgstr_w(Expected), wine_dbgstr_w(Value));
    SysFreeString(Value);
    IHTMLDOMAttribute2_Release(Attribute2);
}

/* the element's attribute (dom.c:16872-16873: test_elem_attr, test_elem_attr_todo) */
static VOID CheckElementAttribute(IHTMLElement *Element, LPCWSTR Expected)
{
    VARIANT Value;
    BSTR Text;
    HRESULT hr;

    VariantInit(&Value);
    Text = SysAllocString(Name);
    hr = IHTMLElement_getAttribute(Element, Text, 0, &Value);
    SysFreeString(Text);
    ok(hr == S_OK, "getAttribute returned %08lx\n", hr);
    ok(V_VT(&Value) == VT_BSTR && V_BSTR(&Value) && !wcscmp(V_BSTR(&Value), Expected),
       "the element's attribute testattr is %s, expected %s\n",
       V_VT(&Value) == VT_BSTR ? wine_dbgstr_w(V_BSTR(&Value)) : wine_dbgstr_w(L"(not a string)"),
       wine_dbgstr_w(Expected));
    VariantClear(&Value);
}

/* The member name is asked for only when the name resolves, as dom.c does */
static HRESULT MemberName(IHTMLElement *Element, BSTR *Text)
{
    IDispatchEx *DispatchEx = NULL;
    LPOLESTR Names[1] = { (LPOLESTR)Name };
    DISPID Id = DISPID_UNKNOWN;
    HRESULT hr;

    *Text = NULL;
    hr = IHTMLElement_GetIDsOfNames(Element, &IID_NULL, Names, 1, 0, &Id);
    if (hr != S_OK || Id == DISPID_UNKNOWN)
        return hr;
    hr = IHTMLElement_QueryInterface(Element, &IID_IDispatchEx, (VOID **)&DispatchEx);
    ok(hr == S_OK && DispatchEx, "QueryInterface(IID_IDispatchEx) of the element returned %08lx\n", hr);
    if (!DispatchEx)
        return E_NOINTERFACE;
    hr = IDispatchEx_GetMemberName(DispatchEx, Id, Text);
    IDispatchEx_Release(DispatchEx);
    return hr;
}

/* the document mode of a document (dom.c:16826-16832 and 16840: 5 and 9) */
static FLOAT DocumentMode(IHTMLDocument2 *Document)
{
    IHTMLDocument6 *Document6 = NULL;
    VARIANT Value;
    FLOAT Mode = 0;

    VariantInit(&Value);
    if (SUCCEEDED(IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument6, (VOID **)&Document6)))
    {
        if (SUCCEEDED(IHTMLDocument6_get_documentMode(Document6, &Value)) && V_VT(&Value) == VT_R4)
            Mode = V_R4(&Value);
        VariantClear(&Value);
        IHTMLDocument6_Release(Document6);
    }
    return Mode;
}

START_TEST(AttributeNode)
{
    IHTMLDocument2 *Document = NULL, *Document2 = NULL;
    IHTMLDOMAttribute *Attribute = NULL, *Attribute2 = NULL, *Old = NULL;
    IHTMLElement *Body = NULL, *Body2 = NULL;
    IHTMLElement4 *Body4 = NULL, *Body42 = NULL;
    BSTR Text = NULL;
    HRESULT hr;

    CoInitialize(NULL);
    /* the first document is in mode 5, where an attribute is a member of its element; the second is in mode 9 */
    Document = LoadPage(Page);
    Document2 = LoadPage(Page9);
    if (!Document || !Document2)
        goto Done;
    ok(DocumentMode(Document) == 5, "documentMode of the first document is %g, expected 5\n", DocumentMode(Document));
    ok(DocumentMode(Document2) == 9, "documentMode of the second document is %g, expected 9\n", DocumentMode(Document2));

    Attribute = CreateAttribute(Document, L"attr");
    Attribute2 = CreateAttribute(Document2, L"attr_ie9");
    hr = IHTMLDocument2_get_body(Document, &Body);
    ok(hr == S_OK && Body, "get_body returned %08lx %p\n", hr, Body);
    hr = IHTMLDocument2_get_body(Document2, &Body2);
    ok(hr == S_OK && Body2, "get_body of the second document returned %08lx %p\n", hr, Body2);
    if (!Attribute || !Attribute2 || !Body || !Body2)
        goto Done;
    hr = IHTMLElement_QueryInterface(Body, &IID_IHTMLElement4, (VOID **)&Body4);
    ok(hr == S_OK && Body4, "QueryInterface(IID_IHTMLElement4) of the body returned %08lx\n", hr);
    hr = IHTMLElement_QueryInterface(Body2, &IID_IHTMLElement4, (VOID **)&Body42);
    ok(hr == S_OK && Body42, "QueryInterface(IID_IHTMLElement4) of the second body returned %08lx\n", hr);
    if (!Body4 || !Body42)
        goto Done;

    CheckAttributeValue(Attribute, L"attr");
    CheckAttributeValue(Attribute2, L"attr_ie9");

    hr = MemberName(Body, &Text);
    ok(hr == DISP_E_UNKNOWNNAME && !Text, "before setAttributeNode the name is a member of the element: %08lx\n", hr);
    SysFreeString(Text);
    Text = NULL;
    hr = MemberName(Body2, &Text);
    ok(hr == DISP_E_UNKNOWNNAME && !Text, "before setAttributeNode the name is a member of the second element: %08lx\n",
       hr);
    SysFreeString(Text);
    Text = NULL;

    /* each attribute node goes to the body of the other document (dom.c:16864-16867) */
    Old = (IHTMLDOMAttribute *)0xdeadbeef;
    hr = IHTMLElement4_setAttributeNode(Body4, Attribute2, &Old);
    ok(hr == S_OK, "setAttributeNode returned %08lx\n", hr);
    ok(!Old, "setAttributeNode gave an old attribute %p\n", Old);
    Old = (IHTMLDOMAttribute *)0xdeadbeef;
    hr = IHTMLElement4_setAttributeNode(Body42, Attribute, &Old);
    ok(hr == S_OK, "setAttributeNode on the second element returned %08lx\n", hr);
    ok(!Old, "setAttributeNode on the second element gave an old attribute %p\n", Old);

    /* the nodes keep their own values (dom.c:16870-16871) */
    CheckAttributeValue(Attribute, L"attr");
    CheckAttributeValue(Attribute2, L"attr_ie9");
    /* the elements read the node they were given (dom.c:16872; 16873 is Wine's todo and names "attr") */
    CheckElementAttribute(Body, L"attr_ie9");
    CheckElementAttribute(Body2, L"attr");

    /* the attribute's name is a named member of the element (dom.c:16877-16881) */
    hr = MemberName(Body, &Text);
    ok(hr == S_OK, "after setAttributeNode GetIDsOfNames and GetMemberName of the name returned %08lx\n", hr);
    ok(Text && !wcscmp(Text, Name), "the member name is %s, expected testattr\n", wine_dbgstr_w(Text));
    SysFreeString(Text);

Done:
    if (Body4)
        IHTMLElement4_Release(Body4);
    if (Body42)
        IHTMLElement4_Release(Body42);
    if (Body)
        IHTMLElement_Release(Body);
    if (Body2)
        IHTMLElement_Release(Body2);
    if (Attribute)
        IHTMLDOMAttribute_Release(Attribute);
    if (Attribute2)
        IHTMLDOMAttribute_Release(Attribute2);
    if (Document)
        IHTMLDocument2_Release(Document);
    if (Document2)
        IHTMLDocument2_Release(Document2);
    CoUninitialize();
}
