# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Pin adapter-mapped ADMA2 for the Raspberry Pi 4 eMMC2 host
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
source = (args.root / "drivers/bus/sd/hardware.c").read_text()
inf = (args.root / "drivers/bus/sd/sdbus.inf").read_text()
assert "ACPI\\BRCME88C" in inf, "sdbus must bind the Raspberry Pi 4 eMMC2 host"
attach = source[source.index("NTSTATUS\nSdBusHardwareAttach("):source.index("NTSTATUS\nSdBusHardwareSetHs400EnhancedStrobe(")]

fixture = r"""
#include <assert.h>
#include <string.h>
#include <wchar.h>
typedef unsigned int ULONG, *PULONG;
typedef int NTSTATUS;
typedef unsigned char BOOLEAN;
typedef const wchar_t *PCWSTR;
typedef struct { ULONG Data; } GUID;
typedef struct _DEVICE_OBJECT { PCWSTR Id; BOOLEAN Pci; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { int Unused; } SDBUS_HARDWARE_OPS;
enum { SdBusHostSdhci, SdBusHostBcm2835 };
typedef struct _FDO_EXTENSION
{
    void *HardwareExtension;
    PDEVICE_OBJECT PhysicalDevice;
    BOOLEAN PciDevice;
    BOOLEAN DwordReadsOnly;
    BOOLEAN Adma2ViaAdapter;
    int HostType;
} FDO_EXTENSION, *PFDO_EXTENSION;
#define TRUE 1
#define FALSE 0
#define _In_
#define ASSERT assert
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define SDBUS_DSM_FUNC0_V18_CAPABLE 0x8
#define DevicePropertyBusTypeGuid 0
static const GUID GUID_BUS_TYPE_PCI = { 1 };
static int DsmProbes, OpsAttached, VendorAttaches;
static const SDBUS_HARDWARE_OPS SdBusBcm2847Ops, SdBusBrcmstbOps;
static BOOLEAN IsEqualGUID(const GUID *a, const GUID *b) { return a->Data == b->Data; }
static NTSTATUS IoGetDeviceProperty(PDEVICE_OBJECT Pdo, int Property, ULONG Size, GUID *Value, PULONG Length)
{
    assert(Property == DevicePropertyBusTypeGuid && Size == sizeof(*Value));
    Value->Data = Pdo->Pci ? GUID_BUS_TYPE_PCI.Data : 2;
    *Length = sizeof(*Value);
    return STATUS_SUCCESS;
}
static BOOLEAN SdBusDeviceMatchesAnyId(PDEVICE_OBJECT Pdo, const PCWSTR *Ids, ULONG Count)
{
    ULONG Index;
    for (Index = 0; Index < Count; Index++)
        if (!wcscmp(Pdo->Id, Ids[Index]))
            return TRUE;
    return FALSE;
}
static void SdBusGl9755ApplyPlatformConfig(PFDO_EXTENSION Fdo) { (void)Fdo; }
static NTSTATUS SdBusK1xAttach(PFDO_EXTENSION Fdo) { (void)Fdo; VendorAttaches++; return STATUS_SUCCESS; }
static NTSTATUS SdBusJh7110Attach(PFDO_EXTENSION Fdo) { (void)Fdo; VendorAttaches++; return STATUS_SUCCESS; }
static NTSTATUS SdBusHardwareAttachOps(PFDO_EXTENSION Fdo, const SDBUS_HARDWARE_OPS *Ops) { (void)Fdo; (void)Ops; OpsAttached++; return STATUS_SUCCESS; }
static NTSTATUS SdBusBrcmDsmProbe(PFDO_EXTENSION Fdo, PULONG Modes) { (void)Fdo; *Modes = 0; DsmProbes++; return STATUS_SUCCESS; }
""" + attach + r"""
static void Attach(PCWSTR Id, BOOLEAN Pci, FDO_EXTENSION *Fdo, DEVICE_OBJECT *Pdo)
{
    Pdo->Id = Id;
    Pdo->Pci = Pci;
    memset(Fdo, 0, sizeof(*Fdo));
    Fdo->PhysicalDevice = Pdo;
    DsmProbes = OpsAttached = VendorAttaches = 0;
    assert(SdBusHardwareAttach(Fdo) == STATUS_SUCCESS);
}
int main(void)
{
    FDO_EXTENSION Fdo;
    DEVICE_OBJECT Pdo;

    Attach(L"BRCME88C", FALSE, &Fdo, &Pdo);
    assert(Fdo.Adma2ViaAdapter && !Fdo.PciDevice && Fdo.HostType == SdBusHostSdhci);
    assert(!DsmProbes && !OpsAttached && !VendorAttaches && Fdo.HardwareExtension == NULL);

    Attach(L"BRCM5D12", FALSE, &Fdo, &Pdo);
    assert(!Fdo.Adma2ViaAdapter && DsmProbes == 1 && !OpsAttached);

    Attach(L"PNP0D40", FALSE, &Fdo, &Pdo);
    assert(!Fdo.Adma2ViaAdapter && !DsmProbes && !OpsAttached && !VendorAttaches);

    Attach(L"VEN_1217&DEV_8621", TRUE, &Fdo, &Pdo);
    assert(!Fdo.Adma2ViaAdapter && Fdo.PciDevice);
    return 0;
}
"""

with tempfile.TemporaryDirectory() as directory:
    program = Path(directory) / "sdbus-emmc2-dma"
    c_source = Path(directory) / "sdbus-emmc2-dma.c"
    c_source.write_text(fixture)
    subprocess.run([args.cc, "-std=c11", "-Wall", "-Werror", "-Wno-unused-function", str(c_source), "-o", str(program)], check=True)
    subprocess.run([str(program)], check=True)
print("sdbus: BRCME88C uses adapter-mapped ADMA2; Pi 5, generic and PCI hosts unchanged")
