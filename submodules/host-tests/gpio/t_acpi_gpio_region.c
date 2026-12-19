/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ACPI driver hands GeneralPurposeIo field accesses, with their Connection, to the GPIO controller's driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define NTAPI
#define VOID void
#define ACPI_SYSTEM_XFACE
#define _In_
#define _In_opt_
#define _Inout_
#define _Out_
#define _Outptr_result_maybenull_
#define UNREFERENCED_PARAMETER(x) (void)(x)
#define ASSERT(x) do { if (!(x)) { printf("%s: ASSERT %s failed\n", Scenario, #x); exit(1); } } while (0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define STATUS_OBJECT_NAME_EXISTS ((NTSTATUS)0x40000000)
#define STATUS_INVALID_DEVICE_STATE ((NTSTATUS)0xC0000184)
#define AE_OK 0
#define AE_ERROR 1
#define AE_NO_MEMORY 4
#define AE_NOT_FOUND 5
#define AE_NOT_EXIST 6
#define AE_ALREADY_EXISTS 7
#define AE_BAD_PARAMETER 0x1001
#define ACPI_SUCCESS(s) ((s) == AE_OK)
#define ACPI_FAILURE(s) ((s) != AE_OK)
#define ACPI_READ 0
#define ACPI_WRITE 1
#define ACPI_REGION_ACTIVATE 0
#define ACPI_ADR_SPACE_GPIO 8
#define PASSIVE_LEVEL 0
#define MAXULONG 0xFFFFFFFFUL
#define NonPagedPool 0
typedef unsigned char UCHAR, UINT8, BOOLEAN;
typedef unsigned short UINT16, USHORT;
typedef unsigned int UINT32, ULONG;
typedef int32_t NTSTATUS;
typedef unsigned long long UINT64, ULONG64, *PULONG64, ACPI_PHYSICAL_ADDRESS;
typedef UINT32 ACPI_STATUS;
typedef void *PVOID, *ACPI_HANDLE;
typedef struct { UINT8 *Connection; UINT16 Length; UINT8 AccessLength; } ACPI_CONNECTION_INFO;
typedef struct { volatile long Count; } EX_RUNDOWN_REF;
typedef struct { void *DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { BOOLEAN IsFDO; } COMMON_DEVICE_DATA, *PCOMMON_DEVICE_DATA;
typedef struct { COMMON_DEVICE_DATA Common; ACPI_HANDLE AcpiHandle; PDEVICE_OBJECT ParentFdo; PVOID GpioRegion; } PDO_DEVICE_DATA, *PPDO_DEVICE_DATA;
typedef struct { int Bus; } FDO_DEVICE_DATA, *PFDO_DEVICE_DATA;
typedef NTSTATUS ACPI_GPIO_REGION_ACCESS(PVOID, BOOLEAN, const UCHAR *, ULONG, ULONG, ULONG, PULONG64);
typedef ACPI_GPIO_REGION_ACCESS *PACPI_GPIO_REGION_ACCESS;
typedef ACPI_STATUS (*ACPI_ADR_SPACE_HANDLER)(UINT32, ACPI_PHYSICAL_ADDRESS, UINT32, UINT64 *, void *, void *);
typedef ACPI_STATUS (*ACPI_ADR_SPACE_SETUP)(ACPI_HANDLE, UINT32, void *, void **);

static const char *Scenario;
static int KeIrql;
static ACPI_ADR_SPACE_HANDLER InstalledHandler;
static void *InstalledContext;
static UINT32 InstalledSpace;
static ACPI_HANDLE InstalledOn;
static ACPI_STATUS InstallResult;
static int RegConnect, RegDisconnect, Allocations, Frees, RundownWaits;

static int KeGetCurrentIrql(void) { return KeIrql; }
static int Invalidations;
static void Bus_InvalidateUnreportedRelations(PFDO_DEVICE_DATA FdoData) { (void)FdoData; Invalidations++; }
/* _E59 reads the lid pin through the region, so the events need the handler and run no longer than it */
static int EventsConnected, EventsDisconnected;
static void AcpiGpioEventsConnect(PPDO_DEVICE_DATA DeviceData)
{
    ASSERT(InstalledHandler != NULL && InstalledOn == DeviceData->AcpiHandle);
    EventsConnected++;
}
static void AcpiGpioEventsDisconnect(PPDO_DEVICE_DATA DeviceData)
{
    ASSERT(InstalledHandler != NULL && InstalledOn == DeviceData->AcpiHandle);
    EventsDisconnected++;
}
static PVOID ExAllocatePoolZero(int Type, size_t Size, ULONG Tag) { (void)Type; (void)Tag; Allocations++; return calloc(1, Size); }
static void ExFreePoolWithTag(PVOID P, ULONG Tag) { (void)Tag; Frees++; free(P); }
static void ExInitializeRundownProtection(EX_RUNDOWN_REF *R) { R->Count = 0; }
static BOOLEAN ExAcquireRundownProtection(EX_RUNDOWN_REF *R) { if (R->Count < 0) return 0; R->Count++; return 1; }
static void ExReleaseRundownProtection(EX_RUNDOWN_REF *R) { R->Count--; }
static void ExWaitForRundownProtectionRelease(EX_RUNDOWN_REF *R) { ASSERT(R->Count == 0); R->Count = -1; RundownWaits++; }
#define InterlockedCompareExchangePointer(T, V, C) __sync_val_compare_and_swap((T), (C), (V))
#define InterlockedExchangePointer(T, V) __sync_lock_test_and_set((T), (V))

static ACPI_STATUS AcpiInstallAddressSpaceHandler(ACPI_HANDLE Device, UINT32 Space, ACPI_ADR_SPACE_HANDLER Handler,
                                                  ACPI_ADR_SPACE_SETUP Setup, void *Context)
{
    void *RegionContext = NULL;

    if (InstallResult != AE_OK)
        return InstallResult;
    if (InstalledHandler != NULL)
        return AE_ALREADY_EXISTS;
    InstalledHandler = Handler;
    InstalledContext = Context;
    InstalledSpace = Space;
    InstalledOn = Device;
    ASSERT(Setup(Device, ACPI_REGION_ACTIVATE, Context, &RegionContext) == AE_OK);
    RegConnect++;
    return AE_OK;
}

static ACPI_STATUS AcpiRemoveAddressSpaceHandler(ACPI_HANDLE Device, UINT32 Space, ACPI_ADR_SPACE_HANDLER Handler)
{
    if (Device != InstalledOn || Space != InstalledSpace || Handler != InstalledHandler)
        return AE_NOT_EXIST;
    InstalledHandler = NULL;
    InstalledContext = NULL;
    RegDisconnect++;
    return AE_OK;
}

#include "acpi_gpio_region_helpers.h"

#include "acpi_gpio_region.h"

static PVOID SeenContext;
static BOOLEAN SeenWrite;
static const UCHAR *SeenConnection;
static ULONG SeenLength, SeenPin, SeenCount, Calls;
static ULONG64 SeenValue, ReadValue;
static NTSTATUS AccessResult;

static NTSTATUS NTAPI Access(PVOID Context, BOOLEAN Write, const UCHAR *Connection, ULONG Length, ULONG PinIndex,
                             ULONG PinCount, PULONG64 Value)
{
    Calls++;
    SeenContext = Context;
    SeenWrite = Write;
    SeenConnection = Connection;
    SeenLength = Length;
    SeenPin = PinIndex;
    SeenCount = PinCount;
    SeenValue = *Value;
    if (!Write)
        *Value = ReadValue;
    return AccessResult;
}

static void Check(int Condition, const char *What)
{
    if (!Condition)
    {
        printf("FAIL %s: %s\n", Scenario, What);
        exit(1);
    }
}

/* ACPICA writes the field's Connection into the handler context, then calls the handler (evregion.c) */
static ACPI_STATUS Field(UINT32 Function, UINT8 *Connection, UINT16 Length, UINT32 Pin, UINT32 Width, UINT64 *Value)
{
    ACPI_CONNECTION_INFO *Info = InstalledContext;

    Info->Connection = Connection;
    Info->Length = Length;
    return InstalledHandler(Function, Pin, Width, Value, InstalledContext, NULL);
}

int main(void)
{
    static UINT8 GpioIo[] = { 0x8C, 0x16, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x17,
                              0x00, 0x19, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F, 0x00, 0x20, 0x00 };
    int Context = 7;
    FDO_DEVICE_DATA Bus = { 0 };
    DEVICE_OBJECT BusDevice = { &Bus };
    PDO_DEVICE_DATA Pdo = { { 0 }, (ACPI_HANDLE)0x1234, &BusDevice, NULL };
    DEVICE_OBJECT Device = { &Pdo };
    UINT64 Value;

    Scenario = "connect";
    Check(AcpiGpioRegionConnect(&Device, Access, &Context) == STATUS_SUCCESS, "connect failed");
    Check(InstalledHandler != NULL && InstalledSpace == ACPI_ADR_SPACE_GPIO && InstalledOn == Pdo.AcpiHandle,
          "no GeneralPurposeIo handler on the controller's node");
    Check(RegConnect == 1, "_REG(8, 1) did not run");
    Check(Pdo.GpioRegion != NULL, "registration not kept");
    Check(Invalidations == 1, "devices waiting on the controller not re-examined");
    Check(EventsConnected == 1, "_AEI events not connected");

    Scenario = "PRMU._ON: ESD1 = One";
    Value = 1;
    Check(Field(ACPI_WRITE, GpioIo, sizeof(GpioIo), 0, 1, &Value) == AE_OK, "write failed");
    Check(Calls == 1 && SeenContext == &Context && SeenWrite, "access not handed over as a write");
    Check(SeenConnection == GpioIo && SeenLength == sizeof(GpioIo), "Connection not handed over");
    Check(SeenPin == 0 && SeenCount == 1 && SeenValue == 1, "pin index, count or value wrong");

    Scenario = "read two pins at index 1";
    ReadValue = 2;
    Value = 0xFF;
    Check(Field(ACPI_READ, GpioIo, sizeof(GpioIo), 1, 2, &Value) == AE_OK, "read failed");
    Check(!SeenWrite && SeenPin == 1 && SeenCount == 2 && Value == 2, "read not handed over");

    Scenario = "failed access";
    AccessResult = STATUS_INVALID_DEVICE_REQUEST;
    Value = 0xAB;
    Check(Field(ACPI_READ, GpioIo, sizeof(GpioIo), 0, 1, &Value) != AE_OK, "failure not reported");
    Check(Value == 0xAB, "failed read changed the value");
    AccessResult = STATUS_SUCCESS;

    Scenario = "field without Connection";
    Calls = 0;
    Value = 1;
    Check(Field(ACPI_WRITE, NULL, 0, 0, 1, &Value) == AE_BAD_PARAMETER, "accepted");
    Check(Calls == 0, "access called");

    Scenario = "second connect";
    Check(AcpiGpioRegionConnect(&Device, Access, &Context) == STATUS_INVALID_DEVICE_STATE, "accepted");
    Check(RegConnect == 1, "handler installed twice");
    Check(EventsConnected == 1, "_AEI events connected twice");
    Check(Allocations - Frees == 1, "loser's registration leaked");

    Scenario = "disconnect";
    AcpiGpioRegionDisconnect(&Device);
    Check(RegDisconnect == 1 && InstalledHandler == NULL, "handler not removed (_REG(8, 0))");
    Check(EventsDisconnected == 1, "_AEI events not disconnected");
    Check(RundownWaits == 1, "accesses in flight not waited for");
    Check(Pdo.GpioRegion == NULL && Allocations == Frees, "registration not freed");
    AcpiGpioRegionDisconnect(&Device);
    Check(RegDisconnect == 1, "second disconnect removed again");
    Check(EventsDisconnected == 1, "second disconnect disconnected the events again");

    Scenario = "install refused";
    InstallResult = AE_NO_MEMORY;
    Check(AcpiGpioRegionConnect(&Device, Access, &Context) == STATUS_INSUFFICIENT_RESOURCES, "status");
    Check(Pdo.GpioRegion == NULL && Allocations == Frees, "registration kept");
    Check(Invalidations == 1, "re-examined without a region");
    Check(EventsConnected == 1, "_AEI events connected without a region");
    InstallResult = AE_OK;

    Scenario = "reconnect after restart";
    Check(AcpiGpioRegionConnect(&Device, Access, &Context) == STATUS_SUCCESS, "connect failed");
    Check(RegConnect == 2, "_REG(8, 1) did not run again");
    Check(EventsConnected == 2, "_AEI events not connected again");
    AcpiGpioRegionDisconnect(&Device);
    Check(EventsDisconnected == 2, "_AEI events not disconnected again");

    Scenario = "FDO";
    Pdo.Common.IsFDO = 1;
    Check(AcpiGpioRegionConnect(&Device, Access, &Context) == STATUS_INVALID_DEVICE_REQUEST, "FDO accepted");

    printf("PASS\n");
    return 0;
}
