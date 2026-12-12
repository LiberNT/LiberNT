# PROJECT:     LiberNT graphics host tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Check the Pi 4 miniport's present flips and blits, their patching, the aperture map, and the copy job that executes them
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
display = (args.root / "drivers/directx/rpi4v3d/wddm_display.h").read_text()


def block(start, end):
    first = source.index(start)
    return source[first:source.index(end, first)]


types = block("typedef struct\n{\n    ULONG Magic, SrcPitch, Width, Height;", "typedef struct\n{\n    ULONG CommandPage;")
patch = block("/* The adapter is MultiEngineAware", "static NTSTATUS APIENTRY\nV3dPatch(")
aperture = block("/* Records the pages behind the aperture", "static NTSTATUS APIENTRY\nV3dBuildPaging(")
present = block("static BOOLEAN\nV3dBlitRect(", "static VOID\nV3dExecute(")
defines = "\n".join(line for line in source.splitlines() + display.splitlines()
                    if line.startswith(("#define V3D42_CONTEXT_MAGIC", "#define V3D42_DEVICE_MAGIC", "#define V3D42_COPY_", "#define V3D42_APERTURE_")))

fixture = r"""
#include <assert.h>
#include <stdint.h>
#include <string.h>
typedef uint32_t ULONG, UINT;
typedef uint64_t ULONGLONG, PFN_NUMBER;
typedef size_t SIZE_T;
typedef int64_t LONGLONG;
typedef int NTSTATUS, BOOLEAN, LONG;
typedef uint16_t WORD;
typedef unsigned char UCHAR, *PUCHAR, KIRQL;
typedef void *HANDLE;
typedef struct { int32_t left, top, right, bottom; } RECT;
typedef union { LONGLONG QuadPart; struct { ULONG LowPart; LONG HighPart; }; } PHYSICAL_ADDRESS;
#define APIENTRY
#define VOID void
#define CONST const
#define C_ASSERT(e)
#define TRUE 1
#define FALSE 0
#define PAGE_SIZE 4096u
#define PAGE_SHIFT 12
#define NT_ASSERT assert
#define PASSIVE_LEVEL 0
#define KeGetCurrentIrql() PASSIVE_LEVEL
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define RtlCopyMemory memcpy
#define min(a, b) ((a) < (b) ? (a) : (b))
static int locks, lock_taken;
#define KeAcquireSpinLock(l, i) (assert(!locks), ++locks, ++lock_taken, *(i) = 0)
#define KeReleaseSpinLock(l, i) (assert(locks == 1), --locks)
#define DbgPrint(...) ((void)0)
static LONG InterlockedIncrement(LONG *p) { return ++*p; }
static size_t RtlCompareMemory(const void *a, const void *b, size_t n)
{ size_t i = 0; while (i < n && ((const UCHAR *)a)[i] == ((const UCHAR *)b)[i]) ++i; return i; }
#define STATUS_SUCCESS 0
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_DEVICE_NOT_READY ((NTSTATUS)0xC00000A3)
#define STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER ((NTSTATUS)0xC01E0001)
#define STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE ((NTSTATUS)0xC01E0010)
#define V3D_PTE_WRITEABLE (1u << 29)
#define V3D_PTE_VALID (1u << 28)
#define V3D_PTE_PAGE_NUMBER_MASK (V3D_PTE_VALID - 1u)
#define V3D42_PT_ENTRIES (1u << 20)
#define RPI5VC4_NODE_3D 0u
#define RPI5VC4_NODE_TFU 1u
enum { V3d42GpuSegment = 1, V3d42ScanoutSegment = 2, V3d42CpuSegment = 3, V3d42ApertureSegment = 4 };
enum { DXGK_PRESENT_SOURCE_INDEX = 1, DXGK_PRESENT_DESTINATION_INDEX = 2, DXGK_PRESENT_MAX_INDEX = 2 };
typedef enum { Ct1Complete, Ct1Rejected, Ct1Uncertain = 3 } CT1_RESULT;
typedef struct { void *Context; void (*Barrier)(void); } CT1_IO;
typedef struct { ULONG Width, Height, Pitch; PHYSICAL_ADDRESS PhysicAddress; } DXGK_DISPLAY_INFORMATION;
typedef struct { void *Cpu; PHYSICAL_ADDRESS Bus; ULONG Bytes; } V3D42_SEGMENT;
typedef struct
{
    V3D42_SEGMENT Segment, Private, CopyList;
    struct { struct { DXGK_DISPLAY_INFORMATION Mode; ULONG Bytes; } Scanout; } Display;
    uint32_t *ApertureTable;
    int Engine;
    BOOLEAN Draining, HasDisplay;
} V3D42_ADAPTER;
static BOOLEAN V3dHasDisplay(const V3D42_ADAPTER *A) { return A->HasDisplay; }
typedef struct { V3D42_ADAPTER *Adapter; uint32_t *Table; } V3D42_PROCESS;
typedef struct { ULONG Magic; V3D42_ADAPTER *Adapter; V3D42_PROCESS *Process; } V3D42_DEVICE;
typedef struct { ULONG Magic; V3D42_DEVICE *Device; BOOLEAN Virtual; UINT Node; } V3D42_CONTEXT;
typedef struct { V3D42_ADAPTER *Adapter; UINT Segment, Bytes, Width, Height, Pitch; } V3D42_ALLOCATION;
typedef struct { V3D42_DEVICE *Device; V3D42_ALLOCATION *Allocation; } V3D42_OPEN;
typedef struct
{
    HANDLE hDeviceSpecificAllocation;
    ULONGLONG AllocationVirtualAddress;
    PHYSICAL_ADDRESS PhysicalAddress;
    WORD SegmentId, PhysicalAdapterIndex;
} DXGK_PRESENTALLOCATIONINFO;
typedef struct
{
    HANDLE hDeviceSpecificAllocation;
    UINT WriteOperation;
    WORD SegmentId;
    PHYSICAL_ADDRESS PhysicalAddress;
} DXGK_ALLOCATIONLIST;
typedef struct
{
    void *pDmaBuffer;
    UINT DmaSize;
    void *pDmaBufferPrivateData;
    UINT DmaBufferPrivateDataSize;
    union { DXGK_ALLOCATIONLIST *pAllocationList; DXGK_PRESENTALLOCATIONINFO *pAllocationInfo; };
    union { struct { UINT Blt:1, ColorFill:1, Flip:1; }; UINT Value; } Flags;
    RECT SrcRect, DstRect;
    UINT SubRectCnt;
    const RECT *pDstSubRects;
    UINT MultipassOffset;
} DXGKARG_PRESENT;
typedef struct
{
    union { HANDLE hDevice; HANDLE hContext; };
    void *pDmaBufferPrivateData;
    const DXGK_ALLOCATIONLIST *pAllocationList;
    UINT AllocationListSize;
} DXGKARG_PATCH;
typedef enum { DXGK_OPERATION_MAP_APERTURE_SEGMENT = 5, DXGK_OPERATION_UNMAP_APERTURE_SEGMENT = 6 } DXGK_BUILDPAGINGBUFFER_OPERATION;
typedef struct { void *Va; ULONG ByteCount; PFN_NUMBER Pfn[1024]; } MDL, *PMDL;
#define MmGetMdlVirtualAddress(m) ((m)->Va)
#define MmGetMdlByteCount(m) ((m)->ByteCount)
#define MmGetMdlPfnArray(m) ((m)->Pfn)
#define ADDRESS_AND_SIZE_TO_SPAN_PAGES(va, size) \
    ((((uintptr_t)(va) & (PAGE_SIZE - 1)) + (size) + PAGE_SIZE - 1) >> PAGE_SHIFT)
typedef struct
{
    DXGK_BUILDPAGINGBUFFER_OPERATION Operation;
    struct { HANDLE hDevice, hAllocation; UINT SegmentId; SIZE_T OffsetInPages, NumberOfPages; MDL *pMdl; UINT Flags; ULONG MdlOffset; } MapApertureSegment;
    struct { HANDLE hDevice, hAllocation; UINT SegmentId; SIZE_T OffsetInPages, NumberOfPages; PHYSICAL_ADDRESS DummyPage; } UnmapApertureSegment;
} DXGKARG_BUILDPAGINGBUFFER;
""" + defines + "\n" + types + r"""
typedef struct { HANDLE Device; V3D42_COPY Copy; } V3D42_PACKET;

static unsigned runs;
static uint32_t window[64], store_stride, store_address;
static CT1_RESULT V3d42RunQueues(const CT1_IO *Io, uint32_t Pfn, const void *Bin, uint32_t Start, uint32_t End)
{
    V3D42_ADAPTER *A = Io->Context;
    const UCHAR *Cl = A->CopyList.Cpu;
    (void)Bin;
    assert(Pfn == (uint32_t)(A->Private.Bus.QuadPart >> PAGE_SHIFT) && Start == V3D42_COPY_LIST_VA && End > Start);
    memcpy(window, (uint32_t *)A->Private.Cpu + (V3D42_COPY_DST_VA >> PAGE_SHIFT), sizeof(window));
    for (uint32_t At = 0; At < End - Start; ++At)
        if (Cl[At] == 29 && Cl[At + 2] == 0xb0)
        {
            store_stride = (uint32_t)(Cl[At + 4] >> 4) | ((uint32_t)Cl[At + 5] << 4) | ((uint32_t)Cl[At + 6] << 12);
            memcpy(&store_address, Cl + At + 9, sizeof(store_address));
            break;
        }
    ++runs;
    return Ct1Complete;
}
static void Barrier(void) {}
"""

cases = r"""
static uint32_t private_table[V3D42_PT_ENTRIES], process_table[V3D42_PT_ENTRIES];
static UCHAR copy_list[32768];
static V3D42_ADAPTER a;
static V3D42_PROCESS process = {&a, process_table};
static V3D42_DEVICE device = {0, &a, &process};
static V3D42_CONTEXT context = {V3D42_CONTEXT_MAGIC, &device, TRUE};
static V3D42_ALLOCATION primary = {&a, V3d42GpuSegment, 1024 * 768 * 4, 1024, 768, 4096};
static V3D42_ALLOCATION staging = {&a, V3d42ApertureSegment, 1024 * 768 * 4, 1024, 768, 4096};
static V3D42_OPEN source = {&device, &primary}, target = {&device, &staging};
static DXGK_PRESENTALLOCATIONINFO info[3];
static UINT dma[4];
static V3D42_VIRTUAL_PRESENT packet;
static RECT sub;

static NTSTATUS Present(int blt, RECT rect)
{
    DXGKARG_PRESENT p = {0};
    memset(&packet, 0, sizeof(packet));
    sub = rect;
    p.pDmaBuffer = dma; p.DmaSize = sizeof(dma);
    p.pDmaBufferPrivateData = &packet; p.DmaBufferPrivateDataSize = sizeof(packet);
    p.pAllocationInfo = info;
    p.Flags.Blt = blt; p.Flags.Flip = !blt;
    p.SrcRect = p.DstRect = rect;
    p.SubRectCnt = 1; p.pDstSubRects = &sub;
    return V3dPresent(&context, &p);
}

static void Reset(void)
{
    memset(info, 0, sizeof(info));
    info[DXGK_PRESENT_SOURCE_INDEX].hDeviceSpecificAllocation = &source;
    info[DXGK_PRESENT_SOURCE_INDEX].SegmentId = V3d42GpuSegment;
    info[DXGK_PRESENT_SOURCE_INDEX].PhysicalAddress.QuadPart = 0x100000;
    info[DXGK_PRESENT_DESTINATION_INDEX].hDeviceSpecificAllocation = &target;
    info[DXGK_PRESENT_DESTINATION_INDEX].SegmentId = V3d42ApertureSegment;
    info[DXGK_PRESENT_DESTINATION_INDEX].AllocationVirtualAddress = 0x400000;
    staging.Pitch = 4096;
}

static CT1_RESULT Run(void)
{
    V3D42_PACKET job = {&device, packet.Copy};
    CT1_IO io = {&a, Barrier};
    runs = 0;
    memset(window, 0xee, sizeof(window));
    return V3dRunCopy(&a, &io, &job);
}

static uint32_t aperture_table[V3D42_APERTURE_PAGES];
static MDL mdl;
static V3D42_DEVICE cdd = {V3D42_DEVICE_MAGIC, &a, NULL};
static V3D42_CONTEXT cdd_context = {V3D42_CONTEXT_MAGIC, &cdd, FALSE, RPI5VC4_NODE_3D};
static V3D42_ALLOCATION shared = {&a, V3d42ScanoutSegment, 1024 * 768 * 4, 1024, 768, 4096};
static V3D42_ALLOCATION gpu_primary = {&a, V3d42GpuSegment, 1024 * 768 * 4, 1024, 768, 4096};
static V3D42_ALLOCATION capture = {&a, V3d42ApertureSegment, 64 * 4096, 1024, 64, 4096};
static V3D42_OPEN shared_open = {&cdd, &shared}, gpu_open = {&cdd, &gpu_primary}, capture_open = {&cdd, &capture};
static DXGK_ALLOCATIONLIST list[3];
static V3D42_PACKET physical;

static NTSTATUS Aperture(int map, SIZE_T first, SIZE_T count, ULONG offset, LONGLONG dummy)
{
    DXGKARG_BUILDPAGINGBUFFER b;
    memset(&b, 0, sizeof(b));
    b.Operation = map ? DXGK_OPERATION_MAP_APERTURE_SEGMENT : DXGK_OPERATION_UNMAP_APERTURE_SEGMENT;
    b.MapApertureSegment.SegmentId = b.UnmapApertureSegment.SegmentId = V3d42ApertureSegment;
    b.MapApertureSegment.OffsetInPages = b.UnmapApertureSegment.OffsetInPages = first;
    b.MapApertureSegment.NumberOfPages = b.UnmapApertureSegment.NumberOfPages = count;
    b.MapApertureSegment.pMdl = &mdl;
    b.MapApertureSegment.MdlOffset = offset;
    b.UnmapApertureSegment.DummyPage.QuadPart = dummy;
    return V3dMapAperture(&a, &b);
}

static NTSTATUS PresentPhysical(int blt, RECT rect)
{
    DXGKARG_PRESENT p = {0};
    memset(&physical, 0xcc, sizeof(physical));
    memset(dma, 0, sizeof(dma));
    sub = rect;
    p.pDmaBuffer = dma; p.DmaSize = sizeof(dma);
    p.pDmaBufferPrivateData = &physical; p.DmaBufferPrivateDataSize = sizeof(physical);
    p.pAllocationList = list;
    p.Flags.Blt = blt; p.Flags.Flip = !blt;
    p.SrcRect = p.DstRect = rect;
    p.SubRectCnt = 1; p.pDstSubRects = &sub;
    NTSTATUS Status = V3dPresent(&cdd_context, &p);
    assert(Status || (p.pDmaBuffer == (PUCHAR)dma + sizeof(UINT) &&
                      p.pDmaBufferPrivateData == (PUCHAR)&physical + sizeof(physical)));
    return Status;
}

static NTSTATUS Patch(V3D42_COPY *Copy, UINT count)
{
    DXGKARG_PATCH p = {{&cdd_context}, &physical, list, count};
    V3D42_DEVICE *Device = V3dPhysicalDevice(p.hContext);
    assert(Device == &cdd);
    memset(Copy, 0xcc, sizeof(*Copy));
    return V3dPatchCopy(&a, &p, Device, Copy);
}

static void ResetList(void)
{
    memset(list, 0, sizeof(list));
    list[DXGK_PRESENT_SOURCE_INDEX].hDeviceSpecificAllocation = &shared_open;
    list[DXGK_PRESENT_SOURCE_INDEX].SegmentId = V3d42ScanoutSegment;
    list[DXGK_PRESENT_SOURCE_INDEX].PhysicalAddress = a.Display.Scanout.Mode.PhysicAddress;
    list[DXGK_PRESENT_DESTINATION_INDEX].hDeviceSpecificAllocation = &capture_open;
    list[DXGK_PRESENT_DESTINATION_INDEX].SegmentId = V3d42ApertureSegment;
    list[DXGK_PRESENT_DESTINATION_INDEX].PhysicalAddress.QuadPart = 0x200000;
    list[DXGK_PRESENT_DESTINATION_INDEX].WriteOperation = 1;
}

static void Physical(void)
{
    V3D42_COPY copy;
    V3D42_CONTEXT tfu = {V3D42_CONTEXT_MAGIC, &cdd, FALSE, RPI5VC4_NODE_TFU};
    assert(V3dPhysicalDevice(&cdd_context) == &cdd);
    assert(!V3dPhysicalDevice(&cdd) && !V3dPhysicalDevice(&context) && !V3dPhysicalDevice(&tfu) && !V3dPhysicalDevice(NULL));
    a.ApertureTable = aperture_table;
    a.Display.Scanout.Bytes = 1024 * 768 * 4;

    mdl.Va = (void *)(uintptr_t)0x10000; mdl.ByteCount = 4 * 4096;
    mdl.Pfn[0] = 0x100; mdl.Pfn[1] = 0x205; mdl.Pfn[2] = 0x300; mdl.Pfn[3] = 0x401;
    lock_taken = 0;
    assert(Aperture(1, 10, 3, 1, 0) == STATUS_SUCCESS && lock_taken == 1 && !locks);
    assert(!aperture_table[9] && !aperture_table[13]);
    assert(aperture_table[10] == (V3D_PTE_VALID | V3D_PTE_WRITEABLE | 0x205));
    assert(aperture_table[11] == (V3D_PTE_VALID | V3D_PTE_WRITEABLE | 0x300));
    assert(aperture_table[12] == (V3D_PTE_VALID | V3D_PTE_WRITEABLE | 0x401));
    assert(Aperture(1, 20, 3, 2, 0) == STATUS_INVALID_PARAMETER && !aperture_table[20]);
    assert(Aperture(1, 20, 0, 0, 0) == STATUS_INVALID_PARAMETER);
    assert(Aperture(1, V3D42_APERTURE_PAGES - 1, 2, 0, 0) == STATUS_INVALID_PARAMETER);
    assert(Aperture(1, V3D42_APERTURE_PAGES, 1, 0, 0) == STATUS_INVALID_PARAMETER);
    mdl.Pfn[3] = (PFN_NUMBER)V3D_PTE_PAGE_NUMBER_MASK + 1;
    assert(Aperture(1, 20, 4, 0, 0) == STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE && !aperture_table[20]);
    {
        DXGKARG_BUILDPAGINGBUFFER b;
        memset(&b, 0, sizeof(b));
        b.Operation = DXGK_OPERATION_MAP_APERTURE_SEGMENT;
        b.MapApertureSegment.SegmentId = V3d42GpuSegment;
        b.MapApertureSegment.NumberOfPages = 1;
        b.MapApertureSegment.pMdl = &mdl;
        assert(V3dMapAperture(&a, &b) == STATUS_INVALID_PARAMETER);
        b.MapApertureSegment.SegmentId = V3d42ApertureSegment;
        b.MapApertureSegment.pMdl = NULL;
        assert(V3dMapAperture(&a, &b) == STATUS_INVALID_PARAMETER);
    }
    assert(Aperture(0, 10, 2, 0, 0x5000) == STATUS_SUCCESS);
    assert(aperture_table[10] == (V3D_PTE_VALID | 5) && aperture_table[11] == (V3D_PTE_VALID | 5));
    assert(aperture_table[12] == (V3D_PTE_VALID | V3D_PTE_WRITEABLE | 0x401));
    assert(Aperture(0, 12, 1, 0, 0) == STATUS_SUCCESS && !aperture_table[12]);
    assert(Aperture(0, 12, 1, 0, 0x5010) == STATUS_INVALID_PARAMETER);

    for (uint32_t page = 0; page < 64; ++page) mdl.Pfn[page] = 0x80000 + 7 * page;
    mdl.ByteCount = 64 * 4096;
    assert(Aperture(1, 0x200, 64, 0, 0) == STATUS_SUCCESS);

    ResetList();
    RECT rect = {0, 10, 100, 20};
    assert(PresentPhysical(1, rect) == STATUS_SUCCESS && dma[0] == V3D42_COPY_MAGIC);
    assert(physical.Copy.Magic == V3D42_COPY_MAGIC && physical.Copy.DstSpace == V3d42CopyToAperture);
    assert(physical.Copy.Src == 10 * 4096 && physical.Copy.Dst == 10 * 4096);
    assert(physical.Copy.SrcPitch == 4096 && physical.Copy.DstPitch == 4096);
    assert(physical.Copy.Width == 100 && physical.Copy.Height == 10);
    assert(Patch(&copy, 3) == STATUS_SUCCESS);
    assert(copy.Src == 0x3e7f6000 + 10 * 4096 && copy.Dst == 0x200000 + 10 * 4096);
    assert(copy.DstSpace == V3d42CopyToAperture && copy.Width == 100 && copy.Height == 10);

    {
        V3D42_PACKET job = {&cdd, copy};
        CT1_IO io = {&a, Barrier};
        runs = 0; lock_taken = 0;
        memset(window, 0xee, sizeof(window));
        assert(V3dRunCopy(&a, &io, &job) == Ct1Complete && runs == 1 && lock_taken == 1);
        assert(store_stride == 4096 && store_address == V3D42_COPY_DST_VA);
        for (uint32_t page = 0; page < 10; ++page)
            assert(window[page] == (V3D_PTE_VALID | V3D_PTE_WRITEABLE | (0x80000 + 7 * (10 + page))));
        for (uint32_t page = 0; page < 64; ++page)
            assert(!private_table[(V3D42_COPY_DST_VA >> PAGE_SHIFT) + page]);
        assert(Aperture(0, 0x200 + 15, 1, 0, 0x5000) == STATUS_SUCCESS);
        runs = 0;
        assert(V3dRunCopy(&a, &io, &job) == Ct1Rejected && !runs);
        for (uint32_t page = 0; page < 64; ++page)
            assert(!private_table[(V3D42_COPY_DST_VA >> PAGE_SHIFT) + page]);
        assert(Aperture(1, 0x200, 64, 0, 0) == STATUS_SUCCESS);
        job.Copy.Dst = (ULONGLONG)V3D42_APERTURE_PAGES << PAGE_SHIFT;
        assert(V3dRunCopy(&a, &io, &job) == Ct1Rejected && !runs);
    }

    rect = (RECT){167, 10, 263, 20};
    assert(PresentPhysical(1, rect) == STATUS_SUCCESS);
    assert(physical.Copy.Src == 10 * 4096 + 167 * 4 && physical.Copy.Dst == 10 * 4096 + 167 * 4);
    assert(physical.Copy.Width == 96 && physical.Copy.Height == 10);
    assert(Patch(&copy, 3) == STATUS_SUCCESS);
    assert(copy.Src == 0x3e7f6000 + 10 * 4096 + 167 * 4 && copy.Dst == 0x200000 + 10 * 4096 + 167 * 4);
    {
        V3D42_PACKET job = {&cdd, copy};
        CT1_IO io = {&a, Barrier};
        runs = 0;
        assert(V3dRunCopy(&a, &io, &job) == Ct1Complete && runs == 1);
        assert(store_stride == 4096 && store_address == V3D42_COPY_DST_VA + 167 * 4);
        assert(window[0] == (V3D_PTE_VALID | V3D_PTE_WRITEABLE | (0x80000 + 7 * 10)) && !window[10]);
    }
    rect = (RECT){1000, 54, 1024, 64};
    assert(PresentPhysical(1, rect) == STATUS_SUCCESS);
    assert(Patch(&copy, 3) == STATUS_SUCCESS && copy.Dst == 0x200000 + 54 * 4096 + 1000 * 4);
    {
        V3D42_PACKET job = {&cdd, copy};
        CT1_IO io = {&a, Barrier};
        runs = 0;
        assert(V3dRunCopy(&a, &io, &job) == Ct1Complete && runs == 1);
        assert(window[9] == (V3D_PTE_VALID | V3D_PTE_WRITEABLE | (0x80000 + 7 * 63)) && !window[10]);
    }
    physical.Copy.Width = 25;
    assert(Patch(&copy, 3) == STATUS_INVALID_PARAMETER);
    rect = (RECT){0, 10, 100, 20};
    assert(PresentPhysical(1, rect) == STATUS_SUCCESS);

    list[DXGK_PRESENT_SOURCE_INDEX].hDeviceSpecificAllocation = &gpu_open;
    list[DXGK_PRESENT_SOURCE_INDEX].SegmentId = V3d42GpuSegment;
    list[DXGK_PRESENT_SOURCE_INDEX].PhysicalAddress.QuadPart = 0x100000;
    assert(PresentPhysical(1, rect) == STATUS_SUCCESS);
    assert(Patch(&copy, 3) == STATUS_SUCCESS && copy.Src == 0x30100000 + 10 * 4096);
    list[DXGK_PRESENT_SOURCE_INDEX].PhysicalAddress.QuadPart = (64u << 20) - 4096;
    assert(Patch(&copy, 3) == STATUS_INVALID_PARAMETER);
    ResetList();
    list[DXGK_PRESENT_SOURCE_INDEX].PhysicalAddress.QuadPart += 4096;
    assert(Patch(&copy, 3) == STATUS_INVALID_PARAMETER);
    ResetList();
    list[DXGK_PRESENT_SOURCE_INDEX].SegmentId = V3d42GpuSegment;
    assert(Patch(&copy, 3) == STATUS_INVALID_PARAMETER);
    ResetList();
    list[DXGK_PRESENT_DESTINATION_INDEX].PhysicalAddress.QuadPart += 16;
    assert(Patch(&copy, 3) == STATUS_INVALID_PARAMETER);
    ResetList();
    list[DXGK_PRESENT_DESTINATION_INDEX].PhysicalAddress.QuadPart = (LONGLONG)V3D42_APERTURE_BYTES - 4096;
    assert(Patch(&copy, 3) == STATUS_INVALID_PARAMETER);
    ResetList();
    list[DXGK_PRESENT_DESTINATION_INDEX].WriteOperation = 0;
    assert(Patch(&copy, 3) == STATUS_INVALID_PARAMETER);
    ResetList();
    assert(Patch(&copy, 2) == STATUS_INVALID_PARAMETER);
    capture_open.Device = &device;
    assert(Patch(&copy, 3) == STATUS_INVALID_PARAMETER);
    capture_open.Device = &cdd;
    physical.Copy.Height = 65;
    assert(Patch(&copy, 3) == STATUS_INVALID_PARAMETER);
    physical.Copy.Height = 10;
    physical.Copy.DstSpace = V3d42CopyToProcess;
    assert(Patch(&copy, 3) == STATUS_INVALID_PARAMETER);
    physical.Copy.DstSpace = V3d42CopyToAperture;
    a.ApertureTable = NULL;
    assert(Patch(&copy, 3) == STATUS_INVALID_PARAMETER);
    a.ApertureTable = aperture_table;
    assert(Patch(&copy, 3) == STATUS_SUCCESS);

    assert(PresentPhysical(0, rect) == STATUS_NOT_SUPPORTED);
    assert(PresentPhysical(1, (RECT){0, 60, 100, 65}) == STATUS_NOT_SUPPORTED);
    assert(PresentPhysical(1, (RECT){100, 10, 100, 20}) == STATUS_NOT_SUPPORTED);
    assert(PresentPhysical(1, (RECT){-1, 10, 100, 20}) == STATUS_NOT_SUPPORTED);
    list[DXGK_PRESENT_DESTINATION_INDEX].hDeviceSpecificAllocation = &gpu_open;
    assert(PresentPhysical(1, rect) == STATUS_NOT_SUPPORTED);
    ResetList();
    list[DXGK_PRESENT_SOURCE_INDEX].hDeviceSpecificAllocation = &capture_open;
    assert(PresentPhysical(1, rect) == STATUS_NOT_SUPPORTED);
    ResetList();
    list[DXGK_PRESENT_SOURCE_INDEX].hDeviceSpecificAllocation = &source;
    assert(PresentPhysical(1, rect) == STATUS_NOT_SUPPORTED);
    ResetList();
    a.ApertureTable = NULL;
    assert(PresentPhysical(1, rect) == STATUS_DEVICE_NOT_READY);
    a.ApertureTable = aperture_table;
}

int main(void)
{
    a.Segment.Bus.QuadPart = 0x30000000; a.Segment.Bytes = 64u << 20;
    a.Private.Cpu = private_table; a.Private.Bus.QuadPart = 0x2000000;
    a.CopyList.Cpu = copy_list; a.CopyList.Bytes = sizeof(copy_list);
    a.Display.Scanout.Mode = (DXGK_DISPLAY_INFORMATION){1024, 768, 4096, {.QuadPart = 0x3e7f6000}};
    a.HasDisplay = TRUE;
    a.Draining = TRUE;

    Reset();
    assert(Present(0, (RECT){0}) == STATUS_SUCCESS && dma[0] == V3D42_COPY_MAGIC);
    assert(packet.Device == &device && packet.Copy.Magic == V3D42_COPY_MAGIC && !packet.Copy.Dst &&
           packet.Copy.DstSpace == V3d42CopyToScanout);
    assert(packet.Copy.Src == 0x30100000 && packet.Copy.SrcPitch == 4096 && packet.Copy.Width == 1024 && packet.Copy.Height == 768);
    assert(Run() == Ct1Complete && runs == 1 && store_stride == 4096 && store_address == V3D42_COPY_DST_VA);
    assert(window[0] == ((3u << 28) | 0x3e7f6) && window[1] == ((3u << 28) | 0x3e7f7));
    assert(!private_table[V3D42_COPY_DST_VA >> PAGE_SHIFT] && !private_table[V3D42_COPY_SRC_VA >> PAGE_SHIFT]);

    RECT rect = {0, 10, 100, 20};
    assert(Present(1, rect) == STATUS_SUCCESS);
    assert(packet.Copy.Src == 0x30100000 + 10 * 4096 && packet.Copy.SrcPitch == 4096);
    assert(packet.Copy.Width == 100 && packet.Copy.Height == 10);
    assert(packet.Copy.Dst == 0x400000 + 10 * 4096 && packet.Copy.DstPitch == 4096 &&
           packet.Copy.DstSpace == V3d42CopyToProcess);
    for (uint32_t page = 0; page < 64; ++page)
        process_table[(0x400000 >> PAGE_SHIFT) + page] = V3D_PTE_VALID | V3D_PTE_WRITEABLE | (0x70000 + 3 * page);
    assert(Run() == Ct1Complete && runs == 1 && store_stride == 4096 && store_address == V3D42_COPY_DST_VA);
    for (uint32_t page = 0; page < 10; ++page)
        assert(window[page] == process_table[(0x40a000 >> PAGE_SHIFT) + page]);
    assert(window[10] == 0xeeeeeeeeu || !window[10]);
    for (uint32_t page = 0; page < 64; ++page)
        assert(!private_table[(V3D42_COPY_DST_VA >> PAGE_SHIFT) + page]);

    staging.Pitch = 4160;
    rect = (RECT){0, 3, 64, 5};
    assert(Present(1, rect) == STATUS_SUCCESS && packet.Copy.Dst == 0x400000 + 3 * 4160 && packet.Copy.DstPitch == 4160);
    assert(Run() == Ct1Complete && store_stride == 4160 && store_address == V3D42_COPY_DST_VA + ((3 * 4160) & 4095));
    process_table[(0x400000 + 3 * 4160) >> PAGE_SHIFT] &= ~V3D_PTE_WRITEABLE;
    assert(Run() == Ct1Rejected && !runs);
    process_table[(0x400000 + 3 * 4160) >> PAGE_SHIFT] |= V3D_PTE_WRITEABLE;
    process_table[((0x400000 + 3 * 4160) >> PAGE_SHIFT) + 1] = 0;
    assert(Run() == Ct1Rejected && !runs);
    Reset();

    assert(Present(1, (RECT){5, 2, 100, 10}) == STATUS_SUCCESS && packet.Copy.Width == 95);
    assert(packet.Copy.Src == 0x30100000 + 2 * 4096 + 5 * 4 && packet.Copy.Dst == 0x400000 + 2 * 4096 + 5 * 4);
    assert(Present(1, (RECT){100, 0, 100, 10}) == STATUS_NOT_SUPPORTED);
    assert(Present(1, (RECT){0, 0, 1025, 10}) == STATUS_NOT_SUPPORTED);
    assert(Present(1, (RECT){0, 760, 100, 769}) == STATUS_NOT_SUPPORTED);
    assert(Present(1, (RECT){0, 10, 100, 10}) == STATUS_NOT_SUPPORTED);
    assert(Present(1, (RECT){0, -1, 100, 10}) == STATUS_NOT_SUPPORTED);
    staging.Pitch = 4100;
    assert(Present(1, rect) == STATUS_NOT_SUPPORTED);
    Reset();
    info[DXGK_PRESENT_DESTINATION_INDEX].AllocationVirtualAddress = 0x400010;
    assert(Present(1, rect) == STATUS_NOT_SUPPORTED);
    Reset();
    info[DXGK_PRESENT_DESTINATION_INDEX].SegmentId = V3d42GpuSegment;
    assert(Present(1, rect) == STATUS_NOT_SUPPORTED);
    Reset();
    info[DXGK_PRESENT_DESTINATION_INDEX].hDeviceSpecificAllocation = NULL;
    assert(Present(1, rect) == STATUS_NOT_SUPPORTED);
    Reset();
    {
        DXGKARG_PRESENT p = {0};
        RECT other = {0, 0, 50, 10};
        p.pDmaBuffer = dma; p.DmaSize = sizeof(dma);
        p.pDmaBufferPrivateData = &packet; p.DmaBufferPrivateDataSize = sizeof(packet);
        p.pAllocationInfo = info;
        p.Flags.Blt = 1;
        p.SrcRect = rect; p.DstRect = rect; p.SubRectCnt = 1; p.pDstSubRects = &other;
        assert(V3dPresent(&context, &p) == STATUS_NOT_SUPPORTED);
        p.pDstSubRects = &rect; p.SrcRect = other;
        assert(V3dPresent(&context, &p) == STATUS_NOT_SUPPORTED);
        p.SrcRect = rect; p.SubRectCnt = 2;
        assert(V3dPresent(&context, &p) == STATUS_NOT_SUPPORTED);
        p.SubRectCnt = 1; p.Flags.Flip = 1;
        assert(V3dPresent(&context, &p) == STATUS_NOT_SUPPORTED);
    }
    Physical();
    return 0;
}
"""

with tempfile.TemporaryDirectory(dir=Path.cwd()) as temp:
    exe = Path(temp) / "present-test"
    subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                    "-Wno-unused-function", "-Wno-multichar", "-Wno-missing-field-initializers", "-Wno-sign-compare", "-fsanitize=address,undefined",
                    "-fno-sanitize-recover=all", "-g", "-x", "c", "-", "-o", str(exe)],
                   input=fixture + patch + aperture + present + cases, text=True, check=True)
    subprocess.run([str(exe)], check=True)
print("v3d42 present: pass")
