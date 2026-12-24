#!/usr/bin/env python3
#
# PROJECT:     LiberNT host tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A paging packet moved ahead at admission is patched once, with the fence it is submitted with
# COPYRIGHT:   Copyright 2026 LiberNT
#

import argparse
import os
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', default='cc')
args = parser.parse_args()

header = open(os.path.join(args.root, 'drivers/directx/dxgkrnl/vidsch_policy_core.h')).read()
vidsch = open(os.path.join(args.root, 'drivers/directx/dxgkrnl/vidsch.c')).read()

match = re.search(r'^FORCEINLINE\nBOOLEAN\nVidSchPolicyPatchBeforeAdmission\(.*?^\}\n', header, re.S | re.M)
if not match:
    print('FAIL: VidSchPolicyPatchBeforeAdmission not found')
    sys.exit(1)
policy = match.group(0)

if 'VidSchPolicyPatchBeforeAdmission(Paging)' not in vidsch or 'VidSchpPatchAdmittedPacket(Adapter, Packet, &PatchArgs, FenceId);' not in vidsch:
    print('FAIL: the tracked submit path does not patch through the policy')
    sys.exit(1)

source = r'''
#include <stdio.h>
#include <stdint.h>
typedef unsigned char BOOLEAN;
typedef uint32_t ULONG;
#define TRUE 1
#define FALSE 0
#define FORCEINLINE static inline
#define _In_
''' + policy + r'''
static int Failures;
static ULONG Patches[4], PatchCount;
static void Check(int ok, const char *what) { if (!ok) { printf("FAIL: %s\n", what); Failures++; } }
static void Patch(ULONG Fence) { if (PatchCount < 4) Patches[PatchCount] = Fence; PatchCount++; }

static void Submit(BOOLEAN Paging, ULONG Reserved, ULONG Admitted)
{
    ULONG Submitted;

    PatchCount = 0;
    if (VidSchPolicyPatchBeforeAdmission(Paging))
        Patch(Reserved);
    Submitted = Paging ? Admitted : Reserved;
    if (!VidSchPolicyPatchBeforeAdmission(Paging))
        Patch(Submitted);
    Check(PatchCount == 1, "a buffer is patched exactly once");
    Check(PatchCount >= 1 && Patches[0] == Submitted, "the patched fence is the fence it is submitted with");
}

int main(void)
{
    Submit(TRUE, 1051, 1001);
    Submit(TRUE, 1060, 1060);
    Submit(FALSE, 900, 900);
    if (Failures == 0)
        printf("PASS\n");
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    c = os.path.join(tmp, 't.c')
    exe = os.path.join(tmp, 't')
    open(c, 'w').write(source)
    subprocess.run([args.cc, '-std=c99', '-Wall', '-Werror', '-o', exe, c], check=True)
    sys.exit(subprocess.run([exe]).returncode)
