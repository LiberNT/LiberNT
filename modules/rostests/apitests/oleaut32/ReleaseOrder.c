/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check values and arrays that are used while they are released
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>

typedef struct
{
    IUnknown IUnknown_iface;
    LONG Refs;
    LONG Releases;
    VARIANT *Holder;
    VARTYPE HolderType;
    SAFEARRAY *Array;
} ELEMENT;

static HRESULT WINAPI
Element_QueryInterface(IUnknown *This, REFIID Iid, void **Object)
{
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
Element_AddRef(IUnknown *This)
{
    return InterlockedIncrement(&CONTAINING_RECORD(This, ELEMENT, IUnknown_iface)->Refs);
}

static ULONG WINAPI
Element_Release(IUnknown *This)
{
    ELEMENT *Element = CONTAINING_RECORD(This, ELEMENT, IUnknown_iface);

    Element->Releases++;
    if (Element->Holder)
        Element->HolderType = V_VT(Element->Holder);
    if (Element->Array)
    {
        SAFEARRAY *Array = Element->Array;

        Element->Array = NULL;
        SafeArrayDestroyData(Array);
    }
    return InterlockedDecrement(&Element->Refs);
}

static IUnknownVtbl ElementVtbl = { Element_QueryInterface, Element_AddRef, Element_Release };

static void
TestVariant(void)
{
    ELEMENT Element = { { &ElementVtbl }, 1 };
    VARIANT Value;
    HRESULT hr;

    V_VT(&Value) = VT_UNKNOWN;
    V_UNKNOWN(&Value) = &Element.IUnknown_iface;
    Element.Holder = &Value;
    Element.HolderType = VT_ILLEGAL;
    hr = VariantClear(&Value);
    ok(hr == S_OK, "VariantClear returned %#lx\n", hr);
    ok(Element.Releases == 1, "The object was released %ld times\n", Element.Releases);
    ok(Element.HolderType == VT_EMPTY, "The variant had type %u during the release\n", Element.HolderType);
}

static void
TestElement(void)
{
    ELEMENT Element = { { &ElementVtbl }, 1 };
    SAFEARRAYBOUND Bound = { 3, 0 };
    SAFEARRAY *Array;
    VARIANT *Data;
    HRESULT hr;

    Array = SafeArrayCreate(VT_VARIANT, 1, &Bound);
    ok(Array != NULL, "SafeArrayCreate failed\n");
    if (!Array)
        return;
    hr = SafeArrayAccessData(Array, (void **)&Data);
    ok(hr == S_OK, "SafeArrayAccessData returned %#lx\n", hr);
    V_VT(&Data[1]) = VT_UNKNOWN;
    V_UNKNOWN(&Data[1]) = &Element.IUnknown_iface;
    SafeArrayUnaccessData(Array);
    Element.Array = Array;
    hr = SafeArrayDestroyData(Array);
    ok(hr == S_OK, "SafeArrayDestroyData returned %#lx\n", hr);
    ok(Element.Releases == 1, "The element was released %ld times\n", Element.Releases);
    ok(Array->pvData == NULL, "The array still has data\n");
    ok(Array->cLocks == 0, "The array has %lu locks\n", Array->cLocks);
    hr = SafeArrayDestroyDescriptor(Array);
    ok(hr == S_OK, "SafeArrayDestroyDescriptor returned %#lx\n", hr);
}

START_TEST(ReleaseOrder)
{
    TestVariant();
    TestElement();
}
