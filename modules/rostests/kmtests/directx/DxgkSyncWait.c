/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Monitored-fence CPU wait registry contract tests
 */

#include <kmt_test.h>
#include "sync_wait_core.h"
#include "device_fault_core.h"

#define DXGK_SYNC_WAIT_TEST_TIMEOUT_SECONDS 10

typedef struct _DXGK_SYNC_WAIT_TEST_CONTEXT
{
    volatile LONG CompletionCount;
    NTSTATUS CompletionStatus;
    NTSTATUS RequestCompletionStatus;
    KIRQL CompletionIrql;
    NTSTATUS AdmissionStatus;
    KIRQL AdmissionIrql;
    volatile LONG *CompletionSequenceCounter;
    LONG CompletionOrder;
} DXGK_SYNC_WAIT_TEST_CONTEXT, *PDXGK_SYNC_WAIT_TEST_CONTEXT;

typedef struct _DXGK_SYNC_WAIT_DPC_CONTEXT
{
    KDPC Dpc;
    KEVENT DoneEvent;
    PDXGK_SYNC_WAIT_CORE_REGISTRY Registry;
    DXGK_SYNC_WAIT_CORE_UPDATE Update;
    NTSTATUS Status;
} DXGK_SYNC_WAIT_DPC_CONTEXT, *PDXGK_SYNC_WAIT_DPC_CONTEXT;

static VOID NTAPI DxgkSyncWaitTestComplete(_Inout_ PDXGK_SYNC_WAIT_CORE_REQUEST Request, _In_ NTSTATUS Status, _In_opt_ PVOID Context)
{
    PDXGK_SYNC_WAIT_TEST_CONTEXT TestContext = Context;

    TestContext->CompletionStatus = Status;
    TestContext->RequestCompletionStatus = Request->CompletionStatus;
    TestContext->CompletionIrql = KeGetCurrentIrql();
    if (TestContext->CompletionSequenceCounter != NULL)
        TestContext->CompletionOrder = InterlockedIncrement(TestContext->CompletionSequenceCounter);
    InterlockedIncrement(&TestContext->CompletionCount);
}

static NTSTATUS NTAPI DxgkSyncWaitTestAdmission(_In_ PDXGK_SYNC_WAIT_CORE_REQUEST Request, _In_opt_ PVOID Context)
{
    PDXGK_SYNC_WAIT_TEST_CONTEXT TestContext = Context;

    UNREFERENCED_PARAMETER(Request);
    TestContext->AdmissionIrql = KeGetCurrentIrql();
    return TestContext->AdmissionStatus;
}

static NTSTATUS NTAPI DxgkSyncWaitTestPublishAdmission(_In_opt_ PVOID Context)
{
    PDXGK_SYNC_WAIT_TEST_CONTEXT TestContext = Context;

    TestContext->AdmissionIrql = KeGetCurrentIrql();
    return TestContext->AdmissionStatus;
}

static VOID NTAPI DxgkSyncWaitTestDpc(_In_ PKDPC Dpc, _In_opt_ PVOID DeferredContext, _In_opt_ PVOID SystemArgument1, _In_opt_ PVOID SystemArgument2)
{
    PDXGK_SYNC_WAIT_DPC_CONTEXT Context = DeferredContext;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);
    Context->Status = DxgkSyncWaitCorePublishBatch(Context->Registry, &Context->Update, 1, FALSE, NULL, NULL);
    KeSetEvent(&Context->DoneEvent, IO_NO_INCREMENT, FALSE);
}

static VOID DxgkSyncWaitTestInitializeContext(_Out_ PDXGK_SYNC_WAIT_TEST_CONTEXT Context)
{
    RtlZeroMemory(Context, sizeof(*Context));
    Context->AdmissionStatus = STATUS_SUCCESS;
}

static VOID DxgkSyncWaitTestInitializeTarget(_Out_ PDXGK_SYNC_WAIT_CORE_TARGET Target, _In_ PVOID Object, _In_ volatile LONG64 *FenceValue, _In_ UINT64 TargetValue)
{
    Target->Object = Object;
    Target->FenceValue = FenceValue;
    Target->TargetValue = TargetValue;
}

static VOID DxgkSyncWaitTestInitializeUpdate(_Out_ PDXGK_SYNC_WAIT_CORE_UPDATE Update, _In_ PVOID Object, _In_ volatile LONG64 *FenceValue, _In_opt_ volatile UINT64 *PublishedValue, _In_ UINT64 NewValue)
{
    Update->Object = Object;
    Update->FenceValue = FenceValue;
    Update->PublishedValue = PublishedValue;
    Update->NewValue = NewValue;
}

static NTSTATUS DxgkSyncWaitTestWaitForEvent(_In_ PKEVENT Event)
{
    LARGE_INTEGER Timeout;

    Timeout.QuadPart = -10LL * 1000LL * 1000LL * DXGK_SYNC_WAIT_TEST_TIMEOUT_SECONDS;
    return KeWaitForSingleObject(Event, Executive, KernelMode, FALSE, &Timeout);
}

static VOID DxgkSyncWaitTestWaitAllAtomicBatch(VOID)
{
    DXGK_SYNC_WAIT_CORE_REGISTRY Registry;
    DXGK_SYNC_WAIT_CORE_REQUEST Request;
    DXGK_SYNC_WAIT_CORE_TARGET Targets[2];
    DXGK_SYNC_WAIT_CORE_UPDATE Updates[2];
    DXGK_SYNC_WAIT_TEST_CONTEXT Context;
    volatile LONG64 FenceValues[2] = { 0, 0 };
    volatile UINT64 PublishedValues[2] = { 0, 0 };
    ULONG Objects[2] = { 1, 2 };
    NTSTATUS Status;

    DxgkSyncWaitCoreInitializeRegistry(&Registry);
    DxgkSyncWaitTestInitializeContext(&Context);
    DxgkSyncWaitTestInitializeTarget(&Targets[0], &Objects[0], &FenceValues[0], 1);
    DxgkSyncWaitTestInitializeTarget(&Targets[1], &Objects[1], &FenceValues[1], 1);
    DxgkSyncWaitCoreInitializeRequest(&Request, Targets, RTL_NUMBER_OF(Targets), FALSE, DxgkSyncWaitTestAdmission, DxgkSyncWaitTestComplete, &Context);
    Status = DxgkSyncWaitCoreRegister(&Registry, &Request);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(Context.CompletionCount, 0);
    ok_eq_ulong(Context.AdmissionIrql, DISPATCH_LEVEL);
    DxgkSyncWaitTestInitializeUpdate(&Updates[0], &Objects[0], &FenceValues[0], &PublishedValues[0], 1);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Updates[0], 1, FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(Context.CompletionCount, 0);
    ok(FenceValues[0] == 1 && PublishedValues[0] == 1, "first fence did not publish atomically\n");
    DxgkSyncWaitTestInitializeUpdate(&Updates[0], &Objects[0], &FenceValues[0], &PublishedValues[0], 2);
    DxgkSyncWaitTestInitializeUpdate(&Updates[1], &Objects[1], &FenceValues[1], &PublishedValues[1], 1);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, Updates, RTL_NUMBER_OF(Updates), FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(Context.CompletionCount, 1);
    ok_eq_hex(Context.CompletionStatus, STATUS_SUCCESS);
    ok_eq_hex(Context.RequestCompletionStatus, STATUS_SUCCESS);
    ok(FenceValues[0] == 2 && FenceValues[1] == 1, "batch fence values are %I64d and %I64d\n", FenceValues[0], FenceValues[1]);
    ok(PublishedValues[0] == 2 && PublishedValues[1] == 1, "batch published values are %I64u and %I64u\n", PublishedValues[0], PublishedValues[1]);
    ok_bool_true(DxgkSyncWaitCoreIsEmpty(&Registry), "WaitAll completion removes request");

    /*
     * A monitored fence only moves forward unless the caller asks for a rewind.
     *
     * This used to skip the update and still return SUCCESS, so a caller that
     * signalled backwards was told the signal had taken effect while the value
     * never moved -- and it could not tell, because the fence reads back as
     * whatever it already was.  Win11 returns STATUS_INVALID_PARAMETER; a
     * differential run against it is what surfaced this, since every assertion
     * on this side passed either way.
     */
    DxgkSyncWaitTestInitializeUpdate(&Updates[0], &Objects[0], &FenceValues[0], &PublishedValues[0], 1);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Updates[0], 1, FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok(FenceValues[0] == 2 && PublishedValues[0] == 2,
       "a refused rewind moved the fence to %I64d/%I64u\n", FenceValues[0], PublishedValues[0]);

    /* Signalling the value it already holds is a rewind too: it does not move
     * forward, so it does not satisfy anything waiting for progress. */
    DxgkSyncWaitTestInitializeUpdate(&Updates[0], &Objects[0], &FenceValues[0], &PublishedValues[0], 2);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Updates[0], 1, FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    /* With permission it rewinds, and both the kernel value and the page the
     * caller reads move together. */
    DxgkSyncWaitTestInitializeUpdate(&Updates[0], &Objects[0], &FenceValues[0], &PublishedValues[0], 1);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Updates[0], 1, TRUE, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(FenceValues[0] == 1 && PublishedValues[0] == 1,
       "permitted rewind left %I64d/%I64u\n", FenceValues[0], PublishedValues[0]);

    /*
     * A refused batch must not have applied part of itself.  Here the first
     * entry moves forward and the second rewinds: the whole batch is rejected,
     * so the *first* one must not have landed either.
     */
    DxgkSyncWaitTestInitializeUpdate(&Updates[0], &Objects[0], &FenceValues[0], &PublishedValues[0], 9);
    DxgkSyncWaitTestInitializeUpdate(&Updates[1], &Objects[1], &FenceValues[1], &PublishedValues[1], 1);
    FenceValues[1] = 5; PublishedValues[1] = 5;
    Status = DxgkSyncWaitCorePublishBatch(&Registry, Updates, RTL_NUMBER_OF(Updates), FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok(FenceValues[0] == 1 && PublishedValues[0] == 1,
       "a refused batch applied its first entry: %I64d/%I64u\n", FenceValues[0], PublishedValues[0]);
    ok(FenceValues[1] == 5 && PublishedValues[1] == 5,
       "a refused batch disturbed its second entry: %I64d/%I64u\n", FenceValues[1], PublishedValues[1]);
}

static VOID DxgkSyncWaitTestWaitAnyAndImmediate(VOID)
{
    DXGK_SYNC_WAIT_CORE_REGISTRY Registry;
    DXGK_SYNC_WAIT_CORE_REQUEST WaitAnyRequest;
    DXGK_SYNC_WAIT_CORE_REQUEST ImmediateRequest;
    DXGK_SYNC_WAIT_CORE_TARGET Targets[2];
    DXGK_SYNC_WAIT_CORE_UPDATE Update;
    DXGK_SYNC_WAIT_TEST_CONTEXT WaitAnyContext;
    DXGK_SYNC_WAIT_TEST_CONTEXT ImmediateContext;
    volatile LONG64 FenceValues[2] = { 0, 0 };
    ULONG Objects[2] = { 3, 4 };
    NTSTATUS Status;

    DxgkSyncWaitCoreInitializeRegistry(&Registry);
    DxgkSyncWaitTestInitializeContext(&WaitAnyContext);
    DxgkSyncWaitTestInitializeTarget(&Targets[0], &Objects[0], &FenceValues[0], 10);
    DxgkSyncWaitTestInitializeTarget(&Targets[1], &Objects[1], &FenceValues[1], 20);
    DxgkSyncWaitCoreInitializeRequest(&WaitAnyRequest, Targets, RTL_NUMBER_OF(Targets), TRUE, NULL, DxgkSyncWaitTestComplete, &WaitAnyContext);
    Status = DxgkSyncWaitCoreRegister(&Registry, &WaitAnyRequest);
    ok_eq_hex(Status, STATUS_SUCCESS);
    DxgkSyncWaitTestInitializeUpdate(&Update, &Objects[1], &FenceValues[1], NULL, 20);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(WaitAnyContext.CompletionCount, 1);
    ok_eq_hex(WaitAnyContext.CompletionStatus, STATUS_SUCCESS);

    DxgkSyncWaitTestInitializeContext(&ImmediateContext);
    DxgkSyncWaitTestInitializeTarget(&Targets[0], &Objects[0], &FenceValues[0], 0);
    DxgkSyncWaitCoreInitializeRequest(&ImmediateRequest, Targets, 1, FALSE, NULL, DxgkSyncWaitTestComplete, &ImmediateContext);
    Status = DxgkSyncWaitCoreRegister(&Registry, &ImmediateRequest);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(ImmediateContext.CompletionCount, 1);
    ok_eq_hex(ImmediateContext.CompletionStatus, STATUS_SUCCESS);
    ok_bool_true(DxgkSyncWaitCoreIsEmpty(&Registry), "WaitAny and immediate requests drain");
}

static VOID DxgkSyncWaitTestAdmissionAndRewind(VOID)
{
    DXGK_SYNC_WAIT_CORE_REGISTRY Registry;
    DXGK_SYNC_WAIT_CORE_REQUEST Request;
    DXGK_SYNC_WAIT_CORE_TARGET Target;
    DXGK_SYNC_WAIT_CORE_UPDATE Updates[2];
    DXGK_SYNC_WAIT_TEST_CONTEXT Context;
    volatile LONG64 FenceValues[2] = { 10, 20 };
    volatile UINT64 PublishedValues[2] = { 10, 20 };
    ULONG Objects[2] = { 5, 6 };
    NTSTATUS Status;

    DxgkSyncWaitCoreInitializeRegistry(&Registry);
    DxgkSyncWaitTestInitializeContext(&Context);
    Context.AdmissionStatus = STATUS_ACCESS_DENIED;
    DxgkSyncWaitTestInitializeTarget(&Target, &Objects[0], &FenceValues[0], 100);
    DxgkSyncWaitCoreInitializeRequest(&Request, &Target, 1, FALSE, DxgkSyncWaitTestAdmission, DxgkSyncWaitTestComplete, &Context);
    Status = DxgkSyncWaitCoreRegister(&Registry, &Request);
    ok_eq_hex(Status, STATUS_ACCESS_DENIED);
    ok_eq_long(Context.CompletionCount, 0);
    ok_eq_ulong(Context.AdmissionIrql, DISPATCH_LEVEL);
    ok_bool_true(DxgkSyncWaitCoreIsEmpty(&Registry), "rejected request was not linked");

    DxgkSyncWaitTestInitializeUpdate(&Updates[0], &Objects[0], &FenceValues[0], &PublishedValues[0], 30);
    DxgkSyncWaitTestInitializeUpdate(&Updates[1], &Objects[1], &FenceValues[1], &PublishedValues[1], 40);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, Updates, RTL_NUMBER_OF(Updates), FALSE, DxgkSyncWaitTestPublishAdmission, &Context);
    ok_eq_hex(Status, STATUS_ACCESS_DENIED);
    ok(FenceValues[0] == 10 && FenceValues[1] == 20, "rejected batch mutated fences\n");
    ok(PublishedValues[0] == 10 && PublishedValues[1] == 20, "rejected batch mutated published pages\n");

    Context.AdmissionStatus = STATUS_SUCCESS;
    Updates[0].NewValue = 5;
    Updates[1].NewValue = 15;
    /*
     * Re-measured against Win11: a disallowed rewind is *refused*, not dropped.
     * This assertion used to expect SUCCESS with the values left alone, which
     * is what this kernel did and what a caller could not distinguish from its
     * signal having been applied.
     */
    Status = DxgkSyncWaitCorePublishBatch(&Registry, Updates, RTL_NUMBER_OF(Updates), FALSE, DxgkSyncWaitTestPublishAdmission, &Context);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok(FenceValues[0] == 10 && FenceValues[1] == 20, "monotonic publish rewound fences\n");
    Status = DxgkSyncWaitCorePublishBatch(&Registry, Updates, RTL_NUMBER_OF(Updates), TRUE, DxgkSyncWaitTestPublishAdmission, &Context);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(FenceValues[0] == 5 && FenceValues[1] == 15, "AllowFenceRewind did not lower fences\n");
    ok(PublishedValues[0] == 5 && PublishedValues[1] == 15, "AllowFenceRewind did not lower published pages\n");
}

static NTSTATUS NTAPI DxgkSyncWaitTestOtherProcessorPublishes(_In_opt_ PVOID Context)
{
    PDXGK_SYNC_WAIT_CORE_UPDATE Update = Context;

    InterlockedExchange64(Update->FenceValue, (LONG64)Update->NewValue);
    return STATUS_SUCCESS;
}

static VOID DxgkSyncWaitTestRetiredFenceRace(VOID)
{
    DXGK_SYNC_WAIT_CORE_REGISTRY Registry;
    DXGK_SYNC_WAIT_CORE_UPDATE Update;
    volatile LONG64 FenceValue = 10;
    volatile UINT64 PublishedValue = 30;
    ULONG Object = 7;
    NTSTATUS Status;

    DxgkSyncWaitCoreInitializeRegistry(&Registry);

    /* Two processors read the same retired value; the second one finds it published. */
    DxgkSyncWaitTestInitializeUpdate(&Update, &Object, &FenceValue, &PublishedValue, 30);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, DxgkSyncWaitTestOtherProcessorPublishes, &Update);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok_eq_hex(DxgkSyncWaitCoreRetiredStatus(Status, &FenceValue, 30), STATUS_SUCCESS);
    ok_eq_hex(DxgkSyncWaitCoreRetiredStatus(Status, &FenceValue, 29), STATUS_SUCCESS);
    ok(FenceValue == 30 && PublishedValue == 30, "the second publication changed the fence\n");

    ok_eq_hex(DxgkSyncWaitCoreRetiredStatus(Status, &FenceValue, 31), STATUS_INVALID_PARAMETER);
    ok_eq_hex(DxgkSyncWaitCoreRetiredStatus(STATUS_DEVICE_REMOVED, &FenceValue, 30), STATUS_DEVICE_REMOVED);
    ok_eq_hex(DxgkSyncWaitCoreRetiredStatus(STATUS_SUCCESS, &FenceValue, 31), STATUS_SUCCESS);
}

static VOID DxgkSyncWaitTestCancelAndShutdown(VOID)
{
    DXGK_SYNC_WAIT_CORE_REGISTRY Registry;
    DXGK_SYNC_WAIT_CORE_REQUEST ObjectRequest;
    DXGK_SYNC_WAIT_CORE_REQUEST ShutdownRequest;
    DXGK_SYNC_WAIT_CORE_REQUEST RejectedRequest;
    DXGK_SYNC_WAIT_CORE_TARGET ObjectTarget;
    DXGK_SYNC_WAIT_CORE_TARGET ShutdownTarget;
    DXGK_SYNC_WAIT_CORE_TARGET RejectedTarget;
    DXGK_SYNC_WAIT_CORE_UPDATE Update;
    DXGK_SYNC_WAIT_TEST_CONTEXT ObjectContext;
    DXGK_SYNC_WAIT_TEST_CONTEXT ShutdownContext;
    DXGK_SYNC_WAIT_TEST_CONTEXT RejectedContext;
    volatile LONG64 FenceValues[3] = { 0, 0, 0 };
    ULONG Objects[3] = { 7, 8, 9 };
    NTSTATUS Status;

    DxgkSyncWaitCoreInitializeRegistry(&Registry);
    DxgkSyncWaitTestInitializeContext(&ObjectContext);
    DxgkSyncWaitTestInitializeTarget(&ObjectTarget, &Objects[0], &FenceValues[0], 1);
    DxgkSyncWaitCoreInitializeRequest(&ObjectRequest, &ObjectTarget, 1, FALSE, NULL, DxgkSyncWaitTestComplete, &ObjectContext);
    Status = DxgkSyncWaitCoreRegister(&Registry, &ObjectRequest);
    ok_eq_hex(Status, STATUS_SUCCESS);
    DxgkSyncWaitCoreCancelObject(&Registry, &Objects[0], STATUS_DELETE_PENDING);
    ok_eq_long(ObjectContext.CompletionCount, 1);
    ok_eq_hex(ObjectContext.CompletionStatus, STATUS_DELETE_PENDING);
    DxgkSyncWaitCoreCancelObject(&Registry, &Objects[0], STATUS_DEVICE_REMOVED);
    ok_eq_long(ObjectContext.CompletionCount, 1);

    DxgkSyncWaitTestInitializeContext(&ShutdownContext);
    DxgkSyncWaitTestInitializeTarget(&ShutdownTarget, &Objects[1], &FenceValues[1], 1);
    DxgkSyncWaitCoreInitializeRequest(&ShutdownRequest, &ShutdownTarget, 1, FALSE, NULL, DxgkSyncWaitTestComplete, &ShutdownContext);
    Status = DxgkSyncWaitCoreRegister(&Registry, &ShutdownRequest);
    ok_eq_hex(Status, STATUS_SUCCESS);
    DxgkSyncWaitCoreCancelAll(&Registry, STATUS_DEVICE_REMOVED, TRUE);
    ok_eq_long(ShutdownContext.CompletionCount, 1);
    ok_eq_hex(ShutdownContext.CompletionStatus, STATUS_DEVICE_REMOVED);
    DxgkSyncWaitCoreCancelAll(&Registry, STATUS_CANCELLED, TRUE);
    ok_eq_long(ShutdownContext.CompletionCount, 1);

    DxgkSyncWaitTestInitializeContext(&RejectedContext);
    DxgkSyncWaitTestInitializeTarget(&RejectedTarget, &Objects[2], &FenceValues[2], 1);
    DxgkSyncWaitCoreInitializeRequest(&RejectedRequest, &RejectedTarget, 1, FALSE, NULL, DxgkSyncWaitTestComplete, &RejectedContext);
    Status = DxgkSyncWaitCoreRegister(&Registry, &RejectedRequest);
    ok_eq_hex(Status, STATUS_DEVICE_REMOVED);
    ok_eq_long(RejectedContext.CompletionCount, 0);
    DxgkSyncWaitTestInitializeUpdate(&Update, &Objects[2], &FenceValues[2], NULL, 1);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_DEVICE_REMOVED);
    ok(FenceValues[2] == 0, "shutdown registry accepted a publication\n");
    ok_bool_true(DxgkSyncWaitCoreIsEmpty(&Registry), "shutdown registry empty");
}

static VOID DxgkSyncWaitTestDispatchPublish(VOID)
{
    DXGK_SYNC_WAIT_CORE_REGISTRY Registry;
    DXGK_SYNC_WAIT_CORE_REQUEST Request;
    DXGK_SYNC_WAIT_CORE_TARGET Target;
    DXGK_SYNC_WAIT_TEST_CONTEXT Context;
    DXGK_SYNC_WAIT_DPC_CONTEXT DpcContext;
    volatile LONG64 FenceValue = 0;
    volatile UINT64 PublishedValue = 0;
    ULONG Object = 10;
    BOOLEAN Queued;
    NTSTATUS Status;

    DxgkSyncWaitCoreInitializeRegistry(&Registry);
    DxgkSyncWaitTestInitializeContext(&Context);
    DxgkSyncWaitTestInitializeTarget(&Target, &Object, &FenceValue, 1);
    DxgkSyncWaitCoreInitializeRequest(&Request, &Target, 1, FALSE, NULL, DxgkSyncWaitTestComplete, &Context);
    Status = DxgkSyncWaitCoreRegister(&Registry, &Request);
    ok_eq_hex(Status, STATUS_SUCCESS);
    RtlZeroMemory(&DpcContext, sizeof(DpcContext));
    DpcContext.Registry = &Registry;
    DpcContext.Status = STATUS_PENDING;
    DxgkSyncWaitTestInitializeUpdate(&DpcContext.Update, &Object, &FenceValue, &PublishedValue, 1);
    KeInitializeEvent(&DpcContext.DoneEvent, NotificationEvent, FALSE);
    KeInitializeDpc(&DpcContext.Dpc, DxgkSyncWaitTestDpc, &DpcContext);
    Queued = KeInsertQueueDpc(&DpcContext.Dpc, NULL, NULL);
    ok_bool_true(Queued, "queue publication DPC");
    if (!Queued)
    {
        DxgkSyncWaitCoreCancelObject(&Registry, &Object, STATUS_CANCELLED);
        return;
    }
    Status = DxgkSyncWaitTestWaitForEvent(&DpcContext.DoneEvent);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (Status != STATUS_SUCCESS && !KeRemoveQueueDpc(&DpcContext.Dpc))
        Status = KeWaitForSingleObject(&DpcContext.DoneEvent, Executive, KernelMode, FALSE, NULL);
    if (Status != STATUS_SUCCESS)
    {
        DxgkSyncWaitCoreCancelObject(&Registry, &Object, STATUS_CANCELLED);
        return;
    }
    ok_eq_hex(DpcContext.Status, STATUS_SUCCESS);
    ok_eq_long(Context.CompletionCount, 1);
    ok_eq_ulong(Context.CompletionIrql, DISPATCH_LEVEL);
    ok_eq_hex(Context.RequestCompletionStatus, STATUS_SUCCESS);
    ok(FenceValue == 1 && PublishedValue == 1, "DPC publication did not reach both values\n");
    ok_bool_true(DxgkSyncWaitCoreIsEmpty(&Registry), "DPC completion removes request");
}

/* A wait registered with one registry on a value published under another
 * completes when its own registry is re-evaluated, and only then. */
static VOID DxgkSyncWaitTestReevaluateOtherRegistry(VOID)
{
    DXGK_SYNC_WAIT_CORE_REGISTRY PublishRegistry;
    DXGK_SYNC_WAIT_CORE_REGISTRY WaitRegistry;
    DXGK_SYNC_WAIT_CORE_REQUEST Request;
    DXGK_SYNC_WAIT_CORE_TARGET Target;
    DXGK_SYNC_WAIT_CORE_UPDATE Update;
    DXGK_SYNC_WAIT_TEST_CONTEXT Context;
    volatile LONG64 FenceValue = 0;
    ULONG Object = 7;
    NTSTATUS Status;

    DxgkSyncWaitCoreInitializeRegistry(&PublishRegistry);
    DxgkSyncWaitCoreInitializeRegistry(&WaitRegistry);
    DxgkSyncWaitTestInitializeContext(&Context);
    DxgkSyncWaitTestInitializeTarget(&Target, &Object, &FenceValue, 5);
    DxgkSyncWaitCoreInitializeRequest(&Request, &Target, 1, FALSE, NULL, DxgkSyncWaitTestComplete, &Context);
    Status = DxgkSyncWaitCoreRegister(&WaitRegistry, &Request);
    ok_eq_hex(Status, STATUS_SUCCESS);

    DxgkSyncWaitCoreReevaluate(&WaitRegistry);
    ok_eq_long(Context.CompletionCount, 0);

    DxgkSyncWaitTestInitializeUpdate(&Update, &Object, &FenceValue, NULL, 5);
    Status = DxgkSyncWaitCorePublishBatch(&PublishRegistry, &Update, 1, FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(Context.CompletionCount, 0);
    ok_bool_false(DxgkSyncWaitCoreIsEmpty(&WaitRegistry), "publish under another registry left the wait registered");

    DxgkSyncWaitCoreReevaluate(&WaitRegistry);
    ok_eq_long(Context.CompletionCount, 1);
    ok_eq_hex(Context.CompletionStatus, STATUS_SUCCESS);
    ok_bool_true(DxgkSyncWaitCoreIsEmpty(&WaitRegistry), "re-evaluation removes the satisfied request");

    DxgkSyncWaitCoreReevaluate(&WaitRegistry);
    ok_eq_long(Context.CompletionCount, 1);
}

static VOID DxgkSyncWaitTestDeviceFault(VOID)
{
    DXGK_DEVICE_WORK_TERMINAL_STATE Terminal;
    DXGK_DEVICE_WORK_LEDGER Ledger;
    DXGK_SYNC_WAIT_CORE_REGISTRY Registry;
    DXGK_SYNC_WAIT_CORE_REQUEST Request;
    DXGK_SYNC_WAIT_CORE_REQUEST LateRequest;
    DXGK_SYNC_WAIT_CORE_TARGET Target;
    DXGK_SYNC_WAIT_TEST_CONTEXT Context;
    DXGK_SYNC_WAIT_TEST_CONTEXT LateContext;
    volatile LONG64 FenceValue = 0;
    volatile LONG ExecutionState = 1;
    ULONG Object = 8;
    NTSTATUS Status;

    RtlZeroMemory(&Terminal, sizeof(Terminal));
    Terminal.ExecutionState = &ExecutionState;
    Terminal.ActiveExecutionState = 1;
    Terminal.TerminalStatus = STATUS_DEVICE_REMOVED;
    DxgkDeviceWorkCoreInitializeLedger(&Ledger, &Terminal);
    DxgkSyncWaitCoreInitializeRegistry(&Registry);
    DxgkSyncWaitTestInitializeContext(&Context);
    DxgkSyncWaitTestInitializeContext(&LateContext);
    DxgkSyncWaitTestInitializeTarget(&Target, &Object, &FenceValue, 1);
    DxgkSyncWaitCoreInitializeRequest(&Request, &Target, 1, FALSE, NULL, DxgkSyncWaitTestComplete, &Context);
    Status = DxgkSyncWaitCoreRegister(&Registry, &Request);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(Context.CompletionCount, 0);

    ok_bool_true(DxgkDeviceFaultCoreEnter(&Ledger, &Registry, &ExecutionState, 1, 5, STATUS_GRAPHICS_GPU_EXCEPTION_ON_DEVICE), "the first failure moves the device");
    ok_eq_long(ExecutionState, 5);
    ok_eq_long(Context.CompletionCount, 1);
    ok_eq_hex(Context.CompletionStatus, STATUS_GRAPHICS_GPU_EXCEPTION_ON_DEVICE);
    ok_bool_true(DxgkSyncWaitCoreIsEmpty(&Registry), "a failed device keeps no wait");

    DxgkSyncWaitCoreInitializeRequest(&LateRequest, &Target, 1, FALSE, NULL, DxgkSyncWaitTestComplete, &LateContext);
    Status = DxgkSyncWaitCoreRegister(&Registry, &LateRequest);
    ok_eq_hex(Status, STATUS_GRAPHICS_GPU_EXCEPTION_ON_DEVICE);
    ok_eq_long(LateContext.CompletionCount, 0);

    ok_bool_false(DxgkDeviceFaultCoreEnter(&Ledger, &Registry, &ExecutionState, 1, 2, STATUS_DEVICE_REMOVED), "a later failure keeps the first state");
    ok_eq_long(ExecutionState, 5);
    ok_eq_long(Context.CompletionCount, 1);
}

static VOID
DxgkSyncWaitTestPublishKeepsGpuProgress(VOID)
{
    DXGK_SYNC_WAIT_CORE_REGISTRY Registry;
    DXGK_SYNC_WAIT_CORE_REQUEST WaitRequest;
    DXGK_SYNC_WAIT_CORE_REQUEST Wait64Request;
    DXGK_SYNC_WAIT_CORE_TARGET WaitTarget;
    DXGK_SYNC_WAIT_CORE_TARGET Wait64Target;
    DXGK_SYNC_WAIT_CORE_UPDATE Update;
    DXGK_SYNC_WAIT_TEST_CONTEXT WaitContext;
    DXGK_SYNC_WAIT_TEST_CONTEXT Wait64Context;
    volatile LONG64 FenceValue = 2;
    volatile UINT64 PublishedValue = 2;
    ULONG Object = 1;
    NTSTATUS Status;

    DxgkSyncWaitCoreInitializeRegistry(&Registry);
    DxgkSyncWaitTestInitializeContext(&WaitContext);
    DxgkSyncWaitTestInitializeTarget(&WaitTarget, &Object, &FenceValue, 10);
    DxgkSyncWaitCoreInitializeRequest(&WaitRequest, &WaitTarget, 1, FALSE, NULL, DxgkSyncWaitTestComplete, &WaitContext);
    Status = DxgkSyncWaitCoreRegister(&Registry, &WaitRequest);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(WaitContext.CompletionCount, 0);
    ok_bool_false(DxgkSyncWaitCoreIsEmpty(&Registry), "waiter for 10 stayed parked");

    /* GPU writes 10 directly to the monitored page before a stale retire publishes 5. */
    PublishedValue = 10;
    DxgkSyncWaitTestInitializeUpdate(&Update, &Object, &FenceValue, &PublishedValue, 5);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(FenceValue == 10 && PublishedValue == 10, "publish below the page left %I64d/%I64u\n", FenceValue, PublishedValue);
    ok_eq_long(WaitContext.CompletionCount, 1);
    ok_eq_hex(WaitContext.CompletionStatus, STATUS_SUCCESS);
    ok_bool_true(DxgkSyncWaitCoreIsEmpty(&Registry), "stale retire reconciled FenceValue and woke waiter for 10");

    /* Publishing a sample equal to what the page already holds still advances FenceValue. */
    FenceValue = 5;
    DxgkSyncWaitTestInitializeUpdate(&Update, &Object, &FenceValue, &PublishedValue, 10);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(FenceValue == 10 && PublishedValue == 10, "publish at the page left %I64d/%I64u\n", FenceValue, PublishedValue);

    DxgkSyncWaitTestInitializeUpdate(&Update, &Object, &FenceValue, &PublishedValue, 11);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(FenceValue == 11 && PublishedValue == 11, "publish above the page left %I64d/%I64u\n", FenceValue, PublishedValue);

    /* Internal retirement below an already-higher cached value must still reconcile newer GPU page progress. */
    FenceValue = 7;
    PublishedValue = 10;
    DxgkSyncWaitTestInitializeContext(&WaitContext);
    DxgkSyncWaitTestInitializeTarget(&WaitTarget, &Object, &FenceValue, 10);
    DxgkSyncWaitCoreInitializeRequest(&WaitRequest, &WaitTarget, 1, FALSE, NULL, DxgkSyncWaitTestComplete, &WaitContext);
    Status = DxgkSyncWaitCoreRegister(&Registry, &WaitRequest);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(WaitContext.CompletionCount, 0);
    ok_bool_false(DxgkSyncWaitCoreIsEmpty(&Registry), "waiter for 10 stayed parked when cached FenceValue is 7");

    DxgkSyncWaitTestInitializeUpdate(&Update, &Object, &FenceValue, &PublishedValue, 5);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(FenceValue == 10 && PublishedValue == 10, "retire 5 with cached 7 and page 10 left %I64d/%I64u\n", FenceValue, PublishedValue);
    ok_eq_long(WaitContext.CompletionCount, 1);
    ok_eq_hex(WaitContext.CompletionStatus, STATUS_SUCCESS);
    ok_bool_true(DxgkSyncWaitCoreIsEmpty(&Registry), "stale retire below cached 7 reconciled page 10 and woke waiter");
    if (WaitContext.CompletionCount == 0)
        DxgkSyncWaitCoreCancelObject(&Registry, &Object, STATUS_CANCELLED);

    /* Once cached progress matches the page at 10, retiring 5 offers no new progress and is refused. */
    FenceValue = 10;
    PublishedValue = 10;
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok(FenceValue == 10 && PublishedValue == 10, "refused stale retire mutated %I64d/%I64u\n", FenceValue, PublishedValue);

    {
        DXGK_SYNC_WAIT_CORE_UPDATE Batch[2];
        volatile LONG64 SecondFence = 20;
        volatile UINT64 SecondPage = 20;
        ULONG SecondObject = 2;

        FenceValue = 7;
        PublishedValue = 10;
        DxgkSyncWaitTestInitializeUpdate(&Batch[0], &Object, &FenceValue, &PublishedValue, 5);
        DxgkSyncWaitTestInitializeUpdate(&Batch[1], &SecondObject, &SecondFence, &SecondPage, 15);
        Status = DxgkSyncWaitCorePublishBatch(&Registry, Batch, RTL_NUMBER_OF(Batch), FALSE, NULL, NULL);
        ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
        ok(FenceValue == 7 && PublishedValue == 10, "refused mixed batch mutated first fence %I64d/%I64u\n", FenceValue, PublishedValue);
        ok(SecondFence == 20 && SecondPage == 20, "refused mixed batch mutated second fence %I64d/%I64u\n", SecondFence, SecondPage);
    }

    {
        DXGK_SYNC_WAIT_CORE_UPDATE SameFenceBatch[2];
        volatile LONG64 MonotonicFence = 4;
        volatile UINT64 MonotonicPage = 4;

        DxgkSyncWaitTestInitializeUpdate(&SameFenceBatch[0], &Object, &MonotonicFence, &MonotonicPage, 10);
        DxgkSyncWaitTestInitializeUpdate(&SameFenceBatch[1], &Object, &MonotonicFence, &MonotonicPage, 5);
        Status = DxgkSyncWaitCorePublishBatch(&Registry, SameFenceBatch, RTL_NUMBER_OF(SameFenceBatch), FALSE, NULL, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok(MonotonicFence == 10 && MonotonicPage == 10,
           "descending duplicate batch left %I64d/%I64u\n",
           MonotonicFence,
           MonotonicPage);
    }

    {
        DXGK_SYNC_WAIT_CORE_UPDATE BoundedBatch[DXGK_SYNC_WAIT_CORE_MAX_BATCH + 1];
        volatile LONG64 BoundedFences[DXGK_SYNC_WAIT_CORE_MAX_BATCH + 1];
        volatile UINT64 BoundedPages[DXGK_SYNC_WAIT_CORE_MAX_BATCH + 1];
        ULONG BoundedObjects[DXGK_SYNC_WAIT_CORE_MAX_BATCH + 1];
        ULONG BatchIndex;

        for (BatchIndex = 0; BatchIndex < RTL_NUMBER_OF(BoundedBatch); ++BatchIndex)
        {
            BoundedObjects[BatchIndex] = 100 + BatchIndex;
            BoundedFences[BatchIndex] = 7;
            BoundedPages[BatchIndex] = 10;
            DxgkSyncWaitTestInitializeUpdate(&BoundedBatch[BatchIndex],
                                             &BoundedObjects[BatchIndex],
                                             &BoundedFences[BatchIndex],
                                             &BoundedPages[BatchIndex],
                                             5);
        }
        Status = DxgkSyncWaitCorePublishBatch(&Registry,
                                              BoundedBatch,
                                              DXGK_SYNC_WAIT_CORE_MAX_BATCH + 1,
                                              FALSE,
                                              NULL,
                                              NULL);
        ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
        ok(BoundedFences[0] == 7 && BoundedPages[0] == 10 &&
           BoundedFences[DXGK_SYNC_WAIT_CORE_MAX_BATCH] == 7 &&
           BoundedPages[DXGK_SYNC_WAIT_CORE_MAX_BATCH] == 10,
           "over-limit batch mutated fences\n");

        Status = DxgkSyncWaitCorePublishBatch(&Registry,
                                              BoundedBatch,
                                              DXGK_SYNC_WAIT_CORE_MAX_BATCH,
                                              FALSE,
                                              NULL,
                                              NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok(BoundedFences[0] == 10 && BoundedFences[DXGK_SYNC_WAIT_CORE_MAX_BATCH - 1] == 10 &&
           BoundedFences[DXGK_SYNC_WAIT_CORE_MAX_BATCH] == 7,
           "max-batch publish left %I64d/%I64d/%I64d\n",
           BoundedFences[0],
           BoundedFences[DXGK_SYNC_WAIT_CORE_MAX_BATCH - 1],
           BoundedFences[DXGK_SYNC_WAIT_CORE_MAX_BATCH]);
    }

    DxgkSyncWaitTestInitializeUpdate(&Update, &Object, &FenceValue, &PublishedValue, 3);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, TRUE, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(FenceValue == 3 && PublishedValue == 3, "permitted rewind left %I64d/%I64u\n", FenceValue, PublishedValue);

    DxgkSyncWaitTestInitializeContext(&Wait64Context);
    DxgkSyncWaitTestInitializeTarget(&Wait64Target, &Object, &FenceValue, 0x0000000100000002ULL);
    DxgkSyncWaitCoreInitializeRequest(&Wait64Request, &Wait64Target, 1, FALSE, NULL, DxgkSyncWaitTestComplete, &Wait64Context);
    Status = DxgkSyncWaitCoreRegister(&Registry, &Wait64Request);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(Wait64Context.CompletionCount, 0);

    PublishedValue = 0x0000000100000002ULL;
    DxgkSyncWaitTestInitializeUpdate(&Update, &Object, &FenceValue, &PublishedValue, 0x00000000FFFFFFFFULL);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(FenceValue == (LONG64)0x0000000100000002ULL && PublishedValue == 0x0000000100000002ULL,
       "publish below 32-bit boundary left %I64d/%I64u\n", FenceValue, PublishedValue);
    ok_eq_long(Wait64Context.CompletionCount, 1);
    ok_eq_hex(Wait64Context.CompletionStatus, STATUS_SUCCESS);
    ok_bool_true(DxgkSyncWaitCoreIsEmpty(&Registry), "32-bit boundary stale retire woke high-word waiter");

    DxgkSyncWaitTestInitializeUpdate(&Update, &Object, &FenceValue, &PublishedValue, 0x0000000100000005ULL);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(FenceValue == (LONG64)0x0000000100000005ULL && PublishedValue == 0x0000000100000005ULL,
       "publish above 32-bit boundary left %I64d/%I64u\n", FenceValue, PublishedValue);
}

static VOID
DxgkSyncWaitTestOrderedBuckets(VOID)
{
    DXGK_SYNC_WAIT_CORE_REGISTRY PublishRegistry;
    DXGK_SYNC_WAIT_CORE_REGISTRY Registry;
    DXGK_SYNC_WAIT_CORE_TARGET Targets[4];
    DXGK_SYNC_WAIT_CORE_REQUEST Requests[4];
    DXGK_SYNC_WAIT_CORE_UPDATE Update;
    DXGK_SYNC_WAIT_TEST_CONTEXT Contexts[4];
    volatile LONG64 FenceValues[2] = {0, 0};
    ULONG Objects[2] = {10, 11};
    PVOID CollidingA = (PVOID)(ULONG_PTR)0x1000;
    PVOID CollidingB = (PVOID)(ULONG_PTR)0x1400;
    volatile LONG Sequence = 0;
    NTSTATUS Status;
    ULONG i;

    DxgkSyncWaitCoreInitializeRegistry(&Registry);
    for (i = 0; i < RTL_NUMBER_OF(Contexts); ++i)
    {
        DxgkSyncWaitTestInitializeContext(&Contexts[i]);
        Contexts[i].CompletionSequenceCounter = &Sequence;
    }

    DxgkSyncWaitTestInitializeTarget(&Targets[0], &Objects[0], &FenceValues[0], 10);
    DxgkSyncWaitTestInitializeTarget(&Targets[1], &Objects[0], &FenceValues[0], 5);
    DxgkSyncWaitTestInitializeTarget(&Targets[2], &Objects[0], &FenceValues[0], 5);
    DxgkSyncWaitTestInitializeTarget(&Targets[3], &Objects[1], &FenceValues[1], 5);

    DxgkSyncWaitCoreInitializeRequest(&Requests[0], &Targets[0], 1, FALSE, NULL, DxgkSyncWaitTestComplete, &Contexts[0]);
    DxgkSyncWaitCoreInitializeRequest(&Requests[1], &Targets[1], 1, FALSE, NULL, DxgkSyncWaitTestComplete, &Contexts[1]);
    DxgkSyncWaitCoreInitializeRequest(&Requests[2], &Targets[2], 1, FALSE, NULL, DxgkSyncWaitTestComplete, &Contexts[2]);
    DxgkSyncWaitCoreInitializeRequest(&Requests[3], &Targets[3], 1, FALSE, NULL, DxgkSyncWaitTestComplete, &Contexts[3]);

    Status = DxgkSyncWaitCoreRegister(&Registry, &Requests[0]);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkSyncWaitCoreRegister(&Registry, &Requests[1]);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkSyncWaitCoreRegister(&Registry, &Requests[2]);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkSyncWaitCoreRegister(&Registry, &Requests[3]);
    ok_eq_hex(Status, STATUS_SUCCESS);

    /* Both repeated waits at target 5 complete in FIFO order without coalescing. */
    DxgkSyncWaitTestInitializeUpdate(&Update, &Objects[0], &FenceValues[0], NULL, 5);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(Contexts[0].CompletionCount, 0);
    ok_eq_long(Contexts[1].CompletionCount, 1);
    ok_eq_long(Contexts[2].CompletionCount, 1);
    ok_eq_long(Contexts[1].CompletionOrder, 1);
    ok_eq_long(Contexts[2].CompletionOrder, 2);
    ok_eq_long(Contexts[3].CompletionCount, 0);

    DxgkSyncWaitTestInitializeUpdate(&Update, &Objects[0], &FenceValues[0], NULL, 10);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(Contexts[0].CompletionCount, 1);
    ok_eq_long(Contexts[3].CompletionCount, 0);

    DxgkSyncWaitTestInitializeUpdate(&Update, &Objects[1], &FenceValues[1], NULL, 5);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(Contexts[3].CompletionCount, 1);
    ok_bool_true(DxgkSyncWaitCoreIsEmpty(&Registry), "all ordered bucketed waits drained");

    /* Objects colliding in the same hash bucket stay isolated across updates. */
    FenceValues[0] = 0;
    FenceValues[1] = 0;
    for (i = 0; i < 3; ++i)
        DxgkSyncWaitTestInitializeContext(&Contexts[i]);
    DxgkSyncWaitTestInitializeTarget(&Targets[0], CollidingB, &FenceValues[1], 16);
    DxgkSyncWaitTestInitializeTarget(&Targets[1], CollidingA, &FenceValues[0], 12);
    DxgkSyncWaitTestInitializeTarget(&Targets[2], CollidingB, &FenceValues[1], 8);
    DxgkSyncWaitCoreInitializeRequest(&Requests[0], &Targets[0], 1, FALSE, NULL, DxgkSyncWaitTestComplete, &Contexts[0]);
    DxgkSyncWaitCoreInitializeRequest(&Requests[1], &Targets[1], 1, FALSE, NULL, DxgkSyncWaitTestComplete, &Contexts[1]);
    DxgkSyncWaitCoreInitializeRequest(&Requests[2], &Targets[2], 1, FALSE, NULL, DxgkSyncWaitTestComplete, &Contexts[2]);
    ok_eq_hex(DxgkSyncWaitCoreRegister(&Registry, &Requests[0]), STATUS_SUCCESS);
    ok_eq_hex(DxgkSyncWaitCoreRegister(&Registry, &Requests[1]), STATUS_SUCCESS);
    ok_eq_hex(DxgkSyncWaitCoreRegister(&Registry, &Requests[2]), STATUS_SUCCESS);

    DxgkSyncWaitTestInitializeUpdate(&Update, CollidingA, &FenceValues[0], NULL, 12);
    ok_eq_hex(DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL), STATUS_SUCCESS);
    ok_eq_long(Contexts[0].CompletionCount, 0);
    ok_eq_long(Contexts[1].CompletionCount, 1);
    ok_eq_long(Contexts[2].CompletionCount, 0);

    DxgkSyncWaitTestInitializeUpdate(&Update, CollidingB, &FenceValues[1], NULL, 16);
    ok_eq_hex(DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL), STATUS_SUCCESS);
    ok_eq_long(Contexts[0].CompletionCount, 1);
    ok_eq_long(Contexts[2].CompletionCount, 1);
    ok_bool_true(DxgkSyncWaitCoreIsEmpty(&Registry), "colliding bucket waits drained");

    /* Reevaluate, CancelObject, and CancelAll cover bucketed waits. */
    DxgkSyncWaitCoreInitializeRegistry(&PublishRegistry);
    FenceValues[0] = 0;
    FenceValues[1] = 0;
    DxgkSyncWaitTestInitializeContext(&Contexts[0]);
    DxgkSyncWaitTestInitializeContext(&Contexts[1]);
    DxgkSyncWaitTestInitializeTarget(&Targets[0], CollidingA, &FenceValues[0], 20);
    DxgkSyncWaitTestInitializeTarget(&Targets[1], CollidingB, &FenceValues[1], 20);
    DxgkSyncWaitCoreInitializeRequest(&Requests[0], &Targets[0], 1, FALSE, NULL, DxgkSyncWaitTestComplete, &Contexts[0]);
    DxgkSyncWaitCoreInitializeRequest(&Requests[1], &Targets[1], 1, FALSE, NULL, DxgkSyncWaitTestComplete, &Contexts[1]);
    ok_eq_hex(DxgkSyncWaitCoreRegister(&Registry, &Requests[0]), STATUS_SUCCESS);
    ok_eq_hex(DxgkSyncWaitCoreRegister(&Registry, &Requests[1]), STATUS_SUCCESS);

    DxgkSyncWaitTestInitializeUpdate(&Update, CollidingA, &FenceValues[0], NULL, 20);
    ok_eq_hex(DxgkSyncWaitCorePublishBatch(&PublishRegistry, &Update, 1, FALSE, NULL, NULL), STATUS_SUCCESS);
    ok_eq_long(Contexts[0].CompletionCount, 0);
    DxgkSyncWaitCoreReevaluate(&Registry);
    ok_eq_long(Contexts[0].CompletionCount, 1);
    ok_eq_long(Contexts[1].CompletionCount, 0);
    ok_bool_false(DxgkSyncWaitCoreIsEmpty(&Registry), "unrelated colliding wait stays parked");

    DxgkSyncWaitCoreCancelObject(&Registry, CollidingB, STATUS_DELETE_PENDING);
    ok_eq_long(Contexts[1].CompletionCount, 1);
    ok_eq_hex(Contexts[1].CompletionStatus, STATUS_DELETE_PENDING);
    ok_bool_true(DxgkSyncWaitCoreIsEmpty(&Registry), "object cancel drains bucketed wait");

    /* Registering 10, 5, 5 then publishing 10 once must complete target-5 waiters FIFO before 10. */
    FenceValues[0] = 0;
    Sequence = 0;
    for (i = 0; i < 3; ++i)
    {
        DxgkSyncWaitTestInitializeContext(&Contexts[i]);
        Contexts[i].CompletionSequenceCounter = &Sequence;
    }
    DxgkSyncWaitTestInitializeTarget(&Targets[0], &Objects[0], &FenceValues[0], 10);
    DxgkSyncWaitTestInitializeTarget(&Targets[1], &Objects[0], &FenceValues[0], 5);
    DxgkSyncWaitTestInitializeTarget(&Targets[2], &Objects[0], &FenceValues[0], 5);
    DxgkSyncWaitCoreInitializeRequest(&Requests[0], &Targets[0], 1, FALSE, NULL, DxgkSyncWaitTestComplete, &Contexts[0]);
    DxgkSyncWaitCoreInitializeRequest(&Requests[1], &Targets[1], 1, FALSE, NULL, DxgkSyncWaitTestComplete, &Contexts[1]);
    DxgkSyncWaitCoreInitializeRequest(&Requests[2], &Targets[2], 1, FALSE, NULL, DxgkSyncWaitTestComplete, &Contexts[2]);
    ok_eq_hex(DxgkSyncWaitCoreRegister(&Registry, &Requests[0]), STATUS_SUCCESS);
    ok_eq_hex(DxgkSyncWaitCoreRegister(&Registry, &Requests[1]), STATUS_SUCCESS);
    ok_eq_hex(DxgkSyncWaitCoreRegister(&Registry, &Requests[2]), STATUS_SUCCESS);

    DxgkSyncWaitTestInitializeUpdate(&Update, &Objects[0], &FenceValues[0], NULL, 10);
    Status = DxgkSyncWaitCorePublishBatch(&Registry, &Update, 1, FALSE, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(Contexts[0].CompletionCount, 1);
    ok_eq_long(Contexts[1].CompletionCount, 1);
    ok_eq_long(Contexts[2].CompletionCount, 1);
    ok_eq_long(Contexts[1].CompletionOrder, 1);
    ok_eq_long(Contexts[2].CompletionOrder, 2);
    ok_eq_long(Contexts[0].CompletionOrder, 3);
    ok_bool_true(DxgkSyncWaitCoreIsEmpty(&Registry), "simultaneous 10, 5, 5 waits drained cleanly");
}

START_TEST(DxgkSyncWait)
{
    DxgkSyncWaitTestWaitAllAtomicBatch();
    DxgkSyncWaitTestWaitAnyAndImmediate();
    DxgkSyncWaitTestAdmissionAndRewind();
    DxgkSyncWaitTestRetiredFenceRace();
    DxgkSyncWaitTestCancelAndShutdown();
    DxgkSyncWaitTestDispatchPublish();
    DxgkSyncWaitTestReevaluateOtherRegistry();
    DxgkSyncWaitTestDeviceFault();
    DxgkSyncWaitTestPublishKeepsGpuProgress();
    DxgkSyncWaitTestOrderedBuckets();
}
