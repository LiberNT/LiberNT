#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Only the first processor to take a platform NMI reports it; the others stop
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
source = (pathlib.Path(args.root) / 'hal/halx86/generic/nmi.c').read_text()

flag = re.search(r'(?m)^(?:volatile )?\w+ HalpNMIInProgress;\n', source)
function = re.search(r'(?ms)^VOID\nNTAPI\nHalHandleNMI\(.*?^\}\n', source)
if not flag or not function:
    print('FAIL: HalHandleNMI not found in nmi.c')
    sys.exit(1)

fixture = r'''
#include <stdio.h>
#include <setjmp.h>
typedef unsigned char UCHAR, BOOLEAN;
typedef unsigned int ULONG;
typedef long LONG;
typedef unsigned long ULONG_PTR;
typedef void VOID, *PVOID;
typedef union { struct { UCHAR Low:6; UCHAR ChannelCheck:1; UCHAR ParityCheck:1; }; UCHAR Bits; } SYSTEM_CONTROL_PORT_B_REGISTER;
#define TRUE 1
#define FALSE 0
#define NTAPI
#define IN
#define NULL ((void *)0)
#define SYSTEM_CONTROL_PORT_B 0x61
#define SCREEN_WIDTH 640
#define SCREEN_HEIGHT 480
#define BV_COLOR_RED 4
#define BV_COLOR_WHITE 15
#define MACHINE_TYPE_EISA 2
#define UNIMPLEMENTED ((void)0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define ERROR_DBGBREAK(...) ((void)0)
static int Failures;
#define CHECK(x) do { if (!(x)) { printf("FAIL: %s (line %d)\n", #x, __LINE__); Failures++; } } while (0)
static jmp_buf Cpu[2];
static int Current, Stopped[2], Repaints, Reports, BreakIns;
/* a processor that reaches a freeze loop has stopped: return to the test */
#define NOTHING (Stopped[Current]++, longjmp(Cpu[Current], 1))
static LONG InterlockedCompareExchange(volatile LONG *Target, LONG Exchange, LONG Comparand)
{ LONG Old = *Target; if (Old == Comparand) *Target = Exchange; return Old; }
static ULONG HalpBusType;
static ULONG_PTR KiBugCheckData[5];
static int KeServiceDescriptorTable;
static BOOLEAN KdDebuggerNotPresent, KdDebuggerEnabled = TRUE;
static UCHAR __inbyte(int Port) { (void)Port; return 0x80; }
static void SecondProcessor(void);
static BOOLEAN InbvIsBootDriverInstalled(void) { return TRUE; }
static void InbvAcquireDisplayOwnership(void) { if (Current == 0) SecondProcessor(); }
static void InbvResetDisplay(void) { Repaints++; }
static void InbvSolidColorFill(int a, int b, int c, int d, int e) { (void)a; (void)b; (void)c; (void)d; (void)e; }
static void InbvSetScrollRegion(int a, int b, int c, int d) { (void)a; (void)b; (void)c; (void)d; }
static void InbvSetTextColor(int c) { (void)c; }
static void InbvInstallDisplayStringFilter(void *f) { (void)f; }
static void InbvEnableDisplayString(BOOLEAN e) { (void)e; }
static void InbvDisplayString(const char *s) { (void)s; Reports++; }
static void KeEnterKernelDebugger(void) { BreakIns++; }
''' + flag.group(0) + function.group(0) + r'''
/* the same NMI arrives on a second processor while the first is still reporting it */
static void SecondProcessor(void)
{
    Current = 1;
    if (!setjmp(Cpu[1]))
        HalHandleNMI(NULL);
    Current = 0;
}

int main(void)
{
    if (!setjmp(Cpu[0]))
        HalHandleNMI(NULL);
    CHECK(Stopped[0] == 1);
    CHECK(Stopped[1] == 1);
    CHECK(Repaints == 1);
    CHECK(BreakIns == 1);
    CHECK(HalpNMIInProgress != 0);
    if (Failures)
        return 1;
    printf("hal NMI election: ok\n");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as temp:
    c = pathlib.Path(temp) / 'nmi.c'
    exe = pathlib.Path(temp) / 'nmi'
    c.write_text(fixture)
    subprocess.run([args.cc, '-O1', '-w', str(c), '-o', str(exe)], check=True)
    result = subprocess.run([str(exe)])
    sys.exit(1 if result.returncode else 0)
