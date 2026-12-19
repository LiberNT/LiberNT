/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Fast requests and merging of automation tables
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksp.h"

#define KSP_AUTOMATION_TAG 'uAsK'

/* The handler gets the buffers of the caller, so that any access to them can fail */
static
BOOLEAN
KspCallFastHandler(
    _In_ PFNKSFASTHANDLER Handler,
    _In_ PFILE_OBJECT FileObject,
    _In_ PKSIDENTIFIER Request,
    _In_ ULONG RequestLength,
    _Inout_updates_bytes_(DataLength) PVOID Data,
    _In_ ULONG DataLength,
    _Out_ PIO_STATUS_BLOCK IoStatus)
{
    BOOLEAN Handled = TRUE;

    IoStatus->Information = 0;
    _SEH2_TRY
    {
        if (ExGetPreviousMode() != KernelMode && DataLength != 0)
            ProbeForWrite(Data, DataLength, sizeof(UCHAR));
        Handled = Handler(FileObject, Request, RequestLength, Data, DataLength, IoStatus);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        IoStatus->Status = _SEH2_GetExceptionCode();
        IoStatus->Information = 0;
    }
    _SEH2_END;

    return Handled;
}

static
BOOLEAN
KspCaptureIdentifier(
    _In_reads_bytes_(Length) const VOID *Request,
    _In_ ULONG Length,
    _Out_ PKSIDENTIFIER Identifier)
{
    BOOLEAN Captured = TRUE;

    if (Length < sizeof(*Identifier))
        return FALSE;
    _SEH2_TRY
    {
        if (ExGetPreviousMode() != KernelMode)
            ProbeForRead(Request, Length, sizeof(ULONG));
        RtlCopyMemory(Identifier, Request, sizeof(*Identifier));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Captured = FALSE;
    }
    _SEH2_END;

    return Captured;
}

BOOLEAN
NTAPI
KsFastPropertyHandler(
    _In_ PFILE_OBJECT FileObject,
    _In_reads_bytes_(PropertyLength) PKSPROPERTY UNALIGNED Property,
    _In_ ULONG PropertyLength,
    _In_reads_bytes_(DataLength) PVOID UNALIGNED Data,
    _In_ ULONG DataLength,
    _Out_ PIO_STATUS_BLOCK IoStatus,
    _In_ ULONG PropertySetsCount,
    _In_reads_(PropertySetsCount) const KSPROPERTY_SET *PropertySet)
{
    const KSP_SETS Sets = { PropertySetsCount, sizeof(KSPROPERTY_SET), sizeof(KSPROPERTY_ITEM), PropertySet };
    const KSPROPERTY_ITEM *Item;
    const KSPROPERTY_SET *Set;
    PFNKSFASTHANDLER Handler = NULL;
    KSPROPERTY Identifier;
    ULONG Type, i;

    PAGED_CODE();

    if (!KspCaptureIdentifier(Property, PropertyLength, &Identifier))
        return FALSE;
    Type = Identifier.Flags & ~KSPROPERTY_TYPE_TOPOLOGY;
    if (Type != KSPROPERTY_TYPE_GET && Type != KSPROPERTY_TYPE_SET)
        return FALSE;
    Set = KspFindSet(&Sets, &Identifier.Set);
    if (Set == NULL)
        return FALSE;
    Item = KspFindItem(&Sets, Set, Identifier.Id);
    if (Item == NULL || PropertyLength < Item->MinProperty || DataLength < Item->MinData)
        return FALSE;

    for (i = 0; i < Set->FastIoCount && Handler == NULL; i++)
    {
        if (Set->FastIoTable[i].PropertyId != Identifier.Id)
            continue;
        Handler = Type == KSPROPERTY_TYPE_GET ? Set->FastIoTable[i].GetPropertyHandler : Set->FastIoTable[i].SetPropertyHandler;
    }
    if (Handler == NULL)
        return FALSE;
    return KspCallFastHandler(Handler, FileObject, Property, PropertyLength, Data, DataLength, IoStatus);
}

BOOLEAN
NTAPI
KsFastMethodHandler(
    _In_ PFILE_OBJECT FileObject,
    _In_reads_bytes_(MethodLength) PKSMETHOD UNALIGNED Method,
    _In_ ULONG MethodLength,
    _Inout_updates_bytes_(DataLength) PVOID UNALIGNED Data,
    _In_ ULONG DataLength,
    _Out_ PIO_STATUS_BLOCK IoStatus,
    _In_ ULONG MethodSetsCount,
    _In_reads_(MethodSetsCount) const KSMETHOD_SET *MethodSet)
{
    const KSP_SETS Sets = { MethodSetsCount, sizeof(KSMETHOD_SET), sizeof(KSMETHOD_ITEM), MethodSet };
    const KSMETHOD_ITEM *Item;
    const KSMETHOD_SET *Set;
    PFNKSFASTHANDLER Handler = NULL;
    KSMETHOD Identifier;
    ULONG i;

    PAGED_CODE();

    if (!KspCaptureIdentifier(Method, MethodLength, &Identifier))
        return FALSE;
    if ((Identifier.Flags & ~KSMETHOD_TYPE_TOPOLOGY) != KSMETHOD_TYPE_SEND)
        return FALSE;
    Set = KspFindSet(&Sets, &Identifier.Set);
    if (Set == NULL)
        return FALSE;
    Item = KspFindItem(&Sets, Set, Identifier.Id);
    if (Item == NULL || MethodLength < Item->MinMethod || DataLength < Item->MinData)
        return FALSE;

    for (i = 0; i < Set->FastIoCount && Handler == NULL; i++)
    {
        if (Set->FastIoTable[i].MethodId == Identifier.Id)
            Handler = Set->FastIoTable[i].MethodHandler;
    }
    if (Handler == NULL)
        return FALSE;
    return KspCallFastHandler(Handler, FileObject, Method, MethodLength, Data, DataLength, IoStatus);
}

/* Property, method and event sets start with their identifier, the number of their items and the items */
typedef struct _KSP_MERGED_SET
{
    const GUID *Set;
    ULONG ItemsCount;
    const VOID *Items;
} KSP_MERGED_SET, *PKSP_MERGED_SET;

static
const KSP_MERGED_SET *
KspSetAt(
    _In_ const KSP_SETS *Sets,
    _In_ ULONG Index)
{
    return (const KSP_MERGED_SET *)((const UCHAR *)Sets->Sets + (SIZE_T)Index * Sets->SetSize);
}

static
ULONG
KspMergeItems(
    _In_ const KSP_SETS *From,
    _In_opt_ const KSP_MERGED_SET *Set,
    _In_ const KSP_SETS *Dominant,
    _In_opt_ const KSP_MERGED_SET *DominantSet,
    _In_ ULONG ItemSize,
    _Out_opt_ PUCHAR Target)
{
    const UCHAR *Item;
    ULONG Count = 0, i;

    for (i = 0; Set != NULL && i < Set->ItemsCount; i++)
    {
        Item = (const UCHAR *)Set->Items + (SIZE_T)i * From->ItemSize;
        if (DominantSet != NULL && KspFindItem(Dominant, DominantSet, *(const ULONG *)Item) != NULL)
            continue;
        if (Target != NULL)
            RtlCopyMemory(Target + (SIZE_T)Count * ItemSize, Item, From->ItemSize);
        Count++;
    }
    return Count;
}

/* Counts the bytes needed when there is no buffer, and fills it when there is one */
static
SIZE_T
KspMergeSets(
    _In_ const KSP_SETS *A,
    _In_ const KSP_SETS *B,
    _Out_opt_ PUCHAR Buffer,
    _Out_ PKSP_SETS Merged)
{
    const KSP_MERGED_SET *SetA, *SetB;
    PKSP_MERGED_SET Target;
    ULONG i, Count, ItemsCount;
    SIZE_T Offset;
    PUCHAR Items;

    *Merged = *A;
    Merged->ItemSize = max(A->Count != 0 ? A->ItemSize : 0, B->Count != 0 ? B->ItemSize : 0);
    for (i = 0; i < B->Count; i++)
    {
        if (KspFindSet(A, KspSetAt(B, i)->Set) == NULL)
            Merged->Count++;
    }
    Merged->Sets = Buffer;
    Offset = (SIZE_T)Merged->Count * Merged->SetSize;

    for (i = 0, Count = 0; i < A->Count + B->Count; i++)
    {
        SetA = i < A->Count ? KspSetAt(A, i) : NULL;
        SetB = SetA != NULL ? KspFindSet(B, SetA->Set) : KspSetAt(B, i - A->Count);
        if (SetA == NULL && KspFindSet(A, SetB->Set) != NULL)
            continue;

        Items = Buffer != NULL ? Buffer + Offset : NULL;
        ItemsCount = KspMergeItems(A, SetA, A, NULL, Merged->ItemSize, Items);
        Items = Buffer != NULL ? Buffer + Offset + (SIZE_T)ItemsCount * Merged->ItemSize : NULL;
        ItemsCount += KspMergeItems(B, SetB, A, SetA, Merged->ItemSize, Items);
        if (Buffer != NULL)
        {
            Target = (PKSP_MERGED_SET)(Buffer + (SIZE_T)Count * Merged->SetSize);
            RtlCopyMemory(Target, SetA != NULL ? SetA : SetB, Merged->SetSize);
            Target->Items = Buffer + Offset;
            Target->ItemsCount = ItemsCount;
        }
        Offset += (SIZE_T)ItemsCount * Merged->ItemSize;
        Count++;
    }
    ASSERT(Count == Merged->Count);
    return Offset;
}

NTSTATUS
NTAPI
KsMergeAutomationTables(
    _Out_ PKSAUTOMATION_TABLE *AutomationTableAB,
    _In_opt_ PKSAUTOMATION_TABLE AutomationTableA,
    _In_opt_ PKSAUTOMATION_TABLE AutomationTableB,
    _In_opt_ KSOBJECT_BAG Bag)
{
    KSP_SETS A[3], B[3], Merged[3];
    PKSAUTOMATION_TABLE Table;
    SIZE_T Size = sizeof(*Table), Sizes[3];
    NTSTATUS Status;
    PUCHAR Buffer;
    ULONG i;

    PAGED_CODE();

    *AutomationTableAB = NULL;
    if (AutomationTableA == NULL && AutomationTableB == NULL)
        return STATUS_SUCCESS;
    if (AutomationTableA == NULL || AutomationTableB == NULL)
    {
        Table = AutomationTableA != NULL ? AutomationTableA : AutomationTableB;
        *AutomationTableAB = Table;
        return STATUS_SUCCESS;
    }

    A[0] = (KSP_SETS){ AutomationTableA->PropertySetsCount, sizeof(KSPROPERTY_SET), AutomationTableA->PropertyItemSize, AutomationTableA->PropertySets };
    A[1] = (KSP_SETS){ AutomationTableA->MethodSetsCount, sizeof(KSMETHOD_SET), AutomationTableA->MethodItemSize, AutomationTableA->MethodSets };
    A[2] = (KSP_SETS){ AutomationTableA->EventSetsCount, sizeof(KSEVENT_SET), AutomationTableA->EventItemSize, AutomationTableA->EventSets };
    B[0] = (KSP_SETS){ AutomationTableB->PropertySetsCount, sizeof(KSPROPERTY_SET), AutomationTableB->PropertyItemSize, AutomationTableB->PropertySets };
    B[1] = (KSP_SETS){ AutomationTableB->MethodSetsCount, sizeof(KSMETHOD_SET), AutomationTableB->MethodItemSize, AutomationTableB->MethodSets };
    B[2] = (KSP_SETS){ AutomationTableB->EventSetsCount, sizeof(KSEVENT_SET), AutomationTableB->EventItemSize, AutomationTableB->EventSets };

    for (i = 0; i < RTL_NUMBER_OF(A); i++)
    {
        Sizes[i] = KspMergeSets(&A[i], &B[i], NULL, &Merged[i]);
        Size += Sizes[i];
    }
    Table = ExAllocatePoolWithTag(NonPagedPoolNx, Size, KSP_AUTOMATION_TAG);
    if (Table == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Table, Size);
    Buffer = (PUCHAR)(Table + 1);
    for (i = 0; i < RTL_NUMBER_OF(A); i++)
    {
        KspMergeSets(&A[i], &B[i], Buffer, &Merged[i]);
        Buffer += Sizes[i];
    }
    ASSERT(Buffer == (PUCHAR)Table + Size);

    Table->PropertySetsCount = Merged[0].Count;
    Table->PropertyItemSize = Merged[0].ItemSize;
    Table->PropertySets = Merged[0].Sets;
    Table->MethodSetsCount = Merged[1].Count;
    Table->MethodItemSize = Merged[1].ItemSize;
    Table->MethodSets = Merged[1].Sets;
    Table->EventSetsCount = Merged[2].Count;
    Table->EventItemSize = Merged[2].ItemSize;
    Table->EventSets = Merged[2].Sets;

    if (Bag != NULL)
    {
        Status = KsAddItemToObjectBag(Bag, Table, NULL);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Table, KSP_AUTOMATION_TAG);
            return Status;
        }
        KsRemoveItemFromObjectBag(Bag, AutomationTableA, TRUE);
        KsRemoveItemFromObjectBag(Bag, AutomationTableB, TRUE);
    }
    *AutomationTableAB = Table;
    return STATUS_SUCCESS;
}
