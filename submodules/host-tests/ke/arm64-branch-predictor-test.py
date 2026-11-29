# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Verifies the SMCCC discovery and process-switch use of the ARM64 branch predictor workaround
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
import ke_timer_fixture as kt

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()

root = pathlib.Path(args.root)
src = kt.Sources(args.root)
src.text['halarm64.c'] = (root / 'ntos/hal/armcommon/halarm64.c').read_text()
src.text['trapc.c'] = (root / 'ntos/ke/arm64/trapc.c').read_text()

defines = '\n'.join(re.findall(r'^#define HALP_(?:PSCI|SMCCC)_\w+ +\S+$', src.text['halarm64.c'], re.M))
query = src.definition('halarm64.c', 'HalArm64QueryBranchPredictorWorkaround')
invoke = src.definition('halarm64.c', 'HalArm64InvokeBranchPredictorWorkaround')
init = src.definition('trapc.c', 'KiArm64InitializeBranchPredictorHardening')
swap = src.definition('trapc.c', 'KiSwapProcess')

placement_failures = 0
switch_call = swap.find('KiArm64SwitchAddressSpace(')
hardening = swap.find('HalArm64InvokeBranchPredictorWorkaround()')
if switch_call < 0 or hardening < 0 or hardening < switch_call:
    placement_failures += 1
    print('FAIL KiSwapProcess does not invoke the workaround after the address space switch')
early_return = swap.find('if (OldProcess == NewProcess)')
if early_return < 0 or early_return > hardening:
    placement_failures += 1
    print('FAIL KiSwapProcess invokes the workaround before the same-process early return')

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define VOID void
#define NTAPI
#define TRUE 1
#define FALSE 0
#define MAXIMUM_PROCESSORS 64
#define PSCI_SUCCESS 0
typedef unsigned char BOOLEAN;
typedef uint32_t ULONG;
typedef int32_t LONG;
typedef uint64_t ULONG64, ULONGLONG;

static unsigned Checks, Failures, Asserts;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("FAIL %%s:%%d %%s\n", __FILE__, __LINE__, #e); } } while (0)
#define ASSERT(e) do { if (!(e)) Asserts++; } while (0)

%(defines)s

static struct { BOOLEAN Present; BOOLEAN UseHvc; } HalpArm64PsciInfo;
static LONG PsciVersion, SmcccFeature, SmcccVersion, Workaround1;
static ULONGLONG Calls[16];
static unsigned CallCount, WorkaroundCalls;
static ULONG64 Pfr0;
static ULONG CurrentProcessor;

static LONG HalpPsciCall(ULONGLONG FunctionId, ULONGLONG Arg0, ULONGLONG Arg1, ULONGLONG Arg2)
{
    (void)Arg1; (void)Arg2;
    if (CallCount < 16)
        Calls[CallCount] = FunctionId;
    CallCount++;
    if (FunctionId == HALP_PSCI_VERSION) return PsciVersion;
    if (FunctionId == HALP_PSCI_FEATURES) return Arg0 == HALP_SMCCC_VERSION ? SmcccFeature : -1;
    if (FunctionId == HALP_SMCCC_VERSION) return SmcccVersion;
    if (FunctionId == HALP_SMCCC_ARCH_FEATURES) return Arg0 == HALP_SMCCC_ARCH_WORKAROUND_1 ? Workaround1 : -1;
    if (FunctionId == HALP_SMCCC_ARCH_WORKAROUND_1) { WorkaroundCalls++; return 0; }
    return -1;
}

static ULONG64 ReadSysreg(const char *Name)
{
    CHECK(!strcmp(Name, "ID_AA64PFR0_EL1"));
    return Pfr0;
}

#define ARM64_READ_SYSREG(r) ReadSysreg(#r)
static ULONG KeGetCurrentProcessorNumber(void) { return CurrentProcessor; }

static BOOLEAN KiArm64BranchPredictorHardening[MAXIMUM_PROCESSORS];

%(query)s
%(invoke)s
%(init)s

static BOOLEAN Probe(BOOLEAN Present, LONG Psci, LONG Feature, LONG Smccc, LONG Wa1, unsigned ExpectedCalls)
{
    BOOLEAN Result;

    HalpArm64PsciInfo.Present = Present;
    PsciVersion = Psci;
    SmcccFeature = Feature;
    SmcccVersion = Smccc;
    Workaround1 = Wa1;
    CallCount = 0;
    Result = HalArm64QueryBranchPredictorWorkaround();
    CHECK(CallCount == ExpectedCalls);
    return Result;
}

int main(void)
{
    CHECK(!Probe(FALSE, 0x10001, 0, 0x10001, 0, 0));
    CHECK(!Probe(TRUE, 0x00002, 0, 0x10001, 0, 1));
    CHECK(!Probe(TRUE, -1, 0, 0x10001, 0, 1));
    CHECK(!Probe(TRUE, 0x10000, -1, 0x10001, 0, 2));
    CHECK(!Probe(TRUE, 0x10001, 0, 0x10000, 0, 3));
    CHECK(!Probe(TRUE, 0x10001, 0, -1, 0, 3));
    CHECK(!Probe(TRUE, 0x10001, 0, 0x10001, -1, 4));
    CHECK(!Probe(TRUE, 0x10001, 0, 0x10001, 1, 4));
    CHECK(Probe(TRUE, 0x10001, 0, 0x10006, 0, 4));
    CHECK(Calls[0] == HALP_PSCI_VERSION && Calls[1] == HALP_PSCI_FEATURES &&
          Calls[2] == HALP_SMCCC_VERSION && Calls[3] == HALP_SMCCC_ARCH_FEATURES);
    CHECK(WorkaroundCalls == 0);

    HalpArm64PsciInfo.Present = TRUE;
    PsciVersion = 0x10001; SmcccFeature = 0; SmcccVersion = 0x10001; Workaround1 = 0;
    CurrentProcessor = 2;
    Pfr0 = 0x1101000010110011ULL;
    CallCount = 0;
    KiArm64InitializeBranchPredictorHardening();
    CHECK(!KiArm64BranchPredictorHardening[2] && CallCount == 0);
    Pfr0 = 0x0001000010110011ULL;
    KiArm64InitializeBranchPredictorHardening();
    CHECK(KiArm64BranchPredictorHardening[2] && CallCount == 4);
    Workaround1 = 1;
    CurrentProcessor = 3;
    KiArm64InitializeBranchPredictorHardening();
    CHECK(!KiArm64BranchPredictorHardening[3]);

    HalArm64InvokeBranchPredictorWorkaround();
    CHECK(WorkaroundCalls == 1);
    CHECK(Asserts == 0);
    printf("arm64-branch-predictor: %%u checks, %%u failures\n", Checks, Failures);
    return Failures != 0;
}
'''

text = fixture % {'defines': defines, 'query': query, 'invoke': invoke, 'init': init}

with tempfile.TemporaryDirectory(prefix='ke-branch-predictor-') as tmp:
    path = pathlib.Path(tmp)
    c_file = path / 'test.c'
    bin_file = path / 'test'
    c_file.write_text(text)
    subprocess.run([args.cc, '-std=gnu11', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                    str(c_file), '-o', str(bin_file)], check=True)
    result = subprocess.run([str(bin_file)], capture_output=True, text=True, timeout=60)
    print(result.stdout, end='')
    if result.stderr:
        print(result.stderr, end='', file=sys.stderr)
    print('arm64-branch-predictor placement: 2 checks, %d failures' % placement_failures)
    if result.returncode != 0 or placement_failures:
        raise SystemExit(1)
