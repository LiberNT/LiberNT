/*
 * PROJECT:     LiberNT LoongArch64 HAL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Device interrupt routing, software interrupts and interprocessor requests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <ndk/halfuncs.h>
#include <libernt/hal/msi.h>
#include "halp.h"

#define LA_IOCSR_MISC_FUNCTION 0x420
#define LA_IOCSR_EXT_INT_ENABLE (1ULL << 48)
#define LA_IOCSR_EXT_IOI_NODE_TYPE 0x14A0
#define LA_IOCSR_EXT_IOI_MAP 0x14C0
#define LA_IOCSR_EXT_IOI_ENABLE 0x1600
#define LA_IOCSR_EXT_IOI_BOUNCE 0x1680
#define LA_IOCSR_EXT_IOI_CORE_STATUS 0x1800
#define LA_IOCSR_EXT_IOI_MAP_CORE 0x1C00
#define LA_EXT_IOI_GROUPS 8

#define LA_PCH_PIC_INT_MASK 0x020
#define LA_PCH_PIC_HTMSI_ENABLE 0x040
#define LA_PCH_PIC_INT_EDGE 0x060
#define LA_PCH_PIC_INT_CLEAR 0x080
#define LA_PCH_PIC_ROUTE_ENTRY 0x100
#define LA_PCH_PIC_HTMSI_VECTOR 0x200
#define LA_PCH_PIC_INT_POLARITY 0x3E0
#define LA_PCH_PIC_ID 0x004

static KSPIN_LOCK HalpLaInterruptLock;
static PUCHAR HalpLaPchPic;
static ULONG64 HalpLaEioEnabled;
static ULONG64 HalpLaEdgeInputs;
static ULONG64 HalpLaActiveLowInputs;
static ULONG HalpLaCpuLine;
static BOOLEAN HalpLaCpuLineEnabled;

static
VOID
HalpLaPchPicSetBit(_In_ ULONG Register, _In_ ULONG Input, _In_ BOOLEAN Set)
{
    PULONG Address = (PULONG)(HalpLaPchPic + Register + (Input / 32) * sizeof(ULONG));
    ULONG Value = READ_REGISTER_ULONG(Address);

    if (Set)
        Value |= 1UL << (Input % 32);
    else
        Value &= ~(1UL << (Input % 32));
    WRITE_REGISTER_ULONG(Address, Value);
}

BOOLEAN
HalpLaGsiValid(_In_ ULONG Gsi)
{
    return HalpLaPchPic && Gsi >= HalpLaPlatform.GsiBase &&
           Gsi - HalpLaPlatform.GsiBase < HalpLaPlatform.GsiCount && Gsi != 0;
}

VOID
HalpLaSetGsiPolarity(_In_ ULONG Gsi, _In_ BOOLEAN ActiveLow)
{
    ULONG64 Bit;

    if (!HalpLaGsiValid(Gsi))
        return;
    Bit = 1ULL << (Gsi - HalpLaPlatform.GsiBase);
    if (ActiveLow)
        InterlockedOr64((volatile LONG64 *)&HalpLaActiveLowInputs, (LONG64)Bit);
    else
        InterlockedAnd64((volatile LONG64 *)&HalpLaActiveLowInputs, (LONG64)~Bit);
}

BOOLEAN
HalpLaInitializeInterrupts(VOID)
{
    PHYSICAL_ADDRESS Physical;
    ULONG Group, Vector, Core, Node, Inputs;

    KeInitializeSpinLock(&HalpLaInterruptLock);
    if (!HalpLaPlatform.PchPicPresent)
        return FALSE;
    Physical.QuadPart = (LONGLONG)HalpLaPlatform.PchPicBase;
    HalpLaPchPic = MmMapIoSpace(Physical, HalpLaPlatform.PchPicSize, MmNonCached);
    if (!HalpLaPchPic)
        return FALSE;

    Inputs = ((READ_REGISTER_ULONG((PULONG)(HalpLaPchPic + LA_PCH_PIC_ID)) >> 16) & 0xFF) + 1;
    HalpLaPlatform.GsiCount = min(Inputs, LA_PCH_PIC_MAX_INPUTS);
    WRITE_REGISTER_ULONG((PULONG)(HalpLaPchPic + LA_PCH_PIC_INT_MASK), MAXULONG);
    WRITE_REGISTER_ULONG((PULONG)(HalpLaPchPic + LA_PCH_PIC_INT_MASK + 4), MAXULONG);
    WRITE_REGISTER_ULONG((PULONG)(HalpLaPchPic + LA_PCH_PIC_HTMSI_ENABLE), 0);
    WRITE_REGISTER_ULONG((PULONG)(HalpLaPchPic + LA_PCH_PIC_HTMSI_ENABLE + 4), 0);

    HalpLaCpuLine = (HalpLaPlatform.EioPresent && HalpLaPlatform.EioCascade >= 2 &&
                     HalpLaPlatform.EioCascade <= 5) ? HalpLaPlatform.EioCascade : 2;
    if (!NT_SUCCESS(HalGetProcessorIdByNtNumber(0, &Core)))
        Core = 0;
    Node = Core / 4;
    HalpLaIocsrWrite64(LA_IOCSR_MISC_FUNCTION,
                       HalpLaIocsrRead64(LA_IOCSR_MISC_FUNCTION) | LA_IOCSR_EXT_INT_ENABLE);
    HalpLaIocsrWrite64(LA_IOCSR_EXT_IOI_ENABLE, 0);
    HalpLaIocsrWrite64(LA_IOCSR_EXT_IOI_BOUNCE, 0);
    HalpLaIocsrWrite32(LA_IOCSR_EXT_IOI_NODE_TYPE, 1UL << Node);
    for (Group = 0; Group < LA_EXT_IOI_GROUPS; Group += 4)
        HalpLaIocsrWrite32(LA_IOCSR_EXT_IOI_MAP + Group, 0x01010101UL << (HalpLaCpuLine - 2));
    for (Vector = 0; Vector < HalpLaPlatform.GsiCount; Vector += 4)
        HalpLaIocsrWrite32(LA_IOCSR_EXT_IOI_MAP_CORE + Vector, 0x01010101UL << (Core % 4));
    HalpLaIocsrWrite64(LA_IOCSR_EXT_IOI_CORE_STATUS, MAXULONG64);
    return TRUE;
}

ULONG
NTAPI
HalpLaClaimInterrupt(VOID)
{
    ULONG64 Pending;
    ULONG Input;

    if (!HalpLaPchPic)
        return 0;
    Pending = HalpLaIocsrRead64(LA_IOCSR_EXT_IOI_CORE_STATUS) & HalpLaEioEnabled;
    if (!Pending)
        return 0;
    for (Input = 0; !(Pending & (1ULL << Input)); ++Input)
        ;
    HalpLaIocsrWrite64(LA_IOCSR_EXT_IOI_CORE_STATUS, 1ULL << Input);
    if (HalpLaEdgeInputs & (1ULL << Input))
        WRITE_REGISTER_ULONG((PULONG)(HalpLaPchPic + LA_PCH_PIC_INT_CLEAR + (Input / 32) * sizeof(ULONG)),
                             1UL << (Input % 32));
    return HalpLaPlatform.GsiBase + Input;
}

BOOLEAN
NTAPI
HalEnableSystemInterrupt(
    _In_ ULONG Vector,
    _In_ KIRQL Irql,
    _In_ KINTERRUPT_MODE InterruptMode)
{
    BOOLEAN Edge = (InterruptMode == Latched);
    KIRQL OldIrql;
    ULONG Input;

    UNREFERENCED_PARAMETER(Irql);
    if (!HalpLaGsiValid(Vector))
        return FALSE;
    Input = Vector - HalpLaPlatform.GsiBase;

    KeAcquireSpinLock(&HalpLaInterruptLock, &OldIrql);
    WRITE_REGISTER_UCHAR(HalpLaPchPic + LA_PCH_PIC_HTMSI_VECTOR + Input, (UCHAR)Input);
    WRITE_REGISTER_UCHAR(HalpLaPchPic + LA_PCH_PIC_ROUTE_ENTRY + Input, 1);
    HalpLaPchPicSetBit(LA_PCH_PIC_INT_EDGE, Input, Edge);
    HalpLaPchPicSetBit(LA_PCH_PIC_INT_POLARITY, Input, !Edge && (HalpLaActiveLowInputs & (1ULL << Input)));
    HalpLaPchPicSetBit(LA_PCH_PIC_HTMSI_ENABLE, Input, TRUE);
    if (Edge)
        HalpLaEdgeInputs |= 1ULL << Input;
    else
        HalpLaEdgeInputs &= ~(1ULL << Input);
    HalpLaEioEnabled |= 1ULL << Input;
    HalpLaIocsrWrite64(LA_IOCSR_EXT_IOI_ENABLE, HalpLaEioEnabled);
    HalpLaPchPicSetBit(LA_PCH_PIC_INT_MASK, Input, FALSE);
    if (!HalpLaCpuLineEnabled)
    {
        HalpLaCpuLineEnabled = TRUE;
        KiLaSetInterruptEnabled(1UL << HalpLaCpuLine, TRUE);
    }
    KeReleaseSpinLock(&HalpLaInterruptLock, OldIrql);
    return TRUE;
}

VOID
NTAPI
HalDisableSystemInterrupt(
    _In_ ULONG Vector,
    _In_ KIRQL Irql)
{
    KIRQL OldIrql;
    ULONG Input;

    UNREFERENCED_PARAMETER(Irql);
    if (!HalpLaGsiValid(Vector))
        return;
    Input = Vector - HalpLaPlatform.GsiBase;
    KeAcquireSpinLock(&HalpLaInterruptLock, &OldIrql);
    HalpLaPchPicSetBit(LA_PCH_PIC_INT_MASK, Input, TRUE);
    HalpLaEioEnabled &= ~(1ULL << Input);
    HalpLaIocsrWrite64(LA_IOCSR_EXT_IOI_ENABLE, HalpLaEioEnabled);
    KeReleaseSpinLock(&HalpLaInterruptLock, OldIrql);
}

BOOLEAN
NTAPI
HalBeginSystemInterrupt(
    _In_ KIRQL Irql,
    _In_ ULONG Vector,
    _Out_ PKIRQL OldIrql)
{
    UNREFERENCED_PARAMETER(Vector);
    if (Irql <= KeGetCurrentIrql())
        return FALSE;
    *OldIrql = KfRaiseIrql(Irql);
    return TRUE;
}

VOID
NTAPI
HalEndSystemInterrupt(
    _In_ KIRQL OldIrql,
    _In_ PKTRAP_FRAME TrapFrame)
{
    UNREFERENCED_PARAMETER(TrapFrame);
    KfLowerIrql(OldIrql);
}

ULONG
NTAPI
HalGetInterruptVector(
    _In_ INTERFACE_TYPE InterfaceType,
    _In_ ULONG BusNumber,
    _In_ ULONG BusInterruptLevel,
    _In_ ULONG BusInterruptVector,
    _Out_ PKIRQL Irql,
    _Out_ PKAFFINITY Affinity)
{
    UNREFERENCED_PARAMETER(BusNumber);
    UNREFERENCED_PARAMETER(BusInterruptLevel);
    if (!Irql || !Affinity)
        return 0;
    *Irql = 0;
    *Affinity = 0;
    if ((InterfaceType != Internal && InterfaceType != PCIBus && InterfaceType != Isa) ||
        !HalpLaGsiValid(BusInterruptVector))
        return 0;
    *Irql = LA_HAL_DEVICE_IRQL;
    *Affinity = 1;
    return BusInterruptVector;
}

VOID
FASTCALL
HalRequestSoftwareInterrupt(_In_ KIRQL Irql)
{
    KiLaRequestSoftwareInterrupt(Irql);
}

VOID
FASTCALL
HalClearSoftwareInterrupt(_In_ KIRQL Irql)
{
    KiLaClearSoftwareInterrupt(Irql);
}

NTSTATUS
NTAPI
HalpGetInterruptTargetInformation(_Out_ PHAL_INTERRUPT_TARGET_INFORMATION TargetInformation)
{
    return HalGetInterruptTargetInformation(TargetInformation);
}

NTSTATUS
NTAPI
HalGetMessageRoutingInfo(_Out_ PHAL_MESSAGE_ROUTING_INFO RoutingInfo)
{
    UNREFERENCED_PARAMETER(RoutingInfo);
    /* TODO: route PCI messages through the MSI controller */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
HalpGetMessageRoutingInfo(_Out_ PHAL_MESSAGE_ROUTING_INFO RoutingInfo)
{
    return HalGetMessageRoutingInfo(RoutingInfo);
}

KIRQL
NTAPI
HalConvertDeviceIdtToIrql(_In_ ULONG Vector)
{
    return HalpLaGsiValid(Vector) ? LA_HAL_DEVICE_IRQL : PASSIVE_LEVEL;
}
