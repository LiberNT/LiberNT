# PROJECT:     LiberNT graphics host tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Check that only an uncertain V3D 4.2 job result takes the whole adapter out of service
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
start = source.index("NativeDone:\n", source.index("V3dExecute(V3D42_ADAPTER *A,"))
end = source.index("\n}\n", start)
tail = source[start:end]

fixture = r"""
#include <assert.h>
#include <string.h>
typedef int BOOLEAN, NTSTATUS, LONG;
typedef unsigned UINT, ULONG;
typedef long long LONGLONG;
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER;
#define TRUE 1
#define FALSE 0
#define MAXULONG (~0u)
#define NT_SUCCESS(s) ((s) >= 0)
#define NT_ASSERT assert
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define RtlZeroMemory(p, n) memset((p), 0, (n))
typedef enum { Ct1Complete, Ct1Rejected, Ct1Uncertain = 3 } CT1_RESULT;
enum { Ct1Mmu = 0x1200, Ct1Faults = (1u << 27) | (1u << 20) | (1u << 12) };
enum { Ct1IrqStatus = 0x50, Ct1Bfc = 0x134, Ct1Rfc = 0x138, Ct1Pcs = 0x130, Ct1Cs0Current = 0x110,
       Ct1Cs0End = 0x108, Ct1Cs1Current = 0x114, Ct1Cs1End = 0x10c, Ct1Bpos = 0x30c };
typedef struct { unsigned Va, ChunkBytes, Chunks, Used; } CT1_OVERFLOW;
typedef struct { unsigned Overflow; } CT1_BIN;
static unsigned releases;
static void V3d42ReleaseOverflow(CT1_OVERFLOW *Pool, unsigned *Owner)
{
    assert(!(*Owner & ~Pool->Used));
    Pool->Used &= ~*Owner;
    *Owner = 0;
    ++releases;
}
enum { DXGK_INTERRUPT_DMA_COMPLETED = 3, DXGK_INTERRUPT_DMA_PAGE_FAULTED = 9 };
enum { DXGK_PAGE_FAULT_WRITE = 1, DXGK_PAGE_FAULT_ADAPTER_RESET_REQUIRED = 4 };
typedef struct
{
    UINT InterruptType;
    union
    {
        struct { UINT SubmissionFenceId, NodeOrdinal; } DmaCompleted;
        struct
        {
            UINT FaultedFenceId, NodeOrdinal, PageFaultFlags;
            unsigned long long FaultedVirtualAddress;
            struct { UINT IsDeviceSpecificCode:1; UINT DeviceSpecificCode; } FaultErrorCode;
        } DmaPageFaulted;
    };
} NOTIFY;
typedef struct { NOTIFY Notify; } V3D42_EXECUTION;
typedef BOOLEAN (*SYNC_ROUTINE)(void *);
typedef struct
{
    LONG Faulted;
    BOOLEAN Quarantined;
    void *NativeHold[4];
    UINT NativeHolds;
    int NativeMutex;
    CT1_OVERFLOW Overflow;
    struct
    {
        NTSTATUS (*DxgkCbSynchronizeExecution)(void *, SYNC_ROUTINE, void *, ULONG, BOOLEAN *);
        void *DeviceHandle;
    } Interface;
} V3D42_ADAPTER;
typedef struct { V3D42_ADAPTER *Adapter; LONG Children; } V3D42_DEVICE;
typedef struct { UINT Fence, Node; } V3D42_PACKET;

static unsigned printed, notified, mmu, sync_fails;
static NOTIFY last;
static LONG InterlockedExchange(LONG *p, LONG v) { LONG o = *p; *p = v; return o; }
static LONG InterlockedDecrement(LONG *p) { return --*p; }
static void KeReleaseMutex(int *m, BOOLEAN wait) { assert(!wait && *m == 1); *m = 0; }
#define DbgPrint(...) (++printed)
static ULONG V3dRead(V3D42_EXECUTION *X, int core, unsigned reg)
{
    (void)X;
    return core ? 0x1000u + reg : reg == Ct1Mmu ? mmu : 0xdead000u;
}
static BOOLEAN V3dNotify(void *Context) { last = ((V3D42_EXECUTION *)Context)->Notify; ++notified; return TRUE; }
static NTSTATUS Sync(void *handle, SYNC_ROUTINE routine, void *context, ULONG message, BOOLEAN *done)
{
    assert(handle == &notified && !message);
    if (sync_fails) return -1;
    *done = routine(context);
    return 0;
}

static CT1_BIN Bin;

static void Run(V3D42_ADAPTER *A, V3D42_DEVICE *Device, CT1_RESULT Result, BOOLEAN WasBinned)
{
    V3D42_EXECUTION X = {0};
    V3D42_PACKET Packet = {7, 1};
    CT1_BIN *Binned = &Bin;
    NTSTATUS Status;
    BOOLEAN Notified = FALSE;
    A->NativeMutex = 1;
    goto NativeDone;
"""

cases = r"""
}

static void Setup(V3D42_ADAPTER *A, V3D42_DEVICE *D)
{
    memset(A, 0, sizeof(*A));
    A->Interface.DxgkCbSynchronizeExecution = Sync;
    A->Interface.DeviceHandle = &notified;
    D->Adapter = A;
    D->Children = 2;
    printed = notified = mmu = sync_fails = releases = 0;
    memset(&last, 0, sizeof(last));
    A->Overflow.Used = 7;
    Bin.Overflow = 3;
}

int main(void)
{
    V3D42_ADAPTER A;
    V3D42_DEVICE D;
    {
        CT1_RESULT R = Ct1Rejected;
        Setup(&A, &D);
        Run(&A, &D, R, FALSE);
        assert(!A.Faulted && !A.Quarantined && !A.NativeHolds && D.Children == 1 && !A.NativeMutex);
        assert(notified == 1 && printed == 1);
        assert(releases == 1 && !Bin.Overflow && A.Overflow.Used == 4);
        assert(last.InterruptType == DXGK_INTERRUPT_DMA_PAGE_FAULTED && last.DmaPageFaulted.FaultedFenceId == 7 &&
               last.DmaPageFaulted.NodeOrdinal == 1 && !last.DmaPageFaulted.PageFaultFlags &&
               last.DmaPageFaulted.FaultErrorCode.IsDeviceSpecificCode &&
               last.DmaPageFaulted.FaultErrorCode.DeviceSpecificCode == (UINT)R);
        Run(&A, &D, Ct1Complete, FALSE);
        assert(!A.Faulted && D.Children == 0 && notified == 2 && printed == 1);
        assert(last.InterruptType == DXGK_INTERRUPT_DMA_COMPLETED && last.DmaCompleted.SubmissionFenceId == 7 &&
               last.DmaCompleted.NodeOrdinal == 1);
    }

    Setup(&A, &D);
    Run(&A, &D, Ct1Uncertain, FALSE);
    assert(A.Faulted == 1 && A.Quarantined && A.NativeHolds == 1 && A.NativeHold[0] == &D && D.Children == 2);
    assert(printed == 2 && last.InterruptType == DXGK_INTERRUPT_DMA_PAGE_FAULTED &&
           last.DmaPageFaulted.PageFaultFlags == DXGK_PAGE_FAULT_ADAPTER_RESET_REQUIRED);
    assert(!releases && Bin.Overflow == 3 && A.Overflow.Used == 7);
    Run(&A, &D, Ct1Uncertain, FALSE);
    assert(A.NativeHolds == 2 && printed == 3);

    Setup(&A, &D);
    mmu = 1u << 12;
    Run(&A, &D, Ct1Rejected, TRUE);
    assert(A.Faulted == 1 && A.Quarantined && A.NativeHolds == 1 && D.Children == 2);
    assert(!releases && Bin.Overflow == 3);
    assert(last.DmaPageFaulted.PageFaultFlags == (DXGK_PAGE_FAULT_ADAPTER_RESET_REQUIRED | DXGK_PAGE_FAULT_WRITE) &&
           last.DmaPageFaulted.FaultedVirtualAddress == 0xdead000u);

    Setup(&A, &D);
    sync_fails = 1;
    Run(&A, &D, Ct1Rejected, FALSE);
    assert(A.Faulted == 1 && !A.Quarantined && !notified && D.Children == 1);
    Setup(&A, &D);
    sync_fails = 1;
    Run(&A, &D, Ct1Complete, FALSE);
    assert(A.Faulted == 1 && !notified && !printed);
    return 0;
}
"""

with tempfile.TemporaryDirectory(dir=Path.cwd()) as temp:
    exe = Path(temp) / "fault-test"
    subprocess.run([args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                    "-x", "c", "-", "-o", str(exe)], input=fixture + tail + cases, text=True, check=True)
    subprocess.run([str(exe)], check=True)
