/*
 * PROJECT:     LiberNT LoongArch64 HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 * PURPOSE:     Processor identity, per-core startup and IPI delivery
 */

#include <ntifs.h>
#include <acpitabl.h>
#include <ndk/halfuncs.h>
#include "halp.h"

typedef struct _HALP_LA64_AP_STATE
{
    ULONG64 Dmw[4];
    ULONG64 Pgdl, Pgdh, Pwcl, Pwch, Stlbps;
    ULONG64 Eentry, Refill, RefillStack;
    ULONG64 Pc, Sp, Argument, CpuId, Euen;
} HALP_LA64_AP_STATE;

C_ASSERT(FIELD_OFFSET(HALP_LA64_AP_STATE, Dmw[0]) == 0);
C_ASSERT(FIELD_OFFSET(HALP_LA64_AP_STATE, Dmw[1]) == 8);
C_ASSERT(FIELD_OFFSET(HALP_LA64_AP_STATE, Dmw[2]) == 16);
C_ASSERT(FIELD_OFFSET(HALP_LA64_AP_STATE, Dmw[3]) == 24);
C_ASSERT(FIELD_OFFSET(HALP_LA64_AP_STATE, Pgdl) == 32);
C_ASSERT(FIELD_OFFSET(HALP_LA64_AP_STATE, Pgdh) == 40);
C_ASSERT(FIELD_OFFSET(HALP_LA64_AP_STATE, Pwcl) == 48);
C_ASSERT(FIELD_OFFSET(HALP_LA64_AP_STATE, Pwch) == 56);
C_ASSERT(FIELD_OFFSET(HALP_LA64_AP_STATE, Stlbps) == 64);
C_ASSERT(FIELD_OFFSET(HALP_LA64_AP_STATE, Eentry) == 72);
C_ASSERT(FIELD_OFFSET(HALP_LA64_AP_STATE, Refill) == 80);
C_ASSERT(FIELD_OFFSET(HALP_LA64_AP_STATE, RefillStack) == 88);
C_ASSERT(FIELD_OFFSET(HALP_LA64_AP_STATE, Pc) == 96);
C_ASSERT(FIELD_OFFSET(HALP_LA64_AP_STATE, Sp) == 104);
C_ASSERT(FIELD_OFFSET(HALP_LA64_AP_STATE, Argument) == 112);
C_ASSERT(FIELD_OFFSET(HALP_LA64_AP_STATE, CpuId) == 120);
C_ASSERT(FIELD_OFFSET(HALP_LA64_AP_STATE, Euen) == 128);

VOID HalpLa64ApEntry(VOID);
HALP_LA64_AP_STATE HalpLa64ApState;
static ULONG HalpLa64StartedProcessors = 1;

static KAFFINITY HalpLa64CoreSets[MAXIMUM_PROCESSORS];

typedef struct _HALP_LA64_PPTT_PROCESSOR
{
    UCHAR Type, Length, Reserved[2];
    PROC_TOPOLOGY_NODE_FLAGS Flags;
    ULONG Parent;
    ULONG ACPIProcessorId;
    ULONG NumberPrivateResources;
} HALP_LA64_PPTT_PROCESSOR;

C_ASSERT(sizeof(HALP_LA64_PPTT_PROCESSOR) == 20);
C_ASSERT(FIELD_OFFSET(HALP_LA64_PPTT_PROCESSOR, Flags) == 4);
C_ASSERT(FIELD_OFFSET(HALP_LA64_PPTT_PROCESSOR, Parent) == 8);
C_ASSERT(FIELD_OFFSET(HALP_LA64_PPTT_PROCESSOR, ACPIProcessorId) == 12);
C_ASSERT(FIELD_OFFSET(HALP_LA64_PPTT_PROCESSOR, NumberPrivateResources) == 16);

VOID
HalpLa64InitializeCoreSets(
    _In_opt_ const VOID *Table,
    _In_ const ULONG *Uids)
{
    const DESCRIPTION_HEADER *Header = Table;
    const UCHAR *Bytes = Table;
    HALP_LA64_PPTT_PROCESSOR Node;
    ULONG Core[MAXIMUM_PROCESSORS] = {0};
    ULONG Cpu, Other, Offset, Length;
    KAFFINITY Verified = 0;

    for (Cpu = 0; Cpu < HalpLa64ProcessorCount; ++Cpu)
        HalpLa64CoreSets[Cpu] = (KAFFINITY)1 << Cpu;
    if (!Header || Header->Revision < 2)
        return;

    for (Offset = sizeof(*Header); Offset < Header->Length; Offset += Length)
    {
        if (Header->Length - Offset < 4)
            return;
        Length = Bytes[Offset + 1];
        if (Length < 4 || Length > Header->Length - Offset)
            return;
        if (Bytes[Offset] != PROC_TOPOLOGY_NODE_HIERARCHY)
            continue;
        if (Length < sizeof(Node))
            return;
        RtlCopyMemory(&Node, Bytes + Offset, sizeof(Node));
        if (Node.NumberPrivateResources > (Length - sizeof(Node)) / sizeof(ULONG))
            return;
        if (!Node.Flags.IsLeaf || !Node.Flags.ACPIProcessorIdValid)
            continue;
        for (Cpu = 0; Cpu < HalpLa64ProcessorCount; ++Cpu)
        {
            if (Node.ACPIProcessorId != Uids[Cpu])
                continue;
            if (Core[Cpu] || (Node.Flags.ProcessorIsThread && !Node.Parent))
                return;
            if (Node.Flags.ProcessorIsThread)
                Core[Cpu] = Node.Parent;
            else
            {
                Core[Cpu] = Offset;
                Verified |= (KAFFINITY)1 << Cpu;
            }
        }
    }
    for (Offset = sizeof(*Header); Offset < Header->Length; Offset += Length)
    {
        Length = Bytes[Offset + 1];
        if (Bytes[Offset] != PROC_TOPOLOGY_NODE_HIERARCHY)
            continue;
        RtlCopyMemory(&Node, Bytes + Offset, sizeof(Node));
        if (Node.Flags.IsLeaf || Node.Flags.ProcessorIsThread || Node.Flags.PhysicalPackage)
            continue;
        for (Cpu = 0; Cpu < HalpLa64ProcessorCount; ++Cpu)
            if (Core[Cpu] == Offset)
                Verified |= (KAFFINITY)1 << Cpu;
    }
    for (Cpu = 0; Cpu < HalpLa64ProcessorCount; ++Cpu)
        if (!(Verified & ((KAFFINITY)1 << Cpu)))
            return;
    for (Cpu = 0; Cpu < HalpLa64ProcessorCount; ++Cpu)
        for (Other = 0; Other < HalpLa64ProcessorCount; ++Other)
            if (Core[Cpu] == Core[Other])
                HalpLa64CoreSets[Cpu] |= (KAFFINITY)1 << Other;
}

KAFFINITY
NTAPI
HalpLa64QueryCoreSet(_In_ ULONG ProcessorNumber)
{
    return ProcessorNumber < HalpLa64ProcessorCount ? HalpLa64CoreSets[ProcessorNumber] : 0;
}

VOID
NTAPI
HalInitializeProcessor(
    _In_ ULONG Number,
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    UNREFERENCED_PARAMETER(LoaderBlock);

    if (Number >= HalpLa64StartedProcessors)
    {
        KeBugCheckEx(HAL_INITIALIZATION_FAILED, 0x534D50ull, Number,
                     HalpLa64StartedProcessors, 0);
    }

    /* Per-core line state: a fresh timer deadline, a cleared IPI latch and the
     * line mask this HAL delivers with. Idempotent for the boot core, which
     * already ran the same sequence from HalInitSystem phase 1. */
    if (Number)
        HalpLa64InitializeLocalEio(HalpLa64QueryProcessorId(Number));
    HalpLa64InitializeIpi();
    HalpLa64StartClock();
    HalpLa64EnableLineInterrupts();
}

BOOLEAN
NTAPI
HalStartNextProcessor(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PKPROCESSOR_STATE ProcessorState)
{
    ULONG Id = HalpLa64QueryProcessorId(HalpLa64StartedProcessors);
    ULONG64 Entry = (ULONG_PTR)HalpLa64ApEntry - HalpLa64DirectMapBase;
    HALP_LA64_AP_STATE *Ap = &HalpLa64ApState;
    PKSPECIAL_REGISTERS Registers;

    UNREFERENCED_PARAMETER(LoaderBlock);
    if (Id == MAXULONG || !ProcessorState || !Entry || Entry >= HalpLa64PhysicalLimit ||
        (ULONG_PTR)Ap - HalpLa64DirectMapBase >= HalpLa64PhysicalLimit)
        return FALSE;
    Registers = &ProcessorState->SpecialRegisters;
    RtlCopyMemory(Ap->Dmw, Registers->Dmw, sizeof(Ap->Dmw));
    Ap->Pgdl = Registers->Pgdl;
    Ap->Pgdh = Registers->Pgdh;
    Ap->Pwcl = Registers->Pwcl;
    Ap->Pwch = Registers->Pwch;
    Ap->Stlbps = Registers->Stlbps;
    Ap->Eentry = Registers->Eentry;
    __asm__ __volatile__("csrrd %0, 0x88" : "=r"(Ap->Refill));
    Ap->RefillStack = ProcessorState->ContextFrame.A1;
    Ap->Pc = ProcessorState->ContextFrame.Pc;
    Ap->Sp = ProcessorState->ContextFrame.Sp;
    Ap->Argument = ProcessorState->ContextFrame.A0;
    Ap->CpuId = Id;
    Ap->Euen = Registers->Euen;
    ++HalpLa64StartedProcessors;
    HalpLa64StartCore(Id, Entry);
    return TRUE;
}

BOOLEAN
NTAPI
HalAllProcessorsStarted(VOID)
{
    return TRUE;
}

ULONG
NTAPI
HalQueryMaximumProcessorCount(VOID)
{
    return HalpLa64ProcessorCount;
}

BOOLEAN
NTAPI
HalIsHyperThreadingEnabled(VOID)
{
    ULONG Cpu;

    for (Cpu = 0; Cpu < HalpLa64ProcessorCount; ++Cpu)
        if (HalpLa64CoreSets[Cpu] & ~((KAFFINITY)1 << Cpu))
            return TRUE;
    return FALSE;
}

ULONG
NTAPI
HalpLa64QueryProcessorId(
    _In_ ULONG ProcessorNumber)
{
    if (!ProcessorNumber)
        return (ULONG)HalpLa64BootCpuId;
    if (ProcessorNumber >= HalpLa64ProcessorCount)
        return MAXULONG;
    return HalpLa64ProcessorIds[ProcessorNumber];
}
