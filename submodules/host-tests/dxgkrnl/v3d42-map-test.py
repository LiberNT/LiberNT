# PROJECT:     LiberNT graphics host tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Check serialized per-process native page-table updates
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
source = (args.root / "drivers/directx/rpi4v3d/wddm.c").read_text()
update_start = source.index("static NTSTATUS\nV3dUpdateProcessTable(")
update_end = source.index("\n}\n", update_start) + 3
page_table = (args.root / "drivers/directx/rpi4v3d/v3d_page_table.h").read_text()
queues = (args.root / "drivers/directx/rpi4v3d/cl_wire.h").read_text()
defines = "\n".join(line for line in (page_table + queues).splitlines()
                    if line.startswith(("#define V3D42_GPUVA_", "#define V3D42_PT_ENTRIES")))
fixture = r"""
#include <assert.h>
#include <stdint.h>
#include <string.h>
typedef uint32_t ULONG, UINT;
typedef ULONG *PULONG;
typedef uint64_t ULONGLONG;
typedef int32_t NTSTATUS;
typedef unsigned KIRQL;
typedef int BOOLEAN;
typedef struct { ULONGLONG QuadPart; } PHYSICAL_ADDRESS;
#define VOID void
#define CONST const
#define TRUE 1
#define FALSE 0
#define PAGE_SHIFT 12
#define PAGE_SIZE (1u << PAGE_SHIFT)
#define MAXULONGLONG UINT64_MAX
#define PASSIVE_LEVEL 0
#define Executive 0
#define KernelMode 0
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xc000000d)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xc00000bb)
#define STATUS_DEVICE_NOT_READY ((NTSTATUS)0xc00000a3)
#define STATUS_DEVICE_BUSY ((NTSTATUS)0x80000011)
#define STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE ((NTSTATUS)0xc01e0110)
#define NT_SUCCESS(status) ((NTSTATUS)(status) >= 0)
#define DXGK_PTE_PAGE_TABLE_PAGE_4KB 0
#define DXGK_PAGETABLEUPDATE_CPU_VIRTUAL 0
#define NT_ASSERT assert
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define RPI5VC4_DYNAMIC_GPUVA_START 0x20000000u
#define V3D42_OVERFLOW_VA 0x1f800000u
#define V3D42_OVERFLOW_BYTES (8u * 1024 * 1024)
enum { V3d42GpuSegment = 1, V3d42ScanoutSegment = 2 };
typedef struct {
    ULONG Valid, Zero, LargePage, PageTablePageSize, PhysicalAdapterIndex, Segment, ReadOnly;
    ULONGLONG PageAddress;
} DXGK_PTE;
typedef struct {
    void *hProcess, *hAllocation;
    ULONG UpdateMode, PageTableLevel, StartIndex, NumPageTableEntries;
    ULONGLONG FirstPteVirtualAddress, AllocationOffsetInBytes;
    struct { void *CpuVirtual; } PageTableAddress;
    const DXGK_PTE *pPageTableEntries;
    struct { unsigned Use64KBPages, Repeat; } Flags;
} DXGK_BUILDPAGINGBUFFER_UPDATEPAGETABLE;
typedef struct {
    int Engine, NativeMutex, Draining, Faulted, Quarantined, NativeDirty;
    struct { int Active; ULONG Pfn; } NativeState;
    struct { PHYSICAL_ADDRESS Bus; ULONGLONG Bytes; } Segment;
    struct { struct { struct { PHYSICAL_ADDRESS PhysicAddress; } Mode; ULONGLONG Bytes; } Scanout; } Display;
} V3D42_ADAPTER;
typedef struct {
    V3D42_ADAPTER *Adapter;
    ULONG Id, *Table;
    int Overflow;
    struct { PHYSICAL_ADDRESS Bus; void *Cpu; } Native;
    struct { PHYSICAL_ADDRESS Bus; } Scratch;
} V3D42_PROCESS;
static unsigned mutex_held, spin_held;
static void (*before_wait)(void);
static KIRQL KeGetCurrentIrql(void) { return spin_held ? 2 : PASSIVE_LEVEL; }
static NTSTATUS KeWaitForSingleObject(int *mutex, int reason, int mode, int alert, void *timeout) {
    (void)reason; (void)mode; (void)alert; (void)timeout;
    assert(!spin_held && !mutex_held);
    if (before_wait) before_wait();
    assert(!*mutex);
    *mutex = 1; mutex_held = 1;
    return STATUS_SUCCESS;
}
static void KeReleaseMutex(int *mutex, int wait) {
    (void)wait; assert(*mutex && mutex_held && !spin_held);
    *mutex = 0; mutex_held = 0;
}
static void KeAcquireSpinLock(int *lock, KIRQL *old) {
    assert(!*lock && !spin_held); *old = PASSIVE_LEVEL; *lock = 1; spin_held = 1;
}
static void KeReleaseSpinLock(int *lock, KIRQL old) {
    assert(*lock && spin_held && old == PASSIVE_LEVEL); *lock = 0; spin_held = 0;
}
static void RtlCopyMemory(void *to, const void *from, size_t bytes) {
    assert(mutex_held && spin_held); memcpy(to, from, bytes);
}
static void KeMemoryBarrier(void) { assert(mutex_held && spin_held); }
static int V3dHasDisplay(const V3D42_ADAPTER *adapter) { (void)adapter; return 0; }
#include "v3d_native_pte.h"
"""
test = r"""
static V3D42_ADAPTER adapter;
static void BecomeResident(void) {
    adapter.NativeState.Active = TRUE;
    adapter.NativeState.Pfn = 0x200;
    adapter.Draining = TRUE;
    before_wait = NULL;
}
static void TestProcessUpdates(void) {
    ULONG shadow[8] = {0}, native[8] = {0};
    V3D42_PROCESS process = {.Adapter = &adapter, .Id = 7, .Table = shadow,
                            .Native = {.Bus = {0x200000}, .Cpu = native}};
    DXGK_PTE ptes[2] = {{.Valid = 1, .PageAddress = 0x55}, {.Valid = 1, .Zero = 1}};
    DXGK_BUILDPAGINGBUFFER_UPDATEPAGETABLE update = {
        .hProcess = &process,
        .UpdateMode = DXGK_PAGETABLEUPDATE_CPU_VIRTUAL,
        .PageTableAddress = {shadow}, .NumPageTableEntries = 1,
        .FirstPteVirtualAddress = 4 * PAGE_SIZE, .pPageTableEntries = ptes
    };
    adapter.NativeState.Active = TRUE;
    adapter.NativeState.Pfn = 0x100;
    adapter.Draining = TRUE;
    assert(V3dUpdateProcessTable(&adapter, &update) == STATUS_SUCCESS);
    assert(shadow[4] == (V3D_PTE_VALID | V3D_PTE_WRITEABLE | 0x55));
    assert(native[4] == shadow[4] && !adapter.NativeDirty);
    assert(!shadow[3] && !shadow[5] && !native[3] && !native[5]);

    ptes[0].PageAddress++;
    before_wait = BecomeResident;
    assert(V3dUpdateProcessTable(&adapter, &update) == STATUS_DEVICE_BUSY);
    assert(!before_wait && native[4] == shadow[4] && (shadow[4] & 0xff) == 0x55);
    assert(!adapter.NativeDirty && !mutex_held && !spin_held);
    adapter.Draining = FALSE;
    assert(V3dUpdateProcessTable(&adapter, &update) == STATUS_SUCCESS);
    assert(adapter.NativeDirty && native[4] == shadow[4] && (shadow[4] & 0xff) == 0x56);

    adapter.NativeState.Pfn = 0x100;
    adapter.Draining = TRUE;
    assert(V3dUpdateProcessTable(&adapter, &update) == STATUS_SUCCESS);
    assert(adapter.NativeDirty);
    for (unsigned fault = 0; fault < 2; ++fault) {
        adapter.Faulted = fault == 0;
        adapter.Quarantined = fault == 1;
        ptes[0].PageAddress++;
        assert(V3dUpdateProcessTable(&adapter, &update) == STATUS_DEVICE_BUSY);
        assert(native[4] == shadow[4] && (shadow[4] & 0xff) == 0x56);
        assert(!mutex_held && !spin_held);
    }
    adapter.Faulted = adapter.Quarantined = FALSE;
    update.NumPageTableEntries = 2;
    assert(V3dUpdateProcessTable(&adapter, &update) == STATUS_INVALID_PARAMETER);
    assert(native[4] == shadow[4] && (shadow[4] & 0xff) == 0x56);
    assert(!native[5] && !shadow[5] && !mutex_held && !spin_held);
}
int main(void) {
    TestProcessUpdates();
    return 0;
}
"""
with tempfile.TemporaryDirectory(dir=Path.cwd()) as temp:
    c_file = Path(temp) / "map.c"
    c_file.write_text(defines + "\n" + fixture + source[update_start:update_end] + test)
    binary = Path(temp) / "map"
    subprocess.run([args.cc, "-std=c11", "-Wall", "-Werror", "-Wno-unused-function",
                    "-I", str(args.root / "drivers/directx/rpi4v3d"),
                    str(c_file), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print("v3d42 map: passed")
