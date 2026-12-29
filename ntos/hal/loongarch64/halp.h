/*
 * PROJECT:     LiberNT LoongArch64 HAL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Private LoongArch64 HAL declarations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ndk/ketypes.h>

#define LA_HAL_MAXIMUM_INCREMENT 156250UL
#define LA_HAL_MINIMUM_INCREMENT 10000UL
#define LA_HAL_CPUCFG_CONSTANT_TIMER (1UL << 14)
#define LA_HAL_TCFG_ENABLE 1ULL
#define LA_HAL_TCFG_PERIODIC 2ULL
#define LA_HAL_TCFG_QUANTUM 4ULL

typedef enum _LA_HAL_FAILURE
{
    LaHalNoFailure,
    LaHalInvalidBootPhase,
    LaHalNoConstantTimer,
    LaHalInvalidTimerFrequency,
    LaHalTimerTooNarrow
} LA_HAL_FAILURE;

extern volatile ULONG HalpLaInitializationPhase;
extern volatile LA_HAL_FAILURE HalpLaInitializationFailure;
extern ULONG HalpLaCurrentTimeIncrement;

VOID FASTCALL KeUpdateSystemTime(_In_ PKTRAP_FRAME TrapFrame, _In_ ULONG Increment, _In_ KIRQL Irql);
VOID NTAPI KeUpdateRunTime(_In_ PKTRAP_FRAME TrapFrame, _In_ KIRQL Irql);
VOID NTAPI KeProfileInterruptWithSource(_In_ PKTRAP_FRAME TrapFrame, _In_ KPROFILE_SOURCE Source);
VOID NTAPI KeSetTimeIncrement(_In_ ULONG MaximumIncrement, _In_ ULONG MinimumIncrement);
VOID NTAPI KiLaRequestSoftwareInterrupt(_In_ KIRQL Irql);
VOID NTAPI KiLaClearSoftwareInterrupt(_In_ KIRQL Irql);
DECLSPEC_NORETURN VOID NTAPI KiLaUnimplemented(_In_ const CHAR *Routine);

ULONG HalpLaCpuConfig(_In_ ULONG Index);
ULONG64 HalpLaReadCounter(VOID);
ULONG64 HalpLaCounterFrequency(VOID);
LA_HAL_FAILURE HalpLaInitializeClock(VOID);
VOID HalpLaStartClock(VOID);
BOOLEAN NTAPI HalpLaGetPciBusRange(_Out_ PULONG FirstBus, _Out_ PULONG LastBus);
BOOLEAN HalpLaPciDmaCoherent(VOID);
VOID NTAPI KiLaSetInterruptEnabled(_In_ ULONG Mask, _In_ BOOLEAN Enable);

#define LA_HAL_INT_TI 0x0800UL
#define LA_HAL_INT_IPI 0x1000UL

#define LA_PCH_PIC_REGISTER_SPAN 0x400
#define LA_PCH_PIC_MAX_INPUTS 64
#define LA_HAL_DEVICE_IRQL SYNCH_LEVEL

#define LA_HAL_MAXIMUM_CORES 64

static inline
ULONG64
HalpLaIocsrRead64(_In_ ULONG Offset)
{
    ULONG64 Value;

    __asm__ __volatile__("iocsrrd.d %0, %1" : "=r"(Value) : "r"((ULONG_PTR)Offset) : "memory");
    return Value;
}

static inline
ULONG
HalpLaIocsrRead32(_In_ ULONG Offset)
{
    ULONG_PTR Value;

    __asm__ __volatile__("iocsrrd.w %0, %1" : "=r"(Value) : "r"((ULONG_PTR)Offset) : "memory");
    return (ULONG)Value;
}

static inline
VOID
HalpLaIocsrWrite64(_In_ ULONG Offset, _In_ ULONG64 Value)
{
    __asm__ __volatile__("iocsrwr.d %0, %1" :: "r"(Value), "r"((ULONG_PTR)Offset) : "memory");
}

static inline
VOID
HalpLaIocsrWrite32(_In_ ULONG Offset, _In_ ULONG Value)
{
    __asm__ __volatile__("iocsrwr.w %0, %1" :: "r"((ULONG_PTR)Value), "r"((ULONG_PTR)Offset) : "memory");
}

typedef struct _LA_HAL_PLATFORM
{
    BOOLEAN EcamPresent;
    BOOLEAN PchPicPresent;
    BOOLEAN EioPresent;
    UCHAR EioCascade;
    UCHAR StartBus;
    UCHAR EndBus;
    USHORT PchPicSize;
    ULONG GsiBase;
    ULONG GsiCount;
    ULONG64 EcamBase;
    ULONG64 PchPicBase;
    ULONG CoreCount;
    ULONG CoreId[LA_HAL_MAXIMUM_CORES];
} LA_HAL_PLATFORM;

extern LA_HAL_PLATFORM HalpLaPlatform;

VOID HalpLaInitializeAcpi(_In_ PLOADER_PARAMETER_BLOCK LoaderBlock);
BOOLEAN HalpLaInitializeInterrupts(VOID);
VOID HalpLaEnableIpi(VOID);
ULONG HalpLaAcknowledgeIpi(VOID);
BOOLEAN HalpLaQueryProcessorCore(_In_ ULONG Number, _Out_ PULONG Core);
BOOLEAN HalpLaGsiValid(_In_ ULONG Gsi);
VOID HalpLaSetGsiPolarity(_In_ ULONG Gsi, _In_ BOOLEAN ActiveLow);
NTSTATUS NTAPI HaliInitPnpDriver(VOID);
PDMA_ADAPTER NTAPI HalpLaGetDmaAdapter(_In_ PVOID Context, _In_ PDEVICE_DESCRIPTION DeviceDescription,
                                  _Out_ PULONG NumberOfMapRegisters);
