/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that a request for a power button event is completed once, whoever completes it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "drivers/input/i8042prt/keyboard.c"
#include <hostrt.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

static void Fail(const char *Why)
{
    printf("  %s\n", Why);
    fflush(stdout);
    _exit(1);
}

/* A request that is completed belongs to nobody here any more: its page cannot be touched */
static struct { PIRP Irp; int Done, Pending; NTSTATUS Status; ULONG_PTR Information; ULONG Event; } Log[2];
static ULONG Buffers[2];

static PIRP NewIrp(int n)
{
    PIRP Irp = mmap(NULL, (size_t)getpagesize(), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    PIO_STACK_LOCATION Stack;
    if (Irp == MAP_FAILED)
        Fail("no memory for a request");
    HostInitializeIrp(Irp, IoSizeOfIrp(1), 1);
    Irp->AssociatedIrp.SystemBuffer = &Buffers[n];
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_GET_SYS_BUTTON_EVENT;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = sizeof(ULONG);
    return Log[n].Irp = Irp;
}

VOID IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    int n = Irp == Log[1].Irp;
    (void)PriorityBoost;
    if (Log[n].Done++)
        Fail("the request is completed twice");
    Log[n].Pending = (IoGetCurrentIrpStackLocation(Irp)->Control & SL_PENDING_RETURNED) != 0;
    Log[n].Status = Irp->IoStatus.Status;
    Log[n].Information = Irp->IoStatus.Information;
    Log[n].Event = Buffers[n];
    mprotect(Irp, (size_t)getpagesize(), PROT_NONE);
}

NTSTATUS IoRegisterDeviceInterface(PDEVICE_OBJECT PhysicalDeviceObject, const GUID *InterfaceClassGuid, PUNICODE_STRING ReferenceString, PUNICODE_STRING SymbolicLinkName)
{
    (void)PhysicalDeviceObject;
    (void)InterfaceClassGuid;
    (void)ReferenceString;
    (void)SymbolicLinkName;
    return STATUS_SUCCESS;
}

NTSTATUS IoSetDeviceInterfaceState(PUNICODE_STRING SymbolicLinkName, BOOLEAN Enable)
{
    (void)SymbolicLinkName;
    (void)Enable;
    return STATUS_SUCCESS;
}

/* The work item runs on another processor after the interlocked operation RunAt */
static int Step, RunAt = -1;
static ULONG Press;
static I8042_KEYBOARD_EXTENSION Extension;
static DEVICE_OBJECT Device = { .DeviceExtension = &Extension };

static void Others(void)
{
    if (RunAt < 0 || Step++ != RunAt)
        return;
    RunAt = -1;
    if (Press)
        Extension.LastPowerKey = Press;
    i8042PowerWorkItem(&Device, &Extension);
}

PVOID InterlockedCompareExchangePointer(PVOID volatile *Destination, PVOID Exchange, PVOID Comperand)
{
    PVOID Old = __sync_val_compare_and_swap(Destination, Comperand, Exchange);
    Others();
    return Old;
}

LONG InterlockedExchange(LONG volatile *Target, LONG Value)
{
    LONG Old = __sync_lock_test_and_set(Target, Value);
    Others();
    return Old;
}

LONG InterlockedCompareExchange(LONG volatile *Destination, LONG Exchange, LONG Comperand)
{
    LONG Old = __sync_val_compare_and_swap(Destination, Comperand, Exchange);
    Others();
    return Old;
}

/* What the driver returns has to match what was done to the request */
static NTSTATUS Ask(int n)
{
    NTSTATUS Status = i8042KbdDeviceControl(&Device, NewIrp(n));
    if (Status != STATUS_PENDING && !Log[n].Done)
        Fail("the request is neither pending nor completed");
    if (Log[n].Done && Log[n].Pending != (Status == STATUS_PENDING))
        Fail("the request is completed before it is marked pending");
    if (!Log[n].Done && (!(IoGetCurrentIrpStackLocation(Log[n].Irp)->Control & SL_PENDING_RETURNED) || Extension.PowerIrp != Log[n].Irp))
        Fail("the request is lost");
    return Status;
}

static void PressNow(ULONG Key)
{
    Extension.LastPowerKey = Key;
    i8042PowerWorkItem(&Device, &Extension);
}

static int Got(int n, ULONG Key)
{
    return Log[n].Done == 1 && Log[n].Status == STATUS_SUCCESS && Log[n].Information == 4 && Log[n].Event == Key;
}

static int KeyAfter(void)
{
    Ask(0);
    if (Log[0].Done)
        return 0;
    PressNow(SYS_BUTTON_POWER);
    return Got(0, SYS_BUTTON_POWER) && !Extension.PowerIrp;
}

static int KeyBefore(void)
{
    Extension.LastPowerKey = SYS_BUTTON_SLEEP;
    Ask(0);
    return Got(0, SYS_BUTTON_SLEEP) && !Extension.PowerIrp && !Extension.LastPowerKey;
}

static int Second(void)
{
    Ask(0);
    Ask(1);
    if (Log[0].Done || Log[1].Done != 1 || Log[1].Status != STATUS_INVALID_PARAMETER)
        return 0;
    PressNow(SYS_BUTTON_POWER);
    return Got(0, SYS_BUTTON_POWER);
}

static int TwoInTurn(void)
{
    if (!KeyAfter())
        return 0;
    Ask(1);
    if (Log[1].Done)
        return 0;
    PressNow(SYS_BUTTON_SLEEP);
    return Got(1, SYS_BUTTON_SLEEP);
}

static int Meanwhile(int At, ULONG Key)
{
    RunAt = At;
    Press = Key;
    Ask(0);
    return RunAt == -1 && Got(0, SYS_BUTTON_POWER) && !Extension.PowerIrp && !Extension.LastPowerKey;
}

static int PressAtOnce(void) { return Meanwhile(0, SYS_BUTTON_POWER); }
static int PressLater(void) { return Meanwhile(1, SYS_BUTTON_POWER); }
static int WorkAtOnce(void) { Extension.LastPowerKey = SYS_BUTTON_POWER; return Meanwhile(0, 0); }
static int WorkLater(void) { Extension.LastPowerKey = SYS_BUTTON_POWER; return Meanwhile(1, 0); }

static int CapsChange(void)
{
    Extension.NewCaps = SYS_BUTTON_POWER;
    RunAt = 0;
    Ask(0);
    return Log[0].Done == 1 && Log[0].Status == STATUS_UNSUCCESSFUL && !Extension.PowerIrp;
}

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

static void Case(const char *What, int (*Test)(void))
{
    int Result;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child)
        _exit(Test() ? 0 : 1);
    Result = WaitForCase(Child);
    Cases++;
    if (!Result)
        return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) || WEXITSTATUS(Result) > 1 ? " (uses the request after it was completed)" : "");
}

int main(void)
{
    Case("key after the request", KeyAfter);
    Case("key before the request", KeyBefore);
    Case("two requests, one after the other", TwoInTurn);
    Case("second request while one waits", Second);
    Case("key as soon as the request waits", PressAtOnce);
    Case("key right after the last key was looked up", PressLater);
    Case("key before the request, work item as soon as it waits", WorkAtOnce);
    Case("key before the request, work item once the key was looked up", WorkLater);
    Case("new button as soon as the request waits", CapsChange);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
