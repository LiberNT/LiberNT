# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Wake requests of the USB port driver that are refused, or end while they are cancelled
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r"""
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
#define IN
#define NTAPI
#define VOID void
#define TRUE 1
#define FALSE 0
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_CONTINUE_COMPLETION 0
#define STATUS_MORE_PROCESSING_REQUIRED ((NTSTATUS)0xC0000016)
#define STATUS_CANCELLED ((NTSTATUS)0xC0000120)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define IRP_MN_WAIT_WAKE 0
#define IRP_MN_SET_POWER 2
#define IRP_MN_QUERY_POWER 3
#define IO_NO_INCREMENT 0
#define KeSetEvent(e, i, w) (*(e) = 1)
#define KeClearEvent(e) (*(e) = 0)
enum { PowerSystemWorking = 1, PowerSystemSleeping3 = 4, PowerDeviceUnspecified = 0, PowerDeviceD2 = 3, SystemPowerState = 0, DevicePowerState = 1, Executive = 0, KernelMode = 0 };
typedef void *PVOID;
typedef uint8_t UCHAR, BOOLEAN, KIRQL;
typedef uint32_t ULONG;
typedef int32_t LONG, NTSTATUS;
typedef int KEVENT, KSPIN_LOCK, SYSTEM_POWER_STATE;
typedef struct { NTSTATUS Status; uintptr_t Information; } IO_STATUS_BLOCK, *PIO_STATUS_BLOCK;
typedef struct _DEVICE_OBJECT { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef union { int SystemState, DeviceState; } POWER_STATE;
typedef struct { UCHAR MinorFunction; struct { struct { int Type; POWER_STATE State; } Power; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct _IRP IRP, *PIRP;
typedef NTSTATUS IO_COMPLETION_ROUTINE(PDEVICE_OBJECT, PIRP, PVOID);
struct _IRP { IO_STATUS_BLOCK IoStatus; PVOID CancelRoutine; BOOLEAN PendingReturned; IO_STACK_LOCATION Stack; IO_COMPLETION_ROUTINE *Completion; PVOID Context; };
typedef void REQUEST_POWER_COMPLETE(PDEVICE_OBJECT, UCHAR, POWER_STATE, PVOID, PIO_STATUS_BLOCK);
static void Fail(const char *What) { printf("  %s\n", What); fflush(stdout); _exit(1); }
static LONG InterlockedExchange(volatile LONG *p, LONG v) { LONG o = *p; *p = v; return o; }
static LONG InterlockedCompareExchange(volatile LONG *p, LONG v, LONG c) { LONG o = *p; if (o == c) *p = v; return o; }

#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
#define IoCopyCurrentIrpStackLocationToNext(i) ((void)(i))
#define IoSkipCurrentIrpStackLocation(i) ((void)(i))
#define IoMarkIrpPending(i) (Marked = 1)
#define IoSetCompletionRoutine(i, f, c, s, e, x) ((i)->Completion = (f), (i)->Context = (c))
#define PoStartNextPowerIrp(i) ((void)(i))

/* The power manager: one request at a time, which is freed once the callback has returned */
static IRP Wake, Other;
static PIRP Pending;
static REQUEST_POWER_COMPLETE *Callback;
static PVOID CallbackContext;
static int Refuse, Requests, Late, Cancelled, Lower, Held, Ending, Marked, Asking, Waits, Passed;
/* What another processor does in the meantime */
static void (*Meanwhile)(void), (*BeforeCancel)(void), (*BeforeCallback)(void), (*AfterCancel)(void);
static NTSTATUS Dispatch(PIRP Irp);
static void Run(void (**Hook)(void)) { void (*Now)(void) = *Hook; *Hook = NULL; if (Now) Now(); }
static void Over(void)
{
    IO_STATUS_BLOCK IoStatus = Wake.IoStatus;
    Ending = 1;
    Pending = NULL;
    Run(&BeforeCallback);
    Callback(NULL, IRP_MN_WAIT_WAKE, (POWER_STATE){0}, CallbackContext, &IoStatus);
    if (!Pending) Ending = 0;
}
static void Finish(NTSTATUS Status)
{
    if (!Pending || Held || !Lower) Fail("nothing was requested");
    Lower = 0;
    Wake.IoStatus.Status = Status;
    if (Wake.Completion && Wake.Completion(NULL, &Wake, Wake.Context) == STATUS_MORE_PROCESSING_REQUIRED) { Held = 1; return; }
    Over();
}
static void CompleteWake(void)
{
    if (!Pending || Lower) Fail("a request is completed that the driver does not have");
    Held = 0;
    Over();
}
static NTSTATUS PoCallDriver(PDEVICE_OBJECT Device, PIRP Irp)
{
    if (Irp == &Other) { if (Irp->Completion) Fail("the request of somebody else is kept"); Passed++; return STATUS_PENDING; }
    Lower = 1;
    if (Cancelled) Finish(STATUS_CANCELLED);
    return STATUS_PENDING;
}
static void Deliver(void)
{
    NTSTATUS Status;
    Late = 0;
    Status = Dispatch(&Wake);
    if (Marked && Status != STATUS_PENDING) Fail("marked pending, but not returned so");
}
static NTSTATUS PoRequestPowerIrp(PDEVICE_OBJECT Device, UCHAR Minor, POWER_STATE State, REQUEST_POWER_COMPLETE *Function, PVOID Context, PIRP *Irp)
{
    if (Pending) Fail("a second request is sent");
    Asking = 1;
    Run(&Meanwhile);
    Asking = 0;
    if (Refuse) return STATUS_INSUFFICIENT_RESOURCES;
    Requests++;
    Callback = Function;
    CallbackContext = Context;
    Wake = (IRP){0};
    Cancelled = Lower = Held = Marked = 0;
    *Irp = Pending = &Wake;
    if (!Late) Deliver();
    return STATUS_PENDING;
}
static BOOLEAN IoCancelIrp(PIRP Irp)
{
    Run(&BeforeCancel);
    if (Ending) Fail("a request is cancelled while it is freed");
    if (!Irp || Irp != Pending) Fail("a request is cancelled that does not exist");
    Cancelled = 1;
    if (Lower && !AfterCancel) Finish(STATUS_CANCELLED);
    return TRUE;
}
static NTSTATUS KeWaitForSingleObject(KEVENT *Event, int Reason, int Mode, BOOLEAN Alertable, PVOID Timeout)
{
    if (Asking || Ending) { Waits = 1; return STATUS_SUCCESS; }
    if (Late) Deliver();
    Run(&AfterCancel);
    if (!*Event) Fail("it waits for ever");
    return STATUS_SUCCESS;
}
"""

DRIVER = r"""
#define DPRINT(...) ((void)0)
#define KeAcquireSpinLock(l, i) do { if ((*(l))++) Fail("a lock is taken twice"); *(i) = 0; } while (0)
#define KeReleaseSpinLock(l, i) ((void)(i), (*(l))--)
typedef struct {
    struct { PDEVICE_OBJECT LowerPdoDevice, LowerDevice; } CommonExtension; struct { int SystemWake, DeviceWake; } Capabilities;
    KSPIN_LOCK PowerWakeSpinLock; volatile LONG HcWakeState; PIRP HcWakeIrp; KEVENT HcWakeDone; PDEVICE_OBJECT RootHubPdo;
} USBPORT_DEVICE_EXTENSION, *PUSBPORT_DEVICE_EXTENSION;
typedef struct { PIRP WakeIrp; } USBPORT_RHDEVICE_EXTENSION, *PUSBPORT_RHDEVICE_EXTENSION;
static USBPORT_DEVICE_EXTENSION Fdo;
static USBPORT_RHDEVICE_EXTENSION Hub;
static DEVICE_OBJECT FdoDevice = {&Fdo}, HubDevice = {&Hub};
static IRP Waiting;
static int Completed;
static PVOID IoSetCancelRoutine(PIRP Irp, PVOID Routine) { PVOID Old = Irp->CancelRoutine; Irp->CancelRoutine = Routine; return Old; }
static void IoCompleteRequest(PIRP Irp, int Boost) { if (Irp == &Wake) { CompleteWake(); return; } if (Irp != &Waiting || Fdo.PowerWakeSpinLock) Fail("a wrong completion"); Completed++; }
void USBPORT_ArmHcWake(PDEVICE_OBJECT), USBPORT_DisarmHcWake(PDEVICE_OBJECT);
#define WAKE_STATE Fdo.HcWakeState
#define DONE Fdo.HcWakeDone
#define AGAIN 0
/* The root hub waits for a wake */
static void Start(void)
{
    Fdo.Capabilities.SystemWake = PowerSystemSleeping3;
    Fdo.Capabilities.DeviceWake = PowerDeviceD2;
    Fdo.RootHubPdo = &HubDevice;
    Waiting.CancelRoutine = &Waiting;
    Hub.WakeIrp = &Waiting;
}
static void Arm(void) { USBPORT_ArmHcWake(&FdoDevice); }
static void Disarm(void) { USBPORT_DisarmHcWake(&FdoDevice); }
NTSTATUS USBPORT_HcWake(PDEVICE_OBJECT, PIRP);
static NTSTATUS Dispatch(PIRP Irp) { return USBPORT_HcWake(&FdoDevice, Irp); }
"""

MAIN = r"""
static void Expect(LONG State, int Sent)
{
    if ((WAKE_STATE != 0) != (State != 0)) Fail("the state is wrong");
    if (Requests != Sent) Fail("the number of requests is wrong");
    if ((State != 0) != (Pending != NULL)) Fail("the state and the request do not match");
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
static void Foreign(void) { Late = 1; Arm(); Dispatch(&Other); if (Passed != 1) Fail("the request of somebody else is not passed on"); Deliver(); Finish(STATUS_CANCELLED); Expect(0, 1); }
static void ForeignLater(void) { Arm(); Dispatch(&Other); if (Passed != 1) Fail("the request of somebody else is not passed on"); Finish(STATUS_CANCELLED); Expect(0, 1); }
/* Another processor has begun to disarm it, and waits */
static void Disarming(void) { DONE = 0; WAKE_STATE = 2; }
static void RefusedMeanwhile(void) { Refuse = 1; Meanwhile = Disarming; Arm(); if (!DONE) Fail("nobody tells the one who waits"); Expect(0, 0); }
static void Told(int Times, NTSTATUS Status)
{
    if (Completed != Times || (Times != 0) != (Hub.WakeIrp == NULL)) Fail("the request of the root hub is wrong");
    if (Times && Waiting.IoStatus.Status != Status) Fail("the request of the root hub ends with another status");
}
static void HubWakes(void) { Arm(); Told(0, 0); Finish(STATUS_SUCCESS); Told(1, STATUS_SUCCESS); }
static void HubWaits(void) { Arm(); Finish(STATUS_CANCELLED); Told(1, STATUS_CANCELLED); }
static void HubRefused(void) { Refuse = 1; Arm(); Told(1, STATUS_INSUFFICIENT_RESOURCES); }
static void HubFails(void) { Arm(); Finish(STATUS_UNSUCCESSFUL); Told(1, STATUS_UNSUCCESSFUL); }
static void HubRemoved(void) { Arm(); Disarm(); Told(0, 0); }
static void HubCancelling(void) { Arm(); Waiting.CancelRoutine = NULL; Finish(STATUS_UNSUCCESSFUL); if (Completed) Fail("the request of the root hub is completed twice"); }
static void CannotWake(void) { Fdo.Capabilities.DeviceWake = PowerDeviceUnspecified; Arm(); Expect(0, 0); }

static int Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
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
        Start();
        Test();
        _exit(0);
    }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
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
    Case("sent, the root hub is told of the wake", HubWakes);
    Case("ends without a wake, the request of the root hub ends with it", HubWaits);
    Case("refused, the request of the root hub fails with it", HubRefused);
    Case("fails, the request of the root hub fails with the same status", HubFails);
    Case("the device is removed, the request of the root hub is kept", HubRemoved);
    Case("fails while the request of the root hub is cancelled, only the cancel completes it", HubCancelling);
    Case("the controller cannot wake the system", CannotWake);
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
"""

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (options.root / 'drivers/usb/usbport/power.c').read_text(encoding='latin-1').replace('\r\n', '\n')


states = '\n'.join(re.findall(r'(?m)^#define \w*_WAKE_[A-Z]+ +\d+', (options.root / 'drivers/usb/usbport/usbport.h').read_text(encoding='latin-1')))
# A source without them does not keep the request
NEW = ('USBPORT_HcWakeEnded', 'USBPORT_EndPdoWaitWake')


def function(name):
    found = re.search(r'(?m)^(?:static\s+)?(?:VOID|BOOLEAN|NTSTATUS)\s+(?:NTAPI\s+)?' + name + r'\([^;{]*?\)\s*\{.*?^\}\n', source, re.S)
    if not found and name in NEW:
        return ''
    return found.group(0)


code = [PREFIX, states, DRIVER] + [function(name) for name in ('USBPORT_EndPdoWaitWake', 'USBPORT_CompletePdoWaitWake', 'USBPORT_HcWakeComplete', 'USBPORT_ArmHcWake', 'USBPORT_DisarmHcWake', 'USBPORT_HcWakeEnded', 'USBPORT_HcWake')] + [MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
