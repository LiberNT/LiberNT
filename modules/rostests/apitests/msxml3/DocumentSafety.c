/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that every way to reach a document gives the same safety options
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "xslt_test.h"

static const CLSID *RequestClasses[] = { &CLSID_XMLHTTP30, &CLSID_XMLHTTP60 };

static void
TestOwner(UINT Version)
{
    static const DWORD Options[] = { 1, 2, 3, 8, 9, 11 };
    IXMLDOMDocument2 *Document = CreateDocument(Version);
    IXMLDOMNode *Parent, *Clone;
    IXMLDOMDocument *Owner;
    IXMLDOMElement *Root;
    UINT Index;
    HRESULT hr;

    LoadText(Document, "<r/>");
    hr = IXMLDOMDocument2_get_documentElement(Document, &Root);
    ok(hr == S_OK, "documentElement returned %#lx\n", hr);

    for (Index = 0; Index < _countof(Options); ++Index)
    {
        winetest_push_context("Document %u, options %#lx", Version, Options[Index]);
        SetSafety(Document, Options[Index]);

        hr = IXMLDOMElement_get_ownerDocument(Root, &Owner);
        ok(hr == S_OK, "ownerDocument returned %#lx\n", hr);
        ok_hex(GetSafety(Owner), Options[Index]);
        hr = IXMLDOMElement_get_parentNode(Root, &Parent);
        ok(hr == S_OK, "parentNode returned %#lx\n", hr);
        ok_hex(GetSafety(Parent), Options[Index]);
        hr = IXMLDOMDocument2_cloneNode(Document, VARIANT_TRUE, &Clone);
        ok(hr == S_OK, "cloneNode returned %#lx\n", hr);
        ok_hex(GetSafety(Clone), Options[Index]);

        SetSafety(Owner, 0);
        ok_hex(GetSafety(Document), 0);
        ok_hex(GetSafety(Parent), 0);
        ok_hex(GetSafety(Clone), Options[Index]);
        SetSafety(Document, Options[Index]);
        ok_hex(GetSafety(Owner), Options[Index]);
        LoadText(Document, "<s/>");
        ok_hex(GetSafety(Document), Options[Index]);
        LoadText(Document, "<r/>");
        IXMLDOMElement_Release(Root);
        hr = IXMLDOMDocument2_get_documentElement(Document, &Root);
        ok(hr == S_OK, "documentElement returned %#lx\n", hr);

        IXMLDOMNode_Release(Clone);
        IXMLDOMNode_Release(Parent);
        IXMLDOMDocument_Release(Owner);
        winetest_pop_context();
    }
    IXMLDOMElement_Release(Root);
    IXMLDOMDocument2_Release(Document);
}

static void
CheckSave(void *Object, PCSTR Path, HRESULT Expected)
{
    IXMLDOMDocument *Document;
    VARIANT Target, ByRef;
    HRESULT hr;

    hr = IUnknown_QueryInterface((IUnknown *)Object, &IID_IXMLDOMDocument, (void **)&Document);
    ok(hr == S_OK, "IXMLDOMDocument returned %#lx\n", hr);
    V_VT(&Target) = VT_BSTR;
    V_BSTR(&Target) = AllocString(Path);
    V_VT(&ByRef) = VT_BSTR | VT_BYREF;
    V_BSTRREF(&ByRef) = &V_BSTR(&Target);

    DeleteFileA(Path);
    hr = IXMLDOMDocument_save(Document, Target);
    ok(hr == Expected, "save returned %#lx, expected %#lx\n", hr, Expected);
    ok(FileExists(Path) == (Expected == S_OK), "The file %s\n", Expected == S_OK ? "is missing" : "was written");
    DeleteFileA(Path);
    hr = IXMLDOMDocument_save(Document, ByRef);
    ok(hr == Expected, "save by reference returned %#lx, expected %#lx\n", hr, Expected);
    ok(FileExists(Path) == (Expected == S_OK), "The file %s\n", Expected == S_OK ? "is missing" : "was written");
    DeleteFileA(Path);

    VariantClear(&Target);
    IXMLDOMDocument_Release(Document);
}

static void
TestSave(UINT Version)
{
    static const DWORD Options[] = { 0, 1, 2, 3, 8, 9, 11 };
    IXMLDOMDocument2 *Document = CreateDocument(Version), *Other;
    char Path[MAX_PATH], Url[MAX_PATH + 16];
    IXMLDOMDocument *Owner;
    IXMLDOMElement *Root;
    IXMLDOMNode *Clone;
    VARIANT Target;
    UINT Index;
    HRESULT hr;

    TempNames("docsave.xml", Path, Url);
    LoadText(Document, "<r/>");
    for (Index = 0; Index < _countof(Options); ++Index)
    {
        HRESULT Expected = Options[Index] ? E_ACCESSDENIED : S_OK;

        winetest_push_context("Document %u, options %#lx", Version, Options[Index]);
        SetSafety(Document, Options[Index]);
        CheckSave(Document, Path, Expected);
        hr = IXMLDOMDocument2_get_documentElement(Document, &Root);
        ok(hr == S_OK, "documentElement returned %#lx\n", hr);
        hr = IXMLDOMElement_get_ownerDocument(Root, &Owner);
        ok(hr == S_OK, "ownerDocument returned %#lx\n", hr);
        CheckSave(Owner, Path, Expected);
        hr = IXMLDOMDocument2_cloneNode(Document, VARIANT_TRUE, &Clone);
        ok(hr == S_OK, "cloneNode returned %#lx\n", hr);
        CheckSave(Clone, Path, Expected);

        V_VT(&Target) = VT_UNKNOWN;
        hr = CreateStreamOnHGlobal(NULL, TRUE, (IStream **)&V_UNKNOWN(&Target));
        ok(hr == S_OK, "CreateStreamOnHGlobal returned %#lx\n", hr);
        hr = IXMLDOMDocument2_save(Document, Target);
        ok(hr == S_OK, "save to a stream returned %#lx\n", hr);
        VariantClear(&Target);
        Other = CreateDocument(Version);
        V_VT(&Target) = VT_UNKNOWN;
        V_UNKNOWN(&Target) = (IUnknown *)Other;
        hr = IXMLDOMDocument2_save(Document, Target);
        ok(hr == S_OK, "save to a document returned %#lx\n", hr);
        VariantClear(&Target);

        IXMLDOMNode_Release(Clone);
        IXMLDOMDocument_Release(Owner);
        IXMLDOMElement_Release(Root);
        winetest_pop_context();
    }
    IXMLDOMDocument2_Release(Document);
}

static void
TestResponse(UINT Version, PCSTR Url)
{
    static const DWORD Options[] = { 0, 1, 2, 3, 8, 9, 11 };
    IXMLHTTPRequest *Request;
    VARIANT Async, Missing, Empty;
    BSTR Method = SysAllocString(L"GET"), Address = AllocString(Url);
    IDispatch *Response;
    UINT Index;
    HRESULT hr;

    V_VT(&Async) = VT_BOOL;
    V_BOOL(&Async) = VARIANT_FALSE;
    V_VT(&Missing) = VT_ERROR;
    V_ERROR(&Missing) = DISP_E_PARAMNOTFOUND;
    V_VT(&Empty) = VT_EMPTY;

    for (Index = 0; Index < _countof(Options); ++Index)
    {
        winetest_push_context("Request %u, options %#lx", Version, Options[Index]);
        Request = NULL;
        Response = NULL;
        hr = CoCreateInstance(RequestClasses[Version], NULL, CLSCTX_INPROC_SERVER, &IID_IXMLHTTPRequest,
                              (void **)&Request);
        ok(hr == S_OK, "Creating the request returned %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = IXMLHTTPRequest_open(Request, Method, Address, Async, Missing, Missing);
            ok(hr == S_OK, "open returned %#lx\n", hr);
            hr = IXMLHTTPRequest_send(Request, Empty);
            ok(hr == S_OK, "send returned %#lx\n", hr);
            SetSafety(Request, Options[Index]);
            hr = IXMLHTTPRequest_get_responseXML(Request, &Response);
            ok(hr == S_OK && Response, "responseXML returned %#lx\n", hr);
            if (Response)
            {
                ok_hex(GetSafety(Response), Options[Index]);
                IDispatch_Release(Response);
            }
            IXMLHTTPRequest_Release(Request);
        }
        winetest_pop_context();
    }
    SysFreeString(Address);
    SysFreeString(Method);
}

START_TEST(DocumentSafety)
{
    char Path[MAX_PATH], Url[MAX_PATH + 16];
    UINT Version;

    CoInitialize(NULL);
    WriteTempFile("docsafety.xml", "<d>data</d>", Path, Url);
    for (Version = 0; Version < _countof(DocumentClasses); ++Version)
    {
        TestOwner(Version);
        TestSave(Version);
        TestResponse(Version, Url);
    }
    DeleteFileA(Path);
    CoUninitialize();
}
