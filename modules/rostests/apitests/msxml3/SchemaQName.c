/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check whitespace in XSD type references using MSXML 6
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <initguid.h>
#include <msxml6.h>

#define SCHEMA_PREFIX L"<xs:schema xmlns:xs='http://www.w3.org/2001/XMLSchema' xmlns='urn:q' targetNamespace='urn:q'>" \
                      L"<xs:simpleType name='Number'><xs:restriction base='xs:integer'/></xs:simpleType><xs:element name='v' type='"
#define SCHEMA_SUFFIX L"'/></xs:schema>"

START_TEST(SchemaQName)
{
    static const struct
    {
        PCWSTR schema;
        HRESULT expected;
    } cases[] = {
        { SCHEMA_PREFIX L"Number" SCHEMA_SUFFIX, S_OK },
        { SCHEMA_PREFIX L" Number " SCHEMA_SUFFIX, S_OK },
        { SCHEMA_PREFIX L"&#9;xs:integer&#10;" SCHEMA_SUFFIX, S_OK },
        { SCHEMA_PREFIX L"Num ber" SCHEMA_SUFFIX, E_FAIL },
        { SCHEMA_PREFIX L" xs: integer " SCHEMA_SUFFIX, E_FAIL },
        { SCHEMA_PREFIX L" Missing " SCHEMA_SUFFIX, E_FAIL },
        { SCHEMA_PREFIX L" &#13; " SCHEMA_SUFFIX, E_FAIL },
    };
    IXMLDOMDocument2 *doc = NULL;
    VARIANT source;
    BSTR uri;
    unsigned int i;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx returned %#lx\n", hr);
    if (FAILED(hr)) return;
    hr = CoCreateInstance(&CLSID_DOMDocument60, NULL, CLSCTX_INPROC_SERVER, &IID_IXMLDOMDocument2, (void **)&doc);
    ok(hr == S_OK && doc != NULL, "Creating the schema document returned %#lx\n", hr);
    if (!doc) goto done;
    uri = SysAllocString(L"urn:q");
    VariantInit(&source);
    V_VT(&source) = VT_DISPATCH;
    V_DISPATCH(&source) = (IDispatch *)doc;
    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        IXMLDOMSchemaCollection2 *cache = NULL;
        VARIANT_BOOL loaded = VARIANT_FALSE;
        LONG count = -1;
        BSTR xml;

        hr = CoCreateInstance(&CLSID_XMLSchemaCache60, NULL, CLSCTX_INPROC_SERVER, &IID_IXMLDOMSchemaCollection2, (void **)&cache);
        ok(hr == S_OK && cache != NULL, "Case %u: creating the cache returned %#lx\n", i, hr);
        if (!cache) break;
        xml = SysAllocString(cases[i].schema);
        hr = IXMLDOMDocument2_loadXML(doc, xml, &loaded);
        ok(hr == S_OK && loaded == VARIANT_TRUE, "Case %u: loading the XML returned %#lx, %d\n", i, hr, loaded);
        SysFreeString(xml);
        hr = IXMLDOMSchemaCollection2_add(cache, uri, source);
        ok(hr == cases[i].expected, "Case %u: compiling the type reference returned %#lx, expected %#lx\n", i, hr, cases[i].expected);
        hr = IXMLDOMSchemaCollection2_get_length(cache, &count);
        ok(hr == S_OK && count == (cases[i].expected == S_OK), "Case %u: get_length returned %#lx, %ld\n", i, hr, count);
        IXMLDOMSchemaCollection2_Release(cache);
    }
    SysFreeString(uri);
    IXMLDOMDocument2_Release(doc);
done:
    CoUninitialize();
}
