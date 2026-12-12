#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The root platform's direct scanout serves the bugcheck display in the current mode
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
platform = (root / 'drivers/directx/softgpu/platform_root.c').read_text()
vidpn = (root / 'sdk/lib/drivers/softgpu/vidpn.c').read_text()


def fail(what):
    print('FAIL ' + what)
    print('softgpu system display: FAIL')
    sys.exit(1)


def extract(source, pattern, what):
    m = re.search(pattern, source)
    if m is None:
        fail(what + ' found')
    return m.group(0)


finalize = extract(platform,
                   r'(?ms)^    if \(Config->ScanoutPhysicalAddress\.QuadPart != 0 && Config->ScanoutShadow == NULL\)\n'
                   r'(?:    \{\n.*?^    \}\n|        [^\n]*\n)',
                   'root scanout finalization')
scanout = extract(vidpn, r'(?ms)^static PUCHAR\nSoftGpuSystemDisplayScanout\(.*?^\}\n', 'SoftGpuSystemDisplayScanout')
enable = extract(vidpn, r'(?ms)^NTSTATUS\nAPIENTRY\nSoftGpuDdiSystemDisplayEnable\(.*?^\}\n', 'SoftGpuDdiSystemDisplayEnable')

fixture = r'''
#include <stdio.h>
#include <stdint.h>
#include <string.h>
typedef void VOID, *PVOID;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN;
typedef uint32_t ULONG, UINT, *PUINT;
typedef uint64_t ULONGLONG;
typedef size_t SIZE_T;
typedef int NTSTATUS;
typedef int D3DDDIFORMAT;
typedef ULONG D3DDDI_VIDEO_PRESENT_TARGET_ID;
typedef struct { int Reserved; } DXGKARG_SYSTEM_DISPLAY_ENABLE_FLAGS, *PDXGKARG_SYSTEM_DISPLAY_ENABLE_FLAGS;
typedef union { int64_t QuadPart; } PHYSICAL_ADDRESS;
#define TRUE 1
#define FALSE 0
#define APIENTRY
#define _In_
#define _Out_
#define _Inout_
#define UNREFERENCED_PARAMETER(p) (void)(p)
#define RtlZeroMemory(d, n) memset((d), 0, (n))
#define KeMemoryBarrier() __sync_synchronize()
#define STATUS_SUCCESS 0
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define D3DDDIFMT_UNKNOWN 0
#define D3DDDIFMT_X8R8G8B8 22
#define SOFTGPU_CHILD_UID 0
#define SOFTGPU_DISPLAY_BYTES_PER_PIXEL 4
typedef struct
{
    PHYSICAL_ADDRESS ScanoutPhysicalAddress;
    PVOID ScanoutShadow;
    BOOLEAN SystemDisplayDirect;
} SOFTGPU_PLATFORM_CONFIG, *PSOFTGPU_PLATFORM_CONFIG;
typedef struct
{
    BOOLEAN PlatformSystemDisplay;
    PVOID Scanout;
    BOOLEAN ScanoutShadowed;
    ULONG Width;
    ULONG Height;
    ULONG ScanoutPitch;
    SIZE_T ScanoutSize;
} SOFTGPU_DEVICE, *PSOFTGPU_DEVICE;
static int ModeQueries;
static VOID SoftGpuVbeQueryModes(PSOFTGPU_PLATFORM_CONFIG Config) { (void)Config; ModeQueries++; }
static VOID Finalize(PSOFTGPU_PLATFORM_CONFIG Config)
{
@FINALIZE@
}
@SCANOUT@
@ENABLE@
static int Failures;
static void Check(int Condition, const char *What)
{
    if (!Condition)
    {
        printf("FAIL %s\n", What);
        Failures++;
    }
}
static UCHAR Frame[5120 * 800];
static NTSTATUS StartAndEnable(PVOID Shadow, int64_t Physical, UINT *Width, UINT *Height, D3DDDIFORMAT *Format)
{
    SOFTGPU_PLATFORM_CONFIG Config;
    SOFTGPU_DEVICE Device;
    DXGKARG_SYSTEM_DISPLAY_ENABLE_FLAGS Flags = {0};

    memset(&Config, 0, sizeof(Config));
    Config.ScanoutPhysicalAddress.QuadPart = Physical;
    Config.ScanoutShadow = Shadow;
    Finalize(&Config);
    memset(&Device, 0, sizeof(Device));
    Device.PlatformSystemDisplay = Config.SystemDisplayDirect;
    Device.Scanout = Frame;
    Device.ScanoutShadowed = Shadow != NULL;
    Device.Width = 1280;
    Device.Height = 800;
    Device.ScanoutPitch = 5120;
    Device.ScanoutSize = sizeof(Frame);
    memset(Frame, 0x5A, sizeof(Frame));
    return SoftGpuDdiSystemDisplayEnable(&Device, SOFTGPU_CHILD_UID, &Flags, Width, Height, Format);
}
int main(void)
{
    UINT Width, Height;
    D3DDDIFORMAT Format;
    UCHAR Dummy;
    NTSTATUS Status;

    Status = StartAndEnable(NULL, 0xE0000000, &Width, &Height, &Format);
    Check(Status == STATUS_SUCCESS, "a direct linear scanout enables the system display");
    Check(Width == 1280 && Height == 800, "the system display reports the current mode, not the boot mode");
    Check(Format == D3DDDIFMT_X8R8G8B8, "the system display format is X8R8G8B8");
    Check(Frame[0] == 0 && Frame[5120 * 799 + 1279 * 4] == 0, "enabling clears the visible scanout");
    Check(ModeQueries == 1, "the direct scanout still lists its VBE modes");

    Status = StartAndEnable(&Dummy, 0xE0000000, &Width, &Height, &Format);
    Check(Status == STATUS_NOT_SUPPORTED, "a shadowed scanout refuses the system display");
    Check(Width == 0 && Height == 0, "a refused system display reports no mode");

    Status = StartAndEnable(NULL, 0, &Width, &Height, &Format);
    Check(Status == STATUS_NOT_SUPPORTED, "a headless device refuses the system display");

    printf("softgpu system display: %s\n", Failures ? "FAIL" : "PASS");
    return Failures != 0;
}
'''

source = fixture.replace('@FINALIZE@', finalize).replace('@SCANOUT@', scanout).replace('@ENABLE@', enable)
with tempfile.TemporaryDirectory() as tmp:
    c = pathlib.Path(tmp) / 'system_display.c'
    exe = pathlib.Path(tmp) / 'system_display'
    c.write_text(source)
    build = subprocess.run([args.cc, '-std=c11', '-Wall', '-Werror', '-o', str(exe), str(c)],
                           capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stdout + build.stderr)
        fail('fixture builds')
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    sys.stdout.write(run.stdout)
    sys.exit(run.returncode)
