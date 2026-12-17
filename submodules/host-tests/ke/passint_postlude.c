/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deterministic passive-interrupt rollback scenarios
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

static VOID RunOneQueuedDpc(void)
{
    KDPC *Dpc = LastQueuedDpc;
    PKDEFERRED_ROUTINE Routine;
    PVOID Context;

    if (Dpc == NULL || !Dpc->Queued) return;
    Dpc->Queued = FALSE;
    LastQueuedDpc = NULL;
    Routine = Dpc->DeferredRoutine;
    Context = Dpc->DeferredContext;
    ScenarioIrql = DISPATCH_LEVEL;
    Routine(Dpc, Context, NULL, NULL);
    ScenarioIrql = PASSIVE_LEVEL;
}

static VOID RunOneQueuedWorkItem(void)
{
    WORK_QUEUE_ITEM *WorkItem = LastQueuedWorkItem;
    PWORKER_THREAD_ROUTINE Routine;
    PVOID Context;

    if (WorkItem == NULL || !WorkItem->Queued) return;
    WorkItem->Queued = FALSE;
    LastQueuedWorkItem = NULL;
    WorkRuns++;
    Routine = WorkItem->Routine;
    Context = WorkItem->Context;
    ScenarioIrql = PASSIVE_LEVEL;
    Routine(Context);
}

static BOOLEAN KeRemoveQueueDpc(PKDPC Dpc)
{
    BOOLEAN WasQueued = Dpc->Queued != FALSE;
    RemoveDpcCalls++;
    if (WasQueued)
    {
        Dpc->Queued = FALSE;
        if (LastQueuedDpc == Dpc) LastQueuedDpc = NULL;
    }
    return WasQueued;
}

static VOID KeFlushQueuedDpcs(void)
{
    unsigned int Guard = 8;
    FlushDpcCalls++;
    while (LastQueuedDpc != NULL && Guard-- != 0) RunOneQueuedDpc();
}

static VOID ExWaitForRundownProtectionRelease(PEX_RUNDOWN_REF RunRef)
{
    unsigned int Guard = 16;
    RundownWaitCalls++;
    RunRef->RundownStarted = TRUE;
    while ((LastQueuedWorkItem != NULL || RunRef->Count != 0) && Guard-- != 0)
    {
        if (LastQueuedWorkItem != NULL)
        {
            RunOneQueuedWorkItem();
        }
        else
        {
            break;
        }
    }
    if (RunRef->Count != 0 || LastQueuedWorkItem != NULL) RundownWaitIncomplete = TRUE;
}

static BOOLEAN HalEnableSystemInterrupt(ULONG Vector, KIRQL Irql, KINTERRUPT_MODE InterruptMode)
{
    BOOLEAN IsLevel = FALSE;

    (void)Irql;
    (void)InterruptMode;
    EnableCalls++;
    if (InjectDispatchDuringEnable)
    {
        (void)KiDispatchPassiveInterrupt(Vector, &IsLevel);
        if (RunDpcDuringEnable) RunOneQueuedDpc();
    }
    return EnableResult;
}

static VOID HalDisableSystemInterrupt(ULONG Vector, KIRQL Irql)
{
    (void)Vector;
    (void)Irql;
    DisableCalls++;
}

static BOOLEAN NTAPI TestPassiveService(PKINTERRUPT Interrupt, PVOID Context)
{
    (void)Interrupt;
    (void)Context;
    ServiceRuns++;
    return FALSE;
}

static VOID ResetScenario(void)
{
    ScenarioIrql = PASSIVE_LEVEL;
    EnableResult = FALSE;
    InjectDispatchDuringEnable = FALSE;
    RunDpcDuringEnable = FALSE;
    EnableCalls = 0;
    DisableCalls = 0;
    RemoveDpcCalls = 0;
    FlushDpcCalls = 0;
    RundownWaitCalls = 0;
    RundownWaitIncomplete = FALSE;
    WorkRuns = 0;
    ServiceRuns = 0;
    LastAllocation = NULL;
    LastAllocationSize = 0;
    LastAllocationFreed = FALSE;
    LastQueuedDpc = NULL;
    LastQueuedWorkItem = NULL;
    KiPassiveInterruptList.Flink = &KiPassiveInterruptList;
    KiPassiveInterruptList.Blink = &KiPassiveInterruptList;
}

static int CheckRollbackScenario(const char *Name, int RunDpc, int ExpectService)
{
    KINTERRUPT Interrupt;
    BOOLEAN Connected;
    int Failures = 0;

    memset(&Interrupt, 0, sizeof(Interrupt));
    Interrupt.Vector = 4096;
    Interrupt.Irql = PASSIVE_LEVEL;
    Interrupt.Mode = Latched;
    Interrupt.ServiceRoutine = TestPassiveService;
    InjectDispatchDuringEnable = TRUE;
    RunDpcDuringEnable = RunDpc;

    Connected = KiConnectPassiveInterruptLocked(&Interrupt);
    if (Connected != FALSE)
    {
        printf("FAIL %s: connect unexpectedly succeeded\n", Name);
        Failures++;
    }
    if (!LastAllocationFreed)
    {
        printf("FAIL %s: rollback did not free its allocation in this model\n", Name);
        Failures++;
    }
    if (LastQueuedDpc != NULL)
    {
        printf("FAIL %s: embedded DPC remains queued after free\n", Name);
        Failures++;
    }
    if (LastQueuedWorkItem != NULL)
    {
        printf("FAIL %s: passive worker remains queued after free\n", Name);
        Failures++;
    }
    if (RunDpc && ServiceRuns != ExpectService)
    {
        printf("FAIL %s: service runs %d, expected %d before free\n", Name, ServiceRuns, ExpectService);
        Failures++;
    }
    if (!Failures)
    {
        if (RemoveDpcCalls == 1 && FlushDpcCalls == 1 && RundownWaitCalls == 1 && !RundownWaitIncomplete)
            printf("PASS %s: rollback cancels DPC, flushes it and waits for rundown before free\n", Name);
        else
        {
            printf("FAIL %s: cleanup counters remove=%d flush=%d wait=%d incomplete=%d\n",
                   Name, RemoveDpcCalls, FlushDpcCalls, RundownWaitCalls, RundownWaitIncomplete);
            Failures++;
        }
    }
    return Failures;
}

static int CheckSuccessfulConnect(void)
{
    KINTERRUPT Interrupt;
    BOOLEAN Connected;
    int Failures = 0;

    memset(&Interrupt, 0, sizeof(Interrupt));
    Interrupt.Vector = 4097;
    Interrupt.Irql = PASSIVE_LEVEL;
    Interrupt.Mode = Latched;
    Interrupt.ServiceRoutine = TestPassiveService;
    EnableResult = TRUE;

    Connected = KiConnectPassiveInterruptLocked(&Interrupt);
    if (!Connected || !Interrupt.Connected || LastAllocationFreed ||
        RemoveDpcCalls != 0 || FlushDpcCalls != 0 || RundownWaitCalls != 0)
    {
        printf("FAIL successful connect: connected=%d object=%d freed=%d remove=%d flush=%d wait=%d\n",
               Connected, Interrupt.Connected, LastAllocationFreed,
               RemoveDpcCalls, FlushDpcCalls, RundownWaitCalls);
        Failures++;
    }
    else
    {
        printf("PASS successful connect does not run rollback teardown\n");
    }
    return Failures;
}

int main(void)
{
    int Failures = 0;

    ResetScenario();
    Failures += CheckRollbackScenario("queued DPC during failed enable", FALSE, 0);

    ResetScenario();
    Failures += CheckRollbackScenario("running DPC and queued worker during failed enable", TRUE, 1);

    ResetScenario();
    Failures += CheckSuccessfulConnect();

    if (LastAllocation != NULL && !LastAllocationFreed)
        free(LastAllocation);

    if (Failures)
    {
        printf("ke.passive_connect_rollback: FAIL\n");
        return 1;
    }
    printf("PASS: passive-interrupt connect rollback retires DPCs and rundown references\n");
    return 0;
}
