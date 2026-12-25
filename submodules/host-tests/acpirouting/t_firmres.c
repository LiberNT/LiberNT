/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Firmware resource decoding, truncation and allocation failures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/bus/bus.h"
#include <hostrt.h>
#include "memio.h"
#include "bus_query.h"
#include "firmres.h"

static ULONG Live, Calls, FailAt, Hints;
static AML_NODE Node = {.Name = "FRES"};

PVOID NTAPI
ExAllocatePoolWithTag(POOL_TYPE Pool, SIZE_T Size, ULONG Tag)
{
    PVOID Block;

    if (++Calls == FailAt)
        return NULL;
    Block = malloc(Size);
    if (Block)
        ++Live;
    return Block;
}

VOID NTAPI
ExFreePoolWithTag(PVOID Memory, ULONG Tag)
{
    --Live;
    free(Memory);
}

NTSTATUS LbpOfferRanges(PBUS_DEVICE Device, PIO_RESOURCE_DESCRIPTOR Requests, PULONG Count) { HOST_CHECK(0); return STATUS_UNSUCCESSFUL; }
NTSTATUS LbpOfferMessages(PBUS_DEVICE Device, PIO_RESOURCE_REQUIREMENTS_LIST *Requests) { HOST_CHECK(0); return STATUS_UNSUCCESSFUL; }

VOID NTAPI
HalpSetAcpiInterruptShape(ULONG Gsi, UCHAR Polarity, UCHAR Trigger)
{
    HOST_CHECK(Gsi < 32);
    if (Gsi < 32)
        Hints |= 1u << Gsi;
    HOST_CHECK(Polarity == (Gsi == 5 || Gsi == 7 ? HAL_ACPI_POLARITY_HIGH : HAL_ACPI_POLARITY_LOW));
    HOST_CHECK(Trigger == (Gsi == 5 || Gsi == 7 ? HAL_ACPI_TRIGGER_EDGE : HAL_ACPI_TRIGGER_LEVEL));
}

static VOID
Release(PBUS_DEVICE Device)
{
    if (Device->FirmwareRequirements)
        ExFreePoolWithTag(Device->FirmwareRequirements, BUS_TAG);
    if (Device->Resources)
        ExFreePoolWithTag(Device->Resources, BUS_TAG);
    HOST_CHECK(!Live);
}

static NTSTATUS
Decode(PBUS_DEVICE Device, PUCHAR Data, ULONG Size, HAL_ACPI_PCI_ROOT_INFO *Root)
{
    AML_VALUE Template = {.Kind = AmlBuffer, .Size = Size, .Bytes = Data};

    RtlZeroMemory(Device, sizeof(*Device));
    Device->Node = &Node;
    Hints = Calls = 0;
    return LbpDecodeResources(&Template, Device, Root);
}

static ULONG
Count(PBUS_DEVICE Device)
{
    return Device->Resources ? Device->Resources->List->PartialResourceList.Count : 0;
}

static VOID
CheckPrefixes(VOID)
{
    static const struct
    {
        ULONG Size, Count;
        UCHAR Data[46];
    } Cases[] =
    {
        {3, 2, {0x22, 0xa0, 0}},
        {4, 1, {0x23, 0x20, 0, 1}},
        {3, 1, {0x2a, 0x20, 0x46}},
        {6, 1, {0x55, 0x34, 0x12, 6, 0, 2}},
        {8, 1, {0x47, 1, 0x60, 7, 0x60, 7, 8, 8}},
        {4, 1, {0x4b, 0x90, 2, 4}},
        {12, 1, {0x81, 9, 0, 0, 0, 0xd0, 0x1f, 0xd0, 0x10, 0, 0x20, 0}},
        {20, 1, {0x85, 17, 0, 1, 0, 0, 1, 0xcf, 0xff, 0x1f, 1, 0xcf, 1, 0, 0, 0, 0, 0x20, 0, 0}},
        {12, 1, {0x86, 9, 0, 0, 0, 0, 2, 0xcf, 0, 0x10, 0, 0}},
        {13, 2, {0x89, 10, 0, 0x0d, 2, 18, 0, 0, 0, 19, 0, 0, 0}},
        {16, 2, {0x88, 13, 0, 1, 13, 3, 0, 0, 0x10, 8, 0x17, 8, 0, 0, 8, 0}},
        {26, 2, {0x87, 23, 0, 0, 13, 6, 0, 0, 0, 0, 0, 0, 6, 0xcf, 0xff, 0xf, 6, 0xcf, 0, 0, 0, 0, 0, 0x10, 0, 0}},
        {46, 3, {0x8a, 43, 0, 0, 12, 3, [18] = 1, [22] = 0xff, 0xf, [26] = 1, [33] = 0x10, [39] = 0x10}}
    };
    BUS_DEVICE Device;
    ULONG I, N;

    for (I = 0; I < RTL_NUMBER_OF(Cases); ++I)
    {
        for (N = 0; N <= Cases[I].Size; ++N)
        {
            PUCHAR Data = malloc(4 + N);

            if (!Data)
            {
                HOST_CHECK(0);
                return;
            }
            RtlCopyMemory(Data, "\x4b\x80\x00\x01", 4);
            RtlCopyMemory(Data + 4, Cases[I].Data, N);
            HOST_CHECK(Decode(&Device, Data, N + 4, NULL) == STATUS_SUCCESS);
            free(Data);
            HOST_CHECK_MSG(Count(&Device) == 1 + (N == Cases[I].Size ? Cases[I].Count : 0), "tag %x size %u", Cases[I].Data[0], N);
            if (Count(&Device))
                HOST_CHECK(Device.Resources->List->PartialResourceList.PartialDescriptors[0].u.Port.Start.QuadPart == 0x80);
            Release(&Device);
        }
    }
}

static VOID
CheckMixed(VOID)
{
    UCHAR Data[] = {0x89, 10, 0, 0x0d, 2, 18, 0, 0, 0, 19, 0, 0, 0, 0x22, 0xa0, 0,
                    0x55, 0x34, 0x12, 6, 0, 2, 0x2a, 0x20, 0x46, 0x79, 0, 0x4b, 0x80, 0, 1};
    BUS_DEVICE Device;
    ULONG_PTR First = 0, Second = 0;
    ULONG Allocations;
    PIO_RESOURCE_REQUIREMENTS_LIST Requests;
    PIO_RESOURCE_DESCRIPTOR Items;

    HOST_CHECK(Decode(&Device, Data, sizeof(Data), NULL) == STATUS_SUCCESS);
    Allocations = Calls;
    HOST_CHECK(Count(&Device) == 6);
    HOST_CHECK(Hints == ((1u << 18) | (1u << 19) | (1u << 5) | (1u << 7)));
    HOST_CHECK(LbpQueryResources(&Device, TRUE, &First) == STATUS_SUCCESS && First);
    HOST_CHECK(LbpQueryResources(&Device, TRUE, &Second) == STATUS_SUCCESS && Second && First != Second);
    Requests = (PVOID)First;
    HOST_CHECK(Requests && Requests->List->Count == 6);
    if (Requests && Requests->List->Count == 6)
    {
        Items = Requests->List->Descriptors;
        HOST_CHECK(!Items[0].Option && Items[1].Option == IO_RESOURCE_ALTERNATIVE && !Items[2].Option && Items[3].Option == IO_RESOURCE_ALTERNATIVE);
        HOST_CHECK(Items[1].u.Interrupt.MinimumVector == 19 && Items[3].u.Interrupt.MinimumVector == 7);
        HOST_CHECK(Items[4].u.DmaV3.RequestLine == 0x1234 && Items[4].u.DmaV3.Channel == 6 && Items[4].u.DmaV3.TransferWidth == 2);
        HOST_CHECK(Items[5].Flags == 0x29 && Items[5].u.Dma.MinimumChannel == 5 && Items[5].u.Dma.MaximumChannel == 5);
        HOST_CHECK(Second && !memcmp(Requests, (PVOID)Second, Requests->ListSize));
    }
    if (First)
        ExFreePoolWithTag((PVOID)First, BUS_TAG);
    if (Second)
        ExFreePoolWithTag((PVOID)Second, BUS_TAG);
    Release(&Device);
    for (FailAt = 1; FailAt <= Allocations; ++FailAt)
    {
        HOST_CHECK(Decode(&Device, Data, sizeof(Data), NULL) == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK(!Device.Resources && !Hints);
        Release(&Device);
    }
    FailAt = 0;
}

static VOID
CheckBounds(VOID)
{
    UCHAR Invalid[] = {0x89, 6, 0, 0xd, 2, 18, 0, 0, 0, 0x86, 8, 0, 0, 0, 0, 0, 0, 1, 0, 0,
                       0x55, 1, 0, 0, 0, 6, 0x81, 1, 0, 1, 0x2a, 0, 0, 0x4b, 0x80, 0, 1, 0x79, 0};
    UCHAR Overflow[48] = {0x8a, 43, 0, 0, 12, 1, [14] = 0x00, 0xf0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                          [22] = 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, [31] = 0x10, [39] = 0x10, [46] = 0x79};
    UCHAR Windows[] = {0x88, 13, 0, 2, 12, 0, 0, 0, 0x80, 0, 0x8f, 0, 0, 0, 0x10, 0,
                       0x88, 13, 0, 1, 12, 3, 0, 0, 0x20, 8, 0x27, 8, 0, 0x10, 8, 0, 0x79, 0};
    HAL_ACPI_PCI_ROOT_INFO Root = {0};
    BUS_DEVICE Device;

    HOST_CHECK(Decode(&Device, Invalid, 0, NULL) == STATUS_SUCCESS && !Count(&Device));
    Release(&Device);
    HOST_CHECK(Decode(&Device, Invalid, sizeof(Invalid), NULL) == STATUS_SUCCESS && Count(&Device) == 1 && !Hints);
    Release(&Device);
    HOST_CHECK(Decode(&Device, Overflow, sizeof(Overflow), NULL) == STATUS_SUCCESS && !Count(&Device));
    Release(&Device);
    HOST_CHECK(Decode(&Device, Windows, sizeof(Windows), &Root) == STATUS_SUCCESS && Count(&Device) == 1);
    HOST_CHECK(Device.LastBus == 0x8f && Root.BusRangePresent && Root.BusStart == 0x80 && Root.BusEnd == 0x8f);
    HOST_CHECK(Root.IoWindow.Present && Root.IoWindow.Base == 0x820 && Root.IoWindow.Limit == 0x827 && Root.IoWindow.Translation == 0x1000);
    Release(&Device);
}

int
main(void)
{
    CheckPrefixes();
    CheckMixed();
    CheckBounds();
    return HOST_CHECK_DONE();
}
