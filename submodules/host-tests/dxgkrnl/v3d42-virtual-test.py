# PROJECT:     LiberNT graphics host tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Check which V3D 4.2 virtual submissions the Pi 4 miniport accepts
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
start = source.index("static NTSTATUS APIENTRY\nV3dSubmitVirtual(")
end = source.index("static BOOLEAN\nV3dBlitRect(")
submit = source[start:end]
start = source.index("static NTSTATUS\nV3dQueueVirtual(")
queue = source[start:source.index("static NTSTATUS APIENTRY\nV3dSubmitVirtual(", start)]
start = source.index("static NTSTATUS APIENTRY\nV3dRender(")
render = source[start:source.index("static BOOLEAN NTAPI\nV3dLineConnected(", start)]
start = source.index("static NTSTATUS APIENTRY\nV3dSubmit(")
physical_submit = source[start:source.index("static NTSTATUS\nV3dQueueVirtual(", start)]
start = source.index("static V3D42_DEVICE *\nV3dPhysicalDevice(")
physical_device = source[start:source.index("static NTSTATUS\nV3dPatchCopy(", start)]
start = source.index("typedef struct\n{\n    ULONG Magic, SrcPitch, Width, Height;")
packet_types = source[start:source.index("typedef struct\n{\n    V3D42_ADAPTER *Adapter;", start)]
dma = (args.root / "sdk/include/libernt/v3d_dma.h").read_text().replace("#pragma once", "")
defines = "\n".join(line for line in source.splitlines()
                    if line.startswith(("#define V3D42_CONTEXT_MAGIC", "#define V3D42_COPY_MAGIC",
                                        "#define V3D42_DEVICE_MAGIC", "#define V3D42_PRESENT_FLAG",
                                        "#define V3D42_NODE_COUNT")))

fixture = r"""
#include <assert.h>
#include <stddef.h>
#include <string.h>
typedef unsigned ULONG, UINT;
typedef unsigned long long ULONGLONG;
typedef int NTSTATUS, BOOLEAN, KIRQL;
typedef void *HANDLE, *PVOID;
typedef struct { long long QuadPart; } PHYSICAL_ADDRESS;
typedef struct { int left, top, right, bottom; } RECT;
#define CONST const
#define APIENTRY
#define C_ASSERT(e) _Static_assert(e, #e)
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define RtlCopyMemory memcpy
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_DEVICE_NOT_READY ((NTSTATUS)0xC00000A3)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define NT_ASSERT assert
#define TRUE 1
#define FALSE 0
#define IO_NO_INCREMENT 0
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define IsListEmpty(h) ((h)->Flink == (h))
#define InterlockedIncrement(p) (++*(p))
#define KeAcquireSpinLock(p, i) (assert(!*(p)), ++*(p), *(i) = 0)
#define KeReleaseSpinLock(p, i) (assert(*(p) == 1 && !(i)), --*(p))
#define KeSetEvent(p, i, w) (assert(!(i) && !(w)), ++*(p))
#define ExAcquireRundownProtection(p) (*(p) >= 0 ? (++*(p), 1) : 0)
#define ExReleaseRundownProtection(p) (--*(p))
#define VOID void
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
static unsigned irql;
#define KeGetCurrentIrql() irql
#define RPI5VC4_NODE_3D 0u
#define RPI5VC4_NODE_TFU 1u
""" + dma + "\n" + defines + "\n" + r"""
typedef struct LIST_ENTRY { struct LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void InitializeListHead(LIST_ENTRY *h) { h->Flink = h->Blink = h; }
static void InsertTailList(LIST_ENTRY *h, LIST_ENTRY *e) {
    e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e;
}
static LIST_ENTRY *RemoveHeadList(LIST_ENTRY *h) {
    LIST_ENTRY *e = h->Flink; assert(e != h); h->Flink = e->Flink; e->Flink->Blink = h; return e;
}
typedef struct { void *Cpu; } NATIVE;
typedef struct { NATIVE Native; } V3D42_PROCESS;
typedef struct V3D42_ADAPTER V3D42_ADAPTER;
typedef struct { V3D42_ADAPTER *Adapter; BOOLEAN System; V3D42_PROCESS *Process; int Children; ULONG Magic; } V3D42_DEVICE;
typedef struct { ULONG Magic; BOOLEAN Virtual; V3D42_DEVICE *Device; UINT Node; } V3D42_CONTEXT;
#include "cl_wire.h"
typedef struct { UINT Count, End; int Submitted; UINT Overflow; } CT1_BIN;
""" + packet_types + r"""
struct V3D42_ADAPTER {
    LIST_ENTRY FreePackets, Pending;
    int Access, Engine, DrainEvent;
    UINT QueueDepth;
    BOOLEAN Draining;
};
typedef struct { UINT CommandLength; const void *pCommand; } DXGKARG_RENDER;
typedef struct {
    HANDLE hContext;
    UINT SubmissionFenceId, NodeOrdinal, EngineOrdinal, DmaBufferSegmentId;
    UINT DmaBufferSubmissionStartOffset, DmaBufferSubmissionEndOffset, DmaBufferSize;
    void *pDmaBufferPrivateData;
    UINT DmaBufferPrivateDataSubmissionStartOffset, DmaBufferPrivateDataSubmissionEndOffset, DmaBufferPrivateDataSize;
    PHYSICAL_ADDRESS DmaBufferPhysicalAddress;
    union { struct { UINT Paging:1, Present:1; }; UINT Value; } Flags;
} DXGKARG_SUBMITCOMMAND;
typedef struct
{
    HANDLE hContext;
    unsigned long long DmaBufferVirtualAddress;
    UINT DmaBufferSize;
    void *pDmaBufferPrivateData;
    UINT DmaBufferPrivateDataSize, DmaBufferUmdPrivateDataSize, SubmissionFenceId, VidPnSourceId, FlipInterval;
    union { struct { UINT Paging:1, Present:1, NullRendering:1; }; UINT Value; } Flags;
    UINT EngineOrdinal, NodeOrdinal;
} DXGKARG_SUBMITCOMMANDVIRTUAL;

static RPI5VC4_DMA_PACKET last;
static unsigned queued;
static V3D42_PENDING slots[4];
static void Retire(V3D42_ADAPTER *A)
{
    V3D42_PENDING *P = CONTAINING_RECORD(RemoveHeadList(&A->Pending), V3D42_PENDING, Link);
    V3D42_DEVICE *D = P->Packet.Device;
    last = P->Packet.Shared;
    assert(P->Packet.Virtual && P->Packet.Fence == 7 && !P->Packet.Node);
    CL42_HEADER Expected = {last.V3dJob.BclStart, last.V3dJob.BclEnd, last.V3dJob.RclStart, last.V3dJob.RclEnd,
                           last.V3dJob.Qma, last.V3dJob.Qms, last.V3dJob.Qts};
    assert(!memcmp(&Expected, &P->Packet.Bin, sizeof(Expected)));
    assert(A->Draining && A->QueueDepth == 1 && A->Access == 1 && D->Children == 1 && !A->Engine);
    assert(!P->Bin.Count && !P->Bin.End && !P->Bin.Submitted && !P->Bin.Overflow);
    InsertTailList(&A->FreePackets, &P->Link);
    --D->Children; --A->Access; --A->QueueDepth; A->Draining = FALSE;
    ++queued;
}
"""

cases = r"""
static V3D42_ADAPTER adapter;
static V3D42_PROCESS process = {{&process}};
static V3D42_DEVICE device = {&adapter, 0, &process, 0, V3D42_DEVICE_MAGIC};
static V3D42_CONTEXT context = {V3D42_CONTEXT_MAGIC, 1, &device, 0};

static NTSTATUS Submit(ULONG BclStart, ULONG BclEnd, ULONG RclStart, ULONG RclEnd)
{
    RPI5VC4_DMA_PACKET p = {0};
    DXGKARG_SUBMITCOMMANDVIRTUAL a = {0};
    p.Magic = RPI5VC4_DMA_PACKET_MAGIC; p.Op = RPI5VC4_DMA_OP_V3D_JOB; p.Length = sizeof(p);
    p.V3dJob.BclStart = BclStart; p.V3dJob.BclEnd = BclEnd;
    p.V3dJob.RclStart = RclStart; p.V3dJob.RclEnd = RclEnd;
    p.V3dJob.Qma = 0x21790000; p.V3dJob.Qms = 0x87000; p.V3dJob.Qts = 0x20510000;
    p.V3dJob.Flags = RPI5VC4_DMA_V3D_BCL_INDEPENDENT;
    a.hContext = &context; a.SubmissionFenceId = 7; a.pDmaBufferPrivateData = &p;
    a.DmaBufferPrivateDataSize = a.DmaBufferUmdPrivateDataSize = sizeof(p);
    NTSTATUS Status = V3dSubmitVirtual(&adapter, &a);
    if (Status == STATUS_SUCCESS) Retire(&adapter);
    return Status;
}

int main(void)
{
    InitializeListHead(&adapter.FreePackets);
    InitializeListHead(&adapter.Pending);
    for (unsigned I = 0; I < 4; ++I) InsertTailList(&adapter.FreePackets, &slots[I].Link);
    unsigned commands[] = {0x43323456, 0x4a323456, RPI5VC4_DMA_PACKET_MAGIC};
    for (unsigned I = 0; I < 3; ++I) {
        DXGKARG_RENDER legacy = {sizeof(commands[I]), &commands[I]};
        assert(V3dRender(&device, &legacy) == STATUS_NOT_SUPPORTED && !queued);
        assert(legacy.CommandLength == sizeof(commands[I]) && legacy.pCommand == &commands[I]);
    }
    assert(Submit(0x21650000, 0x216501ed, 0x21651000, 0x216511ed) == STATUS_SUCCESS && queued == 1);
    /* Mesa branches a full list into a new BO, which can sit below the first one. */
    assert(Submit(0x21650000, 0x20f204ad, 0x21651000, 0x216511ed) == STATUS_SUCCESS && queued == 2);
    assert(last.V3dJob.BclStart == 0x21650000 && last.V3dJob.BclEnd == 0x20f204ad);
    assert(Submit(0x21650000, 0x216501ed, 0x21651000, 0x20f30010) == STATUS_SUCCESS && queued == 3);
    assert(last.V3dJob.RclEnd == 0x20f30010);
    assert(Submit(0x21650000, 0x21650000, 0x21651000, 0x216511ed) == STATUS_INVALID_PARAMETER);
    assert(Submit(0x21650000, 0x216501ed, 0x21651000, 0x21651000) == STATUS_INVALID_PARAMETER);
    assert(queued == 3);
    assert(!adapter.Access && !adapter.QueueDepth && !device.Children && adapter.DrainEvent == 3);
    adapter.Access = -1;
    assert(Submit(0x21650000, 0x216501ed, 0x21651000, 0x216511ed) == STATUS_DEVICE_NOT_READY);
    assert(adapter.Access == -1 && IsListEmpty(&adapter.Pending) && queued == 3 && !device.Children);
    adapter.Access = 0;
    V3D42_PACKET copy = {.Device = &device, .Fence = 9, .CommandPage = 4096,
                        .Copy = {.Magic = V3D42_COPY_MAGIC, .DstSpace = V3d42CopyToAperture}};
    V3D42_CONTEXT physical = {V3D42_CONTEXT_MAGIC, FALSE, &device, RPI5VC4_NODE_3D};
    DXGKARG_SUBMITCOMMAND a = {
        .hContext = &physical, .SubmissionFenceId = 9, .DmaBufferSegmentId = 1,
        .DmaBufferSubmissionEndOffset = sizeof(UINT), .DmaBufferSize = 4096,
        .pDmaBufferPrivateData = &copy, .DmaBufferPrivateDataSubmissionEndOffset = sizeof(copy),
        .DmaBufferPrivateDataSize = sizeof(copy), .DmaBufferPhysicalAddress = {4096},
        .Flags = {.Present = TRUE}
    };
    irql = DISPATCH_LEVEL;
    assert(V3dSubmit(&adapter, &a) == STATUS_SUCCESS && device.Children == 1 && adapter.Access == 1);
    V3D42_PENDING *P = CONTAINING_RECORD(RemoveHeadList(&adapter.Pending), V3D42_PENDING, Link);
    assert(!memcmp(&P->Packet, &copy, sizeof(copy)) && !P->Bin.Submitted);
    InsertTailList(&adapter.FreePackets, &P->Link);
    --device.Children; --adapter.Access; --adapter.QueueDepth; adapter.Draining = FALSE;
    copy.Copy.Magic = 0x4a323456;
    assert(V3dSubmit(&adapter, &a) == STATUS_INVALID_PARAMETER);
    copy.Copy.Magic = V3D42_COPY_MAGIC;
    a.Flags.Present = FALSE;
    assert(V3dSubmit(&adapter, &a) == STATUS_INVALID_PARAMETER);
    assert(!device.Children && !adapter.Access && IsListEmpty(&adapter.Pending));
    return 0;
}
"""

with tempfile.TemporaryDirectory(dir=Path.cwd()) as temp:
    exe = Path(temp) / "virtual-test"
    subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-Wno-multichar",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-g",
                    "-I", str(args.root / "drivers/directx/rpi4v3d"),
                    "-x", "c", "-", "-o", str(exe)],
                   input=fixture + render + physical_device + physical_submit + queue + submit + cases,
                   text=True, check=True)
    subprocess.run([str(exe)], check=True)
print("v3d42 virtual: pass")
