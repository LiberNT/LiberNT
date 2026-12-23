/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contract of the fast requests and automation tables of ks.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsTest.h"

static const GUID FirstSet = { 0x8c2f6e4d, 0xa075, 0x414c, { 0xad, 0x93, 0x4f, 0x50, 0x61, 0x72, 0x83, 0x21 } };
static const GUID SecondSet = { 0x8c2f6e4d, 0xa075, 0x414c, { 0xad, 0x93, 0x4f, 0x50, 0x61, 0x72, 0x83, 0x22 } };
static const GUID ThirdSet = { 0x8c2f6e4d, 0xa075, 0x414c, { 0xad, 0x93, 0x4f, 0x50, 0x61, 0x72, 0x83, 0x23 } };
static ULONG FastCalls;
static BOOLEAN FastResult;

static
BOOLEAN
NTAPI
FastHandler(
    _In_ PFILE_OBJECT FileObject,
    _In_reads_bytes_(RequestLength) PKSIDENTIFIER UNALIGNED Request,
    _In_ ULONG RequestLength,
    _Inout_updates_bytes_(DataLength) PVOID UNALIGNED Data,
    _In_ ULONG DataLength,
    _Out_ PIO_STATUS_BLOCK IoStatus)
{
    UNREFERENCED_PARAMETER(FileObject);
    UNREFERENCED_PARAMETER(Request);
    UNREFERENCED_PARAMETER(RequestLength);

    FastCalls++;
    if (!FastResult)
        return FALSE;
    *(PULONG)Data = 0xFA57;
    IoStatus->Information = DataLength;
    IoStatus->Status = STATUS_SUCCESS;
    return TRUE;
}

static
NTSTATUS
NTAPI
SlowHandler(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(Request);
    UNREFERENCED_PARAMETER(Data);

    return STATUS_SUCCESS;
}

static const KSPROPERTY_ITEM FastPropertyItems[] =
{
    { 1, { SlowHandler }, sizeof(KSPROPERTY), sizeof(ULONG), { SlowHandler }, NULL, 0, NULL, NULL, 0 },
    { 2, { SlowHandler }, sizeof(KSPROPERTY), sizeof(ULONG), { NULL }, NULL, 0, NULL, NULL, 0 },
};
static const KSFASTPROPERTY_ITEM FastProperties[] = { { 1, { FastHandler }, { NULL }, 0 }, { 3, { FastHandler }, { NULL }, 0 } };
static const KSPROPERTY_SET FastPropertySets[] =
{
    { &FirstSet, RTL_NUMBER_OF(FastPropertyItems), FastPropertyItems, RTL_NUMBER_OF(FastProperties), FastProperties }
};
static const KSMETHOD_ITEM FastMethodItems[] = { { 1, { SlowHandler }, sizeof(KSMETHOD), sizeof(ULONG), NULL, KSMETHOD_TYPE_WRITE } };
static const KSFASTMETHOD_ITEM FastMethods[] = { { 1, { FastHandler } } };
static const KSMETHOD_SET FastMethodSets[] =
{
    { &FirstSet, RTL_NUMBER_OF(FastMethodItems), FastMethodItems, RTL_NUMBER_OF(FastMethods), FastMethods }
};

static
BOOLEAN
FastProperty(
    _In_ const GUID *Set,
    _In_ ULONG Id,
    _In_ ULONG Flags,
    _In_ ULONG RequestLength,
    _Out_ PULONG Data,
    _In_ ULONG DataLength,
    _Out_ PIO_STATUS_BLOCK IoStatus)
{
    KSPROPERTY Property;

    Property.Set = *Set;
    Property.Id = Id;
    Property.Flags = Flags;
    IoStatus->Status = STATUS_PENDING;
    IoStatus->Information = MAXULONG_PTR;
    FastCalls = 0;
    return KsFastPropertyHandler(NULL, &Property, RequestLength, Data, DataLength, IoStatus, RTL_NUMBER_OF(FastPropertySets), FastPropertySets);
}

/* The requests and the data are in kernel memory, so a thread of the system sends them */
static KSTART_ROUTINE FastRequests;

static
VOID
NTAPI
FastRequests(
    _In_opt_ PVOID Context)
{
    IO_STATUS_BLOCK IoStatus;
    KSMETHOD Method;
    ULONG Value = 0;

    UNREFERENCED_PARAMETER(Context);

    FastResult = TRUE;
    ok_bool_true(FastProperty(&FirstSet, 1, KSPROPERTY_TYPE_GET, sizeof(KSPROPERTY), &Value, sizeof(Value), &IoStatus), "Fast property");
    ok_eq_ulong(FastCalls, 1UL);
    ok_eq_hex(Value, 0xFA57UL);
    ok_eq_hex(IoStatus.Status, STATUS_SUCCESS);
    ok_eq_ulongptr(IoStatus.Information, sizeof(ULONG));

    /* Without a fast handler the caller has to send an IRP */
    ok_bool_false(FastProperty(&FirstSet, 1, KSPROPERTY_TYPE_SET, sizeof(KSPROPERTY), &Value, sizeof(Value), &IoStatus), "Fast set");
    ok_bool_false(FastProperty(&FirstSet, 2, KSPROPERTY_TYPE_GET, sizeof(KSPROPERTY), &Value, sizeof(Value), &IoStatus), "Slow item");
    ok_bool_false(FastProperty(&FirstSet, 9, KSPROPERTY_TYPE_GET, sizeof(KSPROPERTY), &Value, sizeof(Value), &IoStatus), "No item");
    ok_bool_false(FastProperty(&SecondSet, 1, KSPROPERTY_TYPE_GET, sizeof(KSPROPERTY), &Value, sizeof(Value), &IoStatus), "No set");
    ok_bool_false(FastProperty(&FirstSet, 1, KSPROPERTY_TYPE_BASICSUPPORT, sizeof(KSPROPERTY), &Value, sizeof(Value), &IoStatus), "Support");
    ok_eq_ulong(FastCalls, 0UL);
    FastResult = FALSE;
    ok_bool_false(FastProperty(&FirstSet, 1, KSPROPERTY_TYPE_GET, sizeof(KSPROPERTY), &Value, sizeof(Value), &IoStatus), "Refused");
    ok_eq_ulong(FastCalls, 1UL);

    FastResult = TRUE;
    FastCalls = 0;
    Value = 0;
    Method.Set = FirstSet;
    Method.Id = 1;
    Method.Flags = KSMETHOD_TYPE_SEND;
    IoStatus.Information = MAXULONG_PTR;
    ok_bool_true(KsFastMethodHandler(NULL, &Method, sizeof(Method), &Value, sizeof(Value), &IoStatus, RTL_NUMBER_OF(FastMethodSets), FastMethodSets), "Fast method");
    ok_eq_ulong(FastCalls, 1UL);
    ok_eq_hex(Value, 0xFA57UL);
    Method.Id = 2;
    ok_bool_false(KsFastMethodHandler(NULL, &Method, sizeof(Method), &Value, sizeof(Value), &IoStatus, RTL_NUMBER_OF(FastMethodSets), FastMethodSets), "No method");
}

START_TEST(KsFastRequests)
{
    PKTHREAD Thread = KmtStartThread(FastRequests, NULL);

    KmtFinishThread(Thread, NULL);
}

static const KSPROPERTY_ITEM ItemsA1[] = { { 1, { SlowHandler }, 10, 0, { NULL }, NULL, 0, NULL, NULL, 0 }, { 2, { SlowHandler }, 20, 0, { NULL }, NULL, 0, NULL, NULL, 0 } };
static const KSPROPERTY_ITEM ItemsB1[] = { { 2, { SlowHandler }, 21, 0, { NULL }, NULL, 0, NULL, NULL, 0 }, { 3, { SlowHandler }, 31, 0, { NULL }, NULL, 0, NULL, NULL, 0 } };
static const KSPROPERTY_ITEM ItemsA2[] = { { 4, { SlowHandler }, 40, 0, { NULL }, NULL, 0, NULL, NULL, 0 } };
static const KSPROPERTY_ITEM ItemsB3[] = { { 5, { SlowHandler }, 50, 0, { NULL }, NULL, 0, NULL, NULL, 0 } };
static const KSPROPERTY_SET SetsA[] = { { &FirstSet, 2, ItemsA1, 0, NULL }, { &SecondSet, 1, ItemsA2, 0, NULL } };
static const KSPROPERTY_SET SetsB[] = { { &FirstSet, 2, ItemsB1, 0, NULL }, { &ThirdSet, 1, ItemsB3, 0, NULL } };
static const KSAUTOMATION_TABLE TableA = { 2, sizeof(KSPROPERTY_ITEM), SetsA, 0, 0, NULL, 0, 0, NULL };
static const KSAUTOMATION_TABLE TableB = { 2, sizeof(KSPROPERTY_ITEM), SetsB, 0, 0, NULL, 0, 0, NULL };

static
const KSPROPERTY_ITEM *
MergedItem(
    _In_ const KSAUTOMATION_TABLE *Table,
    _In_ const GUID *Set,
    _In_ ULONG Id,
    _Out_ PULONG ItemsCount)
{
    const KSPROPERTY_ITEM *Found = NULL;
    ULONG i, j;

    *ItemsCount = 0;
    for (i = 0; i < Table->PropertySetsCount; i++)
    {
        if (!IsEqualGUID(Table->PropertySets[i].Set, Set))
            continue;
        *ItemsCount = Table->PropertySets[i].PropertiesCount;
        for (j = 0; j < *ItemsCount; j++)
        {
            if (Table->PropertySets[i].PropertyItem[j].PropertyId == Id)
                Found = &Table->PropertySets[i].PropertyItem[j];
        }
    }
    return Found;
}

START_TEST(KsMergeTables)
{
    PKSAUTOMATION_TABLE Merged = (PKSAUTOMATION_TABLE)1;
    const KSPROPERTY_ITEM *Item;
    ULONG Count;

    ok_eq_hex(KsMergeAutomationTables(&Merged, NULL, NULL, NULL), STATUS_SUCCESS);
    ok_eq_pointer(Merged, NULL);

    Merged = NULL;
    ok_eq_hex(KsMergeAutomationTables(&Merged, (PKSAUTOMATION_TABLE)&TableA, (PKSAUTOMATION_TABLE)&TableB, NULL), STATUS_SUCCESS);
    ok(Merged != NULL && Merged != &TableA && Merged != &TableB, "No new table\n");
    if (Merged == NULL || Merged == &TableA || Merged == &TableB)
        return;
    ok_eq_ulong(Merged->PropertySetsCount, 3UL);
    ok_eq_ulong(Merged->PropertyItemSize, (ULONG)sizeof(KSPROPERTY_ITEM));
    ok_eq_ulong(Merged->MethodSetsCount, 0UL);
    ok_eq_ulong(Merged->EventSetsCount, 0UL);

    /* The first table decides when both have an item */
    Item = MergedItem(Merged, &FirstSet, 2, &Count);
    ok_eq_ulong(Count, 3UL);
    ok(Item != NULL && Item->MinProperty == 20, "The wrong item\n");
    Item = MergedItem(Merged, &FirstSet, 3, &Count);
    ok(Item != NULL && Item->MinProperty == 31, "The item of the second table is missing\n");
    Item = MergedItem(Merged, &SecondSet, 4, &Count);
    ok(Item != NULL && Count == 1, "The set of the first table is missing\n");
    Item = MergedItem(Merged, &ThirdSet, 5, &Count);
    ok(Item != NULL && Count == 1, "The set of the second table is missing\n");
    ExFreePool(Merged);

    Merged = NULL;
    ok_eq_hex(KsMergeAutomationTables(&Merged, (PKSAUTOMATION_TABLE)&TableA, NULL, NULL), STATUS_SUCCESS);
    ok(Merged != NULL && Merged->PropertySetsCount == 2, "No copy of the first table\n");
    if (Merged != NULL && Merged != &TableA)
        ExFreePool(Merged);
}
