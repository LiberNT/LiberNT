/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device whose _DEP, or whose D0 power resources' _DEP, names a GPIO or serial bus controller waits for its regions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#define _In_
#define TRUE 1
#define FALSE 0
#define ASSERT(x) do { if (!(x)) { printf("%s: ASSERT %s failed\n", Scenario, #x); exit(1); } } while (0)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define ACPI_ALLOCATE_BUFFER ((size_t)-1)
#define ACPI_TYPE_PACKAGE 4
#define ACPI_TYPE_LOCAL_REFERENCE 0x14
#define ACPI_ADR_SPACE_GPIO 8
#define ACPI_ADR_SPACE_GSBUS 9
#define AE_OK 0
#define AE_NOT_FOUND 5
#define ACPI_FAILURE(s) ((s) != AE_OK)
#define ACPI_FREE(p) (Frees++)
typedef unsigned char BOOLEAN, UINT8;
typedef unsigned int UINT32, ACPI_STATUS;
typedef void *PVOID, *ACPI_HANDLE;
typedef char *ACPI_STRING;
typedef struct { size_t Length; void *Pointer; } ACPI_BUFFER;
typedef union _ACPI_OBJECT
{
    UINT32 Type;
    struct { UINT32 Type; UINT32 Count; union _ACPI_OBJECT *Elements; } Package;
    struct { UINT32 Type; UINT32 ActualType; ACPI_HANDLE Handle; } Reference;
} ACPI_OBJECT;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { int References; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { PDEVICE_OBJECT Self; } COMMON_DEVICE_DATA;
typedef struct { int Held; } FAST_MUTEX;
typedef struct { COMMON_DEVICE_DATA Common; LIST_ENTRY Link; ACPI_HANDLE AcpiHandle; PVOID GpioRegion; PVOID GsbRegion; BOOLEAN Missing; } PDO_DEVICE_DATA, *PPDO_DEVICE_DATA;
typedef struct { LIST_ENTRY ListOfPDOs; FAST_MUTEX Mutex; } FDO_DEVICE_DATA, *PFDO_DEVICE_DATA;
#define ReadPointerAcquire(p) __atomic_load_n((p), __ATOMIC_ACQUIRE)

static const char *Scenario;
static int Evaluations, Frees, References;

/* A PDO can go away once its FDO mutex is dropped: the walk holds the mutex and hands out a reference */
static void ExAcquireFastMutex(FAST_MUTEX *Mutex) { ASSERT(!Mutex->Held); Mutex->Held = 1; }
static void ExReleaseFastMutex(FAST_MUTEX *Mutex) { ASSERT(Mutex->Held); Mutex->Held = 0; }
static FAST_MUTEX *WalkMutex;
static void ObReferenceObject(PDEVICE_OBJECT Object) { ASSERT(WalkMutex->Held); Object->References++; References++; }
static void ObDereferenceObject(PDEVICE_OBJECT Object) { ASSERT(Object->References > 0); Object->References--; References--; }

/* Surface RT namespace (DSDT/SSDT dump): the handles are the names */
static char GPIO[] = "\\_SB.GPIO", I2C1[] = "\\_SB.I2C1", I2C5[] = "\\_SB.I2C5", PEPD[] = "\\_SB.PEPD";
static char PRMU[] = "\\_SB.PRMU", PRS1[] = "\\_SB.PRS1", SNMU[] = "\\_SB.I2C1.SNMU", EMMC[] = "\\_SB.SDM4";
static char PLAIN[] = "\\_SB.PLAIN";

static ACPI_OBJECT Ref(ACPI_HANDLE Handle)
{
    ACPI_OBJECT Object;
    memset(&Object, 0, sizeof(Object));
    Object.Reference.Type = ACPI_TYPE_LOCAL_REFERENCE;
    Object.Reference.Handle = Handle;
    return Object;
}

static ACPI_OBJECT Packages[16];
static ACPI_OBJECT Elements[16][4];
static int PackageCount;

static ACPI_OBJECT *Package(int Count, ACPI_HANDLE A, ACPI_HANDLE B)
{
    ACPI_OBJECT *P = &Packages[PackageCount];
    P->Package.Type = ACPI_TYPE_PACKAGE;
    P->Package.Count = Count;
    P->Package.Elements = Elements[PackageCount];
    Elements[PackageCount][0] = Ref(A);
    if (Count > 1)
        Elements[PackageCount][1] = Ref(B);
    PackageCount++;
    return P;
}

static ACPI_STATUS AcpiEvaluateObjectTyped(ACPI_HANDLE Handle, ACPI_STRING Path, void *Args, ACPI_BUFFER *Buffer, UINT32 Type)
{
    (void)Args;
    ASSERT(Type == ACPI_TYPE_PACKAGE);
    ASSERT(Buffer->Length == ACPI_ALLOCATE_BUFFER);
    PackageCount = PackageCount % 8;
    if (!strcmp(Path, "_DEP"))
    {
        if (Handle == SNMU) { Evaluations++, Buffer->Pointer = Package(2, I2C1, GPIO); return AE_OK; }
        if (Handle == EMMC) { Evaluations++, Buffer->Pointer = Package(1, PEPD, NULL); return AE_OK; }
        if (Handle == PRMU) { Evaluations++, Buffer->Pointer = Package(1, GPIO, NULL); return AE_OK; }
        if (Handle == PRS1) { Evaluations++, Buffer->Pointer = Package(2, GPIO, I2C5); return AE_OK; }
    }
    if (!strcmp(Path, "_PR0"))
    {
        if (Handle == SNMU) { Evaluations++, Buffer->Pointer = Package(1, PRMU, NULL); return AE_OK; }
        if (Handle == EMMC) { Evaluations++, Buffer->Pointer = Package(1, PRS1, NULL); return AE_OK; }
    }
    return AE_NOT_FOUND;
}

/* \_SB.GPIO declares OperationRegion (GPWR, GeneralPurposeIo, Zero, One); I2C1 SNOP/ACOP and I2C5 BATO are GenericSerialBus */
static BOOLEAN BuspDeclaresRegionSpace(ACPI_HANDLE Device, UINT8 SpaceId)
{
    if (SpaceId == ACPI_ADR_SPACE_GPIO)
        return Device == GPIO;
    return SpaceId == ACPI_ADR_SPACE_GSBUS && (Device == I2C1 || Device == I2C5);
}

#include "acpi_gpio_dependency.h"

static void Expect(PFDO_DEVICE_DATA Fdo, ACPI_HANDLE Device, BOOLEAN Want)
{
    BOOLEAN Ready = BuspAreDependenciesReady(Fdo, Device, FALSE) && BuspAreDependenciesReady(Fdo, Device, TRUE);
    if (Ready != Want)
    {
        printf("FAIL %s: %s %s, expected %s\n", Scenario, (char *)Device, Ready ? "ready" : "held", Want ? "ready" : "held");
        exit(1);
    }
    if (References != 0 || Fdo->Mutex.Held)
    {
        printf("FAIL %s: %s left %d PDO references, mutex %s\n", Scenario, (char *)Device, References,
               Fdo->Mutex.Held ? "held" : "free");
        exit(1);
    }
}

int main(void)
{
    FDO_DEVICE_DATA Fdo = { { 0 } };
    DEVICE_OBJECT GpioPdo = { 0 }, I2c1Pdo = { 0 }, I2c5Pdo = { 0 };
    PDO_DEVICE_DATA Gpio = { { &GpioPdo }, { 0 }, GPIO, NULL, NULL };
    PDO_DEVICE_DATA I2c1 = { { &I2c1Pdo }, { 0 }, I2C1, NULL, NULL };
    PDO_DEVICE_DATA I2c5 = { { &I2c5Pdo }, { 0 }, I2C5, NULL, NULL };
    int Region;

    WalkMutex = &Fdo.Mutex;
    Fdo.ListOfPDOs.Flink = Fdo.ListOfPDOs.Blink = &Fdo.ListOfPDOs;

    Scenario = "no GPIO controller device yet";
    Expect(&Fdo, SNMU, FALSE);
    Expect(&Fdo, EMMC, FALSE);
    Expect(&Fdo, PLAIN, TRUE);

    Fdo.ListOfPDOs.Flink = Fdo.ListOfPDOs.Blink = &Gpio.Link;
    Gpio.Link.Flink = Gpio.Link.Blink = &Fdo.ListOfPDOs;

    Scenario = "GPIO controller without its region";
    Expect(&Fdo, SNMU, FALSE);
    Expect(&Fdo, EMMC, FALSE);
    Expect(&Fdo, PLAIN, TRUE);

    Scenario = "GPIO region connected, serial bus controllers not enumerated";
    Gpio.GpioRegion = &Region;
    Expect(&Fdo, SNMU, FALSE);
    Expect(&Fdo, EMMC, FALSE);
    Expect(&Fdo, PRMU, TRUE);

    Fdo.ListOfPDOs.Flink = &Gpio.Link;
    Gpio.Link.Flink = &I2c1.Link;
    I2c1.Link.Flink = &I2c5.Link;
    I2c5.Link.Flink = &Fdo.ListOfPDOs;
    Fdo.ListOfPDOs.Blink = &I2c5.Link;
    I2c5.Link.Blink = &I2c1.Link;
    I2c1.Link.Blink = &Gpio.Link;
    Gpio.Link.Blink = &Fdo.ListOfPDOs;

    Scenario = "serial bus controllers without their GenericSerialBus regions";
    Expect(&Fdo, SNMU, FALSE);
    Expect(&Fdo, EMMC, FALSE);
    Expect(&Fdo, PLAIN, TRUE);

    Scenario = "I2C1 GenericSerialBus region connected";
    I2c1.GsbRegion = &Region;
    Expect(&Fdo, SNMU, TRUE);
    Expect(&Fdo, EMMC, FALSE);

    Scenario = "I2C5 GenericSerialBus region connected";
    I2c5.GsbRegion = &Region;
    Expect(&Fdo, SNMU, TRUE);
    Expect(&Fdo, EMMC, TRUE);

    Scenario = "I2C5 reported missing, its region still connected";
    I2c5.Missing = TRUE;
    Expect(&Fdo, SNMU, TRUE);
    Expect(&Fdo, EMMC, FALSE);
    I2c5.Missing = FALSE;

    Scenario = "GPIO region disconnected";
    Gpio.GpioRegion = NULL;
    Expect(&Fdo, SNMU, FALSE);
    Expect(&Fdo, EMMC, FALSE);

    if (Frees != Evaluations)
    {
        printf("FAIL buffers: %d packages returned, %d freed\n", Evaluations, Frees);
        return 1;
    }

    printf("PASS\n");
    return 0;
}
