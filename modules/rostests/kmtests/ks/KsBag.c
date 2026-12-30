/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contract of the object bags
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsAv.h"

#define BAG_TAG 'gBsK'

static const KSFILTER_DESCRIPTOR Filter =
{
    &KavPlainFilter, NULL, KSFILTER_DESCRIPTOR_VERSION, 0, &KavReference, 0, sizeof(KSPIN_DESCRIPTOR_EX), NULL,
    0, NULL, 0, sizeof(KSNODE_DESCRIPTOR), NULL, 0, NULL, NULL
};

static ULONG FreeCalls;
static PVOID FreedItem;

static
VOID
NTAPI
CountFree(
    _In_ PVOID Item)
{
    FreeCalls++;
    FreedItem = Item;
}

START_TEST(KsBag)
{
    KSOBJECT_BAG Bag = NULL, Copy = NULL;
    ULONG First = 1, Second = 2, Third = 3;
    PULONG Value, Edited, Grown;

    if (!KavBegin(&Filter))
        return;
    ok_eq_hex(KsAllocateObjectBag(Kav.Device, &Bag), STATUS_SUCCESS);
    ok_eq_hex(KsAllocateObjectBag(Kav.Device, &Copy), STATUS_SUCCESS);
    if (skip(Bag != NULL && Copy != NULL, "There is no bag\n"))
    {
        KavDelete();
        return;
    }

    /* An item counts how often it was added */
    FreeCalls = 0;
    ok_eq_ulong(KsRemoveItemFromObjectBag(Bag, &First, TRUE), 0UL);
    ok_eq_hex(KsAddItemToObjectBag(Bag, &First, CountFree), STATUS_SUCCESS);
    ok_eq_hex(KsAddItemToObjectBag(Bag, &First, CountFree), STATUS_SUCCESS);
    ok_eq_ulong(KsRemoveItemFromObjectBag(Bag, &First, TRUE), 2UL);
    ok_eq_ulong(FreeCalls, 0UL);
    ok_eq_ulong(KsRemoveItemFromObjectBag(Bag, &First, TRUE), 1UL);
    ok_eq_ulong(FreeCalls, 1UL);
    ok_eq_pointer(FreedItem, &First);
    ok_eq_ulong(KsRemoveItemFromObjectBag(Bag, &First, TRUE), 0UL);
    ok_eq_hex(KsAddItemToObjectBag(Bag, &First, CountFree), STATUS_SUCCESS);
    ok_eq_ulong(KsRemoveItemFromObjectBag(Bag, &First, FALSE), 1UL);
    ok_eq_ulong(FreeCalls, 1UL);

    /* An item in two bags is freed by the last of them */
    ok_eq_hex(KsAddItemToObjectBag(Bag, &Second, CountFree), STATUS_SUCCESS);
    ok_eq_hex(KsAddItemToObjectBag(Bag, &Third, CountFree), STATUS_SUCCESS);
    ok_eq_hex(KsCopyObjectBagItems(Copy, Bag), STATUS_SUCCESS);
    ok_eq_ulong(KsRemoveItemFromObjectBag(Bag, &Second, TRUE), 2UL);
    ok_eq_ulong(FreeCalls, 1UL);
    ok_eq_ulong(KsRemoveItemFromObjectBag(Copy, &Second, TRUE), 1UL);
    ok_eq_ulong(FreeCalls, 2UL);
    KsFreeObjectBag(Bag);
    ok_eq_ulong(FreeCalls, 2UL);
    KsFreeObjectBag(Copy);
    ok_eq_ulong(FreeCalls, 3UL);
    ok_eq_pointer(FreedItem, &Third);

    /* What is edited is replaced by a copy, unless the bag has it already */
    ok_eq_hex(KsAllocateObjectBag(Kav.Device, &Bag), STATUS_SUCCESS);
    Value = &First;
    ok_eq_hex(_KsEdit(Bag, (PVOID *)&Value, sizeof(ULONG), sizeof(ULONG), BAG_TAG), STATUS_SUCCESS);
    ok(Value != &First && *Value == 1, "There is no copy\n");
    Edited = Value;
    ok_eq_hex(_KsEdit(Bag, (PVOID *)&Value, sizeof(ULONG), sizeof(ULONG), BAG_TAG), STATUS_SUCCESS);
    ok_eq_pointer(Value, Edited);
    ok_eq_hex(_KsEdit(Bag, (PVOID *)&Value, 4 * sizeof(ULONG), sizeof(ULONG), BAG_TAG), STATUS_SUCCESS);
    Grown = Value;
    ok(Grown != Edited, "A small item has grown in place\n");
    ok_eq_ulong(Grown[0], 1UL);
    ok_eq_ulong(Grown[3], 0UL);
    ok_eq_ulong(KsRemoveItemFromObjectBag(Bag, Edited, FALSE), 0UL);
    Value = NULL;
    ok_eq_hex(_KsEdit(Bag, (PVOID *)&Value, sizeof(ULONG), 0, BAG_TAG), STATUS_SUCCESS);
    ok(Value != NULL && *Value == 0, "There is no new item\n");
    KsFreeObjectBag(Bag);
    KavDelete();
}
