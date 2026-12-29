/*
 * PROJECT:     LiberNT Kernel tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Read the loader's SYSTEM hive from the single native boot process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/include/mm.h>
#include <mm/include/miproc.h>
#include <ndk/rtlfuncs.h>
#include <cmlib.h>
#include <internal/cmboot.h>
#include <config/cmvalueinfo.h>
#include "service.h"

static HHIVE KiSystemHive;
static HCELL_INDEX KiCurrentControlSet;

BOOLEAN
KiOpenBootHive(PLOADER_PARAMETER_BLOCK Block)
{
    UNICODE_STRING Current = RTL_CONSTANT_STRING(L"Current");
    PHBASE_BLOCK Base = Block->RegistryBase;
    BOOLEAN AutoSelect;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!KiSystemHive.BaseBlock);
    if (!Base || Block->RegistryLength < HBLOCK_SIZE || Base->Length > Block->RegistryLength - HBLOCK_SIZE)
        return FALSE;
    /* Winload checked the cells with CmCheckRegistry before handoff. */
    Status = HvInitialize(&KiSystemHive,
                          HINIT_FLAT,
                          0,
                          HFILE_TYPE_PRIMARY,
                          Base,
                          NULL,
                          NULL,
                          NULL,
                          NULL,
                          1,
                          NULL);
    if (!NT_SUCCESS(Status))
        return FALSE;
    ASSERT(KiSystemHive.ReadOnly);
    ASSERT(KiSystemHive.Flat);
    ASSERT(KiSystemHive.BaseBlock == Base);
    KiCurrentControlSet = CmpFindControlSet(&KiSystemHive,
                                            Base->RootCell,
                                            &Current,
                                            &AutoSelect);
    return KiCurrentControlSet != HCELL_NIL;
}

static PULONG
KiBootKeySlot(KI_BOOT_KEYS *Keys, ULONG_PTR Handle)
{
    ULONG_PTR Index = Handle / (OBJ_HANDLE_TAGBITS + 1) - 1;

    ASSERT(Keys != NULL);
    if (Index >= RTL_NUMBER_OF(Keys->Cells) || !Keys->Cells[Index])
        return NULL;
    return &Keys->Cells[Index];
}

NTSTATUS
KiCloseBootKey(KI_BOOT_KEYS *Keys, ULONG_PTR Handle)
{
    PULONG Slot = KiBootKeySlot(Keys, Handle);

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Slot)
        return STATUS_INVALID_HANDLE;
    ASSERT(Keys->Closed < Keys->Opened);
    *Slot = 0;
    ++Keys->Closed;
    return STATUS_SUCCESS;
}

static NTSTATUS
KiFindBootKey(KI_BOOT_KEYS *Keys, HANDLE Root, UNICODE_STRING Path, PHCELL_INDEX Cell)
{
    UNICODE_STRING Prefix = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System");
    UNICODE_STRING Current = RTL_CONSTANT_STRING(L"CurrentControlSet");
    HCELL_INDEX Key = KiSystemHive.BaseBlock->RootCell;

    ASSERT(Cell != NULL);
    ASSERT(KiSystemHive.ReadOnly);
    ASSERT(Path.Length <= Path.MaximumLength);
    if (Root)
    {
        PULONG Slot = KiBootKeySlot(Keys, (ULONG_PTR)Root);
        if (!Slot)
            return STATUS_INVALID_HANDLE;
        Key = *Slot;
    }
    else
    {
        if (Path.Length < Prefix.Length || !RtlPrefixUnicodeString(&Prefix, &Path, TRUE))
            return STATUS_OBJECT_PATH_NOT_FOUND;
        Path.Buffer += Prefix.Length / sizeof(WCHAR);
        Path.Length -= Prefix.Length;
        if (Path.Length && *Path.Buffer != L'\\')
            return STATUS_OBJECT_PATH_NOT_FOUND;
        if (Path.Length)
        {
            ++Path.Buffer;
            Path.Length -= sizeof(WCHAR);
        }
    }

    while (Path.Length)
    {
        UNICODE_STRING Part = {0, 0, Path.Buffer};
        PCM_KEY_NODE Node;
        HCELL_INDEX Child;

        while (Path.Length && *Path.Buffer != L'\\')
        {
            Part.Length += sizeof(WCHAR);
            Path.Length -= sizeof(WCHAR);
            ++Path.Buffer;
        }
        if (!Part.Length)
            return STATUS_OBJECT_NAME_INVALID;
        Part.MaximumLength = Part.Length;
        if (Key == KiSystemHive.BaseBlock->RootCell && RtlEqualUnicodeString(&Part, &Current, TRUE))
        {
            Child = KiCurrentControlSet;
        }
        else
        {
            Node = (PCM_KEY_NODE)HvGetCell(&KiSystemHive, Key);
            if (!Node)
                return STATUS_REGISTRY_CORRUPT;
            Child = CmpFindSubKeyByName(&KiSystemHive, Node, &Part);
            HvReleaseCell(&KiSystemHive, Key);
        }
        if (Child == HCELL_NIL)
            return Path.Length ? STATUS_OBJECT_PATH_NOT_FOUND : STATUS_OBJECT_NAME_NOT_FOUND;
        Key = Child;
        if (Path.Length)
        {
            ++Path.Buffer;
            Path.Length -= sizeof(WCHAR);
        }
    }
    ASSERT(Key != HCELL_NIL);
    ASSERT(Key != 0);
    *Cell = Key;
    return STATUS_SUCCESS;
}

NTSTATUS
KiOpenBootKey(KI_BOOT_KEYS *Keys, PCONTEXT Frame)
{
    KI_BOOT_BUFFER Input = {0}, Output = {0};
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    HCELL_INDEX Cell;
    ULONG Index;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Keys != NULL);
    ASSERT(Frame != NULL);
    if ((ACCESS_MASK)Frame->A1 & ~KEY_READ || !(Frame->A1 & KEY_QUERY_VALUE))
        return STATUS_ACCESS_DENIED;
    Status = KiCaptureBootInput(Frame->A2, &Attributes, sizeof(Attributes));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Attributes.Length != sizeof(Attributes))
        return STATUS_INVALID_PARAMETER;
    if (Attributes.Attributes != OBJ_CASE_INSENSITIVE)
        return STATUS_NOT_SUPPORTED;
    Status = KiPinBootName((ULONG_PTR)Attributes.ObjectName, &Name, &Input);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = KiFindBootKey(Keys, Attributes.RootDirectory, Name, &Cell);
    KiReleaseBootBuffer(&Input);
    if (!NT_SUCCESS(Status))
        return Status;

    for (Index = 0; Index < RTL_NUMBER_OF(Keys->Cells); ++Index)
    {
        if (!Keys->Cells[Index])
        {
            HANDLE Handle = (HANDLE)(ULONG_PTR)((Index + 1) * (OBJ_HANDLE_TAGBITS + 1));

            Status = KiMapBootBuffer(Frame->A0, sizeof(Handle), &Output);
            if (!NT_SUCCESS(Status))
                return Status;
            Keys->Cells[Index] = Cell;
            ++Keys->Opened;
            ASSERT(KiBootKeySlot(Keys, (ULONG_PTR)Handle) == &Keys->Cells[Index]);
            RtlCopyMemory(Output.Mapping, (const VOID *)&Handle, sizeof(Handle));
            KiReleaseBootBuffer(&Output);
            return STATUS_SUCCESS;
        }
    }
    return STATUS_INSUFFICIENT_RESOURCES;
}

static NTSTATUS
KiFindBootValue(HCELL_INDEX Cell, PCUNICODE_STRING Name, ULONG Index, PHCELL_INDEX Found)
{
    PCM_KEY_NODE Node = (PCM_KEY_NODE)HvGetCell(&KiSystemHive, Cell);
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(Found != NULL);
    if (!Node)
        return STATUS_REGISTRY_CORRUPT;
    if (Name)
    {
        *Found = CmpFindValueByName(&KiSystemHive, Node, Name);
        if (*Found == HCELL_NIL)
            Status = STATUS_OBJECT_NAME_NOT_FOUND;
    }
    else if (Index >= Node->ValueList.Count)
    {
        Status = STATUS_NO_MORE_ENTRIES;
    }
    else
    {
        PHCELL_INDEX List = (PHCELL_INDEX)HvGetCell(&KiSystemHive, Node->ValueList.List);

        if (!List)
            Status = STATUS_REGISTRY_CORRUPT;
        else
        {
            if (Index >= (ULONG)HvGetCellSize(&KiSystemHive, List) / sizeof(*List))
                Status = STATUS_REGISTRY_CORRUPT;
            else
                *Found = List[Index];
            HvReleaseCell(&KiSystemHive, Node->ValueList.List);
        }
    }
    HvReleaseCell(&KiSystemHive, Cell);
    return Status;
}

static NTSTATUS
KiReturnBootValue(PCM_KEY_VALUE Value, PCONTEXT Frame)
{
    KEY_VALUE_INFORMATION_CLASS Class = (KEY_VALUE_INFORMATION_CLASS)Frame->A2;
    KI_BOOT_BUFFER Output = {0}, Result = {0};
    ULONG Required, Bytes, Length = (ULONG)Frame->A4;
    PVOID Destination;
    NTSTATUS Status;

    ASSERT(Value != NULL);
    ASSERT(Value->Signature == CM_KEY_VALUE_SIGNATURE);
    if ((Class == KeyValueFullInformationAlign64 || Class == KeyValuePartialInformationAlign64) && (Frame->A3 & 7))
        return STATUS_DATATYPE_MISALIGNMENT;
    if (Frame->A3 & (sizeof(ULONG) - 1))
        return STATUS_DATATYPE_MISALIGNMENT;
    Status = CmpPrepareValueInformation(Value, Class, NULL, 0, &Required, &Destination, &Bytes);
    if (Status != STATUS_BUFFER_TOO_SMALL)
        return Status;
    ASSERT(Required > 0);
    Length = min(Length, Required);
    Status = KiMapBootBuffer(Frame->A5, sizeof(Required), &Result);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Length)
        Status = KiMapBootBuffer(Frame->A3, Length, &Output);
    if (NT_SUCCESS(Status))
    {
        Status = CmpPrepareValueInformation(Value, Class, Output.Mapping, Length, &Required, &Destination, &Bytes);
        if (Bytes)
        {
            ULONG Available;
            PVOID Data = CmpValueToData(&KiSystemHive, Value, &Available);

            ASSERT(Destination != NULL);
            ASSERT(Bytes <= Length);
            ASSERT((ULONG_PTR)Destination - (ULONG_PTR)Output.Mapping <= Length - Bytes);
            if (!Data || Available < Bytes)
                Status = STATUS_REGISTRY_CORRUPT;
            else
                RtlCopyMemory(Destination, Data, Bytes);
        }
        RtlCopyMemory(Result.Mapping, &Required, sizeof(Required));
    }
    KiReleaseBootBuffer(&Output);
    KiReleaseBootBuffer(&Result);
    return Status;
}

NTSTATUS
KiQueryBootValue(KI_BOOT_KEYS *Keys, PCONTEXT Frame, BOOLEAN Enumerate)
{
    KI_BOOT_BUFFER Input = {0};
    PULONG Slot = KiBootKeySlot(Keys, Frame->A0);
    UNICODE_STRING Name;
    HCELL_INDEX Cell;
    PCM_KEY_VALUE Value;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(KiSystemHive.ReadOnly);
    ASSERT(!KiSystemHive.ReleaseCellRoutine);
    if (!Slot)
        return STATUS_INVALID_HANDLE;
    if (!Enumerate)
    {
        Status = KiPinBootName(Frame->A1, &Name, &Input);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    Status = KiFindBootValue(*Slot, Enumerate ? NULL : &Name, (ULONG)Frame->A1, &Cell);
    KiReleaseBootBuffer(&Input);
    if (!NT_SUCCESS(Status))
        return Status;
    Value = (PCM_KEY_VALUE)HvGetCell(&KiSystemHive, Cell);
    if (!Value)
        return STATUS_REGISTRY_CORRUPT;
    Status = KiReturnBootValue(Value, Frame);
    HvReleaseCell(&KiSystemHive, Cell);
    if (NT_SUCCESS(Status))
    {
        if (Enumerate)
            ++Keys->Enumerations;
        else
            ++Keys->Queries;
    }
    return Status;
}
