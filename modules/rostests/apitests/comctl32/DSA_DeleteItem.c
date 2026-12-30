/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check DSA_DeleteItem results, array contents and reuse after deleting the last item
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

typedef BOOL (WINAPI *PFN_DSA_DELETEITEM)(HDSA, INT);
static PFN_DSA_DELETEITEM pDSA_DeleteItem;

static void
CheckDelete(HDSA Array, INT Index, BOOL Expected, INT Count, const INT *Values)
{
    BOOL Result = pDSA_DeleteItem(Array, Index);
    INT i;

    ok(Result == Expected, "Delete %d returned %d, expected %d\n", Index, Result, Expected);
    ok(DSA_GetItemCount(Array) == Count, "Delete %d left %d items, expected %d\n",
       Index, DSA_GetItemCount(Array), Count);
    for (i = 0; i < Count; ++i)
    {
        const INT *Item = DSA_GetItemPtr(Array, i);
        ok(Item && *Item == Values[i], "Delete %d left the wrong item at %d, expected %d\n",
           Index, i, Values[i]);
    }
    ok(!DSA_GetItemPtr(Array, Count), "Delete %d left item %d accessible\n", Index, Count);
}

static BOOL
AppendValues(HDSA Array, INT *Values, INT Count)
{
    INT i, Result;

    for (i = 0; i < Count; ++i)
    {
        Result = DSA_AppendItem(Array, &Values[i]);
        ok(Result == i, "Append returned %d, expected %d\n", Result, i);
        if (Result != i)
            return FALSE;
    }
    return TRUE;
}

static void
CheckArray(INT Grow)
{
    INT Values[] = {11, 22, 33, 44};
    const INT Remaining[] = {11, 22, 44};
    HDSA Array = DSA_Create(sizeof(INT), Grow);
    INT Result;

    ok(Array != NULL, "DSA_Create failed with growth %d\n", Grow);
    if (!Array)
        return;

    CheckDelete(Array, 0, FALSE, 0, NULL);
    if (AppendValues(Array, Values, (INT)ARRAYSIZE(Values)))
    {
        CheckDelete(Array, -1, FALSE, 4, Values);
        CheckDelete(Array, 4, FALSE, 4, Values);
        CheckDelete(Array, 2, TRUE, 3, Remaining);
        CheckDelete(Array, 0, TRUE, 2, Remaining + 1);
        CheckDelete(Array, 1, TRUE, 1, Remaining + 1);
        CheckDelete(Array, 0, TRUE, 0, NULL);
        CheckDelete(Array, 0, FALSE, 0, NULL);
        Result = DSA_AppendItem(Array, &Values[0]);
        ok(Result == 0, "Append to emptied array returned %d\n", Result);
        CheckDelete(Array, 1, FALSE, 1, Values);
        CheckDelete(Array, 0, TRUE, 0, NULL);
    }

    ok(DSA_Destroy(Array), "DSA_Destroy failed with growth %d\n", Grow);
}

START_TEST(DSA_DeleteItem)
{
    HMODULE Module;
    BOOL Found;

    /* Resolve ordinal 326 in the same Common Controls version that creates the array. */
    Found = GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               (LPCWSTR)DSA_Create, &Module);
    ok(Found, "Could not locate the module containing DSA_Create, error %lu\n", GetLastError());
    if (!Found)
        return;

    pDSA_DeleteItem = (PFN_DSA_DELETEITEM)GetProcAddress(Module, MAKEINTRESOURCEA(326));
    ok(pDSA_DeleteItem != NULL, "Could not resolve DSA_DeleteItem at ordinal 326, error %lu\n", GetLastError());
    if (!pDSA_DeleteItem)
        return;

    CheckArray(1);
    CheckArray(4);
}
