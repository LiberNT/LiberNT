/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for PSGetPropertyValue and PSSetPropertyValue
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>
#include <propsys.h>
#include <propvarutil.h>
#include <initguid.h>
#include <propkey.h>

static VOID SetString(PROPVARIANT *Value, LPCWSTR Text)
{
    PropVariantInit(Value);
    Value->vt = VT_LPWSTR;
    Value->pwszVal = (LPWSTR)Text;
}

START_TEST(PropertyValue)
{
    IPropertyDescription *Title, *Rating;
    IPropertyStore *Store;
    PROPVARIANT Value, Read;
    DWORD Count;

    CoInitialize(NULL);
    ok(PSCreateMemoryPropertyStore(&IID_IPropertyStore, (void **)&Store) == S_OK, "memory store\n");
    ok(PSGetPropertyDescription(&PKEY_Title, &IID_IPropertyDescription, (void **)&Title) == S_OK, "title\n");
    ok(PSGetPropertyDescription(&PKEY_Rating, &IID_IPropertyDescription, (void **)&Rating) == S_OK, "rating\n");
    if (!Store || !Title || !Rating)
        return;

    Read.vt = 0x77;
    ok(PSGetPropertyValue(Store, Title, &Read) == S_OK && Read.vt == VT_EMPTY, "missing value %u\n", Read.vt);
    SetString(&Value, L"  hello  ");
    ok(PSSetPropertyValue(Store, Title, &Value) == S_OK, "set title\n");
    ok(PSGetPropertyValue(Store, Title, &Read) == S_OK && Read.vt == VT_LPWSTR && !wcscmp(Read.pwszVal, L"  hello  "),
       "title as given\n");
    PropVariantClear(&Read);
    ok(IPropertyStore_GetValue(Store, &PKEY_Title, &Read) == S_OK && Read.vt == VT_LPWSTR, "stored under the key\n");
    PropVariantClear(&Read);
    PropVariantInit(&Value);
    Value.vt = VT_I4;
    Value.lVal = 42;
    ok(PSSetPropertyValue(Store, Title, &Value) == S_OK, "set title as a number\n");
    ok(PSGetPropertyValue(Store, Title, &Read) == S_OK && Read.vt == VT_I4 && Read.lVal == 42, "not coerced\n");
    SetString(&Value, L"abc");
    ok(PSSetPropertyValue(Store, Rating, &Value) == S_OK, "set rating as text\n");
    ok(PSGetPropertyValue(Store, Rating, &Read) == S_OK && Read.vt == VT_LPWSTR && !wcscmp(Read.pwszVal, L"abc"),
       "rating not coerced\n");
    PropVariantClear(&Read);
    PropVariantInit(&Value);
    ok(PSSetPropertyValue(Store, Title, &Value) == S_OK, "set empty\n");
    ok(PSGetPropertyValue(Store, Title, &Read) == S_OK && Read.vt == VT_EMPTY, "empty value %u\n", Read.vt);
    ok(IPropertyStore_GetCount(Store, &Count) == S_OK && Count == 2, "count %lu\n", Count);

    IPropertyDescription_Release(Title);
    IPropertyDescription_Release(Rating);
    IPropertyStore_Release(Store);
    CoUninitialize();
}
