# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Verifies the ARM64 branch predictor and branch history mitigations: SMCCC discovery, per-core choice and placement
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
defines += '\n' + '\n'.join(re.findall(r'^#define KI_ARM64_BHB_\w+ +\S+$', src.text['trapc.c'], re.M))


def definitions(file, names):
    missing = [name for name in names if '\n' + name + '(' not in src.text[file]]
    if missing:
        print('FAIL %s does not define %s' % (file, ', '.join(missing)))
        raise SystemExit(1)
    return ''.join(src.definition(file, name) for name in names)


query = definitions('halarm64.c', ('HalpQuerySmcccArchWorkaround', 'HalArm64QueryBranchPredictorWorkaround',
                                   'HalArm64QueryBranchHistoryWorkaround', 'HalArm64InvokeBranchPredictorWorkaround'))
init = definitions('trapc.c', ('KiArm64CorePart', 'KiArm64BranchTargetInjectionUnaffected',
                               'KiArm64BranchHistoryUnaffected', 'KiArm64BranchHistoryLoopCount',
                               'KiArm64InitializeBranchPredictorHardening'))
swap = src.definition('trapc.c', 'KiSwapProcess')
vectors = (root / 'ntos/ke/arm64/trapvec.S').read_text()

placement_failures = 0
switch_call = swap.find('KiArm64SwitchAddressSpace(')
hardening = swap.find('HalArm64InvokeBranchPredictorWorkaround()')
if switch_call < 0 or hardening < 0 or hardening < switch_call:
    placement_failures += 1
    print('FAIL KiSwapProcess does not invoke the workaround after the address space switch')
firmware_gate = swap.rfind('KI_ARM64_BHB_FIRMWARE', 0, hardening) if hardening >= 0 else -1
if firmware_gate < 0 or firmware_gate < switch_call:
    placement_failures += 1
    print('FAIL KiSwapProcess invokes WORKAROUND_1 even when WORKAROUND_3 runs on every entry')
early_return = swap.find('if (OldProcess == NewProcess)')
if early_return < 0 or early_return > hardening:
    placement_failures += 1
    print('FAIL KiSwapProcess invokes the workaround before the same-process early return')

macro = re.search(r'^\.macro ARM64_CLEAR_BRANCH_HISTORY (\w+), (\w+)\n(.*?)^\.endm', vectors, re.M | re.S)
if not macro:
    placement_failures += 1
    print('FAIL trapvec.S has no ARM64_CLEAR_BRANCH_HISTORY macro')
else:
    body = [line.strip() for line in macro.group(3).splitlines() if line.strip()]
    ops = [line.split()[0] for line in body if not line.endswith(':')]
    expected = ['adrp', 'ldr', 'cbz', 'tbz', 'bl', 'and', 'cbz', 'b', 'subs', 'b.ne', 'hint', 'dsb', 'isb']
    if ops != expected:
        placement_failures += 1
        print('FAIL the branch history sequence is %s, not %s' % (ops, expected))
    if 'hint #22' not in body or 'dsb nsh' not in body:
        placement_failures += 1
        print('FAIL the branch history sequence does not end with CLRBHB, DSB NSH and ISB')
equs = dict(re.findall(r'^\.equ (KI_ARM64_BHB_\w+), +(\S+)', vectors, re.M))
cdefs = dict(re.findall(r'^#define (KI_ARM64_BHB_\w+) +(\S+)', src.text['trapc.c'], re.M))
for name, bit in (('KI_ARM64_BHB_FIRMWARE_BIT', 'KI_ARM64_BHB_FIRMWARE'), ('KI_ARM64_BHB_FIRMWARE_HVC_BIT', 'KI_ARM64_BHB_FIRMWARE_HVC')):
    if name not in equs or bit not in cdefs or (1 << int(equs[name])) != int(cdefs[bit].rstrip('UL'), 16):
        placement_failures += 1
        print('FAIL %s in trapvec.S does not match %s in trapc.c' % (name, bit))
if int(equs.get('KI_ARM64_BHB_LOOP_MASK', '0'), 16) != int(cdefs.get('KI_ARM64_BHB_LOOP_MASK', '1').rstrip('UL'), 16):
    placement_failures += 1
    print('FAIL KI_ARM64_BHB_LOOP_MASK differs between trapvec.S and trapc.c')

lower = ['KiArm64UserServiceEntry'] + ['KiArm64PermVector%s%s_Handler' % (kind, mode)
                                         for kind in ('Sync', 'Irq', 'Fiq', 'SError') for mode in ('LowerA64', 'LowerA32')]
handlers = 0
for name in lower:
    match = re.search(r'^%s:\n(.*?)\.seh_endproc' % name, vectors, re.M | re.S)
    if not match:
        placement_failures += 1
        print('FAIL %s not found' % name)
        continue
    handlers += 1
    text = match.group(1)
    use = re.search(r'ARM64_CLEAR_BRANCH_HISTORY (x\d+), w\d+', text)
    branch = re.search(r'^\s+(bl|blr|br|ret)\b', text, re.M)
    if not use or (branch and branch.start() < use.start()):
        placement_failures += 1
        print('FAIL %s does not clear the branch history before its first call or indirect branch' % name)
        continue
    saved = re.search(r'^\s+(?:stp|str) [^\n]*\b%s\b[^\n]*\[sp' % use.group(1), text[:use.start()], re.M)
    if not saved:
        placement_failures += 1
        print('FAIL %s overwrites %s before saving it' % (name, use.group(1)))
if handlers != 9:
    placement_failures += 1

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
typedef BOOLEAN *PBOOLEAN;
#define _In_
#define _Out_
#define max(a, b) ((a) > (b) ? (a) : (b))

static unsigned Checks, Failures, Asserts;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("FAIL %%s:%%d %%s\n", __FILE__, __LINE__, #e); } } while (0)
#define ASSERT(e) do { if (!(e)) Asserts++; } while (0)

%(defines)s

static struct { BOOLEAN Present; BOOLEAN UseHvc; } HalpArm64PsciInfo;
static LONG PsciVersion, SmcccFeature, SmcccVersion, Workaround1, Workaround3;
static ULONGLONG Calls[16];
static unsigned CallCount, WorkaroundCalls;
static ULONG64 Midr, Pfr0, Mmfr1, Isar2;
static ULONG CurrentProcessor;

static LONG InterlockedCompareExchange(volatile LONG *Target, LONG Exchange, LONG Comparand)
{
    LONG Old = *Target;
    if (Old == Comparand)
        *Target = Exchange;
    return Old;
}

static LONG HalpPsciCall(ULONGLONG FunctionId, ULONGLONG Arg0, ULONGLONG Arg1, ULONGLONG Arg2)
{
    (void)Arg1; (void)Arg2;
    if (CallCount < 16)
        Calls[CallCount] = FunctionId;
    CallCount++;
    if (FunctionId == HALP_PSCI_VERSION) return PsciVersion;
    if (FunctionId == HALP_PSCI_FEATURES) return Arg0 == HALP_SMCCC_VERSION ? SmcccFeature : -1;
    if (FunctionId == HALP_SMCCC_VERSION) return SmcccVersion;
    if (FunctionId == HALP_SMCCC_ARCH_FEATURES)
        return Arg0 == HALP_SMCCC_ARCH_WORKAROUND_1 ? Workaround1 : Arg0 == HALP_SMCCC_ARCH_WORKAROUND_3 ? Workaround3 : -1;
    if (FunctionId == HALP_SMCCC_ARCH_WORKAROUND_1) { WorkaroundCalls++; return 0; }
    return -1;
}

static ULONG64 ReadSysreg(const char *Name)
{
    if (!strcmp(Name, "MIDR_EL1")) return Midr;
    if (!strcmp(Name, "ID_AA64PFR0_EL1")) return Pfr0;
    if (!strcmp(Name, "ID_AA64MMFR1_EL1")) return Mmfr1;
    if (!strcmp(Name, "ID_AA64ISAR2_EL1")) return Isar2;
    CHECK(!"unexpected system register");
    return 0;
}

#define ARM64_READ_SYSREG(r) ReadSysreg(#r)
static ULONG KeGetCurrentProcessorNumber(void) { return CurrentProcessor; }

static BOOLEAN KiArm64BranchPredictorHardening[MAXIMUM_PROCESSORS];
static volatile LONG KiArm64BhbMitigation;

%(query)s
%(init)s

#define CORE(Implementer, Part) (((ULONG64)(Implementer) << 24) | 0x000F0000ULL | ((ULONG64)(Part) << 4))
#define ARM_CORE(Part) CORE(0x41, Part)
#define CSV2_NONE 0x0000000010110011ULL
#define CSV2_ONE  0x1101000010110011ULL
#define CSV2_THREE 0x1301000010110011ULL

static ULONG Mitigation(ULONG64 CoreMidr, ULONG64 CorePfr0, ULONG64 CoreMmfr1, ULONG64 CoreIsar2)
{
    Midr = CoreMidr; Pfr0 = CorePfr0; Mmfr1 = CoreMmfr1; Isar2 = CoreIsar2;
    KiArm64BhbMitigation = 0;
    KiArm64InitializeBranchPredictorHardening();
    return (ULONG)KiArm64BhbMitigation;
}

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
    CHECK(!Probe(TRUE, 0x10001, 0, 0x10001, 2, 4));
    CHECK(Probe(TRUE, 0x10001, 0, 0x10001, 1, 4));
    CHECK(Probe(TRUE, 0x10001, 0, 0x10006, 0, 4));
    CHECK(Calls[0] == HALP_PSCI_VERSION && Calls[1] == HALP_PSCI_FEATURES &&
          Calls[2] == HALP_SMCCC_VERSION && Calls[3] == HALP_SMCCC_ARCH_FEATURES);
    CHECK(WorkaroundCalls == 0);

    HalpArm64PsciInfo.Present = TRUE;
    PsciVersion = 0x10001; SmcccFeature = 0; SmcccVersion = 0x10001; Workaround1 = 0; Workaround3 = -1;
    CurrentProcessor = 2;
    Midr = ARM_CORE(0xD07); Pfr0 = CSV2_ONE; Mmfr1 = 0; Isar2 = 0;
    CallCount = 0;
    KiArm64InitializeBranchPredictorHardening();
    CHECK(!KiArm64BranchPredictorHardening[2] && CallCount == 0);
    Pfr0 = CSV2_NONE;
    KiArm64InitializeBranchPredictorHardening();
    CHECK(KiArm64BranchPredictorHardening[2] && CallCount == 4);
    Workaround1 = 1;
    CurrentProcessor = 3;
    KiArm64InitializeBranchPredictorHardening();
    CHECK(KiArm64BranchPredictorHardening[3]);
    Workaround1 = -1;
    KiArm64InitializeBranchPredictorHardening();
    CHECK(!KiArm64BranchPredictorHardening[3]);
    Workaround1 = 0;
    CurrentProcessor = 4;
    Midr = ARM_CORE(0xD03);
    KiArm64InitializeBranchPredictorHardening();
    CHECK(!KiArm64BranchPredictorHardening[4]);
    Midr = ARM_CORE(0xD05);
    KiArm64InitializeBranchPredictorHardening();
    CHECK(!KiArm64BranchPredictorHardening[4]);
    Midr = 0x610F0000ULL | (0x038ULL << 4);
    KiArm64InitializeBranchPredictorHardening();
    CHECK(KiArm64BranchPredictorHardening[4]);
    Midr = CORE(0x51, 0x803);
    KiArm64InitializeBranchPredictorHardening();
    CHECK(!KiArm64BranchPredictorHardening[4]);
    Midr = CORE(0x42, 0x100);
    KiArm64InitializeBranchPredictorHardening();
    CHECK(!KiArm64BranchPredictorHardening[4]);
    Midr = CORE(0x48, 0xD01);
    KiArm64InitializeBranchPredictorHardening();
    CHECK(!KiArm64BranchPredictorHardening[4]);
    Midr = CORE(0x51, 0x802);
    KiArm64InitializeBranchPredictorHardening();
    CHECK(KiArm64BranchPredictorHardening[4]);

    CHECK(Mitigation(ARM_CORE(0xD07), CSV2_NONE, 0, 0) == 8);
    CHECK(Mitigation(ARM_CORE(0xD08), CSV2_ONE, 0, 0) == 8);
    CHECK(Mitigation(ARM_CORE(0xD0B), CSV2_ONE, 0, 0) == 24);
    CHECK(Mitigation(ARM_CORE(0xD0C), CSV2_ONE, 0, 0) == 24);
    CHECK(Mitigation(ARM_CORE(0xD0D), CSV2_ONE, 0, 0) == 24);
    CHECK(Mitigation(ARM_CORE(0xD0E), CSV2_ONE, 0, 0) == 24);
    CHECK(Mitigation(ARM_CORE(0xD40), CSV2_ONE, 0, 0) == 32);
    CHECK(Mitigation(ARM_CORE(0xD41), CSV2_ONE, 0, 0) == 32);
    CHECK(Mitigation(ARM_CORE(0xD42), CSV2_ONE, 0, 0) == 32);
    CHECK(Mitigation(ARM_CORE(0xD44), CSV2_ONE, 0, 0) == 32);
    CHECK(Mitigation(ARM_CORE(0xD47), CSV2_ONE, 0, 0) == 32);
    CHECK(Mitigation(ARM_CORE(0xD48), CSV2_ONE, 0, 0) == 32);
    CHECK(Mitigation(ARM_CORE(0xD49), CSV2_ONE, 0, 0) == 32);
    CHECK(Mitigation(ARM_CORE(0xD4B), CSV2_ONE, 0, 0) == 32);
    CHECK(Mitigation(ARM_CORE(0xD4C), CSV2_ONE, 0, 0) == 32);
    CHECK(Mitigation(ARM_CORE(0xD4D), CSV2_ONE, 0, 0) == 38);
    CHECK(Mitigation(ARM_CORE(0xD4D), CSV2_ONE, 1ULL << 60, 0) == 0);
    CHECK(Mitigation(ARM_CORE(0xD81), CSV2_ONE, 0, 0) == 38);
    CHECK(Mitigation(ARM_CORE(0xD89), CSV2_ONE, 0, 0) == 38);
    CHECK(Mitigation(ARM_CORE(0xD4E), CSV2_ONE, 0, 0) == 132);
    CHECK(Mitigation(ARM_CORE(0xD4E), CSV2_ONE, 1ULL << 60, 0) == 0);
    CHECK(Mitigation(ARM_CORE(0xD4F), CSV2_ONE, 0, 0) == 132);
    CHECK(Mitigation(CORE(0x51, 0x804), CSV2_ONE, 0, 0) == 24);
    CHECK(Mitigation(CORE(0x51, 0xD41), CSV2_ONE, 0, 0) == 0);
    CHECK(Mitigation(CORE(0x48, 0xD01), CSV2_ONE, 0, 0) == 32);
    CHECK(Mitigation(CORE(0x48, 0xD02), CSV2_ONE, 0, 0) == 24);
    CHECK(Mitigation(CORE(0xC0, 0xAC3), CSV2_ONE, 0, 0) == 11);
    CHECK(Mitigation(ARM_CORE(0xAC3), CSV2_ONE, 0, 0) == 0);
    CHECK(Mitigation(ARM_CORE(0xD03), CSV2_NONE, 0, 0) == 0);
    CHECK(Mitigation(ARM_CORE(0xD05), CSV2_NONE, 0, 0) == 0);
    CHECK(Mitigation(ARM_CORE(0xD46), CSV2_ONE, 0, 0) == 0);
    CHECK(Mitigation(ARM_CORE(0xD41), CSV2_ONE, 1ULL << 60, 0) == 0);
    CHECK(Mitigation(ARM_CORE(0xD41), CSV2_ONE, 1ULL << 60, 1ULL << 28) == 0);
    CHECK(Mitigation(ARM_CORE(0xFFF), CSV2_ONE, 0, 1ULL << 28) == KI_ARM64_BHB_CLEAR);
    CHECK(Mitigation(ARM_CORE(0xFFF), CSV2_ONE, 0, 2ULL << 28) == 0);
    CHECK(Mitigation(ARM_CORE(0xD81), CSV2_ONE, 0, 1ULL << 28) == KI_ARM64_BHB_CLEAR);
    CHECK(Mitigation(0x610F0000ULL | (0x038ULL << 4), CSV2_ONE, 0, 0) == 0);
    CHECK(Mitigation(ARM_CORE(0xD0A), CSV2_NONE, 0, 0) == 0);
    Workaround3 = 1;
    HalpArm64PsciInfo.UseHvc = FALSE;
    CHECK(Mitigation(ARM_CORE(0xD0A), CSV2_NONE, 0, 0) == KI_ARM64_BHB_FIRMWARE);
    Workaround3 = 0;
    HalpArm64PsciInfo.UseHvc = TRUE;
    CHECK(Mitigation(ARM_CORE(0xD09), CSV2_NONE, 0, 0) == (KI_ARM64_BHB_FIRMWARE | KI_ARM64_BHB_FIRMWARE_HVC));
    CHECK(Mitigation(ARM_CORE(0xD0B), CSV2_ONE, 0, 0) == 24);
    CHECK(Mitigation(CORE(0x51, 0x802), CSV2_NONE, 0, 0) == (KI_ARM64_BHB_FIRMWARE | KI_ARM64_BHB_FIRMWARE_HVC));
    HalpArm64PsciInfo.UseHvc = FALSE;
    CHECK(Mitigation(CORE(0x51, 0x802), CSV2_NONE, 0, 0) == KI_ARM64_BHB_FIRMWARE);
    CHECK(Mitigation(CORE(0x51, 0x800), CSV2_NONE, 0, 0) == KI_ARM64_BHB_FIRMWARE);
    CHECK(Mitigation(CORE(0x51, 0x801), CSV2_NONE, 0, 0) == 0);
    CHECK(Mitigation(CORE(0x51, 0x803), CSV2_NONE, 0, 0) == 0);
    CHECK(Mitigation(CORE(0x51, 0x805), CSV2_NONE, 0, 0) == 0);
    CHECK(Mitigation(CORE(0x42, 0x100), CSV2_NONE, 0, 0) == 0);
    CHECK(Mitigation(ARM_CORE(0xD03), CSV2_NONE, 0, 0) == 0);
    CHECK(Mitigation(ARM_CORE(0xD46), CSV2_ONE, 0, 0) == 0);
    CHECK(Mitigation(ARM_CORE(0xD80), CSV2_ONE, 0, 0) == 0);
    CHECK(Mitigation(ARM_CORE(0xFFF), CSV2_ONE, 0, 0) == KI_ARM64_BHB_FIRMWARE);
    CHECK(Mitigation(ARM_CORE(0xFFF), CSV2_ONE, 0, 1ULL << 28) == KI_ARM64_BHB_CLEAR);
    CHECK(Mitigation(ARM_CORE(0xD0B), CSV2_ONE, 0, 1ULL << 28) == KI_ARM64_BHB_CLEAR);
    CHECK(Mitigation(ARM_CORE(0xD0B), CSV2_ONE, 0, 0) == 24);
    CHECK(Mitigation(ARM_CORE(0xD4F), CSV2_THREE, 0, 0) == 0);
    CHECK(Mitigation(ARM_CORE(0xFFF), CSV2_THREE, 0, 0) == 0);
    CHECK(Mitigation(ARM_CORE(0xD0A), CSV2_NONE, 1ULL << 60, 0) == 0);
    Workaround3 = -1;
    CHECK(Mitigation(CORE(0x51, 0x802), CSV2_NONE, 0, 0) == 0);
    CHECK(Mitigation(ARM_CORE(0xFFF), CSV2_ONE, 0, 0) == 0);
    Workaround3 = 0;

    KiArm64BhbMitigation = 0;
    Midr = ARM_CORE(0xD05); Pfr0 = CSV2_NONE; Mmfr1 = 0; Isar2 = 0;
    KiArm64InitializeBranchPredictorHardening();
    CHECK(KiArm64BhbMitigation == 0);
    Midr = ARM_CORE(0xD0B); Pfr0 = CSV2_ONE;
    KiArm64InitializeBranchPredictorHardening();
    CHECK(KiArm64BhbMitigation == 24);
    Midr = ARM_CORE(0xD44);
    KiArm64InitializeBranchPredictorHardening();
    CHECK(KiArm64BhbMitigation == 32);
    Midr = ARM_CORE(0xD0B);
    KiArm64InitializeBranchPredictorHardening();
    CHECK(KiArm64BhbMitigation == 32);
    Midr = ARM_CORE(0xD0A); Pfr0 = CSV2_NONE; Workaround3 = 0;
    KiArm64InitializeBranchPredictorHardening();
    CHECK(KiArm64BhbMitigation == (32 | KI_ARM64_BHB_FIRMWARE));
    Midr = ARM_CORE(0xFFF); Pfr0 = CSV2_ONE; Isar2 = 1ULL << 28;
    KiArm64InitializeBranchPredictorHardening();
    CHECK(KiArm64BhbMitigation == (32 | KI_ARM64_BHB_FIRMWARE | KI_ARM64_BHB_CLEAR));
    Midr = ARM_CORE(0xD4F); Isar2 = 0;
    KiArm64InitializeBranchPredictorHardening();
    CHECK(KiArm64BhbMitigation == (132 | KI_ARM64_BHB_FIRMWARE | KI_ARM64_BHB_CLEAR));

    HalArm64InvokeBranchPredictorWorkaround();
    CHECK(WorkaroundCalls == 1);
    CHECK(Asserts == 0);
    printf("arm64-branch-predictor: %%u checks, %%u failures\n", Checks, Failures);
    return Failures != 0;
}
'''

text = fixture % {'defines': defines, 'query': query, 'init': init}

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
    print('arm64-branch-predictor placement: %d handlers, %d failures' % (handlers, placement_failures))
    if result.returncode != 0 or placement_failures:
        raise SystemExit(1)
