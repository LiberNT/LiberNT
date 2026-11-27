#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     The boot screen leaves the firmware framebuffer's window before a CPU host aperture run is programmed in it
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = pathlib.Path(args.root)
directory = root / 'drivers/directx/dxgkrnl'
adapter = (directory / 'adapter.c').read_text()
vidmm = (directory / 'vidmm.c').read_text()
core = (directory / 'postdisplay_core.h').read_text()
inbv = (root / 'ntos/inbv/display.c').read_text()
failures = 0


def check(condition, what):
    global failures
    if not condition:
        print('FAIL ' + what)
        failures += 1


def extract(source, prefix, name):
    match = re.search(r'(?ms)^' + prefix + r'\n' + name + r'\(.*?^\}\n', source)
    if not match:
        print('FAIL ' + name + ' not found')
        sys.exit(1)
    return match.group(0) + '\n'


run = extract(vidmm, 'static NTSTATUS', 'DxgkpVidMmMapHostApertureRun')
detach_call = 'DxgkDetachBootScreen(Segment->HostApertureBase, PageSize, First, Count)'
program_call = 'DxgkGpuVaMapCpuHostAperture('
check(run.count(detach_call) == 1, 'a host aperture run asks for the boot screen to leave its window once')
check(run.count(program_call) == 1, 'a host aperture run is programmed in one place')
if run.count(detach_call) == 1 and run.count(program_call) == 1:
    between = run[run.index(detach_call):run.index(program_call)]
    check(run.index(detach_call) < run.index(program_call), 'the boot screen leaves before the run is programmed')
    check(re.search(r'if \(NT_SUCCESS\(Status\)\)\s*\{\s*Status = $', between) is not None,
          'a run is not programmed when the boot screen could not leave')

redirect = extract(inbv, r'NTSTATUS\nNTAPI', 'InbvSetVirtualFrameBuffer')
check(re.search(r'InbvAcquireLock\(\);\s*Status = VidSetVirtualFrameBuffer\(Buffer\);\s*InbvReleaseLock\(\);', redirect) is not None,
      'the redirect is made under the lock drawing holds')

fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char BOOLEAN;
typedef unsigned int ULONG;
typedef int LONG;
typedef unsigned long long ULONGLONG;
typedef long long LONGLONG;
typedef int NTSTATUS;
typedef void *PVOID;
typedef void VOID;
typedef size_t SIZE_T;
typedef struct { PVOID Buffer; SIZE_T Size; } INBV_VIRTUAL_FRAME_BUFFER, *PINBV_VIRTUAL_FRAME_BUFFER;
typedef union { LONGLONG QuadPart; } LARGE_INTEGER, PHYSICAL_ADDRESS;
typedef struct { LARGE_INTEGER FrameBufferBase; ULONG FrameBufferSize; } LOADER_PARAMETER_FRAMEBUFFER, *PLOADER_PARAMETER_FRAMEBUFFER;
#define TRUE 1
#define FALSE 0
#define _In_
#define _In_opt_
#define _Out_
#define NTAPI
#define FORCEINLINE static inline
#define CONST const
#define MAXULONGLONG (~0ULL)
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define NT_SUCCESS(Status) ((Status) >= 0)
#define NonPagedPool 0
#define TAG_DXGK_DISPLAY 0
#define PAGED_CODE()
#define DXGKRNL_ERR(...)
#define DXGKRNL_INFO(...)
#define RtlZeroMemory(Destination, Length) memset(Destination, 0, Length)

static int Failures;

static void Check(int Condition, const char *What)
{
    if (!Condition)
    {
        printf("FAIL %s\n", What);
        Failures++;
    }
}

#define ASSERT(Expression) Check(!!(Expression), "assertion " #Expression)

static LONG InterlockedCompareExchange(volatile LONG *Target, LONG Exchange, LONG Comparand)
{
    LONG Old = *Target;
    if (Old == Comparand)
        *Target = Exchange;
    return Old;
}

static LONG InterlockedExchange(volatile LONG *Target, LONG Value)
{
    LONG Old = *Target;
    *Target = Value;
    return Old;
}

static PVOID InterlockedCompareExchangePointer(PVOID *Target, PVOID Exchange, PVOID Comparand)
{
    PVOID Old = *Target;
    if (Old == Comparand)
        *Target = Exchange;
    return Old;
}

static BOOLEAN BootDriver = TRUE;
static BOOLEAN ValidFrameBuffer = TRUE;
static ULONGLONG WindowBase = 0x70000000ULL;
static ULONG WindowBytes = 0x870000;
static int FailAllocations;
static int Allocations;
static int Frees;
static size_t LastAllocationBytes;
static NTSTATUS RedirectStatus;
static int Redirects;
static PVOID RedirectTarget;
static SIZE_T RedirectBytes;

static BOOLEAN InbvIsBootDriverInstalled(void) { return BootDriver; }
static BOOLEAN InbvHasValidGopFrameBuffer(void) { return ValidFrameBuffer; }

static BOOLEAN InbvGetGopFrameBufferInfo(PLOADER_PARAMETER_FRAMEBUFFER Info)
{
    Info->FrameBufferBase.QuadPart = (LONGLONG)WindowBase;
    Info->FrameBufferSize = WindowBytes;
    return ValidFrameBuffer;
}

static PVOID ExAllocatePoolWithTag(int Type, size_t Bytes, ULONG Tag)
{
    (void)Type;
    (void)Tag;
    if (FailAllocations)
        return NULL;
    Allocations++;
    LastAllocationBytes = Bytes;
    return malloc(Bytes);
}

static void ExFreePoolWithTag(PVOID Memory, ULONG Tag)
{
    (void)Tag;
    Frees++;
    free(Memory);
}

static NTSTATUS InbvSetVirtualFrameBuffer(PINBV_VIRTUAL_FRAME_BUFFER Target)
{
    Redirects++;
    if (NT_SUCCESS(RedirectStatus))
    {
        RedirectTarget = Target->Buffer;
        RedirectBytes = Target->Size;
    }
    return RedirectStatus;
}
'''

harness = r'''
static NTSTATUS Run(ULONGLONG Base, ULONG PageSize, ULONG First, ULONG Count)
{
    PHYSICAL_ADDRESS Aperture;

    Aperture.QuadPart = (LONGLONG)Base;
    return DxgkDetachBootScreen(Aperture, PageSize, First, Count);
}

int main(void)
{
    PVOID Copy;

    Check(DxgkPostDisplayCoreApertureRunTakesBootWindow(0x70000000ULL, 0x10000, 0, 9, 0x70000000ULL, 0x870000), "nine pages at the start of the window");
    Check(DxgkPostDisplayCoreApertureRunTakesBootWindow(0x70000000ULL, 0x10000, 0x86, 1, 0x70000000ULL, 0x870000), "the last page with screen rows");
    Check(!DxgkPostDisplayCoreApertureRunTakesBootWindow(0x70000000ULL, 0x10000, 0x87, 1, 0x70000000ULL, 0x870000), "the page after the screen");
    Check(!DxgkPostDisplayCoreApertureRunTakesBootWindow(0x6FF00000ULL, 0x10000, 0, 0x10, 0x70000000ULL, 0x870000), "a run that ends where the screen starts");
    Check(DxgkPostDisplayCoreApertureRunTakesBootWindow(0x6FF00000ULL, 0x10000, 0, 0x11, 0x70000000ULL, 0x870000), "a run whose last page is the top of the screen");
    Check(!DxgkPostDisplayCoreApertureRunTakesBootWindow(0x70000000ULL, 0x10000, 0, 0, 0x70000000ULL, 0x870000), "an empty run");
    Check(!DxgkPostDisplayCoreApertureRunTakesBootWindow(0x70000000ULL, 0x10000, 0, 1, 0x70000000ULL, 0), "no screen");

    Check(Run(0xC0000000ULL, 0x10000, 0, 0xE00) == STATUS_SUCCESS, "an aperture elsewhere is accepted");
    Check(Allocations == 0 && Redirects == 0, "an aperture elsewhere leaves the boot screen where it is");
    Check(Run(0x70000000ULL, 0x10000, 0x87, 0x100) == STATUS_SUCCESS, "a run below the screen is accepted");
    Check(Allocations == 0 && Redirects == 0, "a run below the screen leaves the boot screen where it is");

    BootDriver = FALSE;
    Check(Run(0x70000000ULL, 0x10000, 0, 1) == STATUS_SUCCESS && Redirects == 0, "nothing draws without a boot video driver");
    BootDriver = TRUE;
    ValidFrameBuffer = FALSE;
    Check(Run(0x70000000ULL, 0x10000, 0, 1) == STATUS_SUCCESS && Redirects == 0, "nothing to protect without a firmware framebuffer");
    ValidFrameBuffer = TRUE;

    FailAllocations = 1;
    Check(Run(0x70000000ULL, 0x10000, 0, 1) == STATUS_INSUFFICIENT_RESOURCES, "a run in the window is refused when there is no memory for the copy");
    Check(Redirects == 0, "no redirect without a copy");
    FailAllocations = 0;

    RedirectStatus = STATUS_NOT_SUPPORTED;
    Check(Run(0x70000000ULL, 0x10000, 0, 1) == STATUS_NOT_SUPPORTED, "a run in the window is refused when the boot video driver cannot be redirected");
    Check(Allocations == 1 && Redirects == 1 && RedirectTarget == NULL, "the redirect was tried with one copy");
    Check(LastAllocationBytes == 0x870000, "the copy is as large as the firmware framebuffer");
    Copy = g_BootScreenCopy;
    Check(Copy != NULL, "the copy stays for the next attempt");

    RedirectStatus = STATUS_SUCCESS;
    Check(Run(0x70000000ULL, 0x10000, 0, 9) == STATUS_SUCCESS, "nine pages at the start of the window are accepted once the boot screen left");
    Check(Redirects == 2 && RedirectTarget == Copy, "the boot video driver draws to the first copy");
    Check(RedirectBytes == 0x870000, "the boot video driver is told the size of the copy");
    Check(Allocations == 2 && Frees == 1, "the second copy was given back");

    Check(Run(0x70000000ULL, 0x10000, 9, 1) == STATUS_SUCCESS, "a later run in the window is accepted");
    Check(Redirects == 2 && Allocations == 2, "the boot screen leaves once");
    Check(DxgkpDetachWholeBootScreen() == STATUS_SUCCESS && Redirects == 2, "a screen that already left is not moved again");

    g_BootScreenDetached = 0;
    g_BootScreenCopy = NULL;
    Allocations = Frees = Redirects = 0;
    RedirectTarget = NULL;
    BootDriver = FALSE;
    Check(DxgkpDetachWholeBootScreen() == STATUS_SUCCESS && Redirects == 0, "a full miniport without a boot video driver moves nothing");
    BootDriver = TRUE;
    FailAllocations = 1;
    Check(DxgkpDetachWholeBootScreen() == STATUS_INSUFFICIENT_RESOURCES && Redirects == 0, "a full miniport is told when there is no memory for the copy");
    FailAllocations = 0;
    Check(DxgkpDetachWholeBootScreen() == STATUS_SUCCESS, "a full miniport moves the boot screen to a copy");
    Check(Allocations == 1 && Redirects == 1 && RedirectTarget == g_BootScreenCopy && RedirectBytes == 0x870000, "the whole screen goes to one copy of the firmware framebuffer's size");
    Check(Run(0x70000000ULL, 0x10000, 0, 9) == STATUS_SUCCESS && Redirects == 1, "a later aperture run finds the screen already moved");

    Check(DxgkPostDisplayCoreBootScreenAction(FALSE, TRUE, TRUE) == DxgkBootScreenDrawToCopy, "a full miniport on the POST device moves the screen log to a copy");
    Check(DxgkPostDisplayCoreBootScreenAction(FALSE, TRUE, FALSE) == DxgkBootScreenRelease, "a full miniport on the POST device takes the display without a screen log");
    Check(DxgkPostDisplayCoreBootScreenAction(TRUE, TRUE, TRUE) == DxgkBootScreenKeep, "the root fallback leaves the boot screen in place");
    Check(DxgkPostDisplayCoreBootScreenAction(TRUE, TRUE, FALSE) == DxgkBootScreenKeep, "the root fallback leaves the boot screen in place without a screen log");
    Check(DxgkPostDisplayCoreBootScreenAction(FALSE, FALSE, TRUE) == DxgkBootScreenKeep, "another adapter leaves the boot screen in place");
    Check(DxgkPostDisplayCoreBootScreenAction(FALSE, FALSE, FALSE) == DxgkBootScreenKeep, "another adapter leaves the boot screen in place without a screen log");
    return Failures != 0;
}
'''

rule = extract(core, r'FORCEINLINE\nBOOLEAN', 'DxgkPostDisplayCoreApertureRunTakesBootWindow')
action_type = re.search(r'(?ms)^typedef enum _DXGK_BOOT_SCREEN_ACTION\n\{.*?^\} DXGK_BOOT_SCREEN_ACTION;\n', core)
check(action_type is not None, 'the boot screen actions are declared beside the rule')
rule += (action_type.group(0) if action_type else '') + extract(core, r'FORCEINLINE\nDXGK_BOOT_SCREEN_ACTION', 'DxgkPostDisplayCoreBootScreenAction')

start = extract(adapter, 'NTSTATUS', 'DxgkAdapterStart')
check(re.search(r'BootScreenAction = DxgkPostDisplayCoreBootScreenAction\(Adapter->IsBasicDisplayFallback,\s*DxgkpIsPostDisplayDevice\(Adapter\),\s*DxgkpScreenLogRequested\(\)\);', start) is not None,
      'the start decides the boot screen action from the rule')
check(re.search(r'if \(BootScreenAction == DxgkBootScreenDrawToCopy && !NT_SUCCESS\(DxgkpDetachWholeBootScreen\(\)\)\)\s*BootScreenAction = DxgkBootScreenRelease;', start) is not None,
      'the boot screen gives up the display when it cannot move to a copy')
check(re.search(r'if \(BootScreenAction == DxgkBootScreenRelease\)\s*\{[^}]*InbvNotifyDisplayOwnershipLost\(', start) is not None,
      'the boot screen gives up the display on release')
state = re.search(r'(?m)^static PVOID g_BootScreenCopy;\nstatic volatile LONG g_BootScreenDetached;\n', adapter)
check(state is not None, 'the boot screen copy and its state are kept by the graphics kernel')
if state is not None:
    program = (fixture + rule + state.group(0) +
               extract(adapter, 'static\nNTSTATUS', 'DxgkpDetachBootScreenToCopy') +
               extract(adapter, 'NTSTATUS', 'DxgkDetachBootScreen') +
               extract(adapter, 'static\nNTSTATUS', 'DxgkpDetachWholeBootScreen') + harness)
    with tempfile.TemporaryDirectory() as temp:
        path = pathlib.Path(temp) / 'test.c'
        binary = pathlib.Path(temp) / 'test'
        path.write_text(program)
        subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-o', str(binary), str(path)], check=True)
        failures += subprocess.run([str(binary)]).returncode
print('%s: %d failure(s)' % ('FAIL' if failures else 'PASS', failures))
sys.exit(failures != 0)
