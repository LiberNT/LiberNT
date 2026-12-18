/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The HID class driver keeps one wait-wake request, ends it once, tells its collections, and never waits for ever
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "drivers/hid/hidclass/hidclass.c"
#include <hostrt.h>
#include <errno.h>
#include <sys/wait.h>
#include <unistd.h>

static HIDCLASS_FDO_EXTENSION Fdo;
static HIDCLASS_PDO_DEVICE_EXTENSION Pdo[2] = { { .FDODeviceExtension = &Fdo }, { .FDODeviceExtension = &Fdo } };
static DEVICE_OBJECT Device[2] = { { .DeviceExtension = &Pdo[0] }, { .DeviceExtension = &Pdo[1] } };
static union { DEVICE_RELATIONS Relations; UCHAR Space[sizeof(DEVICE_RELATIONS) + sizeof(PDEVICE_OBJECT)]; } RelationsSpace;
static IRP Waiting;
static int Completed;
static DEVICE_OBJECT FdoDevice = { .DeviceExtension = &Fdo };

static void Fail(const char *What)
{
    printf("  %s\n", What);
    fflush(stdout);
    _exit(1);
}

/* The power manager: one request at a time, which is freed once the callback has returned */
static union { IRP Irp; UCHAR Space[sizeof(IRP) + 2 * sizeof(IO_STACK_LOCATION)]; } WakeSpace, OtherSpace;
#define Wake (&WakeSpace.Irp)
#define Other (&OtherSpace.Irp)
static PIRP Pending;
static PREQUEST_POWER_COMPLETE Callback;
static PVOID CallbackContext;
static int Refuse, Requests, Late, Cancelled, Lower, Held, Ending, Asking, Waits, Passed;
/* What another processor does in the meantime */
static void (*Meanwhile)(void), (*BeforeCancel)(void), (*BeforeCallback)(void), (*AfterCancel)(void);

static void Run(void (**Hook)(void))
{
    void (*Now)(void) = *Hook;
    *Hook = NULL;
    if (Now)
        Now();
}

static void NewRequest(PIRP Irp)
{
    HostInitializeIrp(Irp, sizeof(WakeSpace), 2);
    IoGetCurrentIrpStackLocation(Irp)->MajorFunction = IRP_MJ_POWER;
    IoGetCurrentIrpStackLocation(Irp)->MinorFunction = IRP_MN_WAIT_WAKE;
}

static void Over(void)
{
    IO_STATUS_BLOCK IoStatus = Wake->IoStatus;
    POWER_STATE State = { 0 };
    Ending = 1;
    Pending = NULL;
    Run(&BeforeCallback);
    Callback(NULL, IRP_MN_WAIT_WAKE, State, CallbackContext, &IoStatus);
    if (!Pending)
        Ending = 0;
}

static void Finish(NTSTATUS Status)
{
    PIO_STACK_LOCATION Next = IoGetNextIrpStackLocation(Wake);
    if (!Pending || Held || !Lower)
        Fail("nothing was requested");
    Lower = 0;
    Wake->IoStatus.Status = Status;
    if (Next->CompletionRoutine && Next->CompletionRoutine(NULL, Wake, Next->Context) == STATUS_MORE_PROCESSING_REQUIRED)
    {
        Held = 1;
        return;
    }
    Over();
}

static void CompleteWake(void)
{
    if (!Pending || Lower)
        Fail("a request is completed that the driver does not have");
    Held = 0;
    Over();
}

NTSTATUS PoCallDriver(PDEVICE_OBJECT Device, PIRP Irp)
{
    (void)Device;
    if (Irp == Other)
    {
        if (IoGetNextIrpStackLocation(Irp)->CompletionRoutine)
            Fail("the request of somebody else is kept");
        Passed++;
        return STATUS_PENDING;
    }
    Lower = 1;
    if (Cancelled)
        Finish(STATUS_CANCELLED);
    return STATUS_PENDING;
}

static void Deliver(void)
{
    NTSTATUS Status;
    Late = 0;
    Status = HidClass_Power(&FdoDevice, Wake);
    if ((IoGetCurrentIrpStackLocation(Wake)->Control & SL_PENDING_RETURNED) && Status != STATUS_PENDING)
        Fail("marked pending, but not returned so");
}

NTSTATUS PoRequestPowerIrp(PDEVICE_OBJECT DeviceObject, UCHAR MinorFunction, POWER_STATE PowerState, PREQUEST_POWER_COMPLETE CompletionFunction, PVOID Context, PIRP *Irp)
{
    (void)DeviceObject;
    (void)MinorFunction;
    (void)PowerState;
    if (Pending)
        Fail("a second request is sent");
    Asking = 1;
    Run(&Meanwhile);
    Asking = 0;
    if (Refuse)
        return STATUS_INSUFFICIENT_RESOURCES;
    Requests++;
    Callback = CompletionFunction;
    CallbackContext = Context;
    NewRequest(Wake);
    Cancelled = Lower = Held = 0;
    *Irp = Pending = Wake;
    if (!Late)
        Deliver();
    return STATUS_PENDING;
}

BOOLEAN IoCancelIrp(PIRP Irp)
{
    Run(&BeforeCancel);
    if (Ending)
        Fail("a request is cancelled while it is freed");
    if (!Irp || Irp != Pending)
        Fail("a request is cancelled that does not exist");
    Cancelled = 1;
    if (Lower && !AfterCancel)
        Finish(STATUS_CANCELLED);
    return TRUE;
}

NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    (void)WaitReason;
    (void)WaitMode;
    (void)Alertable;
    (void)Timeout;
    if (Asking || Ending)
    {
        Waits = 1;
        return STATUS_SUCCESS;
    }
    if (Late)
        Deliver();
    Run(&AfterCancel);
    if (!((PKEVENT)Object)->Header.SignalState)
        Fail("it waits for ever");
    return STATUS_SUCCESS;
}

VOID IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    (void)PriorityBoost;
    if (Irp == Wake)
    {
        CompleteWake();
        return;
    }
    if (Irp != &Waiting || Fdo.WakeLock)
        Fail("a wrong completion");
    Completed++;
}

/* The request goes down the stack as any other */
NTSTATUS HidClassFDO_DispatchRequest(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    (void)DeviceObject;
    return PoCallDriver(NULL, Irp);
}

#define WAKE_STATE Fdo.WakeState
#define DONE Fdo.WakeDone.Header.SignalState
#define AGAIN 0

/* The second collection waits for a wake */
static void Start(void)
{
    Fdo.Common.IsFDO = TRUE;
    Fdo.Capabilities.SystemWake = PowerSystemSleeping3;
    RelationsSpace.Relations.Count = 2;
    RelationsSpace.Relations.Objects[0] = &Device[0];
    RelationsSpace.Relations.Objects[1] = &Device[1];
    Fdo.DeviceRelations = &RelationsSpace.Relations;
    Waiting.CancelRoutine = (PDRIVER_CANCEL)&Waiting;
    Pdo[1].WaitWakeIrp = &Waiting;
}
static void Arm(void) { HidClassFDO_ArmWake(&Fdo); }
static void Disarm(void) { HidClassFDO_DisarmWake(&Fdo); }

static void Expect(LONG State, int Sent)
{
    if ((WAKE_STATE != 0) != (State != 0))
        Fail("the state is wrong");
    if (Requests != Sent)
        Fail("the number of requests is wrong");
    if ((State != 0) != (Pending != NULL))
        Fail("the state and the request do not match");
}

static void Wakes(void) { Arm(); Expect(1, 1); Finish(STATUS_SUCCESS); Expect(AGAIN, 1 + AGAIN); }
static void Ends(void) { Arm(); Finish(STATUS_CANCELLED); Expect(0, 1); }
static void Removed(void) { Arm(); Disarm(); Expect(0, 1); }
static void Twice(void) { Arm(); Arm(); Expect(1, 1); }
static void NotArmed(void) { Disarm(); Expect(0, 0); }
static void Refused(void) { Refuse = 1; Arm(); Expect(0, 0); }
static void RefusedRemoved(void) { Refuse = 1; Arm(); Disarm(); Expect(0, 0); }
static void RefusedAgain(void) { Refuse = 1; Arm(); Refuse = 0; Arm(); Expect(1, 1); Disarm(); Expect(0, 1); }
static void RefusedLater(void) { Arm(); Finish(STATUS_CANCELLED); Refuse = 1; Arm(); Expect(0, 1); Disarm(); Expect(0, 1); }
static void Ends0(void) { Finish(STATUS_CANCELLED); }
static void Wakes0(void) { Finish(STATUS_SUCCESS); }
/* The driver must not touch the request, or must have kept it */
static void EndsFirst(void) { Arm(); BeforeCancel = Ends0; Disarm(); Expect(0, 1); }
static void WakesFirst(void) { Arm(); BeforeCancel = Wakes0; Disarm(); if (Pending) Fail("a request is left"); }
static void EndsLater(void) { Arm(); AfterCancel = Ends0; Disarm(); Expect(0, 1); }
static void EndsSlowly(void) { Arm(); BeforeCallback = Disarm; Finish(STATUS_CANCELLED); if (Waits && !DONE) Fail("nobody tells the one who waits"); Expect(0, 1); }
static void NotSentYet(void) { Meanwhile = Disarm; Arm(); if (!Waits || !DONE) Fail("nobody tells the one who waits"); Expect(0, 1); }
static void NotHereYet(void) { Late = 1; Arm(); Disarm(); Expect(0, 1); }
static void Again(void) { Arm(); BeforeCancel = Ends0; Disarm(); Start(); Arm(); if (!Pending) Fail("it is not sent again"); Disarm(); if (Pending) Fail("a request is left"); }
static void Foreign(void) { Late = 1; Arm(); NewRequest(Other); HidClass_Power(&FdoDevice, Other); if (Passed != 1) Fail("the request of somebody else is not passed on"); Deliver(); Finish(STATUS_CANCELLED); Expect(0, 1); }
static void ForeignLater(void) { Arm(); NewRequest(Other); HidClass_Power(&FdoDevice, Other); if (Passed != 1) Fail("the request of somebody else is not passed on"); Finish(STATUS_CANCELLED); Expect(0, 1); }
/* Another processor has begun to disarm it, and waits */
static void Disarming(void) { DONE = 0; WAKE_STATE = HIDCLASS_WAKE_CANCELLING; }
static void RefusedMeanwhile(void) { Refuse = 1; Meanwhile = Disarming; Arm(); if (!DONE) Fail("nobody tells the one who waits"); Expect(0, 0); }
static void Told(int Times, NTSTATUS Status)
{
    if (Completed != Times || (Times != 0) != (Pdo[1].WaitWakeIrp == NULL))
        Fail("the request of the collection is wrong");
    if (Times && Waiting.IoStatus.Status != Status)
        Fail("the collection gets a wrong status");
}
static void WaitsForWake(void) { Arm(); Told(0, 0); Finish(STATUS_SUCCESS); Told(1, STATUS_SUCCESS); }
static void ToldRefused(void) { Refuse = 1; Arm(); Told(1, STATUS_INSUFFICIENT_RESOURCES); }
static void NoCollections(void) { Fdo.DeviceRelations = NULL; Refuse = 1; Arm(); Expect(0, 0); Told(0, 0); }

static int Cases, Failures;

/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0)
        while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR)
            ;
    if (Child <= 0 || Ended != Child)
    {
        printf("a case could not run\n");
        exit(2);
    }
    return Result;
}

static void Case(const char *What, void (*Test)(void))
{
    int Result;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child)
    {
        KeInitializeEvent(&Fdo.WakeDone, NotificationEvent, FALSE);
        Start();
        Test();
        _exit(0);
    }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result)
        return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) ? " (crashed)" : "");
}

int main(void)
{
    Case("sent, the system wakes", Wakes);
    Case("sent, ends without a wake", Ends);
    Case("sent, the device is removed", Removed);
    Case("sent only once", Twice);
    Case("never sent, the device is removed", NotArmed);
    Case("refused", Refused);
    Case("refused, the device is removed", RefusedRemoved);
    Case("refused, and sent again", RefusedAgain);
    Case("refused after an earlier one", RefusedLater);
    Case("refused while the device is removed", RefusedMeanwhile);
    Case("sent, a collection waits for the wake", WaitsForWake);
    Case("refused, a collection waits for the wake", ToldRefused);
    Case("refused, no collections", NoCollections);
    Case("ends just before the removal cancels it", EndsFirst);
    Case("the system wakes just before the removal cancels it", WakesFirst);
    Case("ends only after it was cancelled", EndsLater);
    Case("the device is removed before the callback runs", EndsSlowly);
    Case("the device is removed before the request is made", NotSentYet);
    Case("the device is removed before the request arrives", NotHereYet);
    Case("sent again after it ended just before a cancel", Again);
    Case("the request of somebody else comes first", Foreign);
    Case("the request of somebody else comes later", ForeignLater);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
