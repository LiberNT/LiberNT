/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Label geometry of a list view item when the text-metrics query is unavailable
 * COPYRIGHT:   Copyright 2026 Erkin Alp Güney <erkinalp9035@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

/*
 * LISTVIEW_SaveTextMetrics stores the font's tmHeight only when GetTextMetricsW() succeeds.
 * When the metrics query fails (its GetDC() returned no DC), the cached height stays 0, and
 * the label round-up in LISTVIEW_GetItemMetrics divided by it.  The regression is driven by
 * exhausting the process's GDI handle quota with memory DCs while the list view is created,
 * which makes GetDC() fail at that point; the DCs are released again before the label is
 * measured, so the only missing input is the cached text height.
 */
#define MAX_LEAKED_DCS 20000

static HDC *LeakedDcs;
static ULONG LeakedDcCount;

static BOOLEAN ExhaustGdiHandles(void)
{
    ULONG i;

    LeakedDcs = HeapAlloc(GetProcessHeap(), 0, MAX_LEAKED_DCS * sizeof(HDC));
    if (!LeakedDcs)
        return FALSE;

    for (i = 0; i < MAX_LEAKED_DCS; i++)
    {
        HDC Dc = CreateCompatibleDC(NULL);
        if (!Dc)
            break;
        LeakedDcs[LeakedDcCount++] = Dc;
    }
    return LeakedDcCount > 0 && LeakedDcCount < MAX_LEAKED_DCS;
}

static void ReleaseGdiHandles(void)
{
    ULONG i;

    for (i = 0; i < LeakedDcCount; i++)
        DeleteDC(LeakedDcs[i]);
    LeakedDcCount = 0;
    if (LeakedDcs)
        HeapFree(GetProcessHeap(), 0, LeakedDcs);
    LeakedDcs = NULL;
}

static HWND CreateList(void)
{
    return CreateWindowExA(0, WC_LISTVIEWA, "", WS_POPUP | LVS_ICON,
                           10, 10, 300, 200, NULL, NULL, NULL, NULL);
}

static void CheckLabelBounds(HWND List)
{
    LVITEMA Item = { LVIF_TEXT };
    char Text[] = "item";
    RECT Label = { LVIR_LABEL };

    Item.pszText = Text;
    ok(SendMessageA(List, LVM_INSERTITEMA, 0, (LPARAM)&Item) == 0,
       "LVM_INSERTITEMA failed\n");
    UpdateWindow(List);

    ok(SendMessageA(List, LVM_GETITEMRECT, 0, (LPARAM)&Label),
       "LVM_GETITEMRECT(LVIR_LABEL) failed\n");
    ok(Label.right > Label.left && Label.bottom > Label.top,
       "the label is empty: %ld..%ld x %ld..%ld\n",
       Label.left, Label.right, Label.top, Label.bottom);
}

static void TestLabel(BOOLEAN ExhaustMetrics)
{
    HWND List;

    if (ExhaustMetrics)
    {
        if (!ExhaustGdiHandles())
        {
            skip("the GDI handle quota was not reached in %u handles\n", MAX_LEAKED_DCS);
            ReleaseGdiHandles();
            return;
        }
        List = CreateList();
        ReleaseGdiHandles();
    }
    else
    {
        List = CreateList();
    }

    if (!List)
    {
        if (ExhaustMetrics)
        {
            skip("the list view could not be created with the GDI handle quota exhausted (error %lu)\n",
                 GetLastError());
            return;
        }
        ok(0, "CreateWindowExA failed, error %lu\n", GetLastError());
        return;
    }

    CheckLabelBounds(List);
    DestroyWindow(List);
}

START_TEST(ListViewTextMetrics)
{
    InitCommonControls();

    /* Control: text metrics are available, the label has its normal bounds. */
    winetest_push_context("metrics available");
    TestLabel(FALSE);
    winetest_pop_context();

    /* Regression: the text-metrics query fails while the list view is created, so the cached
     * text height is 0 when the label is measured.  Before the fix the label round-up divided
     * by it; the fallback must still produce a non-empty label rectangle. */
    winetest_push_context("metrics unavailable");
    TestLabel(TRUE);
    winetest_pop_context();
}
