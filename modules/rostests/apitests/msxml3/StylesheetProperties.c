/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the properties that control scripts, document() and included stylesheets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "xslt_test.h"

static void
CheckFlag(IXMLDOMDocument2 *Document, PCWSTR Name, BOOL Expected)
{
    BSTR Property = SysAllocString(Name);
    VARIANT Value;
    HRESULT hr;

    VariantInit(&Value);
    hr = IXMLDOMDocument2_getProperty(Document, Property, &Value);
    ok(hr == S_OK, "Reading %ls returned %#lx\n", Name, hr);
    ok(V_VT(&Value) == VT_BOOL && V_BOOL(&Value) == (Expected ? VARIANT_TRUE : VARIANT_FALSE),
       "%ls has type %d, value %d\n", Name, V_VT(&Value), V_BOOL(&Value));
    VariantClear(&Value);
    SysFreeString(Property);
}

static void
CheckSheet(UINT Version, PCSTR Sheet, PCWSTR Property, int Setting, HRESULT Expected, PCWSTR Text)
{
    IXMLDOMDocument2 *Source = CreateDocument(Version), *Style = CreateDocument(Version);
    IXMLDOMDocument2 *Clone = NULL;
    IXMLDOMNode *Node;
    HRESULT hr;

    winetest_push_context("Document %u, %ls %d", Version, Property, Setting);
    if (Setting >= 0)
    {
        if (!wcscmp(Property, L"resolveExternals"))
            hr = IXMLDOMDocument2_put_resolveExternals(Style, Setting ? VARIANT_TRUE : VARIANT_FALSE);
        else
            hr = SetFlag(Style, Property, Setting);
        ok(hr == S_OK, "Setting the property returned %#lx\n", hr);
    }
    LoadText(Source, "<r/>");
    LoadText(Style, Sheet);
    CheckTransform(Source, Style, Expected, Text);
    hr = IXMLDOMDocument2_cloneNode(Style, VARIANT_TRUE, &Node);
    ok(hr == S_OK, "cloneNode returned %#lx\n", hr);
    hr = IXMLDOMNode_QueryInterface(Node, &IID_IXMLDOMDocument2, (void **)&Clone);
    ok(hr == S_OK, "The clone returned %#lx\n", hr);
    CheckTransform(Source, Clone, Expected, Text);
    IXMLDOMDocument2_Release(Clone);
    IXMLDOMNode_Release(Node);
    IXMLDOMDocument2_Release(Style);
    IXMLDOMDocument2_Release(Source);
    winetest_pop_context();
}

START_TEST(StylesheetProperties)
{
    static const PCWSTR Names[] = { L"AllowXsltScript", L"AllowDocumentFunction" };
    static const char Script[] =
        XSL_BEGIN "<msxsl:script language='JScript' implements-prefix='u'>"
        "<![CDATA[function f(){return 'ran';}]]></msxsl:script>"
        XSL_ROOT "<xsl:value-of select='u:f()'/>" XSL_END;
    char DataPath[MAX_PATH], DataUrl[MAX_PATH + 16], StylePath[MAX_PATH], StyleUrl[MAX_PATH + 16];
    char Read[1024], Import[1024], Include[1024];
    VARIANT_BOOL Resolve;
    UINT Version, Index;
    HRESULT hr;

    CoInitialize(NULL);
    WriteTempFile("sheetprop.xml", "<d>data</d>", DataPath, DataUrl);
    WriteTempFile("sheetprop.xsl",
                  "<xsl:stylesheet version='1.0' xmlns:xsl='http://www.w3.org/1999/XSL/Transform'>"
                  "<xsl:template match='r'>external</xsl:template></xsl:stylesheet>", StylePath, StyleUrl);
    sprintf(Read, XSL_BEGIN XSL_ROOT "<xsl:value-of select=\"document('%s')/d\"/>" XSL_END, DataUrl);
    sprintf(Import, "<xsl:stylesheet version='1.0' xmlns:xsl='http://www.w3.org/1999/XSL/Transform'>"
            "<xsl:import href='%s'/><xsl:output method='text'/>"
            XSL_ROOT "<xsl:apply-templates/>" XSL_END, StyleUrl);
    sprintf(Include, "<xsl:stylesheet version='1.0' xmlns:xsl='http://www.w3.org/1999/XSL/Transform'>"
            "<xsl:include href='%s'/><xsl:output method='text'/>"
            XSL_ROOT "<xsl:apply-templates/>" XSL_END, StyleUrl);

    for (Version = 0; Version < _countof(DocumentClasses); ++Version)
    {
        IXMLDOMDocument2 *Document = CreateDocument(Version);
        BOOL Default = Version == 0;

        winetest_push_context("Document %u", Version);
        for (Index = 0; Index < _countof(Names); ++Index)
        {
            CheckFlag(Document, Names[Index], Default);
            hr = SetFlag(Document, Names[Index], !Default);
            ok(hr == S_OK, "Setting %ls returned %#lx\n", Names[Index], hr);
            CheckFlag(Document, Names[Index], !Default);
            hr = SetFlag(Document, Names[Index], Default);
            ok(hr == S_OK, "Setting %ls returned %#lx\n", Names[Index], hr);
            CheckFlag(Document, Names[Index], Default);
        }
        Resolve = 1;
        hr = IXMLDOMDocument2_get_resolveExternals(Document, &Resolve);
        ok(hr == S_OK, "resolveExternals returned %#lx\n", hr);
        ok(Resolve == (Default ? VARIANT_TRUE : VARIANT_FALSE), "resolveExternals is %d\n", Resolve);
        if (Version == 1)
            CheckFlag(Document, L"ResolveExternals", FALSE);
        IXMLDOMDocument2_Release(Document);
        winetest_pop_context();

        CheckSheet(Version, Script, L"AllowXsltScript", -1, Default ? S_OK : E_FAIL, Default ? L"[ran]" : NULL);
        CheckSheet(Version, Script, L"AllowXsltScript", FALSE, E_FAIL, NULL);
        CheckSheet(Version, Script, L"AllowXsltScript", TRUE, S_OK, L"[ran]");
        CheckSheet(Version, Read, L"AllowDocumentFunction", -1, Default ? S_OK : E_FAIL, Default ? L"[data]" : NULL);
        CheckSheet(Version, Read, L"AllowDocumentFunction", FALSE, E_FAIL, NULL);
        CheckSheet(Version, Read, L"AllowDocumentFunction", TRUE, S_OK, L"[data]");
        CheckSheet(Version, Import, L"resolveExternals", -1, S_OK, Default ? L"[external]" : L"[]");
        CheckSheet(Version, Import, L"resolveExternals", FALSE, S_OK, L"[]");
        CheckSheet(Version, Import, L"resolveExternals", TRUE, S_OK, L"[external]");
        CheckSheet(Version, Include, L"resolveExternals", -1, S_OK, Default ? L"[external]" : L"[]");
        CheckSheet(Version, Include, L"resolveExternals", FALSE, S_OK, L"[]");
        CheckSheet(Version, Include, L"resolveExternals", TRUE, S_OK, L"[external]");
    }
    DeleteFileA(StylePath);
    DeleteFileA(DataPath);
    CoUninitialize();
}
