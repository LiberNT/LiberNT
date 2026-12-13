# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Exercise ACPI producer windows through ARM64 PCI address translation
# COPYRIGHT:   Copyright 2026 LiberNT contributors

import argparse
import pathlib
import subprocess
import tempfile


def function(source: str, name: str) -> str:
    signature = source.index("\n" + name + "(")
    start = source.rfind("\n\n", 0, signature) + 2
    end = source.index("\n}\n", signature) + 3
    return source[start:end]


parser = argparse.ArgumentParser()
parser.add_argument("--root", required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
root = pathlib.Path(args.root)
acpi = (root / "drivers/bus/acpi/busmgr/pci_root.c").read_text()
hal = (root / "ntos/hal/armcommon/halarm64.c").read_text()
shared = (root / "sdk/include/libernt/hal/acpi_pci.h").read_text()
private = (root / "ntos/hal/armcommon/include/halacpip.h").read_text()

fixture = r'''
#include "precomp.h"
#include <assert.h>
#include <stdint.h>
typedef uint64_t ULONG64, ULONGLONG;
typedef int64_t LONGLONG;
typedef int32_t LONG;
typedef ULONG INTERFACE_TYPE;
typedef struct { LONGLONG QuadPart; } PHYSICAL_ADDRESS, *PPHYSICAL_ADDRESS;
#define PCIBus 5
#define FASTCALL
#define KeMemoryBarrier() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#define WriteRelease(p, v) __atomic_store_n((p), (v), __ATOMIC_RELEASE)
#define ReadAcquire(p) __atomic_load_n((p), __ATOMIC_ACQUIRE)
int HostTestFailures;
static unsigned int Checks;
#define CHECK(x) do { Checks++; if (!(x)) { \
    fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); HostTestFailures++; \
} } while (0)
'''
fixture += shared[shared.index("typedef struct _HAL_ACPI_PCI_WINDOW"):
                  shared.index("/*\n * ACPI _DMA")]
fixture += private[private.index("#define HALP_ARM64_MAX_PCI_WINDOWS"):
                   private.index("extern HALP_ARM64_PCI_WINDOW")]
fixture += hal[hal.index("#define HAL_ARM64_MAX_PCI_ROOT_BRIDGES"):
               hal.index("/* Tags for memory allocation */")]
fixture += r'''
static HALP_ARM64_PCI_WINDOW HalpArm64PciWindows[HALP_ARM64_MAX_PCI_WINDOWS];
static ULONG HalpArm64PciWindowCount;
static void *HalpAcpiMcfgAllocations;
static ULONG HalpAcpiMcfgAllocationCount;
'''
for name in (
    "AcpiPciRootInitWindow",
    "AcpiPciRootAccumulateWindow",
    "AcpiPciRootAccumulateAddress",
    "AcpiPciRootAccumulateBusRange",
    "AcpiPciRootSetTranslation",
    "AcpiPciRootProcessResource",
):
    fixture += function(acpi, name)
fixture += hal[hal.index("\nstatic\nVOID\nHalpArm64AddPci"):
               hal.index("\nVOID\nNTAPI\nHalpRegisterPciRouteQuery(")]
fixture += function(hal, "HalpTranslateBusAddress")
fixture += r'''
static void Reset(void)
{
    memset(HalpArm64PciWindows, 0, sizeof(HalpArm64PciWindows));
    HalpArm64PciWindowCount = 0;
    memset(HalpArm64PciRootBridges, 0, sizeof(HalpArm64PciRootBridges));
    HalpArm64PciRootBridgeCount = 0;
}

static void Translate(ULONG Bus, ULONG64 Address, ULONG Space,
                      BOOLEAN Success, ULONG64 Expected, ULONG ExpectedSpace)
{
    PHYSICAL_ADDRESS Input = { (LONGLONG)Address }, Output;
    CHECK(HalpTranslateBusAddress(PCIBus, Bus, Input, &Space, &Output) == Success);
    CHECK((ULONG64)Output.QuadPart == Expected);
    CHECK(Space == ExpectedSpace);
}

#define TestDescriptor(Kind, Member) do { \
    HAL_ACPI_PCI_ROOT_INFO Info = {0}; \
    ACPI_RESOURCE Resource = {0}; \
    Resource.Type = ACPI_RESOURCE_TYPE_##Kind; \
    Resource.Data.Member.ProducerConsumer = ACPI_PRODUCER; \
    Resource.Data.Member.ResourceType = ACPI_MEMORY_RANGE; \
    Resource.Data.Member.Address.Minimum = 0x8000; \
    Resource.Data.Member.Address.Maximum = 0x8fff; \
    Resource.Data.Member.Address.AddressLength = 0x1000; \
    Resource.Data.Member.Address.TranslationOffset = 0x1000; \
    AcpiPciRootProcessResource(&Info, &Resource); \
    CHECK(Info.MemoryWindow.Present && Info.MemoryWindow.Base == 0x8000); \
    Resource.Data.Member.ProducerConsumer = ACPI_CONSUMER; \
    Resource.Data.Member.Address.Minimum = 0xa000; \
    Resource.Data.Member.Address.Maximum = 0xafff; \
    Resource.Data.Member.Address.TranslationOffset = 0; \
    AcpiPciRootProcessResource(&Info, &Resource); \
    CHECK(Info.MemoryWindow.Limit == 0x8fff); \
    CHECK(Info.MemoryWindow.Translation == 0x1000); \
    Resource.Data.Member.Info.Mem.Caching = ACPI_PREFETCHABLE_MEMORY; \
    AcpiPciRootProcessResource(&Info, &Resource); \
    CHECK(!Info.PrefetchWindow.Present); \
    Resource.Data.Member.ResourceType = ACPI_IO_RANGE; \
    AcpiPciRootProcessResource(&Info, &Resource); \
    CHECK(!Info.IoWindow.Present); \
} while (0)

int main(void)
{
    HAL_ACPI_PCI_ROOT_INFO Info = {0};
    ACPI_RESOURCE Resource = {0};
    ULONG Count;
    ULONG Index;

    TestDescriptor(ADDRESS16, Address16);
    TestDescriptor(ADDRESS32, Address32);
    TestDescriptor(ADDRESS64, Address64);
    TestDescriptor(EXTENDED_ADDRESS64, ExtAddress64);
    Reset();
    AcpiPciRootInitWindow(&Info.MemoryWindow);
    Info.BusStart = 0;
    Info.BusEnd = 255;
    Resource.Type = ACPI_RESOURCE_TYPE_ADDRESS64;
    Resource.Data.Address64.ProducerConsumer = ACPI_PRODUCER;
    Resource.Data.Address64.ResourceType = ACPI_MEMORY_RANGE;
    Resource.Data.Address64.Address.Minimum = 0xf8000000ULL;
    Resource.Data.Address64.Address.Maximum = 0xfbffffffULL;
    Resource.Data.Address64.Address.AddressLength = 0x4000000;
    Resource.Data.Address64.Address.TranslationOffset = 0x508000000ULL;
    AcpiPciRootProcessResource(&Info, &Resource);
    Resource.Data.Address64.ProducerConsumer = ACPI_CONSUMER;
    Resource.Data.Address64.Address.Minimum = 0xfd500000;
    Resource.Data.Address64.Address.Maximum = 0xfd509fff;
    Resource.Data.Address64.Address.AddressLength = 0xa000;
    Resource.Data.Address64.Address.TranslationOffset = 0;
    AcpiPciRootProcessResource(&Info, &Resource);
    CHECK(Info.MemoryWindow.Base == 0xf8000000ULL);
    CHECK(Info.MemoryWindow.Limit == 0xfbffffffULL);
    CHECK(Info.MemoryWindow.Translation == 0x508000000ULL);
    HalpConfigurePciRootBridge(&Info);
    Translate(1, 0xf8000000, 0, TRUE, 0x600000000ULL, 0);
    Translate(255, 0xfbffffff, 0, TRUE, 0x603ffffffULL, 0);
    Translate(1, 0xfd500000, 0, TRUE, 0xfd500000, 0);

    Reset();
    Info.BusStart = 2;
    Info.BusEnd = 4;
    Info.MemoryWindow.Limit = 0xfbffffffULL;
    Info.MemoryWindow.Translation = 0x508000000ULL;
    Info.PrefetchWindow = Info.MemoryWindow;
    Info.PrefetchWindow.Base = 0x100000000ULL;
    Info.PrefetchWindow.Limit = 0x100000fffULL;
    Info.PrefetchWindow.Translation = 0x600000000ULL;
    Info.IoWindow = Info.MemoryWindow;
    Info.IoWindow.Base = 0x1000;
    Info.IoWindow.Limit = 0x1fff;
    Info.IoWindow.Translation = 0x20000000;
    HalpConfigurePciRootBridge(&Info);
    Translate(2, 0xf8000010, 0, TRUE, 0x600000010ULL, 0);
    Translate(4, 0xfbffffff, 0, TRUE, 0x603ffffffULL, 0);
    Translate(1, 0xf8000000, 0, TRUE, 0xf8000000, 0);
    Translate(5, 0xf8000000, 0, TRUE, 0xf8000000, 0);
    Translate(2, 0xf7ffffff, 0, TRUE, 0xf7ffffff, 0);
    Translate(2, 0xfc000000, 0, TRUE, 0xfc000000, 0);
    Translate(2, 0x100000fffULL, 0, TRUE, 0x700000fffULL, 0);
    Translate(2, 0x1010, 1, TRUE, 0x20001010, 0);
    Translate(1, 0x1010, 1, FALSE, 0x1010, 1);
    Count = HalpArm64PciWindowCount;
    HalpConfigurePciRootBridge(&Info);
    CHECK(HalpArm64PciWindowCount == Count);
    Translate(2, 0xf8000010, 0, TRUE, 0x600000010ULL, 0);

    Info.MemoryWindow.Translation++;
    HalpConfigurePciRootBridge(&Info);
    CHECK(HalpArm64PciWindowCount == Count);
    Translate(2, 0xf8000010, 0, TRUE, 0x600000010ULL, 0);

    Reset();
    Info.IoWindow.Present = FALSE;
    Info.PrefetchWindow.Present = FALSE;
    Info.MemoryWindow.Base = 0x8000;
    Info.MemoryWindow.Limit = 0x8fff;
    Info.MemoryWindow.Translation = 0x1000;
    Info.MemoryWindow.HasTranslation = FALSE;
    HalpConfigurePciRootBridge(&Info);
    CHECK(HalpArm64PciWindowCount == 0);
    Translate(2, 0x8000, 0, TRUE, 0x8000, 0);
    Info.MemoryWindow.HasTranslation = TRUE;
    Info.MemoryWindow.Limit = 0x7fff;
    HalpConfigurePciRootBridge(&Info);
    CHECK(HalpArm64PciWindowCount == 0);
    Info.MemoryWindow.Base = 0;
    Info.MemoryWindow.Limit = UINT64_MAX;
    HalpConfigurePciRootBridge(&Info);
    CHECK(HalpArm64PciWindowCount == 0);
    Info.MemoryWindow.Limit = 0xfff;
    Info.MemoryWindow.Translation = UINT64_MAX - 0xffe;
    HalpConfigurePciRootBridge(&Info);
    CHECK(HalpArm64PciWindowCount == 0);
    Info.MemoryWindow.Base = 0x8000;
    Info.MemoryWindow.Limit = 0x8000;
    Info.MemoryWindow.Translation = 0;
    HalpConfigurePciRootBridge(&Info);
    CHECK(HalpArm64PciWindowCount == 1);
    Translate(2, 0x8000, 0, TRUE, 0x8000, 0);

    Reset();
    Info.BusStart = 5;
    Info.BusEnd = 4;
    HalpConfigurePciRootBridge(&Info);
    CHECK(HalpArm64PciWindowCount == 0 && HalpArm64PciRootBridgeCount == 0);
    Info.BusStart = 256;
    Info.BusEnd = 256;
    HalpConfigurePciRootBridge(&Info);
    CHECK(HalpArm64PciWindowCount == 0 && HalpArm64PciRootBridgeCount == 0);
    Info.MemoryWindow.Translation = 0x1000;
    for (Index = 0; Index <= HALP_ARM64_MAX_PCI_WINDOWS; ++Index)
    {
        Info.BusStart = Index;
        Info.BusEnd = Index;
        HalpConfigurePciRootBridge(&Info);
    }
    CHECK(HalpArm64PciWindowCount == HALP_ARM64_MAX_PCI_WINDOWS);
    Translate(0, 0x8000, 0, TRUE, 0x9000, 0);
    Translate(HALP_ARM64_MAX_PCI_WINDOWS, 0x8000, 0, TRUE, 0x8000, 0);
    printf("%u checks, %d failures\n", Checks, HostTestFailures);
    return HostTestFailures ? 1 : 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    binary = pathlib.Path(directory) / "pci-memory-window"
    source = binary.with_suffix(".c")
    source.write_text(fixture)
    subprocess.run(
        [
            args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wno-unused-variable", "-Wno-unused-but-set-variable", "-Wno-unused-parameter",
            "-I" + str(root / "submodules/host-tests/acpirouting"),
            "-I" + str(root / "drivers/bus/acpi/acpica/include"),
            str(source), "-o", str(binary),
        ],
        check=True,
    )
    subprocess.run([str(binary)], check=True)
