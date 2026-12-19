/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check removal from an XPath selection and its source document
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <initguid.h>
#include <msxml6.h>

static HRESULT
Select(IXMLDOMDocument2 *doc, PCWSTR query, IXMLDOMSelection **selection)
{
    IXMLDOMNodeList *list = NULL;
    BSTR expr = SysAllocString(query);
    HRESULT hr;

    *selection = NULL;
    if (!expr) return E_OUTOFMEMORY;
    hr = IXMLDOMDocument2_selectNodes(doc, expr, &list);
    SysFreeString(expr);
    if (hr == S_OK && list)
    {
        hr = IXMLDOMNodeList_QueryInterface(list, &IID_IXMLDOMSelection, (void **)selection);
        IXMLDOMNodeList_Release(list);
    }
    return hr;
}

START_TEST(SelectionRemoveAll)
{
    static const struct
    {
        PCWSTR query;
        LONG before;
        LONG elements;
        LONG attributes;
    } cases[] = {
        {L"//absent", 0, 5, 2},
        {L"//a", 2, 2, 1},
        {L"//a | //a/b", 3, 2, 1},
        {L"//@id", 1, 5, 1},
        {L"//text() | //comment()", 2, 5, 2},
        {L"//*[namespace-uri()='urn:test']", 1, 4, 2},
        {L"/*", 1, 0, 0},
        {L"/", 1, 5, 2},
    };
    static const PCWSTR queries[] = {L"//*", L"//@*"};
    IXMLDOMDocument2 *doc = NULL;
    unsigned int i, j;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx returned %#lx\n", hr);
    if (FAILED(hr)) return;
    hr = CoCreateInstance(&CLSID_DOMDocument60, NULL, CLSCTX_INPROC_SERVER, &IID_IXMLDOMDocument2, (void **)&doc);
    ok(hr == S_OK && doc != NULL, "Creating the document returned %#lx\n", hr);
    if (!doc) goto done;

    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        IXMLDOMSelection *selection = NULL, *snapshot = NULL;
        IXMLDOMNode *held = NULL, *node = NULL;
        VARIANT_BOOL loaded = VARIANT_FALSE;
        LONG count = -1;
        BSTR xml = SysAllocString(L"<r keep='yes'><a id='1'><b>text</b></a><a/><p:c xmlns:p='urn:test'/><!--c--></r>");

        hr = IXMLDOMDocument2_loadXML(doc, xml, &loaded);
        SysFreeString(xml);
        ok(hr == S_OK && loaded == VARIANT_TRUE, "Case %u: loading returned %#lx, %d\n", i, hr, loaded);
        hr = Select(doc, cases[i].query, &selection);
        ok(hr == S_OK && selection, "Case %u: selecting returned %#lx\n", i, hr);
        hr = Select(doc, cases[i].query, &snapshot);
        ok(hr == S_OK && snapshot, "Case %u: selecting a second time returned %#lx\n", i, hr);
        if (!selection || !snapshot) goto release;
        hr = IXMLDOMSelection_get_length(selection, &count);
        ok(hr == S_OK && count == cases[i].before, "Case %u: initial length %ld, hr %#lx\n", i, count, hr);
        hr = IXMLDOMSelection_nextNode(selection, &held);
        ok(hr == (cases[i].before ? S_OK : S_FALSE), "Case %u: first node returned %#lx\n", i, hr);
        hr = IXMLDOMSelection_removeAll(selection);
        ok(hr == S_OK, "Case %u: removeAll returned %#lx\n", i, hr);
        hr = IXMLDOMSelection_get_length(selection, &count);
        ok(hr == S_OK && count == 0, "Case %u: remaining length %ld, hr %#lx\n", i, count, hr);
        hr = IXMLDOMSelection_nextNode(selection, &node);
        ok(hr == S_FALSE && !node, "Case %u: next node returned %#lx, %p\n", i, hr, node);
        if (node) IXMLDOMNode_Release(node);
        hr = IXMLDOMSelection_removeAll(selection);
        ok(hr == S_OK, "Case %u: second removeAll returned %#lx\n", i, hr);
        hr = IXMLDOMSelection_get_length(snapshot, &count);
        ok(hr == S_OK && count == cases[i].before, "Case %u: snapshot length %ld, hr %#lx\n", i, count, hr);
        if (held)
        {
            BSTR name = NULL;
            hr = IXMLDOMNode_get_nodeName(held, &name);
            ok(hr == S_OK && name && *name, "Case %u: held node name returned %#lx\n", i, hr);
            SysFreeString(name);
        }
        if (wcscmp(cases[i].query, L"/") != 0)
        {
            IXMLDOMSelection *fresh = NULL;
            hr = Select(doc, cases[i].query, &fresh);
            ok(hr == S_OK && fresh, "Case %u: repeating the query returned %#lx\n", i, hr);
            if (fresh)
            {
                hr = IXMLDOMSelection_get_length(fresh, &count);
                ok(hr == S_OK && !count, "Case %u: fresh query found %ld nodes, hr %#lx\n", i, count, hr);
                IXMLDOMSelection_Release(fresh);
            }
        }
        hr = IXMLDOMSelection_removeAll(snapshot);
        ok(hr == S_OK, "Case %u: removing the snapshot returned %#lx\n", i, hr);
        hr = IXMLDOMSelection_get_length(snapshot, &count);
        ok(hr == S_OK && !count, "Case %u: snapshot after removal has %ld nodes, hr %#lx\n", i, count, hr);
        for (j = 0; j < ARRAYSIZE(queries); ++j)
        {
            IXMLDOMSelection *remaining = NULL;
            LONG expected = j ? cases[i].attributes : cases[i].elements;

            hr = Select(doc, queries[j], &remaining);
            ok(hr == S_OK && remaining, "Case %u query %u: selecting returned %#lx\n", i, j, hr);
            if (!remaining) continue;
            hr = IXMLDOMSelection_get_length(remaining, &count);
            ok(hr == S_OK && count == expected, "Case %u query %u: length %ld, expected %ld, hr %#lx\n", i, j, count, expected, hr);
            IXMLDOMSelection_Release(remaining);
        }
release:
        if (held) IXMLDOMNode_Release(held);
        if (snapshot) IXMLDOMSelection_Release(snapshot);
        if (selection) IXMLDOMSelection_Release(selection);
    }
    IXMLDOMDocument2_Release(doc);
done:
    CoUninitialize();
}
