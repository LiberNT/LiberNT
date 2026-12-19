/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ARMv7 processor start from the kernel's startup blocks
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntifs.h>
#include <arc/arc.h>
#include <ndk/kefuncs.h>
#include <halacpi_arm64.h>
#include <halarch.h>
#include "devtree.h"
#include "gic_internal.h"

#define NDEBUG
#include <debug.h>

static const HAL_ARM64_PROCESSOR_START *HalpArmProcessorStart;

/* Mailbox of the Multi-processor Startup for ARM Platforms protocol, version 1 (3.4): the start of the OS half. */
#define HALP_ARM_PARKING_VERSION      1
#define HALP_ARM_PARKED_PROCESSOR_ID  0xFFFFFFFFUL

typedef struct _HALP_ARM_PARKING_MAILBOX
{
    ULONG ProcessorId;
    ULONG Reserved;
    ULONG JumpAddressLow;
    ULONG JumpAddressHigh;
} HALP_ARM_PARKING_MAILBOX, *PHALP_ARM_PARKING_MAILBOX;

C_ASSERT(FIELD_OFFSET(HALP_ARM_PARKING_MAILBOX, JumpAddressLow) == 8);

NTSTATUS
HalpArm64RegisterProcessorStart(
    _In_ const HAL_ARM64_PROCESSOR_START *Start)
{
    if (!Start || !Start->Start)
        return STATUS_INVALID_PARAMETER;

    if (HalpArmProcessorStart)
        return STATUS_TOO_LATE;

    HalpArmProcessorStart = Start;
    DPRINT1("Processor start: %s\n", Start->Name);
    return STATUS_SUCCESS;
}

BOOLEAN
HalpArchPrepareProcessorStart(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    UNREFERENCED_PARAMETER(LoaderBlock);
    return TRUE;
}

static
BOOLEAN
HalpArmWriteParkingMailbox(
    _Inout_ volatile HALP_ARM_PARKING_MAILBOX *Mailbox,
    _In_ ULONG ProcessorId,
    _In_ ULONG JumpAddress)
{
    ASSERT(ProcessorId != HALP_ARM_PARKED_PROCESSOR_ID);
    ASSERT(JumpAddress != 0);

    if (READ_REGISTER_ULONG((PULONG)&Mailbox->ProcessorId) != HALP_ARM_PARKED_PROCESSOR_ID)
        return FALSE;

    WRITE_REGISTER_ULONG((PULONG)&Mailbox->JumpAddressLow, JumpAddress);
    WRITE_REGISTER_ULONG((PULONG)&Mailbox->JumpAddressHigh, 0);
    ARM64_DSB(SY);
    WRITE_REGISTER_ULONG((PULONG)&Mailbox->ProcessorId, ProcessorId);
    ARM64_DSB(SY);
    return TRUE;
}

static
BOOLEAN
HalpArmStartParkedProcessor(
    _In_ const HALP_ARM64_GICC_ENTRY *Entry,
    _In_ ULONG JumpAddress)
{
    volatile HALP_ARM_PARKING_MAILBOX *Mailbox;
    PHYSICAL_ADDRESS Physical;
    BOOLEAN Written;

    if (Entry->ParkingVersion != HALP_ARM_PARKING_VERSION || !Entry->ParkedAddress ||
        (Entry->ParkedAddress & (PAGE_SIZE - 1)) || Entry->ParkedAddress > MAXULONG - PAGE_SIZE + 1 ||
        Entry->CpuInterfaceNumber >= 8)
    {
        return FALSE;
    }

    Physical.QuadPart = (LONGLONG)Entry->ParkedAddress;
    Mailbox = MmMapIoSpace(Physical, PAGE_SIZE, MmNonCached);
    if (!Mailbox)
        return FALSE;

    Written = HalpArmWriteParkingMailbox(Mailbox, Entry->CpuInterfaceNumber, JumpAddress);
    MmUnmapIoSpace((PVOID)Mailbox, PAGE_SIZE);
    if (!Written)
    {
        DPRINT1("Processor with GIC CPU interface %lu is not parked\n", Entry->CpuInterfaceNumber);
        return FALSE;
    }

    HalpArm64SendSgi(AFFINITY_MASK(Entry->CpuInterfaceNumber), HAL_ARM64_SGI_DPC);
    return TRUE;
}

/*
 * ContextFrame.Pc is the physical entry that takes the startup block in ContextFrame.R0, for firmware that passes
 * an argument. ContextFrame.R1 is the physical entry that finds the block itself, for firmware that does not.
 */
BOOLEAN
NTAPI
HalStartNextProcessor(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PKPROCESSOR_STATE ProcessorState)
{
    const HALP_ARM64_GICC_ENTRY *Entry;
    ULONGLONG Mpidr;
    ULONG Number;
    LONG Result;

    UNREFERENCED_PARAMETER(LoaderBlock);

    while (HalpStartedProcessorCount < HalpArm64GicInfo.GiccEntryCount)
    {
        Number = HalpStartedProcessorCount++;
        Entry = &HalpArm64GicInfo.GiccEntries[Number];
        Mpidr = Entry->Mpidr;

        if (HalpArm64PsciInfo.Present)
        {
            Result = HalpPsciCall(PSCI_FN_CPU_ON_32, Mpidr, ProcessorState->ContextFrame.Pc, ProcessorState->ContextFrame.R0);
            if (Result == PSCI_SUCCESS)
                return TRUE;
            DPRINT1("PSCI CPU_ON of MPIDR 0x%I64x failed: %ld\n", Mpidr, Result);
        }
        else if (HalpArmProcessorStart)
        {
            if (ProcessorState->ContextFrame.R1 && HalpArmProcessorStart->Start(Mpidr, ProcessorState->ContextFrame.R1))
                return TRUE;
        }
        else if (ProcessorState->ContextFrame.R1 && HalpArmStartParkedProcessor(Entry, ProcessorState->ContextFrame.R1))
        {
            return TRUE;
        }
    }
    return FALSE;
}
