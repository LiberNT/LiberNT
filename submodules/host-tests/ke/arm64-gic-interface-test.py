#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     The ARM64 HAL uses the GIC system registers only when the firmware does not describe a GICv1 or GICv2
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
source = (pathlib.Path(args.root) / 'ntos/hal/armcommon/gic/gic_init.c').read_text()

match = re.search(r'^VOID\nHalpArm64SelectGicInterface\(\n.*?^\}\n', source, re.M | re.S)
if not match:
    print('FAIL HalpArm64SelectGicInterface not found in ntos/hal/armcommon/gic/gic_init.c')
    sys.exit(1)
select = match.group(0)

fixture = r'''
#include <stdio.h>
#include <string.h>
typedef unsigned char BOOLEAN, UCHAR;
typedef unsigned int ULONG;
typedef unsigned long long ULONGLONG;
typedef const char *PCSTR;
typedef char *PCHAR;
#define VOID void
#define TRUE 1
#define FALSE 0
#define _In_opt_
#define DPRINT1(...) ((void)0)
#define HAL_ARM64_GICD_BASE_DEFAULT 0x08000000ULL
#define HAL_ARM64_GICC_BASE_DEFAULT 0x08010000ULL

typedef struct { PCHAR LoadOptions; } LOADER_PARAMETER_BLOCK, *PLOADER_PARAMETER_BLOCK;
static struct { UCHAR GicVersion; } HalpArm64GicInfo;
static void *HalpArm64InterruptController;
static BOOLEAN HalpGicInterfaceSelected, HalpForceSysRegs, HalpForceLegacyGic;
static BOOLEAN HalpGicv2ForceGroup0, HalpGicv2GroupModeLocked, HalpGicUseSysRegs;
static BOOLEAN HalpGiccPresent = TRUE;
static ULONGLONG HalpGicdBase = HAL_ARM64_GICD_BASE_DEFAULT, HalpGiccBase = HAL_ARM64_GICC_BASE_DEFAULT;

static UCHAR FirmwareVersion;
static ULONGLONG Pfr0, Midr;
static BOOLEAN HasSysRegInterface;
static ULONG Sre, SysRegAccesses, Undefined;

static BOOLEAN HalpHasLoaderOption(PCSTR Options, PCSTR Name) { return strstr(Options, Name) != NULL; }
static VOID HalpArm64DiscoverGicFromMadt(PLOADER_PARAMETER_BLOCK LoaderBlock) { (void)LoaderBlock; HalpArm64GicInfo.GicVersion = FirmwareVersion; }
static VOID HalpArm64ProbePlatforms(PLOADER_PARAMETER_BLOCK LoaderBlock) { (void)LoaderBlock; }
static ULONGLONG HalpReadMidr(VOID) { return Midr; }
static ULONGLONG HalpReadPfr0(VOID) { return Pfr0; }
static ULONG HalpReadIccSre(VOID) { SysRegAccesses++; if (!HasSysRegInterface) Undefined++; return Sre; }
static VOID HalpWriteIccSre(ULONG Value) { SysRegAccesses++; if (!HasSysRegInterface) Undefined++; else Sre = Value; }

%(select)s

static unsigned Checks, Failures;
#define CHECK(e, what) do { Checks++; if (!(e)) { Failures++; printf("FAIL %%s: %%s\n", what, #e); } } while (0)

static void Run(UCHAR Version, ULONG Pfr0Gic, BOOLEAN SysRegs, ULONGLONG CpuMidr, PCHAR Options)
{
    static LOADER_PARAMETER_BLOCK Block;
    HalpGicInterfaceSelected = HalpForceSysRegs = HalpForceLegacyGic = FALSE;
    HalpGicv2ForceGroup0 = HalpGicv2GroupModeLocked = HalpGicUseSysRegs = FALSE;
    HalpGiccPresent = TRUE;
    FirmwareVersion = Version;
    Pfr0 = (ULONGLONG)Pfr0Gic << 24;
    Midr = CpuMidr;
    HasSysRegInterface = SysRegs;
    Sre = SysRegAccesses = Undefined = 0;
    Block.LoadOptions = Options;
    HalpArm64SelectGicInterface(&Block);
}

int main(void)
{
    Run(2, 1, FALSE, 0x461F0010, "");
    CHECK(Undefined == 0 && SysRegAccesses == 0, "MADT GICv2 with PFR0.GIC=1 leaves the system registers alone");
    CHECK(!HalpGicUseSysRegs, "MADT GICv2 with PFR0.GIC=1 uses the GICC interface");

    Run(1, 1, FALSE, 0x411FD070, "");
    CHECK(Undefined == 0 && !HalpGicUseSysRegs, "MADT GICv1 uses the GICC interface");

    Run(2, 0, FALSE, 0x410FD083, "");
    CHECK(SysRegAccesses == 0 && !HalpGicUseSysRegs, "MADT GICv2 without the system-register interface uses GICC");

    Run(3, 1, TRUE, 0x410FD0C0, "");
    CHECK(HalpGicUseSysRegs && Undefined == 0, "MADT GICv3 with PFR0.GIC=1 uses the system registers");

    Run(4, 3, TRUE, 0x410FD490, "");
    CHECK(HalpGicUseSysRegs, "MADT GICv4 with PFR0.GIC=3 uses the system registers");

    Run(0, 1, TRUE, 0x410FD0C0, "");
    CHECK(HalpGicUseSysRegs, "an unspecified MADT version falls back to the hardware report");

    Run(3, 0, FALSE, 0x410FD083, "");
    CHECK(SysRegAccesses == 0 && !HalpGicUseSysRegs, "PFR0.GIC=0 never touches the system registers");

    Run(3, 1, TRUE, 0x610F0000, "");
    CHECK(!HalpGicUseSysRegs && SysRegAccesses == 0, "an Apple core keeps the GICC interface");

    Run(3, 1, TRUE, 0x410FD0C0, "GICV2");
    CHECK(!HalpGicUseSysRegs && SysRegAccesses == 0, "the GICV2 load option keeps the GICC interface");

    Run(2, 1, TRUE, 0x410FD0C0, "GICV3");
    CHECK(HalpGicUseSysRegs, "the GICV3 load option still forces the system registers");

    printf("arm64-gic-interface: %%u checks, %%u failures\n", Checks, Failures);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory(prefix='arm64-gic-interface-') as tmp:
    path = pathlib.Path(tmp)
    (path / 'test.c').write_text(fixture % {'select': select})
    subprocess.run([args.cc, '-std=gnu11', '-O1', '-Wall', '-Wno-unused-function', '-Wno-unused-variable',
                    '-Wno-unused-but-set-variable', str(path / 'test.c'), '-o', str(path / 'test')], check=True)
    result = subprocess.run([str(path / 'test')], capture_output=True, text=True, timeout=60)
    print(result.stdout, end='')
    sys.exit(result.returncode)
