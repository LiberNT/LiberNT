/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests how and in which order PoRequestPowerIrp delivers requested power IRPs
 * COPYRIGHT:   Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>
 */

#include <kmt_test.h>
#include "PoFxState_pnp.h"

#define TEST_WAIT_MS 10000
#define TEST_MAX_DISPATCHES 4

typedef struct _TEST_POWER_DISPATCH
{
    PIRP Irp;
    KIRQL Irql;
    UCHAR Minor;
    DEVICE_POWER_STATE State;
    POWER_ACTION Action;
    ULONG SystemContext;
    LONG Order;
} TEST_POWER_DISPATCH;

typedef struct _TEST_POWER_REQUEST
{
    KEVENT Done;
    PIRP Irp;
    volatile LONG Completions;
    LONG CompletionOrder;
    KIRQL CompletionIrql;
    PDEVICE_OBJECT CompletionDevice;
    UCHAR CompletionMinor;
    DEVICE_POWER_STATE CompletionState;
    NTSTATUS CompletionStatus;
} TEST_POWER_REQUEST;

static volatile LONG TestEvents;
static volatile LONG TestDispatchCount;
static TEST_POWER_DISPATCH TestDispatches[TEST_MAX_DISPATCHES];
static TEST_POWER_REQUEST TestRequests[2];
static PDEVICE_OBJECT TestWakeDevice;
static NTSTATUS TestWakeStatus;
static volatile LONG TestWakeDispatches;
static LONG TestWakeDispatchesAtReturn;
static KIRQL TestWakeIrql;
static SYSTEM_POWER_STATE TestWakeState;

static REQUEST_POWER_COMPLETE TestPowerComplete;

static
VOID
TestPowerObserver(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PDEVICE_OBJECT WakeDevice;
    POWER_STATE PowerState;
    LONG Index;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (Stack->MinorFunction == IRP_MN_WAIT_WAKE)
    {
        TestWakeIrql = KeGetCurrentIrql();
        TestWakeState = Stack->Parameters.WaitWake.PowerState;
        InterlockedIncrement(&TestWakeDispatches);
        return;
    }

    if ((Stack->MinorFunction != IRP_MN_SET_POWER && Stack->MinorFunction != IRP_MN_QUERY_POWER) ||
        Stack->Parameters.Power.Type != DevicePowerState)
    {
        return;
    }

    Index = InterlockedIncrement(&TestDispatchCount) - 1;
    if (Index >= TEST_MAX_DISPATCHES)
        return;

    TestDispatches[Index].Irql = KeGetCurrentIrql();
    TestDispatches[Index].Irp = Irp;
    TestDispatches[Index].Minor = Stack->MinorFunction;
    TestDispatches[Index].State = Stack->Parameters.Power.State.DeviceState;
    TestDispatches[Index].Action = Stack->Parameters.Power.ShutdownType;
    TestDispatches[Index].SystemContext = Stack->Parameters.Power.SystemContext;
    TestDispatches[Index].Order = InterlockedIncrement(&TestEvents);

    /* A driver that holds its power request until its wake is armed asks for the wake here */
    WakeDevice = InterlockedExchangePointer((PVOID *)&TestWakeDevice, NULL);
    if (WakeDevice)
    {
        PowerState.SystemState = PowerSystemWorking;
        TestWakeStatus = PoRequestPowerIrp(WakeDevice, IRP_MN_WAIT_WAKE, PowerState, TestPowerComplete, &TestRequests[1],
                                           &TestRequests[1].Irp);
        TestWakeDispatchesAtReturn = TestWakeDispatches;
    }
}

static
VOID
NTAPI
TestPowerComplete(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ UCHAR MinorFunction,
    _In_ POWER_STATE PowerState,
    _In_opt_ PVOID Context,
    _In_ PIO_STATUS_BLOCK IoStatus)
{
    TEST_POWER_REQUEST *Request = Context;

    if (InterlockedIncrement(&Request->Completions) == 1)
    {
        Request->CompletionOrder = InterlockedIncrement(&TestEvents);
        Request->CompletionIrql = KeGetCurrentIrql();
        Request->CompletionDevice = DeviceObject;
        Request->CompletionMinor = MinorFunction;
        Request->CompletionState = PowerState.DeviceState;
        Request->CompletionStatus = IoStatus->Status;
    }

    KeSetEvent(&Request->Done, IO_NO_INCREMENT, FALSE);
}

static
VOID
TestReset(VOID)
{
    ULONG Index;

    RtlZeroMemory(TestDispatches, sizeof(TestDispatches));
    RtlZeroMemory(TestRequests, sizeof(TestRequests));
    InterlockedExchange(&TestDispatchCount, 0);
    InterlockedExchange(&TestEvents, 0);
    for (Index = 0; Index < RTL_NUMBER_OF(TestRequests); Index++)
        KeInitializeEvent(&TestRequests[Index].Done, NotificationEvent, FALSE);
}

static
NTSTATUS
TestRequestD0(
    _In_ PDEVICE_OBJECT Pdo,
    _Inout_ TEST_POWER_REQUEST *Request)
{
    POWER_STATE PowerState;

    PowerState.DeviceState = PowerDeviceD0;
    return PoRequestPowerIrp(Pdo, IRP_MN_SET_POWER, PowerState, TestPowerComplete, Request, &Request->Irp);
}

static
BOOLEAN
TestWait(
    _In_ TEST_POWER_REQUEST *Request)
{
    LARGE_INTEGER Timeout;
    NTSTATUS Status;

    Timeout.QuadPart = -10000LL * TEST_WAIT_MS;
    Status = KeWaitForSingleObject(&Request->Done, Executive, KernelMode, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    return Status == STATUS_SUCCESS;
}

static
VOID
TestCheckDispatch(
    _In_ ULONG Index,
    _In_ PIRP Irp)
{
    ok_eq_pointer(TestDispatches[Index].Irp, Irp);
    ok_eq_uint(TestDispatches[Index].Irql, PASSIVE_LEVEL);
    ok_eq_uint(TestDispatches[Index].Minor, IRP_MN_SET_POWER);
    ok_eq_uint(TestDispatches[Index].State, PowerDeviceD0);
    ok_eq_uint(TestDispatches[Index].Action, PowerActionNone);
    ok_eq_hex(TestDispatches[Index].SystemContext, 0);
}

static
VOID
TestCheckCompletion(
    _In_ TEST_POWER_REQUEST *Request,
    _In_ PDEVICE_OBJECT Pdo)
{
    ok_eq_long(Request->Completions, 1);
    ok(Request->CompletionIrql <= DISPATCH_LEVEL, "Completion ran at IRQL %u\n", Request->CompletionIrql);
    ok_eq_pointer(Request->CompletionDevice, Pdo);
    ok_eq_uint(Request->CompletionMinor, IRP_MN_SET_POWER);
    ok_eq_uint(Request->CompletionState, PowerDeviceD0);
    ok_eq_hex(Request->CompletionStatus, STATUS_SUCCESS);
}

static
BOOLEAN
TestRequestAt(
    _In_ PDEVICE_OBJECT Pdo,
    _In_ PDEVICE_OBJECT Fdo,
    _In_ KIRQL Irql)
{
    TEST_POWER_REQUEST *Request = &TestRequests[0];
    LONG DispatchesAtReturn;
    NTSTATUS Status;
    KIRQL OldIrql = PASSIVE_LEVEL;

    TestReset();

    if (Irql != PASSIVE_LEVEL)
        KeRaiseIrql(Irql, &OldIrql);
    Status = TestRequestD0(Pdo, Request);
    DispatchesAtReturn = TestDispatchCount;
    if (Irql != PASSIVE_LEVEL)
        KeLowerIrql(OldIrql);

    ok_eq_hex(Status, STATUS_PENDING);
    ok(Request->Irp != NULL, "No IRP returned at IRQL %u\n", Irql);
    if (Status != STATUS_PENDING)
        return FALSE;

    if (!TestWait(Request))
        return FALSE;

    trace("IRQL %u: %ld dispatch(es) before PoRequestPowerIrp returned, dispatched at IRQL %u, completion at IRQL %u\n",
          Irql, DispatchesAtReturn, TestDispatches[0].Irql, Request->CompletionIrql);
    trace("IRQL %u: completion device %p, PDO %p, FDO %p\n", Irql, Request->CompletionDevice, Pdo, Fdo);

    ok_eq_long(TestDispatchCount, 1);
    TestCheckDispatch(0, Request->Irp);
    TestCheckCompletion(Request, Pdo);
    return TRUE;
}

static
BOOLEAN
TestRuntimePower(
    _In_ PDEVICE_OBJECT Pdo,
    _In_ UCHAR Minor,
    _In_ DEVICE_POWER_STATE State)
{
    TEST_POWER_REQUEST *Request = &TestRequests[0];
    TEST_POWER_DISPATCH *Dispatch = &TestDispatches[0];
    POWER_STATE PowerState;
    NTSTATUS Status;

    TestReset();
    PowerState.DeviceState = State;
    Status = PoRequestPowerIrp(Pdo, Minor, PowerState, TestPowerComplete, Request, &Request->Irp);
    ok_eq_hex(Status, STATUS_PENDING);
    if (Status != STATUS_PENDING || !TestWait(Request))
        return FALSE;

    ok_eq_long(TestDispatchCount, 1);
    ok_eq_pointer(Dispatch->Irp, Request->Irp);
    ok_eq_uint(Dispatch->Minor, Minor);
    ok_eq_uint(Dispatch->State, State);
    ok(Dispatch->Action == PowerActionNone, "Minor %u D%u action %u\n", Minor, State - PowerDeviceD0, Dispatch->Action);
    ok(Dispatch->SystemContext == 0, "Minor %u D%u context 0x%08lx\n", Minor, State - PowerDeviceD0, Dispatch->SystemContext);
    ok_eq_long(Request->Completions, 1);
    ok_eq_uint(Request->CompletionMinor, Minor);
    ok_eq_uint(Request->CompletionState, State);
    return TRUE;
}

static
BOOLEAN
TestRuntimeStates(
    _In_ PDEVICE_OBJECT Pdo)
{
    DEVICE_POWER_STATE State;

    for (State = PowerDeviceD0; State <= PowerDeviceD3; ++State)
    {
        if (!TestRuntimePower(Pdo, IRP_MN_QUERY_POWER, State))
            return FALSE;
    }
    for (State = PowerDeviceD1; State <= PowerDeviceD3; ++State)
    {
        if (!TestRuntimePower(Pdo, IRP_MN_SET_POWER, State))
            return FALSE;
    }
    return TestRuntimePower(Pdo, IRP_MN_SET_POWER, PowerDeviceD0);
}

static
VOID
TestRequestOrder(
    _In_ PDEVICE_OBJECT Pdo)
{
    TEST_POWER_REQUEST *First = &TestRequests[0];
    TEST_POWER_REQUEST *Second = &TestRequests[1];
    NTSTATUS FirstStatus, SecondStatus;
    LONG DispatchesAtReturn;
    KIRQL OldIrql;

    TestReset();

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    FirstStatus = TestRequestD0(Pdo, First);
    SecondStatus = TestRequestD0(Pdo, Second);
    DispatchesAtReturn = TestDispatchCount;
    KeLowerIrql(OldIrql);

    ok_eq_hex(FirstStatus, STATUS_PENDING);
    ok_eq_hex(SecondStatus, STATUS_PENDING);
    ok(First->Irp != NULL, "No IRP returned for the first request\n");
    ok(Second->Irp != NULL, "No IRP returned for the second request\n");
    if (FirstStatus != STATUS_PENDING || SecondStatus != STATUS_PENDING)
        return;

    if (!TestWait(First) || !TestWait(Second))
        return;

    trace("Ordered requests: %ld dispatch(es) before both returned, IRPs %p %p, dispatched %p (event %ld) then %p (event %ld), completions at events %ld and %ld\n",
          DispatchesAtReturn, First->Irp, Second->Irp,
          TestDispatches[0].Irp, TestDispatches[0].Order,
          TestDispatches[1].Irp, TestDispatches[1].Order,
          First->CompletionOrder, Second->CompletionOrder);

    ok_eq_long(TestDispatchCount, 2);
    TestCheckDispatch(0, First->Irp);
    TestCheckDispatch(1, Second->Irp);
    ok(First->Irp != Second->Irp || First->CompletionOrder < TestDispatches[1].Order,
       "The second request reused the first IRP before the first completed\n");
    TestCheckCompletion(First, Pdo);
    TestCheckCompletion(Second, Pdo);
}

static
VOID
TestWakeDuringPower(
    _In_ PDEVICE_OBJECT Pdo)
{
    TEST_POWER_REQUEST *Power = &TestRequests[0];
    TEST_POWER_REQUEST *Wake = &TestRequests[1];

    TestReset();
    TestWakeStatus = STATUS_UNSUCCESSFUL;
    TestWakeDispatchesAtReturn = 0;
    InterlockedExchange(&TestWakeDispatches, 0);
    InterlockedExchangePointer((PVOID *)&TestWakeDevice, Pdo);

    ok_eq_hex(TestRequestD0(Pdo, Power), STATUS_PENDING);
    if (!TestWait(Power))
        return;
    ok_eq_hex(TestWakeStatus, STATUS_PENDING);
    ok(TestWakeDispatchesAtReturn == 1, "The wake request reached the device %ld time(s) during its power request\n",
       TestWakeDispatchesAtReturn);
    if (TestWakeStatus != STATUS_PENDING || !TestWait(Wake))
        return;
    ok_eq_long(TestWakeDispatches, 1);
    ok_eq_uint(TestWakeIrql, PASSIVE_LEVEL);
    ok_eq_uint(TestWakeState, PowerSystemWorking);
    ok_eq_long(Wake->Completions, 1);
    ok_eq_uint(Wake->CompletionMinor, IRP_MN_WAIT_WAKE);
}

static
VOID
TestPoRequestPowerIrpIrql(
    _In_ PDEVICE_OBJECT Pdo,
    _In_ PDEVICE_OBJECT Fdo)
{
    trace("FDO flags 0x%08lx, PDO flags 0x%08lx\n", Fdo->Flags, Pdo->Flags);
    ok(Fdo->Flags & DO_POWER_PAGABLE, "The test FDO is not DO_POWER_PAGABLE\n");
    if (!(Fdo->Flags & DO_POWER_PAGABLE))
        return;

    KmtPoFxSetPowerObserver(TestPowerObserver);

    if (!TestRequestAt(Pdo, Fdo, PASSIVE_LEVEL))
        goto Done;
    if (!TestRequestAt(Pdo, Fdo, DISPATCH_LEVEL))
        goto Done;
    if (!TestRequestAt(Pdo, Fdo, APC_LEVEL))
        goto Done;

    Fdo->Flags &= ~DO_POWER_PAGABLE;
    trace("FDO flags 0x%08lx with DO_POWER_PAGABLE cleared\n", Fdo->Flags);
    if (!TestRequestAt(Pdo, Fdo, DISPATCH_LEVEL))
    {
        Fdo->Flags |= DO_POWER_PAGABLE;
        goto Done;
    }
    Fdo->Flags |= DO_POWER_PAGABLE;

    if (TestRuntimeStates(Pdo))
        TestRequestOrder(Pdo);
    TestWakeDuringPower(Pdo);

Done:
    KmtPoFxSetPowerObserver(NULL);
}

START_TEST(PoRequestPowerIrpIrql)
{
    PDEVICE_OBJECT Pdo, Fdo;

    Fdo = KmtPoFxAcquireDevice(&Pdo);
    ok(Fdo != NULL, "No started test device; run through kmtest.exe with its signed INF package\n");
    if (!Fdo)
        return;
    TestPoRequestPowerIrpIrql(Pdo, Fdo);
    KmtPoFxReleaseDevice(Fdo);
}
