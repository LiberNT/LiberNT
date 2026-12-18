/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GeneralPurposeIo fields whose Connection() names a resource template defined later in the table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <acpi.h>
#include <accommon.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "forward_connection_aml.h"

static unsigned Checks, Failures;
#define CHECK(e, ...) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: check failed: %s: ", __FILE__, __LINE__, #e); printf(__VA_ARGS__); putchar('\n'); } } while (0)

/* Single-threaded OSL: tables live in host memory, whose addresses serve as physical addresses */
static ACPI_TABLE_RSDP Rsdp;
static struct { ACPI_TABLE_HEADER Header; UINT64 Entries[1]; } __attribute__((packed)) Xsdt;
static ACPI_TABLE_FADT Fadt;

ACPI_STATUS AcpiOsInitialize(void) { return AE_OK; }
ACPI_STATUS AcpiOsTerminate(void) { return AE_OK; }
ACPI_PHYSICAL_ADDRESS AcpiOsGetRootPointer(void) { return (ACPI_PHYSICAL_ADDRESS)(uintptr_t)&Rsdp; }
ACPI_STATUS AcpiOsPredefinedOverride(const ACPI_PREDEFINED_NAMES *Init, ACPI_STRING *New) { *New = NULL; return AE_OK; }
ACPI_STATUS AcpiOsTableOverride(ACPI_TABLE_HEADER *Existing, ACPI_TABLE_HEADER **New) { *New = NULL; return AE_OK; }
ACPI_STATUS AcpiOsPhysicalTableOverride(ACPI_TABLE_HEADER *Existing, ACPI_PHYSICAL_ADDRESS *Address, UINT32 *Length)
{
    *Address = 0;
    return AE_OK;
}
ACPI_STATUS AcpiOsCreateLock(ACPI_SPINLOCK *Lock) { *Lock = (ACPI_SPINLOCK)1; return AE_OK; }
void AcpiOsDeleteLock(ACPI_SPINLOCK Lock) { }
ACPI_CPU_FLAGS AcpiOsAcquireLock(ACPI_SPINLOCK Lock) { return 0; }
void AcpiOsReleaseLock(ACPI_SPINLOCK Lock, ACPI_CPU_FLAGS Flags) { }
ACPI_STATUS AcpiOsCreateSemaphore(UINT32 Max, UINT32 Initial, ACPI_SEMAPHORE *Handle)
{
    UINT32 *Units = malloc(sizeof(*Units));
    if (!Units)
        return AE_NO_MEMORY;
    *Units = Initial;
    *Handle = Units;
    return AE_OK;
}
ACPI_STATUS AcpiOsDeleteSemaphore(ACPI_SEMAPHORE Handle) { free(Handle); return AE_OK; }
ACPI_STATUS AcpiOsWaitSemaphore(ACPI_SEMAPHORE Handle, UINT32 Units, UINT16 Timeout)
{
    UINT32 *Count = Handle;
    if (*Count < Units)
        return AE_TIME;
    *Count -= Units;
    return AE_OK;
}
ACPI_STATUS AcpiOsSignalSemaphore(ACPI_SEMAPHORE Handle, UINT32 Units) { *(UINT32 *)Handle += Units; return AE_OK; }
void *AcpiOsAllocate(ACPI_SIZE Size) { return malloc(Size); }
void AcpiOsFree(void *Memory) { free(Memory); }
void *AcpiOsMapMemory(ACPI_PHYSICAL_ADDRESS Where, ACPI_SIZE Length) { return (void *)(uintptr_t)Where; }
void AcpiOsUnmapMemory(void *LogicalAddress, ACPI_SIZE Size) { }
ACPI_STATUS AcpiOsGetPhysicalAddress(void *LogicalAddress, ACPI_PHYSICAL_ADDRESS *PhysicalAddress)
{
    *PhysicalAddress = (ACPI_PHYSICAL_ADDRESS)(uintptr_t)LogicalAddress;
    return AE_OK;
}
ACPI_STATUS AcpiOsInstallInterruptHandler(UINT32 Level, ACPI_OSD_HANDLER Handler, void *Context) { return AE_OK; }
ACPI_STATUS AcpiOsRemoveInterruptHandler(UINT32 Level, ACPI_OSD_HANDLER Handler) { return AE_OK; }
ACPI_THREAD_ID AcpiOsGetThreadId(void) { return 1; }
ACPI_STATUS AcpiOsExecute(ACPI_EXECUTE_TYPE Type, ACPI_OSD_EXEC_CALLBACK Function, void *Context) { Function(Context); return AE_OK; }
void AcpiOsWaitEventsComplete(void) { }
void AcpiOsSleep(UINT64 Milliseconds) { }
void AcpiOsStall(UINT32 Microseconds) { }
ACPI_STATUS AcpiOsReadPort(ACPI_IO_ADDRESS Address, UINT32 *Value, UINT32 Width) { *Value = 0; return AE_OK; }
ACPI_STATUS AcpiOsWritePort(ACPI_IO_ADDRESS Address, UINT32 Value, UINT32 Width) { return AE_OK; }
ACPI_STATUS AcpiOsReadMemory(ACPI_PHYSICAL_ADDRESS Address, UINT64 *Value, UINT32 Width) { *Value = 0; return AE_OK; }
ACPI_STATUS AcpiOsWriteMemory(ACPI_PHYSICAL_ADDRESS Address, UINT64 Value, UINT32 Width) { return AE_OK; }
ACPI_STATUS AcpiOsReadPciConfiguration(ACPI_PCI_ID *PciId, UINT32 Reg, UINT64 *Value, UINT32 Width) { *Value = 0; return AE_OK; }
ACPI_STATUS AcpiOsWritePciConfiguration(ACPI_PCI_ID *PciId, UINT32 Reg, UINT64 Value, UINT32 Width) { return AE_OK; }
UINT64 AcpiOsGetTimer(void) { static UINT64 Ticks; return Ticks += 10; }
ACPI_STATUS AcpiOsSignal(UINT32 Function, void *Info) { return AE_OK; }
ACPI_STATUS AcpiOsEnterSleep(UINT8 SleepState, UINT32 RegaValue, UINT32 RegbValue) { return AE_OK; }
void ACPI_INTERNAL_VAR_XFACE AcpiOsPrintf(const char *Format, ...)
{
    va_list Args;
    va_start(Args, Format);
    vprintf(Format, Args);
    va_end(Args);
}
void AcpiOsVprintf(const char *Format, va_list Args) { vprintf(Format, Args); }

static void Checksum(UINT8 *Table, UINT32 Length, UINT8 *Field)
{
    UINT8 Sum = 0;
    UINT32 Index;

    *Field = 0;
    for (Index = 0; Index < Length; Index++)
        Sum += Table[Index];
    *Field = (UINT8)-Sum;
}

static void Header(ACPI_TABLE_HEADER *Table, const char *Signature, UINT32 Length, UINT8 Revision)
{
    memcpy(Table->Signature, Signature, ACPI_NAMESEG_SIZE);
    Table->Length = Length;
    Table->Revision = Revision;
    memcpy(Table->OemId, "LIBNT ", ACPI_OEM_ID_SIZE);
    memcpy(Table->OemTableId, "FWDCONN ", ACPI_OEM_TABLE_ID_SIZE);
    Checksum((UINT8 *)Table, Length, &Table->Checksum);
}

static void BuildTables(void)
{
    Fadt.Header.Length = sizeof(Fadt);
    Fadt.Flags = ACPI_FADT_HW_REDUCED;
    Fadt.MinorRevision = 1;
    Fadt.XDsdt = (UINT64)(uintptr_t)ForwardConnectionAml;
    Header(&Fadt.Header, ACPI_SIG_FADT, sizeof(Fadt), 6);

    Xsdt.Entries[0] = (UINT64)(uintptr_t)&Fadt;
    Header(&Xsdt.Header, ACPI_SIG_XSDT, sizeof(Xsdt), 1);

    memcpy(Rsdp.Signature, ACPI_SIG_RSDP, sizeof(Rsdp.Signature));
    memcpy(Rsdp.OemId, "LIBNT ", ACPI_OEM_ID_SIZE);
    Rsdp.Revision = 2;
    Rsdp.Length = sizeof(Rsdp);
    Rsdp.XsdtPhysicalAddress = (UINT64)(uintptr_t)&Xsdt;
    Checksum((UINT8 *)&Rsdp, ACPI_RSDP_CHECKSUM_LENGTH, &Rsdp.Checksum);
    Checksum((UINT8 *)&Rsdp, ACPI_RSDP_XCHECKSUM_LENGTH, &Rsdp.ExtendedChecksum);
}

/* The GPIO handler of \_SB.GPIO: ACPICA puts the field's Connection into the context before each access (evregion.c) */
static ACPI_CONNECTION_INFO Connection;
static UINT8 *SeenConnection;
static UINT16 SeenLength;
static UINT32 SeenPinIndex, SeenWidth;
static int Accesses;

static ACPI_STATUS GpioSetup(ACPI_HANDLE Region, UINT32 Function, void *HandlerContext, void **RegionContext)
{
    *RegionContext = HandlerContext;
    return AE_OK;
}

static ACPI_STATUS GpioHandler(UINT32 Function, ACPI_PHYSICAL_ADDRESS Address, UINT32 BitWidth, UINT64 *Value,
                               void *HandlerContext, void *RegionContext)
{
    ACPI_CONNECTION_INFO *Info = HandlerContext;
    UINT16 PinTable;

    Accesses++;
    SeenConnection = Info->Connection;
    SeenLength = Info->Length;
    SeenPinIndex = (UINT32)Address;
    SeenWidth = BitWidth;
    if (Info->Connection == NULL || Info->Length < 23 || Info->Connection[0] != ACPI_RESOURCE_NAME_GPIO)
        return AE_BAD_PARAMETER;
    if ((Function & ACPI_IO_MASK) == ACPI_READ)
    {
        memcpy(&PinTable, &Info->Connection[14], sizeof(PinTable));
        memcpy(Value, &Info->Connection[PinTable + 2 * Address], sizeof(UINT16));
        *Value &= 1;
    }
    return AE_OK;
}

static long ReadPin(const char *Method, ACPI_STATUS *Status)
{
    ACPI_OBJECT Result;
    ACPI_BUFFER Buffer = { sizeof(Result), &Result };
    UINT16 PinTable, Pin;

    Accesses = 0;
    SeenConnection = NULL;
    *Status = AcpiEvaluateObjectTyped(NULL, (ACPI_STRING)Method, NULL, &Buffer, ACPI_TYPE_INTEGER);
    if (ACPI_FAILURE(*Status) || Accesses != 1 || SeenConnection == NULL)
        return -1;
    memcpy(&PinTable, &SeenConnection[14], sizeof(PinTable));
    memcpy(&Pin, &SeenConnection[PinTable + 2 * SeenPinIndex], sizeof(Pin));
    if (SeenWidth != 1 || Result.Integer.Value != (Pin & 1))
        return -1;
    return Pin;
}

int main(void)
{
    ACPI_HANDLE Gpio;
    ACPI_STATUS Status;
    long Pin;

    BuildTables();
    CHECK(AcpiInitializeSubsystem() == AE_OK, "subsystem");
    CHECK(AcpiInitializeTables(NULL, 4, FALSE) == AE_OK, "tables");
    Status = AcpiLoadTables();
    CHECK(Status == AE_OK, "loading the table: %s", AcpiFormatException(Status));
    CHECK(AcpiGetHandle(NULL, "\\_SB.GPIO", &Gpio) == AE_OK, "no \\_SB.GPIO");
    Status = AcpiInstallAddressSpaceHandler(Gpio, ACPI_ADR_SPACE_GPIO, GpioHandler, GpioSetup, &Connection);
    CHECK(Status == AE_OK, "GPIO handler: %s", AcpiFormatException(Status));
    Status = AcpiInitializeObjects(ACPI_FULL_INITIALIZATION);
    CHECK(Status == AE_OK, "objects: %s", AcpiFormatException(Status));

    Pin = ReadPin("\\_SB.GPIO.RBKW", &Status);
    CHECK(Pin == 0x10, "Connection to a template defined before the field: %s, pin %ld", AcpiFormatException(Status), Pin);

    Pin = ReadPin("\\_SB.GPIO.RLID", &Status);
    CHECK(Pin == 0x59, "Connection (\\_SB.LID.GMOD) defined after the field: %s, pin %ld", AcpiFormatException(Status), Pin);

    Pin = ReadPin("\\_SB.GPIO.RLI2", &Status);
    CHECK(Pin == 0x5A, "second field of the same Connection: %s, pin %ld", AcpiFormatException(Status), Pin);

    Pin = ReadPin("\\_SB.GPIO.RAIR", &Status);
    CHECK(Pin == 0x90, "Connection (\\_SB.I2C1.SNMU.GPIA) defined after the field: %s, pin %ld", AcpiFormatException(Status), Pin);

    Pin = ReadPin("\\_SB.GPIO.RLID", &Status);
    CHECK(Pin == 0x59, "second access: %s, pin %ld", AcpiFormatException(Status), Pin);

    Pin = ReadPin("\\_SB.GPIO.RMIS", &Status);
    CHECK(ACPI_FAILURE(Status) && Accesses == 0, "Connection to a name that is never defined reached the handler: %s",
          AcpiFormatException(Status));

    CHECK(AcpiTerminate() == AE_OK, "terminate");
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
