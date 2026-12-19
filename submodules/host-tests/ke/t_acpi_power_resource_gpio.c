/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that powering a device on does not read a power resource's GPIO pin before its _ON writes it
 * COPYRIGHT:   Copyright 2026 LiberNT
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
#define ASSERT(x) do { if (!(x)) { printf("  ASSERT %s\n", #x); fflush(stdout); abort(); } } while (0)
#define DPRINT1(...) ((void)0)
#define ACPI_DEBUG_PRINT(x) ((void)0)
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
#define acpi_device_name(d) ((d)->pnp.device_name)
#define acpi_device_class(d) ((d)->pnp.device_class)
#define acpi_device_bid(d) ((d)->pnp.bus_id)
#define acpi_driver_data(d) ((d)->driver_data)
typedef void VOID, *PVOID;
typedef unsigned char UINT8, BOOLEAN;
typedef unsigned int UINT32, ULONG, ACPI_STATUS;
typedef struct acpi_device *ACPI_HANDLE;
typedef int FAST_MUTEX, KMUTEX;
typedef char acpi_bus_id[8];
static int MutexDepth, Irql;
#define PASSIVE_LEVEL 0
#define APC_LEVEL 1
#define Executive 0
#define KernelMode 0
#define ExInitializeFastMutex(m) (*(m) = 0)
#define ExAcquireFastMutex(m) (*(m) = Irql, Irql = APC_LEVEL, MutexDepth++)
#define ExReleaseFastMutex(m) (Irql = *(m), MutexDepth--)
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
typedef union acpi_object { struct { UINT32 SystemLevel, ResourceOrder; } PowerResource; } ACPI_OBJECT;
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
    KMUTEX power_lock;
    PVOID driver_data;
    /* The firmware model: a power resource whose _STA and _ON go through one GPIO pin */
    int IsResource;
};
enum { PinUnused, PinInput, PinOutput };
static int GpioAvailable, PinDirection, PinValue, PinWrites, OnCalls, OffCalls;
/* Region handlers send synchronous IRPs, completed by a kernel APC to the caller, so they need PASSIVE_LEVEL */
static ACPI_STATUS PinAccess(int Write, int *Value)
{
    if (Irql != PASSIVE_LEVEL)
    {
        printf("  GeneralPurposeIo region accessed at IRQL %d\n", Irql);
        return AE_ERROR;
    }
    if (PinDirection == PinUnused) PinDirection = Write ? PinOutput : PinInput;
    if (Write && PinDirection != PinOutput) return AE_ERROR;
    if (Write) { PinValue = *Value; PinWrites++; }
    else *Value = PinValue;
    return AE_OK;
}
int acpi_bus_get_device(ACPI_HANDLE handle, struct acpi_device **device);
static void acpi_bus_data_handler(void) { }
static ACPI_STATUS AcpiGetData(ACPI_HANDLE h, void (*Handler)(void), void **Out) { *Out = h; return AE_OK; }
static ACPI_STATUS AcpiGetName(ACPI_HANDLE h, int Type, ACPI_BUFFER *Buffer) { return AE_OK; }
static ACPI_STATUS acpi_evaluate_integer(ACPI_HANDLE h, const char *Name, void *Arguments, unsigned long long *Out)
{
    int Value = 0;
    ACPI_STATUS Status;
    if (!h->IsResource || strcmp(Name, "_STA")) return AE_NOT_FOUND;
    if (!GpioAvailable) { *Out = 0; return AE_OK; }
    Status = PinAccess(FALSE, &Value);
    *Out = Value;
    return Status;
}
static ACPI_STATUS AcpiEvaluateObject(ACPI_HANDLE h, const char *Name, void *Arguments, ACPI_BUFFER *Out)
{
    int Value;
    if (!h->IsResource) return AE_NOT_FOUND;
    if (!Name) { memset(Out->Pointer, 0, sizeof(ACPI_OBJECT)); return AE_OK; }
    Value = !strcmp(Name, "_ON");
    if (Value) OnCalls++; else if (!strcmp(Name, "_OFF")) OffCalls++; else return AE_NOT_FOUND;
    return PinAccess(TRUE, &Value);
}

/* The direction of a GeneralPurposeIO OpRegion access is fixed by the first access and cannot be changed
   (Microsoft "General-purpose I/O (GPIO)", GeneralPurposeIO operation regions). Firmware such as the Surface RT
   PRS1/PRMU power resources reads the pin in _STA once the GPIO handler is registered (_REG) and writes it in _ON. */

#include "acpi_power_resource_gpio_power.h"
#include "acpi_power_resource_gpio_bus.h"

static struct acpi_device Resource, Device, Other;
static void Setup(struct acpi_device *d)
{
    d->handle = d;
    d->flags.power_manageable = 1;
    d->power.state = ACPI_STATE_UNKNOWN;
    d->power.flags.power_resources = 1;
    d->power.states[ACPI_STATE_D0].flags.valid = 1;
    d->power.states[ACPI_STATE_D0].resources.count = 1;
    d->power.states[ACPI_STATE_D0].resources.handles[0] = &Resource;
    d->power.states[ACPI_STATE_D3_HOT].flags.valid = 1;
}
/* The namespace scan adds the power resource before the GPIO controller's driver registers its handler */
static int Boot(void)
{
    Resource.handle = &Resource;
    Resource.IsResource = 1;
    strcpy(Resource.pnp.bus_id, "PRS1");
    Setup(&Device);
    Setup(&Other);
    if (acpi_power_add(&Resource) || Resource.power.state != ACPI_STATE_D3_HOT || PinDirection != PinUnused)
    {
        printf("  resource added in state %d, pin %d\n", Resource.power.state, PinDirection);
        return 0;
    }
    GpioAvailable = 1;
    return 1;
}
static int On(struct acpi_device *d)
{
    int State = -1;
    /* Creating the device's PDO reads its state first */
    if (acpi_bus_get_power(d->handle, &State))
    {
        printf("  state of the device could not be read\n");
        return 0;
    }
    if (acpi_bus_set_power(d->handle, ACPI_STATE_D0))
    {
        printf("  D0 failed, pin %d, %d _ON\n", PinDirection, OnCalls);
        return 0;
    }
    return d->power.state == ACPI_STATE_D0 && Resource.power.state == ACPI_STATE_D0 && !MutexDepth;
}
static int PowersOn(void)
{
    if (!Boot() || !On(&Device)) return 0;
    if (PinDirection != PinOutput || PinValue != 1 || OnCalls != 1) printf("  pin %d value %d, %d _ON\n", PinDirection, PinValue, OnCalls);
    return PinDirection == PinOutput && PinValue == 1 && OnCalls == 1;
}
static int SharedResource(void)
{
    if (!Boot() || !On(&Device) || !On(&Other)) return 0;
    return OnCalls == 1 && PinWrites == 1 && PinValue == 1;
}
static int PowersOff(void)
{
    if (!Boot() || !On(&Device) || !On(&Other)) return 0;
    if (acpi_bus_set_power(Device.handle, ACPI_STATE_D3_HOT) || OffCalls != 0 || Resource.power.state != ACPI_STATE_D0)
    {
        printf("  resource still used by another device was turned off\n");
        return 0;
    }
    if (acpi_bus_set_power(Other.handle, ACPI_STATE_D3_HOT) || OffCalls != 1 || PinValue != 0)
    {
        printf("  last user off: %d _OFF, value %d\n", OffCalls, PinValue);
        return 0;
    }
    if (Resource.power.state != ACPI_STATE_D3_HOT || Other.power.state != ACPI_STATE_D3_HOT) return 0;
    return On(&Device) && OnCalls == 2 && PinValue == 1 && !MutexDepth;
}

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
    Case("D0 writes the pin of the power resource first", PowersOn);
    Case("a resource shared by two devices is turned on once", SharedResource);
    Case("the last user turns the resource off, the next one on again", PowersOff);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
