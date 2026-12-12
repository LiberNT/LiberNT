# PROJECT:     LiberNT graphics host tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Pin vc4kmt virtual submission when the fence signal fails after the submit was accepted
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
source = (args.root / "sdk/lib/vc4kmt/vc4kmt.c").read_text()
submit = source[source.index("static NTSTATUS\nVc4KmtSignalFromGpu("):
                source.index("static NTSTATUS\nVc4KmtSubmitPacket(")]
wait = source[source.index("static NTSTATUS\nVc4KmtCollectPendingFences("):
              source.index("NTSTATUS\nvc4kmt_wait_async(")]
fixture = r"""
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
typedef uint32_t ULONG, UINT, DWORD, D3DKMT_HANDLE;
typedef uint64_t ULONGLONG, UINT64, D3DGPU_VIRTUAL_ADDRESS;
typedef uintptr_t ULONG_PTR;
typedef int32_t NTSTATUS, HRESULT, LONG;
typedef int BOOL;
typedef void VOID, *HANDLE;
typedef struct { int32_t left, top, right, bottom; } RECT;
#define _WINDEF_
#define C_ASSERT(e) _Static_assert((e), #e)
#define FIELD_OFFSET offsetof
#include <libernt/rpi5vc4_umd.h>
#include <libernt/v3d_dma.h>
#define _In_
#define _Out_
#define _In_reads_(n)
#define _In_reads_opt_(n)
#define _Out_writes_(n)
#define TRUE 1
#define FALSE 0
#define INFINITE 0xffffffffu
#define WAIT_FAILED 0xffffffffu
#define WAIT_TIMEOUT 258u
#define MAXULONGLONG UINT64_MAX
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_DEVICE_BUSY ((NTSTATUS)0x80000011)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_INTERNAL_ERROR ((NTSTATUS)0xC00000E5)
#define STATUS_INVALID_DEVICE_STATE ((NTSTATUS)0xC0000184)
#define STATUS_IO_TIMEOUT ((NTSTATUS)0xC00000B5)
#define STATUS_INTEGER_OVERFLOW ((NTSTATUS)0xC0000095)
#define STATUS_DEVICE_REMOVED ((NTSTATUS)0xC00002B6)
#define D3DDDI_MAX_OBJECT_WAITED_ON 32
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define MemoryBarrier() ((void)0)
#define VC4KMT_DMA_OP_V3D_JOB RPI5VC4_DMA_OP_V3D_JOB
#define VC4KMT_DMA_OP_TFU_JOB RPI5VC4_DMA_OP_TFU_JOB
typedef RPI5VC4_DMA_PACKET VC4KMT_DMA_PACKET;
typedef struct { D3DKMT_HANDLE hAllocation; ULONG Flags; } VC4KMT_RESOURCE;
typedef struct { D3DKMT_HANDLE hSyncObject; UINT64 Value; volatile const UINT64 *CpuValue; } VC4KMT_FENCE;
typedef struct { D3DGPU_VIRTUAL_ADDRESS Commands; UINT CommandLength; UINT BroadcastContextCount;
                 HANDLE BroadcastContext[8]; VOID *pPrivateDriverData; UINT PrivateDriverDataSize; } D3DDDICB_SUBMITCOMMAND;
typedef struct { D3DGPU_VIRTUAL_ADDRESS Commands; UINT CommandLength; UINT BroadcastContextCount;
                 D3DKMT_HANDLE BroadcastContext[8]; VOID *pPrivateDriverData; UINT PrivateDriverDataSize; } D3DKMT_SUBMITCOMMAND;
typedef struct { HANDLE hContext; UINT ObjectCount; const D3DKMT_HANDLE *ObjectHandleArray;
                 const UINT64 *MonitoredFenceValueArray; } D3DDDICB_SIGNALSYNCHRONIZATIONOBJECTFROMGPU;
typedef struct { D3DKMT_HANDLE hContext; UINT ObjectCount; const D3DKMT_HANDLE *ObjectHandleArray;
                 const UINT64 *MonitoredFenceValueArray; } D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU;
typedef struct { UINT ObjectCount; const D3DKMT_HANDLE *ObjectHandleArray; const UINT64 *FenceValueArray;
                 HANDLE hAsyncEvent; } D3DDDICB_WAITFORSYNCHRONIZATIONOBJECTFROMCPU;
typedef struct { D3DKMT_HANDLE hDevice; UINT ObjectCount; const D3DKMT_HANDLE *ObjectHandleArray;
                 const UINT64 *FenceValueArray; HANDLE hAsyncEvent; } D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU;
typedef struct {
    D3DKMT_HANDLE hDevice, hContext[RPI5VC4_GPU_NODE_COUNT], hFence[RPI5VC4_GPU_NODE_COUNT];
    volatile UINT64 *FenceCpuValue[RPI5VC4_GPU_NODE_COUNT];
    RPI5VC4_ESCAPE_INFO Info;
    UINT64 NextFenceValue[RPI5VC4_GPU_NODE_COUNT], UnsignaledFenceValue[RPI5VC4_GPU_NODE_COUNT];
    BOOL Fake, RuntimeCallbacks;
    HANDLE RuntimeDevice;
    struct {
        HRESULT (*pfnSubmitCommandCb)(HANDLE, const D3DDDICB_SUBMITCOMMAND *);
        HRESULT (*pfnSignalSynchronizationObjectFromGpuCb)(HANDLE, const D3DDDICB_SIGNALSYNCHRONIZATIONOBJECTFROMGPU *);
        HRESULT (*pfnWaitForSynchronizationObjectFromCpuCb)(HANDLE, const D3DDDICB_WAITFORSYNCHRONIZATIONOBJECTFROMCPU *);
    } Callbacks;
} VC4KMT_DEVICE;

enum { MaxScript = 16 };
static NTSTATUS submit_script[MaxScript], signal_script[MaxScript];
static unsigned submit_next, signal_next, submit_attempts, signal_attempts, wait_calls, cleans, sleeps;
static unsigned accepted;
static D3DGPU_VIRTUAL_ADDRESS accepted_commands[MaxScript];
static UINT64 queued_signal;
static UINT64 queued_after[MaxScript];
static UINT64 cpu_fence;
static UINT64 waited_value;

static NTSTATUS take(NTSTATUS *script, unsigned *next) { return *next < MaxScript ? script[(*next)++] : STATUS_SUCCESS; }
static void script(NTSTATUS *s, unsigned *next, unsigned count, const NTSTATUS *values)
{ memset(s, 0, sizeof(NTSTATUS) * MaxScript); memcpy(s, values, count * sizeof(*values)); *next = 0; }
static NTSTATUS Vc4KmtCallbackStatus(HRESULT r) { return r; }
static void Sleep(DWORD ms) { (void)ms; ++sleeps; }
static DWORD GetTickCount(void) { return 0; }
static HANDLE CreateEventW(void *a, BOOL m, BOOL s, void *n) { (void)a; (void)m; (void)s; (void)n; assert(0); return NULL; }
static DWORD WaitForSingleObject(HANDLE h, DWORD t) { (void)h; (void)t; assert(0); return WAIT_FAILED; }
static BOOL CloseHandle(HANDLE h) { (void)h; return TRUE; }
static NTSTATUS vc4kmt_wait_async_many(VC4KMT_DEVICE *d, const VC4KMT_FENCE *f, UINT c, HANDLE e)
{ (void)d; (void)f; (void)c; (void)e; assert(0); return STATUS_UNSUCCESSFUL; }
static NTSTATUS Vc4KmtCleanSubmitResources(VC4KMT_DEVICE *d, const VC4KMT_RESOURCE *r, UINT n, BOOL *barrier)
{ (void)d; (void)r; (void)n; ++cleans; *barrier = FALSE; return STATUS_SUCCESS; }

static NTSTATUS accept_submit(D3DGPU_VIRTUAL_ADDRESS commands)
{
    ++submit_attempts;
    NTSTATUS status = take(submit_script, &submit_next);
    if (NT_SUCCESS(status)) { queued_after[accepted] = queued_signal; accepted_commands[accepted++] = commands; }
    return status;
}
static NTSTATUS queue_signal(UINT count, const D3DKMT_HANDLE *objects, const UINT64 *values)
{
    ++signal_attempts;
    assert(count == 1 && *objects == 0x40);
    NTSTATUS status = take(signal_script, &signal_next);
    if (NT_SUCCESS(status)) {
        assert(*values > queued_signal && *values <= accepted);
        queued_signal = *values;
    }
    return status;
}
static NTSTATUS D3DKMTSubmitCommand(const D3DKMT_SUBMITCOMMAND *s)
{ assert(s->BroadcastContextCount == 1 && s->BroadcastContext[0] == 0x30); return accept_submit(s->Commands); }
static NTSTATUS D3DKMTSignalSynchronizationObjectFromGpu(const D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU *s)
{ assert(s->hContext == 0x30); return queue_signal(s->ObjectCount, s->ObjectHandleArray, s->MonitoredFenceValueArray); }
static HRESULT submit_cb(HANDLE d, const D3DDDICB_SUBMITCOMMAND *s)
{ assert(d == (HANDLE)7 && s->BroadcastContext[0] == (HANDLE)0x30); return accept_submit(s->Commands); }
static HRESULT signal_cb(HANDLE d, const D3DDDICB_SIGNALSYNCHRONIZATIONOBJECTFROMGPU *s)
{ assert(d == (HANDLE)7 && s->hContext == (HANDLE)0x30); return queue_signal(s->ObjectCount, s->ObjectHandleArray, s->MonitoredFenceValueArray); }
static NTSTATUS wait_value(UINT count, const D3DKMT_HANDLE *objects, const UINT64 *values)
{
    ++wait_calls;
    assert(count == 1 && *objects == 0x40);
    waited_value = *values;
    if (queued_signal < *values) return STATUS_IO_TIMEOUT;
    cpu_fence = queued_signal;
    return STATUS_SUCCESS;
}
static NTSTATUS D3DKMTWaitForSynchronizationObjectFromCpu(const D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU *w)
{ assert(w->hDevice == 0x20 && !w->hAsyncEvent); return wait_value(w->ObjectCount, w->ObjectHandleArray, w->FenceValueArray); }
static HRESULT wait_cb(HANDLE d, const D3DDDICB_WAITFORSYNCHRONIZATIONOBJECTFROMCPU *w)
{ assert(d == (HANDLE)7 && !w->hAsyncEvent); return wait_value(w->ObjectCount, w->ObjectHandleArray, w->FenceValueArray); }
"""
test = r"""
static VC4KMT_DEVICE device;
static VC4KMT_DMA_PACKET job(ULONG bcl)
{
    VC4KMT_DMA_PACKET p = {0};
    p.Magic = RPI5VC4_DMA_PACKET_MAGIC; p.Op = RPI5VC4_DMA_OP_V3D_JOB; p.Length = sizeof(p);
    p.V3dJob.BclStart = bcl; p.V3dJob.BclEnd = bcl + 0x40; p.V3dJob.RclStart = bcl + 0x1000; p.V3dJob.RclEnd = bcl + 0x1040;
    return p;
}
static NTSTATUS submit(ULONG bcl, VC4KMT_FENCE *fence)
{
    VC4KMT_DMA_PACKET p = job(bcl);
    memset(fence, 0x5a, sizeof(*fence));
    return Vc4KmtSubmitVirtualPacket(&device, &p, NULL, 0, RPI5VC4_NODE_3D, fence);
}
static void reset(BOOL callbacks)
{
    memset(&device, 0, sizeof(device));
    device.hDevice = 0x20;
    device.hContext[RPI5VC4_NODE_3D] = 0x30;
    device.hFence[RPI5VC4_NODE_3D] = 0x40;
    device.FenceCpuValue[RPI5VC4_NODE_3D] = &cpu_fence;
    device.Info.V3dVersion = 42;
    device.RuntimeCallbacks = callbacks;
    device.RuntimeDevice = (HANDLE)7;
    device.Callbacks.pfnSubmitCommandCb = submit_cb;
    device.Callbacks.pfnSignalSynchronizationObjectFromGpuCb = signal_cb;
    device.Callbacks.pfnWaitForSynchronizationObjectFromCpuCb = wait_cb;
    submit_attempts = signal_attempts = wait_calls = cleans = sleeps = accepted = 0;
    queued_signal = cpu_fence = waited_value = 0;
    memset(queued_after, 0, sizeof(queued_after));
    script(submit_script, &submit_next, 0, NULL);
    script(signal_script, &signal_next, 0, NULL);
}
static int fence_done(const VC4KMT_FENCE *f) { return *f->CpuValue >= f->Value; }

int main(void)
{
    for (BOOL callbacks = FALSE; callbacks <= TRUE; ++callbacks) {
        VC4KMT_FENCE first, second, again;
        reset(callbacks);

        const NTSTATUS lost[] = {STATUS_NO_MEMORY, STATUS_NO_MEMORY, STATUS_NO_MEMORY};
        script(signal_script, &signal_next, 3, lost);
        assert(submit(0x100000, &first) == STATUS_SUCCESS);
        assert(accepted == 1 && accepted_commands[0] == 0x100000 && signal_attempts == 1 && !queued_signal);
        assert(first.hSyncObject == 0x40 && first.Value == 1 && first.CpuValue == &cpu_fence && !fence_done(&first));
        assert(device.NextFenceValue[RPI5VC4_NODE_3D] == 1 && device.UnsignaledFenceValue[RPI5VC4_NODE_3D] == 1);

        assert(submit(0x200000, &second) == STATUS_NO_MEMORY);
        assert(accepted == 1 && submit_attempts == 1 && signal_attempts == 2 && cleans == 1);
        assert(device.NextFenceValue[RPI5VC4_NODE_3D] == 1 && device.UnsignaledFenceValue[RPI5VC4_NODE_3D] == 1);

        assert(vc4kmt_wait_many(&device, &first, 1, 0) == STATUS_NO_MEMORY);
        assert(signal_attempts == 3 && !wait_calls && !fence_done(&first) && device.UnsignaledFenceValue[RPI5VC4_NODE_3D] == 1);

        assert(vc4kmt_wait_many(&device, &first, 1, INFINITE) == STATUS_SUCCESS);
        assert(signal_attempts == 4 && queued_signal == 1 && wait_calls == 1 && waited_value == 1 && fence_done(&first));
        assert(!device.UnsignaledFenceValue[RPI5VC4_NODE_3D] && accepted == 1);

        assert(submit(0x200000, &second) == STATUS_SUCCESS && second.Value == 2);
        assert(accepted == 2 && accepted_commands[1] == 0x200000 && queued_after[1] == 1);
        assert(signal_attempts == 5 && queued_signal == 2);

        script(signal_script, &signal_next, 1, lost);
        assert(submit(0x300000, &again) == STATUS_SUCCESS && again.Value == 3 && accepted == 3);
        const NTSTATUS recovered[] = {STATUS_SUCCESS};
        script(signal_script, &signal_next, 1, recovered);
        assert(vc4kmt_wait_many(&device, &second, 1, INFINITE) == STATUS_SUCCESS);
        assert(signal_attempts == 6 && queued_signal == 2 && device.UnsignaledFenceValue[RPI5VC4_NODE_3D] == 3);
        assert(submit(0x400000, &again) == STATUS_SUCCESS && again.Value == 4 && accepted == 4);
        assert(queued_after[3] == 3 && signal_attempts == 8 && queued_signal == 4);

        const NTSTATUS busy[] = {STATUS_DEVICE_BUSY, STATUS_DEVICE_BUSY, STATUS_SUCCESS};
        script(submit_script, &submit_next, 3, busy);
        assert(submit(0x500000, &again) == STATUS_SUCCESS && again.Value == 5);
        assert(accepted == 5 && submit_attempts == 7 && sleeps == 2 && queued_signal == 5);

        const NTSTATUS rejected[] = {STATUS_INVALID_PARAMETER};
        script(submit_script, &submit_next, 1, rejected);
        assert(submit(0x600000, &again) == STATUS_INVALID_PARAMETER);
        assert(accepted == 5 && signal_attempts == 9 && device.NextFenceValue[RPI5VC4_NODE_3D] == 5);
        assert(!device.UnsignaledFenceValue[RPI5VC4_NODE_3D]);

        device.NextFenceValue[RPI5VC4_NODE_3D] = MAXULONGLONG;
        assert(submit(0x700000, &again) == STATUS_INTEGER_OVERFLOW);
        assert(accepted == 5 && submit_attempts == 8 && cleans == 6 && signal_attempts == 9);
    }
    return 0;
}
"""
with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "submit-test"
    subprocess.run([args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-I", str(args.root / "sdk/include"), "-x", "c", "-", "-o", str(exe)],
                   input=fixture + submit + wait + test, text=True, check=True)
    subprocess.run([str(exe)], check=True)
