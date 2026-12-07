/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for where an icon view puts the label of an item without an image list
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

static void TestLabel(void)
{
    HWND List;
    LVITEMA Item = { LVIF_TEXT };
    char Text[] = "item";
    RECT Label = { LVIR_LABEL };
    LVHITTESTINFO Hit = { { 0 } };
    DWORD Spacing;
    int i;

    List = CreateWindowExA(0, WC_LISTVIEWA, "", WS_POPUP | WS_VISIBLE | LVS_ICON, 10, 10, 300, 200, NULL, NULL, NULL, NULL);
    ok(List != NULL, "CreateWindowExA failed, error %lu\n", GetLastError());
    if (!List)
        return;

    Item.pszText = Text;
    for (i = 0; i < 2; i++)
    {
        Item.iItem = i;
        SendMessageA(List, LVM_INSERTITEMA, 0, (LPARAM)&Item);
    }
    UpdateWindow(List);

    Spacing = (DWORD)SendMessageA(List, LVM_GETITEMSPACING, FALSE, 0);
    ok(SendMessageA(List, LVM_GETITEMRECT, 0, (LPARAM)&Label), "No label rectangle\n");
    ok(Label.top >= 0 && Label.top < Label.bottom && Label.bottom <= HIWORD(Spacing), "The label is at %ld..%ld, the items are %u apart\n",
       Label.top, Label.bottom, HIWORD(Spacing));
    ok(Label.left >= 0 && Label.left < Label.right && Label.right <= LOWORD(Spacing), "The label is at %ld..%ld, the items are %u apart\n",
       Label.left, Label.right, LOWORD(Spacing));

    Hit.pt.x = (Label.left + Label.right) / 2;
    Hit.pt.y = (Label.top + Label.bottom) / 2;
    ok(SendMessageA(List, LVM_HITTEST, 0, (LPARAM)&Hit) == 0, "The label does not hit its item, item %d\n", Hit.iItem);
    ok(Hit.flags == LVHT_ONITEMLABEL, "Hit flags 0x%x\n", Hit.flags);

    DestroyWindow(List);
}

START_TEST(ListViewIconLabel)
{
    ACTCTXW Context = { sizeof(Context) };
    WCHAR Path[MAX_PATH], *Separator;
    ULONG_PTR Cookie;
    HANDLE ActCtx;

    InitCommonControls();
    winetest_push_context("version 6");
    TestLabel();
    winetest_pop_context();

    GetModuleFileNameW(NULL, Path, MAX_PATH);
    Separator = wcsrchr(Path, L'\\');
    if (Separator)
        wcscpy(Separator + 1, L"comctl32v5.manifest");
    Context.lpSource = Path;
    ActCtx = CreateActCtxW(&Context);
    if (ActCtx == INVALID_HANDLE_VALUE || !ActivateActCtx(ActCtx, &Cookie))
    {
        skip("comctl32v5.manifest is not next to the test\n");
        return;
    }

    winetest_push_context("version 5");
    TestLabel();
    winetest_pop_context();
    DeactivateActCtx(0, Cookie);
    ReleaseActCtx(ActCtx);
}
