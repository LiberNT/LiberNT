/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tell firmware which platform services and PCI Express controls the bus supports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"

#define OSC_QUERY 1
#define OSC_PLATFORM_PR3 (1UL << 2)
#define OSC_PLATFORM_GED (1UL << 11)

static BOOLEAN
LbpCallOsc(AML_CONTEXT *Context, AML_NODE *Method, const GUID *Id, ULONG Count, PULONG Words)
{
    AML_VALUE Args[4] = {
        {.Kind = AmlBuffer, .Size = sizeof(*Id)},
        {.Kind = AmlInteger, .Number = 1},
        {.Kind = AmlInteger, .Number = Count},
        {.Kind = AmlBuffer, .Size = Count * sizeof(ULONG)}
    };
    AML_VALUE Reply;
    PUCHAR Data;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(LbpAmlOwned());
    ASSERT(Count == 2 || Count == 3);
    ASSERT(Method != NULL);
    Data = Context->Allocate(Context->Heap, sizeof(*Id) + Args[3].Size);
    if (!Data)
    {
        Context->Error = AmlNoMemory;
        Words[0] = 0;
        return FALSE;
    }
    Args[0].Bytes = Data;
    Args[3].Bytes = Data + sizeof(*Id);
    RtlCopyMemory(Args[0].Bytes, Id, sizeof(*Id));
    RtlCopyMemory(Args[3].Bytes, Words, Args[3].Size);
    Words[0] = 0;
    if (!AmlEvaluate(Context, Method, Args, RTL_NUMBER_OF(Args), &Reply) ||
        Reply.Kind != AmlBuffer || !Reply.Bytes || Reply.Size != Args[3].Size)
        return FALSE;
    RtlCopyMemory(Words, Reply.Bytes, Reply.Size);
    return !(Words[0] & (OSC_FIRMWARE_FAILURE | OSC_UNRECOGNIZED_UUID | OSC_UNRECOGNIZED_REVISION));
}

VOID
LbpPlatformOsc(AML_CONTEXT *Context)
{
    static const GUID Id = {0x0811b06e, 0x4a27, 0x44f9, {0x8d, 0x60, 0x3c, 0xbb, 0xc2, 0x2e, 0x7b, 0x48}};
    AML_NODE *Method = AmlChild(AmlChild(Context->Root, "_SB_"), "_OSC");
    ULONG Words[] = {0, OSC_PLATFORM_PR3 | OSC_PLATFORM_GED};

    /* TODO: Bit 0 needs the processor aggregator device. */
    /* TODO: Bit 4 needs ACPI platform error handling. */
    /* TODO: Bit 5 needs collaborative processor performance control. */
    /* TODO: Bit 6 needs revision 2 of _CPC. */
    /* TODO: Bit 9 needs fast thermal sampling through _TFP. */
    /* TODO: Bit 10 needs more than sixteen processor performance states. */
    /* TODO: Bit 12 needs CPPC highest performance change notifications. */
    /* TODO: Bit 14 needs flexible CPPC register address spaces. */
    /* TODO: Bit 15 needs GHES_ASSIST handling. */
    /* TODO: Bit 18 needs a native USB4 connection manager. */
    /* TODO: Bit 19 needs battery charge limiting. */
    /* TODO: Bit 21 needs the platform runtime mechanism. */
    if (Method && !LbpCallOsc(Context, Method, &Id, RTL_NUMBER_OF(Words), Words))
        DPRINT1("ACPI: platform _OSC failed, status 0x%lx, error %u\n", Words[0], Context->Error);
}

VOID
LbpPciOsc(AML_CONTEXT *Context, AML_NODE *Node, HAL_ACPI_PCI_OSC_INFO *Osc)
{
    static const GUID Id = {0x33db4d5b, 0x1ff7, 0x401c, {0x96, 0x57, 0x74, 0x41, 0xc0, 0x3d, 0xd7, 0x66}};
    AML_NODE *Method = AmlChild(Node, "_OSC");
    ULONG Words[3];

    ASSERT(LbpAmlOwned());
    RtlZeroMemory(Osc, sizeof(*Osc));
    if (!Method)
        return;

    Osc->Evaluated = TRUE;
    /* TODO: Support bit 3 needs configuration access to every segment. */
    /* TODO: Some firmware withholds hot plug until we manage ASPM and clock PM and can set support bits 1 and 2. */
    Osc->SupportSet = HAL_ACPI_OSC_SUPPORT_EXTENDED_CONFIG | HAL_ACPI_OSC_SUPPORT_MSI;
    /* TODO: Control bit 1 needs the standard hot plug controller. */
    /* TODO: Control bit 3 needs advanced error reporting. */
    /* TODO: Control bit 5 needs latency tolerance reporting. */
    /* TODO: Control bit 7 needs downstream port containment. */
    Osc->ControlRequest = HAL_ACPI_OSC_CONTROL_EXPRESS_CAP | HAL_ACPI_OSC_CONTROL_NATIVE_PME | HAL_ACPI_OSC_CONTROL_NATIVE_HOTPLUG;
    Words[0] = OSC_QUERY;
    Words[1] = Osc->SupportSet;
    Words[2] = Osc->ControlRequest;
    if (!LbpCallOsc(Context, Method, &Id, RTL_NUMBER_OF(Words), Words))
    {
        Osc->Failed = TRUE;
        Osc->StatusFlags = Words[0];
        return;
    }
    if ((Words[2] & Osc->ControlRequest) != Osc->ControlRequest)
        Osc->ControlRequest = 0;
    Words[0] = 0;
    Words[1] = Osc->SupportSet;
    Words[2] = Osc->ControlRequest;
    Osc->Failed = !LbpCallOsc(Context, Method, &Id, RTL_NUMBER_OF(Words), Words);
    Osc->StatusFlags = Words[0];
    if (!Osc->Failed && (Words[2] & Osc->ControlRequest) == Osc->ControlRequest)
        Osc->ControlGranted = Osc->ControlRequest;
    ASSERT(!(Osc->ControlGranted & ~Osc->ControlRequest));
    ASSERT(!Osc->Failed || !Osc->ControlGranted);
}
