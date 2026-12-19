/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate characters inside UnicodeData First/Last ranges
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <initguid.h>
#include <msxml6.h>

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

START_TEST(SchemaCategoryRanges)
{
    static const WCHAR schema_format[] =
        L"<xs:schema xmlns:xs='http://www.w3.org/2001/XMLSchema'><xs:element name='v'>"
        L"<xs:simpleType><xs:restriction base='xs:string'><xs:pattern value='%ls'/>"
        L"</xs:restriction></xs:simpleType></xs:element></xs:schema>";
    static const PCWSTR patterns[] = {L"\\p{Lo}", L"\\p{L}", L"\\P{Lo}", L"\\p{Co}", L"\\p{C}"};
    static const struct
    {
        unsigned int code;
        BOOL matches[5];
    } cases[] = {
        {0x3400, {TRUE, TRUE, FALSE, FALSE, FALSE}},
        {0x3401, {TRUE, TRUE, FALSE, FALSE, FALSE}},
        {0x4db5, {TRUE, TRUE, FALSE, FALSE, FALSE}},
        {0x4e00, {TRUE, TRUE, FALSE, FALSE, FALSE}},
        {0x4e2d, {TRUE, TRUE, FALSE, FALSE, FALSE}},
        {0x9fa5, {TRUE, TRUE, FALSE, FALSE, FALSE}},
        {0xac00, {TRUE, TRUE, FALSE, FALSE, FALSE}},
        {0xac01, {TRUE, TRUE, FALSE, FALSE, FALSE}},
        {0xd7a3, {TRUE, TRUE, FALSE, FALSE, FALSE}},
        {0xe000, {FALSE, FALSE, TRUE, TRUE, TRUE}},
        {0xe123, {FALSE, FALSE, TRUE, TRUE, TRUE}},
        {0xf8ff, {FALSE, FALSE, TRUE, TRUE, TRUE}},
        {0x41,   {FALSE, TRUE, TRUE, FALSE, FALSE}},
        {0x30,   {FALSE, FALSE, TRUE, FALSE, FALSE}}
    };
    IXMLDOMDocument2 *schema = NULL, *instance = NULL;
    unsigned int i, j;
    WCHAR xml[320];
    VARIANT source;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx returned %#lx\n", hr);
    if (FAILED(hr)) return;
    hr = CoCreateInstance(&CLSID_DOMDocument60, NULL, CLSCTX_INPROC_SERVER, &IID_IXMLDOMDocument2, (void **)&schema);
    ok(hr == S_OK && schema, "Creating the schema document returned %#lx\n", hr);
    hr = CoCreateInstance(&CLSID_DOMDocument60, NULL, CLSCTX_INPROC_SERVER, &IID_IXMLDOMDocument2, (void **)&instance);
    ok(hr == S_OK && instance, "Creating the instance document returned %#lx\n", hr);
    if (!schema || !instance) goto done;
    hr = IXMLDOMDocument2_put_validateOnParse(instance, VARIANT_FALSE);
    ok(hr == S_OK, "Disabling validation on parse returned %#lx\n", hr);

    VariantInit(&source);
    V_VT(&source) = VT_DISPATCH;
    for (i = 0; i < ARRAYSIZE(patterns); ++i)
    {
        IXMLDOMSchemaCollection2 *cache = NULL;

        hr = CoCreateInstance(&CLSID_XMLSchemaCache60, NULL, CLSCTX_INPROC_SERVER, &IID_IXMLDOMSchemaCollection2, (void **)&cache);
        ok(hr == S_OK && cache, "Pattern %u: creating the cache returned %#lx\n", i, hr);
        if (!cache) break;
        _snwprintf(xml, ARRAYSIZE(xml), schema_format, patterns[i]);
        hr = LoadXml(schema, xml);
        ok(hr == S_OK, "Pattern %u: loading the schema returned %#lx\n", i, hr);
        V_DISPATCH(&source) = (IDispatch *)schema;
        hr = IXMLDOMSchemaCollection2_add(cache, NULL, source);
        ok(hr == S_OK, "Pattern %u: compiling the schema returned %#lx\n", i, hr);
        if (hr == S_OK)
        {
            V_DISPATCH(&source) = (IDispatch *)cache;
            hr = IXMLDOMDocument2_putref_schemas(instance, source);
            ok(hr == S_OK, "Pattern %u: attaching the schema returned %#lx\n", i, hr);
            for (j = 0; j < ARRAYSIZE(cases); ++j)
            {
                IXMLDOMParseError *error = NULL;
                HRESULT expected = cases[j].matches[i] ? S_OK : S_FALSE;

                _snwprintf(xml, ARRAYSIZE(xml), L"<v>&#x%x;</v>", cases[j].code);
                hr = LoadXml(instance, xml);
                ok(hr == S_OK, "Pattern %u, U+%04X: loading XML returned %#lx\n", i, cases[j].code, hr);
                if (hr != S_OK) continue;
                hr = IXMLDOMDocument2_validate(instance, &error);
                ok(hr == expected, "Pattern %u, U+%04X: validation returned %#lx, expected %#lx\n",
                   i, cases[j].code, hr, expected);
                if (error) IXMLDOMParseError_Release(error);
            }
        }
        IXMLDOMSchemaCollection2_Release(cache);
    }
done:
    if (instance) IXMLDOMDocument2_Release(instance);
    if (schema) IXMLDOMDocument2_Release(schema);
    CoUninitialize();
}
