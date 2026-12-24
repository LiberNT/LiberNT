/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check ACPI D3hot state retention and separate power-state/wakeup resource references
 * COPYRIGHT:   Copyright 2026 Thanadis Charoenrujijin <name49843@gmail.com>
 */

#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define TRUE 1
#define FALSE 0
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define ACPI_DEBUG_PRINT(x) ((void)0)
#define ASSERT(x) do { if (!(x)) { printf("  ASSERT %s\n", #x); fflush(stdout); abort(); } } while (0)
#define ACPI_SUCCESS(s) (!(s))
#define ACPI_FAILURE(s) (s)
#define AE_OK 0
#define AE_ERROR 1
#define AE_NOT_FOUND 5
#define AE_BAD_PARAMETER 0x1001
#define return_VALUE(x) return x
#define min(a, b) ((a) < (b) ? (a) : (b))
#define ACPI_MAX_HANDLES 10
#define ACPI_POWER_RESOURCE_STATE_OFF 0x00
#define ACPI_POWER_RESOURCE_STATE_ON 0x01
#define ACPI_POWER_RESOURCE_STATE_UNKNOWN 0xFF
#define ACPI_POWER_DEVICE_NAME "Power Resource"
#define ACPI_POWER_CLASS "power_resource"
#define ACPI_SINGLE_NAME 1
#define ACPI_TYPE_INTEGER 1
#define acpi_device_name(d) ((d)->pnp.device_name)
#define acpi_device_class(d) ((d)->pnp.device_class)
#define acpi_device_bid(d) ((d)->pnp.bus_id)
#define acpi_driver_data(d) ((d)->driver_data)

typedef void VOID, *PVOID;
typedef unsigned char UINT8, BOOLEAN;
typedef unsigned int UINT32, ULONG, ACPI_STATUS;
typedef unsigned long long UINT64;
typedef struct acpi_device *ACPI_HANDLE;
typedef int KMUTEX;
typedef char acpi_bus_id[8];

static int MutexDepth;
#define Executive 0
#define KernelMode 0
#define KeInitializeMutex(m, l) (*(m) = 0)
#define KeWaitForSingleObject(m, r, w, a, t) (MutexDepth++, 0)
#define KeReleaseMutex(m, w) (MutexDepth--, 0)
#define ExAllocatePoolWithTag(t, s, g) calloc(1, s)
#define ExFreePoolWithTag(p, g) free(p)

struct list_head { struct list_head *next, *prev; };
#define INIT_LIST_HEAD(h) ((h)->next = (h)->prev = (h))
#define list_empty(h) ((h)->next == (h))
#define container_of(p, t, m) ((t *)((char *)(p) - offsetof(t, m)))
#define list_for_each_safe(p, n, h) for (p = (h)->next, n = p->next; p != (h); p = n, n = p->next)
static void list_add_tail(struct list_head *e, struct list_head *h) { e->next = h; e->prev = h->prev; h->prev->next = e; h->prev = e; }
static void list_del(struct list_head *e) { e->prev->next = e->next; e->next->prev = e->prev; }

typedef struct { ULONG Length; PVOID Pointer; } ACPI_BUFFER;
typedef union acpi_object
{
    UINT32 Type;
    struct { UINT32 Type; UINT64 Value; } Integer;
    struct { UINT32 SystemLevel, ResourceOrder; } PowerResource;
} ACPI_OBJECT;
struct acpi_object_list { UINT32 Count; ACPI_OBJECT *Pointer; };

#define ACPI_STATE_UNKNOWN 0xFF
#define ACPI_STATE_D0 0
#define ACPI_STATE_D1 1
#define ACPI_STATE_D2 2
#define ACPI_STATE_D3_HOT 3
#define ACPI_STATE_D3_COLD 4

struct acpi_handle_list { UINT32 count; ACPI_HANDLE handles[ACPI_MAX_HANDLES]; };
struct acpi_device
{
    ACPI_HANDLE handle;
    struct acpi_device *parent;
    struct { int power_manageable, force_power_state; } flags;
    struct { char bus_id[8], device_name[40], device_class[20]; } pnp;
    struct
    {
        int state;
        struct { int explicit_get, power_resources; } flags;
        struct { struct { int valid, explicit_set; } flags; struct acpi_handle_list resources; } states[ACPI_STATE_D3_COLD + 1];
    } power;
    struct
    {
        struct { int valid; } flags;
        struct acpi_handle_list resources;
        int prepare_count;
    } wakeup;
    KMUTEX power_lock;
    PVOID driver_data;
    int IsResource;
    int InitialOn;
    int Ps0Calls, Ps3Calls;
    int DswFails, OffFailures;
};

static int OnCalls, OffCalls;

int acpi_bus_get_device(ACPI_HANDLE handle, struct acpi_device **device);
static void acpi_bus_data_handler(void) { }
static ACPI_STATUS AcpiGetData(ACPI_HANDLE h, void (*Handler)(void), void **Out) { *Out = h; return AE_OK; }
static ACPI_STATUS AcpiGetName(ACPI_HANDLE h, int Type, ACPI_BUFFER *Buffer) { return AE_OK; }

static ACPI_STATUS acpi_evaluate_integer(ACPI_HANDLE h, const char *Name, void *Arguments, unsigned long long *Out)
{
    if (h->IsResource && !strcmp(Name, "_STA"))
    {
        *Out = h->InitialOn ? 1 : 0;
        return AE_OK;
    }
    return AE_NOT_FOUND;
}

static ACPI_STATUS AcpiEvaluateObject(ACPI_HANDLE h, const char *Name, void *Arguments, ACPI_BUFFER *Out)
{
    if (h->IsResource)
    {
        if (!Name)
        {
            memset(Out->Pointer, 0, sizeof(ACPI_OBJECT));
            return AE_OK;
        }
        if (!strcmp(Name, "_ON")) { OnCalls++; return AE_OK; }
        if (!strcmp(Name, "_OFF"))
        {
            OffCalls++;
            if (h->OffFailures == 0) return AE_OK;
            h->OffFailures--;
            return AE_ERROR;
        }
        return AE_NOT_FOUND;
    }
    if (!Name) return AE_NOT_FOUND;
    if (!strcmp(Name, "_PS0")) { h->Ps0Calls++; return AE_OK; }
    if (!strcmp(Name, "_PS3")) { h->Ps3Calls++; return AE_OK; }
    if (!strcmp(Name, "_DSW") && h->DswFails) return AE_ERROR;
    return AE_NOT_FOUND;
}

#include "acpi_power_d3hot_power.h"
#include "acpi_power_d3hot_bus.h"

static struct acpi_device Resource, WakeResource, DevA, DevB;

static void InitPowerResource(struct acpi_device *r, const char *Name, int InitialOn)
{
    memset(r, 0, sizeof(*r));
    r->handle = r;
    r->IsResource = 1;
    r->InitialOn = InitialOn;
    strcpy(r->pnp.bus_id, Name);
    ASSERT(acpi_power_add(r) == 0);
}

static void InitResource(int InitialOn)
{
    InitPowerResource(&Resource, "PWRS", InitialOn);
}

static void InitDevice(struct acpi_device *d, const char *Name, int HasPr3, int HasWake)
{
    memset(d, 0, sizeof(*d));
    d->handle = d;
    strcpy(d->pnp.bus_id, Name);
    d->flags.power_manageable = 1;
    d->power.state = ACPI_STATE_UNKNOWN;
    d->power.flags.power_resources = 1;
    d->power.states[ACPI_STATE_D0].flags.valid = 1;
    d->power.states[ACPI_STATE_D0].flags.explicit_set = 1;
    d->power.states[ACPI_STATE_D0].resources.count = 1;
    d->power.states[ACPI_STATE_D0].resources.handles[0] = &Resource;
    d->power.states[ACPI_STATE_D3_HOT].flags.valid = 1;
    d->power.states[ACPI_STATE_D3_HOT].flags.explicit_set = 1;
    if (HasPr3)
    {
        d->power.states[ACPI_STATE_D3_HOT].resources.count = 1;
        d->power.states[ACPI_STATE_D3_HOT].resources.handles[0] = &Resource;
        d->power.states[ACPI_STATE_D3_COLD].flags.valid = 1;
    }
    if (HasWake)
    {
        d->wakeup.flags.valid = 1;
        d->wakeup.resources.count = 1;
        d->wakeup.resources.handles[0] = &Resource;
    }
}

static int D3HotSharedPr0Pr3RunsPs0(void)
{
    int State = ACPI_STATE_UNKNOWN;

    InitResource(1);
    InitDevice(&DevA, "NHI0", 1, 0);
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D0)) return 0;
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D3_HOT)) return 0;
    if (DevA.Ps3Calls != 1 || OffCalls != 0 || Resource.power.state != ACPI_STATE_D0)
    {
        printf("  after D3hot: ps3=%d off=%d res=%d\n", DevA.Ps3Calls, OffCalls, Resource.power.state);
        return 0;
    }
    if (acpi_bus_get_power(DevA.handle, &State) || State != ACPI_STATE_D3_HOT)
    {
        printf("  get_power in D3hot returned %d (expected %d)\n", State, ACPI_STATE_D3_HOT);
        return 0;
    }
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D0)) return 0;
    if (DevA.Ps0Calls != 1 || OffCalls != 0 || DevA.power.state != ACPI_STATE_D0)
    {
        printf("  after D0: ps0=%d off=%d state=%d\n", DevA.Ps0Calls, OffCalls, DevA.power.state);
        return 0;
    }
    return !MutexDepth;
}

static int D3HotSharedAcrossDevicesRunsPs0(void)
{
    int State = ACPI_STATE_UNKNOWN;

    InitResource(1);
    InitDevice(&DevA, "DEVA", 0, 0);
    InitDevice(&DevB, "DEVB", 0, 0);
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D0)) return 0;
    if (acpi_bus_set_power(DevB.handle, ACPI_STATE_D0)) return 0;
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D3_HOT)) return 0;
    if (DevA.Ps3Calls != 1 || OffCalls != 0)
    {
        printf("  after DevA D3hot: ps3=%d off=%d\n", DevA.Ps3Calls, OffCalls);
        return 0;
    }
    if (acpi_bus_get_power(DevA.handle, &State) || State != ACPI_STATE_D3_HOT)
    {
        printf("  DevA get_power returned %d (expected %d)\n", State, ACPI_STATE_D3_HOT);
        return 0;
    }
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D0)) return 0;
    if (DevA.Ps0Calls != 1)
    {
        printf("  DevA D0 did not run _PS0 (ps0=%d)\n", DevA.Ps0Calls);
        return 0;
    }
    if (acpi_bus_set_power(DevB.handle, ACPI_STATE_D3_HOT)) return 0;
    if (OffCalls != 0 || Resource.power.state != ACPI_STATE_D0)
    {
        printf("  DevB D3hot turned off resource while DevA in D0 (off=%d res=%d)\n", OffCalls, Resource.power.state);
        return 0;
    }
    return !MutexDepth;
}

static int WakeDisableKeepsStatePowerResourceOn(void)
{
    InitResource(1);
    InitDevice(&DevA, "NHI0", 1, 1);
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D0)) return 0;
    if (acpi_enable_wakeup_device_power(&DevA, 4)) return 0;
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D3_HOT)) return 0;
    if (acpi_disable_wakeup_device_power(&DevA)) return 0;
    if (OffCalls != 0 || Resource.power.state != ACPI_STATE_D0)
    {
        printf("  disabling wakeup turned off PWRS while NHI0 still in D3hot (off=%d res=%d)\n", OffCalls, Resource.power.state);
        return 0;
    }
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D3_COLD)) return 0;
    if (OffCalls != 1 || Resource.power.state != ACPI_STATE_D3_HOT)
    {
        printf("  D3cold did not turn off PWRS after wake disabled (off=%d res=%d)\n", OffCalls, Resource.power.state);
        return 0;
    }
    return !MutexDepth;
}

static int D3ColdKeepsWakePowerResourceOn(void)
{
    InitResource(1);
    InitDevice(&DevA, "NHI0", 1, 1);
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D0)) return 0;
    if (acpi_enable_wakeup_device_power(&DevA, 4)) return 0;
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D3_COLD)) return 0;
    if (OffCalls != 0 || Resource.power.state != ACPI_STATE_D0)
    {
        printf("  D3cold turned off PWRS while wakeup was armed (off=%d res=%d)\n", OffCalls, Resource.power.state);
        return 0;
    }
    if (acpi_disable_wakeup_device_power(&DevA)) return 0;
    if (OffCalls != 1 || Resource.power.state != ACPI_STATE_D3_HOT)
    {
        printf("  disabling wakeup in D3cold did not turn off PWRS (off=%d res=%d)\n", OffCalls, Resource.power.state);
        return 0;
    }
    return !MutexDepth;
}

static int RepeatedTransitionsDoNotLeak(void)
{
    InitResource(1);
    InitDevice(&DevA, "NHI0", 1, 1);
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D0)) return 0;
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D0)) return 0;
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D3_HOT)) return 0;
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D0)) return 0;
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D3_HOT)) return 0;
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D3_COLD)) return 0;
    if (OffCalls != 1 || Resource.power.state != ACPI_STATE_D3_HOT)
    {
        printf("  after repeated transitions D3cold left resource on (off=%d res=%d)\n", OffCalls, Resource.power.state);
        return 0;
    }
    return !MutexDepth;
}

static int InitialOffResourceInfersD3HotAndRunsPs0OnD0(void)
{
    int State = ACPI_STATE_UNKNOWN;

    InitResource(0);
    InitDevice(&DevA, "DEVA", 0, 0);
    if (acpi_bus_get_power(DevA.handle, &State) || State != ACPI_STATE_D3_HOT)
    {
        printf("  get_power with resource off returned %d (expected %d)\n", State, ACPI_STATE_D3_HOT);
        return 0;
    }
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D0)) return 0;
    if (OnCalls != 1 || DevA.Ps0Calls != 1 || Resource.power.state != ACPI_STATE_D0)
    {
        printf("  D0 from off resource failed (on=%d ps0=%d res=%d)\n", OnCalls, DevA.Ps0Calls, Resource.power.state);
        return 0;
    }
    return !MutexDepth;
}

static int FailedWakeArmIsReleasedByDisable(void)
{
    InitResource(0);
    InitDevice(&DevA, "NHI0", 1, 1);
    DevA.DswFails = 1;
    Resource.OffFailures = 1;
    if (!acpi_enable_wakeup_device_power(&DevA, 4)) return 0;
    if (OnCalls != 1 || OffCalls != 1 || DevA.wakeup.flags.valid || DevA.wakeup.prepare_count != 0 ||
        Resource.power.state != ACPI_STATE_D0)
    {
        printf("  failed arm: on=%d off=%d valid=%d count=%d res=%d\n", OnCalls, OffCalls,
               DevA.wakeup.flags.valid, DevA.wakeup.prepare_count, Resource.power.state);
        return 0;
    }
    if (acpi_disable_wakeup_device_power(&DevA) || OffCalls != 2 || Resource.power.state != ACPI_STATE_D3_HOT)
    {
        printf("  disable after a failed arm left PWRS on (off=%d res=%d)\n", OffCalls, Resource.power.state);
        return 0;
    }
    if (acpi_disable_wakeup_device_power(&DevA) || OffCalls != 2)
    {
        printf("  second disable ran _OFF again (off=%d)\n", OffCalls);
        return 0;
    }
    return !MutexDepth;
}

static int FailedWakeArmKeepsStatePowerResourceOn(void)
{
    InitResource(1);
    InitDevice(&DevA, "NHI0", 1, 1);
    if (acpi_bus_set_power(DevA.handle, ACPI_STATE_D0)) return 0;
    DevA.DswFails = 1;
    if (!acpi_enable_wakeup_device_power(&DevA, 4)) return 0;
    acpi_disable_wakeup_device_power(&DevA);
    if (OffCalls != 0 || Resource.power.state != ACPI_STATE_D0)
    {
        printf("  cleanup of a failed arm turned off PWRS in D0 (off=%d res=%d)\n", OffCalls, Resource.power.state);
        return 0;
    }
    return !MutexDepth;
}

static int FailedWakeReleaseContinuesAndCanBeRetried(void)
{
    InitResource(0);
    InitPowerResource(&WakeResource, "PWRW", 0);
    InitDevice(&DevA, "NHI0", 1, 1);
    DevA.wakeup.resources.count = 2;
    DevA.wakeup.resources.handles[1] = &WakeResource;
    if (acpi_enable_wakeup_device_power(&DevA, 4)) return 0;
    Resource.OffFailures = 1;
    if (!acpi_disable_wakeup_device_power(&DevA)) return 0;
    if (Resource.power.state != ACPI_STATE_D0 || WakeResource.power.state != ACPI_STATE_D3_HOT)
    {
        printf("  failed _OFF of PWRS stopped the release (PWRS=%d PWRW=%d)\n", Resource.power.state,
               WakeResource.power.state);
        return 0;
    }
    if (acpi_disable_wakeup_device_power(&DevA) || OffCalls != 3 || Resource.power.state != ACPI_STATE_D3_HOT)
    {
        printf("  retry left PWRS on (off=%d res=%d)\n", OffCalls, Resource.power.state);
        return 0;
    }
    return !MutexDepth;
}

static int Cases, Failures;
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
static void Case(const char *What, int (*Test)(void))
{
    int Result = 0;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child) { Result = Test() ? 0 : 1; fflush(stdout); _exit(Result); }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) ? " (crashed)" : "");
}

int main(void)
{
    Case("D3hot with shared _PR0/_PR3 preserves state and runs _PS0 on D0", D3HotSharedPr0Pr3RunsPs0);
    Case("D3hot with resource held by another device preserves state and runs _PS0 on D0", D3HotSharedAcrossDevicesRunsPs0);
    Case("disabling wakeup keeps resource on while device state references it", WakeDisableKeepsStatePowerResourceOn);
    Case("entering D3cold keeps resource on while wakeup is armed", D3ColdKeepsWakePowerResourceOn);
    Case("repeated D0/D3hot transitions do not leak power resource references", RepeatedTransitionsDoNotLeak);
    Case("initial off resource infers D3hot and runs _ON + _PS0 on D0", InitialOffResourceInfersD3HotAndRunsPs0OnD0);
    Case("disabling wakeup after a failed arm releases a resource whose _OFF failed", FailedWakeArmIsReleasedByDisable);
    Case("cleaning up a failed arm keeps a resource the device state references on", FailedWakeArmKeepsStatePowerResourceOn);
    Case("a failed _OFF does not stop the wake release and can be retried", FailedWakeReleaseContinuesAndCanBeRetried);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
