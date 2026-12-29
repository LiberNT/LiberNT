/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Check ms:string-compare, string-length and the unary minus in XPath queries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <initguid.h>
#include <msxml6.h>

#define FAILS 99

DEFINE_GUID(CLSID_Document30, 0xf5078f32, 0xc551, 0x11d3, 0x89, 0xb9, 0x00, 0x00, 0xf8, 0x1f, 0xe2, 0x21);

typedef struct _VALUE_CASE
{
    PCWSTR Expression;
    LONG Value;
} VALUE_CASE;

typedef struct _QUERY_CASE
{
    PCWSTR Query;
    HRESULT Result;
    LONG Count;
} QUERY_CASE;

static const VALUE_CASE CompareCases[] =
{
    {L"ms:string-compare('a','b')", -1},
    {L"ms:string-compare('b','a')", 1},
    {L"ms:string-compare('a','a')", 0},
    {L"ms:string-compare('a','A')", -1},
    {L"ms:string-compare('A','a')", 1},
    {L"ms:string-compare('','')", 0},
    {L"ms:string-compare('','a')", -1},
    {L"ms:string-compare('a','')", 1},
    {L"ms:string-compare('co-op','coop')", 1},
    {L"ms:string-compare('coop','co-oq')", -1},
    {L"ms:string-compare('a b','ab')", -1},
    {L"ms:string-compare('\x00df','ss')", 0},
    {L"ms:string-compare('\x00e9','e')", 1},
    {L"ms:string-compare('a','A','')", -1},
    {L"ms:string-compare('a','A','','')", -1},
    {L"ms:string-compare('a','A','','i')", 0},
    {L"ms:string-compare('A','a','','i')", 0},
    {L"ms:string-compare('ab','AB','','ii')", 0},
    {L"ms:string-compare('co-op','COOP','','i')", 1},
    {L"ms:string-compare('a','A','','u')", 1},
    {L"ms:string-compare('A','a','','u')", -1},
    {L"ms:string-compare('a','A','','uu')", 1},
    {L"ms:string-compare('aB','Ab','','u')", 1},
    {L"ms:string-compare('a','B','','u')", -1},
    {L"ms:string-compare('B','a','','u')", 1},
    {L"ms:string-compare('a','A','','iu')", FAILS},
    {L"ms:string-compare('a','A','','ui')", FAILS},
    {L"ms:string-compare('a','A','','I')", FAILS},
    {L"ms:string-compare('a','A','','x')", FAILS},
    {L"ms:string-compare('a','b','en-US')", -1},
    {L"ms:string-compare('a','b','EN-us')", -1},
    {L"ms:string-compare('a','b','en')", -1},
    {L"ms:string-compare('a','A','en-US','i')", 0},
    {L"ms:string-compare('a','b','en_US')", FAILS},
    {L"ms:string-compare('a','b','xx-none')", FAILS},
    {L"ms:string-compare('a','b','zzzz')", FAILS},
    {L"ms:string-compare('a','b','1033')", FAILS},
    {L"ms:string-compare(10,9)", -1},
    {L"ms:string-compare(true(),'true')", 0},
    {L"ms:string-compare(@a,@b)", 1},
    {L"ms:string-compare(@a,@b,'','i')", 0},
    {L"ms:string-compare(@none,'')", 0},
    {L"ms:string-compare(//e/@p,'root\\Common')", 0},
    {L"ms:string-compare()", FAILS},
    {L"ms:string-compare('a')", FAILS},
    {L"ms:string-compare('a','b','','i','x')", FAILS},
    {L"string-compare('a','b')", FAILS},
    {L"o:string-compare('a','b')", FAILS},
    {L"none:string-compare('a','b')", FAILS},
    {L"ms:nothing('a','b')", FAILS},
    {L"ms:string-length('')", FAILS},
};

static const VALUE_CASE LengthCases[] =
{
    {L"string-length('')", 0},
    {L"string-length('abc') - 3", 0},
    {L"string-length('12') - 2", 0},
    {L"string-length(@a) - 5", 0},
    {L"string-length(@none)", 0},
    {L"string-length(true()) - 4", 0},
    {L"string-length()", 0},
    {L"string-length('a','b')", FAILS},
};

static const VALUE_CASE MinusCases[] =
{
    {L"-1", -1},
    {L"-1 + 1", 0},
    {L"2 + -1", 1},
    {L"-(1)", -1},
    {L"-string-length('a')", -1},
    {L"-count(e) + 1", -1},
};

static const QUERY_CASE QueryCases[] =
{
    {L"/r[ms:string-compare('a','a')]", S_OK, 0},
    {L"/r[ms:string-compare('a','b')]", S_OK, 0},
    {L"/r/*[2 + ms:string-compare('a','b')]", S_OK, 1},
    {L"/r/e[(ms:string-compare(@p, \"root\\Common\", \"\", \"i\") = 0) or "
     L"(ms:string-compare(\"root\\Common\\\", substring(@p, 1, 12), \"\", \"i\") = 0)]", S_OK, 2},
    {L"ms:string-compare('a','b')", E_FAIL, 0},
    {L"/r[not(o:e)]", S_OK, 1},
    {L"/r[not(child::o:e)]", S_OK, 1},
    {L"/r[o:e = -1]", S_OK, 0},
    {L"/r[--1 = 1]", S_OK, 1},
};

static
IXMLDOMDocument2 *
LoadText(
    _In_ REFCLSID Class,
    _In_ PCWSTR Text)
{
    static const PCWSTR Properties[][2] =
    {
        {L"SelectionLanguage", L"XPath"},
        {L"SelectionNamespaces", L"xmlns:ms='urn:schemas-microsoft-com:xslt' xmlns:o='urn:other'"},
    };
    IXMLDOMDocument2 *Document = NULL;
    VARIANT_BOOL Loaded = VARIANT_FALSE;
    VARIANT Value;
    BSTR String;
    HRESULT hr;
    ULONG i;

    hr = CoCreateInstance(Class, NULL, CLSCTX_INPROC_SERVER, &IID_IXMLDOMDocument2, (PVOID *)&Document);
    ok(hr == S_OK, "Creating a document returned %#lx\n", hr);
    if (hr != S_OK)
        return NULL;
    String = SysAllocString(Text);
    hr = IXMLDOMDocument2_loadXML(Document, String, &Loaded);
    ok(hr == S_OK && Loaded == VARIANT_TRUE, "Loading '%ls' returned %#lx, %d\n", Text, hr, Loaded);
    SysFreeString(String);
    for (i = 0; i < _countof(Properties); i++)
    {
        String = SysAllocString(Properties[i][0]);
        V_VT(&Value) = VT_BSTR;
        V_BSTR(&Value) = SysAllocString(Properties[i][1]);
        hr = IXMLDOMDocument2_setProperty(Document, String, Value);
        ok(hr == S_OK, "Setting %ls returned %#lx\n", Properties[i][0], hr);
        SysFreeString(String);
        VariantClear(&Value);
    }
    return Document;
}

static
HRESULT
CountNodes(
    _In_ IXMLDOMDocument2 *Document,
    _In_ PCWSTR Query,
    _Out_ PLONG Count)
{
    IXMLDOMNodeList *List = NULL;
    BSTR String = SysAllocString(Query);
    HRESULT hr;

    *Count = 0;
    hr = IXMLDOMDocument2_selectNodes(Document, String, &List);
    SysFreeString(String);
    if (hr == S_OK)
        IXMLDOMNodeList_get_length(List, Count);
    if (List)
        IXMLDOMNodeList_Release(List);
    return hr;
}

static
VOID
TestValues(
    _In_ PCSTR Name,
    _In_ IXMLDOMDocument2 *Document,
    _In_reads_(CaseCount) const VALUE_CASE *Cases,
    _In_ ULONG CaseCount,
    _In_ BOOL Supported)
{
    LONG Count, Expected;
    WCHAR Query[256];
    HRESULT hr;
    ULONG i;

    for (i = 0; i < CaseCount; i++)
    {
        Expected = Supported ? Cases[i].Value : FAILS;
        swprintf(Query, _countof(Query), L"/r[%s = %ld]", Cases[i].Expression, Expected);
        hr = CountNodes(Document, Query, &Count);
        ok(hr == (Expected == FAILS ? E_FAIL : S_OK) && Count == (Expected == FAILS ? 0 : 1),
           "%s: %ls returned %#lx with %ld nodes\n", Name, Query, hr, Count);
    }
}

static
VOID
TestStylesheet(
    _In_ PCWSTR Expression,
    _In_opt_ PCWSTR Expected)
{
    IXMLDOMDocument2 *Document, *Sheet;
    BSTR Output = NULL;
    WCHAR Text[768];
    HRESULT hr;

    swprintf(Text,
             _countof(Text),
             L"<xsl:stylesheet version='1.0' xmlns:xsl='http://www.w3.org/1999/XSL/Transform' "
             L"xmlns:ms='urn:schemas-microsoft-com:xslt'><xsl:output method='text'/><xsl:template match='/r'>"
             L"[<xsl:value-of select=\"%s\"/>]</xsl:template></xsl:stylesheet>",
             Expression);
    Document = LoadText(&CLSID_DOMDocument60, L"<r a='Alpha' b='alpha'/>");
    Sheet = LoadText(&CLSID_DOMDocument60, Text);
    if (Document && Sheet)
    {
        hr = IXMLDOMDocument2_transformNode(Document, (IXMLDOMNode *)Sheet, &Output);
        ok(hr == (Expected ? S_OK : E_FAIL), "%ls returned %#lx\n", Expression, hr);
        if (Expected)
            ok(Output && !wcscmp(Output, Expected), "%ls gave '%ls'\n", Expression, Output ? Output : L"(null)");
        SysFreeString(Output);
    }
    if (Sheet)
        IXMLDOMDocument2_Release(Sheet);
    if (Document)
        IXMLDOMDocument2_Release(Document);
}

START_TEST(StringCompare)
{
    static const WCHAR Text[] = L"<r a='Alpha' b='alpha'><e p='root\\Common'/><e p='ROOT\\common\\x'/><f/></r>";
    IXMLDOMDocument2 *Document;
    LONG Count;
    HRESULT hr;
    ULONG i;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx returned %#lx\n", hr);

    Document = LoadText(&CLSID_DOMDocument60, Text);
    if (Document)
    {
        TestValues("MSXML 6", Document, CompareCases, _countof(CompareCases), TRUE);
        TestValues("MSXML 6", Document, LengthCases, _countof(LengthCases), TRUE);
        TestValues("MSXML 6", Document, MinusCases, _countof(MinusCases), TRUE);
        for (i = 0; i < _countof(QueryCases); i++)
        {
            hr = CountNodes(Document, QueryCases[i].Query, &Count);
            ok(hr == QueryCases[i].Result && Count == QueryCases[i].Count,
               "%ls returned %#lx with %ld nodes\n", QueryCases[i].Query, hr, Count);
        }
        IXMLDOMDocument2_Release(Document);
    }

    Document = LoadText(&CLSID_Document30, Text);
    if (Document)
    {
        TestValues("MSXML 3", Document, CompareCases, _countof(CompareCases), FALSE);
        TestValues("MSXML 3", Document, LengthCases, _countof(LengthCases), TRUE);
        TestValues("MSXML 3", Document, MinusCases, _countof(MinusCases), TRUE);
        hr = CountNodes(Document, L"/r[--1 = 1]", &Count);
        ok(hr == E_FAIL && Count == 0, "Two signs returned %#lx with %ld nodes\n", hr, Count);
        IXMLDOMDocument2_Release(Document);
    }

    TestStylesheet(L"ms:string-compare('a','b')", L"[-1]");
    TestStylesheet(L"ms:string-compare(@a,@b)", L"[1]");
    TestStylesheet(L"ms:string-compare(@a,@b,'','i')", L"[0]");
    TestStylesheet(L"ms:string-compare('a','A','en-US','u')", L"[1]");
    TestStylesheet(L"function-available('ms:string-compare')", L"[true]");
    TestStylesheet(L"ms:string-compare('a','A','','x')", NULL);
    TestStylesheet(L"ms:string-compare('a','b','zzzz')", NULL);
    TestStylesheet(L"ms:string-compare('a')", NULL);

    CoUninitialize();
}
