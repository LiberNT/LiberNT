/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the VT_INT and VT_UINT members of PROPVARIANT
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <objbase.h>
#include <propidl.h>

START_TEST(PropVariantInt)
{
    static const INT Values[] = { 0, 1, -1, 0x7fffffff, (-0x7fffffff - 1) };
    PROPVARIANT Source, Target;
    HRESULT hr;
    ULONG i;

    ok(FIELD_OFFSET(PROPVARIANT, intVal) == FIELD_OFFSET(PROPVARIANT, lVal), "intVal is at %lu\n",
       (ULONG)FIELD_OFFSET(PROPVARIANT, intVal));
    ok(FIELD_OFFSET(PROPVARIANT, uintVal) == FIELD_OFFSET(PROPVARIANT, ulVal), "uintVal is at %lu\n",
       (ULONG)FIELD_OFFSET(PROPVARIANT, uintVal));
    ok(sizeof(PROPVARIANT) == (sizeof(void *) == 8 ? 24 : 16), "the size is %lu\n", (ULONG)sizeof(PROPVARIANT));

    for (i = 0; i < ARRAYSIZE(Values); i++)
    {
        PropVariantInit(&Source);
        PropVariantInit(&Target);
        Source.vt = VT_INT;
        Source.intVal = Values[i];
        hr = PropVariantCopy(&Target, &Source);
        ok(hr == S_OK, "%lu: copying VT_INT returned 0x%lx\n", i, hr);
        ok(Target.vt == VT_INT, "%lu: the copy has type %u\n", i, Target.vt);
        ok(Target.intVal == Values[i], "%lu: the copy is %d\n", i, Target.intVal);
        ok(Target.lVal == Values[i], "%lu: lVal is %ld\n", i, Target.lVal);
        PropVariantClear(&Target);

        PropVariantInit(&Source);
        PropVariantInit(&Target);
        Source.vt = VT_UINT;
        Source.uintVal = (UINT)Values[i];
        hr = PropVariantCopy(&Target, &Source);
        ok(hr == S_OK, "%lu: copying VT_UINT returned 0x%lx\n", i, hr);
        ok(Target.vt == VT_UINT, "%lu: the copy has type %u\n", i, Target.vt);
        ok(Target.uintVal == (UINT)Values[i], "%lu: the copy is %u\n", i, Target.uintVal);
        ok(Target.ulVal == (ULONG)Values[i], "%lu: ulVal is %lu\n", i, Target.ulVal);
        PropVariantClear(&Target);
    }
}
