/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Exercise production GENET firmware MAC and HAL enumeration paths
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef int32_t NTSTATUS, LONG;
typedef uint32_t ULONG;
typedef uint64_t ULONG64;
typedef uint16_t USHORT;
typedef uint8_t UCHAR, BOOLEAN;
#define _Field_range_(a, b)
#include "mac-address.inc"
#define static_assert _Static_assert
#define FIELD_OFFSET(t, f) offsetof(t, f)
#include "registers.h"

#define STATUS_SUCCESS 0
#define STATUS_NOT_FOUND (-1)
#define STATUS_DEVICE_CONFIGURATION_ERROR (-2)
#define STATUS_INSUFFICIENT_RESOURCES (-3)
#define NT_SUCCESS(s) ((s) >= 0)
#define TRUE 1
#define FALSE 0
#define PASSIVE_LEVEL 0
#define NT_FRE_ASSERT assert
#define NT_ASSERT assert
#define ETH_LENGTH_OF_ADDRESS 6
#define ETH_IS_MULTICAST(a) (((const UCHAR *)(a))[0] & 1)
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define RtlUlongByteSwap __builtin_bswap32
#define RtlUshortByteSwap __builtin_bswap16
#define DbgPrintEx(...) ((void)0)
#define GRD(a, r) ((a)->registers->r)
#define GWR(a, r, v) ((a)->registers->r = (v))

typedef struct {
    GenetRegisters *registers;
    NET_ADAPTER_LINK_LAYER_ADDRESS permanentMacAddress, currentMacAddress;
} GenetAdapter;
typedef struct { int Fdt; ULONG Node; } FDT_DRIVER_TREE;
typedef struct { struct { struct { struct { ULONG64 QuadPart; } Start; } Memory; } u; } FakeResource;
static FakeResource Resource = {.u.Memory.Start.QuadPart = 0xfd580000};
static const NET_ADAPTER_LINK_LAYER_ADDRESS broadcastMacAddress = {6, {255,255,255,255,255,255}};
static const UCHAR Factory[6] = {0xdc, 0xa6, 0x32, 0x12, 0x34, 0x56};
static const UCHAR Other[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
static const UCHAR Zero[6], Multicast[6] = {1, 0, 0x5e, 1, 2, 3};
static const void *Primary = Factory, *Secondary;
static ULONG PrimaryLength = 6, SecondaryLength;
static NTSTATUS OpenStatus;
static unsigned Opens, Closes;

static unsigned KeGetCurrentIrql(void) { return PASSIVE_LEVEL; }
static void KeStallExecutionProcessor(unsigned delay) { (void)delay; }
static NTSTATUS FdtDriverOpenByAddress(const char *compatible, ULONG64 address, FDT_DRIVER_TREE *tree)
{
    assert(strcmp(compatible, "brcm,bcm2711-genet-v5") == 0);
    assert(address == Resource.u.Memory.Start.QuadPart);
    ++Opens;
    tree->Node = 7;
    return OpenStatus;
}
static const void *FdtGetProperty(const int *fdt, ULONG node, const char *name, ULONG *length)
{
    assert(fdt && node == 7);
    if (strcmp(name, "mac-address") == 0) {
        *length = PrimaryLength;
        return Primary;
    }
    assert(strcmp(name, "local-mac-address") == 0);
    *length = SecondaryLength;
    return Secondary;
}
static void FdtDriverClose(FDT_DRIVER_TREE *tree)
{
    assert(tree->Node == 7);
    ++Closes;
}

static BOOLEAN Acpi, TreePresent, Fadt;
static unsigned TreeInitializations, TreePdos, AcpiPdos;
static int DriverObject, FdoExtension, AcpiPdo;
static BOOLEAN HalpFdtInitialize(void) { ++TreeInitializations; return TreePresent; }
static BOOLEAN HalpAcpiFirmwareDescribesDevices(void) { return Acpi; }
static NTSTATUS HalpCreateFdtPdos(int driver, int extension)
{
    (void)driver; (void)extension; ++TreePdos; return STATUS_SUCCESS;
}
static BOOLEAN HalAcpiGetTable(int index, unsigned signature)
{
    (void)index; (void)signature; return Fadt;
}
static NTSTATUS HalpCreatePdo(int driver, int extension, int type, void *data)
{
    (void)driver; (void)extension; (void)type; (void)data;
    ++AcpiPdos;
    return STATUS_SUCCESS;
}

#include "firmware-under-test.inc"

int main(int argc, char **argv)
{
    GenetRegisters registers = {0};
    GenetAdapter adapter = {.registers = &registers};
    unsigned acpi, tree, fadt;

    assert(argc == 2);
    if (strcmp(argv[1], "program") == 0) {
        memcpy(adapter.currentMacAddress.Address, Factory, 6);
        adapter.currentMacAddress.Length = 6;
        GenetMacInitialize(&adapter);
        assert(registers.UMAC.MAC0 == 0xdca63212);
        assert(registers.UMAC.MAC1 == 0x3456);
        return 0;
    }
    if (strcmp(argv[1], "enumeration") == 0) {
        for (acpi = 0; acpi < 2; ++acpi)
            for (tree = 0; tree < 2; ++tree)
                for (fadt = 0; fadt < 2; ++fadt) {
                    Acpi = acpi; TreePresent = tree; Fadt = fadt;
                    TreeInitializations = TreePdos = AcpiPdos = 0;
                    assert(Enumerate() == STATUS_SUCCESS);
                    assert(TreeInitializations == 1);
                    assert(TreePdos == (!acpi && tree));
                    assert(AcpiPdos == (acpi || !tree || fadt));
                }
        return 0;
    }

    assert(ReadMac(&adapter) == STATUS_SUCCESS);
    assert(adapter.permanentMacAddress.Length == 6);
    assert(memcmp(adapter.permanentMacAddress.Address, Factory, 6) == 0);
    assert(Opens == 1 && Closes == 1);
    registers.UMAC.MAC0 = 0x02112233;
    registers.UMAC.MAC1 = 0x4455;
    assert(ReadMac(&adapter) == STATUS_SUCCESS);
    assert(memcmp(adapter.permanentMacAddress.Address, Other, 6) == 0);
    assert(Opens == 1 && Closes == 1);
    registers.UMAC.MAC0 = 0x01000000;
    assert(ReadMac(&adapter) == STATUS_SUCCESS);
    assert(memcmp(adapter.permanentMacAddress.Address, Factory, 6) == 0);
    assert(Opens == Closes);
    registers.UMAC.MAC0 = registers.UMAC.MAC1 = 0;
    Secondary = Other;
    SecondaryLength = 6;
    for (tree = 0; tree < 6; ++tree) {
        Primary = tree == 0 ? Zero : tree == 1 ? Multicast :
                  tree == 2 || tree == 5 ? Factory :
                  tree == 3 ? broadcastMacAddress.Address : NULL;
        PrimaryLength = tree == 2 ? 5 : tree == 5 ? 7 : 6;
        assert(ReadMac(&adapter) == STATUS_SUCCESS);
        assert(memcmp(adapter.permanentMacAddress.Address, Other, 6) == 0);
        assert(Opens == Closes);
    }
    Secondary = Zero;
    assert(ReadMac(&adapter) == STATUS_DEVICE_CONFIGURATION_ERROR);
    assert(Opens == Closes);
    OpenStatus = STATUS_INSUFFICIENT_RESOURCES;
    assert(ReadMac(&adapter) == OpenStatus);
    assert(Opens == Closes + 1);
    registers.Sys.RBuf_Flush_Ctrl = BG_SYS_RBUF_FLUSH_RESET;
    assert(ReadMac(&adapter) == STATUS_NOT_FOUND);
    assert(Opens == Closes + 1);
    return 0;
}
