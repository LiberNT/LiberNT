# PROJECT:     LiberNT graphics host tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Exercise the miniport's device and context callbacks without a GPU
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
callbacks = source[source.index("typedef struct", source.index("} V3D42_ADAPTER;")):
                   source.index("static KSTART_ROUTINE V3dDrainThread;")]
display = callbacks[callbacks.index("#define PI4_DISPLAY_OF"):callbacks.index('#include "wddm_display.h"\n') + len('#include "wddm_display.h"\n')]
callbacks = callbacks.replace(display, r'''
enum { V3d42GpuSegment = 1, V3d42ScanoutSegment = 2, V3d42CpuSegment = 3, V3d42ApertureSegment = 4 };
static int has_display;
static int V3dHasDisplay(void *a) { (void)a; return has_display; }
static unsigned standard_calls, drop_calls;
static NTSTATUS V3dCreateStandard(void *a, void *info, const V3D42_STD_ALLOCATION *d, void *allocation)
{ (void)a; (void)info; (void)d; (void)allocation; ++standard_calls; return STATUS_INVALID_PARAMETER; }
static void V3dDropDisplay(void *a) { (void)a; assert(sequence == 3); ++drop_calls; }
static unsigned vsync_stops;
static void V3dVsyncStop(void *a) { (void)a; assert(sequence == 0); ++vsync_stops; }
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
''')
escape = source[source.index("static NTSTATUS APIENTRY\nV3dEscape("):
                source.index("static NTSTATUS APIENTRY\nV3dQuery(")]
stop = source[source.index("static VOID\nV3dQuiesce("):
              source.index("static NTSTATUS APIENTRY\nV3dRemove(")]
magics = "".join(line + "\n" for line in source.splitlines()
                 if line.startswith(("#define V3D42_DEVICE_MAGIC", "#define V3D42_CONTEXT_MAGIC",
                                     "#define V3D42_NODE_COUNT", "#define V3D42_OVERFLOW_")))
fixture = r"""
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG;
#define _WINDEF_
#include <libernt/rpi5vc4_umd.h>
typedef void *PVOID, *HANDLE;
typedef unsigned UINT;
#include <libernt/rpi4v3d_umd.h>
typedef int KIRQL;
#define KeAcquireSpinLock(lock,old) do { *(old)=0; assert(!*(lock)); ++*(lock); } while (0)
#define KeReleaseSpinLock(lock,old) do { assert(!(old) && *(lock)==1); --*(lock); } while (0)
typedef struct LIST_ENTRY { struct LIST_ENTRY *Flink, *Blink; } LIST_ENTRY;
typedef int BOOLEAN, LONG, NTSTATUS;
typedef struct { unsigned hObject, Type; } DXGKARGCB_GETHANDLEDATA;
typedef struct { unsigned Bytes; void *Cpu; struct { long long QuadPart; } Bus; } V3D42_SEGMENT;
typedef struct { HANDLE hDxgkProcess; uint64_t SizeInBytes; unsigned Alignment; uint64_t StartVirtualAddress, BaseAddress;
                 unsigned Flags; } DXGKARGCB_RESERVEGPUVIRTUALADDRESSRANGE;
typedef struct { BOOLEAN Started; void *Pdo; struct { void *(*DxgkCbGetHandleData)(const DXGKARGCB_GETHANDLEDATA *);
                 NTSTATUS (*DxgkCbReserveGpuVirtualAddressRange)(void *, DXGKARGCB_RESERVEGPUVIRTUALADDRESSRANGE *);
                 void *DeviceHandle; } Interface;
                 struct { ULONG HubIdent[4], CoreIdent[3]; } Hardware;
                 int Access, Online, Lifecycle, Quarantined, PhaseDpc; V3D42_SEGMENT Private, CopyList, Segment;
                 void *ApertureTable;
                 V3D42_SEGMENT OverflowMemory; struct { uint32_t Va, ChunkBytes, Chunks, Used; } Overflow; } V3D42_ADAPTER;
static unsigned detach_calls;
static unsigned reserve_calls;
static int reserve_mode;
static NTSTATUS V3dDetachNative(V3D42_ADAPTER *a, HANDLE process) { (void)a; (void)process; ++detach_calls; return 0; }
typedef struct { void *pPrivateDriverData; unsigned PrivateDriverDataSize; } DXGKARG_ESCAPE;
static int V3dEnter(V3D42_ADAPTER *a) { if (!a->Started) return 0; ++a->Access; return 1; }
#define ExReleaseRundownProtection(p) (--*(p))
#define FIELD_OFFSET offsetof
#define STATUS_BUFFER_TOO_SMALL -6
typedef union { unsigned Value; struct { unsigned SystemDevice:1, GdiDevice:1; }; struct {unsigned Create:1;}; struct {unsigned DestroyResource:1;}; } FLAGS;
typedef unsigned UINT;
typedef struct { int32_t left, top, right, bottom; } RECT;
#define C_ASSERT(expr) _Static_assert((expr), #expr)
#include <libernt/v3d_dma.h>
#include <libernt/rpi4v3d_umd.h>
typedef long long LONGLONG;
typedef union { unsigned Value; struct { unsigned CpuVisible:1, AccessedPhysically:1, Cached:1; }; } AFL;
typedef struct { unsigned Size, Alignment, SupportedReadSegmentSet, SupportedWriteSegmentSet, PrivateDriverDataSize;
                 union { unsigned Value, SegmentId0; } PreferredSegment; AFL FlagsWddm2; HANDLE hAllocation; void *pPrivateDriverData; } DXGK_ALLOCATIONINFO;
typedef struct { unsigned NumAllocations, PrivateDriverDataSize; FLAGS Flags; HANDLE hResource; DXGK_ALLOCATIONINFO *pAllocationInfo;
                 void *pPrivateDriverData; } DXGKARG_CREATEALLOCATION;
typedef struct { unsigned NumAllocations; HANDLE *phAllocation, hResource; FLAGS Flags; } DXGKARG_DESTROYALLOCATION;
typedef struct { unsigned hAllocation, PrivateDriverDataSize; HANDLE hDeviceSpecificAllocation; } OINFO;
typedef struct { unsigned NumAllocations, PrivateDriverSize, SubresourceIndex, SubresourceOffset, Pitch; FLAGS Flags; OINFO *pOpenAllocation; } DXGKARG_OPENALLOCATION;
typedef struct { unsigned NumAllocations; HANDLE *phAllocation; } DXGKARG_CLOSEALLOCATION;
#define CONST const
#define DXGK_HANDLE_ALLOCATION 1
typedef struct { unsigned DmaBufferSize, DmaBufferSegmentSet, DmaBufferPrivateDataSize; } INFO, DXGK_DEVICEINFO;
#include "cl_wire.h"
typedef struct { uint32_t Count, End; int Submitted; } CT1_BIN;
typedef union { unsigned Value; struct { unsigned SystemContext:1, GdiContext:1, VirtualAddressing:1; }; } DXGK_CREATECONTEXTFLAGS;
typedef struct { HANDLE hDxgkProcess, hKmdProcess; } DXGKARG_CREATEPROCESS;
typedef struct { HANDLE hDevice; union { FLAGS Flags; DXGK_DEVICEINFO *pInfo; }; HANDLE hKmdProcess; } DXGKARG_CREATEDEVICE;
typedef struct { HANDLE hContext; unsigned NodeOrdinal, EngineAffinity, PrivateDriverDataSize;
                 DXGK_CREATECONTEXTFLAGS Flags; INFO ContextInfo; } DXGKARG_CREATECONTEXT;
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define KeMemoryBarrier() ((void)0)
#define MAXULONG 0xffffffffu
#define STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE -8
#define STATUS_GRAPHICS_NO_VIDEO_MEMORY -9
#define APIENTRY
#define NT_ASSERT assert
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER -1
#define STATUS_DEVICE_BUSY -2
#define STATUS_INSUFFICIENT_RESOURCES -3
#define STATUS_DEVICE_NOT_READY -4
#define STATUS_NOT_SUPPORTED -5
#define PAGE_SIZE 4096
#define V3D42_SEGMENT_BYTES (4u * 1024u * 1024u)
#define RtlCopyMemory(p,s,n) memcpy(p,s,n)
#define _SEH2_TRY if (1)
#define _SEH2_EXCEPT(x) else
#define _SEH2_GetExceptionCode() STATUS_INVALID_PARAMETER
#define _SEH2_END
#define RtlZeroMemory(p,n) memset(p,0,n)
#define InterlockedIncrement(p) (++*(p))
#define InterlockedDecrement(p) (--*(p))
#define InterlockedCompareExchange(p,n,c) (*(p))
static int fail_alloc, fail_table, fail_scratch, fail_native;
static unsigned live_allocations;
enum { Ct1TableBytes = 1u << 22 };
static void *allocate_pool(size_t bytes);
static NTSTATUS V3d42CreateSegment(V3D42_SEGMENT *segment, void *pdo, unsigned bytes) {
    (void)pdo; assert(!segment->Bytes && (bytes == PAGE_SIZE || bytes == Ct1TableBytes));
    if (bytes == PAGE_SIZE ? fail_scratch : fail_native) return STATUS_INSUFFICIENT_RESOURCES;
    if (bytes == Ct1TableBytes) { segment->Cpu = allocate_pool(bytes); assert(segment->Cpu); }
    segment->Bytes = bytes; return STATUS_SUCCESS;
}
static void *allocate_pool(size_t bytes) {
    if (fail_alloc || (fail_table && bytes == Ct1TableBytes)) return NULL;
    void *result = malloc(bytes); assert(result); ++live_allocations;
    return memset(result, 0x5a, bytes);
}
#define ExAllocatePoolWithTag(pool,sz,tag) allocate_pool(sz)
#define ExFreePoolWithTag(p,tag) do { assert(live_allocations); --live_allocations; free(p); } while (0)
#define VOID void
#define FALSE 0
#define TRUE 1
#define PAGE_SHIFT 12
static unsigned prints;
#define DbgPrint(...) (++prints)
#define PASSIVE_LEVEL 0
#define KeGetCurrentIrql() 0
#define KeWaitForSingleObject(p,r,m,a,t) (++*(p))
#define KeReleaseMutex(p,w) (--*(p))
#define InterlockedExchange(p,n) (*(p) = (n))
#define STATUS_DEVICE_HARDWARE_ERROR -7
static unsigned sequence;
static void ExWaitForRundownProtectionRelease(int *p) { assert(sequence++ == 0 && *p); *p = 0; }
static void ExRundownCompleted(int *p) { assert(!*p); }
static void KeRemoveQueueDpc(int *p) { assert(sequence++ == 1 && *p); *p = 0; }
static void KeFlushQueuedDpcs(void) { assert(sequence++ == 2); }
static void V3d42DestroySegment(void *p) {
    V3D42_SEGMENT *s = p;
    assert(sequence >= 3 || s->Bytes == PAGE_SIZE || s->Bytes == Ct1TableBytes);
    if (sequence < 3 && s->Cpu) { assert(live_allocations); --live_allocations; free(s->Cpu); s->Cpu = NULL; }
    s->Bytes = 0;
}
static int V3d42CloseHardware(void *p) { assert(sequence == 3); (void)p; ++sequence; return 0; }
"""
test = r"""
static NTSTATUS Reserve(void *device, DXGKARGCB_RESERVEGPUVIRTUALADDRESSRANGE *r)
{
    assert(device == &reserve_calls && r->hDxgkProcess == &reserve_calls && !r->StartVirtualAddress);
    assert(r->SizeInBytes == V3D42_OVERFLOW_BYTES && r->BaseAddress == V3D42_OVERFLOW_VA && r->Alignment == 4096);
    ++reserve_calls;
    if (reserve_mode == 1) return -1;
    r->StartVirtualAddress = reserve_mode ? r->BaseAddress + 4096 : r->BaseAddress;
    return 0;
}
static HANDLE allocation;
static void *lookup(const DXGKARGCB_GETHANDLEDATA *q) {
    return q->Type == DXGK_HANDLE_ALLOCATION && q->hObject == 71 ? allocation : NULL;
}
int main(void) {
    V3D42_ADAPTER a = {.Started=1, .Interface={lookup}, .Hardware={{1, 0x000e1124, 3, 4}, {5, 6, 7}},
                       .Segment={0}};
    RPI5VC4_ESCAPE_INFO info_reply;
    memset(&info_reply, 0x5a, sizeof(info_reply));
    info_reply.Magic = RPI5VC4_ESCAPE_MAGIC;
    info_reply.Op = RPI5VC4_ESCAPE_OP_QUERY_INFO;
    DXGKARG_ESCAPE eq = {&info_reply, offsetof(RPI5VC4_ESCAPE_INFO, AbiVersion) - 1};
    assert(V3dEscape(&a,&eq) == STATUS_BUFFER_TOO_SMALL);
    ++eq.PrivateDriverDataSize;
    assert(!V3dEscape(&a,&eq) && info_reply.AbiVersion == 0x5a5a5a5au);
    eq.PrivateDriverDataSize = sizeof(info_reply);
    assert(!V3dEscape(&a,&eq) && !a.Access && info_reply.V3dVersion == 42);
    assert(!memcmp(info_reply.V3dCoreIdent,a.Hardware.CoreIdent,sizeof(info_reply.V3dCoreIdent)));
    assert(!memcmp(info_reply.V3dHubIdent,a.Hardware.HubIdent,sizeof(info_reply.V3dHubIdent)));
    assert(!info_reply.SlabPhysical && !info_reply.Caps && !info_reply.V3dReady);
        a.Segment.Bytes = V3D42_SEGMENT_BYTES;
        assert(!V3dEscape(&a,&eq) && info_reply.V3dReady && info_reply.NodeCount == 2);
        assert(info_reply.SlabSize == a.Segment.Bytes && info_reply.AllocationAlignment == PAGE_SIZE);
        assert(info_reply.Caps == (RPI5VC4_CAP_CL_SUBMIT | RPI5VC4_CAP_TFU_SUBMIT | RPI5VC4_CAP_GPUVA_MAP |
            RPI5VC4_CAP_MONITORED_FENCE | RPI5VC4_CAP_SUBMIT_SIGNAL | RPI5VC4_CAP_CPU_WAIT_SIGNAL |
            RPI5VC4_CAP_BIN_RENDER_OVERLAP | V3D42_CAP_VIRTUAL_SUBMIT));
    assert(info_reply.AbiVersion == RPI5VC4_ESCAPE_INFO_ABI_VERSION);
    a.Started = 0;
    assert(V3dEscape(&a,&eq) == STATUS_DEVICE_NOT_READY && !a.Access);
    a.Started = 1;
    ++info_reply.Op;
    assert(V3dEscape(&a,&eq) == STATUS_NOT_SUPPORTED && !a.Access);
    DXGKARG_CREATEDEVICE scheduling = {0}, paging = {0}, user = {0};
    DXGKARG_CREATEPROCESS process = {0};
    V3D42_ADAPTER alien = {.Started=1};
    fail_alloc = 1;
    assert(V3dCreateProcess(&a, &process) == STATUS_INSUFFICIENT_RESOURCES && !process.hKmdProcess);
    fail_alloc = 0;
    fail_table = 1;
    assert(V3dCreateProcess(&a, &process) == STATUS_INSUFFICIENT_RESOURCES && !process.hKmdProcess);
    fail_table = 0;
    assert(!live_allocations);
    fail_scratch = 1;
    assert(V3dCreateProcess(&a, &process) == STATUS_INSUFFICIENT_RESOURCES && !process.hKmdProcess);
    assert(!live_allocations);
    fail_scratch = 0;
    fail_native = 1;
    assert(V3dCreateProcess(&a, &process) == STATUS_INSUFFICIENT_RESOURCES && !process.hKmdProcess);
    assert(!live_allocations);
    fail_native = 0;
    assert(!V3dCreateProcess(&a, &process));
    assert(live_allocations == 3);
    for (size_t index = 0; index < Ct1TableBytes / sizeof(ULONG); ++index)
        assert(!((V3D42_PROCESS *)process.hKmdProcess)->Table[index] &&
               !((ULONG *)((V3D42_PROCESS *)process.hKmdProcess)->Native.Cpu)[index]);
    assert(((V3D42_PROCESS *)process.hKmdProcess)->Id);
    assert(!((V3D42_PROCESS *)process.hKmdProcess)->Overflow);
    a.Overflow.Chunks = 2;
    a.OverflowMemory.Bytes = 2 * V3D42_OVERFLOW_CHUNK;
    a.OverflowMemory.Bus.QuadPart = 0x30000000;
    a.Interface.DeviceHandle = &reserve_calls;
    a.Interface.DxgkCbReserveGpuVirtualAddressRange = Reserve;
    unsigned detaches = detach_calls;
    for (int mode = 0; mode < 3; ++mode)
    {
        DXGKARG_CREATEPROCESS mapped = {&reserve_calls, NULL};
        reserve_mode = mode;
        reserve_calls = prints = 0;
        assert(!V3dCreateProcess(&a, &mapped));
        V3D42_PROCESS *p = mapped.hKmdProcess;
        assert(reserve_calls == 1 && p->Overflow == !mode && prints == (mode != 0));
        for (size_t index = 0; index < Ct1TableBytes / sizeof(ULONG); ++index)
        {
            size_t page = index - (V3D42_OVERFLOW_VA >> PAGE_SHIFT);
            ULONG pte = !mode && index >= (V3D42_OVERFLOW_VA >> PAGE_SHIFT) && page < 2 * V3D42_OVERFLOW_CHUNK / PAGE_SIZE ?
                        (3u << 28) | (ULONG)(0x30000 + page) : 0;
            assert(p->Table[index] == pte && ((ULONG *)p->Native.Cpu)[index] == pte);
        }
        assert(!V3dDestroyProcess(&a, p));
    }
    a.Overflow.Chunks = 0;
    a.Interface.DxgkCbReserveGpuVirtualAddressRange = NULL;
    assert(detach_calls == detaches + 3);
    detach_calls = detaches;
    user.hKmdProcess = paging.hKmdProcess = process.hKmdProcess;
    assert(V3dCreateDevice(&alien, &user) == STATUS_INVALID_PARAMETER && !user.hDevice);
    assert(V3dDestroyProcess(&alien, process.hKmdProcess) == STATUS_INVALID_PARAMETER);
    DXGKARG_CREATECONTEXT c = {0};
    scheduling.Flags.Value = paging.Flags.Value = c.Flags.Value = 1;
    c.EngineAffinity = 1;
    assert(!V3dCreateDevice(&a, &scheduling) && !V3dCreateDevice(&a, &paging));
    assert(scheduling.hDevice != paging.hDevice);
    assert(scheduling.pInfo != paging.pInfo && paging.pInfo->DmaBufferSegmentSet == 1);
    assert(!V3dCreateDevice(&a, &user));
    assert(V3dDestroyProcess(&a, process.hKmdProcess) == STATUS_DEVICE_BUSY);
    assert(V3dCreateContext(user.hDevice, &c) == STATUS_NOT_SUPPORTED);
    c.NodeOrdinal = V3D42_NODE_COUNT;
    assert(V3dCreateContext(paging.hDevice, &c) == STATUS_INVALID_PARAMETER);
    c.NodeOrdinal = RPI5VC4_NODE_TFU;
    assert(V3dCreateContext(paging.hDevice, &c) == STATUS_NOT_SUPPORTED);
    c.NodeOrdinal = 0;
    fail_alloc = 1;
    assert(V3dCreateContext(paging.hDevice, &c) == STATUS_INSUFFICIENT_RESOURCES);
    fail_alloc = 0;
    c.hContext = &a;
    c.Flags.Value = 0; c.Flags.SystemContext = c.Flags.VirtualAddressing = 1;
    assert(V3dCreateContext(paging.hDevice, &c) == STATUS_NOT_SUPPORTED);
    c.Flags.Value = 1;
    assert(!V3dCreateContext(paging.hDevice, &c) && c.hContext != &a);
    assert(((V3D42_CONTEXT *)c.hContext)->RuntimeContext == &a && ((V3D42_CONTEXT *)c.hContext)->Magic == V3D42_CONTEXT_MAGIC);
    assert(!((V3D42_CONTEXT *)c.hContext)->Virtual && c.ContextInfo.DmaBufferSegmentSet == 1);
    assert(c.ContextInfo.DmaBufferPrivateDataSize == sizeof(V3D42_PACKET));
    assert(((V3D42_DEVICE *)paging.hDevice)->Magic == V3D42_DEVICE_MAGIC);
    assert(V3dDestroyDevice(paging.hDevice) == STATUS_DEVICE_BUSY);
    assert(!V3dDestroyDevice(scheduling.hDevice));
    assert(!V3dDestroyContext(c.hContext));
    assert(!V3dDestroyDevice(paging.hDevice));
    c.Flags.Value = 0;
    c.hContext = NULL;
    assert(!V3dCreateContext(user.hDevice, &c));
    assert(!V3dDestroyContext(c.hContext));
    c.NodeOrdinal = RPI5VC4_NODE_TFU;
    c.hContext = NULL;
    assert(V3dCreateContext(user.hDevice, &c) == STATUS_NOT_SUPPORTED && !c.hContext);
    c.Flags.VirtualAddressing = 1;
    assert(!V3dCreateContext(user.hDevice, &c) && ((V3D42_CONTEXT *)c.hContext)->Node == RPI5VC4_NODE_TFU);
    assert(((V3D42_CONTEXT *)c.hContext)->Virtual);
    assert(!V3dDestroyContext(c.hContext));
    c.NodeOrdinal = 0;
    assert(!V3dCreateContext(user.hDevice, &c) && ((V3D42_CONTEXT *)c.hContext)->Virtual);
    assert(((V3D42_CONTEXT *)c.hContext)->Node == RPI5VC4_NODE_3D);
    assert(c.ContextInfo.DmaBufferSegmentSet == 1u << (V3d42ApertureSegment - 1));
    assert(c.ContextInfo.DmaBufferPrivateDataSize == sizeof(RPI5VC4_DMA_PACKET));
    assert(c.ContextInfo.DmaBufferPrivateDataSize < sizeof(V3D42_PACKET));
    assert(!V3dDestroyContext(c.hContext));
    DXGKARG_CREATEDEVICE orphan = {0};
    assert(!V3dCreateDevice(&a, &orphan));
    c.hContext = NULL;
    assert(V3dCreateContext(orphan.hDevice, &c) == STATUS_NOT_SUPPORTED && !c.hContext);
    assert(!V3dDestroyDevice(orphan.hDevice));
    DXGKARG_CREATEDEVICE gdi = {.hKmdProcess = process.hKmdProcess};
    gdi.Flags.SystemDevice = gdi.Flags.GdiDevice = 1;
    assert(V3dCreateDevice(&a, &gdi) == STATUS_NOT_SUPPORTED && !gdi.hDevice);
    gdi.Flags.Value = 4;
    assert(V3dCreateDevice(&a, &gdi) == STATUS_NOT_SUPPORTED && !gdi.hDevice);
    gdi.Flags.Value = 0;
    gdi.Flags.GdiDevice = 1;
    gdi.hKmdProcess = process.hKmdProcess;
    assert(!V3dCreateDevice(&a, &gdi) && ((V3D42_DEVICE *)gdi.hDevice)->Gdi && !((V3D42_DEVICE *)gdi.hDevice)->System);
    c.Flags.Value = 0;
    c.hContext = NULL;
    assert(V3dCreateContext(gdi.hDevice, &c) == STATUS_NOT_SUPPORTED && !c.hContext);
    c.Flags.GdiContext = 1;
    assert(V3dCreateContext(user.hDevice, &c) == STATUS_NOT_SUPPORTED && !c.hContext);
    assert(!V3dCreateContext(gdi.hDevice, &c) && !((V3D42_CONTEXT *)c.hContext)->Virtual);
    assert(!V3dDestroyContext(c.hContext));
    c.hContext = NULL;
    c.Flags.VirtualAddressing = 1;
    assert(!V3dCreateContext(gdi.hDevice, &c) && ((V3D42_CONTEXT *)c.hContext)->Virtual);
    assert(!V3dDestroyContext(c.hContext));
    c.hContext = NULL;
    c.Flags.Value = 0;
    c.Flags.GdiContext = c.Flags.SystemContext = 1;
    assert(V3dCreateContext(gdi.hDevice, &c) == STATUS_NOT_SUPPORTED && !c.hContext);
    assert(!V3dDestroyDevice(gdi.hDevice));
    c.Flags.Value = 0;
    DXGK_ALLOCATIONINFO info = {0};
    DXGKARG_CREATEALLOCATION ca = {.NumAllocations=1,.pAllocationInfo=&info};
    DXGKARG_DESTROYALLOCATION da = {.NumAllocations=1,.phAllocation=&allocation};
    OINFO oi = {0};
    DXGKARG_OPENALLOCATION oa = {.NumAllocations=1,.Flags.Value=1,.pOpenAllocation=&oi};
    DXGKARG_CLOSEALLOCATION close = {.NumAllocations=1,.phAllocation=&oi.hDeviceSpecificAllocation};
    info.PrivateDriverDataSize = 1;
    assert(V3dCreateAllocation(&a,&ca) == STATUS_NOT_SUPPORTED && !info.hAllocation);
    info.PrivateDriverDataSize = 0;
    fail_alloc = 1;
    assert(V3dCreateAllocation(&a,&ca) == STATUS_INSUFFICIENT_RESOURCES && !info.hAllocation);
    fail_alloc = 0;
    assert(!V3dCreateAllocation(&a,&ca) && info.Size == PAGE_SIZE && info.Alignment == PAGE_SIZE);
    assert(info.FlagsWddm2.CpuVisible && info.SupportedWriteSegmentSet == 1);
    allocation = info.hAllocation;
    assert(V3dOpenAllocation(user.hDevice,&oa) == STATUS_INVALID_PARAMETER);
    oi.hAllocation = 71;
    fail_alloc = 1;
    assert(V3dOpenAllocation(user.hDevice,&oa) == STATUS_INSUFFICIENT_RESOURCES && !oi.hDeviceSpecificAllocation);
    fail_alloc = 0;
    assert(!V3dOpenAllocation(user.hDevice,&oa));
    assert(V3dDestroyAllocation(&a,&da) == STATUS_DEVICE_BUSY);
    assert(V3dDestroyDevice(user.hDevice) == STATUS_DEVICE_BUSY);
    assert(!V3dCloseAllocation(user.hDevice,&close));
    assert(!V3dDestroyAllocation(&a,&da));
    RPI5VC4_ALLOCATION_DATA bo = {PAGE_SIZE + 1, 0};
    info = (DXGK_ALLOCATIONINFO){.PrivateDriverDataSize=sizeof(bo),.pPrivateDriverData=&bo,.Size=bo.Size};
    assert(V3dCreateAllocation(&a,&ca) == STATUS_DEVICE_NOT_READY && !info.hAllocation);
    has_display = 1;
    assert(!V3dCreateAllocation(&a,&ca) && info.Size == PAGE_SIZE * 2);
    assert(info.PreferredSegment.SegmentId0 == V3d42ApertureSegment && info.SupportedWriteSegmentSet == 1u << (V3d42ApertureSegment - 1));
    assert(info.FlagsWddm2.CpuVisible && !info.FlagsWddm2.AccessedPhysically && !info.FlagsWddm2.Cached);
    assert(((V3D42_ALLOCATION *)info.hAllocation)->Logical == PAGE_SIZE + 1);
    allocation = info.hAllocation;
    oi.PrivateDriverDataSize = sizeof(bo);
    assert(!V3dOpenAllocation(user.hDevice,&oa));
    assert(!V3dCloseAllocation(user.hDevice,&close));
    oa.Flags.Value = 0;
    assert(!V3dOpenAllocation(user.hDevice,&oa) && oi.hDeviceSpecificAllocation);
    assert(!V3dCloseAllocation(user.hDevice,&close));
    oa.Flags.Value = 2;
    assert(!V3dOpenAllocation(user.hDevice,&oa) && oi.hDeviceSpecificAllocation);
    assert(!V3dCloseAllocation(user.hDevice,&close));
    oa.Flags.Value = 3;
    assert(!V3dOpenAllocation(user.hDevice,&oa) && oi.hDeviceSpecificAllocation);
    assert(!V3dCloseAllocation(user.hDevice,&close));
    oa.Flags.Value = 4;
    assert(V3dOpenAllocation(user.hDevice,&oa) == STATUS_NOT_SUPPORTED);
    oa.Flags.Value = 1;
    assert(!V3dDestroyAllocation(&a,&da));
    info.FlagsWddm2.Value = 0;
    info.hAllocation = NULL;
    info.Size = 0; bo.Size = ~0u;
    assert(V3dCreateAllocation(&a,&ca) != 0 && !info.hAllocation);
    bo.Size = PAGE_SIZE; bo.Flags = 2;
    assert(V3dCreateAllocation(&a,&ca) != 0 && !info.hAllocation);
    bo.Flags = RPI5VC4_ALLOCATION_CPU_CACHED;
    assert(!V3dCreateAllocation(&a,&ca) && info.FlagsWddm2.Cached && !info.FlagsWddm2.AccessedPhysically);
    allocation = info.hAllocation;
    assert(!V3dDestroyAllocation(&a,&da));
    RPI5VC4_RESOURCE_DATA resource = {RPI5VC4_RESOURCE_DATA_MAGIC, RPI5VC4_RESOURCE_DATA_VERSION,
        RPI5VC4_RESOURCE_DIMENSION_TEXTURE2D, RPI5VC4_RESOURCE_DXGI_FORMAT_B8G8R8A8_UNORM, 0,
        RPI5VC4_RESOURCE_BIND_PRESENT, 0, 0, 32, 16, 1, 1, 1, 1, 0, 0, 0, RPI5VC4_RESOURCE_LAYOUT_LINEAR,
        RPI5VC4_RESOURCE_FLAG_PRIMARY, 0};
    ca.PrivateDriverDataSize = sizeof(resource); ca.pPrivateDriverData = &resource;
    info = (DXGK_ALLOCATIONINFO){.PrivateDriverDataSize=sizeof(bo),.pPrivateDriverData=&bo};
    bo.Size = 32 * 4 * 16 - 1;
    assert(V3dCreateAllocation(&a,&ca) == STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE && !info.hAllocation);
    bo.Size = V3D42_SEGMENT_BYTES + 1;
    assert(V3dCreateAllocation(&a,&ca) == STATUS_GRAPHICS_NO_VIDEO_MEMORY && !info.hAllocation);
    bo.Size = 32 * 4 * 16;
    assert(!V3dCreateAllocation(&a,&ca) && info.PreferredSegment.SegmentId0 == V3d42GpuSegment);
    assert(info.FlagsWddm2.AccessedPhysically && !info.FlagsWddm2.Cached && info.SupportedReadSegmentSet == 1);
    assert(((V3D42_ALLOCATION *)info.hAllocation)->Pitch == 128 && ((V3D42_ALLOCATION *)info.hAllocation)->Height == 16);
    allocation = info.hAllocation;
    assert(!V3dDestroyAllocation(&a,&da));
    resource.Flags = RPI5VC4_RESOURCE_FLAG_SCANOUT; resource.PrimaryVidPnSourceId = RPI5VC4_RESOURCE_INVALID_VIDPN_SOURCE;
    info.hAllocation = NULL;
    assert(V3dCreateAllocation(&a,&ca) == STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE && !info.hAllocation);
    ca.PrivateDriverDataSize = 0; ca.pPrivateDriverData = NULL;
    assert(!V3dDestroyDevice(user.hDevice));
    assert(!V3dDestroyProcess(&a, process.hKmdProcess));
    assert(!live_allocations && detach_calls == 1);
    for (int q = 0; q <= 1; ++q) {
        a = (V3D42_ADAPTER){.Started=1,.Online=1,.Access=1,.PhaseDpc=1,.Quarantined=q,
                               .Segment={1},.Private={1},.CopyList={1}};
        sequence = 0;
        assert(V3dStop(&a) == (q ? STATUS_DEVICE_HARDWARE_ERROR : STATUS_SUCCESS));
        assert(!a.Online && !a.Access && !a.PhaseDpc && !a.Started && !a.Lifecycle);
        assert(a.Segment.Bytes == (unsigned)q && a.Private.Bytes == (unsigned)q &&
               a.CopyList.Bytes == (unsigned)q && sequence == (q ? 3u : 4u));
        assert(!live_allocations && detach_calls == (unsigned)q + 2);
        assert(drop_calls == (unsigned)q + 1 && vsync_stops == (unsigned)q + 1);
    }
}
"""
display_source = (args.root / "drivers/directx/rpi4v3d/wddm_display.h").read_text()
segment = (display_source[display_source.index("static NTSTATUS\nV3dQuerySegments("):
                          display_source.index("static NTSTATUS APIENTRY\nV3dStandardAllocation(")] +
           display_source[display_source.index("static NTSTATUS APIENTRY\nV3dSourceAddress("):
                          display_source.index("static VOID APIENTRY V3dShadowReference(")])
segment_test = r'''
#include <assert.h>
#include <stdint.h>
#include <string.h>
typedef unsigned UINT, ULONG; typedef unsigned long long ULONGLONG; typedef int NTSTATUS, BOOLEAN;
typedef void *HANDLE; typedef unsigned char UCHAR, *PUCHAR;
typedef union { long long QuadPart; } PHYSICAL_ADDRESS;
typedef struct { struct { unsigned Aperture:1, CpuVisible:1, CacheCoherent:1, ApplicationTarget:1, LocalBudgetGroup:1, NonLocalBudgetGroup:1; } Flags;
                 PHYSICAL_ADDRESS BaseAddress, CpuTranslatedAddress; ULONGLONG Size, CommitLimit; } DXGK_SEGMENTDESCRIPTOR4, *PDXGK_SEGMENTDESCRIPTOR4;
typedef struct { UINT NbSegment; void *pSegmentDescriptor; UINT SegmentDescriptorStride; } DXGK_QUERYSEGMENTOUT4, *PDXGK_QUERYSEGMENTOUT4;
typedef struct { void *pOutputData; UINT OutputDataSize; const void *pInputData; UINT InputDataSize; } DXGKARG_QUERYADAPTERINFO;
typedef struct { UINT PhysicalAdapterIndex, LevelIndex; } DXGK_QUERYPAGETABLELEVELDESCIN;
typedef struct { UINT PageTableIndexBitCount, PageTableSegmentId, PagingProcessPageTableSegmentId,
                      PageTableSizeInBytes, PageTableAlignmentInBytes; } DXGK_PAGE_TABLE_LEVEL_DESC;
typedef ULONGLONG DXGK_PTE;
#define PAGE_SIZE 4096
typedef struct { struct { struct { UINT SegmentId; PHYSICAL_ADDRESS SegmentAddress; } Destination; ULONGLONG FillSize; UINT FillPattern; } Fill; } DXGKARG_BUILDPAGINGBUFFER;
typedef struct { struct { PUCHAR Pixels; ULONGLONG Bytes; struct { PHYSICAL_ADDRESS PhysicAddress; UINT Pitch; } Mode; } Scanout; } DISPLAY;
typedef struct { DISPLAY Display; struct { PUCHAR Cpu; PHYSICAL_ADDRESS Bus; ULONG Bytes; } CpuSegment; int Segment; long long FlipAddress; } V3D42_ADAPTER;
typedef struct { V3D42_ADAPTER *Adapter; UINT Segment, Pitch; } V3D42_ALLOCATION;
typedef struct { UINT VidPnSourceId, PrimarySegment; PHYSICAL_ADDRESS PrimaryAddress; HANDLE hAllocation; } DXGKARG_SETVIDPNSOURCEADDRESS;
#define CONST const
#define APIENTRY
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER -1
#define STATUS_BUFFER_TOO_SMALL -2
#define STATUS_NOT_SUPPORTED -3
#define STATUS_DEVICE_NOT_READY -4
#define STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE -5
#define NT_SUCCESS(s) ((s) >= 0)
#define RtlZeroMemory(p,n) memset(p,0,n)
#define InterlockedExchange64(p,v) (*(p) = (v))
#include "v3d_page_table.h"
enum { V3d42GpuSegment = 1, V3d42ScanoutSegment = 2, V3d42CpuSegment = 3, V3d42ApertureSegment = 4 };
#define V3D42_APERTURE_BYTES (UINT64_C(1) << 32)
static int V3dHasDisplay(V3D42_ADAPTER *a) { return a->Display.Scanout.Pixels && a->CpuSegment.Cpu; }
static NTSTATUS V3d42QuerySegment(int *s, CONST DXGKARG_QUERYADAPTERINFO *q) { (void)s; (void)q; return 0; }
static ULONGLONG fill_offset; static ULONGLONG fill_bytes; static PUCHAR fill_base;
static int V3d42FillRange(PUCHAR base, ULONGLONG bytes, ULONGLONG off, ULONGLONG size, UINT pat)
{ (void)pat; fill_base = base; fill_bytes = bytes; fill_offset = off; return off <= bytes && size <= bytes - off; }
'''
segment_main = r'''
int main(void) {
    DXGK_QUERYPAGETABLELEVELDESCIN input = {0};
    DXGK_PAGE_TABLE_LEVEL_DESC desc, saved;
    DXGKARG_QUERYADAPTERINFO query = {&desc, sizeof(desc), &input, sizeof(input)};
    for (input.LevelIndex = 0; input.LevelIndex < 2; ++input.LevelIndex) {
        memset(&desc, 0xff, sizeof(desc));
        assert(V3dQueryPageTableLevel(&query) == STATUS_SUCCESS);
        assert(desc.PageTableIndexBitCount == 10 && desc.PageTableSizeInBytes == 8192);
        assert(desc.PageTableAlignmentInBytes == 4096 && !desc.PageTableSegmentId && !desc.PagingProcessPageTableSegmentId);
    }
    memset(&desc, 0x55, sizeof(desc)); saved = desc;
    assert(V3dQueryPageTableLevel(&query) == STATUS_INVALID_PARAMETER);
    input.LevelIndex = 0; input.PhysicalAdapterIndex = 1;
    assert(V3dQueryPageTableLevel(&query) == STATUS_INVALID_PARAMETER);
    input.PhysicalAdapterIndex = 0; --query.OutputDataSize;
    assert(V3dQueryPageTableLevel(&query) == STATUS_BUFFER_TOO_SMALL);
    ++query.OutputDataSize; --query.InputDataSize;
    assert(V3dQueryPageTableLevel(&query) == STATUS_INVALID_PARAMETER);
    assert(!memcmp(&desc, &saved, sizeof(desc)));
    static UCHAR scan[8192], cpu[16384];
    V3D42_ADAPTER a = {0};
    a.Display.Scanout.Pixels = scan; a.Display.Scanout.Bytes = sizeof(scan);
    a.Display.Scanout.Mode.PhysicAddress.QuadPart = 0x3e7f6000; a.Display.Scanout.Mode.Pitch = 4096;
    a.CpuSegment.Cpu = cpu; a.CpuSegment.Bus.QuadPart = 0x20000000; a.CpuSegment.Bytes = sizeof(cpu);
    DXGK_SEGMENTDESCRIPTOR4 d[4]; DXGK_QUERYSEGMENTOUT4 o = {3, d, sizeof(d[0])};
    DXGKARG_QUERYADAPTERINFO q = {&o, sizeof(o), NULL, 0};
    assert(V3dQuerySegments(&a, &q) == STATUS_BUFFER_TOO_SMALL);
    o.NbSegment = 0;
    assert(!V3dQuerySegments(&a, &q) && o.NbSegment == 4);
    memset(d, 0x5a, sizeof(d));
    assert(!V3dQuerySegments(&a, &q) && o.NbSegment == 4);
    assert(d[1].BaseAddress.QuadPart == 0x3e7f6000 && d[1].Size == sizeof(scan));
    assert(d[2].BaseAddress.QuadPart == 0x20000000 && d[2].Size == sizeof(cpu));
    assert(d[3].Flags.Aperture && d[3].Flags.CpuVisible && d[3].Flags.ApplicationTarget && d[3].Flags.NonLocalBudgetGroup);
    assert(!d[3].Flags.LocalBudgetGroup && !d[3].BaseAddress.QuadPart && d[3].Size == V3D42_APERTURE_BYTES);
    DXGKARG_BUILDPAGINGBUFFER f = {{{2, {0x3e7f6000 + 4096}}, 4096, 0}};
    assert(!V3dFillSegment(&a, &f) && fill_base == scan && fill_offset == 4096);
    f.Fill.Destination.SegmentAddress.QuadPart = 0x3e7f5000;
    assert(V3dFillSegment(&a, &f) == STATUS_INVALID_PARAMETER);
    f.Fill.Destination.SegmentId = 3; f.Fill.Destination.SegmentAddress.QuadPart = 0x20000000 + 8192;
    assert(!V3dFillSegment(&a, &f) && fill_base == cpu && fill_offset == 8192);
    f.Fill.Destination.SegmentId = 1;
    assert(V3dFillSegment(&a, &f) == STATUS_NOT_SUPPORTED);
    V3D42_ALLOCATION primary = {&a, 2, 0};
    DXGKARG_SETVIDPNSOURCEADDRESS s = {0, 2, {0x3e7f6000}, &primary};
    a.FlipAddress = 0;
    assert(!V3dSourceAddress(&a, &s) && a.FlipAddress == -1);
    s.PrimaryAddress.QuadPart = 0;
    assert(V3dSourceAddress(&a, &s) == STATUS_INVALID_PARAMETER);
    V3D42_ALLOCATION flip = {&a, V3d42GpuSegment, 0};
    s = (DXGKARG_SETVIDPNSOURCEADDRESS){0, V3d42GpuSegment, {0x1000}, &flip};
    assert(V3dSourceAddress(&a, &s) == STATUS_INVALID_PARAMETER && a.FlipAddress == -1);
    flip.Pitch = 128;
    assert(!V3dSourceAddress(&a, &s) && a.FlipAddress == 0x1000);
    V3D42_ADAPTER other = a;
    flip.Adapter = &other;
    s.PrimaryAddress.QuadPart = 0x2000;
    assert(V3dSourceAddress(&a, &s) == STATUS_INVALID_PARAMETER && a.FlipAddress == 0x1000);
    s.VidPnSourceId = 1;
    assert(V3dSourceAddress(&a, &s) == STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE);
}
'''
vsync = display_source[display_source.index("static BOOLEAN NTAPI\nV3dVsyncNotify("):
                       display_source.index("static NTSTATUS APIENTRY\nV3dDisplayChildren(")]
vsync_test = r'''
#include <assert.h>
#include <string.h>
typedef void VOID, *PVOID, *HANDLE, *PKDPC;
typedef int BOOLEAN, LONG, NTSTATUS;
typedef long long LONGLONG;
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER, PHYSICAL_ADDRESS;
typedef enum { DXGK_INTERRUPT_DMA_COMPLETED = 1, DXGK_INTERRUPT_CRTC_VSYNC = 4 } DXGK_INTERRUPT_TYPE;
typedef struct { DXGK_INTERRUPT_TYPE InterruptType; union { unsigned Value; struct { unsigned ValidPhysicalAdapterMask:1; }; } Flags;
                 struct { unsigned VidPnTargetId; PHYSICAL_ADDRESS PhysicalAddress; unsigned PhysicalAdapterMask; } CrtcVsync; } DXGKARGCB_NOTIFY_INTERRUPT_DATA;
typedef BOOLEAN (*SYNC)(PVOID);
typedef struct { int Timer, Dpc, Period; LONGLONG Due; } KT;
typedef struct {
    struct { HANDLE DeviceHandle; void (*DxgkCbNotifyInterrupt)(HANDLE, DXGKARGCB_NOTIFY_INTERRUPT_DATA *);
             void (*DxgkCbQueueDpc)(HANDLE); NTSTATUS (*DxgkCbSynchronizeExecution)(HANDLE, SYNC, PVOID, unsigned, BOOLEAN *); } Interface;
    struct { struct { struct { struct { PHYSICAL_ADDRESS PhysicAddress; } Mode; } Scanout; } Display; } D;
    KT VsyncTimer; int VsyncDpc; LONG VsyncOn; BOOLEAN Started, HasDisplay; LONGLONG FlipAddress;
} V3D42_ADAPTER;
#define Display D.Display
#define APIENTRY
#define NTAPI
#define CONST const
#define TRUE 1
#define FALSE 0
#define NT_ASSERT assert
#define UNREFERENCED_PARAMETER(p) (void)(p)
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER -1
#define STATUS_DEVICE_NOT_READY -4
#define STATUS_NOT_SUPPORTED -5
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
static int irql, flushes, notifies, queued;
static DXGKARGCB_NOTIFY_INTERRUPT_DATA last;
#define KeGetCurrentIrql() irql
#define InterlockedCompareExchange(p,n,c) (*(p))
#define InterlockedCompareExchange64(p,n,c) (*(p))
static LONG InterlockedExchange(LONG *p, LONG n) { LONG o = *p; *p = n; return o; }
static int V3dHasDisplay(V3D42_ADAPTER *a) { return a->HasDisplay; }
static void KeSetTimerEx(KT *t, LARGE_INTEGER due, int period, int *dpc) { (void)dpc; t->Timer = 1; t->Due = due.QuadPart; t->Period = period; }
static void KeCancelTimer(KT *t) { t->Timer = 0; }
static void KeRemoveQueueDpc(int *d) { *d = 0; }
static void KeFlushQueuedDpcs(void) { ++flushes; }
static void notify(HANDLE h, DXGKARGCB_NOTIFY_INTERRUPT_DATA *d) { assert(h == (HANDLE)7 && irql == 9); last = *d; ++notifies; }
static void queue(HANDLE h) { assert(h == (HANDLE)7 && irql == 9); ++queued; }
static NTSTATUS sync(HANDLE h, SYNC r, PVOID c, unsigned m, BOOLEAN *ret) { int o = irql; assert(h == (HANDLE)7 && !m); irql = 9; *ret = r(c); irql = o; return 0; }
'''
vsync_main = r'''
int main(void) {
    V3D42_ADAPTER a = {.Interface = {(HANDLE)7, notify, queue, sync}, .FlipAddress = -1};
    a.Display.Scanout.Mode.PhysicAddress.QuadPart = 0x3e000000;
    assert(V3dControlInterrupt(&a, DXGK_INTERRUPT_DMA_COMPLETED, 1) == STATUS_NOT_SUPPORTED && !a.VsyncTimer.Timer);
    assert(V3dControlInterrupt(&a, DXGK_INTERRUPT_CRTC_VSYNC, 1) == STATUS_DEVICE_NOT_READY && !a.VsyncOn);
    a.Started = a.HasDisplay = 1;
    assert(!V3dControlInterrupt(&a, DXGK_INTERRUPT_CRTC_VSYNC, 1) && a.VsyncOn && a.VsyncTimer.Timer);
    assert(a.VsyncTimer.Period == 16 && a.VsyncTimer.Due == -166667);
    a.VsyncTimer.Period = 0;
    assert(!V3dControlInterrupt(&a, DXGK_INTERRUPT_CRTC_VSYNC, 1) && !a.VsyncTimer.Period);
    irql = DISPATCH_LEVEL;
    V3dVsyncTick(NULL, &a, NULL, NULL);
    assert(notifies == 1 && queued == 1 && last.InterruptType == DXGK_INTERRUPT_CRTC_VSYNC);
    assert(last.CrtcVsync.PhysicalAddress.QuadPart == 0x3e000000 && !last.CrtcVsync.VidPnTargetId);
    assert(last.CrtcVsync.PhysicalAdapterMask == 1 && last.Flags.ValidPhysicalAdapterMask);
    a.FlipAddress = 0x1000;
    V3dVsyncTick(NULL, &a, NULL, NULL);
    assert(notifies == 2 && queued == 2 && last.CrtcVsync.PhysicalAddress.QuadPart == 0x1000);
    a.FlipAddress = -1;
    V3dVsyncTick(NULL, &a, NULL, NULL);
    assert(notifies == 3 && queued == 3 && last.CrtcVsync.PhysicalAddress.QuadPart == 0x3e000000);
    irql = PASSIVE_LEVEL;
    assert(!V3dControlInterrupt(&a, DXGK_INTERRUPT_CRTC_VSYNC, 0) && !a.VsyncOn && !a.VsyncTimer.Timer);
    irql = DISPATCH_LEVEL;
    V3dVsyncTick(NULL, &a, NULL, NULL);
    assert(notifies == 3 && queued == 3);
    irql = PASSIVE_LEVEL;
    assert(!V3dControlInterrupt(&a, DXGK_INTERRUPT_CRTC_VSYNC, 1) && a.VsyncOn);
    a.VsyncDpc = 1;
    V3dVsyncStop(&a);
    assert(!a.VsyncOn && !a.VsyncTimer.Timer && !a.VsyncDpc && flushes == 1);
    irql = DISPATCH_LEVEL;
    V3dVsyncTick(NULL, &a, NULL, NULL);
    assert(notifies == 3);
}
'''
with tempfile.TemporaryDirectory(dir=Path.cwd()) as temp:
    drain = source[source.index("static VOID\nV3dDrain(V3D42_ADAPTER *A)\n{"):source.index("static VOID NTAPI\nV3dDrainThread(")]
    drain_fixture = r'''
#include <assert.h>
#include <stddef.h>
typedef void VOID, *PVOID, *PIO_WORKITEM;
typedef int BOOLEAN, KIRQL;
typedef unsigned UINT;
typedef struct entry { struct entry *next; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { unsigned fence; } V3D42_PACKET;
typedef struct { LIST_ENTRY Link; V3D42_PACKET Packet; unsigned Bin; } V3D42_PENDING;
typedef struct { LIST_ENTRY Pending, FreePackets; int Engine, Draining, QueueDepth, Access; void *DrainThread; } V3D42_ADAPTER;
#define NTAPI
#define NT_ASSERT assert
static int drain_thread;
#define KeGetCurrentThread() ((void *)&drain_thread)
#define UNREFERENCED_PARAMETER(value) ((void)(value))
#define FALSE 0
#define CONTAINING_RECORD(ptr,type,field) ((type *)((char *)(ptr) - offsetof(type,field)))
#define IsListEmpty(head) (!(head)->next)
#define KeAcquireSpinLock(lock,old) do { *(old) = 0; assert(!*(lock)); ++*(lock); } while (0)
#define KeReleaseSpinLock(lock,old) do { assert(!old && *(lock) == 1); --*(lock); } while (0)
#define ExReleaseRundownProtection(count) do { assert(*(count) > 0); --*(count); } while (0)
static LIST_ENTRY *RemoveHeadList(LIST_ENTRY *head) {
    LIST_ENTRY *first = head->next; assert(first); head->next = first->next; first->next = NULL; return first;
}
static void InsertTailList(LIST_ENTRY *head, LIST_ENTRY *entry) {
    while (head->next) head = head->next;
    head->next = entry; entry->next = NULL;
}
static V3D42_PENDING slots[2];
static unsigned completed;
static VOID V3dExecute(V3D42_ADAPTER *adapter, V3D42_PACKET packet, unsigned *bin) {
    unsigned index = completed++;
    assert(index < 2 && bin == &slots[index].Bin);
    assert(packet.fence == 30 + index);
    assert(!adapter->Engine && adapter->Draining && IsListEmpty(&adapter->Pending));
    if (index == 0) {
        assert(RemoveHeadList(&adapter->FreePackets) == &slots[1].Link && IsListEmpty(&adapter->FreePackets));
        InsertTailList(&adapter->Pending, &slots[1].Link); ++adapter->QueueDepth; ++adapter->Access;
    } else {
        assert(adapter->FreePackets.next == &slots[0].Link && !slots[0].Link.next && adapter->Access == 1);
    }
}
'''
    drain_cases = r'''
static void check(void) {
    V3D42_ADAPTER adapter = {.Access = 1, .Draining = 1, .QueueDepth = 1};
    completed = 0;
    adapter.DrainThread = KeGetCurrentThread();
    for (unsigned index = 0; index < 2; ++index) {
        slots[index].Packet.fence = 30 + index;
    }
    InsertTailList(&adapter.Pending, &slots[0].Link); InsertTailList(&adapter.FreePackets, &slots[1].Link);
    V3dDrain(&adapter);
    assert(completed == 2 && !adapter.Draining && !adapter.QueueDepth && !adapter.Access);
    assert(IsListEmpty(&adapter.Pending) && RemoveHeadList(&adapter.FreePackets) == &slots[0].Link);
    assert(RemoveHeadList(&adapter.FreePackets) == &slots[1].Link && IsListEmpty(&adapter.FreePackets));
}
int main(void) { check(); check(); }
'''
    drain_exe = Path(temp) / "drain-test"
    subprocess.run([args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", str(args.root / "sdk/include"), "-x", "c", "-", "-o", str(drain_exe)],
                   input=drain_fixture + drain + drain_cases, text=True, check=True)
    subprocess.run([str(drain_exe)], check=True)
    exe = Path(temp) / "context-test"
    subprocess.run([args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-multichar",
                    "-I", str(args.root / "sdk/include"), "-I", str(args.root / "drivers/directx/rpi4v3d"),
                    "-x", "c", "-", "-o", str(exe)], input=fixture + magics + callbacks + escape + stop + test,
                   text=True, check=True)
    subprocess.run([str(exe)], check=True)
    exe = Path(temp) / "segment-test"
    subprocess.run([args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-x", "c", "-", "-o", str(exe)],
                   cwd=args.root / "drivers/directx/rpi4v3d", input=segment_test + segment + segment_main,
                   text=True, check=True)
    subprocess.run([str(exe)], check=True)
    exe = Path(temp) / "vsync-test"
    subprocess.run([args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-x", "c", "-", "-o", str(exe)],
                   input=vsync_test + vsync + vsync_main, text=True, check=True)
    subprocess.run([str(exe)], check=True)
