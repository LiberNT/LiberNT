# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Verifies that an ARM64 address space switch never pairs user tables with another process's ASID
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

header = (pathlib.Path(args.root) / 'ntos/include/internal/arm64/ke.h').read_text()
src = kt.Sources(args.root)
src.text['ke.h'] = header
switch = src.definition('ke.h', 'KiArm64WriteUserTtbr')
defines = '\n'.join(re.findall(r'^#define KI_ARM64_TTBR\w+ +\S+$', header, re.M))

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define VOID void
#define _In_
#define FORCEINLINE static inline
#define TRUE 1
#define FALSE 0
typedef unsigned char UCHAR;
typedef unsigned short USHORT;
typedef unsigned char BOOLEAN;
typedef uint64_t ULONGLONG;

static unsigned Checks, Failures, Asserts;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("FAIL %%s:%%d %%s\n", __FILE__, __LINE__, #e); } } while (0)
#define ASSERT(e) do { if (!(e)) Asserts++; } while (0)

%(defines)s

#define EMPTY_ROOT 0x40001000ULL
#define KERNEL_ROOT 0x40002800ULL
#define ROOT_A 0x40010000ULL
#define ROOT_B 0x40020000ULL
#define DAIF_ALL 0x3c0ULL

static ULONGLONG KiArm64EmptyUserRootPhysical;
static ULONGLONG Ttbr0, Ttbr1, Daif;
static unsigned Writes, Isbs, Tlbis, DsbIsh, DsbIshst, Order;
static unsigned FirstWrite, LastWrite, LastIsb, FirstDsbIshst, LastTlbi, LastDsbIsh, Restore;
static ULONGLONG Walkable[2];
static USHORT WalkableAsid[2];

static ULONGLONG Asid(ULONGLONG Ttbr) { return Ttbr >> KI_ARM64_TTBR_ASID_SHIFT; }

static void Observe(void)
{
    ULONGLONG Table = Ttbr0 & KI_ARM64_TTBR_ADDR_MASK;
    unsigned i, Paired = 0;

    if (Table == EMPTY_ROOT)
        return;
    for (i = 0; i < 2; i++)
        Paired |= (Table == Walkable[i] && Asid(Ttbr1) == WalkableAsid[i]);
    CHECK(Paired);
    if (!Paired)
        printf("  walk of user tables 0x%%llx under ASID %%llu\n", (unsigned long long)Table, (unsigned long long)Asid(Ttbr1));
}

static void WriteSysreg(const char *Name, ULONGLONG Value)
{
    Order++;
    if (!strcmp(Name, "DAIF"))
    {
        Daif = Value;
        Restore = Order;
        return;
    }
    CHECK((Daif & DAIF_ALL) == DAIF_ALL);
    if (!FirstWrite)
        FirstWrite = Order;
    LastWrite = Order;
    Writes++;
    if (!strcmp(Name, "TTBR0_EL1"))
        Ttbr0 = Value;
    else if (!strcmp(Name, "TTBR1_EL1"))
        Ttbr1 = Value;
    else
        CHECK(!"unexpected register");
    Observe();
}

static ULONGLONG ReadSysreg(const char *Name)
{
    CHECK(!strcmp(Name, "DAIF"));
    return Daif;
}

static void Tlbi(const char *Name)
{
    Order++;
    Tlbis++;
    LastTlbi = Order;
    CHECK(!strcmp(Name, "VMALLE1IS"));
}

static void Barrier(const char *Name)
{
    Order++;
    if (!strcmp(Name, "isb"))
    {
        Isbs++;
        LastIsb = Order;
    }
    else if (!strcmp(Name, "ISHST"))
    {
        DsbIshst++;
        if (!FirstDsbIshst)
            FirstDsbIshst = Order;
    }
    else if (!strcmp(Name, "ISH"))
    {
        DsbIsh++;
        LastDsbIsh = Order;
    }
    else
        CHECK(!"unexpected barrier");
}

#define ARM64_READ_SYSREG(r) ReadSysreg(#r)
#define ARM64_WRITE_SYSREG(r, v) WriteSysreg(#r, (ULONGLONG)(v))
#define ARM64_DAIFSET(x) (Order++, Daif |= ((ULONGLONG)(x) << 6))
#define ARM64_DSB(x) Barrier(#x)
#define ARM64_ISB() Barrier("isb")
#define ARM64_TLBI_ALL(x) Tlbi(#x)

%(switch)s

static void Switch(ULONGLONG OldRoot, USHORT OldAsid, ULONGLONG NewRoot, USHORT NewAsid, BOOLEAN FlushAll)
{
    Ttbr0 = OldRoot | ((ULONGLONG)OldAsid << KI_ARM64_TTBR_ASID_SHIFT);
    Ttbr1 = KERNEL_ROOT | ((ULONGLONG)OldAsid << KI_ARM64_TTBR_ASID_SHIFT);
    Daif = 0;
    Writes = Isbs = Tlbis = DsbIsh = DsbIshst = Order = 0;
    FirstWrite = LastWrite = LastIsb = FirstDsbIshst = LastTlbi = LastDsbIsh = Restore = 0;
    Walkable[0] = OldRoot;
    WalkableAsid[0] = OldAsid;
    Walkable[1] = NewRoot;
    WalkableAsid[1] = NewAsid;

    KiArm64WriteUserTtbr(NewRoot, KERNEL_ROOT, NewAsid, FlushAll);

    CHECK(Ttbr0 == (NewRoot | ((ULONGLONG)NewAsid << KI_ARM64_TTBR_ASID_SHIFT)));
    CHECK(Ttbr1 == (KERNEL_ROOT | ((ULONGLONG)NewAsid << KI_ARM64_TTBR_ASID_SHIFT)));
    CHECK(FirstDsbIshst && FirstDsbIshst < FirstWrite);
    CHECK(LastIsb > LastWrite);
    CHECK(Daif == 0 && Restore > LastIsb);
    if (FlushAll)
    {
        CHECK(Tlbis == 1 && LastTlbi > LastWrite && LastDsbIsh > LastTlbi && LastIsb > LastDsbIsh);
    }
    else
    {
        CHECK(Tlbis == 0);
    }
}

int main(void)
{
    KiArm64EmptyUserRootPhysical = EMPTY_ROOT;
    Switch(ROOT_A, 7, ROOT_B, 9, FALSE);
    Switch(ROOT_B, 9, ROOT_A, 7, FALSE);
    Switch(ROOT_A, 0, ROOT_B, 0, TRUE);
    Switch(ROOT_A, 7, ROOT_B, 0, TRUE);
    Switch(ROOT_A, 0, ROOT_B, 5, FALSE);
    Switch(ROOT_B, 5, ROOT_A, 0xBEEF, FALSE);
    Switch(ROOT_A, 0xBEEF, ROOT_B, 0x0100, FALSE);
    CHECK(Asserts == 0);
    printf("arm64-ttbr-switch: %%u checks, %%u failures\n", Checks, Failures);
    return Failures != 0;
}
'''

text = fixture % {'defines': defines, 'switch': switch}

order_failures = 0
order_checks = 0
for source in sorted((pathlib.Path(args.root) / 'ntos/ke/arm64').glob('*.c')) + \
        [pathlib.Path(args.root) / 'ntos/include/internal/arm64/ke.h']:
    body = source.read_text()
    for match in re.finditer(r'ARM64_WRITE_SYSREG\(TTBR[01]_EL1,', body):
        tail = body[match.end():]
        tlbi = re.search(r'ARM64_TLBI', tail)
        isb = re.search(r'ARM64_ISB\(\)', tail)
        order_checks += 1
        if tlbi and (not isb or isb.start() > tlbi.start()):
            order_failures += 1
            line = body.count('\n', 0, match.start()) + 1
            print('FAIL %s:%d: TTBR write reaches a TLBI before an ISB' % (source.name, line))

with tempfile.TemporaryDirectory(prefix='ke-ttbr-switch-') as tmp:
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
    print('arm64-ttbr-order: %d checks, %d failures' % (order_checks, order_failures))
    if result.returncode != 0:
        raise SystemExit(result.returncode)
    if order_failures:
        raise SystemExit(1)
