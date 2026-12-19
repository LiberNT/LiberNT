/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Named items of IHTMLAttributeCollection in document mode 8: the parsed attributes with their
 *              specified and expando flags, looked up by name and through item. Windows 11 lists every
 *              attribute of a parsed element (about 130), so only named items are checked here.
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <dispex.h>
#include <mshtml.h>
#include <mshtmdid.h>

static const CHAR Mode8Page[] =
    "<!DOCTYPE html><html><head><meta http-equiv=\"x-ua-compatible\" content=\"IE=8\"></head><body>"
    "<span id=\"s\" title=\"t\" foo=\"bar\"></span>"
    "</body></html>";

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

static BOOL SameObject(IUnknown *Left, IUnknown *Right)
{
    IUnknown *A = NULL, *B = NULL;
    BOOL Same;

    if (!Left || !Right)
        return Left == Right;
    IUnknown_QueryInterface(Left, &IID_IUnknown, (VOID **)&A);
    IUnknown_QueryInterface(Right, &IID_IUnknown, (VOID **)&B);
    Same = A && A == B;
    if (A)
        IUnknown_Release(A);
    if (B)
        IUnknown_Release(B);
    return Same;
}

static IHTMLAttributeCollection *Attributes(IHTMLDocument2 *Document, LPCWSTR Tag)
{
    IHTMLDocument3 *Document3 = NULL;
    IHTMLElementCollection *Tags = NULL;
    IDispatch *First = NULL;
    IHTMLElement *Element = NULL;
    IHTMLDOMNode *Node = NULL;
    IDispatch *Dispatch = NULL;
    IHTMLAttributeCollection *Collection = NULL;
    VARIANT Index, Unused;
    BSTR Name = SysAllocString(Tag);
    HRESULT hr;

    IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument3, (VOID **)&Document3);
    if (Document3)
    {
        IHTMLDocument3_getElementsByTagName(Document3, Name, &Tags);
        IHTMLDocument3_Release(Document3);
    }
    SysFreeString(Name);
    ok(Tags != NULL, "no %ls elements\n", Tag);
    if (!Tags)
        return NULL;
    V_VT(&Index) = VT_I4;
    V_I4(&Index) = 0;
    V_VT(&Unused) = VT_EMPTY;
    IHTMLElementCollection_item(Tags, Index, Unused, &First);
    IHTMLElementCollection_Release(Tags);
    if (First)
    {
        IDispatch_QueryInterface(First, &IID_IHTMLElement, (VOID **)&Element);
        IDispatch_Release(First);
    }
    ok(Element != NULL, "no %ls element\n", Tag);
    if (!Element)
        return NULL;
    IHTMLElement_QueryInterface(Element, &IID_IHTMLDOMNode, (VOID **)&Node);
    IHTMLElement_Release(Element);
    ok(Node != NULL, "no IHTMLDOMNode on %ls\n", Tag);
    if (!Node)
        return NULL;
    hr = IHTMLDOMNode_get_attributes(Node, &Dispatch);
    IHTMLDOMNode_Release(Node);
    ok(hr == S_OK && Dispatch != NULL, "get_attributes on %ls returned %08lx, %p\n", Tag, hr, Dispatch);
    if (!Dispatch)
        return NULL;
    IDispatch_QueryInterface(Dispatch, &IID_IHTMLAttributeCollection, (VOID **)&Collection);
    IDispatch_Release(Dispatch);
    ok(Collection != NULL, "no IHTMLAttributeCollection on %ls\n", Tag);
    return Collection;
}

static IHTMLDOMAttribute *NamedItem(IHTMLAttributeCollection *Collection, LPCWSTR Name)
{
    IHTMLAttributeCollection2 *Collection2 = NULL;
    IHTMLDOMAttribute *Attribute = NULL;
    BSTR NameBstr = SysAllocString(Name);

    IHTMLAttributeCollection_QueryInterface(Collection, &IID_IHTMLAttributeCollection2, (VOID **)&Collection2);
    ok(Collection2 != NULL, "no IHTMLAttributeCollection2\n");
    if (Collection2)
    {
        IHTMLAttributeCollection2_getNamedItem(Collection2, NameBstr, &Attribute);
        IHTMLAttributeCollection2_Release(Collection2);
    }
    SysFreeString(NameBstr);
    return Attribute;
}

static IHTMLDOMAttribute *ItemByName(IHTMLAttributeCollection *Collection, LPCWSTR Name)
{
    IDispatch *Dispatch = NULL;
    IHTMLDOMAttribute *Attribute = NULL;
    VARIANT Which;

    V_VT(&Which) = VT_BSTR;
    V_BSTR(&Which) = SysAllocString(Name);
    IHTMLAttributeCollection_item(Collection, &Which, &Dispatch);
    SysFreeString(V_BSTR(&Which));
    if (!Dispatch)
        return NULL;
    IDispatch_QueryInterface(Dispatch, &IID_IHTMLDOMAttribute, (VOID **)&Attribute);
    IDispatch_Release(Dispatch);
    ok(Attribute != NULL, "item(%ls) is not an IHTMLDOMAttribute\n", Name);
    return Attribute;
}

/* Name NULL: the named item does not exist */
static VOID CheckAttribute(IHTMLDOMAttribute *Attribute, LPCWSTR What, LPCWSTR Name, LPCWSTR Value, VARIANT_BOOL Specified, VARIANT_BOOL Expando)
{
    BSTR NodeName = NULL;
    VARIANT NodeValue;
    VARIANT_BOOL Flag = VARIANT_FALSE;
    IHTMLDOMAttribute2 *Attribute2 = NULL;
    HRESULT hr;

    if (!Name)
    {
        ok(Attribute == NULL, "%ls: found an item, expected none\n", What);
        return;
    }
    if (!Attribute)
        return;
    hr = IHTMLDOMAttribute_get_nodeName(Attribute, &NodeName);
    ok(hr == S_OK && NodeName && !wcscmp(NodeName, Name), "%ls: nodeName = %ls, expected %ls\n", What, NodeName ? NodeName : L"(null)", Name);
    SysFreeString(NodeName);
    VariantInit(&NodeValue);
    hr = IHTMLDOMAttribute_get_nodeValue(Attribute, &NodeValue);
    ok(hr == S_OK && V_VT(&NodeValue) == VT_BSTR && V_BSTR(&NodeValue) && !wcscmp(V_BSTR(&NodeValue), Value),
       "%ls: nodeValue vt %u, expected the string %ls\n", What, V_VT(&NodeValue), Value);
    VariantClear(&NodeValue);
    hr = IHTMLDOMAttribute_get_specified(Attribute, &Flag);
    ok(hr == S_OK && Flag == Specified, "%ls: specified = %d, expected %d\n", What, Flag, Specified);
    hr = IHTMLDOMAttribute_QueryInterface(Attribute, &IID_IHTMLDOMAttribute2, (VOID **)&Attribute2);
    ok(hr == S_OK && Attribute2 != NULL, "%ls: no IHTMLDOMAttribute2 (%08lx)\n", What, hr);
    Flag = VARIANT_FALSE;
    hr = Attribute2 ? IHTMLDOMAttribute2_get_expando(Attribute2, &Flag) : E_NOINTERFACE;
    ok(hr == S_OK && Flag == Expando, "%ls: expando = %d, expected %d\n", What, Flag, Expando);
    if (Attribute2)
        IHTMLDOMAttribute2_Release(Attribute2);
}

static VOID CheckNamed(IHTMLAttributeCollection *Collection, LPCWSTR What, LPCWSTR Name, LPCWSTR Value, VARIANT_BOOL Specified, VARIANT_BOOL Expando)
{
    IHTMLDOMAttribute *Attribute = NamedItem(Collection, Name);

    CheckAttribute(Attribute, What, Name, Value, Specified, Expando);
    if (Attribute)
        IHTMLDOMAttribute_Release(Attribute);
}

static VOID TestParsed(IHTMLDocument2 *Document)
{
    IHTMLAttributeCollection *Collection = Attributes(Document, L"span"), *Again;
    IHTMLDOMAttribute *Attribute;

    if (!Collection)
        return;
    CheckNamed(Collection, L"span id", L"id", L"s", VARIANT_TRUE, VARIANT_FALSE);
    CheckNamed(Collection, L"span title", L"title", L"t", VARIANT_TRUE, VARIANT_FALSE);
    CheckNamed(Collection, L"span foo", L"foo", L"bar", VARIANT_TRUE, VARIANT_TRUE);
    CheckNamed(Collection, L"span className", L"className", NULL, VARIANT_FALSE, VARIANT_FALSE);
    Attribute = ItemByName(Collection, L"id");
    CheckAttribute(Attribute, L"span item(id)", L"id", L"s", VARIANT_TRUE, VARIANT_FALSE);
    if (Attribute)
        IHTMLDOMAttribute_Release(Attribute);
    Again = Attributes(Document, L"span");
    ok(SameObject((IUnknown *)Again, (IUnknown *)Collection), "attributes is not the same object\n");
    if (Again)
        IHTMLAttributeCollection_Release(Again);
    IHTMLAttributeCollection_Release(Collection);
}

/* A property attribute that is not set gives NULL here, unlike IHTMLElement4 (dom.c) */
static VOID TestUnsetAttributeNode(IHTMLDocument2 *Document)
{
    IHTMLElement *Body = NULL;
    IHTMLElement6 *Element = NULL;
    IHTMLDOMAttribute2 *Attribute = NULL;
    BSTR Name;
    HRESULT hr;

    hr = IHTMLDocument2_get_body(Document, &Body);
    ok(hr == S_OK && Body != NULL, "get_body returned %08lx %p\n", hr, Body);
    if (!Body)
        return;
    hr = IHTMLElement_QueryInterface(Body, &IID_IHTMLElement6, (VOID **)&Element);
    ok(hr == S_OK, "QueryInterface(IID_IHTMLElement6) returned %08lx\n", hr);
    if (Element)
    {
        Name = SysAllocString(L"title");
        Attribute = (IHTMLDOMAttribute2 *)(ULONG_PTR)1;
        hr = IHTMLElement6_getAttributeNode(Element, Name, &Attribute);
        ok(hr == S_OK && Attribute == NULL,
           "getAttributeNode(title) of a body without a title returned %08lx %p, expected NULL\n", hr, Attribute);
        hr = IHTMLElement_put_title(Body, Name);
        ok(hr == S_OK, "put_title returned %08lx\n", hr);
        hr = IHTMLElement6_getAttributeNode(Element, Name, &Attribute);
        ok(hr == S_OK && Attribute != NULL, "getAttributeNode(title) after put_title returned %08lx %p, expected an attribute\n",
           hr, Attribute);
        if (Attribute)
            IHTMLDOMAttribute2_Release(Attribute);
        SysFreeString(Name);
        IHTMLElement6_Release(Element);
    }
    IHTMLElement_Release(Body);
}

/* document.all finds the new element of the id after innerHTML (dom.c test_textarea_element) */
static IHTMLElement *ElementByName(IHTMLDocument2 *Document, LPCWSTR Id)
{
    IHTMLElementCollection *All = NULL;
    IDispatch *Dispatch = NULL;
    IHTMLElement *Element = NULL;
    VARIANT Name, Index;
    BSTR Text = SysAllocString(Id);

    VariantInit(&Index);
    V_VT(&Name) = VT_BSTR;
    V_BSTR(&Name) = Text;
    IHTMLDocument2_get_all(Document, &All);
    if (All)
    {
        IHTMLElementCollection_item(All, Name, Index, &Dispatch);
        IHTMLElementCollection_Release(All);
    }
    SysFreeString(Text);
    if (Dispatch)
    {
        IDispatch_QueryInterface(Dispatch, &IID_IHTMLElement, (VOID **)&Element);
        IDispatch_Release(Dispatch);
    }
    return Element;
}

static VOID TestElementByNameAfterReplace(IHTMLDocument2 *Document)
{
    IHTMLElement *Body = NULL, *Parent = NULL, *Element = NULL;
    BSTR Html;
    HRESULT hr;

    hr = IHTMLDocument2_get_body(Document, &Body);
    ok(hr == S_OK && Body != NULL, "get_body returned %08lx %p\n", hr, Body);
    if (!Body)
        return;
    Html = SysAllocString(L"<div id=parentdiv></div>");
    hr = IHTMLElement_put_innerHTML(Body, Html);
    ok(hr == S_OK, "put_innerHTML returned %08lx\n", hr);
    SysFreeString(Html);
    Parent = ElementByName(Document, L"parentdiv");
    ok(Parent != NULL, "document.all.item(parentdiv) found no element\n");
    if (!Parent)
    {
        IHTMLElement_Release(Body);
        return;
    }
    Html = SysAllocString(L"<form id=fid><textarea id=ta></textarea></form>");
    hr = IHTMLElement_put_innerHTML(Parent, Html);
    ok(hr == S_OK, "put_innerHTML returned %08lx\n", hr);
    SysFreeString(Html);
    Element = ElementByName(Document, L"ta");
    ok(Element != NULL, "document.all.item(ta) found no element\n");
    if (Element)
    {
        /* dom.c reads the form of the textarea before it replaces the content */
        IHTMLTextAreaElement *TextArea = NULL;

        hr = IHTMLElement_QueryInterface(Element, &IID_IHTMLTextAreaElement, (VOID **)&TextArea);
        ok(hr == S_OK, "QueryInterface(IID_IHTMLTextAreaElement) returned %08lx\n", hr);
        if (TextArea)
        {
            IHTMLFormElement *Form = NULL;

            hr = IHTMLTextAreaElement_get_form(TextArea, &Form);
            ok(hr == S_OK && Form != NULL, "get_form returned %08lx %p\n", hr, Form);
            if (Form)
                IHTMLFormElement_Release(Form);
            IHTMLTextAreaElement_Release(TextArea);
        }
    }
    if (Element)
        IHTMLElement_Release(Element);
    Html = SysAllocString(L"<textarea id=ta></textarea>");
    hr = IHTMLElement_put_innerHTML(Parent, Html);
    ok(hr == S_OK, "put_innerHTML again returned %08lx\n", hr);
    SysFreeString(Html);
    Element = ElementByName(Document, L"ta");
    ok(Element != NULL, "document.all.item(ta) found no element after innerHTML replaced it (dom.c test_textarea_element)\n");
    if (Element)
        IHTMLElement_Release(Element);
    IHTMLElement_Release(Parent);
    IHTMLElement_Release(Body);
}

/* The collection answers a property node with no value, not specified (dom.c) */
static VOID TestPropertyAttributeAfterSet(IHTMLDocument2 *Document)
{
    IHTMLElementCollection *All = NULL;
    IHTMLAttributeCollection *Collection = NULL;
    IHTMLAttributeCollection2 *Collection2 = NULL;
    IHTMLDOMAttribute *Attribute = NULL;
    IHTMLElement *Element = NULL;
    IDispatch *Dispatch = NULL;
    VARIANT Name, Index, Value;
    VARIANT_BOOL Specified = VARIANT_TRUE;
    HRESULT hr;

    VariantInit(&Index);
    V_VT(&Name) = VT_BSTR;
    V_BSTR(&Name) = SysAllocString(L"b");
    IHTMLDocument2_get_all(Document, &All);
    if (All)
    {
        IHTMLElementCollection_item(All, Name, Index, &Dispatch);
        IHTMLElementCollection_Release(All);
    }
    SysFreeString(V_BSTR(&Name));
    if (Dispatch)
    {
        IDispatch_QueryInterface(Dispatch, &IID_IHTMLElement, (VOID **)&Element);
        IDispatch_Release(Dispatch);
    }
    ok(Element != NULL, "no button in the page\n");
    if (!Element)
        return;
    V_VT(&Name) = VT_BSTR;
    V_BSTR(&Name) = SysAllocString(L"formaction");
    V_VT(&Value) = VT_BSTR;
    V_BSTR(&Value) = SysAllocString(L"x.htm");
    hr = IHTMLElement_setAttribute(Element, V_BSTR(&Name), Value, 0);
    ok(hr == S_OK, "setAttribute(formaction) returned %08lx\n", hr);
    VariantClear(&Value);
    IHTMLElement_Release(Element);

    Collection = Attributes(Document, L"button");
    ok(Collection != NULL, "no attribute collection of the button\n");
    if (!Collection)
    {
        SysFreeString(V_BSTR(&Name));
        return;
    }
    hr = IHTMLAttributeCollection_QueryInterface(Collection, &IID_IHTMLAttributeCollection2, (VOID **)&Collection2);
    ok(hr == S_OK, "QueryInterface(IID_IHTMLAttributeCollection2) returned %08lx\n", hr);
    if (Collection2)
    {
        Attribute = NULL;
        hr = IHTMLAttributeCollection2_getNamedItem(Collection2, V_BSTR(&Name), &Attribute);
        ok(hr == S_OK && Attribute != NULL, "getNamedItem(formaction) after setAttribute returned %08lx %p\n", hr, Attribute);
        if (Attribute)
        {
            VariantInit(&Value);
            hr = IHTMLDOMAttribute_get_nodeValue(Attribute, &Value);
            ok(hr == S_OK && V_VT(&Value) == VT_NULL, "nodeValue of formaction after setAttribute is %d (%08lx), expected VT_NULL\n",
               V_VT(&Value), hr);
            VariantClear(&Value);
            hr = IHTMLDOMAttribute_get_specified(Attribute, &Specified);
            ok(hr == S_OK && Specified == VARIANT_FALSE, "specified of formaction after setAttribute is %x (%08lx), expected FALSE\n",
               Specified, hr);
            IHTMLDOMAttribute_Release(Attribute);
        }
        IHTMLAttributeCollection2_Release(Collection2);
    }
    SysFreeString(V_BSTR(&Name));
}

/* An expando set through IDispatchEx is a specified attribute node with its value (dom.c) */
static VOID TestExpandoAttribute(IHTMLDocument2 *Document)
{
    IHTMLElementCollection *All = NULL;
    IHTMLElement4 *Element4 = NULL;
    IDispatchEx *Dispex = NULL;
    IDispatch *Dispatch = NULL;
    IHTMLDOMAttribute *Attribute = NULL;
    DISPPARAMS Params;
    VARIANT Name, Index, Value, Result;
    DISPID Id = DISPID_UNKNOWN, Named = DISPID_PROPERTYPUT;
    BSTR Text;
    VARIANT_BOOL Specified = VARIANT_FALSE;
    HRESULT hr;

    VariantInit(&Index);
    V_VT(&Name) = VT_BSTR;
    V_BSTR(&Name) = SysAllocString(L"b");
    IHTMLDocument2_get_all(Document, &All);
    if (All)
    {
        IHTMLElementCollection_item(All, Name, Index, &Dispatch);
        IHTMLElementCollection_Release(All);
    }
    SysFreeString(V_BSTR(&Name));
    if (Dispatch)
    {
        IDispatch_QueryInterface(Dispatch, &IID_IDispatchEx, (VOID **)&Dispex);
        IDispatch_QueryInterface(Dispatch, &IID_IHTMLElement4, (VOID **)&Element4);
        IDispatch_Release(Dispatch);
    }
    ok(Dispex != NULL && Element4 != NULL, "no IDispatchEx and IHTMLElement4 of the button: %p %p\n", Dispex, Element4);
    if (!Dispex || !Element4)
        return;
    Text = SysAllocString(L"dispprop");
    hr = IDispatchEx_GetDispID(Dispex, Text, fdexNameEnsure | fdexNameCaseSensitive, &Id);
    ok(hr == S_OK, "GetDispID(dispprop) returned %08lx\n", hr);
    Params.rgvarg = &Value;
    Params.rgdispidNamedArgs = &Named;
    Params.cArgs = 1;
    Params.cNamedArgs = 1;
    V_VT(&Value) = VT_I4;
    V_I4(&Value) = 100;
    hr = IDispatchEx_InvokeEx(Dispex, Id, 0, DISPATCH_PROPERTYPUT, &Params, NULL, NULL, NULL);
    ok(hr == S_OK, "put of dispprop returned %08lx\n", hr);
    Attribute = NULL;
    hr = IHTMLElement4_getAttributeNode(Element4, Text, &Attribute);
    ok(hr == S_OK && Attribute != NULL, "getAttributeNode(dispprop) returned %08lx %p\n", hr, Attribute);
    SysFreeString(Text);
    if (Attribute)
    {
        VariantInit(&Result);
        hr = IHTMLDOMAttribute_get_nodeValue(Attribute, &Result);
        ok(hr == S_OK && V_VT(&Result) == VT_I4 && V_I4(&Result) == 100, "nodeValue of dispprop is %ld (%08lx), expected 100\n",
           V_VT(&Result) == VT_I4 ? V_I4(&Result) : 0, hr);
        VariantClear(&Result);
        hr = IHTMLDOMAttribute_get_specified(Attribute, &Specified);
        ok(hr == S_OK && Specified == VARIANT_TRUE, "specified of dispprop is %x (%08lx), expected TRUE\n", Specified, hr);
        IHTMLDOMAttribute_Release(Attribute);
    }
    IHTMLElement4_Release(Element4);
    IDispatchEx_Release(Dispex);
}

/* The property calls of dom.c prop_tests: one variant in through IDispatchEx, one variant out */
static HRESULT PutProperty(IHTMLElement *Element, LPCWSTR Name, VARIANT *Value)
{
    IDispatchEx *Dispatch = NULL;
    DISPID Id = DISPID_UNKNOWN, Named = DISPID_PROPERTYPUT;
    DISPPARAMS Params = { NULL, &Named, 1, 1 };
    BSTR Property;
    HRESULT hr;

    Property = SysAllocString(Name);
    hr = IHTMLElement_QueryInterface(Element, &IID_IDispatchEx, (VOID **)&Dispatch);
    ok(hr == S_OK, "QueryInterface(IID_IDispatchEx) returned %08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDispatchEx_GetDispID(Dispatch, Property, fdexNameCaseInsensitive, &Id);
        ok(hr == S_OK, "GetDispID(%ls) returned %08lx\n", Name, hr);
        if (SUCCEEDED(hr))
        {
            Params.rgvarg = Value;
            hr = IDispatchEx_InvokeEx(Dispatch, Id, 0, DISPATCH_PROPERTYPUT, &Params, NULL, NULL, NULL);
        }
        IDispatchEx_Release(Dispatch);
    }
    SysFreeString(Property);
    return hr;
}

static HRESULT GetProperty(IHTMLElement *Element, LPCWSTR Name, VARIANT *Value)
{
    IDispatchEx *Dispatch = NULL;
    DISPID Id = DISPID_UNKNOWN;
    DISPPARAMS Params = { 0 };
    BSTR Property;
    HRESULT hr;

    VariantInit(Value);
    Property = SysAllocString(Name);
    hr = IHTMLElement_QueryInterface(Element, &IID_IDispatchEx, (VOID **)&Dispatch);
    if (SUCCEEDED(hr))
    {
        hr = IDispatchEx_GetDispID(Dispatch, Property, fdexNameCaseInsensitive, &Id);
        if (SUCCEEDED(hr))
            hr = IDispatchEx_InvokeEx(Dispatch, Id, 0, DISPATCH_PROPERTYGET, &Params, Value, NULL, NULL);
        IDispatchEx_Release(Dispatch);
    }
    SysFreeString(Property);
    return hr;
}

static HRESULT GetStringProperty(IHTMLElement *Element, LPCWSTR Name, BSTR *Text)
{
    VARIANT Value;
    HRESULT hr;

    *Text = NULL;
    hr = GetProperty(Element, Name, &Value);
    if (SUCCEEDED(hr) && V_VT(&Value) == VT_BSTR && V_BSTR(&Value))
        *Text = SysAllocString(V_BSTR(&Value));
    VariantClear(&Value);
    return hr;
}

/* A missing attribute property answers a NULL BSTR (dom.c prop_tests) */
static VOID TestAttributePropertyDefaults(IHTMLDocument2 *Document)
{
    IHTMLElement *Element = NULL;
    IHTMLPhraseElement2 *Phrase = NULL;
    IHTMLBlockElement *Block = NULL;
    VARIANT Value;
    BSTR Tag, Text;
    HRESULT hr;

    Tag = SysAllocString(L"b");
    hr = IHTMLDocument2_createElement(Document, Tag, &Element);
    ok(hr == S_OK && Element != NULL, "createElement(b) returned %08lx %p\n", hr, Element);
    SysFreeString(Tag);
    if (!Element)
        return;
    hr = IHTMLElement_QueryInterface(Element, &IID_IHTMLPhraseElement2, (VOID **)&Phrase);
    ok(hr == S_OK, "QueryInterface(IID_IHTMLPhraseElement2) returned %08lx\n", hr);
    Text = (BSTR)(ULONG_PTR)1;
    if (Phrase)
    {
        hr = IHTMLPhraseElement2_get_cite(Phrase, &Text);
        ok(hr == S_OK && Text == NULL, "cite of a b without one is %p (%08lx), expected an empty string\n", Text, hr);
        IHTMLPhraseElement2_Release(Phrase);
    }
    VariantInit(&Value);
    Tag = SysAllocString(L"cite");
    hr = IHTMLElement_getAttribute(Element, Tag, 0, &Value);
    ok(hr == S_OK && V_VT(&Value) == VT_BSTR && V_BSTR(&Value) == NULL,
       "getAttribute(cite) of a b without it is vt %d %p (%08lx), expected an empty string\n", V_VT(&Value), V_BSTR(&Value), hr);
    VariantClear(&Value);
    SysFreeString(Tag);
    V_VT(&Value) = VT_NULL;
    hr = PutProperty(Element, L"title", &Value);
    ok(hr == S_OK, "put of null into title returned %08lx\n", hr);
    Text = NULL;
    hr = GetStringProperty(Element, L"title", &Text);
    ok(hr == S_OK && Text && !wcscmp(Text, L"null"), "title after a null put is \"%ls\" (%08lx), expected \"null\"\n",
       Text ? Text : L"(null)", hr);
    SysFreeString(Text);
    V_VT(&Value) = VT_NULL;
    hr = PutProperty(Element, L"cite", &Value);
    ok(hr == S_OK, "put of null into cite returned %08lx\n", hr);
    Text = NULL;
    hr = GetStringProperty(Element, L"cite", &Text);
    ok(hr == S_OK && Text && !wcscmp(Text, L"null"), "cite after a null put is \"%ls\" (%08lx), expected \"null\"\n",
       Text ? Text : L"(null)", hr);
    SysFreeString(Text);
    IHTMLElement_Release(Element);

    Tag = SysAllocString(L"pre");
    Element = NULL;
    hr = IHTMLDocument2_createElement(Document, Tag, &Element);
    ok(hr == S_OK && Element != NULL, "createElement(pre) returned %08lx %p\n", hr, Element);
    SysFreeString(Tag);
    if (Element)
    {
        V_VT(&Value) = VT_NULL;
        hr = PutProperty(Element, L"clear", &Value);
        ok(hr == E_INVALIDARG, "put of null into clear of a pre returned %08lx, expected E_INVALIDARG\n", hr);
        IHTMLElement_Release(Element);
    }

    Tag = SysAllocString(L"center");
    Element = NULL;
    hr = IHTMLDocument2_createElement(Document, Tag, &Element);
    ok(hr == S_OK && Element != NULL, "createElement(center) returned %08lx %p\n", hr, Element);
    SysFreeString(Tag);
    if (Element)
    {
        hr = IHTMLElement_QueryInterface(Element, &IID_IHTMLBlockElement, (VOID **)&Block);
        ok(hr == S_OK, "QueryInterface(IID_IHTMLBlockElement) returned %08lx\n", hr);
        Text = (BSTR)(ULONG_PTR)1;
        if (Block)
        {
            hr = IHTMLBlockElement_get_clear(Block, &Text);
            ok(hr == S_OK && Text == NULL, "clear of a center without one is %p (%08lx), expected an empty string\n", Text, hr);
            IHTMLBlockElement_Release(Block);
        }
        VariantInit(&Value);
        Tag = SysAllocString(L"clear");
        hr = IHTMLElement_getAttribute(Element, Tag, 0, &Value);
        ok(hr == S_OK && V_VT(&Value) == VT_BSTR && V_BSTR(&Value) == NULL,
           "getAttribute(clear) of a center without it is vt %d %p (%08lx), expected an empty string\n", V_VT(&Value), V_BSTR(&Value), hr);
        VariantClear(&Value);
        SysFreeString(Tag);
        IHTMLElement_Release(Element);
    }

    Tag = SysAllocString(L"basefont");
    Element = NULL;
    hr = IHTMLDocument2_createElement(Document, Tag, &Element);
    ok(hr == S_OK && Element != NULL, "createElement(basefont) returned %08lx %p\n", hr, Element);
    SysFreeString(Tag);
    if (Element)
    {
        static const struct
        {
            VARTYPE Type;
            LPCWSTR Text;
            HRESULT Result;
            LONG Size;
        }
        Sizes[] =
        {
            { VT_NULL, NULL, S_OK, 0 },
            { VT_BSTR, L"1.5", S_OK, 2 },
            { VT_BSTR, L"abc", DISP_E_TYPEMISMATCH, 2 },
            { VT_BSTR, L"", S_OK, 0 },
        };
        UINT i;

        VariantInit(&Value);
        hr = GetProperty(Element, L"size", &Value);
        ok(hr == S_OK && V_VT(&Value) == VT_I4 && V_I4(&Value) == 3, "size of a basefont without one is vt %d %ld (%08lx), expected 3\n",
           V_VT(&Value), V_VT(&Value) == VT_I4 ? V_I4(&Value) : 0, hr);
        VariantClear(&Value);
        for (i = 0; i < ARRAY_SIZE(Sizes); i++)
        {
            VariantInit(&Value);
            V_VT(&Value) = Sizes[i].Type;
            if (Sizes[i].Type == VT_BSTR)
                V_BSTR(&Value) = SysAllocString(Sizes[i].Text);
            hr = PutProperty(Element, L"size", &Value);
            ok(hr == Sizes[i].Result, "put of %s into size of a basefont returned %08lx, expected %08lx\n",
               Sizes[i].Type == VT_NULL ? "null" : wine_dbgstr_w(Sizes[i].Text), hr, Sizes[i].Result);
            VariantClear(&Value);
            VariantInit(&Value);
            hr = GetProperty(Element, L"size", &Value);
            ok(hr == S_OK && V_VT(&Value) == VT_I4 && V_I4(&Value) == Sizes[i].Size,
               "size of a basefont after put %u is vt %d %ld (%08lx), expected %ld\n", i, V_VT(&Value),
               V_VT(&Value) == VT_I4 ? V_I4(&Value) : 0, hr, Sizes[i].Size);
            VariantClear(&Value);
        }
        IHTMLElement_Release(Element);
    }
}

/* Every typed interface answers the empty string; a number that does not fit overflows (dom.c) */
static VOID TestUnsetElementProperties(IHTMLDocument2 *Document)
{
    IHTMLElement *Element = NULL;
    IHTMLDivElement *Div = NULL;
    IHTMLHRElement *Rule = NULL;
    IHTMLOListElement *List = NULL;
    IHTMLTableCol *Column = NULL;
    IHTMLTableSection *Section = NULL;
    IHTMLFrameBase *FrameBase = NULL;
    IHTMLIFrameElement2 *Frame = NULL;
    IHTMLDatabinding *Binding = NULL;
    VARIANT Value;
    BSTR Tag, Text;
    LONG Start = -1;
    HRESULT hr;

#define check_bstr_null(read, what) \
    do { \
        Text = (BSTR)(ULONG_PTR)1; \
        hr = read; \
        ok(hr == S_OK && Text == NULL, what " is %p (%08lx), expected an empty string\n", Text, hr); \
    } while (0)
#define check_variant_bstr_null(read, what) \
    do { \
        VariantInit(&Value); \
        hr = read; \
        ok(hr == S_OK && V_VT(&Value) == VT_BSTR && V_BSTR(&Value) == NULL, \
           what " is vt %d %p (%08lx), expected an empty string\n", V_VT(&Value), V_BSTR(&Value), hr); \
        VariantClear(&Value); \
    } while (0)

    Tag = SysAllocString(L"div");
    hr = IHTMLDocument2_createElement(Document, Tag, &Element);
    ok(hr == S_OK && Element != NULL, "createElement(div) returned %08lx %p\n", hr, Element);
    SysFreeString(Tag);
    if (Element)
    {
        hr = IHTMLElement_QueryInterface(Element, &IID_IHTMLDivElement, (VOID **)&Div);
        ok(hr == S_OK, "QueryInterface(IID_IHTMLDivElement) returned %08lx\n", hr);
        if (Div)
        {
            check_bstr_null(IHTMLDivElement_get_align(Div, &Text), "align of a div without one");
            IHTMLDivElement_Release(Div);
        }
        IHTMLElement_Release(Element);
    }

    Tag = SysAllocString(L"hr");
    Element = NULL;
    hr = IHTMLDocument2_createElement(Document, Tag, &Element);
    ok(hr == S_OK && Element != NULL, "createElement(hr) returned %08lx %p\n", hr, Element);
    SysFreeString(Tag);
    if (Element)
    {
        hr = IHTMLElement_QueryInterface(Element, &IID_IHTMLHRElement, (VOID **)&Rule);
        ok(hr == S_OK, "QueryInterface(IID_IHTMLHRElement) returned %08lx\n", hr);
        if (Rule)
        {
            check_variant_bstr_null(IHTMLHRElement_get_width(Rule, &Value), "width of an hr without one");
            check_variant_bstr_null(IHTMLHRElement_get_size(Rule, &Value), "size of an hr without one");
            V_VT(&Value) = VT_NULL;
            hr = IHTMLHRElement_put_size(Rule, Value);
            ok(hr == S_OK, "put of null into size of an hr returned %08lx\n", hr);
            check_variant_bstr_null(IHTMLHRElement_get_size(Rule, &Value), "size of an hr after a null put");
            IHTMLHRElement_Release(Rule);
        }
        IHTMLElement_Release(Element);
    }

    Tag = SysAllocString(L"ol");
    Element = NULL;
    hr = IHTMLDocument2_createElement(Document, Tag, &Element);
    ok(hr == S_OK && Element != NULL, "createElement(ol) returned %08lx %p\n", hr, Element);
    SysFreeString(Tag);
    if (Element)
    {
        hr = IHTMLElement_QueryInterface(Element, &IID_IHTMLOListElement, (VOID **)&List);
        ok(hr == S_OK, "QueryInterface(IID_IHTMLOListElement) returned %08lx\n", hr);
        if (List)
        {
            check_bstr_null(IHTMLOListElement_get_type(List, &Text), "type of an ol without one");
            IHTMLOListElement_Release(List);
        }
        VariantInit(&Value);
        V_VT(&Value) = VT_BSTR;
        V_BSTR(&Value) = SysAllocString(L"");
        hr = PutProperty(Element, L"start", &Value);
        ok(hr == S_OK, "put of an empty text into start of an ol returned %08lx\n", hr);
        VariantClear(&Value);
        hr = IHTMLElement_QueryInterface(Element, &IID_IHTMLOListElement, (VOID **)&List);
        if (List)
        {
            Start = -1;
            hr = IHTMLOListElement_get_start(List, &Start);
            ok(hr == S_OK && Start == 0, "start of an ol after an empty put is %ld (%08lx), expected 0\n", Start, hr);
            IHTMLOListElement_Release(List);
        }
        VariantInit(&Value);
        V_VT(&Value) = VT_BSTR;
        V_BSTR(&Value) = SysAllocString(L"99999999999");
        hr = PutProperty(Element, L"start", &Value);
        ok(hr == DISP_E_OVERFLOW, "put of 99999999999 into start of an ol returned %08lx, expected DISP_E_OVERFLOW\n", hr);
        VariantClear(&Value);
        IHTMLElement_Release(Element);
    }

    Tag = SysAllocString(L"col");
    Element = NULL;
    hr = IHTMLDocument2_createElement(Document, Tag, &Element);
    ok(hr == S_OK && Element != NULL, "createElement(col) returned %08lx %p\n", hr, Element);
    SysFreeString(Tag);
    if (Element)
    {
        hr = IHTMLElement_QueryInterface(Element, &IID_IHTMLTableCol, (VOID **)&Column);
        ok(hr == S_OK, "QueryInterface(IID_IHTMLTableCol) returned %08lx\n", hr);
        if (Column)
        {
            check_bstr_null(IHTMLTableCol_get_align(Column, &Text), "align of a col without one");
            Text = SysAllocString(L"");
            hr = IHTMLTableCol_put_align(Column, Text);
            ok(hr == S_OK, "put of an empty text into align of a col returned %08lx\n", hr);
            SysFreeString(Text);
            check_bstr_null(IHTMLTableCol_get_align(Column, &Text), "align of a col after an empty put");
            IHTMLTableCol_Release(Column);
        }
        IHTMLElement_Release(Element);
    }

    Tag = SysAllocString(L"tbody");
    Element = NULL;
    hr = IHTMLDocument2_createElement(Document, Tag, &Element);
    ok(hr == S_OK && Element != NULL, "createElement(tbody) returned %08lx %p\n", hr, Element);
    SysFreeString(Tag);
    if (Element)
    {
        hr = IHTMLElement_QueryInterface(Element, &IID_IHTMLTableSection, (VOID **)&Section);
        ok(hr == S_OK, "QueryInterface(IID_IHTMLTableSection) returned %08lx\n", hr);
        if (Section)
        {
            check_bstr_null(IHTMLTableSection_get_align(Section, &Text), "align of a tbody without one");
            Text = SysAllocString(L"");
            hr = IHTMLTableSection_put_align(Section, Text);
            ok(hr == S_OK, "put of an empty text into align of a tbody returned %08lx\n", hr);
            SysFreeString(Text);
            check_bstr_null(IHTMLTableSection_get_align(Section, &Text), "align of a tbody after an empty put");
            IHTMLTableSection_Release(Section);
        }
        IHTMLElement_Release(Element);
    }

    Tag = SysAllocString(L"iframe");
    Element = NULL;
    hr = IHTMLDocument2_createElement(Document, Tag, &Element);
    ok(hr == S_OK && Element != NULL, "createElement(iframe) returned %08lx %p\n", hr, Element);
    SysFreeString(Tag);
    if (Element)
    {
        hr = IHTMLElement_QueryInterface(Element, &IID_IHTMLFrameBase, (VOID **)&FrameBase);
        ok(hr == S_OK, "QueryInterface(IID_IHTMLFrameBase) returned %08lx\n", hr);
        if (FrameBase)
        {
            check_variant_bstr_null(IHTMLFrameBase_get_marginHeight(FrameBase, &Value), "marginHeight of an iframe without one");
            check_variant_bstr_null(IHTMLFrameBase_get_marginWidth(FrameBase, &Value), "marginWidth of an iframe without one");
            IHTMLFrameBase_Release(FrameBase);
        }
        hr = IHTMLElement_QueryInterface(Element, &IID_IHTMLIFrameElement2, (VOID **)&Frame);
        ok(hr == S_OK, "QueryInterface(IID_IHTMLIFrameElement2) returned %08lx\n", hr);
        if (Frame)
        {
            check_variant_bstr_null(IHTMLIFrameElement2_get_height(Frame, &Value), "height of an iframe without one");
            check_variant_bstr_null(IHTMLIFrameElement2_get_width(Frame, &Value), "width of an iframe without one");
            IHTMLIFrameElement2_Release(Frame);
        }
        IHTMLElement_Release(Element);
    }

    Tag = SysAllocString(L"a");
    Element = NULL;
    hr = IHTMLDocument2_createElement(Document, Tag, &Element);
    ok(hr == S_OK && Element != NULL, "createElement(a) returned %08lx %p\n", hr, Element);
    SysFreeString(Tag);
    if (Element)
    {
        hr = IHTMLElement_QueryInterface(Element, &IID_IHTMLDatabinding, (VOID **)&Binding);
        ok(hr == S_OK, "QueryInterface(IID_IHTMLDatabinding) returned %08lx\n", hr);
        if (Binding)
        {
            check_bstr_null(IHTMLDatabinding_get_dataFld(Binding, &Text), "dataFld of an a without one");
            IHTMLDatabinding_Release(Binding);
        }
        IHTMLElement_Release(Element);
    }
#undef check_bstr_null
#undef check_variant_bstr_null
}

START_TEST(HTMLAttributeCollection)
{
    IHTMLDocument2 *Document;

    OleInitialize(NULL);
    Document = LoadPage(Mode8Page);
    if (Document)
    {
        TestParsed(Document);
        IHTMLDocument2_Release(Document);
    }
    Document = LoadPage("<html><head></head><body><p>plain</p><button id=b>x</button></body></html>");
    if (Document)
    {
        TestUnsetAttributeNode(Document);
        TestPropertyAttributeAfterSet(Document);
        TestExpandoAttribute(Document);
        TestAttributePropertyDefaults(Document);
        TestUnsetElementProperties(Document);
        TestElementByNameAfterReplace(Document);
        IHTMLDocument2_Release(Document);
    }
    OleUninitialize();
}
