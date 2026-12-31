/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise shutdown registration in both raw input wait loops
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <psdk/ntstatus.h>

typedef int32_t NTSTATUS, LONG, BOOL;
typedef uint32_t ULONG;
typedef void VOID, *PVOID, *PUSER_SESSION, *PKEVENT, *HWINSTA;
typedef int KWAIT_BLOCK;

#define NTAPI
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((s) >= 0)
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define ASSERT(e) do { if (!(e)) { fprintf(stderr, "Assertion failed: %s\n", #e); exit(1); } } while (0)
#define TRACE(...) ((void)0)
#define ERR(...) ((void)0)

typedef struct { ULONG dwTIFlags; } CLIENT;
static CLIENT Client;
static struct { ULONG TIF_flags; CLIENT *pClientInfo; } Thread = { 0, &Client }, *ptiRawInput;
static struct { int Request; } Change, *gConsoleInputChange = &Change;
static int ActiveSession, OtherSession, Event, Timer, Key;
static PVOID gpDisplaySession, MasterTimer = &Timer;
static BOOL gbConsoleInputStarted, WithKey;
static NTSTATUS Result;
static unsigned Registrations, Waits, BadWaits, Devices, Hid, Touch, Failures;

#define HIDINPUT_MAX_DEVICES 8
#define HIDINPUT_MAX_RAW_DEVICES 16
#define TOUCHINPUT_MAX_DEVICES 4
#define INPUT_MAX_DEVICES 16
#define TIF_SYSTEMTHREAD 0x00000004
#define GetW32ThreadInfo() (&Thread)
#define KeSetPriorityThread(...) ((void)0)
#define UserGetCurrentSession() (&ActiveSession)
#define ReadPointerAcquire(p) (*(p))
#define ObOpenObjectByPointer(...) STATUS_SUCCESS
#define UserSetProcessWindowStation(h) ((void)sizeof(h))
#define UserEnterExclusive() ((void)0)
#define UserEnterShared() ((void)0)
#define UserLeave() ((void)0)
#define StartTheTimers() ((void)0)
#define ProcessTimers(x) TRUE
#define PsIsThreadTerminating(t) FALSE
#define ConsoleInputApply() (gbConsoleInputStarted = TRUE)
#define AssistKeyOpen() (WithKey ? &Key : NULL)
#define HidInputPrepareWait(...) 0
#define TouchInputPrepareWait(...) 0
#define InputDevicesPrepareWait(...) 0
#define InputDevicesSignaled(p) FALSE
#define HidInputSignaled(p) FALSE
#define TouchInputSignaled(p) FALSE
#define InputDevicesProcess() abort()
#define HidInputProcess() FALSE
#define TouchInputProcess() FALSE
#define IntLastInputTick(x) abort()
#define SynchronizeDriver(x) abort()
#define UserRedrawDesktopPicture() abort()
#define InputDevicesStop() (++Devices)
#define HidInputStop() (++Hid)
#define TouchInputStop() (++Touch)
#define KeWaitForMultipleObjects(count, objects, ...) Wait(count, objects, WaitBlockArray)

static NTSTATUS
PoRequestShutdownEvent(PVOID *Object)
{
    ++Registrations;
    *Object = NT_SUCCESS(Result) ? &Event : NULL;
    return Result;
}

static NTSTATUS
Wait(ULONG Count, PVOID *Objects, KWAIT_BLOCK *Blocks)
{
    BOOL Display = gpDisplaySession == &ActiveSession;

    ASSERT(Blocks != NULL);
    ASSERT(Waits == 0);
    ++Waits;
    if (Objects[0] != &Event)
        ++BadWaits;
    ASSERT(Objects[1] == MasterTimer);
    ASSERT(Count == (Display ? 3u + WithKey : 2u));
    if (Display)
    {
        ASSERT(Objects[2] == &Change.Request);
        if (WithKey)
            ASSERT(Objects[3] == &Key);
    }
    return STATUS_WAIT_0;
}

#include "raw_input_shutdown.h"

static void
CheckRegistration(BOOL Display, BOOL KeyPresent, NTSTATUS Status)
{
    Registrations = Waits = BadWaits = Devices = Hid = Touch = 0;
    gpDisplaySession = Display ? &ActiveSession : &OtherSession;
    WithKey = KeyPresent;
    Result = Status;
    RawInputThreadMain();
    if (Registrations != 1 || Waits != (unsigned)NT_SUCCESS(Status) || BadWaits ||
        Devices != (unsigned)Display || Hid != (unsigned)Display || Touch != (unsigned)Display || gbConsoleInputStarted)
    {
        fprintf(stderr, "display %d key %d status %08x registrations %u waits %u invalid %u stops %u/%u/%u active %d\n",
                Display, KeyPresent, (unsigned)Status, Registrations, Waits, BadWaits, Devices, Hid, Touch, gbConsoleInputStarted);
        ++Failures;
    }
}

int main(void)
{
    static const NTSTATUS Results[] = { STATUS_SUCCESS, STATUS_SYSTEM_SHUTDOWN, STATUS_INSUFFICIENT_RESOURCES };
    unsigned i;

    for (i = 0; i < RTL_NUMBER_OF(Results); ++i)
    {
        CheckRegistration(FALSE, FALSE, Results[i]);
        CheckRegistration(TRUE, FALSE, Results[i]);
        CheckRegistration(TRUE, TRUE, Results[i]);
    }
    printf("9 cases, %u failures\n", Failures);
    return Failures != 0;
}
