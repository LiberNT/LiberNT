#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     autochk * checks the volume that holds the system root even when its disk reports removable media
# COPYRIGHT:   Copyright 2026 LiberNT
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
source = (pathlib.Path(args.root) / 'base/system/autochk/autochk.c').read_text()

loop = re.search(r"for \(i = 0; i <= 'Z'-'A'; i\+\+\)\s*\{\s*if \((.*?)\)\s*\{\s*_swprintf", source, re.S)
if not loop:
    print('FAIL: the loop over all drives was not found in autochk.c')
    sys.exit(1)
helper = re.search(r'(?ms)^static BOOLEAN\nAutochkChecksDrive\(.*?^\}\n', source)

fixture = r'''
#include <stdio.h>
#include <wctype.h>
typedef unsigned char UCHAR, BOOLEAN;
typedef unsigned int ULONG;
typedef unsigned short WCHAR;
#define IN
#define TRUE 1
#define FALSE 0
#define DOSDEVICE_DRIVE_REMOVABLE 2
#define DOSDEVICE_DRIVE_FIXED 3
#define RtlUpcaseUnicodeChar(c) ((WCHAR)towupper(c))
static struct { WCHAR NtSystemRoot[260]; } UserData = { { 'C', ':', '\\', 'W', 'i', 'n', 'd', 'o', 'w', 's', 0 } };
#define SharedUserData (&UserData)
static struct { struct { ULONG DriveMap; UCHAR DriveType[32]; } Query; } DeviceMap;
''' + (helper.group(0) if helper else '') + r'''
static int Checks(ULONG i) { return (''' + loop.group(1) + r''') ? 1 : 0; }
int main(void)
{
    int Failures = 0;
    DeviceMap.Query.DriveMap = (1 << 2) | (1 << 3) | (1 << 4);
    DeviceMap.Query.DriveType[2] = DOSDEVICE_DRIVE_REMOVABLE;
    DeviceMap.Query.DriveType[3] = DOSDEVICE_DRIVE_FIXED;
    DeviceMap.Query.DriveType[4] = DOSDEVICE_DRIVE_REMOVABLE;
    DeviceMap.Query.DriveType[5] = DOSDEVICE_DRIVE_FIXED;
    if (!Checks(2)) { printf("FAIL: C:, the removable disk that holds the system root, is not checked\n"); Failures++; }
    if (!Checks(3)) { printf("FAIL: the fixed disk D: is not checked\n"); Failures++; }
    if (Checks(4)) { printf("FAIL: the removable disk E: is checked\n"); Failures++; }
    if (Checks(5)) { printf("FAIL: F:, which no device maps, is checked\n"); Failures++; }
    if (Failures)
        return 1;
    printf("PASS\n");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.c').write_text(fixture)
    build = subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-o', str(path / 'test'), str(path / 'test.c')],
                           capture_output=True, text=True)
    if build.returncode:
        print(build.stdout + build.stderr)
        print('FAIL: the fixture does not build')
        sys.exit(1)
    run = subprocess.run([str(path / 'test')], capture_output=True, text=True)
    print(run.stdout, end='')
    sys.exit(run.returncode)
