/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that cloned nodes keep their prefixes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <initguid.h>
#include <msxml2.h>

START_TEST(CloneNode)
{
    static const CLSID *Classes[] = { &CLSID_DOMDocument30, &CLSID_DOMDocument60 };
    static const WCHAR Text[] = L"<p:a xmlns:p=\"urn:p\" p:b=\"1\"><p:c>text</p:c></p:a>";
    IXMLDOMDocument2 *Document;
    VARIANT_BOOL Loaded;
    IXMLDOMElement *Root;
    IXMLDOMNode *Clone;
    BSTR String;
    UINT Index;
    HRESULT hr;

    CoInitialize(NULL);
    for (Index = 0; Index < _countof(Classes); ++Index)
    {
        Document = NULL;
        hr = CoCreateInstance(Classes[Index], NULL, CLSCTX_INPROC_SERVER, &IID_IXMLDOMDocument2, (void **)&Document);
        ok(hr == S_OK, "Creating document %u returned %#lx\n", Index, hr);
        if (FAILED(hr))
            continue;
        Loaded = VARIANT_FALSE;
        String = SysAllocString(Text);
        hr = IXMLDOMDocument2_loadXML(Document, String, &Loaded);
        ok(hr == S_OK && Loaded == VARIANT_TRUE, "Loading returned %#lx, %d\n", hr, Loaded);
        SysFreeString(String);
        hr = IXMLDOMDocument2_get_documentElement(Document, &Root);
        ok(hr == S_OK, "documentElement returned %#lx\n", hr);
        hr = IXMLDOMElement_cloneNode(Root, VARIANT_TRUE, &Clone);
        ok(hr == S_OK, "cloneNode returned %#lx\n", hr);
        String = NULL;
        hr = IXMLDOMNode_get_xml(Clone, &String);
        ok(hr == S_OK && String && !wcscmp(String, Text), "Document %u: got %#lx, %ls\n", Index, hr,
           String ? String : L"(null)");
        SysFreeString(String);
        String = NULL;
        hr = IXMLDOMNode_get_prefix(Clone, &String);
        ok(hr == S_OK && String && !wcscmp(String, L"p"), "Document %u: the prefix is %ls (%#lx)\n", Index,
           String ? String : L"(null)", hr);
        SysFreeString(String);
        IXMLDOMNode_Release(Clone);
        IXMLDOMElement_Release(Root);
        IXMLDOMDocument2_Release(Document);
    }
    CoUninitialize();
}
