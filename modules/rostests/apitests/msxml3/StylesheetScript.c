/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check when scripts in a stylesheet run and what they can create
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "xslt_test.h"
#include "script_site.h"

static const PCSTR Scripts[] =
{
    "<msxsl:script language='JScript' implements-prefix='u'><![CDATA["
    "function f(){return 'ran';}"
    "function g(n){try{new ActiveXObject(n);return 'created';}catch(e){return 'refused';}}"
    "]]></msxsl:script>",
    "<msxsl:script language='VBScript' implements-prefix='u'><![CDATA[\n"
    "Function f()\nf = \"ran\"\nEnd Function\n"
    "Function g(n)\nOn Error Resume Next\nDim o\ng = \"refused\"\nSet o = CreateObject(n)\n"
    "If Err.Number = 0 Then g = \"created\"\nEnd Function\n"
    "]]></msxsl:script>",
};

static void
CheckScripts(UINT Version, PCSTR Script, DWORD SourceOptions, DWORD StyleOptions, BOOL HasSite, HRESULT Expected,
             PCWSTR Text)
{
    IXMLDOMDocument2 *Source = CreateDocument(Version), *Style = CreateDocument(Version);
    IXMLDOMElement *Root = NULL;
    char Sheet[2048];
    HRESULT hr;

    hr = SetFlag(Style, L"AllowXsltScript", TRUE);
    ok(hr == S_OK, "AllowXsltScript returned %#lx\n", hr);
    if (HasSite)
        SetSite(Style, &SiteProvider);
    SetSafety(Source, SourceOptions);
    SetSafety(Style, StyleOptions);
    sprintf(Sheet, XSL_BEGIN "%s" XSL_ROOT "<xsl:value-of select='u:f()'/>|"
            "<xsl:value-of select=\"u:g('Scripting.FileSystemObject')\"/>" XSL_END, Script);
    LoadText(Source, "<r/>");
    LoadText(Style, Sheet);

    CheckTransform(Source, Style, Expected, Text);
    if (!HasSite)
    {
        hr = IXMLDOMDocument2_get_documentElement(Style, &Root);
        ok(hr == S_OK, "documentElement returned %#lx\n", hr);
        CheckTransform(Source, Root, Expected, Text);
        IXMLDOMElement_Release(Root);
    }
    else
    {
        SetSite(Style, NULL);
    }
    IXMLDOMDocument2_Release(Style);
    IXMLDOMDocument2_Release(Source);
}

START_TEST(StylesheetScript)
{
    static const DWORD Options[] = { 1, 2, 3, 8, 9, 11 };
    UINT Version, Script, Index;

    CoInitialize(NULL);
    for (Version = 0; Version < _countof(DocumentClasses); ++Version)
    for (Script = 0; Script < _countof(Scripts); ++Script)
    {
        winetest_push_context("Document %u, script %u", Version, Script);
        CheckScripts(Version, Scripts[Script], 0, 0, FALSE, S_OK, L"[ran|created]");
        for (Index = 0; Index < _countof(Options); ++Index)
        {
            winetest_push_context("Options %#lx", Options[Index]);
            CheckScripts(Version, Scripts[Script], Options[Index], 0, FALSE, S_OK, L"[ran|created]");
            CheckScripts(Version, Scripts[Script], 0, Options[Index], FALSE, E_FAIL, NULL);
            AllowScripts = FALSE;
            CheckScripts(Version, Scripts[Script], 0, Options[Index], TRUE, E_FAIL, NULL);
            AllowScripts = TRUE;
            CheckScripts(Version, Scripts[Script], 0, Options[Index], TRUE, S_OK, L"[ran|refused]");
            winetest_pop_context();
        }
        winetest_pop_context();
    }
    CoUninitialize();
}
