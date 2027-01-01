/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device whose _DEP, or whose D0 power resources' _DEP, names a GPIO or serial bus controller waits for its regions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/acpi/buspdo.c"
#include <hostrt.h>

static const char *Scenario;
static int Evaluations, Frees;
static PFAST_MUTEX WalkMutex;

/* A PDO can go away once its FDO mutex is dropped: the walk holds the mutex and hands out a reference */
LONG_PTR FASTCALL
ObfReferenceObject(PVOID Object)
{
    HOST_CHECK(WalkMutex->Owner == KeGetCurrentThread());
    return ++((PDEVICE_OBJECT)Object)->ReferenceCount;
}

LONG_PTR FASTCALL
ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(((PDEVICE_OBJECT)Object)->ReferenceCount > 0);
    return --((PDEVICE_OBJECT)Object)->ReferenceCount;
}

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

ACPI_STATUS
AcpiEvaluateObjectTyped(ACPI_HANDLE Handle, ACPI_STRING Path, ACPI_OBJECT_LIST *Args, ACPI_BUFFER *Buffer, ACPI_OBJECT_TYPE Type)
{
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

VOID AcpiOsFree(PVOID Memory) { Frees++; }

/* \_SB.GPIO declares OperationRegion (GPWR, GeneralPurposeIo, Zero, One); I2C1 SNOP/ACOP and I2C5 BATO are GenericSerialBus */
BOOLEAN
BuspDeclaresRegionSpace(ACPI_HANDLE Device, UINT8 SpaceId)
{
    if (SpaceId == ACPI_ADR_SPACE_GPIO)
        return Device == GPIO;
    return SpaceId == ACPI_ADR_SPACE_GSBUS && (Device == I2C1 || Device == I2C5);
}

static void
Expect(PFDO_DEVICE_DATA Fdo, ACPI_HANDLE Device, BOOLEAN Want)
{
    BOOLEAN Ready = BuspAreDependenciesReady(Fdo, Device, FALSE) && BuspAreDependenciesReady(Fdo, Device, TRUE);
    PLIST_ENTRY Entry;

    HOST_CHECK_MSG(Ready == Want, "%s: %s %s", Scenario, (char *)Device, Ready ? "ready" : "held");
    HOST_CHECK_MSG(Fdo->Mutex.Owner == NULL, "%s: %s left the mutex held", Scenario, (char *)Device);
    for (Entry = Fdo->ListOfPDOs.Flink; Entry != &Fdo->ListOfPDOs; Entry = Entry->Flink)
        HOST_CHECK_MSG(CONTAINING_RECORD(Entry, PDO_DEVICE_DATA, Link)->Common.Self->ReferenceCount == 0,
                       "%s: %s left a PDO reference", Scenario, (char *)Device);
}

int
main(void)
{
    FDO_DEVICE_DATA Fdo = { 0 };
    DEVICE_OBJECT GpioPdo = { 0 }, I2c1Pdo = { 0 }, I2c5Pdo = { 0 };
    PDO_DEVICE_DATA Gpio = { .Common.Self = &GpioPdo, .AcpiHandle = GPIO };
    PDO_DEVICE_DATA I2c1 = { .Common.Self = &I2c1Pdo, .AcpiHandle = I2C1 };
    PDO_DEVICE_DATA I2c5 = { .Common.Self = &I2c5Pdo, .AcpiHandle = I2C5 };
    int Region;

    WalkMutex = &Fdo.Mutex;
    ExInitializeFastMutex(&Fdo.Mutex);
    InitializeListHead(&Fdo.ListOfPDOs);

    Scenario = "no GPIO controller device yet";
    Expect(&Fdo, SNMU, FALSE);
    Expect(&Fdo, EMMC, FALSE);
    Expect(&Fdo, PLAIN, TRUE);

    InsertTailList(&Fdo.ListOfPDOs, &Gpio.Link);

    Scenario = "GPIO controller without its region";
    Expect(&Fdo, SNMU, FALSE);
    Expect(&Fdo, EMMC, FALSE);
    Expect(&Fdo, PLAIN, TRUE);

    Scenario = "GPIO region connected, serial bus controllers not enumerated";
    Gpio.GpioRegion = &Region;
    Expect(&Fdo, SNMU, FALSE);
    Expect(&Fdo, EMMC, FALSE);
    Expect(&Fdo, PRMU, TRUE);

    InsertTailList(&Fdo.ListOfPDOs, &I2c1.Link);
    InsertTailList(&Fdo.ListOfPDOs, &I2c5.Link);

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

    HOST_CHECK_MSG(Frees == Evaluations, "%d packages returned, %d freed", Evaluations, Frees);
    return HOST_CHECK_DONE();
}
