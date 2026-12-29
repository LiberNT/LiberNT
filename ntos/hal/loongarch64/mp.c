/*
 * PROJECT:     LiberNT LoongArch64 HAL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Application processor start and interprocessor interrupts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <ndk/halfuncs.h>
#include <ndk/kefuncs.h>
#include "halp.h"
#define NDEBUG
#include <debug.h>

#define LA_IOCSR_IPI_STATUS 0x1000
#define LA_IOCSR_IPI_ENABLE 0x1004
#define LA_IOCSR_IPI_CLEAR 0x100C
#define LA_IOCSR_IPI_SEND 0x1040
#define LA_IOCSR_MAIL_SEND 0x1048
#define LA_IOCSR_SEND_WAIT (1UL << 31)
#define LA_HAL_IPI_WAKE_VECTOR 0
#define LA_HAL_IPI_REQUEST_VECTOR 1
#define LA_HAL_AP_PARAMETERS 0x400

typedef struct _LA_HAL_AP_START
{
    ULONG64 Crmd;
    ULONG64 Pwcl;
    ULONG64 Pwch;
    ULONG64 Stlbps;
    ULONG64 Tlbrehi;
    ULONG64 Tlbrentry;
    ULONG64 Pgdl;
    ULONG64 Pgdh;
    ULONG64 Asid;
    ULONG64 Pcr;
    ULONG64 Eentry;
    ULONG64 Sp;
    ULONG64 A0;
    ULONG64 Pc;
} LA_HAL_AP_START, *PLA_HAL_AP_START;

C_ASSERT(FIELD_OFFSET(LA_HAL_AP_START, Tlbrehi) == 0x20);
C_ASSERT(FIELD_OFFSET(LA_HAL_AP_START, Pcr) == 0x48);
C_ASSERT(FIELD_OFFSET(LA_HAL_AP_START, Pc) == 0x68);
C_ASSERT(LA_HAL_AP_PARAMETERS + sizeof(LA_HAL_AP_START) <= PAGE_SIZE);

extern UCHAR HalpLaApTrampoline[];
extern UCHAR HalpLaApTrampolineEnd[];
VOID FASTCALL KiIpiSend(_In_ KAFFINITY TargetSet, _In_ ULONG IpiRequest);

static ULONG HalpLaProcessorCore[MAXIMUM_PROCESSORS];
static volatile ULONG HalpLaStartedProcessors = 1;
static PUCHAR HalpLaApPage;
static PHYSICAL_ADDRESS HalpLaApPagePhysical;

static
ULONG
HalpLaCurrentCore(VOID)
{
    ULONG_PTR CpuId;

    __asm__ __volatile__("csrrd %0, 0x20" : "=r"(CpuId));
    return (ULONG)(CpuId & 0x1FF);
}

static
VOID
HalpLaMailSend(_In_ ULONG Core, _In_ ULONG Box, _In_ ULONG Data)
{
    HalpLaIocsrWrite64(LA_IOCSR_MAIL_SEND,
                       ((ULONG64)Data << 32) | LA_IOCSR_SEND_WAIT | ((ULONG64)Core << 16) | ((ULONG64)Box << 2));
}

static
VOID
HalpLaIpiSend(_In_ ULONG Core, _In_ ULONG Vector)
{
    HalpLaIocsrWrite32(LA_IOCSR_IPI_SEND, LA_IOCSR_SEND_WAIT | (Core << 16) | Vector);
}

VOID
HalpLaEnableIpi(VOID)
{
    ULONG Number = KeGetCurrentProcessorNumber();

    ASSERT(Number < MAXIMUM_PROCESSORS);
    HalpLaProcessorCore[Number] = HalpLaCurrentCore();
    HalpLaIocsrWrite32(LA_IOCSR_IPI_ENABLE, MAXULONG);
    HalpLaIocsrWrite32(LA_IOCSR_IPI_CLEAR, MAXULONG);
    KiLaSetInterruptEnabled(LA_HAL_INT_IPI, TRUE);
}

ULONG
HalpLaAcknowledgeIpi(VOID)
{
    ULONG Status = HalpLaIocsrRead32(LA_IOCSR_IPI_STATUS);

    if (Status)
        HalpLaIocsrWrite32(LA_IOCSR_IPI_CLEAR, Status);
    return Status;
}

VOID
NTAPI
HalRequestIpi(_In_ KAFFINITY TargetSet)
{
    ULONG Number;

    __asm__ __volatile__("dbar 0" ::: "memory");
    while (TargetSet)
    {
        BitScanForward64(&Number, TargetSet);
        TargetSet &= TargetSet - 1;
        if (Number < HalpLaStartedProcessors)
            HalpLaIpiSend(HalpLaProcessorCore[Number], LA_HAL_IPI_REQUEST_VECTOR);
    }
}

VOID
NTAPI
HalSendSoftwareInterrupt(
    _In_ KAFFINITY TargetSet,
    _In_ KIRQL Irql)
{
    KIRQL OldIrql = KeGetCurrentIrql();
    KAFFINITY Self;

    if (OldIrql < DISPATCH_LEVEL)
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    Self = (KAFFINITY)1 << KeGetCurrentProcessorNumber();
    if (TargetSet & Self)
        KiLaRequestSoftwareInterrupt(Irql);
    TargetSet &= ~Self;
    if (TargetSet)
        KiIpiSend(TargetSet, (Irql == APC_LEVEL) ? IPI_APC : IPI_DPC);
    if (OldIrql < DISPATCH_LEVEL)
        KeLowerIrql(OldIrql);
}

BOOLEAN
HalpLaQueryProcessorCore(_In_ ULONG Number, _Out_ PULONG Core)
{
    if (Number >= HalpLaStartedProcessors)
        return FALSE;
    *Core = HalpLaProcessorCore[Number];
    return TRUE;
}

static
BOOLEAN
HalpLaFindCore(_In_ ULONG Number, _Out_ PULONG Core)
{
    ULONG Index, Found = 0;

    for (Index = 0; Index < HalpLaPlatform.CoreCount; ++Index)
    {
        if (HalpLaPlatform.CoreId[Index] == HalpLaProcessorCore[0])
            continue;
        if (++Found == Number)
        {
            *Core = HalpLaPlatform.CoreId[Index];
            return TRUE;
        }
    }
    return FALSE;
}

BOOLEAN
NTAPI
HalStartNextProcessor(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PKPROCESSOR_STATE ProcessorState)
{
    PKSPECIAL_REGISTERS Registers = &ProcessorState->SpecialRegisters;
    SIZE_T Length = (SIZE_T)(HalpLaApTrampolineEnd - HalpLaApTrampoline);
    ULONG Number = HalpLaStartedProcessors, Core;
    PLA_HAL_AP_START Start;
    ULONG64 Tlbrehi;

    UNREFERENCED_PARAMETER(LoaderBlock);
    if (Number >= MAXIMUM_PROCESSORS || Length > LA_HAL_AP_PARAMETERS || !HalpLaFindCore(Number, &Core))
        return FALSE;

    if (!HalpLaApPage)
    {
        PHYSICAL_ADDRESS Low, High, Boundary;

        Low.QuadPart = 0;
        High.QuadPart = MAXULONG;
        Boundary.QuadPart = 0;
        HalpLaApPage = MmAllocateContiguousMemorySpecifyCache(PAGE_SIZE, Low, High, Boundary, MmCached);
        if (!HalpLaApPage)
        {
            DPRINT1("LA64 HAL start page allocation failed\n");
            return FALSE;
        }
        HalpLaApPagePhysical = MmGetPhysicalAddress(HalpLaApPage);
    }

    RtlZeroMemory(HalpLaApPage, PAGE_SIZE);
    RtlCopyMemory(HalpLaApPage, HalpLaApTrampoline, Length);
    Start = (PLA_HAL_AP_START)(HalpLaApPage + LA_HAL_AP_PARAMETERS);
    Start->Crmd = Registers->Crmd & ~7ULL;
    Start->Pwcl = Registers->Pwcl;
    Start->Pwch = Registers->Pwch;
    Start->Stlbps = Registers->Stlbps;
    __asm__ __volatile__("csrrd %0, 0x8e" : "=r"(Tlbrehi));
    Start->Tlbrehi = Tlbrehi;
    Start->Tlbrentry = Registers->Tlbrentry;
    Start->Pgdl = Registers->Pgdl;
    Start->Pgdh = Registers->Pgdh;
    Start->Asid = Registers->Asid;
    Start->Pcr = Registers->Save[0];
    Start->Eentry = Registers->Eentry;
    Start->Sp = ProcessorState->ContextFrame.Sp;
    Start->A0 = ProcessorState->ContextFrame.A0;
    Start->Pc = ProcessorState->ContextFrame.Pc;
    __asm__ __volatile__("dbar 0\n\tibar 0" ::: "memory");

    HalpLaProcessorCore[Number] = Core;
    HalpLaStartedProcessors = Number + 1;
    HalpLaMailSend(Core, 1, (ULONG)(HalpLaApPagePhysical.QuadPart >> 32));
    HalpLaMailSend(Core, 0, (ULONG)HalpLaApPagePhysical.QuadPart);
    HalpLaIpiSend(Core, LA_HAL_IPI_WAKE_VECTOR);
    return TRUE;
}
