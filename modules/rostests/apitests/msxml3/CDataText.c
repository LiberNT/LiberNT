/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check trailing whitespace in the text of elements containing CDATA
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <initguid.h>
#include <msxml6.h>

START_TEST(CDataText)
{
    static const WCHAR *const classes[] = { L"Msxml2.DOMDocument.3.0", L"Msxml2.DOMDocument.6.0" };
    static const struct { PCWSTR xml, expected; } cases[] = {
        { L"<v> x </v>", L"x" },
        { L"<v>x <![CDATA[]]></v>", L"x" },
        { L"<v>x <![CDATA[]]><z/></v>", L"x" },
        { L"<v><![CDATA[ x ]]></v>", L" x " },
        { L"<v><![CDATA[  ]]></v>", L"  " },
        { L"<v>  <![CDATA[ x ]]>  </v>", L" x " },
        { L"<v>a <![CDATA[  ]]></v>", L"a   " },
        { L"<v><![CDATA[  ]]> a</v>", L"   a" },
        { L"<v><![CDATA[ ]]><e/> </v>", L" " },
        { L"<v><e><![CDATA[  ]]></e></v>", L"  " },
        { L"<v> a <![CDATA[  ]]> b </v>", L"a    b" },
        { L"<v><e><![CDATA[x ]]></e> </v>", L"x " },
        { L"<v><![CDATA[ x ]]><!--c--></v>", L" x " },
        { L"<v><![CDATA[ x ]]><![CDATA[]]></v>", L" x " },
        { L"<v><![CDATA[ x ]]>  a </v>", L" x   a" },
        { L"<v>  a <![CDATA[ x ]]></v>", L"a  x " },
    };
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    unsigned int i, j;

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
        for (j = 0; j < ARRAYSIZE(cases); ++j)
        {
            IXMLDOMElement *root = NULL;
            BSTR xml = SysAllocString(cases[j].xml), content = NULL;
            VARIANT_BOOL loaded = VARIANT_FALSE;

            hr = IXMLDOMDocument2_loadXML(doc, xml, &loaded);
            SysFreeString(xml);
            ok(hr == S_OK && loaded == VARIANT_TRUE, "Case %u: loadXML returned %#lx, loaded %d\n", j, hr, loaded);
            if (loaded != VARIANT_TRUE) continue;
            hr = IXMLDOMDocument2_get_documentElement(doc, &root);
            ok(hr == S_OK && root, "Case %u: get_documentElement returned %#lx\n", j, hr);
            if (!root) continue;
            hr = IXMLDOMElement_get_text(root, &content);
            ok(hr == S_OK && content && !wcscmp(content, cases[j].expected), "Case %u: element text %s, expected %s, hr %#lx\n",
               j, wine_dbgstr_w(content), wine_dbgstr_w(cases[j].expected), hr);
            SysFreeString(content);
            content = NULL;
            hr = IXMLDOMDocument2_get_text(doc, &content);
            ok(hr == S_OK && content && !wcscmp(content, cases[j].expected), "Case %u: document text %s, expected %s, hr %#lx\n",
               j, wine_dbgstr_w(content), wine_dbgstr_w(cases[j].expected), hr);
            SysFreeString(content);
            IXMLDOMElement_Release(root);
        }
        IXMLDOMDocument2_Release(doc);
    }
    CoUninitialize();
}
