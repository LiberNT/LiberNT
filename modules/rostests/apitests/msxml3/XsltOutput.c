/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that a stylesheet has no way to write its own output documents
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "xslt_test.h"

START_TEST(XsltOutput)
{
    static const struct
    {
        PCSTR Version;
        PCSTR Prefix;
        PCSTR Element;
    } Cases[] =
    {
        { "1.0", "", "<xsl:document href='%s' method='xml'><a/></xsl:document>" },
        { "1.1", "", "<xsl:document href='%s' method='xml'><a/></xsl:document>" },
        { "1.1", "", "<xsl:document href='%s' method='xml' append='yes'><a/></xsl:document>" },
        { "1.1", "saxon", "<saxon:output file='%s' method='xml'><a/></saxon:output>" },
        { "1.1", "xalan", "<xalan:write file='%s' select=\"'%s'\"><a/></xalan:write>" },
        { "1.1", "xt", "<xt:document href='%s' method='xml'><a/></xt:document>" },
    };
    static const PCSTR Names[] = { "xsltout.xml", "xsltoutdir\\xsltout.xml" };
    char Path[MAX_PATH], Url[MAX_PATH + 16], Directory[MAX_PATH], Other[MAX_PATH + 16], Element[1024], Sheet[2048];
    IXMLDOMDocument2 *Source, *Style;
    UINT Version, Index, Name, IsUrl;
    BSTR Result;
    HRESULT hr;

    CoInitialize(NULL);
    TempNames("xsltoutdir", Directory, Other);

    for (Version = 0; Version < _countof(DocumentClasses); ++Version)
    for (Index = 0; Index < _countof(Cases); ++Index)
    for (Name = 0; Name < _countof(Names); ++Name)
    for (IsUrl = 0; IsUrl < 2; ++IsUrl)
    {
        PCSTR Target = IsUrl ? Url : Path;

        winetest_push_context("Document %u, case %u, name %u, url %u", Version, Index, Name, IsUrl);
        TempNames(Names[Name], Path, Url);
        DeleteFileA(Path);
        RemoveDirectoryA(Directory);

        sprintf(Element, Cases[Index].Element, Target, Target);
        sprintf(Sheet,
                "<xsl:stylesheet version='%s' xmlns:xsl='http://www.w3.org/1999/XSL/Transform' "
                "xmlns:saxon='http://icl.com/saxon' xmlns:xalan='org.apache.xalan.xslt.extensions.Redirect' "
                "xmlns:xt='http://www.jclark.com/xt' extension-element-prefixes='%s'>"
                "<xsl:template match='/'>%s</xsl:template></xsl:stylesheet>",
                Cases[Index].Version, Cases[Index].Prefix, Element);
        Source = CreateDocument(Version);
        Style = CreateDocument(Version);
        LoadText(Source, "<r/>");
        LoadText(Style, Sheet);

        Result = (BSTR)1;
        hr = IXMLDOMDocument2_transformNode(Source, (IXMLDOMNode *)Style, &Result);
        ok(hr == E_FAIL, "transformNode returned %#lx\n", hr);
        ok(Result == NULL, "Got a result\n");
        SysFreeString(Result);
        ok(!FileExists(Path), "The file was written\n");
        ok(!FileExists(Directory), "The directory was created\n");

        IXMLDOMDocument2_Release(Style);
        IXMLDOMDocument2_Release(Source);
        winetest_pop_context();
    }

    DeleteFileA(Path);
    RemoveDirectoryA(Directory);
    CoUninitialize();
}
