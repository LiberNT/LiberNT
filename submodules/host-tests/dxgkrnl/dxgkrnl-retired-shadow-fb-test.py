#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A shadow framebuffer that a map replaces is freed only after its last mapping is unmapped
# COPYRIGHT:   Copyright 2026 LiberNT
#
# The IOCTL_VIDEO_MAP_VIDEO_MEMORY and IOCTL_VIDEO_UNMAP_VIDEO_MEMORY cases come from DxgkpDisplayDispatch
# (display.c). A map whose size differs from the current framebuffer replaces it, as win32k does for a PDEV
# of a new display mode while an old PDEV still has its surface mapped. Every framebuffer a PDEV still maps
# must stay allocated until that PDEV unmaps it, however many replacements came in between.
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'drivers/directx/dxgkrnl/display.c').read_text(encoding='latin-1')
start = source.index('\nDxgkpDisplayDispatch(\n')
body = source[start:source.index('\n}\n', start)]


def helper():
    match = re.search(r'(?ms)^static\nBOOLEAN\nDxgkpUnmapRetiredShadowFbLocked\(.*?^}\n', source)
    return match.group(0) if match else ''


def case(name):
    match = re.search(r'(?ms)^        case ' + name + r':\n        \{\n.*?^        \}\n', body)
    if not match:
        raise SystemExit('the %s case of DxgkpDisplayDispatch was not found' % name)
    return match.group(0)


fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define VOID void
#define TRUE 1
#define FALSE 0
#define MAXULONG 0xFFFFFFFFUL
#define Executive 0
#define KernelMode 0
#define NonPagedPool 0
#define TAG_DXGK_DISPLAY 0
#define DXGKRNL_TRACE(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INVALID_BUFFER_SIZE ((NTSTATUS)0xC0000206)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_DEVICE_NOT_READY ((NTSTATUS)0xC00000A3)
#define IOCTL_VIDEO_MAP_VIDEO_MEMORY 0x230458
#define IOCTL_VIDEO_UNMAP_VIDEO_MEMORY 0x23045C
#define InterlockedIncrement(p) __sync_add_and_fetch((p), 1)
#define InterlockedDecrement(p) __sync_sub_and_fetch((p), 1)
#define InterlockedCompareExchange(p, x, c) __sync_val_compare_and_swap((p), (c), (x))
#define NOTHING
#define _In_
#define _Inout_
typedef uint8_t BOOLEAN;
typedef uint32_t ULONG;
typedef int32_t LONG, NTSTATUS;
typedef void *PVOID;
typedef struct { int Count; } KMUTEX;
typedef struct { PVOID RequestedVirtualAddress; } VIDEO_MEMORY, *PVIDEO_MEMORY;
typedef struct { PVOID VideoRamBase; ULONG VideoRamLength; PVOID FrameBufferBase; ULONG FrameBufferLength; } VIDEO_MEMORY_INFORMATION, *PVIDEO_MEMORY_INFORMATION;
typedef struct { struct { PVOID SystemBuffer; } AssociatedIrp; } IRP, *PIRP;
typedef struct { struct { struct { ULONG InputBufferLength, OutputBufferLength, IoControlCode; } DeviceIoControl; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { BOOLEAN IsDisplayOnlyDriver; } MINIPORT_CONTEXT;
typedef struct _DXGKP_RETIRED_SHADOW_FB {
    struct _DXGKP_RETIRED_SHADOW_FB *Next;
    PVOID Fb;
    LONG MapCount;
} DXGKP_RETIRED_SHADOW_FB, *PDXGKP_RETIRED_SHADOW_FB;
typedef struct _DXGKRNL_ADAPTER {
    MINIPORT_CONTEXT *MiniportContext;
    KMUTEX SharedPrimaryMutex;
    PVOID ShadowFb, RetiredShadowFb, RetiredShadowAllocationFb;
    PDXGKP_RETIRED_SHADOW_FB RetiredShadowFbs;
    ULONG ShadowFbPitch, ShadowFbSize, CommittedWidth, CommittedHeight;
    BOOLEAN ShadowFbPoolOwned, VidPnCommitted;
    volatile LONG ShadowFbMapCount;
    int Snapshots, Mutating, TimerActive;
} DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct {
    PDXGKRNL_ADAPTER Adapter;
    PVOID ShadowFb;
    ULONG ShadowFbSize, CommittedWidth, CommittedHeight;
    BOOLEAN ShadowFbPoolOwned, VidPnCommitted;
} DXGKRNL_SHARED_SURFACE_SNAPSHOT;
typedef struct { int Unused; } BRIDGE, *PBRIDGE;

static PVOID Freed[32];
static int FreedCount;
static void (*AtTimerStop)(void);
static NTSTATUS KeWaitForSingleObject(KMUTEX *Mutex, int Reason, int Mode, BOOLEAN Alertable, PVOID Timeout) { Mutex->Count++; return STATUS_SUCCESS; }
static LONG KeReleaseMutex(KMUTEX *Mutex, BOOLEAN Wait) { Mutex->Count--; return 0; }
static PVOID ExAllocatePoolZero(int Pool, size_t Size, ULONG Tag) { return calloc(1, Size); }
static void ExFreePoolWithTag(PVOID Block, ULONG Tag) { Freed[FreedCount++] = Block; }
static BOOLEAN DxgkpUnmapRetiredShadowFbLocked(PDXGKRNL_ADAPTER Adapter, PVOID Fb, PVOID *FreeFb);
static BOOLEAN DxgkpDisplayMapDetachedFb(PBRIDGE Bridge, PVOID *Va, ULONG *Size) { return FALSE; }
static BOOLEAN DxgkpDisplayUnmapDetachedFb(PBRIDGE Bridge, PVOID Va) { return FALSE; }
static NTSTATUS DxgkpEnsureSharedDisplaySurfaces(PDXGKRNL_ADAPTER Adapter, ULONG Flags) { return STATUS_SUCCESS; }
static NTSTATUS DxgkpAcquireSharedSurfaceSnapshot(PDXGKRNL_ADAPTER Adapter, DXGKRNL_SHARED_SURFACE_SNAPSHOT *Snapshot)
{
    memset(Snapshot, 0, sizeof(*Snapshot));
    Snapshot->Adapter = Adapter;
    Snapshot->ShadowFb = Adapter->ShadowFb;
    Snapshot->ShadowFbSize = Adapter->ShadowFbSize;
    Snapshot->ShadowFbPoolOwned = Adapter->ShadowFbPoolOwned;
    Snapshot->CommittedWidth = Adapter->CommittedWidth;
    Snapshot->CommittedHeight = Adapter->CommittedHeight;
    Snapshot->VidPnCommitted = Adapter->VidPnCommitted;
    Adapter->Snapshots++;
    return STATUS_SUCCESS;
}
static void DxgkpReleaseSharedSurfaceSnapshot(DXGKRNL_SHARED_SURFACE_SNAPSHOT *Snapshot) { Snapshot->Adapter->Snapshots--; }
static void DxgkpBeginSharedSurfaceMutationLocked(PDXGKRNL_ADAPTER Adapter) { Adapter->Mutating++; }
static void DxgkpEndSharedSurfaceMutationLocked(PDXGKRNL_ADAPTER Adapter) { Adapter->Mutating--; }
static void DxgkpDestroyRetiredShadowLocked(PDXGKRNL_ADAPTER Adapter) { }
static void DxgkpStartPresentTimer(PDXGKRNL_ADAPTER Adapter) { Adapter->TimerActive = 1; }
static void DxgkpStopPresentTimer(PDXGKRNL_ADAPTER Adapter)
{
    void (*Hook)(void) = AtTimerStop;

    /* The timer drains here; another thread runs meanwhile */
    AtTimerStop = NULL;
    if (Hook)
        Hook();
    Adapter->TimerActive = 0;
}

static NTSTATUS Dispatch(PDXGKRNL_ADAPTER Adapter, PBRIDGE Bridge, PIRP Irp, PIO_STACK_LOCATION Stack)
{
    NTSTATUS Status = STATUS_NOT_SUPPORTED;
    ULONG BytesReturned = 0;

    switch (Stack->Parameters.DeviceIoControl.IoControlCode)
    {
'''

harness = r'''
    }
    (void)BytesReturned;
    return Status;
}

static DXGKRNL_ADAPTER Adapter;
static BRIDGE Bridge;
static PVOID Mapped;

static PVOID Map(void)
{
    union { VIDEO_MEMORY In; VIDEO_MEMORY_INFORMATION Out; } Buffer;
    IRP Irp;
    IO_STACK_LOCATION Stack;

    memset(&Buffer, 0, sizeof(Buffer));
    Irp.AssociatedIrp.SystemBuffer = &Buffer;
    memset(&Stack, 0, sizeof(Stack));
    Stack.Parameters.DeviceIoControl.IoControlCode = IOCTL_VIDEO_MAP_VIDEO_MEMORY;
    Stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(VIDEO_MEMORY);
    Stack.Parameters.DeviceIoControl.OutputBufferLength = sizeof(VIDEO_MEMORY_INFORMATION);
    return Dispatch(&Adapter, &Bridge, &Irp, &Stack) == STATUS_SUCCESS ? Buffer.Out.FrameBufferBase : NULL;
}

static void Unmap(PVOID Va)
{
    VIDEO_MEMORY In = { Va };
    IRP Irp;
    IO_STACK_LOCATION Stack;

    Irp.AssociatedIrp.SystemBuffer = &In;
    memset(&Stack, 0, sizeof(Stack));
    Stack.Parameters.DeviceIoControl.IoControlCode = IOCTL_VIDEO_UNMAP_VIDEO_MEMORY;
    Stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(VIDEO_MEMORY);
    Dispatch(&Adapter, &Bridge, &Irp, &Stack);
}

static void NewModeMaps(void)
{
    Adapter.CommittedWidth += 16;
    Mapped = Map();
}

static int Times(PVOID Va)
{
    int i, n = 0;
    for (i = 0; i < FreedCount; i++)
        if (Freed[i] == Va)
            n++;
    return n;
}

static void Reset(void)
{
    memset(&Adapter, 0, sizeof(Adapter));
    Adapter.CommittedWidth = 64;
    Adapter.CommittedHeight = 32;
    Adapter.VidPnCommitted = TRUE;
    FreedCount = 0;
    Mapped = NULL;
    AtTimerStop = NULL;
}

static PVOID MapMode(ULONG Width)
{
    Adapter.CommittedWidth = Width;
    return Map();
}

int main(void)
{
    int Checks = 0, Failures = 0;
    PVOID A, B, C;

#define CHECK(c, w) do { Checks++; if (c) printf("ok   %s\n", w); else { Failures++; printf("FAIL %s\n", w); } } while (0)
    Reset();
    A = MapMode(64);
    B = MapMode(80);
    CHECK(B != A && Times(A) == 0, "a framebuffer replaced while mapped stays allocated until it is unmapped");
    Unmap(A);
    CHECK(Times(A) == 1 && Times(B) == 0 && Adapter.ShadowFb == B, "the unmap of a replaced framebuffer frees it once");

    Reset();
    A = MapMode(64);
    B = MapMode(80);
    C = MapMode(96);
    Unmap(B);
    CHECK(Times(A) == 0 && Times(B) == 1 && Times(C) == 0 && Adapter.ShadowFb == C,
          "a second replacement keeps the first replaced framebuffer while it is still mapped");

    Reset();
    A = MapMode(64);
    MapMode(64);
    B = MapMode(80);
    Unmap(A);
    CHECK(Times(A) == 0 && Adapter.ShadowFb == B,
          "a replaced framebuffer with two mappings stays allocated after the first unmap");

    Reset();
    A = MapMode(64);
    AtTimerStop = NewModeMaps;
    Unmap(A);
    CHECK(Times(A) == 1 && Mapped != NULL && Adapter.ShadowFb == Mapped && Times(Mapped) == 0,
          "a replacement during the last unmap leaves that unmap to free the replaced framebuffer once");
    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''

code = fixture.replace('static NTSTATUS Dispatch(', helper() + 'static NTSTATUS Dispatch(') + case('IOCTL_VIDEO_MAP_VIDEO_MEMORY') + case('IOCTL_VIDEO_UNMAP_VIDEO_MEMORY') + harness
with tempfile.TemporaryDirectory() as temp:
    path = pathlib.Path(temp) / 'test.c'
    binary = pathlib.Path(temp) / 'test'
    path.write_text(code)
    subprocess.run([args.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-o', str(binary), str(path)],
                   check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
