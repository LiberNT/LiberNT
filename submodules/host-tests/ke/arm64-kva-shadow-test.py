# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Verifies the ARM64 KVA shadow: Meltdown detection, the non-global kernel walk, the trampoline-only root and the EL0 exits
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
src.text['trapc.c'] = (root / 'ntos/ke/arm64/trapc.c').read_text()
src.text['pte.c'] = (root / 'ntos/mm/arch/arm64/pte.c').read_text()
src.text['kvashadow.c'] = (root / 'ntos/mm/arch/arm64/kvashadow.c').read_text()
vectors = (root / 'ntos/ke/arm64/trapvec.S').read_text()
trapret = (root / 'ntos/ke/arm64/trapret.S').read_text()

failures = 0


def fail(message):
    global failures
    failures += 1
    print('FAIL ' + message)


def definitions(file, names):
    missing = [name for name in names if '\n' + name + '(' not in src.text[file]]
    if missing:
        print('FAIL %s does not define %s' % (file, ', '.join(missing)))
        raise SystemExit(1)
    return ''.join(src.definition(file, name) for name in names)


detect = definitions('trapc.c', ('KiArm64CorePart', 'KiArm64MeltdownSafeCore', 'KiArm64CpuNeedsKvaShadow'))
walk = definitions('pte.c', ('MiArm64ForceKernelNonGlobal', 'MiArchPteMakeTable', 'MiArchPteBlockToPage'))
walk += definitions('kvashadow.c', ('MiArm64SetTableNonGlobal', 'MiArm64MakeKernelMappingsNonGlobal', 'MiArm64BuildKvaShadow'))
defines = '\n'.join(re.findall(r'^#define A64_\w+ (?:.*\\\n)*.*$', src.text['pte.c'], re.M))

# Static checks: every lower-EL slot of the trampoline table switches TTBR1 first, and every EL0 return goes through the KVA-aware tails.
table = re.search(r'^KiArm64KvaVectorTable:\n(.*?)^\s+\.global KiArm64KvaExitX17', vectors, re.M | re.S)
if not table:
    fail('trapvec.S has no KiArm64KvaVectorTable')
else:
    slots = re.split(r'^\s+\.balign 128\n', table.group(1), flags=re.M)
    slots = [slot for slot in slots if slot.strip()]
    if len(slots) != 16:
        fail('KiArm64KvaVectorTable has %d slots, expected 16' % len(slots))
    for index, slot in enumerate(slots):
        first = slot.strip().splitlines()[0].strip()
        if index >= 8 and first != 'ARM64_KVA_ENTER':
            fail('trampoline slot %d does not switch TTBR1 first' % index)
        if index < 8 and 'ARM64_KVA_ENTER' in slot:
            fail('trampoline slot %d (current EL) switches TTBR1' % index)
enter = re.search(r'^\.macro ARM64_KVA_ENTER\n(.*?)^\.endm', vectors, re.M | re.S)
if not enter or [l.strip() for l in enter.group(1).strip().splitlines()] != [
        'msr tpidrro_el0, x30', 'mrs x30, ttbr0_el1', 'orr x30, x30, #0x800', 'msr ttbr1_el1, x30', 'isb',
        'mrs x30, tpidrro_el0']:
    fail('ARM64_KVA_ENTER is not the TTBR0-derived TTBR1 switch')
for name in ('KiArm64PermVectorIrqLowerA64_Handler', 'KiArm64PermVectorFiqLowerA64_Handler',
             'KiArm64PermVectorIrqLowerA32_Handler', 'KiArm64PermVectorFiqLowerA32_Handler'):
    body = re.search(r'^' + name + r':\n(.*?)\.seh_endproc', vectors, re.M | re.S)
    if not body or re.search(r'^\s+eret', body.group(1), re.M) or 'b KiArm64ReturnToUserIrqFrame' not in body.group(1):
        fail('%s does not return to EL0 through KiArm64ReturnToUserIrqFrame' % name)
service = re.search(r'^\.Luser_service_step_done:\n(.*?)\.seh_endproc', vectors, re.M | re.S)
if not service or re.search(r'^\s+eret', service.group(1), re.M) or 'b KiArm64ReturnToUserFrameX18' not in service.group(1):
    fail('the service exit does not return through KiArm64ReturnToUserFrameX18')
user_x18 = re.search(r'^\.Lrestore_frame_x18:\n(.*?)^\.L', trapret, re.M | re.S)
if not user_x18 or 'b       KiArm64ReturnToUserFrameX18' not in user_x18.group(1) and 'b KiArm64ReturnToUserFrameX18' not in user_x18.group(1):
    fail('KiTrapReturn does not return to EL0 through KiArm64ReturnToUserFrameX18')
for tail, scratch in (('KiArm64ReturnToUserIrqFrame', 'x21'), ('KiArm64ReturnToUserFrameX18', 'x17')):
    body = re.search(r'^' + tail + r':\n(.*?)\n\n', vectors, re.M | re.S)
    if not body:
        fail('trapvec.S has no %s' % tail)
        continue
    text = body.group(1)
    if 'KiArm64KvaShadowActive' not in text or 'msr tpidrro_el0' not in text or 'msr far_el1, %s' % scratch not in text:
        fail('%s does not restore TPIDRRO_EL0 and stash %s before switching' % (tail, scratch))
    if 'b KiArm64KvaExit%s' % scratch.upper() not in text:
        fail('%s does not finish in the trampoline page' % tail)
for scratch in ('x17', 'x21'):
    stub = re.search(r'^KiArm64KvaExit%s:\n(.*?)\n\n' % scratch.upper(), vectors, re.M | re.S)
    if not stub or [l.strip() for l in stub.group(1).strip().splitlines()] != [
            'msr ttbr1_el1, %s' % scratch, 'isb', 'mrs %s, far_el1' % scratch, 'eret']:
        fail('KiArm64KvaExit%s is not the switch-and-return stub' % scratch.upper())
kvatr = vectors[vectors.find('.section .kvatr'):]
if '.section .kvatr' not in vectors or '.balign 4096' not in kvatr.split('\n', 3)[1] + kvatr.split('\n', 3)[2] or \
        not kvatr.rstrip().endswith('KiArm64KvaTrampolineEnd:'):
    fail('the trampoline is not a page-aligned .kvatr section ending at KiArm64KvaTrampolineEnd')

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char BOOLEAN, UCHAR;
typedef uint32_t ULONG;
typedef int64_t LONG64;
typedef uint64_t ULONG64, ULONGLONG, MI_PTE, *PMI_PTE;
typedef uintptr_t ULONG_PTR;
typedef void *PVOID;
#define VOID void
#define NTAPI
#define TRUE 1
#define FALSE 0
#define _In_
#define _In_reads_(n)
#define PAGE_SIZE 4096
#define PAGE_SHIFT 12
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define ARM64_DSB(x) ((void)0)
static unsigned Asserts;
#define ASSERT(e) do { if (!(e)) Asserts++; } while (0)

%(defines)s

#define FRAMES 64
#define BASE_FRAME 0x40000
static ULONG64 Memory[FRAMES][512] __attribute__((aligned(4096)));
static unsigned RootMaps, Flushes;
static ULONG64 Ttbr1, Midr, Pfr0;
static struct { struct { ULONG DirectFrames; } Pfn; } MiSystem = { { BASE_FRAME + FRAMES } };
enum { MiTlbAllProcessors };
static void MiArchInvalidateTlbAll(int Scope) { (void)Scope; Flushes++; }
static LONG64 InterlockedOr64(volatile LONG64 *Target, LONG64 Value) { LONG64 Old = *Target; *Target = Old | Value; return Old; }
static ULONG64 ReadSysreg(const char *Name)
{
    if (!strcmp(Name, "TTBR1_EL1")) return Ttbr1;
    if (!strcmp(Name, "MIDR_EL1")) return Midr;
    if (!strcmp(Name, "ID_AA64PFR0_EL1")) return Pfr0;
    return 0;
}
#define ARM64_READ_SYSREG(r) ReadSysreg(#r)
static void *FrameVa(ULONG64 Frame)
{
    if (Frame == BASE_FRAME) RootMaps++;
    return (Frame >= BASE_FRAME && Frame < BASE_FRAME + FRAMES) ? Memory[Frame - BASE_FRAME] : NULL;
}
#define MI_ARM64_PFN_TO_VA(Pfn) ((ULONG_PTR)FrameVa(Pfn))

static BOOLEAN MiArm64KernelNonGlobal;
%(detect)s
%(walk)s

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("FAIL %%s:%%d %%s\n", __FILE__, __LINE__, #e); } } while (0)

#define F(n) (BASE_FRAME + (n))
#define TABLE(n) (A64_TABLE_ATTRIBUTES | ((ULONG64)F(n) << 12))
#define KERNEL_RX (A64_VALID | A64_TYPE_PAGE | A64_AF | A64_SH_INNER | A64_ATTR_NORMAL | A64_AP_READONLY | A64_UXN)
#define KERNEL_RW (A64_VALID | A64_TYPE_PAGE | A64_AF | A64_SH_INNER | A64_ATTR_NORMAL | A64_PXN | A64_UXN)
#define I0(va) (((va) >> 39) & 0xFF)
#define I1(va) (((va) >> 30) & 0x1FF)
#define I2(va) (((va) >> 21) & 0x1FF)
#define I3(va) (((va) >> 12) & 0x1FF)

static const ULONG64 Trampoline = 0xFFFFF80001234000ULL;
static const ULONG64 BlockVa = 0xFFFFF80001600000ULL;
static const ULONG64 Gigabyte = 0xFFFFF88000000000ULL;

static void Build(void)
{
    memset(Memory, 0, sizeof(Memory));
    Ttbr1 = ((ULONG64)F(0) << 12) | 0x800 | (2ULL << 48);
    Memory[0][493] = TABLE(0);
    Memory[0][256 + I0(Trampoline)] = TABLE(1);
    Memory[1][I1(Trampoline)] = TABLE(2);
    Memory[2][I2(Trampoline)] = TABLE(3);
    Memory[3][I3(Trampoline)] = KERNEL_RX | (0x81234ULL << 12);
    Memory[3][I3(Trampoline) + 1] = KERNEL_RW | (0x81235ULL << 12);
    Memory[3][I3(Trampoline) + 2] = KERNEL_RW | A64_NG | (0x81236ULL << 12);
    Memory[2][I2(BlockVa)] = (KERNEL_RX & ~A64_TYPE_PAGE) | (0x80600ULL << 12);
    Memory[0][256 + I0(Gigabyte)] = TABLE(4);
    Memory[4][I1(Gigabyte)] = (KERNEL_RW & ~A64_TYPE_PAGE) | (0xC0000ULL << 12);
    Memory[4][I1(Gigabyte) + 1] = A64_TYPE_PAGE;
    Memory[0][10] = TABLE(5);
    Memory[5][0] = KERNEL_RW | (0x99999ULL << 12);
}

static int ShadowLeaves(PVOID *Tables)
{
    int Count = 0, Page, Index;
    for (Page = 0; Page < 4; Page++)
        for (Index = 0; Index < 512; Index++)
            Count += ((ULONG64 *)Tables[Page])[Index] != 0;
    return Count;
}

int main(void)
{
    PVOID Tables[4];
    ULONG64 Physical[4], Shadow, Changed;
    unsigned Before;
    int i;

    Midr = 0x410FD0A0; Pfr0 = 0;
    CHECK(KiArm64CpuNeedsKvaShadow());
    Midr = 0x410FD0B0; Pfr0 = 1ULL << 60;
    CHECK(!KiArm64CpuNeedsKvaShadow());
    Pfr0 = 0;
    Midr = 0x410FD080; CHECK(!KiArm64CpuNeedsKvaShadow());
    Midr = 0x410FD070; CHECK(!KiArm64CpuNeedsKvaShadow());
    Midr = 0x410FD090; CHECK(!KiArm64CpuNeedsKvaShadow());
    Midr = 0x410FD030; CHECK(!KiArm64CpuNeedsKvaShadow());
    Midr = 0x410FD040; CHECK(!KiArm64CpuNeedsKvaShadow());
    Midr = 0x410FD050; CHECK(!KiArm64CpuNeedsKvaShadow());
    Midr = 0x510F8020; CHECK(KiArm64CpuNeedsKvaShadow());
    Midr = 0x510F8030; CHECK(!KiArm64CpuNeedsKvaShadow());
    Midr = 0x510F8000; CHECK(!KiArm64CpuNeedsKvaShadow());
    Midr = 0x510F8010; CHECK(!KiArm64CpuNeedsKvaShadow());
    Midr = 0x510F8050; CHECK(!KiArm64CpuNeedsKvaShadow());
    Midr = 0x510F8040; CHECK(KiArm64CpuNeedsKvaShadow());
    Midr = 0x420F1000; CHECK(!KiArm64CpuNeedsKvaShadow());
    Midr = 0x420F5160; CHECK(!KiArm64CpuNeedsKvaShadow());
    Midr = 0x430F0AF0; CHECK(!KiArm64CpuNeedsKvaShadow());
    Midr = 0x480FD010; CHECK(!KiArm64CpuNeedsKvaShadow());
    Midr = 0x4E0F0040; CHECK(!KiArm64CpuNeedsKvaShadow());
    Midr = 0x611F0480; CHECK(KiArm64CpuNeedsKvaShadow());
    Pfr0 = 2ULL << 60; CHECK(!KiArm64CpuNeedsKvaShadow());

    Build();
    MiArm64ForceKernelNonGlobal();
    RootMaps = Flushes = 0;
    Changed = MiArm64MakeKernelMappingsNonGlobal();
    CHECK(Changed == 4);
    CHECK(RootMaps == 1);
    CHECK(Flushes == 1);
    CHECK(Memory[3][I3(Trampoline)] == (KERNEL_RX | A64_NG | (0x81234ULL << 12)));
    CHECK(Memory[3][I3(Trampoline) + 1] == (KERNEL_RW | A64_NG | (0x81235ULL << 12)));
    CHECK(Memory[3][I3(Trampoline) + 2] == (KERNEL_RW | A64_NG | (0x81236ULL << 12)));
    CHECK(Memory[2][I2(BlockVa)] == ((KERNEL_RX & ~A64_TYPE_PAGE) | A64_NG | (0x80600ULL << 12)));
    CHECK(Memory[4][I1(Gigabyte)] == ((KERNEL_RW & ~A64_TYPE_PAGE) | A64_NG | (0xC0000ULL << 12)));
    CHECK(Memory[4][I1(Gigabyte) + 1] == A64_TYPE_PAGE);
    CHECK(Memory[5][0] == (KERNEL_RW | (0x99999ULL << 12)));
    CHECK(Memory[0][493] == TABLE(0) && Memory[0][256 + I0(Trampoline)] == TABLE(1) && Memory[1][I1(Trampoline)] == TABLE(2));
    CHECK(MiArm64MakeKernelMappingsNonGlobal() == 0);
    CHECK(Asserts == 0);

    for (i = 0; i < 4; i++) { Tables[i] = Memory[10 + i]; Physical[i] = (ULONG64)F(10 + i) << 12; }
    Shadow = MiArm64BuildKvaShadow(Tables, Physical, Trampoline);
    CHECK(Shadow == (((ULONG64)F(10) << 12) | 0x800));
    CHECK(Memory[10][256 + I0(Trampoline)] == TABLE(11));
    CHECK(Memory[11][I1(Trampoline)] == TABLE(12));
    CHECK(Memory[12][I2(Trampoline)] == TABLE(13));
    CHECK(Memory[13][I3(Trampoline)] == (KERNEL_RX | A64_NG | (0x81234ULL << 12)));
    CHECK(ShadowLeaves(Tables) == 4);
    CHECK(Asserts == 0);

    for (i = 0; i < 4; i++) { memset(Memory[10 + i], 0, sizeof(Memory[0])); }
    Shadow = MiArm64BuildKvaShadow(Tables, Physical, BlockVa + 0x5000);
    CHECK(Shadow == (((ULONG64)F(10) << 12) | 0x800));
    CHECK(Memory[13][I3(BlockVa + 0x5000)] == (KERNEL_RX | A64_NG | (0x80605ULL << 12)));
    CHECK(ShadowLeaves(Tables) == 4);

    for (i = 0; i < 4; i++) { memset(Memory[10 + i], 0, sizeof(Memory[0])); }
    Before = Asserts;
    CHECK(MiArm64BuildKvaShadow(Tables, Physical, Trampoline + 0x1000) == 0);
    CHECK(Asserts > Before && ShadowLeaves(Tables) == 0);

    Before = Asserts;
    Memory[3][I3(Trampoline) + 3] = KERNEL_RX | A64_NG | A64_AP_USER | (0x81237ULL << 12);
    CHECK(MiArm64BuildKvaShadow(Tables, Physical, Trampoline + 0x3000) == 0);
    CHECK(Asserts > Before && ShadowLeaves(Tables) == 0);

    Before = Asserts;
    CHECK(MiArm64BuildKvaShadow(Tables, Physical, 0xFFFFF80001400000ULL) == 0);
    CHECK(Asserts > Before && ShadowLeaves(Tables) == 0);

    printf("arm64-kva-shadow: %%u checks, %%u failures\n", Checks, Failures);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory(prefix='arm64-kva-shadow-') as tmp:
    path = pathlib.Path(tmp)
    (path / 'test.c').write_text(fixture % {'defines': defines, 'detect': detect, 'walk': walk})
    subprocess.run([args.cc, '-std=gnu11', '-O1', '-Wall', '-Wno-unused-function', '-Wno-unused-variable',
                    str(path / 'test.c'), '-o', str(path / 'test')], check=True)
    result = subprocess.run([str(path / 'test')], capture_output=True, text=True, timeout=60)
    print(result.stdout, end='')
    print('arm64-kva-shadow static: %d failures' % failures)
    sys.exit(1 if result.returncode or failures else 0)
