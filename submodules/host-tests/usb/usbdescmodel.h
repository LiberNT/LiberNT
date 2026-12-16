/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A USB device whose configuration descriptor reports one total length, then another
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

static PCSTR Scenario;
static USHORT FirstTotal, SecondTotal;
static ULONG Reads;

/* Blocks remember their size, so a test can compare a descriptor's total length with what holds it */
typedef struct
{
    ULONG Size;
    ULONG Padding;
    UCHAR Data[];
} BLOCK;

static PVOID Allocate(ULONG Size)
{
    BLOCK *Block = calloc(1, sizeof(BLOCK) + Size);

    Block->Size = Size;
    return Block->Data;
}

static ULONG Allocated(const VOID *Data)
{
    return ((const BLOCK *)((const UCHAR *)Data - FIELD_OFFSET(BLOCK, Data)))->Size;
}

static VOID Release(PVOID Data)
{
    if (Data)
        free((PUCHAR)Data - FIELD_OFFSET(BLOCK, Data));
}

/* A device descriptor, or a configuration with one interface whose total length alternates between the two */
static ULONG Fill(UCHAR Type, PVOID Buffer, ULONG Length)
{
    UCHAR Device[64];
    ULONG Size;

    RtlZeroMemory(Device, sizeof(Device));
    if (Type == USB_DEVICE_DESCRIPTOR_TYPE)
    {
        Device[0] = 18;
        Device[1] = 1;
        Size = 18;
    }
    else
    {
        PUSB_CONFIGURATION_DESCRIPTOR Config = (PUSB_CONFIGURATION_DESCRIPTOR)Device;

        Config->bLength = 9;
        Config->bDescriptorType = 2;
        Config->bNumInterfaces = 1;
        Config->wTotalLength = (Reads++ % 2) ? SecondTotal : FirstTotal;
        Device[9] = 9;
        Device[10] = 4;
        Device[14] = 8;
        Size = 18;
    }
    if (Size > Length)
        Size = Length;
    RtlCopyMemory(Buffer, Device, Size);
    return Size;
}

/* The answer a GET_DESCRIPTOR URB gets */
static NTSTATUS AnswerUrb(PURB Urb)
{
    struct _URB_CONTROL_DESCRIPTOR_REQUEST *Request = &Urb->UrbControlDescriptorRequest;

    HOST_CHECK(Urb->UrbHeader.Function == URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE && Request->TransferBuffer != NULL);
    Request->TransferBufferLength = Fill(Request->DescriptorType, Request->TransferBuffer, Request->TransferBufferLength);
    Urb->UrbHeader.Status = USBD_STATUS_SUCCESS;
    return STATUS_SUCCESS;
}

static const struct { PCSTR Name; USHORT First, Second; BOOLEAN Good; } Cases[] =
{
    { "same total length", 18, 18, TRUE },
    { "second total length larger", 18, 0xFFFF, FALSE },
    { "second total length shorter than a header", 18, 4, FALSE },
    { "total length shorter than a header", 4, 4, FALSE },
};

static VOID Start(ULONG Case)
{
    Scenario = Cases[Case].Name;
    FirstTotal = Cases[Case].First;
    SecondTotal = Cases[Case].Second;
    Reads = 0;
}

/* A descriptor kept is held whole by its block and is at least a header */
static VOID CheckKept(NTSTATUS Status, PUSB_CONFIGURATION_DESCRIPTOR Config, BOOLEAN Good)
{
    if (Good)
        HOST_CHECK_MSG(NT_SUCCESS(Status) && Config != NULL, "%s: refused", Scenario);
    else
        HOST_CHECK_MSG(!NT_SUCCESS(Status), "%s: accepted", Scenario);
    if (NT_SUCCESS(Status) && Config != NULL)
        HOST_CHECK_MSG(Config->wTotalLength <= Allocated(Config) && Config->wTotalLength >= sizeof(USB_CONFIGURATION_DESCRIPTOR),
                       "%s: total length %u in %u bytes", Scenario, Config->wTotalLength, Allocated(Config));
}
