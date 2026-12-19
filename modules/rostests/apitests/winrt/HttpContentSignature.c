/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check interface types in Windows Runtime method signatures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "winrt_apitest.h"
#include <rometadataresolution.h>
#include <corhdr.h>

static mdTypeRef DecodeTypeRef(const BYTE *data, ULONG size)
{
    ULONG value;

    if (size == 1 && data[0] < 0x80)
        value = data[0];
    else if (size == 2 && (data[0] & 0xc0) == 0x80)
        value = ((data[0] & 0x3f) << 8) | data[1];
    else if (size == 4 && (data[0] & 0xe0) == 0xc0)
        value = ((data[0] & 0x1f) << 24) | (data[1] << 16) | (data[2] << 8) | data[3];
    else
        return mdTypeRefNil;
    if ((value & 3) != 1 || (value >> 2) > 0xffffff) return mdTypeRefNil;
    return TokenFromRid(value >> 2, mdtTypeRef);
}

static void CheckSignature(const WCHAR *class_name, const WCHAR *method_name,
                           const BYTE *prefix, ULONG prefix_size, BOOL has_interface)
{
    HSTRING name = CreateHString(class_name);
    IMetaDataImport2 *scope = NULL;
    const COR_SIGNATURE *signature;
    mdTypeDef type;
    mdMethodDef method;
    mdTypeRef ref;
    WCHAR target[80];
    ULONG length;
    HRESULT hr;

    hr = RoGetMetaDataFile(name, NULL, NULL, &scope, &type);
    WindowsDeleteString(name);
    ok(hr == S_OK, "Opening %ls returned %#lx\n", class_name, hr);
    if (FAILED(hr)) return;
    hr = IMetaDataImport2_FindMethod(scope, type, method_name, NULL, 0, &method);
    ok(hr == S_OK, "Finding %ls returned %#lx\n", method_name, hr);
    if (FAILED(hr)) goto done;
    hr = IMetaDataImport2_GetMethodProps(scope, method, NULL, NULL, 0, NULL, NULL, &signature, &length, NULL, NULL);
    ok(hr == S_OK, "Reading %ls returned %#lx\n", method_name, hr);
    if (FAILED(hr)) goto done;
    ok(length >= prefix_size && !memcmp(signature, prefix, prefix_size), "%ls has unexpected signature prefix\n", method_name);
    if (!has_interface)
    {
        ok(length == prefix_size, "%ls signature length %lu\n", method_name, length);
        goto done;
    }
    if (length < prefix_size) goto done;
    ref = DecodeTypeRef(signature + prefix_size, length - prefix_size);
    ok(ref != mdTypeRefNil, "%ls has no content type reference\n", method_name);
    if (ref == mdTypeRefNil) goto done;
    hr = IMetaDataImport2_GetTypeRefProps(scope, ref, NULL, target, ARRAYSIZE(target), NULL);
    ok(hr == S_OK, "Reading %ls content type returned %#lx\n", method_name, hr);
    if (SUCCEEDED(hr))
        ok(!wcscmp(target, L"Windows.Web.Http.IHttpContent"), "%ls content type %ls\n", method_name, target);
done:
    IMetaDataImport2_Release(scope);
}

START_TEST(HttpContentSignature)
{
    const WCHAR response[] = L"Windows.Web.Http.HttpResponseMessage";
    const BYTE getter[] = {IMAGE_CEE_CS_CALLCONV_HASTHIS, 0, ELEMENT_TYPE_CLASS};
    const BYTE setter[] = {IMAGE_CEE_CS_CALLCONV_HASTHIS, 1, ELEMENT_TYPE_VOID, ELEMENT_TYPE_CLASS};
    const BYTE inspectable[] = {IMAGE_CEE_CS_CALLCONV_DEFAULT, 1, ELEMENT_TYPE_OBJECT, ELEMENT_TYPE_OBJECT};
    HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);

    ok(SUCCEEDED(hr), "RoInitialize returned %#lx\n", hr);
    if (FAILED(hr)) return;
    CheckSignature(response, L"get_Content", getter, sizeof(getter), TRUE);
    CheckSignature(response, L"put_Content", setter, sizeof(setter), TRUE);
    CheckSignature(L"Windows.Foundation.PropertyValue", L"CreateInspectable", inspectable, sizeof(inspectable), FALSE);
    RoUninitialize();
}
