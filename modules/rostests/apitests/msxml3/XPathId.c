/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the results of id() in a document without identifiers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <initguid.h>
#include <msxml6.h>

DEFINE_GUID(CLSID_Document30, 0xf5078f32, 0xc551, 0x11d3, 0x89, 0xb9, 0x00, 0x00, 0xf8, 0x1f, 0xe2, 0x21);

typedef struct _ID_CASE
{
    PCWSTR Query;
    HRESULT Result;
    LONG Count;
} ID_CASE;

static const ID_CASE Cases[] =
{
    {L"id('none')", S_OK, 0},
    {L"id('one two')", S_OK, 0},
    {L"id('')", S_OK, 0},
    {L"id(true())", S_OK, 0},
    {L"id(/r/e)", S_OK, 0},
    {L"id(/r/none)", S_OK, 0},
    {L"/r[count(id('none')) = 0]", S_OK, 1},
    {L"/r[not(id('none'))]", S_OK, 1},
    {L"/r[id('none')]", S_OK, 0},
    {L"id('none') | /r/e", S_OK, 2},
    {L"id()", E_FAIL, 0},
    {L"id('a', 'b')", E_FAIL, 0},
};

static const ID_CASE NumberCases[] =
{
    {L"id(1)", S_OK, 0},
    {L"id(1 + 1)", S_OK, 0},
    {L"id(count(/r/e))", S_OK, 0},
};

static
VOID
TestCases(
    _In_ PCSTR Name,
    _In_ IXMLDOMDocument2 *Document,
    _In_reads_(CaseCount) const ID_CASE *Cases,
    _In_ ULONG CaseCount,
    _In_ BOOL Supported)
{
    IXMLDOMNodeList *List;
    LONG Count, ExpectedCount;
    HRESULT hr, Expected;
    BSTR Query;
    ULONG i;

    for (i = 0; i < CaseCount; i++)
    {
        Expected = Supported ? Cases[i].Result : E_FAIL;
        ExpectedCount = Supported ? Cases[i].Count : 0;
        List = NULL;
        Count = 0;
        Query = SysAllocString(Cases[i].Query);
        hr = IXMLDOMDocument2_selectNodes(Document, Query, &List);
        ok(hr == Expected, "%s: %ls returned %#lx\n", Name, Query, hr);
        if (List)
        {
            IXMLDOMNodeList_get_length(List, &Count);
            IXMLDOMNodeList_Release(List);
        }
        ok(Count == ExpectedCount, "%s: %ls gave %ld nodes\n", Name, Query, Count);
        SysFreeString(Query);
    }
}

static
VOID
TestDocument(
    _In_ PCSTR Name,
    _In_ REFCLSID Class,
    _In_ BOOL Numbers)
{
    IXMLDOMDocument2 *Document = NULL;
    VARIANT_BOOL Loaded = VARIANT_FALSE;
    VARIANT Value;
    BSTR String;
    HRESULT hr;

    hr = CoCreateInstance(Class, NULL, CLSCTX_INPROC_SERVER, &IID_IXMLDOMDocument2, (PVOID *)&Document);
    ok(hr == S_OK, "%s: creating a document returned %#lx\n", Name, hr);
    if (hr != S_OK)
        return;
    String = SysAllocString(L"<r><e id='one'>none</e><e id='two'/></r>");
    hr = IXMLDOMDocument2_loadXML(Document, String, &Loaded);
    ok(hr == S_OK, "%s: loading the document returned %#lx\n", Name, hr);
    ok(Loaded == VARIANT_TRUE, "%s: the document was not loaded\n", Name);
    SysFreeString(String);
    String = SysAllocString(L"SelectionLanguage");
    V_VT(&Value) = VT_BSTR;
    V_BSTR(&Value) = SysAllocString(L"XPath");
    hr = IXMLDOMDocument2_setProperty(Document, String, Value);
    ok(hr == S_OK, "%s: selecting XPath returned %#lx\n", Name, hr);
    VariantClear(&Value);
    SysFreeString(String);
    TestCases(Name, Document, Cases, _countof(Cases), TRUE);
    TestCases(Name, Document, NumberCases, _countof(NumberCases), Numbers);
    IXMLDOMDocument2_Release(Document);
}

START_TEST(XPathId)
{
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx returned %#lx\n", hr);
    TestDocument("MSXML 6", &CLSID_DOMDocument60, FALSE);
    TestDocument("MSXML 3", &CLSID_Document30, TRUE);
    CoUninitialize();
}
