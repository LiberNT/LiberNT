/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise MSXML 6 schema pattern compilation and instance validation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <initguid.h>
#include <msxml6.h>

#define SCHEMA_BEGIN L"<xs:schema xmlns:xs='http://www.w3.org/2001/XMLSchema'><xs:element name='v'>" \
                     L"<xs:simpleType><xs:restriction base='xs:string'><xs:pattern value='"
#define SCHEMA_END L"'/></xs:restriction></xs:simpleType></xs:element></xs:schema>"

static HRESULT
LoadXml(IXMLDOMDocument2 *doc, PCWSTR text)
{
    VARIANT_BOOL loaded = VARIANT_FALSE;
    BSTR xml = SysAllocString(text);
    HRESULT hr;

    if (!xml) return E_OUTOFMEMORY;
    hr = IXMLDOMDocument2_loadXML(doc, xml, &loaded);
    SysFreeString(xml);
    return hr == S_OK && loaded != VARIANT_TRUE ? E_FAIL : hr;
}

static HRESULT
ValidateValue(IXMLDOMDocument2 *doc, PCWSTR text)
{
    IXMLDOMParseError *error = NULL;
    HRESULT hr = LoadXml(doc, text);

    if (hr == S_OK)
        hr = IXMLDOMDocument2_validate(doc, &error);
    if (error) IXMLDOMParseError_Release(error);
    return hr;
}

typedef struct
{
    PCWSTR schema;
    PCWSTR matches;
    PCWSTR mismatch;
} SCHEMA_PATTERN_CASE;

static void
TestSchemaPatterns(const SCHEMA_PATTERN_CASE *cases, unsigned int count)
{
    IXMLDOMDocument2 *schema = NULL, *instance = NULL;
    unsigned int i;
    VARIANT source;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx returned %#lx\n", hr);
    if (FAILED(hr)) return;
    hr = CoCreateInstance(&CLSID_DOMDocument60, NULL, CLSCTX_INPROC_SERVER, &IID_IXMLDOMDocument2, (void **)&schema);
    ok(hr == S_OK && schema != NULL, "Creating the schema document returned %#lx\n", hr);
    hr = CoCreateInstance(&CLSID_DOMDocument60, NULL, CLSCTX_INPROC_SERVER, &IID_IXMLDOMDocument2, (void **)&instance);
    ok(hr == S_OK && instance != NULL, "Creating the instance document returned %#lx\n", hr);
    if (!schema || !instance) goto done;
    hr = IXMLDOMDocument2_put_validateOnParse(instance, VARIANT_FALSE);
    ok(hr == S_OK, "Disabling validation on parse returned %#lx\n", hr);

    VariantInit(&source);
    V_VT(&source) = VT_DISPATCH;
    for (i = 0; i < count; ++i)
    {
        IXMLDOMSchemaCollection2 *cache = NULL;
        HRESULT expected = cases[i].matches ? S_OK : E_FAIL;

        hr = CoCreateInstance(&CLSID_XMLSchemaCache60, NULL, CLSCTX_INPROC_SERVER, &IID_IXMLDOMSchemaCollection2, (void **)&cache);
        ok(hr == S_OK && cache != NULL, "Case %u: creating the cache returned %#lx\n", i, hr);
        if (!cache) break;
        hr = LoadXml(schema, cases[i].schema);
        ok(hr == S_OK, "Case %u: loading the schema XML returned %#lx\n", i, hr);
        V_DISPATCH(&source) = (IDispatch *)schema;
        hr = IXMLDOMSchemaCollection2_add(cache, NULL, source);
        ok(hr == expected, "Case %u: compiling the pattern returned %#lx, expected %#lx\n", i, hr, expected);
        if (cases[i].matches && hr == S_OK)
        {
            V_DISPATCH(&source) = (IDispatch *)cache;
            hr = IXMLDOMDocument2_putref_schemas(instance, source);
            ok(hr == S_OK, "Case %u: attaching the schema returned %#lx\n", i, hr);
            hr = ValidateValue(instance, cases[i].matches);
            ok(hr == S_OK, "Case %u: matching text returned %#lx\n", i, hr);
            hr = ValidateValue(instance, cases[i].mismatch);
            ok(hr == S_FALSE, "Case %u: nonmatching text returned %#lx\n", i, hr);
        }
        IXMLDOMSchemaCollection2_Release(cache);
    }
done:
    if (instance) IXMLDOMDocument2_Release(instance);
    if (schema) IXMLDOMDocument2_Release(schema);
    CoUninitialize();
}
