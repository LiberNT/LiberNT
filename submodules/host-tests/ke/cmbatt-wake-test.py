# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Wake requests of the battery driver that are refused, or end while they are cancelled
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
static void (*AfterIdle)(void);
static LONG InterlockedExchange(volatile LONG *p, LONG v) { LONG o = *p; *p = v; if (!v && AfterIdle) { void (*Now)(void) = AfterIdle; AfterIdle = NULL; Now(); } return o; }
static LONG InterlockedCompareExchange(volatile LONG *p, LONG v, LONG c) { LONG o = *p; if (o == c) *p = v; return o; }

#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
#define IoCopyCurrentIrpStackLocationToNext(i) ((void)(i))
#define IoSkipCurrentIrpStackLocation(i) ((void)(i))
#define IoMarkIrpPending(i) (Marked = 1)
#define IoSetCompletionRoutine(i, f, c, s, e, x) ((i)->Completion = (f), (i)->Context = (c))
#define PoStartNextPowerIrp(i) ((void)(i))

/* The power manager: one request at a time, which is freed once the callback has returned */
static int Requests;
static IRP Wakes[8], Other;
#define Wake Wakes[Requests]
static PIRP Pending;
static REQUEST_POWER_COMPLETE *Callback;
static PVOID CallbackContext;
static PDEVICE_OBJECT CallbackDevice;
static int Refuse, Late, Cancelled, Lower, Held, Ending, Marked, Asking, Waits, Passed;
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
    Callback(CallbackDevice, IRP_MN_WAIT_WAKE, (POWER_STATE){0}, CallbackContext, &IoStatus);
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
    CallbackDevice = Device;
    Wake = (IRP){0};
    Ending = Cancelled = Lower = Held = Marked = 0;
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
#define PAGED_CODE()
#define DbgPrint(...) ((void)0)
#define ASSERT(c) ((void)(c))
#define IRP_MN_POWER_SEQUENCE 1
#define RTL_CONSTANT_STRING(s) {0}
#define PLUGPLAY_REGKEY_DEVICE 1
#define KEY_SET_VALUE 2
#define REG_DWORD 4
#define PowerSystemUnspecified 0
#define IoOpenDeviceRegistryKey(d, t, a, h) (*(h) = 0, KeyStatus)
#define ZwSetValueKey(h, n, t, k, v, l) (Stored = *(v), STATUS_SUCCESS)
#define ZwClose(h) ((void)(h))
#define IoReleaseRemoveLockAndWait(l, t) ((void)(l))
#define CmBattWmiDeRegistration(x) ((void)(x))
#define BatteryClassUnload(d) STATUS_SUCCESS
#define IoDetachDevice(d) ((void)(d))
#define IoDeleteDevice(d) do { if (Pending && !Asking && !Ending) Fail("the device is deleted while its request is open"); Deleted++; } while (0)
typedef struct { int Unused; } UNICODE_STRING;
typedef int HANDLE;
enum { CmBattAcAdapter, CmBattBattery };
typedef struct {
    int FdoType, DeviceId; PDEVICE_OBJECT DeviceObject, FdoDeviceObject, PdoDeviceObject, AttachedDevice; PIRP PowerIrp; POWER_STATE PowerState;
    volatile LONG WakeState; KEVENT WakeDone; BOOLEAN WaitWakeEnable; int RemoveLock; PVOID ClassData;
    struct { PVOID Context; void (*UnregisterForDeviceNotifications)(PVOID, PVOID); } AcpiInterface;
} CMBATT_DEVICE_EXTENSION, *PCMBATT_DEVICE_EXTENSION;
static int CmBattDebug, Deleted, Stored = -1, Unregistered;
static NTSTATUS KeyStatus;
static CMBATT_DEVICE_EXTENSION Battery;
static DEVICE_OBJECT Fdo = {&Battery}, Acpi;
static PDEVICE_OBJECT AcAdapterPdo;
static void CmBattNotifyHandler(void) { }
static void Unregister(PVOID Context, PVOID Handler) { Unregistered++; }
static void IoCompleteRequest(PIRP Irp, int Boost) { if (Irp != &Wake) Fail("a wrong completion"); CompleteWake(); }
void CmBattWaitWakeLoop(PDEVICE_OBJECT, UCHAR, POWER_STATE, PVOID, PIO_STATUS_BLOCK), CmBattArmWake(PCMBATT_DEVICE_EXTENSION), CmBattDisarmWake(PCMBATT_DEVICE_EXTENSION);
static NTSTATUS CmBattSetWaitWake(PCMBATT_DEVICE_EXTENSION, BOOLEAN);
NTSTATUS CmBattPowerDispatch(PDEVICE_OBJECT, PIRP), CmBattRemoveDevice(PDEVICE_OBJECT, PIRP);
#define DONE Battery.WakeDone
static void Start(void)
{
    Battery.FdoType = CmBattBattery;
    Battery.DeviceObject = Battery.FdoDeviceObject = &Fdo;
    Battery.AttachedDevice = &Acpi;
    Battery.PowerState.SystemState = PowerSystemSleeping3;
    Battery.AcpiInterface.UnregisterForDeviceNotifications = Unregister;
}
static NTSTATUS Dispatch(PIRP Irp) { return CmBattPowerDispatch(&Fdo, Irp); }
static void On(void) { if (CmBattSetWaitWake(&Battery, TRUE) != STATUS_SUCCESS || Stored != 1) Fail("it cannot be turned on"); }
static void Off(void) { if (CmBattSetWaitWake(&Battery, FALSE) != STATUS_SUCCESS || Stored != 0) Fail("it cannot be turned off"); }
static void Remove(void) { CmBattRemoveDevice(&Fdo, NULL); if (Deleted != 1 || Unregistered != 1) Fail("the device is not removed"); }
"""

MAIN = r"""
static void Expect(int Open, int Sent)
{
    if (Requests != Sent) Fail("the number of requests is wrong");
    if (Open != (Pending != NULL)) Fail(Open ? "nobody waits for a wake" : "a request is left");
}
static void Ends(void) { Finish(STATUS_CANCELLED); }
static void Wakes_(void) { Finish(STATUS_SUCCESS); }
static void Wakes1(void) { On(); Wakes_(); Expect(1, 2); Off(); Expect(0, 2); }
static void Ends1(void) { On(); Ends(); Expect(0, 1); On(); Expect(1, 2); }
static void TurnedOff(void) { On(); Off(); Expect(0, 1); On(); Expect(1, 2); }
static void Removed(void) { On(); Remove(); Expect(0, 1); }
static void Adapter(void) { Battery.FdoType = CmBattAcAdapter; On(); Remove(); Expect(0, 1); }
static void Twice(void) { On(); On(); Expect(1, 1); }
static void NeverOn(void) { Off(); Remove(); Expect(0, 0); }
static void CannotWake(void) { Battery.PowerState.SystemState = PowerSystemUnspecified; On(); Expect(0, 0); Remove(); }
static void NoKey(void) { KeyStatus = STATUS_INSUFFICIENT_RESOURCES; if (CmBattSetWaitWake(&Battery, TRUE) != KeyStatus) Fail("the error is lost"); Expect(0, 0); }
static void Refused(void) { Refuse = 1; On(); Expect(0, 0); Off(); Refuse = 0; On(); Expect(1, 1); }
static void RefusedNext(void) { On(); Refuse = 1; Wakes_(); Expect(0, 1); }
static void RefusedNextOff(void) { RefusedNext(); Off(); Expect(0, 1); }
static void RefusedNextRemoved(void) { RefusedNext(); Remove(); Expect(0, 1); }
static void RefusedNextOn(void) { RefusedNext(); Refuse = 0; On(); Expect(1, 2); }
static void RefusedNextMeanwhile(void) { On(); Refuse = 1; Meanwhile = Remove; Wakes_(); if (Waits && !DONE) Fail("nobody tells the one who waits"); Expect(0, 1); }
static void EndsThenOff(void) { On(); BeforeCancel = Ends; Off(); Expect(0, 1); }
static void EndsThenRemoved(void) { On(); BeforeCancel = Ends; Remove(); Expect(0, 1); }
static void WakesThenOff(void) { On(); BeforeCancel = Wakes_; Off(); Expect(0, 1); }
static void EndsLater(void) { On(); AfterCancel = Ends; Off(); if (AfterCancel) Ends(); Expect(0, 1); }
static void BeforeTheCallback(void) { On(); BeforeCallback = Remove; Ends(); if (Waits && !DONE) Fail("nobody tells the one who waits"); Expect(0, 1); }
static void NextNotSentYet(void) { On(); Meanwhile = Remove; Wakes_(); if (Waits && !DONE) Fail("nobody tells the one who waits"); Expect(0, 2); }
static void InTheCallback(void) { On(); AfterIdle = Remove; Wakes_(); if (AfterIdle) Remove(); if (Pending) Fail("a request is left"); }
static void EndsAfterRemoval(void) { On(); AfterCancel = Ends; Remove(); Expect(0, 1); }
static void NotHereYet(void) { Late = 1; On(); Remove(); if (Late) Deliver(); Expect(0, 1); }
static void Foreign(void) { Late = 1; On(); Dispatch(&Other); if (Passed != 1) Fail("the request of somebody else is not passed on"); Deliver(); Ends(); Expect(0, 1); }
static void ForeignLater(void) { On(); Dispatch(&Other); if (Passed != 1) Fail("the request of somebody else is not passed on"); Off(); Expect(0, 1); }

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
    Case("the system wakes, and it waits for the next wake", Wakes1);
    Case("ends without a wake, then turned on again", Ends1);
    Case("turned off and on again", TurnedOff);
    Case("the battery is removed", Removed);
    Case("the adapter is removed", Adapter);
    Case("turned on twice", Twice);
    Case("never turned on", NeverOn);
    Case("a device that cannot wake the system", CannotWake);
    Case("the setting cannot be stored", NoKey);
    Case("refused, then turned on again", Refused);
    Case("the next request is refused", RefusedNext);
    Case("the next request is refused, then turned off", RefusedNextOff);
    Case("the next request is refused, then removed", RefusedNextRemoved);
    Case("the next request is refused, then turned on", RefusedNextOn);
    Case("the next request is refused while the battery is removed", RefusedNextMeanwhile);
    Case("ends just before it is turned off", EndsThenOff);
    Case("ends just before the battery is removed", EndsThenRemoved);
    Case("the system wakes just before it is turned off", WakesThenOff);
    Case("ends only after it was cancelled", EndsLater);
    Case("removed before the callback runs", BeforeTheCallback);
    Case("removed before the next request is made", NextNotSentYet);
    Case("removed while the callback runs", InTheCallback);
    Case("removed, and the request ends a little later", EndsAfterRemoval);
    Case("removed before the request arrives", NotHereYet);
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


def read(name):
    return (options.root / 'drivers/acpi/cmbatt' / name).read_text(encoding='latin-1').replace('\r\n', '\n')


source = read('cmbpnp.c') + read('cmbwmi.c')
states = '\n'.join(re.findall(r'(?m)^#define \w*_WAKE_[A-Z]+ +\d+', read('cmbatt.h')))
# A source without them does not keep the request
NEW = ('CmBattArmWake', 'CmBattDisarmWake', 'CmBattWakeEnded')


def function(name):
    found = re.search(r'(?m)^(?:static\s+)?(?:VOID|NTSTATUS)\s+(?:NTAPI\s+)?' + name + r'\([^;{]*?\)\s*\{.*?^\}\n', source, re.S)
    if not found and name in NEW:
        return ''
    return found.group(0)


code = [PREFIX, states, DRIVER] + [function(name) for name in NEW + ('CmBattWaitWakeLoop', 'CmBattSetWaitWake', 'CmBattPowerDispatch', 'CmBattRemoveDevice')] + [MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
