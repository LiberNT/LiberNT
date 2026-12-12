# PROJECT:     LiberNT graphics host tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Exercise vc4kmt discovery and adapter handle ownership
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
start = source.index("static BOOL\nVc4KmtIsV3d42Adapter(")
end = source.index("\nNTSTATUS\nvc4kmt_open(", start)
present = source[source.index("NTSTATUS\nvc4kmt_primary_present("):source.index("VOID\nvc4kmt_primary_invalidate(")]
fixture = r"""
#include <assert.h>
#include <wchar.h>
#include <string.h>
typedef unsigned UINT, ULONG, D3DKMT_HANDLE;
typedef unsigned long long ULONGLONG;
#include <libernt/rpi4v3d_umd.h>
typedef int NTSTATUS;
typedef int BOOL;
#define STATUS_SUCCESS 0
#define STATUS_NOT_SUPPORTED (-1)
#define NT_SUCCESS(x) ((x) >= 0)
#define KMTQAITYPE_UMDRIVERPRIVATE 7
#define _In_
#define STATUS_INVALID_PARAMETER (-2)
#define STATUS_INVALID_DEVICE_STATE (-3)
#define MAXLONG 0x7fffffffu
#define RtlZeroMemory(address, size) memset(address, 0, size)
enum { RPI5VC4_NODE_3D, RPI5VC4_NODE_TFU, D3DDDI_FLIPINTERVAL_IMMEDIATE = 0 };
typedef void *HWND;
typedef struct { unsigned Fake, hContext[2], hDevice, hPrimaryAllocation, PrimaryGpuVa, PrimaryWidth, PrimaryHeight; } VC4KMT_DEVICE;
typedef struct { unsigned hDevice, hContext, hSource, VidPnSourceId, FlipInterval; HWND hWindow;
                 struct { int left, top, right, bottom; } SrcRect, DstRect;
                 struct { unsigned Flip, SrcRectValid, DstRectValid, RestrictVidPnSource; } Flags; } D3DKMT_PRESENT;
static unsigned presented_context;
static int D3DKMTPresent(D3DKMT_PRESENT *args) {
    assert(args->hDevice == 2 && args->hSource == 3 && args->Flags.Flip && !args->FlipInterval);
    assert(args->SrcRect.right == 16 && args->DstRect.bottom == 32);
    presented_context = args->hContext; return 0;
}
typedef struct { wchar_t DeviceName[32]; unsigned hAdapter; } D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME;
typedef struct { unsigned hAdapter, NumOfSources; } D3DKMT_ADAPTERINFO;
typedef struct { unsigned NumAdapters; D3DKMT_ADAPTERINFO Adapters[4]; } D3DKMT_ENUMADAPTERS;
typedef struct { unsigned hAdapter; } D3DKMT_CLOSEADAPTER;
typedef struct { unsigned hAdapter, Type; void *pPrivateDriverData; unsigned PrivateDriverDataSize; } D3DKMT_QUERYADAPTERINFO;
static unsigned pi5, no_display, bad_version, enumerated, open_handles, queried, display_capable, display_pi4;
static int D3DKMTOpenAdapterFromGdiDisplayName(D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *d) {
    assert(!wcscmp(d->DeviceName, L"\\\\.\\DISPLAY1"));
    if (no_display) return -1;
    d->hAdapter = 1; open_handles |= 1u << 1; return 0;
}
static int Vc4KmtIsOwnAdapter(unsigned h) { assert(h == 1); return pi5; }
static int D3DKMTEnumAdapters(D3DKMT_ENUMADAPTERS *a) {
    ++enumerated; a->NumAdapters = 4;
    for (unsigned i = 0; i < 4; ++i) {
        a->Adapters[i] = (D3DKMT_ADAPTERINFO){i+2, i == 0 || (display_capable && i == 2)};
        open_handles |= 1u << (i+2);
    }
    return 0;
}
static int D3DKMTCloseAdapter(D3DKMT_CLOSEADAPTER *c) {
    assert(open_handles & (1u << c->hAdapter)); open_handles ^= 1u << c->hAdapter; return 0;
}
static int D3DKMTQueryAdapterInfo(D3DKMT_QUERYADAPTERINFO *q) {
    V3D42_CLIENT_ID *id = q->pPrivateDriverData;
    assert(q->Type == KMTQAITYPE_UMDRIVERPRIVATE && q->PrivateDriverDataSize == sizeof(*id));
    assert(id->Signature == V3D42_CLIENT_QUERY && id->Version == V3D42_CLIENT_ABI);
    queried |= 1u << q->hAdapter;
    if (q->hAdapter == 4 || (q->hAdapter == 1 && display_pi4)) {
        id->Signature = V3D42_CLIENT_REPLY; id->Version += bad_version;
    }
    return 0;
}
"""
cases = r"""
int main(void) {
    VC4KMT_DEVICE device = {.hDevice=2, .hPrimaryAllocation=3, .PrimaryGpuVa=4096, .PrimaryWidth=16, .PrimaryHeight=32};
    assert(vc4kmt_primary_present(&device, &device) == STATUS_INVALID_DEVICE_STATE && !presented_context);
    device.hContext[RPI5VC4_NODE_3D] = 4;
    assert(!vc4kmt_primary_present(&device, &device) && presented_context == 4);
    device.hContext[RPI5VC4_NODE_TFU] = 5;
    assert(!vc4kmt_primary_present(&device, &device) && presented_context == 5);
    unsigned handle, gen;
    pi5 = 1;
    assert(!Vc4KmtOpenAdapter(&handle, &gen) && handle == 1 && gen == 71);
    assert(!enumerated && open_handles == (1u << handle));
    open_handles = 0; display_pi4 = 1;
    assert(!Vc4KmtOpenAdapter(&handle, &gen) && handle == 1 && gen == 42);
    assert(!enumerated && open_handles == (1u << handle));
    display_pi4 = 0;
    pi5 = 0;
    for (no_display = 0; no_display < 2; ++no_display) {
        open_handles = queried = 0;
        assert(!Vc4KmtOpenAdapter(&handle, &gen) && handle == 4 && gen == 42);
        assert(open_handles == (1u << handle));
    }
    open_handles = queried = 0; display_capable = 1;
    assert(!Vc4KmtOpenAdapter(&handle, &gen) && handle == 4 && gen == 42);
    assert(open_handles == (1u << handle) && queried == 28);
    open_handles = queried = 0; bad_version = 1;
    assert(Vc4KmtOpenAdapter(&handle, &gen) == STATUS_NOT_SUPPORTED && !handle);
    assert(!open_handles && queried == 60);
    return 0;
}
"""
with tempfile.TemporaryDirectory() as temp:
    main = Path(temp) / "main.c"
    exe = Path(temp) / "test"
    main.write_text(fixture + source[start:end] + present + cases)
    subprocess.run([args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                    "-I", str(args.root / "sdk/include"), str(main), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
    wait = source[source.index("    PollCpu = TimeoutMs != INFINITE;"):source.index("    if (PollCpu)\n")]
    main.write_text(r'''
#include <assert.h>
#include <stddef.h>
typedef unsigned DWORD, UINT;
typedef int BOOL, NTSTATUS;
typedef void *HANDLE;
enum { FALSE, TRUE, WAIT_TIMEOUT = 258, STATUS_IO_TIMEOUT = -3, STATUS_NO_MEMORY = -2, STATUS_UNSUCCESSFUL = -1 };
#define INFINITE (~0u)
#define WAIT_FAILED INFINITE
#define NT_SUCCESS(status) ((status) >= 0)
static unsigned allocated, closed, registered, elapsed, result, complete, wakes;
static int fail_create, register_status;
static unsigned tick, value;
static DWORD GetTickCount(void) { unsigned now = tick; tick += elapsed; return now; }
static HANDLE CreateEventW(void *security, int manual, int set, void *name) {
    assert(!security && !manual && !set && !name); return fail_create ? NULL : &allocated;
}
static void CloseHandle(HANDLE event) { assert(event == &allocated); ++closed; }
static DWORD WaitForSingleObject(HANDLE event, DWORD timeout) {
    assert(event == &allocated && timeout == (elapsed < 5 ? 5-elapsed : 0));
    ++wakes; if (complete) value = 2; return result;
}
typedef struct { int RuntimeCallbacks; struct { unsigned V3dVersion; } Info; } DeviceType;
typedef struct { unsigned *CpuValue; } FenceType;
static int vc4kmt_wait_async_many(DeviceType *device, FenceType *fences, UINT count, HANDLE event) {
    assert(device && fences && count == 1 && event == &allocated); ++registered; return register_status;
}
static int run(DeviceType *Device, DWORD TimeoutMs, unsigned handle) {
    FenceType Fences[] = {{&value}}, *Pending[] = {Fences};
    unsigned Handles[] = {handle}, Values[] = {2};
    UINT FenceIndex, PendingCount = 1, FenceCount = 1;
    DWORD Start; BOOL PollCpu; NTSTATUS Status;
''' + wait + r'''
    return 99;
}
int main(void) {
    DeviceType device = {0, {42}};
    assert(run(&device, 0, 1) == 99 && run(&device, INFINITE, 1) == 99 && run(&device, 5, 0) == 99);
    device.Info.V3dVersion = 71; assert(run(&device, 5, 1) == 99); device.Info.V3dVersion = 42;
    device.RuntimeCallbacks = 1; assert(run(&device, 5, 1) == 99); device.RuntimeCallbacks = 0;
    fail_create = 1; assert(run(&device, 5, 1) == STATUS_NO_MEMORY && !registered && !closed); fail_create = 0;
    register_status = -7; assert(run(&device, 5, 1) == -7 && closed == 1 && !wakes); register_status = 0;
    elapsed = 2; assert(run(&device, 5, 1) == STATUS_UNSUCCESSFUL);
    elapsed = 7; result = WAIT_TIMEOUT; assert(run(&device, 5, 1) == STATUS_IO_TIMEOUT);
    complete = 1; assert(!run(&device, 5, 1));
    value = 0; result = 0; elapsed = 1; tick = ~0u; assert(!run(&device, 5, 1));
    result = WAIT_FAILED; assert(run(&device, 5, 1) == STATUS_UNSUCCESSFUL);
    assert(wakes == 5 && registered == 6 && closed == registered);
}
''')
    subprocess.run([args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", str(main), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
