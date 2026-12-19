/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read a Windows Runtime class's base type reference
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "winrt_apitest.h"
#include <rometadataresolution.h>
#include <corhdr.h>
#include <corerror.h>
START_TEST(TypeRefProperties)
{
    static const WCHAR expected[] = L"System.Object";
    HSTRING name = CreateHString(L"Windows.Web.Http.HttpResponseMessage");
    IMetaDataImport2 *scope = NULL;
    mdTypeDef type;
    mdToken base = 0, assembly = 0;
    WCHAR full[32], prefix[5] = L"xxxx";
    ULONG length = 0;
    HRESULT hr;

    hr = RoInitialize(RO_INIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "RoInitialize returned %#lx\n", hr);
    if (FAILED(hr))
    {
        WindowsDeleteString(name);
        return;
    }
    hr = RoGetMetaDataFile(name, NULL, NULL, &scope, &type);
    ok(hr == S_OK, "Opening class metadata returned %#lx\n", hr);
    WindowsDeleteString(name);
    if (!scope) goto done;

    hr = IMetaDataImport2_GetTypeDefProps(scope, type, NULL, 0, NULL, NULL, &base);
    ok(hr == S_OK && TypeFromToken(base) == mdtTypeRef, "Base reference %#x, hr %#lx\n", base, hr);
    if (FAILED(hr) || TypeFromToken(base) != mdtTypeRef) goto done;

    hr = IMetaDataImport2_GetTypeRefProps(scope, base, &assembly, full, ARRAYSIZE(full), &length);
    ok(hr == S_OK, "Reading the full name returned %#lx\n", hr);
    if (hr == S_OK)
    {
        ok(!wcscmp(full, expected), "Base name %ls\n", full);
        ok(length == ARRAYSIZE(expected), "Full name length %lu\n", length);
        ok(TypeFromToken(assembly) == mdtAssemblyRef && !IsNilToken(assembly), "Resolution scope %#x\n", assembly);
    }

    length = 0;
    hr = IMetaDataImport2_GetTypeRefProps(scope, base, NULL, NULL, 0, &length);
    ok(hr == S_OK && length == ARRAYSIZE(expected), "Name length query %#lx, length %lu\n", hr, length);
    length = 0;
    hr = IMetaDataImport2_GetTypeRefProps(scope, base, NULL, prefix, ARRAYSIZE(prefix), &length);
    ok(hr == CLDB_S_TRUNCATION, "Short buffer returned %#lx\n", hr);
    ok(length == ARRAYSIZE(expected), "Short buffer length %lu\n", length);
    ok(!wcscmp(prefix, L"Syst"), "Short name %ls\n", prefix);
    hr = IMetaDataImport2_GetTypeRefProps(scope, base, NULL, NULL, 0, NULL);
    ok(hr == S_OK, "Query without outputs returned %#lx\n", hr);
done:
    if (scope) IMetaDataImport2_Release(scope);
    RoUninitialize();
}
