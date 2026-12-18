/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the link arguments as seen through the shell link property store
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shelltest.h"
#include <propvarutil.h>

static const PROPERTYKEY LinkArgumentsKey =
    { { 0x436f2667, 0x14e2, 0x4feb, { 0xb3, 0x0a, 0x14, 0x6c, 0x53, 0xb5, 0xb6, 0x74 } }, 100 };

static void CheckArguments(IPropertyStore *Store, VARTYPE ExpectedType, PCWSTR ExpectedValue, int Line)
{
    PROPVARIANT Value;
    DWORD Count = 0xdead;
    HRESULT hr;

    PropVariantInit(&Value);
    hr = Store->GetValue(LinkArgumentsKey, &Value);
    ok_(__FILE__, Line)(hr == S_OK, "GetValue returned 0x%lx\n", hr);
    ok_(__FILE__, Line)(Value.vt == ExpectedType, "vt %u, expected %u\n", Value.vt, ExpectedType);
    if (Value.vt == VT_LPWSTR && ExpectedValue)
        ok_(__FILE__, Line)(!wcscmp(Value.pwszVal, ExpectedValue), "value %S, expected %S\n", Value.pwszVal, ExpectedValue);
    PropVariantClear(&Value);

    hr = Store->GetCount(&Count);
    ok_(__FILE__, Line)(hr == S_OK, "GetCount returned 0x%lx\n", hr);
    ok_(__FILE__, Line)(Count == 0, "GetCount gave %lu\n", Count);
}

START_TEST(ShellLinkArguments)
{
    CComPtr<IShellLinkW> Link;
    CComPtr<IPropertyStore> Store;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx returned 0x%lx\n", hr);

    hr = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void **>(&Link));
    ok(hr == S_OK, "CoCreateInstance returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    hr = Link->QueryInterface(IID_IPropertyStore, reinterpret_cast<void **>(&Store));
    ok(hr == S_OK, "QueryInterface returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;

    CheckArguments(Store, VT_EMPTY, NULL, __LINE__);

    ok_hr(Link->SetArguments(L"https://example.com"), S_OK);
    CheckArguments(Store, VT_LPWSTR, L"https://example.com", __LINE__);

    ok_hr(Link->SetArguments(L"\"a b\" c"), S_OK);
    CheckArguments(Store, VT_LPWSTR, L"\"a b\" c", __LINE__);

    ok_hr(Link->SetArguments(L""), S_OK);
    CheckArguments(Store, VT_LPWSTR, L"", __LINE__);

    Store.Release();
    Link.Release();
    CoUninitialize();
}
