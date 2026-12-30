/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check raw text node values with document whitespace preservation disabled
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <initguid.h>
#include <msxml6.h>

START_TEST(TextNodeValue)
{
    static const WCHAR *const classes[] = { L"Msxml2.DOMDocument.3.0", L"Msxml2.DOMDocument.6.0" };
    static const WCHAR expected[] = L" \tword\n ";
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    unsigned int i;

    ok(SUCCEEDED(hr), "CoInitializeEx returned %#lx\n", hr);
    if (FAILED(hr)) return;
    for (i = 0; i < ARRAYSIZE(classes); ++i)
    {
        IXMLDOMDocument2 *doc = NULL;
        IXMLDOMElement *root = NULL;
        IXMLDOMNode *text = NULL;
        BSTR xml, content = NULL;
        VARIANT_BOOL loaded = VARIANT_FALSE;
        VARIANT value;
        CLSID clsid;

        hr = CLSIDFromProgID(classes[i], &clsid);
        ok(hr == S_OK, "%ls: CLSIDFromProgID returned %#lx\n", classes[i], hr);
        if (FAILED(hr)) continue;
        hr = CoCreateInstance(&clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IXMLDOMDocument2, (void **)&doc);
        ok(hr == S_OK && doc, "%ls: CoCreateInstance returned %#lx\n", classes[i], hr);
        if (!doc) continue;
        xml = SysAllocString(L"<r> \tword\n </r>");
        hr = IXMLDOMDocument2_loadXML(doc, xml, &loaded);
        SysFreeString(xml);
        ok(hr == S_OK && loaded == VARIANT_TRUE, "loadXML returned %#lx, loaded %d\n", hr, loaded);
        hr = IXMLDOMDocument2_get_documentElement(doc, &root);
        ok(hr == S_OK && root, "get_documentElement returned %#lx\n", hr);
        if (root)
        {
            hr = IXMLDOMElement_get_text(root, &content);
            ok(hr == S_OK && content && !wcscmp(content, L"word"), "Element text %s, hr %#lx\n", wine_dbgstr_w(content), hr);
            SysFreeString(content);
            hr = IXMLDOMElement_get_firstChild(root, &text);
            ok(hr == S_OK && text, "get_firstChild returned %#lx\n", hr);
            if (text)
            {
                VariantInit(&value);
                hr = IXMLDOMNode_get_nodeValue(text, &value);
                ok(hr == S_OK && V_VT(&value) == VT_BSTR && V_BSTR(&value) && !wcscmp(V_BSTR(&value), expected),
                   "nodeValue returned %#lx, VARTYPE %u, expected unchanged character data\n", hr, V_VT(&value));
                VariantClear(&value);
                IXMLDOMNode_Release(text);
            }
            IXMLDOMElement_Release(root);
        }
        IXMLDOMDocument2_Release(doc);
    }
    CoUninitialize();
}
