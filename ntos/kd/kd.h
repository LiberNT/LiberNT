/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Kernel debugger I/O provider declarations
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once
#include <cportlib/cportlib.h>

#define KDP_BOOT_PHASE_BUSES 2

#define KDP_BOOT_PHASE_SYSTEM_ROOT 6

typedef struct _KDP_PROVIDER KDP_PROVIDER, *PKDP_PROVIDER;

/* Called in every boot phase, until it fails. Once it can print it sets Print and links itself. */
typedef NTSTATUS NTAPI KDP_PROVIDER_START(_Inout_ PKDP_PROVIDER Provider, _In_ ULONG BootPhase);
typedef VOID NTAPI KDP_PROVIDER_PRINT(_In_ PCCH String, _In_ ULONG Length);

/* One way out for the debug output: the screen, a serial line, the network */
struct _KDP_PROVIDER
{
    KDP_PROVIDER_PRINT *Print;
    KDP_PROVIDER_START *Start;
    LIST_ENTRY Link;
    NTSTATUS StartStatus;
};

extern PCONTEXT KdpReportedContext;

extern KPROCESSOR_MODE KdpReportedMode;

extern BOOLEAN KdpReportedFirstChance;

#ifdef KDBG
#define KdpKdbgInit KdbInitialize
#endif

#define KdScreen    0

#ifdef KDBG

#define KdMax       4
#else
#define KdMax       3
#endif

/* The ways out the boot options asked for */
typedef union _KDP_DEBUG_MODE
{
    ULONG Value;
    struct
    {
        ULONG Screen : 1;
        ULONG Serial : 1;
        ULONG File : 1;
        ULONG Net : 1;
    };
} KDP_DEBUG_MODE;

extern KDP_DEBUG_MODE KdpDebugMode;

/* The line of the serial provider. Number 0 is a port found by its address. */
extern CPPORT KdpSerialPort;
extern ULONG KdpSerialPortNumber;

/* All providers, and the list of those that print */
extern KDP_PROVIDER KdpProviderTable[KdMax];
extern LIST_ENTRY KdProviders;

NTSTATUS
NTAPI
KdpSerialInit(
    _Inout_ PKDP_PROVIDER Provider,
    _In_ ULONG BootPhase);

VOID
KdpInfoInitialize(
    _In_ struct _LOADER_PARAMETER_BLOCK *LoaderBlock);

ULONG
NTAPI
KdpInfoState(VOID);

SIZE_T
KdIoReadLine(
    _Out_ PCHAR Buffer,
    _In_ SIZE_T Size);

VOID
KdpNetDisplayStatus(VOID);

BOOLEAN
KdpNetGetByte(
    _Out_ PUCHAR Byte);

NTSTATUS
NTAPI
KdpNetInit(
    _Inout_ PKDP_PROVIDER Provider,
    _In_ ULONG BootPhase);

BOOLEAN
KdpNetPollBreakIn(VOID);

BOOLEAN
KdpNetQueryAttached(
    _Out_opt_ PULONG Columns,
    _Out_opt_ PULONG Rows);

BOOLEAN
KdpNetIsReady(VOID);

VOID
KdpNetSleep(
    _In_ BOOLEAN Restore);

VOID
KdpNetSendCommand(
    _In_ PCSTR Command);

VOID
__cdecl
KdIoPrintf(
    _In_ PCSTR Format,
    ...);

VOID
KdIoPuts(
    _In_ PCSTR String);

BOOLEAN
NTAPI
KdbpAcquireLock(
    _In_ PKSPIN_LOCK SpinLock,
    _Out_ PKIRQL OldIrql);

VOID
NTAPI
KdbpReleaseLock(
    _In_ PKSPIN_LOCK SpinLock,
    _In_ KIRQL OldIrql,
    _In_ BOOLEAN LockAcquired);

NTSTATUS
NTAPI
KdpInitializeProviders(
    _In_ ULONG BootPhase);

VOID
NTAPI
KdpSelectDebugMode(
    _In_opt_ struct _LOADER_PARAMETER_BLOCK *LoaderBlock);

BOOLEAN
KdpScreenAcquire(VOID);

VOID
KdpScreenEnterBugCheck(
    _In_ BOOLEAN FollowPrints);

BOOLEAN
KdpScreenEnterStop(
    _In_ BOOLEAN Requested);

VOID
KdpScreenHoldOutput(
    _In_ BOOLEAN Hold);

NTSTATUS
NTAPI
KdpScreenInit(
    _Inout_ PKDP_PROVIDER Provider,
    _In_ ULONG BootPhase);

VOID
KdpScreenRelease(
    _In_ BOOLEAN DisplayAcquired);

ULONG
NTAPI
KdpInfoQuery(
    _In_ ULONG Class,
    _In_ ULONG Offset,
    _Out_writes_bytes_(Size) PUCHAR Buffer,
    _In_ ULONG Size,
    _Out_ PULONG Total);

VOID
KdpNetSendBytes(
    _In_reads_bytes_(Length) PCCH Buffer,
    _In_ ULONG Length);

VOID
NTAPI
KdpProvidersPrint(
    _In_reads_bytes_(Length) PCCH String,
    _In_ ULONG Length);
