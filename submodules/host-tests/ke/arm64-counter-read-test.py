# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Verifies that ARM64 generic timer reads and compare writes are synchronized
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


def function(path, name):
    text = (root / path).read_text()
    match = re.search(r'^(?:[A-Za-z_][\w ]*\n)*[^\n]*\b' + name + r'\((?:VOID|void)?\)\s*\{', text, re.M)
    if not match:
        match = re.search(r'^(?:[A-Za-z_]\w*\n)*[^\n;]*\b' + name + r'\([^;{]*\)\s*\{', text, re.M)
    start = match.start()
    depth = 0
    end = text.index('{', start)
    while True:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
        if depth == 0:
            return text[start:end] + '\n'


hal = function('ntos/hal/armcommon/gic/gic_internal.h', 'HalpReadCntvct')
kernel = function('ntos/ke/arm64/interrupt.c', 'KiArm64ReadCounter')
compare = function('ntos/ke/arm64/interrupt.c', 'KiArm64WriteTimerCompare')
user = function('dll/ntdll/rtl/arm64/perfctr.c', 'RtlpArchQueryPerformanceCounter')
user_defines = '\n'.join(re.findall(r'^#define RTL_ARM64_\w+ +\S+$', (root / 'dll/ntdll/rtl/arm64/perfctr.c').read_text(), re.M))

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define VOID void
#define _Out_
#define FORCEINLINE static inline
#define TRUE 1
#define FALSE 0
typedef unsigned char BOOLEAN;
typedef unsigned short USHORT;
typedef uint64_t ULONG64, ULONGLONG;
typedef int64_t LONGLONG;
typedef union { LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;

static unsigned Checks, Failures, Isb, Reads, Unordered, Writes;
static int Synchronized, Pending;
static char LastWrite[32];
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("FAIL %%s:%%d %%s\n", __FILE__, __LINE__, #e); } } while (0)

static ULONG64 ReadSysreg(const char *Name)
{
    if (!strcmp(Name, "CNTVCT_EL0") || !strcmp(Name, "CNTPCT_EL0"))
    {
        Reads++;
        Unordered += !Synchronized;
        Synchronized = 0;
        return 1000;
    }
    return 0;
}

static void Barrier(const char *Name)
{
    if (!strcmp(Name, "isb"))
    {
        Isb++;
        Synchronized = 1;
        Pending = 0;
    }
}

static void WriteSysreg(const char *Name, ULONG64 Value)
{
    (void)Value;
    Writes++;
    Pending = 1;
    snprintf(LastWrite, sizeof(LastWrite), "%%s", Name);
}

static void Load(void) { Synchronized = 0; }

#define ARM64_READ_SYSREG(r) ReadSysreg(#r)
#define ARM64_WRITE_SYSREG(r, v) WriteSysreg(#r, (ULONG64)(v))
#define ARM64_ISB() Barrier("isb")
#define ARM64_DMB(x) Barrier(#x)

static BOOLEAN KiArm64UseVirtualTimer;
static struct { USHORT QpcData; ULONG64 QpcBias; ULONG64 QpcFrequency; } SharedUser = { 1, 5, 0 };
#define SharedUserData (&SharedUser)

%(hal)s
%(kernel)s
%(compare)s
%(user_defines)s
%(user)s

int main(void)
{
    LARGE_INTEGER Counter;

    Load(); Reads = Unordered = 0;
    (void)HalpReadCntvct();
    CHECK(Reads == 1 && Unordered == 0);

    KiArm64UseVirtualTimer = 1;
    Load(); Reads = Unordered = 0;
    (void)KiArm64ReadCounter();
    CHECK(Reads == 1 && Unordered == 0);
    KiArm64UseVirtualTimer = 0;
    Load(); Reads = Unordered = 0;
    (void)KiArm64ReadCounter();
    CHECK(Reads == 1 && Unordered == 0);

    KiArm64UseVirtualTimer = 1;
    Writes = 0;
    KiArm64WriteTimerCompare(1234);
    CHECK(Writes == 1 && !strcmp(LastWrite, "CNTV_CVAL_EL0") && Pending == 0);
    KiArm64UseVirtualTimer = 0;
    Writes = 0;
    KiArm64WriteTimerCompare(1234);
    CHECK(Writes == 1 && !strcmp(LastWrite, "CNTP_CVAL_EL0") && Pending == 0);

    Load(); Reads = Unordered = 0;
    CHECK(RtlpArchQueryPerformanceCounter(&Counter));
    CHECK(Reads == 1 && Unordered == 0 && Counter.QuadPart == 1005);

    printf("arm64-counter-read: %%u checks, %%u failures\n", Checks, Failures);
    return Failures != 0;
}
'''

text = fixture % {'hal': hal, 'kernel': kernel, 'compare': compare, 'user': user, 'user_defines': user_defines}

with tempfile.TemporaryDirectory(prefix='ke-counter-read-') as tmp:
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
    if result.returncode != 0:
        raise SystemExit(result.returncode)
