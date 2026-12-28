/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The DC21x4 hang detection and transmit recovery worker must tolerate PASSIVE_LEVEL
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * MiniportCheckForHangEx runs at IRQL <= DISPATCH_LEVEL and the NDIS I/O work
 * item routine runs at IRQL = PASSIVE_LEVEL, so neither may use the DPR spin
 * lock variants: those require the caller to be at DISPATCH_LEVEL already
 * (asserted in ntos/ke/lockprim.c, enforced as Driver Verifier rule 0x120015).
 * The host runtime applies the same check to KeAcquireSpinLockAtDpcLevel, so
 * invoking either path here at PASSIVE_LEVEL fails unless the driver uses the
 * raising spin lock variants.
 */

#include <ndis.h>

static VOID WritePort(PULONG Port, ULONG Value);
static VOID ReadPort(PULONG Port, PULONG Value);

#undef NdisRawReadPortUlong
#undef NdisRawWritePortUlong
#define NdisRawReadPortUlong(Port, Value) ReadPort((Port), (Value))
#define NdisRawWritePortUlong(Port, Value) WritePort((Port), (Value))
#include "drivers/network/dd/dc21x4/dc21x4.h"
#include <debug.h>
#include "dc21x4_hang_code.h"
#include <hostrt.h>

static DC21X4_ADAPTER Adapter;
static ULONG CsrImage[0x80 / sizeof(ULONG)]; /* CSR0..CSR15 at 8-byte stride, ending at DcCsr15_SiaGeneral = 0x78 */
static NDIS_IO_WORKITEM_ROUTINE RecoveryRoutine;
static PVOID RecoveryContext;
static ULONG RecoveryQueues;

static VOID WritePort(PULONG Port, ULONG Value)
{
    ULONG Index = (ULONG)((PUCHAR)Port - (PUCHAR)CsrImage) / sizeof(ULONG);
    HOST_CHECK((PUCHAR)Port >= (PUCHAR)CsrImage && Index < RTL_NUMBER_OF(CsrImage));
    CsrImage[Index] = Value;
}

static VOID ReadPort(PULONG Port, PULONG Value)
{
    ULONG Index = (ULONG)((PUCHAR)Port - (PUCHAR)CsrImage) / sizeof(ULONG);
    HOST_CHECK((PUCHAR)Port >= (PUCHAR)CsrImage && Index < RTL_NUMBER_OF(CsrImage));
    *Value = CsrImage[Index];
}

VOID NTAPI NdisQueueIoWorkItem(NDIS_HANDLE WorkItem, NDIS_IO_WORKITEM_ROUTINE Routine, PVOID Context)
{
    HOST_CHECK(WorkItem == Adapter.TxRecoveryWorkItem);
    RecoveryRoutine = Routine;
    RecoveryContext = Context;
    RecoveryQueues++;
}

VOID DcStopTxRxProcess(PDC21X4_ADAPTER StopAdapter)
{
    HOST_CHECK(StopAdapter == &Adapter);
}

int main(void)
{
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(CsrImage, sizeof(CsrImage));
    Adapter.IoBase = (PUCHAR)CsrImage;
    Adapter.Flags = DC_ACTIVE;
    Adapter.TxRecoveryWorkItem = (NDIS_HANDLE)(ULONG_PTR)0x3000;
    Adapter.AdapterHandle = (NDIS_HANDLE)(ULONG_PTR)0x4000;

    /* A transmit in flight: the hang check inspects the completion counter */
    Adapter.TcbSlots = 0;
    Adapter.TcbCompleted = 7;
    Adapter.LastTcbCompleted = 7;

    /* MiniportCheckForHangEx may run at any IRQL up to DISPATCH_LEVEL */
    HostIrql = PASSIVE_LEVEL;
    HOST_CHECK(DcCheckForHang(&Adapter) == FALSE);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);

    /* A stuck counter requests the recovery work item */
    HOST_CHECK(RecoveryQueues == 1 && RecoveryRoutine != NULL);

    /* The work item routine itself runs at PASSIVE_LEVEL */
    HostIrql = PASSIVE_LEVEL;
    RecoveryRoutine(RecoveryContext, Adapter.TxRecoveryWorkItem);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);

    /* A progressing counter reports no hang */
    RecoveryQueues = 0;
    Adapter.TcbCompleted = 9;
    HOST_CHECK(DcCheckForHang(&Adapter) == FALSE);
    HOST_CHECK(RecoveryQueues == 0);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);

    return HOST_CHECK_DONE();
}
