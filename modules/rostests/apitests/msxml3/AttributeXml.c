/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests how MSXML 3.0 and 6.0 documents write line breaks in attribute values
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <msxml6.h>

static const CLSID CLSID_DOMDocument30_ = { 0xf5078f32, 0xc551, 0x11d3, { 0x89, 0xb9, 0x00, 0x00, 0xf8, 0x1f, 0xe2, 0x21 } };
static const CLSID CLSID_DOMDocument60_ = { 0x88d96a05, 0xf192, 0x11d4, { 0xa6, 0x5f, 0x00, 0x40, 0x96, 0x32, 0x51, 0xe5 } };

static void
CheckDocument(
    _In_ const char *Label,
    _In_ REFCLSID Clsid,
    _In_ const WCHAR *ExpectedXml)
{
    IXMLDOMDocument *Document = NULL;
    IXMLDOMElement *Root = NULL;
    VARIANT_BOOL Loaded = VARIANT_FALSE;
    VARIANT Value;
    BSTR Text, Name, Xml = NULL;
    HRESULT hr;

    hr = CoCreateInstance(Clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IXMLDOMDocument, (void **)&Document);
    ok(hr == S_OK, "%s: CoCreateInstance failed, hr %#lx\n", Label, hr);
    if (FAILED(hr))
        return;

    Text = SysAllocString(L"<r a=\"x&#10;y&#9;z&#13;w&#13;&#10;v\" d=\"p\tq\nr\"><t>l1</t></r>");
    hr = IXMLDOMDocument_loadXML(Document, Text, &Loaded);
    SysFreeString(Text);
    ok(hr == S_OK && Loaded == VARIANT_TRUE, "%s: loadXML failed, hr %#lx\n", Label, hr);

    hr = IXMLDOMDocument_get_documentElement(Document, &Root);
    ok(hr == S_OK && Root != NULL, "%s: get_documentElement failed, hr %#lx\n", Label, hr);
    if (Root != NULL)
    {
        Name = SysAllocString(L"b");
        V_VT(&Value) = VT_BSTR;
        V_BSTR(&Value) = SysAllocString(L"k\nv\tt\rr\"q'<>&");
        hr = IXMLDOMElement_setAttribute(Root, Name, Value);
        ok(hr == S_OK, "%s: setAttribute(b) failed, hr %#lx\n", Label, hr);
        VariantClear(&Value);
        SysFreeString(Name);

        Name = SysAllocString(L"c");
        V_VT(&Value) = VT_BSTR;
        V_BSTR(&Value) = SysAllocString(L"crlf\r\nend");
        hr = IXMLDOMElement_setAttribute(Root, Name, Value);
        ok(hr == S_OK, "%s: setAttribute(c) failed, hr %#lx\n", Label, hr);
        VariantClear(&Value);
        SysFreeString(Name);

        hr = IXMLDOMElement_get_xml(Root, &Xml);
        ok(hr == S_OK, "%s: get_xml failed, hr %#lx\n", Label, hr);
        if (SUCCEEDED(hr))
        {
            ok(!wcscmp(Xml, ExpectedXml), "%s: got %ls\n", Label, Xml);
            SysFreeString(Xml);
        }
        IXMLDOMElement_Release(Root);
    }
    IXMLDOMDocument_Release(Document);
}

START_TEST(AttributeXml)
{
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx failed, hr %#lx\n", hr);

    CheckDocument("msxml3", &CLSID_DOMDocument30_,
                  L"<r a=\"x\r\ny\tz\r\nw\r\nv\" d=\"p\tq\r\nr\" b=\"k\r\nv\tt\r\nr&quot;q'&lt;&gt;&amp;\" c=\"crlf\r\nend\"><t>l1</t></r>");
    CheckDocument("msxml6", &CLSID_DOMDocument60_,
                  L"<r a=\"x&#xA;y\tz&#xA;w&#xA;v\" d=\"p\tq&#xA;r\" b=\"k&#xA;v\tt&#xA;r&quot;q'&lt;&gt;&amp;\" c=\"crlf&#xA;end\"><t>l1</t></r>");

    CoUninitialize();
}
