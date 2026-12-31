/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A DPC queued by an interrupt while the processor finishes its DPC pass is not left waiting for the clock tick
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/dpcobj.c"
#include <hostrt.h>

PKPRCB KiProcessorBlock[KE_MAXIMUM_PROCESSORS];
BOOLEAN SmpDbgEnabled;
volatile LONG EtwpKernelLoggerId;
ULONG NTAPI KiLegacyProcessorNumber(ULONG Number) { return Number; }
VOID SmpDbgRemoteDpc(ULONG Target, ULONG Source) { (void)Target; (void)Source; }

static KIPCR Pcr;
static KDPC First, Late;
static volatile LONG Ran[2], SoftwareInterrupts, WindowOpen;
static BOOLEAN InjectAtWindow;

VOID HostIntrinsic_disable(VOID)
{
    /* Interrupts are still on until this point of KiRetireDpcList: the processor can take one here */
    if (InjectAtWindow && WindowOpen)
    {
        WindowOpen = FALSE;
        HOST_CHECK(KeInsertQueueDpc(&Late, NULL, NULL));
    }
}

VOID FASTCALL HalRequestSoftwareInterrupt(KIRQL Irql)
{
    HOST_CHECK(Irql == DISPATCH_LEVEL);
    SoftwareInterrupts++;
}

VOID FASTCALL KiIpiSend(KAFFINITY TargetSet, ULONG IpiRequest)
{
    HostFail("a DPC queued on the current processor sent an IPI");
}

VOID NTAPI (KiIpiSendProcessor)(ULONG Processor, ULONG Request)
{
    (void)Processor;
    (void)Request;
    HostFail("a DPC queued on the current processor sent an IPI");
}

static VOID NTAPI FirstRoutine(PKDPC Dpc, PVOID Context, PVOID Argument1, PVOID Argument2)
{
    (void)Dpc; (void)Context; (void)Argument1; (void)Argument2;
    Ran[0]++;
    WindowOpen = TRUE;
}

static VOID NTAPI LateRoutine(PKDPC Dpc, PVOID Context, PVOID Argument1, PVOID Argument2)
{
    (void)Dpc; (void)Context; (void)Argument1; (void)Argument2;
    Ran[1]++;
}

static VOID Reset(VOID)
{
    PKPRCB Prcb = &Pcr.Prcb;
    ULONG i;

    memset(&Pcr, 0, sizeof(Pcr));
    Pcr.Self = (PVOID)&Pcr;
    Pcr.CurrentPrcb = Prcb;
    Prcb->Number = 0;
    Prcb->MaximumDpcQueueDepth = 4;
    Prcb->MinimumDpcRate = 3;
    for (i = 0; i < 2; i++)
    {
        Prcb->DpcData[i].DpcList.ListHead.Next = NULL;
        Prcb->DpcData[i].DpcList.LastEntry = &Prcb->DpcData[i].DpcList.ListHead;
    }
    KeNumberProcessors = 1;
    KiProcessorBlock[0] = Prcb;
    HostUseProcessorBlock(&Pcr);
    KeInitializeDpc(&First, FirstRoutine, NULL);
    KeInitializeDpc(&Late, LateRoutine, NULL);
    Ran[0] = Ran[1] = SoftwareInterrupts = WindowOpen = 0;
}

static VOID DispatchInterrupt(VOID)
{
    PKPRCB Prcb = KeGetCurrentPrcb();

    HOST_CHECK(KiIsDpcInterruptRequested(Prcb));
    KfRaiseIrql(DISPATCH_LEVEL);
    KiRetireDpcList(Prcb);
    KeLowerIrql(PASSIVE_LEVEL);
}

int main(void)
{
    PKPRCB Prcb;

    Reset();
    Prcb = KeGetCurrentPrcb();
    HOST_CHECK(KeInsertQueueDpc(&First, NULL, NULL));
    HOST_CHECK(SoftwareInterrupts == 1);
    InjectAtWindow = TRUE;
    DispatchInterrupt();
    HOST_CHECK(Ran[0] == 1);

    /* The DPC the interrupt queued as the pass ended either ran, or its interrupt is pending: it never waits for the tick */
    HOST_CHECK_MSG(Prcb->DpcData[DPC_NORMAL].DpcQueueDepth == 0 || KiIsDpcInterruptRequested(Prcb),
                   "DPC left queued with no interrupt requested (depth %ld, ran %ld)",
                   (long)Prcb->DpcData[DPC_NORMAL].DpcQueueDepth, (long)Ran[1]);
    if (Prcb->DpcData[DPC_NORMAL].DpcQueueDepth != 0)
    {
        DispatchInterrupt();
    }
    HOST_CHECK(Ran[1] == 1);
    HOST_CHECK(Prcb->DpcData[DPC_NORMAL].DpcQueueDepth == 0);
    HOST_CHECK(!Prcb->DpcRoutineActive);

    /* No DPC in the window: nothing is requested afterwards */
    Reset();
    Prcb = KeGetCurrentPrcb();
    InjectAtWindow = FALSE;
    HOST_CHECK(KeInsertQueueDpc(&First, NULL, NULL));
    DispatchInterrupt();
    HOST_CHECK(Ran[0] == 1 && Ran[1] == 0);
    HOST_CHECK(!KiIsDpcInterruptRequested(Prcb));
    HOST_CHECK(Prcb->DpcData[DPC_NORMAL].DpcQueueDepth == 0);

    return HOST_CHECK_DONE();
}
