/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Choosing the resources a device will be started with
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#include "../pnpio.h"
#include <libernt/hal/msi.h>
#include <libernt/drivers/cmreslist.h>
#define NDEBUG
#include <debug.h>
#include "pnporder.h"
#include "pnppci.h"

/* PRIVATE DATA ***************************************************************/

PVOID IopWindowOrders[2];
static ULONG IopNextOneCloseProcessor;

#define IOP_RAW_LINE_INTERRUPT_AFFINITY ((KAFFINITY)0xFFFFFFFF)

/* Raw message interrupts carry tokens counting down from CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN; slot i holds the HAL vector of token TOKEN - i, 0 when free */
#define IOP_MESSAGE_TOKEN_COUNT 256
static ULONG IopMessageTokenVector[IOP_MESSAGE_TOKEN_COUNT];
static KSPIN_LOCK IopMessageTokenLock;

/* PRIVATE FUNCTIONS **********************************************************/

static
KAFFINITY
IopActiveProcessorAffinity(
    _In_ ULONG Index)
{
    KAFFINITY Active = KeQueryActiveProcessors();
    ULONG Count = 0;
    ULONG Bit;

    for (Bit = 0; Bit < sizeof(KAFFINITY) * 8; Bit++)
    {
        if (Active & ((KAFFINITY)1 << Bit)) Count++;
    }

    if (Count == 0) return Active;

    Index %= Count;
    for (Bit = 0; Bit < sizeof(KAFFINITY) * 8; Bit++)
    {
        if ((Active & ((KAFFINITY)1 << Bit)) && Index-- == 0) return (KAFFINITY)1 << Bit;
    }

    return Active;
}

static
BOOLEAN
IopInterruptPolicyAffinity(
    _In_ PIO_RESOURCE_DESCRIPTOR Requirement,
    _In_ BOOLEAN Message,
    _In_ KAFFINITY Allowed,
    _Out_ PKAFFINITY Affinity)
{
    KAFFINITY Targeted;

    *Affinity = Allowed;
    if (!(Requirement->Flags & CM_RESOURCE_INTERRUPT_POLICY_INCLUDED)) return TRUE;

    Targeted = Requirement->u.Interrupt.TargetedProcessors;
    if (Requirement->u.Interrupt.AffinityPolicy > IrqPolicyAllProcessorsInMachineWhenSteered)
        return !Message && Targeted != 0 && !(Targeted & ~KeQueryActiveProcessors());

    if (Requirement->u.Interrupt.AffinityPolicy != IrqPolicySpecifiedProcessors || Targeted == 0)
        return TRUE;

    if (Targeted & ~KeQueryActiveProcessors()) return !Message;

    *Affinity = Targeted;
    return TRUE;
}

static
BOOLEAN
IopFindInterruptPolicy(
    _In_ PDEVICE_NODE DeviceNode,
    _Out_ PULONG Policy,
    _Out_ PKAFFINITY Override)
{
    PIO_RESOURCE_REQUIREMENTS_LIST Requirements = DeviceNode->ResourceRequirements;
    PIO_RESOURCE_DESCRIPTOR Descriptor;
    PIO_RESOURCE_LIST List;
    ULONG ListIndex;
    ULONG Index;

    *Policy = IrqPolicyMachineDefault;
    *Override = 0;

    if (Requirements == NULL) return FALSE;

    List = &Requirements->List[0];
    for (ListIndex = 0; ListIndex < Requirements->AlternativeLists; ListIndex++)
    {
        for (Index = 0; Index < List->Count; Index++)
        {
            Descriptor = &List->Descriptors[Index];
            if (Descriptor->Type != CmResourceTypeInterrupt ||
                !(Descriptor->Flags & CM_RESOURCE_INTERRUPT_POLICY_INCLUDED))
            {
                continue;
            }

            *Policy = Descriptor->u.Interrupt.AffinityPolicy;
            *Override = Descriptor->u.Interrupt.TargetedProcessors;
            return TRUE;
        }

        List = (PIO_RESOURCE_LIST)(List->Descriptors + List->Count);
    }

    return FALSE;
}

static
BOOLEAN
IopReadAffinityOverride(
    _In_ HANDLE PolicyKey,
    _Out_ PKAFFINITY Affinity)
{
    PKEY_VALUE_FULL_INFORMATION Info;
    ULONG64 Value = 0;
    BOOLEAN Valid = FALSE;
    PUCHAR Data;

    *Affinity = 0;

    if (!NT_SUCCESS(IopGetRegistryValue(PolicyKey, L"AssignmentSetOverride", &Info))) return FALSE;

    Data = (PUCHAR)Info + Info->DataOffset;
    if (Info->Type == REG_DWORD && Info->DataLength == sizeof(ULONG))
    {
        Value = *(PULONG)Data;
        Valid = TRUE;
    }
    else if (Info->Type == REG_QWORD && Info->DataLength == sizeof(ULONG64))
    {
        Value = *(PULONG64)Data;
        Valid = TRUE;
    }
    else if (Info->Type == REG_BINARY && Info->DataLength != 0 && Info->DataLength <= sizeof(KAFFINITY))
    {
        RtlCopyMemory(&Value, Data, Info->DataLength);
        Valid = TRUE;
    }

    ExFreePool(Info);

    if (Valid) *Affinity = (KAFFINITY)Value;
    return Valid;
}

/* Windows 11 marks every interrupt requirement as soon as the Affinity Policy key exists, even empty */
static
VOID
IopApplyInterruptAffinityPolicy(
    _In_ PDEVICE_NODE DeviceNode)
{
    UNICODE_STRING PolicyKeyName = RTL_CONSTANT_STRING(L"Interrupt Management\\Affinity Policy");
    PIO_RESOURCE_REQUIREMENTS_LIST Requirements = DeviceNode->ResourceRequirements;
    PKEY_VALUE_FULL_INFORMATION Info;
    PIO_RESOURCE_DESCRIPTOR Descriptor;
    HANDLE DeviceKey, PolicyKey;
    ULONG Policy = IrqPolicyMachineDefault;
    PIO_RESOURCE_LIST List;
    KAFFINITY Override;
    ULONG ListIndex;
    ULONG Index;
    NTSTATUS Status;

    PAGED_CODE();

    if (Requirements == NULL) return;

    Status = IoOpenDeviceRegistryKey(DeviceNode->PhysicalDeviceObject,
                                     PLUGPLAY_REGKEY_DEVICE,
                                     KEY_READ,
                                     &DeviceKey);
    if (!NT_SUCCESS(Status)) return;

    Status = IopOpenRegistryKeyEx(&PolicyKey, DeviceKey, &PolicyKeyName, KEY_READ);
    ZwClose(DeviceKey);
    if (!NT_SUCCESS(Status)) return;

    IopReadAffinityOverride(PolicyKey, &Override);

    Status = IopGetRegistryValue(PolicyKey, L"DevicePolicy", &Info);
    if (NT_SUCCESS(Status))
    {
        if (Info->Type == REG_DWORD && Info->DataLength == sizeof(ULONG))
            Policy = *(PULONG)((PUCHAR)Info + Info->DataOffset);
        ExFreePool(Info);
    }

    ZwClose(PolicyKey);

    List = &Requirements->List[0];
    for (ListIndex = 0; ListIndex < Requirements->AlternativeLists; ListIndex++)
    {
        for (Index = 0; Index < List->Count; Index++)
        {
            Descriptor = &List->Descriptors[Index];
            if (Descriptor->Type != CmResourceTypeInterrupt) continue;

            Descriptor->Flags |= CM_RESOURCE_INTERRUPT_POLICY_INCLUDED;
            Descriptor->u.Interrupt.AffinityPolicy = (IRQ_DEVICE_POLICY)Policy;
            Descriptor->u.Interrupt.TargetedProcessors = Override;
        }

        List = (PIO_RESOURCE_LIST)(List->Descriptors + List->Count);
    }
}

/* Whether a range of Length bytes at Start ends at or below Maximum, without wrapping around */
static
BOOLEAN
IopRangeFits(
    _In_ ULONGLONG Start,
    _In_ ULONGLONG Length,
    _In_ ULONGLONG Maximum)
{
    if (Length == 0) return (Start <= Maximum);
    if (Start > MAXULONGLONG - (Length - 1)) return FALSE;

    return (Start + (Length - 1) <= Maximum);
}

static
BOOLEAN
IopLastAlignedStart(
    _In_ ULONGLONG Minimum,
    _In_ ULONGLONG Alignment,
    _In_ ULONGLONG Length,
    _In_ ULONGLONG Maximum,
    _Out_ PULONGLONG Start)
{
    ULONGLONG Last;

    if (Alignment == 0) Alignment = 1;

    if (Length == 0)
    {
        if ((Minimum % Alignment) != 0 && Minimum > MAXULONGLONG - (Alignment - Minimum % Alignment)) return FALSE;
        Last = (Minimum % Alignment) ? Minimum + (Alignment - Minimum % Alignment) : Minimum;
        if (Last > Maximum) return FALSE;
        *Start = Last;
        return TRUE;
    }

    if (Maximum < Length - 1) return FALSE;
    Last = Maximum - (Length - 1);
    Last -= Last % Alignment;
    if (Last < Minimum || !IopRangeFits(Last, Length, Maximum)) return FALSE;

    *Start = Last;
    return TRUE;
}

static
BOOLEAN
IopPreviousAlignedStart(
    _In_ ULONGLONG Minimum,
    _In_ ULONGLONG Alignment,
    _Inout_ PULONGLONG Start)
{
    if (Alignment == 0) Alignment = 1;
    if (*Start < Alignment || *Start - Alignment < Minimum) return FALSE;

    *Start -= Alignment;
    ASSERT((*Start % Alignment) == 0);
    return TRUE;
}

/*
 * Whether a requirement has exactly one legal placement.  A single resource
 * descriptor is not enough: a memory or port descriptor with a range larger
 * than its length and alignment can offer several aligned placements, and
 * must still be moved when it conflicts with another boot setting.
 */
static
BOOLEAN
IopRequirementHasSinglePlacement(
    _In_ PIO_RESOURCE_DESCRIPTOR Requirement)
{
    ULONGLONG Alignment;
    ULONGLONG Minimum;
    ULONGLONG Maximum;
    ULONGLONG Length;
    ULONGLONG Start;
    ULONGLONG Previous;

    switch (Requirement->Type)
    {
        case CmResourceTypePort:
            Minimum = (ULONGLONG)Requirement->u.Port.MinimumAddress.QuadPart;
            Maximum = (ULONGLONG)Requirement->u.Port.MaximumAddress.QuadPart;
            Length = Requirement->u.Port.Length;
            Alignment = Requirement->u.Port.Alignment;
            break;

        case CmResourceTypeMemory:
            Minimum = (ULONGLONG)Requirement->u.Memory.MinimumAddress.QuadPart;
            Maximum = min((ULONGLONG)Requirement->u.Memory.MaximumAddress.QuadPart,
                          MmGetPhysicalAddressLimit() - 1);
            Length = Requirement->u.Memory.Length;
            Alignment = Requirement->u.Memory.Alignment;
            break;

        case CmResourceTypeMemoryLarge:
            Length = RtlIoDecodeMemIoResource(Requirement,
                                              &Alignment,
                                              &Minimum,
                                              &Maximum);
            if (Length == 0) return TRUE;
            Maximum = min(Maximum, MmGetPhysicalAddressLimit() - 1);
            break;

        case CmResourceTypeInterrupt:
            return ((ULONGLONG)Requirement->u.Interrupt.MinimumVector + 1 >
                    (ULONGLONG)Requirement->u.Interrupt.MaximumVector);

        case CmResourceTypeDma:
            if (Requirement->Flags & CM_RESOURCE_DMA_V3) return TRUE;
            return ((ULONGLONG)Requirement->u.Dma.MinimumChannel + 1 >
                    (ULONGLONG)Requirement->u.Dma.MaximumChannel);

        case CmResourceTypeBusNumber:
            return ((ULONGLONG)Requirement->u.BusNumber.MinBusNumber +
                        Requirement->u.BusNumber.Length >
                    (ULONGLONG)Requirement->u.BusNumber.MaxBusNumber);

        default:
            return TRUE;
    }

    if (!IopLastAlignedStart(Minimum, Alignment, Length, Maximum, &Start))
        return FALSE;

    Previous = Start;
    return !IopPreviousAlignedStart(Minimum, Alignment, &Previous);
}

static
NTSTATUS
IopDescribeFromRequirement(
    _In_ PIO_RESOURCE_DESCRIPTOR Requirement,
    _In_ ULONGLONG Highest,
    _Out_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor)
{
    ULONGLONG Alignment = 0;
    ULONGLONG Maximum = 0;
    ULONGLONG Minimum = 0;
    ULONGLONG Start;
    ULONGLONG Length;

    RtlZeroMemory(Descriptor, sizeof(*Descriptor));

    Descriptor->Type = Requirement->Type;
    Descriptor->ShareDisposition = Requirement->ShareDisposition;
    Descriptor->Flags = Requirement->Flags;

    switch (Requirement->Type)
    {
        case CmResourceTypePort:
            if (!IopLastAlignedStart((ULONGLONG)Requirement->u.Port.MinimumAddress.QuadPart,
                                     Requirement->u.Port.Alignment,
                                     Requirement->u.Port.Length,
                                     (ULONGLONG)Requirement->u.Port.MaximumAddress.QuadPart,
                                     &Start))
            {
                return STATUS_CONFLICTING_ADDRESSES;
            }
            Descriptor->u.Port.Start.QuadPart = (LONGLONG)Start;
            Descriptor->u.Port.Length = Requirement->u.Port.Length;
            break;

        case CmResourceTypeMemory:
            Maximum = min((ULONGLONG)Requirement->u.Memory.MaximumAddress.QuadPart, Highest);
            if (!IopLastAlignedStart((ULONGLONG)Requirement->u.Memory.MinimumAddress.QuadPart,
                                     Requirement->u.Memory.Alignment,
                                     Requirement->u.Memory.Length,
                                     Maximum,
                                     &Start))
            {
                return STATUS_CONFLICTING_ADDRESSES;
            }
            Descriptor->u.Memory.Start.QuadPart = (LONGLONG)Start;
            Descriptor->u.Memory.Length = Requirement->u.Memory.Length;
            break;

        /* A window of 4 GB or more keeps its scaled length */
        case CmResourceTypeMemoryLarge:
            Length = RtlIoDecodeMemIoResource(Requirement, &Alignment, &Minimum, &Maximum);
            if (Length == 0)
            {
                Descriptor->Type = CmResourceTypeMemory;
                Descriptor->Flags &= ~CM_RESOURCE_MEMORY_LARGE;
                Descriptor->u.Memory.Start.QuadPart = Requirement->u.Memory.MinimumAddress.QuadPart;
                break;
            }
            Maximum = min(Maximum, Highest);
            if (!IopLastAlignedStart(Minimum, Alignment, Length, Maximum, &Start)) return STATUS_CONFLICTING_ADDRESSES;
            if (!NT_SUCCESS(RtlCmEncodeMemIoResource(Descriptor, CmResourceTypeMemoryLarge, Length, Start)))
                return STATUS_INVALID_PARAMETER;
            break;

        case CmResourceTypeInterrupt:
            Descriptor->u.Interrupt.Level = Requirement->u.Interrupt.MinimumVector;
            Descriptor->u.Interrupt.Vector =
                Requirement->u.Interrupt.MinimumVector;
            Descriptor->u.Interrupt.Affinity =
                Requirement->u.Interrupt.TargetedProcessors;
            break;

        case CmResourceTypeDma:
            /* A version 3 requirement names the one channel and request line the firmware routed */
            if (Requirement->Flags & CM_RESOURCE_DMA_V3)
            {
                Descriptor->u.DmaV3.Channel = Requirement->u.DmaV3.Channel;
                Descriptor->u.DmaV3.RequestLine = Requirement->u.DmaV3.RequestLine;
                Descriptor->u.DmaV3.TransferWidth = (UCHAR)Requirement->u.DmaV3.TransferWidth;
                break;
            }

            Descriptor->u.Dma.Channel = Requirement->u.Dma.MinimumChannel;
            Descriptor->u.Dma.Port = 0;
            break;

        case CmResourceTypeBusNumber:
            Descriptor->u.BusNumber.Start =
                Requirement->u.BusNumber.MinBusNumber;
            Descriptor->u.BusNumber.Length = Requirement->u.BusNumber.Length;
            break;

        case CmResourceTypeDevicePrivate:
            RtlCopyMemory(Descriptor->u.DevicePrivate.Data,
                          Requirement->u.DevicePrivate.Data,
                          sizeof(Descriptor->u.DevicePrivate.Data));
            break;

        case CmResourceTypeConnection:
            Descriptor->u.Connection.Class = Requirement->u.Connection.Class;
            Descriptor->u.Connection.Type = Requirement->u.Connection.Type;
            Descriptor->u.Connection.IdLowPart = Requirement->u.Connection.IdLowPart;
            Descriptor->u.Connection.IdHighPart = Requirement->u.Connection.IdHighPart;
            break;

        default:
            break;
    }

    return STATUS_SUCCESS;
}

static
BOOLEAN
IopAdvanceCandidate(
    _In_ PIO_RESOURCE_DESCRIPTOR Requirement,
    _Inout_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor)
{
    ULONGLONG Alignment;
    ULONGLONG Minimum;
    ULONGLONG Maximum;
    ULONGLONG Length;
    ULONGLONG Next;

    switch (Requirement->Type)
    {
        case CmResourceTypeMemoryLarge:
            Length = RtlIoDecodeMemIoResource(Requirement, &Alignment, &Minimum, &Maximum);
            Next = (ULONGLONG)Descriptor->u.Memory.Start.QuadPart;
            if (Length == 0 || !IopPreviousAlignedStart(Minimum, Alignment, &Next)) return FALSE;

            Descriptor->u.Memory.Start.QuadPart = (LONGLONG)Next;
            return TRUE;

        case CmResourceTypePort:
            Next = (ULONGLONG)Descriptor->u.Port.Start.QuadPart;
            if (!IopPreviousAlignedStart((ULONGLONG)Requirement->u.Port.MinimumAddress.QuadPart,
                                         Requirement->u.Port.Alignment,
                                         &Next))
            {
                return FALSE;
            }

            Descriptor->u.Port.Start.QuadPart = (LONGLONG)Next;
            return TRUE;

        case CmResourceTypeMemory:
            Next = (ULONGLONG)Descriptor->u.Memory.Start.QuadPart;
            if (!IopPreviousAlignedStart((ULONGLONG)Requirement->u.Memory.MinimumAddress.QuadPart,
                                         Requirement->u.Memory.Alignment,
                                         &Next))
            {
                return FALSE;
            }

            Descriptor->u.Memory.Start.QuadPart = (LONGLONG)Next;
            return TRUE;

        case CmResourceTypeInterrupt:
            if (Descriptor->u.Interrupt.Vector >=
                Requirement->u.Interrupt.MaximumVector)
            {
                return FALSE;
            }

            Descriptor->u.Interrupt.Vector++;
            Descriptor->u.Interrupt.Level =
                Descriptor->u.Interrupt.Vector;
            return TRUE;

        case CmResourceTypeDma:
            if ((Requirement->Flags & CM_RESOURCE_DMA_V3) ||
                Descriptor->u.Dma.Channel >= Requirement->u.Dma.MaximumChannel)
            {
                return FALSE;
            }

            Descriptor->u.Dma.Channel++;
            return TRUE;

        case CmResourceTypeBusNumber:
            if (Descriptor->u.BusNumber.Start +
                    Descriptor->u.BusNumber.Length >
                Requirement->u.BusNumber.MaxBusNumber)
            {
                return FALSE;
            }

            Descriptor->u.BusNumber.Start++;
            return TRUE;

        default:
            return FALSE;
    }
}

static
BOOLEAN
IopMessageTokenSlot(
    _In_ ULONG Token,
    _Out_ PULONG Slot)
{
    if (Token > CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN ||
        CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN - Token >= IOP_MESSAGE_TOKEN_COUNT)
    {
        return FALSE;
    }

    *Slot = CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN - Token;
    return TRUE;
}

static
VOID
IopReleaseHalMessageVectors(
    _In_ ULONG Vector,
    _In_ ULONG MessageCount)
{
    HAL_MESSAGE_ROUTING_INFO RoutingInfo;
    ULONG Message;

    for (Message = 0; Message < MessageCount; Message++)
    {
        RtlZeroMemory(&RoutingInfo, sizeof(RoutingInfo));
        RoutingInfo.Version = HAL_MESSAGE_ROUTING_INFO_VERSION;
        RoutingInfo.Flags = HAL_MSI_ROUTING_RELEASE_VECTOR;
        RoutingInfo.MessageCount = 1;
        RoutingInfo.Vector = Vector + Message;
        HalpGetMessageRoutingInfo(&RoutingInfo);
    }
}

/* The highest free token, one for the whole vector block that starts at Vector */
static
BOOLEAN
IopClaimMessageTokens(
    _In_ ULONG MessageCount,
    _In_ ULONG Vector,
    _Out_ PULONG Token)
{
    ULONG Slot;
    KIRQL OldIrql;

    ASSERT(MessageCount != 0);
    ASSERT(Vector != 0 &&
           Vector <= CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN - IOP_MESSAGE_TOKEN_COUNT &&
           MessageCount - 1 <= (CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN - IOP_MESSAGE_TOKEN_COUNT) - Vector);

    KeAcquireSpinLock(&IopMessageTokenLock, &OldIrql);
    for (Slot = 0; Slot < IOP_MESSAGE_TOKEN_COUNT; Slot++)
    {
        if (IopMessageTokenVector[Slot] != 0) continue;

        IopMessageTokenVector[Slot] = Vector;
        KeReleaseSpinLock(&IopMessageTokenLock, OldIrql);

        *Token = CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN - Slot;
        return TRUE;
    }
    KeReleaseSpinLock(&IopMessageTokenLock, OldIrql);

    return FALSE;
}

/* The HAL vector a raw message token stands for, 0 for a value that is no token in use */
static
ULONG
IopMessageTokenToVector(
    _In_ ULONG Token)
{
    ULONG Vector;
    ULONG Slot;
    KIRQL OldIrql;

    if (!IopMessageTokenSlot(Token, &Slot)) return 0;

    KeAcquireSpinLock(&IopMessageTokenLock, &OldIrql);
    Vector = IopMessageTokenVector[Slot];
    KeReleaseSpinLock(&IopMessageTokenLock, OldIrql);

    return Vector;
}

static
VOID
IopFreeMessageTokens(
    _In_ ULONG Token)
{
    ULONG Slot;
    KIRQL OldIrql;

    if (!IopMessageTokenSlot(Token, &Slot)) return;

    KeAcquireSpinLock(&IopMessageTokenLock, &OldIrql);
    ASSERT(IopMessageTokenVector[Slot] != 0);
    IopMessageTokenVector[Slot] = 0;
    KeReleaseSpinLock(&IopMessageTokenLock, OldIrql);
}

static
NTSTATUS
IopAllocateMessageBlock(
    _In_ PIO_RESOURCE_DESCRIPTOR Requirement,
    _In_ ULONG MessageCount,
    _Out_ PHAL_MESSAGE_ROUTING_INFO RoutingInfo,
    _Out_ PULONG Token)
{
    NTSTATUS Status;

    ASSERT(MessageCount != 0);

    RtlZeroMemory(RoutingInfo, sizeof(*RoutingInfo));
    RoutingInfo->Version = HAL_MESSAGE_ROUTING_INFO_VERSION;
    RoutingInfo->Flags = HAL_MSI_ROUTING_ALLOCATE_VECTOR;
    RoutingInfo->MessageCount = MessageCount;
    RoutingInfo->TargetProcessors = Requirement->u.Interrupt.TargetedProcessors;

    /* TODO: the i386 HAL does not export the message router yet */
    Status = HalpGetMessageRoutingInfo(RoutingInfo);
    if (!NT_SUCCESS(Status)) return Status;

    if (!IopClaimMessageTokens(MessageCount, RoutingInfo->Vector, Token))
    {
        IopReleaseHalMessageVectors(RoutingInfo->Vector, MessageCount);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    return STATUS_SUCCESS;
}

/* A message interrupt is a block of vectors the HAL hands out; the requirement's
 * range below the message token gives the number of messages; a block the free vectors cannot hold becomes one
 * message, and a block larger than any the HAL can give fails this choice */
static
NTSTATUS
IopAllocateMessageInterrupt(
    _In_ PIO_RESOURCE_DESCRIPTOR Requirement,
    _Out_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor)
{
    HAL_MESSAGE_ROUTING_INFO RoutingInfo;
    KAFFINITY PolicyAffinity;
    ULONG MessageCount = 1;
    NTSTATUS Status;
    ULONG Token;

    if (!IopInterruptPolicyAffinity(Requirement, TRUE, 0, &PolicyAffinity))
        return STATUS_CONFLICTING_ADDRESSES;

    if (Requirement->u.Interrupt.MaximumVector == CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN &&
        Requirement->u.Interrupt.MinimumVector <= CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN)
    {
        MessageCount = CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN -
                       Requirement->u.Interrupt.MinimumVector + 1;
    }

    Status = IopAllocateMessageBlock(Requirement, MessageCount, &RoutingInfo, &Token);
    if (Status == STATUS_INSUFFICIENT_RESOURCES && MessageCount > 1)
    {
        MessageCount = 1;
        Status = IopAllocateMessageBlock(Requirement, MessageCount, &RoutingInfo, &Token);
    }
    if (!NT_SUCCESS(Status)) return Status;
    ASSERT(RoutingInfo.MessageCount == MessageCount);
    ASSERT(IopMessageTokenToVector(Token) == RoutingInfo.Vector);

    RtlZeroMemory(Descriptor, sizeof(*Descriptor));
    Descriptor->Type = CmResourceTypeInterrupt;
    Descriptor->ShareDisposition = Requirement->ShareDisposition;
    Descriptor->Flags = Requirement->Flags;
    Descriptor->u.MessageInterrupt.Raw.MessageCount = (USHORT)MessageCount;
    Descriptor->u.MessageInterrupt.Raw.Vector = Token;
    Descriptor->u.MessageInterrupt.Raw.Affinity = RoutingInfo.TargetProcessors;

    return STATUS_SUCCESS;
}

/* The setting the firmware left a device with comes before any the search would pick, when the requirement allows it and nobody holds it */
static
BOOLEAN
IopPickBootSetting(
    _In_ PIO_RESOURCE_DESCRIPTOR Requirement,
    _In_ PDEVICE_NODE DeviceNode,
    _In_opt_ PVOID Claimant,
    _In_opt_ PCM_FULL_RESOURCE_DESCRIPTOR Chosen,
    _In_ ULONG ChosenCount,
    _In_ BOOLEAN AllowBootConflict,
    _Inout_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor)
{
    PCM_RESOURCE_LIST Boot = DeviceNode->BootResources;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Partial;
    CM_PARTIAL_RESOURCE_DESCRIPTOR Candidate;
    PCM_FULL_RESOURCE_DESCRIPTOR Full;
    ULONGLONG Alignment = 0;
    ULONGLONG Minimum = 0;
    ULONGLONG Maximum = 0;
    ULONGLONG Length;
    ULONGLONG Start;
    ULONG ListIndex;
    ULONG Index;

    PAGED_CODE();
    ASSERT(Descriptor->Type == Requirement->Type);

    /* TODO: a boot DMA channel, bus number or interrupt outside PCI is not tried before the search */
    if (Boot == NULL)
        return FALSE;

    Length = RtlIoDecodeMemIoResource(Requirement, &Alignment, &Minimum, &Maximum);
    if (Length == 0)
        return FALSE;
    if (Alignment == 0)
        Alignment = 1;

    Full = &Boot->List[0];
    for (ListIndex = 0; ListIndex < Boot->Count; ListIndex++)
    {
        Partial = &Full->PartialResourceList.PartialDescriptors[0];
        for (Index = 0; Index < Full->PartialResourceList.Count; Index++)
        {
            if (Partial->Type == Requirement->Type &&
                RtlCmDecodeMemIoResource(Partial, &Start) == Length &&
                Start >= Minimum &&
                (Start % Alignment) == 0 &&
                IopRangeFits(Start, Length, Maximum))
            {
                Candidate = *Descriptor;
                Candidate.u.Generic.Start.QuadPart = (LONGLONG)Start;

                if (!IopResDbCheckBootDescriptor(&Candidate, DeviceNode, Claimant, AllowBootConflict) &&
                    !IopResDbConflictsWithChosen(&Candidate, DeviceNode, Chosen, ChosenCount))
                {
                    *Descriptor = Candidate;
                    return TRUE;
                }
            }

            Partial = CmiGetNextPartialDescriptor(Partial);
        }

        Full = CmiGetNextResourceDescriptor(Full);
    }

    return FALSE;
}

/* The wiring of a PCI pin decides its line, which its boot resources name; FALSE when they name none the request allows */
static
BOOLEAN
IopWiredLine(
    _In_ const IO_RESOURCE_DESCRIPTOR *Request,
    _In_ PDEVICE_NODE DeviceNode,
    _Out_ PIO_RESOURCE_DESCRIPTOR Line)
{
    PCM_RESOURCE_LIST Boot = DeviceNode->BootResources;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Partial;
    PCM_FULL_RESOURCE_DESCRIPTOR Full;

    PAGED_CODE();
    ASSERT(Request->Type == CmResourceTypeInterrupt);
    ASSERT(!(Request->Flags & CM_RESOURCE_INTERRUPT_MESSAGE));

    if (Boot == NULL)
        return FALSE;

    Full = &Boot->List[0];
    for (ULONG I = 0; I < Boot->Count; I++)
    {
        Partial = &Full->PartialResourceList.PartialDescriptors[0];
        for (ULONG J = 0; J < Full->PartialResourceList.Count; J++)
        {
            if (Partial->Type == CmResourceTypeInterrupt && !(Partial->Flags & CM_RESOURCE_INTERRUPT_MESSAGE) &&
                Partial->u.Interrupt.Vector >= Request->u.Interrupt.MinimumVector &&
                Partial->u.Interrupt.Vector <= Request->u.Interrupt.MaximumVector)
            {
                *Line = *Request;
                Line->u.Interrupt.MinimumVector = Partial->u.Interrupt.Vector;
                Line->u.Interrupt.MaximumVector = Partial->u.Interrupt.Vector;
                ASSERT(IopRequirementHasSinglePlacement(Line));
                return TRUE;
            }
            Partial = CmiGetNextPartialDescriptor(Partial);
        }
        Full = CmiGetNextResourceDescriptor(Full);
    }

    return FALSE;
}

static
VOID
IopReportNoSetting(
    _In_ PIO_RESOURCE_DESCRIPTOR Requirement,
    _In_opt_ PDEVICE_NODE DeviceNode)
{
    DPRINT1("PnP: no free setting for a type %u requirement of %wZ\n",
            Requirement->Type,
            DeviceNode != NULL ? &DeviceNode->InstancePath : NULL);
    if (Requirement->Type == CmResourceTypeMemory || Requirement->Type == CmResourceTypeMemoryLarge)
    {
        ULONGLONG Alignment, Minimum, Maximum;
        ULONGLONG Length = RtlIoDecodeMemIoResource(Requirement, &Alignment, &Minimum, &Maximum);

        DPRINT1("PnP: rejected memory requirement min=0x%I64x max=0x%I64x length=0x%I64x alignment=0x%I64x flags=0x%x boot=%p\n",
                Minimum, Maximum, Length, Alignment, Requirement->Flags, DeviceNode != NULL ? DeviceNode->BootResources : NULL);
    }
}

/* A bridge window the processor cannot address holds no device on this system */
static
BOOLEAN
IopWindowBeyondReach(
    _In_ PIO_RESOURCE_DESCRIPTOR Requirement)
{
    ULONGLONG Alignment, Minimum, Maximum;

    switch (Requirement->Type)
    {
        case CmResourceTypeMemory:
            Minimum = (ULONGLONG)Requirement->u.Memory.MinimumAddress.QuadPart;
            break;

        case CmResourceTypeMemoryLarge:
            if (RtlIoDecodeMemIoResource(Requirement, &Alignment, &Minimum, &Maximum) == 0)
                return FALSE;
            break;

        default:
            return FALSE;
    }

    return (BOOLEAN)((Requirement->Flags & CM_RESOURCE_MEMORY_WINDOW_DECODE) &&
                     (Minimum >= MmGetPhysicalAddressLimit()));
}

static
BOOLEAN
IopChoicesBeyondReach(
    _In_ PIO_RESOURCE_LIST List,
    _In_ ULONG First,
    _In_ ULONG End)
{
    ULONG Index;

    for (Index = First; Index < End; Index++)
    {
        if (!IopWindowBeyondReach(&List->Descriptors[Index]))
            return FALSE;
    }

    return TRUE;
}

/* Walks down from the setting the descriptor holds to the first one nobody holds */
static
BOOLEAN
IopSearchDownward(
    _In_ PIO_RESOURCE_DESCRIPTOR Requirement,
    _In_opt_ PDEVICE_NODE DeviceNode,
    _In_opt_ PVOID Claimant,
    _In_opt_ PCM_FULL_RESOURCE_DESCRIPTOR Chosen,
    _In_ ULONG ChosenCount,
    _Inout_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor)
{
    ULONG Attempts;

    for (Attempts = 0; Attempts < 0x10000; Attempts++)
    {
        if (!IopResDbCheckDescriptor(Descriptor, DeviceNode, Claimant, NULL) &&
            !IopResDbConflictsWithChosen(Descriptor, DeviceNode, Chosen, ChosenCount))
        {
            return TRUE;
        }

        if (!IopAdvanceCandidate(Requirement, Descriptor)) break;
    }

    return FALSE;
}

/* The first and last address a window forwards; FALSE for an empty one */
static
BOOLEAN
IopWindowBounds(
    _In_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Window,
    _Out_ PULONGLONG First,
    _Out_ PULONGLONG Last)
{
    ULONGLONG Length;

    if (Window->Type == CmResourceTypePort)
    {
        *First = (ULONGLONG)Window->u.Port.Start.QuadPart;
        Length = Window->u.Port.Length;
    }
    else
    {
        Length = RtlCmDecodeMemIoResource(Window, First);
    }

    if (Length == 0)
        return FALSE;

    *Last = (Length - 1 > MAXULONGLONG - *First) ? MAXULONGLONG : *First + (Length - 1);
    return TRUE;
}

/*
 * A device below a bridge or a root bus can only be reached through the
 * windows that bus forwards, so the search stays inside them. A range that is
 * not prefetchable never goes in a prefetchable window; a prefetchable one
 * tries the prefetchable windows first.
 */
static
NTSTATUS
IopSearchWindowRange(
    _In_ PIO_RESOURCE_DESCRIPTOR Requirement,
    _In_ PDEVICE_NODE DeviceNode,
    _In_opt_ PVOID Claimant,
    _In_opt_ PCM_FULL_RESOURCE_DESCRIPTOR Chosen,
    _In_ ULONG ChosenCount,
    _In_reads_(WindowCount) PCM_PARTIAL_RESOURCE_DESCRIPTOR Windows,
    _In_ ULONG WindowCount,
    _In_ BOOLEAN Highest,
    _Out_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor)
{
    BOOLEAN Prefetchable, Found = FALSE;
    ULONGLONG Minimum;
    ULONGLONG Maximum;
    ULONG Pass;
    ULONG Index;

    ASSERT(Requirement->Type == CmResourceTypeMemory ||
           Requirement->Type == CmResourceTypeMemoryLarge ||
           Requirement->Type == CmResourceTypePort);
    ASSERT(WindowCount == 0 || Windows != NULL);

    Prefetchable = (BOOLEAN)(Requirement->Type != CmResourceTypePort &&
                             (Requirement->Flags & CM_RESOURCE_MEMORY_PREFETCHABLE));
    Minimum = (ULONGLONG)Requirement->u.Generic.MinimumAddress.QuadPart;
    Maximum = (ULONGLONG)Requirement->u.Generic.MaximumAddress.QuadPart;

    for (Pass = 0; Pass < 2; Pass++)
    {
        for (Index = 0; Index < WindowCount; Index++)
        {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR Window = &Windows[Index];
            IO_RESOURCE_DESCRIPTOR Clamped;
            CM_PARTIAL_RESOURCE_DESCRIPTOR Candidate;
            ULONGLONG First, Last;
            BOOLEAN WindowPrefetchable;

            ASSERT((Window->Type == CmResourceTypePort) == (Requirement->Type == CmResourceTypePort));

            WindowPrefetchable = (BOOLEAN)(Window->Type != CmResourceTypePort &&
                                           (Window->Flags & CM_RESOURCE_MEMORY_PREFETCHABLE));
            if (WindowPrefetchable && !Prefetchable)
                continue;
            if ((Pass == 0) != (WindowPrefetchable == Prefetchable))
                continue;
            if (!IopWindowBounds(Window, &First, &Last))
                continue;

            First = max(First, Minimum);
            Last = min(Last, Maximum);
            if (Found && Last <= (ULONGLONG)Descriptor->u.Generic.Start.QuadPart)
                continue;
            if (First > Last)
                continue;

            Clamped = *Requirement;
            Clamped.u.Generic.MinimumAddress.QuadPart = (LONGLONG)First;
            Clamped.u.Generic.MaximumAddress.QuadPart = (LONGLONG)Last;

            if (!NT_SUCCESS(IopDescribeFromRequirement(&Clamped, MmGetPhysicalAddressLimit() - 1, &Candidate)))
                continue;

            if (IopSearchDownward(&Clamped, DeviceNode, Claimant, Chosen, ChosenCount, &Candidate) &&
                (!Found || (ULONGLONG)Candidate.u.Generic.Start.QuadPart > (ULONGLONG)Descriptor->u.Generic.Start.QuadPart))
            {
                *Descriptor = Candidate;
                if (!Highest)
                    return STATUS_SUCCESS;
                Found = TRUE;
            }
        }
        if (Found)
            return STATUS_SUCCESS;
    }

    return STATUS_CONFLICTING_ADDRESSES;
}

static NTSTATUS
IopSearchInsideWindows(PIO_RESOURCE_DESCRIPTOR Requirement, PDEVICE_NODE DeviceNode, PVOID Claimant,
                       PCM_FULL_RESOURCE_DESCRIPTOR Chosen, ULONG ChosenCount, PCM_PARTIAL_RESOURCE_DESCRIPTOR Windows,
                       ULONG Count, PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor)
{
    const IOP_WINDOW_ORDER *Order = ReadPointerAcquire(&IopWindowOrders[Chosen && Chosen->InterfaceType == PCIBus]);
    IOP_WINDOW_SEARCH Search = {0, MAXULONGLONG, FALSE};
    IO_RESOURCE_DESCRIPTOR Range;

    PAGED_CODE();
    while (Order && IopNextOrderedRange(&Search, Order, Requirement, &Range))
    {
        if (NT_SUCCESS(IopSearchWindowRange(&Range, DeviceNode, Claimant, Chosen, ChosenCount, Windows, Count, TRUE, Descriptor)))
            return STATUS_SUCCESS;
    }
    return IopSearchWindowRange(Requirement, DeviceNode, Claimant, Chosen, ChosenCount, Windows, Count, Search.Ordered, Descriptor);
}

static NTSTATUS
IopPickBusRange(
    PIO_RESOURCE_DESCRIPTOR Requirement,
    PDEVICE_NODE DeviceNode,
    PVOID Claimant,
    PCM_FULL_RESOURCE_DESCRIPTOR Chosen,
    ULONG ChosenCount,
    BOOLEAN AllowBootConflict,
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor)
{
    CM_PARTIAL_RESOURCE_DESCRIPTOR Local[8];
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Windows = Local;
    ULONG Capacity = RTL_NUMBER_OF(Local), Count, I;
    BOOLEAN Decodes;
    NTSTATUS Status = STATUS_CONFLICTING_ADDRESSES;

    PAGED_CODE();
    ASSERT(DeviceNode != NULL);
    for (;;)
    {
        Decodes = IopResDbGetDecodingWindows(DeviceNode, Requirement->Type, Windows, Capacity, &Count);
        if (Count < Capacity)
            break;
        if (Windows != Local)
            ExFreePoolWithTag(Windows, TAG_IO_RESOURCE);
        if (Capacity > MAXULONG / sizeof(*Windows) / 2)
            return STATUS_INTEGER_OVERFLOW;
        Capacity *= 2;
        Windows = ExAllocatePoolWithTag(NonPagedPool, Capacity * sizeof(*Windows), TAG_IO_RESOURCE);
        if (!Windows)
        {
            DPRINT1("PnP: cannot copy %lu decoding windows above %wZ\n", Capacity, &DeviceNode->InstancePath);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    }

    if (Requirement->u.Generic.Length && IopPickBootSetting(Requirement, DeviceNode, Claimant, Chosen, ChosenCount, AllowBootConflict, Descriptor))
    {
        ULONGLONG Start, First, Last, Length = RtlCmDecodeMemIoResource(Descriptor, &Start);

        ASSERT(Length != 0);
        if (!Decodes)
            Status = STATUS_SUCCESS;
        for (I = 0; I < Count; ++I)
        {
            if (IopWindowBounds(&Windows[I], &First, &Last) && Start >= First && IopRangeFits(Start, Length, Last))
            {
                Status = STATUS_SUCCESS;
                break;
            }
        }
    }
    if (!NT_SUCCESS(Status))
    {
        if (Decodes)
            Status = IopSearchInsideWindows(Requirement, DeviceNode, Claimant, Chosen, ChosenCount, Windows, Count, Descriptor);
        else if (IopSearchDownward(Requirement, DeviceNode, Claimant, Chosen, ChosenCount, Descriptor))
            Status = STATUS_SUCCESS;
    }
    if (Windows != Local)
        ExFreePoolWithTag(Windows, TAG_IO_RESOURCE);
    if (!NT_SUCCESS(Status))
        IopReportNoSetting(Requirement, DeviceNode);
    return Status;
}

static
NTSTATUS
IopPickOneDescriptor(
    _In_ PIO_RESOURCE_DESCRIPTOR Requirement,
    _In_opt_ PDEVICE_NODE DeviceNode,
    _In_opt_ PVOID Claimant,
    _In_opt_ PCM_FULL_RESOURCE_DESCRIPTOR Chosen,
    _In_ ULONG ChosenCount,
    _In_ BOOLEAN AllowBootConflict,
    _Out_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor)
{
    KAFFINITY LineAffinity = 0;
    NTSTATUS Status;

    if (Requirement->Type == CmResourceTypeInterrupt &&
        (Requirement->Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
    {
        return IopAllocateMessageInterrupt(Requirement, Descriptor);
    }

    Status = IopDescribeFromRequirement(Requirement, MmGetPhysicalAddressLimit() - 1, Descriptor);
    if (!NT_SUCCESS(Status))
    {
        IopReportNoSetting(Requirement, DeviceNode);
        return Status;
    }

    if (Requirement->Type == CmResourceTypeInterrupt)
    {
        if (!IopInterruptPolicyAffinity(Requirement,
                                        FALSE,
                                        (Requirement->Flags & CM_RESOURCE_INTERRUPT_POLICY_INCLUDED) ?
                                            (KAFFINITY)-1 : Descriptor->u.Interrupt.Affinity,
                                        &LineAffinity))
        {
            return STATUS_CONFLICTING_ADDRESSES;
        }

        UNREFERENCED_PARAMETER(LineAffinity);
        Descriptor->Flags &= ~CM_RESOURCE_INTERRUPT_POLICY_INCLUDED;
        Descriptor->u.Interrupt.Affinity = IOP_RAW_LINE_INTERRUPT_AFFINITY;
    }

    if (Requirement->Type == CmResourceTypeDevicePrivate ||
        Requirement->Type == CmResourceTypeConfigData ||
        Requirement->Type == CmResourceTypeDeviceSpecific)
    {
        return STATUS_SUCCESS;
    }

    if (DeviceNode != NULL &&
        (Requirement->Type == CmResourceTypeMemory ||
         Requirement->Type == CmResourceTypeMemoryLarge ||
         Requirement->Type == CmResourceTypePort))
    {
        return IopPickBusRange(Requirement, DeviceNode, Claimant, Chosen, ChosenCount, AllowBootConflict, Descriptor);
    }

    if (IopSearchDownward(Requirement, DeviceNode, Claimant, Chosen, ChosenCount, Descriptor))
        return STATUS_SUCCESS;

    IopReportNoSetting(Requirement, DeviceNode);
    return STATUS_CONFLICTING_ADDRESSES;
}

static
PIO_RESOURCE_LIST
IopSelectAlternativeList(
    _In_ PIO_RESOURCE_REQUIREMENTS_LIST RequirementsList,
    _In_ ULONG Alternative)
{
    PIO_RESOURCE_LIST List = &RequirementsList->List[0];
    ULONG Index;

    for (Index = 0; Index < Alternative; Index++)
    {
        List = (PIO_RESOURCE_LIST)
            ((PUCHAR)&List->Descriptors[0] +
             List->Count * sizeof(IO_RESOURCE_DESCRIPTOR));
    }

    return List;
}

typedef struct _IOP_PCI_BUS_SEARCH
{
    ULONG Number;
    PDEVICE_NODE Root;
} IOP_PCI_BUS_SEARCH, *PIOP_PCI_BUS_SEARCH;

static
NTSTATUS
IopMatchPciBus(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ PVOID Context)
{
    PIOP_PCI_BUS_SEARCH Search = Context;
    PDEVICE_NODE Node;

    if ((DeviceNode->Flags & DNF_DEVICE_GONE) || !LbpIsPciBus(DeviceNode->PhysicalDeviceObject, Search->Number))
        return STATUS_SUCCESS;

    for (Node = DeviceNode; Node->Parent != NULL && Node->ChildInterfaceType == PCIBus; Node = Node->Parent);
    ObReferenceObject(Node->PhysicalDeviceObject);
    Search->Root = Node;
    return STATUS_UNSUCCESSFUL;
}

/* Stands for a function nobody enumerated. Windows 11 gives it a range from the windows of the host bridge, also on the bus behind another bridge. */
static
NTSTATUS
IopCreatePciFunction(
    _In_ ULONG Number,
    _Out_ PDEVICE_NODE *Function)
{
    IOP_PCI_BUS_SEARCH Search = { Number, NULL };
    DEVICETREE_TRAVERSE_CONTEXT Context;

    PAGED_CODE();

    *Function = NULL;
    if (IopRootDeviceNode == NULL) return STATUS_SUCCESS;

    IopInitDeviceTreeTraverseContext(&Context, IopRootDeviceNode, IopMatchPciBus, &Search);
    IopTraverseDeviceTree(&Context);
    if (Search.Root == NULL) return STATUS_SUCCESS;

    *Function = ExAllocatePoolZero(NonPagedPool, sizeof(**Function), TAG_IO_RESOURCE);
    if (*Function == NULL)
    {
        ObDereferenceObject(Search.Root->PhysicalDeviceObject);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    (*Function)->Parent = Search.Root;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IopFixupResourceListWithRequirements(
    IN PIO_RESOURCE_REQUIREMENTS_LIST RequirementsList,
    OUT PCM_RESOURCE_LIST *ResourceList,
    _In_opt_ PDEVICE_NODE DeviceNode,
    _In_opt_ PVOID Claimant)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Partial;
    PCM_RESOURCE_LIST Allocated;
    PDEVICE_NODE Function = NULL;
    PDEVICE_NODE Owner = DeviceNode;
    PIO_RESOURCE_LIST List;
    NTSTATUS Status = STATUS_CONFLICTING_ADDRESSES;
    ULONG Alternative;
    ULONG Choice;
    ULONG Count;
    ULONG Pass;
    ULONG Size;
    ULONG Index;
    ULONG Next;

    PAGED_CODE();

    *ResourceList = NULL;

    if (RequirementsList == NULL) return STATUS_INVALID_PARAMETER;
    if (RequirementsList->AlternativeLists == 0) return STATUS_SUCCESS;

    if (DeviceNode == NULL && RequirementsList->InterfaceType == PCIBus)
    {
        Status = IopCreatePciFunction(RequirementsList->BusNumber, &Function);
        if (!NT_SUCCESS(Status)) return Status;
        Owner = Function;
    }

    /*
     * First try every alternative list with the normal conflict rules, so a
     * free alternative wins over keeping a fixed boot address. Only when no
     * list has a free placement, retry the fixed firmware settings (a single
     * descriptor with one legal placement) with boot conflicts allowed.
     */
    for (Pass = 0; Pass < 2; Pass++)
    {
        for (Alternative = 0;
             Alternative < RequirementsList->AlternativeLists;
             Alternative++)
        {
            List = IopSelectAlternativeList(RequirementsList, Alternative);

            Size = (ULONG)(FIELD_OFFSET(CM_RESOURCE_LIST, List) +
                           FIELD_OFFSET(CM_FULL_RESOURCE_DESCRIPTOR,
                                        PartialResourceList.PartialDescriptors) +
                           List->Count * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR));

            Allocated = ExAllocatePoolZero(PagedPool, Size, TAG_IO_RESOURCE);
            if (Allocated == NULL)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                goto Done;
            }

            Allocated->Count = 1;
            Allocated->List[0].InterfaceType = RequirementsList->InterfaceType;
            Allocated->List[0].BusNumber = RequirementsList->BusNumber;
            Allocated->List[0].PartialResourceList.Version = 1;
            Allocated->List[0].PartialResourceList.Revision = 1;
            Allocated->List[0].PartialResourceList.Count = List->Count;

            Partial =
                Allocated->List[0].PartialResourceList.PartialDescriptors;

            Status = STATUS_SUCCESS;
            Count = 0;

            for (Index = 0; Index < List->Count; Index = Next)
            {
                /* A descriptor and the alternatives after it describe one resource */
                Next = Index + 1;
                while (Next < List->Count &&
                       (List->Descriptors[Next].Option & IO_RESOURCE_ALTERNATIVE))
                {
                    Next++;
                }

                if (List->Descriptors[Index].Type == CmResourceTypeConfigData) continue;

                if (IopChoicesBeyondReach(List, Index, Next) &&
                    !IopHasEmptyPciWindow(RequirementsList->InterfaceType, List, Index, Next)) continue;

                Status = STATUS_CONFLICTING_ADDRESSES;
                for (Choice = Index; Choice < Next && !NT_SUCCESS(Status); Choice++)
                {
                    PIO_RESOURCE_DESCRIPTOR Request = &List->Descriptors[Choice];
                    IO_RESOURCE_DESCRIPTOR Line;

                    if (RequirementsList->InterfaceType == PCIBus && DeviceNode != NULL && Request->Type == CmResourceTypeInterrupt &&
                        !(Request->Flags & CM_RESOURCE_INTERRUPT_MESSAGE) && !IopRequirementHasSinglePlacement(Request))
                    {
                        if (!IopWiredLine(Request, DeviceNode, &Line))
                            continue;
                        Request = &Line;
                    }
                    if (RequirementsList->InterfaceType == PCIBus && IopAssignPciPlaceholder(Request, &Partial[Count]))
                    {
                        Status = STATUS_SUCCESS;
                        continue;
                    }
                    if (PipIsProducer(RequirementsList->InterfaceType, NULL, Request, List->Count - Choice))
                    {
                        Status = IopDescribeFromRequirement(Request, Pass ? MAXULONGLONG : MmGetPhysicalAddressLimit() - 1, &Partial[Count]);
                        continue;
                    }
                    Status = IopPickOneDescriptor(Request,
                                                  Owner,
                                                  Claimant,
                                                  Allocated->List,
                                                  Count,
                                                  FALSE,
                                                  &Partial[Count]);
                }

                /* A fixed firmware setting with no alternate range keeps its boot address even when it overlaps another device's boot setting; flexible settings above move instead */
                if (!NT_SUCCESS(Status) && Pass == 1 &&
                    Next == Index + 1 &&
                    IopRequirementHasSinglePlacement(&List->Descriptors[Index]))
                {
                    Status = IopPickOneDescriptor(&List->Descriptors[Index],
                                                  Owner,
                                                  Claimant,
                                                  Allocated->List,
                                                  Count,
                                                  TRUE,
                                                  &Partial[Count]);
                }

                if (Status == STATUS_CONFLICTING_ADDRESSES && RequirementsList->InterfaceType == PCIBus &&
                    List->Descriptors[Next - 1].u.Port.Length && IopCanOmitPort(DeviceNode, List, Next - 1))
                {
                    RtlZeroMemory(&Partial[Count], sizeof(Partial[Count]));
                    Partial[Count].Type = CmResourceTypeNull;
                    Status = STATUS_SUCCESS;
                }

                if (!NT_SUCCESS(Status)) break;

                Count++;
            }

            Allocated->List[0].PartialResourceList.Count = Count;

            if (NT_SUCCESS(Status))
            {
                *ResourceList = Allocated;
                goto Done;
            }

            IopReleaseMessageTokens(Allocated);
            ExFreePoolWithTag(Allocated, TAG_IO_RESOURCE);
        }
    }

Done:
    if (Function != NULL)
    {
        ObDereferenceObject(Function->Parent->PhysicalDeviceObject);
        ExFreePoolWithTag(Function, TAG_IO_RESOURCE);
    }
    return Status;
}

NTSTATUS
IopFilterResourceRequirements(
    IN PDEVICE_NODE DeviceNode)
{
    IO_STACK_LOCATION StackLocation;
    PIO_RESOURCE_REQUIREMENTS_LIST Filtered = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    IopApplyInterruptAffinityPolicy(DeviceNode);

    RtlZeroMemory(&StackLocation, sizeof(StackLocation));

    StackLocation.MajorFunction = IRP_MJ_PNP;
    StackLocation.MinorFunction = IRP_MN_FILTER_RESOURCE_REQUIREMENTS;
    StackLocation.Parameters.FilterResourceRequirements
        .IoResourceRequirementList = DeviceNode->ResourceRequirements;

    Status = IopSynchronousCall(DeviceNode->PhysicalDeviceObject,
                                &StackLocation,
                                (PVOID *)&Filtered);
    if (Status == STATUS_NOT_SUPPORTED || NT_SUCCESS(Status))
        IopPreferNullPciInterrupt(Status == STATUS_NOT_SUPPORTED ? DeviceNode->ResourceRequirements : Filtered);
    if (Status == STATUS_NOT_SUPPORTED) return STATUS_SUCCESS;
    if (!NT_SUCCESS(Status)) return Status;

    if (Filtered != DeviceNode->ResourceRequirements)
    {
        DeviceNode->ResourceRequirements = Filtered;
    }

    PiClearDevNodeFlag(DeviceNode, DNF_RESOURCE_REQUIREMENTS_NEED_FILTERED);

    return STATUS_SUCCESS;
}

NTSTATUS
IopUpdateControlKeyWithResources(
    _In_ PDEVICE_NODE DeviceNode)
{
    UNICODE_STRING ValueName;
    NTSTATUS Status;
    HANDLE InstanceKey;
    HANDLE ControlKey;

    PAGED_CODE();

    Status = PnpDeviceObjectToDeviceInstance(DeviceNode->PhysicalDeviceObject,
                                             &InstanceKey,
                                             KEY_ALL_ACCESS);
    if (!NT_SUCCESS(Status)) return Status;

    RtlInitUnicodeString(&ValueName, L"Control");

    Status = IopCreateRegistryKeyEx(&ControlKey,
                                    InstanceKey,
                                    &ValueName,
                                    KEY_ALL_ACCESS,
                                    REG_OPTION_VOLATILE,
                                    NULL);
    ZwClose(InstanceKey);

    if (!NT_SUCCESS(Status)) return Status;

    RtlInitUnicodeString(&ValueName, L"AllocConfig");

    if (DeviceNode->ResourceList == NULL)
    {
        Status = ZwDeleteValueKey(ControlKey, &ValueName);
    }
    else
    {
        Status = ZwSetValueKey(
            ControlKey,
            &ValueName,
            0,
            REG_RESOURCE_LIST,
            DeviceNode->ResourceList,
            PnpDetermineResourceListSize(DeviceNode->ResourceList));
    }

    ZwClose(ControlKey);

    return Status;
}

/* The translated and raw affinities Windows 11 reports for a message under each policy */
static
KAFFINITY
IopMessageAffinity(
    _In_ BOOLEAN Included,
    _In_ ULONG Policy,
    _In_ KAFFINITY Override,
    _In_ ULONG MessageIndex,
    _Out_ PKAFFINITY RawAffinity)
{
    KAFFINITY Affinity;

    if (Included && Policy == IrqPolicySpreadMessagesAcrossAllProcessors)
        Affinity = IopActiveProcessorAffinity(MessageIndex);
    else if (Included && Policy == IrqPolicySpecifiedProcessors && Override != 0)
        Affinity = Override;
    else if (Included && Policy == IrqPolicyOneCloseProcessor)
        Affinity = IopActiveProcessorAffinity(IopNextOneCloseProcessor++);
    else
        Affinity = KeQueryActiveProcessors();

    if (!Included)
        *RawAffinity = 0;
    else if (Policy == IrqPolicySpreadMessagesAcrossAllProcessors)
        *RawAffinity = Affinity;
    else
        *RawAffinity = Override;

    return Affinity;
}

/* The translated affinity of a line interrupt: a valid override first, whatever the policy, then one close processor */
static
KAFFINITY
IopLineAffinity(
    _In_ ULONG Policy,
    _In_ KAFFINITY Override)
{
    KAFFINITY Active = KeQueryActiveProcessors();

    if (Override != 0 && !(Override & ~Active))
        return Override;
    if (Policy == IrqPolicyOneCloseProcessor)
        return IopActiveProcessorAffinity(IopNextOneCloseProcessor++);
    return Active;
}

/* A list names the bus but not the PCI segment it is on, which the device's own bus knows */
static
BOOLEAN
IopQueryPciTranslation(
    _In_ PDEVICE_NODE DeviceNode,
    _Out_ PBUS_INTERFACE_STANDARD Bus)
{
    IO_STACK_LOCATION Stack;
    PVOID Information;

    PAGED_CODE();

    if (DeviceNode->PhysicalDeviceObject == NULL || DeviceNode->ChildInterfaceType != PCIBus)
        return FALSE;

    RtlZeroMemory(Bus, sizeof(*Bus));
    RtlZeroMemory(&Stack, sizeof(Stack));
    Stack.MajorFunction = IRP_MJ_PNP;
    Stack.MinorFunction = IRP_MN_QUERY_INTERFACE;
    Stack.Parameters.QueryInterface.InterfaceType = &GUID_BUS_INTERFACE_STANDARD;
    Stack.Parameters.QueryInterface.Size = sizeof(*Bus);
    Stack.Parameters.QueryInterface.Version = 1;
    Stack.Parameters.QueryInterface.Interface = (PINTERFACE)Bus;
    if (!NT_SUCCESS(IopSynchronousCall(DeviceNode->PhysicalDeviceObject, &Stack, &Information)))
        return FALSE;
    ASSERT(Bus->InterfaceDereference != NULL);
    if (Bus->TranslateBusAddress != NULL)
        return TRUE;
    Bus->InterfaceDereference(Bus->Context);
    return FALSE;
}

static
BOOLEAN
IopTranslateAddress(
    _In_opt_ PBUS_INTERFACE_STANDARD Bus,
    _In_ PCM_FULL_RESOURCE_DESCRIPTOR Full,
    _In_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor,
    _Inout_ PULONG AddressSpace,
    _Out_ PPHYSICAL_ADDRESS Address)
{
    ULONGLONG Length;

    if (Bus == NULL || Full->InterfaceType != PCIBus)
        return HalTranslateBusAddress(Full->InterfaceType, Full->BusNumber, Descriptor->u.Generic.Start, AddressSpace, Address);
    Length = RtlCmDecodeMemIoResource(Descriptor, NULL);
    return Bus->TranslateBusAddress(Bus->Context, Descriptor->u.Generic.Start, (ULONG)min(Length, MAXULONG), AddressSpace, Address);
}

/* Turns the bus-relative list into the one the processor uses, a copy of its own */
static
NTSTATUS
IopTranslateResourceList(
    _In_ PDEVICE_NODE DeviceNode,
    _In_opt_ PBUS_INTERFACE_STANDARD Bus,
    _Inout_ PCM_RESOURCE_LIST Raw,
    _Out_ PCM_RESOURCE_LIST *Translated)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR RawDescriptor;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    PCM_FULL_RESOURCE_DESCRIPTOR RawFull;
    PCM_FULL_RESOURCE_DESCRIPTOR Full;
    PHYSICAL_ADDRESS Address;
    PCM_RESOURCE_LIST List;
    KAFFINITY RawAffinity;
    KAFFINITY Override;
    KAFFINITY Affinity;
    ULONG MessageIndex = 0;
    ULONG AddressSpace;
    ULONG ListIndex;
    ULONG Policy;
    ULONG Index;
    ULONG Vector;
    ULONG Size;
    BOOLEAN Included;
    KIRQL Irql;

    PAGED_CODE();

    *Translated = NULL;

    Included = IopFindInterruptPolicy(DeviceNode, &Policy, &Override);

    Size = PnpDetermineResourceListSize(Raw);

    List = ExAllocatePoolZero(PagedPool, Size, TAG_IO_RESOURCE);
    if (List == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    RtlCopyMemory(List, Raw, Size);

    Full = &List->List[0];
    RawFull = &Raw->List[0];
    for (ListIndex = 0; ListIndex < List->Count; ListIndex++)
    {
        Descriptor = Full->PartialResourceList.PartialDescriptors;
        RawDescriptor = RawFull->PartialResourceList.PartialDescriptors;

        for (Index = 0; Index < Full->PartialResourceList.Count; Index++)
        {
            switch (Descriptor->Type)
            {
                case CmResourceTypeInterrupt:
                    if (Descriptor->Flags & CM_RESOURCE_INTERRUPT_MESSAGE)
                    {
                        HAL_MESSAGE_ROUTING_INFO RoutingInfo;

                        Affinity = IopMessageAffinity(Included, Policy, Override, MessageIndex++, &RawAffinity);

                        RtlZeroMemory(&RoutingInfo, sizeof(RoutingInfo));
                        RoutingInfo.Version = HAL_MESSAGE_ROUTING_INFO_VERSION;
                        RoutingInfo.MessageCount = Descriptor->u.MessageInterrupt.Raw.MessageCount;
                        RoutingInfo.Vector = IopMessageTokenToVector(Descriptor->u.MessageInterrupt.Raw.Vector);
                        if (RoutingInfo.Vector == 0)
                        {
                            ExFreePoolWithTag(List, TAG_IO_RESOURCE);
                            return STATUS_UNSUCCESSFUL;
                        }
                        RoutingInfo.TargetProcessors = Affinity;

                        if (!NT_SUCCESS(HalpGetMessageRoutingInfo(&RoutingInfo)))
                        {
                            ExFreePoolWithTag(List, TAG_IO_RESOURCE);
                            return STATUS_UNSUCCESSFUL;
                        }

                        Descriptor->u.MessageInterrupt.Translated.Level = RoutingInfo.Irql;
                        Descriptor->u.MessageInterrupt.Translated.Vector = RoutingInfo.Vector;
                        Descriptor->u.MessageInterrupt.Translated.Affinity = Affinity;
                        RawDescriptor->u.MessageInterrupt.Raw.Affinity = RawAffinity;
                        break;
                    }

                    Vector = HalGetInterruptVector(Full->InterfaceType,
                                                   Full->BusNumber,
                                                   Descriptor->u.Interrupt.Level,
                                                   Descriptor->u.Interrupt.Vector,
                                                   &Irql,
                                                   &Affinity);
                    if (Vector == 0)
                    {
                        ExFreePoolWithTag(List, TAG_IO_RESOURCE);
                        return STATUS_UNSUCCESSFUL;
                    }

                    Descriptor->u.Interrupt.Level = Irql;
                    Descriptor->u.Interrupt.Vector = Vector;
                    Descriptor->u.Interrupt.Affinity = Included ? IopLineAffinity(Policy, Override) : Affinity;
                    ASSERT(Descriptor->u.Interrupt.Affinity != 0);
                    break;

                case CmResourceTypePort:
                case CmResourceTypeMemory:
                case CmResourceTypeMemoryLarge:
                    AddressSpace = (Descriptor->Type == CmResourceTypePort) ? 1 : 0;

                    if (!IopTranslateAddress(Bus, Full, Descriptor, &AddressSpace, &Address))
                    {
                        ExFreePoolWithTag(List, TAG_IO_RESOURCE);
                        return STATUS_UNSUCCESSFUL;
                    }

                    Descriptor->u.Generic.Start = Address;

                    if (Descriptor->Type == CmResourceTypePort && AddressSpace == 0)
                    {
                        Descriptor->Type = CmResourceTypeMemory;
                        Descriptor->Flags = CM_RESOURCE_MEMORY_READ_WRITE;
                    }
                    break;

                default:
                    break;
            }

            Descriptor = PipGetNextCmPartialDescriptor(Descriptor);
            RawDescriptor = PipGetNextCmPartialDescriptor(RawDescriptor);
        }

        Full = (PCM_FULL_RESOURCE_DESCRIPTOR)Descriptor;
        RawFull = (PCM_FULL_RESOURCE_DESCRIPTOR)RawDescriptor;
    }

    *Translated = List;
    return STATUS_SUCCESS;
}

/* Takes ownership of Raw and gives the node its raw and translated lists */
NTSTATUS
IopSetDeviceResources(
    _Inout_ PDEVICE_NODE DeviceNode,
    _In_ PCM_RESOURCE_LIST Raw)
{
    PCM_RESOURCE_LIST Translated;
    BUS_INTERFACE_STANDARD Bus;
    BOOLEAN Known;
    NTSTATUS Status;

    PAGED_CODE();

    Known = IopQueryPciTranslation(DeviceNode, &Bus);
    Status = IopTranslateResourceList(DeviceNode, Known ? &Bus : NULL, Raw, &Translated);
    if (Known)
        Bus.InterfaceDereference(Bus.Context);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Raw, TAG_IO_RESOURCE);
        return Status;
    }

    DeviceNode->ResourceList = Raw;
    DeviceNode->ResourceListTranslated = Translated;


    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IopAssignDeviceResources(
    IN PDEVICE_NODE DeviceNode)
{
    PCM_RESOURCE_LIST Assigned = NULL;
    PCM_RESOURCE_LIST Boot = NULL;
    BOOLEAN Conflict = FALSE;
    NTSTATUS Status;

    PAGED_CODE();

    if (DeviceNode->Flags & DNF_NO_RESOURCE_REQUIRED)
    {
        return STATUS_SUCCESS;
    }

    IopResDbEnsureSeeded();

    if (DeviceNode->BootResources == NULL)
    {
        Status = PiIrpQueryResources(DeviceNode, &Boot);
        if (NT_SUCCESS(Status) && Boot != NULL)
        {
            Status = IopResDbReserveBoot(DeviceNode, Boot);
            if (!NT_SUCCESS(Status))
            {
                ExFreePool(Boot);
                return Status;
            }
            DeviceNode->BootResources = Boot;
            PiSetDevNodeFlag(DeviceNode, DNF_HAS_BOOT_CONFIG);
        }
    }

    if (DeviceNode->ResourceRequirements == NULL)
    {
        PIO_RESOURCE_REQUIREMENTS_LIST Requirements = NULL;

        Status = PiIrpQueryResourceRequirements(DeviceNode, &Requirements);
        if (NT_SUCCESS(Status))
        {
            DeviceNode->ResourceRequirements = Requirements;
            PiSetDevNodeFlag(DeviceNode,
                             DNF_RESOURCE_REQUIREMENTS_NEED_FILTERED);
        }
    }

    if (DeviceNode->Flags & DNF_RESOURCE_REQUIREMENTS_NEED_FILTERED)
    {
        IopFilterResourceRequirements(DeviceNode);
    }

    if (DeviceNode->ResourceRequirements == NULL)
    {
        ULONG Size;

        if (DeviceNode->BootResources == NULL)
        {
            PiSetDevNodeFlag(DeviceNode, DNF_NO_RESOURCE_REQUIRED);
            return STATUS_SUCCESS;
        }

        Size = PnpDetermineResourceListSize(DeviceNode->BootResources);
        Assigned = ExAllocatePoolZero(PagedPool, Size, TAG_IO_RESOURCE);
        if (!Assigned)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlCopyMemory(Assigned, DeviceNode->BootResources, Size);
        Status = IopResDbReserve(DeviceNode, Assigned, &Conflict);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
            return Status;
        }

        Status = IopSetDeviceResources(DeviceNode, Assigned);
        if (!NT_SUCCESS(Status))
        {
            IopResDbRelease(DeviceNode);
            return Status;
        }

        IopUpdateControlKeyWithResources(DeviceNode);

        return STATUS_SUCCESS;
    }

    /* A setting found free stays free until the device holds it: the search and the claim are one step */
    KeWaitForSingleObject(&IopResourceAssignmentLock, Executive, KernelMode, FALSE, NULL);

    Status = IopFixupResourceListWithRequirements(
        DeviceNode->ResourceRequirements,
        &Assigned,
        DeviceNode,
        NULL);
    if (NT_SUCCESS(Status) && Assigned != NULL)
    {
        Status = IopResDbReserve(DeviceNode, Assigned, &Conflict);
        if (!NT_SUCCESS(Status))
        {
            IopReleaseMessageTokens(Assigned);
            ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
            Assigned = NULL;
        }
    }

    KeReleaseMutex(&IopResourceAssignmentLock, FALSE);

    if (!NT_SUCCESS(Status)) return Status;

    if (Assigned == NULL)
    {
        PiSetDevNodeFlag(DeviceNode, DNF_NO_RESOURCE_REQUIRED);
        return STATUS_SUCCESS;
    }

    Status = IopSetDeviceResources(DeviceNode, Assigned);
    if (!NT_SUCCESS(Status))
    {
        IopResDbRelease(DeviceNode);
        return Status;
    }

    IopUpdateControlKeyWithResources(DeviceNode);

    return STATUS_SUCCESS;
}

static
VOID
IopSwapDeviceResources(
    _Inout_ PDEVICE_NODE DeviceNode,
    _Inout_ PCM_RESOURCE_LIST *Raw,
    _Inout_ PCM_RESOURCE_LIST *Translated)
{
    PCM_RESOURCE_LIST OldRaw = DeviceNode->ResourceList;
    PCM_RESOURCE_LIST OldTranslated = DeviceNode->ResourceListTranslated;

    DeviceNode->ResourceList = *Raw;
    DeviceNode->ResourceListTranslated = *Translated;
    *Raw = OldRaw;
    *Translated = OldTranslated;
}

/* Picks the resources of a device that agreed to stop again. It starts with the old ones, which Raw and Translated return, should the new ones fail. */
NTSTATUS
IopReassignDeviceResources(
    _Inout_ PDEVICE_NODE DeviceNode,
    _Out_ PCM_RESOURCE_LIST *Raw,
    _Out_ PCM_RESOURCE_LIST *Translated)
{
    PIO_RESOURCE_REQUIREMENTS_LIST Requirements = NULL;
    PCM_RESOURCE_LIST Assigned = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(DeviceNode->State == DeviceNodeStarted);

    *Raw = NULL;
    *Translated = NULL;

    Status = PiIrpQueryResourceRequirements(DeviceNode, &Requirements);
    if (!NT_SUCCESS(Status)) return Status;

    if (DeviceNode->ResourceRequirements != NULL) ExFreePool(DeviceNode->ResourceRequirements);
    DeviceNode->ResourceRequirements = Requirements;
    if (Requirements == NULL) return STATUS_NOT_SUPPORTED;

    Status = IopFilterResourceRequirements(DeviceNode);
    if (!NT_SUCCESS(Status)) return Status;

    KeWaitForSingleObject(&IopResourceAssignmentLock, Executive, KernelMode, FALSE, NULL);

    Status = IopFixupResourceListWithRequirements(DeviceNode->ResourceRequirements, &Assigned, DeviceNode, NULL);
    if (NT_SUCCESS(Status) && Assigned == NULL) Status = STATUS_NOT_SUPPORTED;
    if (NT_SUCCESS(Status))
    {
        IopSwapDeviceResources(DeviceNode, Raw, Translated);
        IopResDbRelease(DeviceNode);

        Status = IopResDbReserve(DeviceNode, Assigned, NULL);
        if (NT_SUCCESS(Status))
        {
            Status = IopSetDeviceResources(DeviceNode, Assigned);
        }
        else
        {
            IopReleaseMessageTokens(Assigned);
            ExFreePoolWithTag(Assigned, TAG_IO_RESOURCE);
        }

        if (!NT_SUCCESS(Status)) IopRestoreDeviceResources(DeviceNode, Raw, Translated);
    }

    KeReleaseMutex(&IopResourceAssignmentLock, FALSE);

    return Status;
}

VOID
IopRestoreDeviceResources(
    _Inout_ PDEVICE_NODE DeviceNode,
    _Inout_ PCM_RESOURCE_LIST *Raw,
    _Inout_ PCM_RESOURCE_LIST *Translated)
{
    PAGED_CODE();

    KeWaitForSingleObject(&IopResourceAssignmentLock, Executive, KernelMode, FALSE, NULL);

    IopSwapDeviceResources(DeviceNode, Raw, Translated);
    IopResDbRelease(DeviceNode);
    if (!NT_SUCCESS(IopResDbReserve(DeviceNode, DeviceNode->ResourceList, NULL)))
        DPRINT1("PnP: the resources of %wZ are not recorded\n", &DeviceNode->InstancePath);

    KeReleaseMutex(&IopResourceAssignmentLock, FALSE);

    IopReleaseDeviceLists(Raw, Translated);
}

VOID
IopReleaseDeviceLists(
    _Inout_ PCM_RESOURCE_LIST *Raw,
    _Inout_ PCM_RESOURCE_LIST *Translated)
{
    PAGED_CODE();

    IopReleaseMessageTokens(*Raw);
    if (*Raw != NULL) ExFreePool(*Raw);
    if (*Translated != NULL) ExFreePool(*Translated);
    *Raw = NULL;
    *Translated = NULL;
}

VOID
IopReleaseNewMessageVectors(
    _In_opt_ PCM_RESOURCE_LIST ResourceList,
    _In_ ULONG OldCount)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    ULONG MessageCount;
    ULONG Vector;
    ULONG Token;
    ULONG Seen = 0;
    ULONG Index;

    PAGED_CODE();

    if (ResourceList == NULL || ResourceList->Count == 0) return;

    Descriptor =
        ResourceList->List[0].PartialResourceList.PartialDescriptors;

    for (Index = 0;
         Index < ResourceList->List[0].PartialResourceList.Count;
         Index++)
    {
        if (Descriptor->Type == CmResourceTypeInterrupt &&
            (Descriptor->Flags & CM_RESOURCE_INTERRUPT_MESSAGE) &&
            ++Seen > OldCount)
        {
            Token = Descriptor->u.MessageInterrupt.Raw.Vector;
            MessageCount = Descriptor->u.MessageInterrupt.Raw.MessageCount;
            Vector = IopMessageTokenToVector(Token);
            ASSERT(MessageCount != 0);
            ASSERT(Vector != 0);
            if (Vector != 0 && MessageCount != 0)
            {
                IopReleaseHalMessageVectors(Vector, MessageCount);
                IopFreeMessageTokens(Token);
            }
        }

        Descriptor = PipGetNextCmPartialDescriptor(Descriptor);
    }
}

VOID
IopReleaseMessageTokens(
    _In_opt_ PCM_RESOURCE_LIST ResourceList)
{
    IopReleaseNewMessageVectors(ResourceList, 0);
}
