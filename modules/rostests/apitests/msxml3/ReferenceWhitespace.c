/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check DOM text nodes formed from numeric character references
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <initguid.h>
#include <msxml6.h>

static void
CheckChildren(IXMLDOMDocument2 *doc, PCWSTR input, LONG expected_count, LONG index, PCWSTR expected)
{
    IXMLDOMElement *root = NULL;
    IXMLDOMNodeList *children = NULL;
    IXMLDOMNode *child = NULL;
    IXMLDOMText *text = NULL;
    BSTR xml = SysAllocString(input), data = NULL;
    VARIANT_BOOL loaded = VARIANT_FALSE;
    LONG count = -1;
    HRESULT hr;

    hr = IXMLDOMDocument2_loadXML(doc, xml, &loaded);
    SysFreeString(xml);
    ok(hr == S_OK && loaded == VARIANT_TRUE, "%ls: loadXML returned %#lx, loaded %d\n", input, hr, loaded);
    if (loaded != VARIANT_TRUE) return;
    hr = IXMLDOMDocument2_get_documentElement(doc, &root);
    ok(hr == S_OK && root, "%ls: get_documentElement returned %#lx\n", input, hr);
    if (!root) return;
    hr = IXMLDOMElement_get_childNodes(root, &children);
    ok(hr == S_OK && children, "%ls: get_childNodes returned %#lx\n", input, hr);
    if (!children) goto done;
    hr = IXMLDOMNodeList_get_length(children, &count);
    ok(hr == S_OK && count == expected_count, "%ls: got %ld children, expected %ld, hr %#lx\n", input, count, expected_count, hr);
    if (!expected || count != expected_count) goto done;
    hr = IXMLDOMNodeList_get_item(children, index, &child);
    ok(hr == S_OK && child, "%ls: child %ld returned %#lx\n", input, index, hr);
    if (!child) goto done;
    hr = IXMLDOMNode_QueryInterface(child, &IID_IXMLDOMText, (void **)&text);
    ok(hr == S_OK && text, "%ls: child %ld is not a text node, hr %#lx\n", input, index, hr);
    if (!text) goto done;
    hr = IXMLDOMText_get_data(text, &data);
    ok(hr == S_OK && data && !wcscmp(data, expected), "%ls: character data %s, expected %s, hr %#lx\n",
       input, wine_dbgstr_w(data), wine_dbgstr_w(expected), hr);
done:
    SysFreeString(data);
    if (text) IXMLDOMText_Release(text);
    if (child) IXMLDOMNode_Release(child);
    if (children) IXMLDOMNodeList_Release(children);
    IXMLDOMElement_Release(root);
}

START_TEST(ReferenceWhitespace)
{
    static const WCHAR *const classes[] = { L"Msxml2.DOMDocument.3.0", L"Msxml2.DOMDocument.6.0" };
    unsigned int i;
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);

    ok(SUCCEEDED(hr), "CoInitializeEx returned %#lx\n", hr);
    if (FAILED(hr)) return;
    for (i = 0; i < ARRAYSIZE(classes); ++i)
    {
        IXMLDOMDocument2 *doc = NULL;
        CLSID clsid;

        hr = CLSIDFromProgID(classes[i], &clsid);
        ok(hr == S_OK, "%ls: CLSIDFromProgID returned %#lx\n", classes[i], hr);
        if (FAILED(hr)) continue;
        hr = CoCreateInstance(&clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IXMLDOMDocument2, (void **)&doc);
        ok(hr == S_OK && doc, "%ls: CoCreateInstance returned %#lx\n", classes[i], hr);
        if (!doc) continue;
        CheckChildren(doc, L"<v> \t\n</v>", 0, 0, NULL);
        CheckChildren(doc, L"<v>&#10;</v>", 1, 0, L"\n");
        CheckChildren(doc, L"<v>&#xA;</v>", 1, 0, L"\n");
        CheckChildren(doc, L"<v> &#9;&#32; </v>", 1, 0, L" \t  ");
        CheckChildren(doc, L"<v> <a/>&#9;</v>", 2, 1, L"\t");
        CheckChildren(doc, L"<v>&#9;<a/> </v>", 2, 0, L"\t");
        CheckChildren(doc, L"<v a='&#10;'> </v>", 0, 0, NULL);
        CheckChildren(doc, L"<v> &#65; </v>", 1, 0, L" A ");
        hr = IXMLDOMDocument2_put_preserveWhiteSpace(doc, VARIANT_TRUE);
        ok(hr == S_OK, "put_preserveWhiteSpace returned %#lx\n", hr);
        CheckChildren(doc, L"<v> \t\n</v>", 1, 0, L" \t\n");
        IXMLDOMDocument2_Release(doc);
    }
    CoUninitialize();
}
