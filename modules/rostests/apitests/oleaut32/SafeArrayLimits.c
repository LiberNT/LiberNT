/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the size limits of safe arrays
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>

START_TEST(SafeArrayLimits)
{
    static const struct
    {
        VARTYPE Type;
        UINT Dimensions;
        SAFEARRAYBOUND Bounds[3];
    } Cases[] =
    {
        { VT_UI1, 2, { { 0x10000 }, { 0x10000 } } },
        { VT_UI1, 2, { { 0x10001 }, { 0x10000 } } },
        { VT_UI1, 3, { { 0x10000 }, { 0x10000 }, { 2 } } },
        { VT_I2, 1, { { 0x80000001 } } },
        { VT_I4, 1, { { 0x40000001 } } },
        { VT_R8, 1, { { 0x20000001 } } },
        { VT_VARIANT, 1, { { 0xffffffffu / sizeof(VARIANT) + 1 } } },
        { VT_VARIANT, 1, { { 0xffffffffu / sizeof(VARIANT) + 2 } } },
        { VT_VARIANT, 2, { { 0xffffffffu / sizeof(VARIANT) + 2 }, { 1 } } },
        { VT_VARIANT, 1, { { 0xffffffff } } },
    };
    SAFEARRAYBOUND Bounds[3], Grown;
    SAFEARRAY *Array;
    UINT Index, Last;
    HRESULT hr;

    for (Index = 0; Index < _countof(Cases); ++Index)
    {
        winetest_push_context("Case %u", Index);
        Last = Cases[Index].Dimensions - 1;
        memcpy(Bounds, Cases[Index].Bounds, sizeof(Bounds));
        Array = SafeArrayCreate(Cases[Index].Type, Cases[Index].Dimensions, Bounds);
        ok(Array == NULL, "The array was created\n");
        if (!Last)
        {
            Array = SafeArrayCreateVector(Cases[Index].Type, 0, Bounds[0].cElements);
            ok(Array == NULL, "The vector was created\n");
        }
        if (Last < 2 && Bounds[Last].cElements > 1)
        {
            Grown = Bounds[Last];
            Grown.lLbound = 5;
            Bounds[Last].cElements = 1;
            Array = SafeArrayCreate(Cases[Index].Type, Cases[Index].Dimensions, Bounds);
            ok(Array != NULL, "The small array was not created\n");
            hr = SafeArrayRedim(Array, &Grown);
            ok(hr == E_OUTOFMEMORY, "SafeArrayRedim returned %#lx\n", hr);
            ok(Array->rgsabound[0].cElements == 1, "The array has %lu elements\n", Array->rgsabound[0].cElements);
            if (hr != S_OK)
                SafeArrayDestroy(Array);
        }
        winetest_pop_context();
    }
}
