#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Initial child connection is queried for polled and interruptible outputs even when the miniport reports connection changes
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'drivers/directx/dxgkrnl/child_core.c').read_text()

match = re.search(r'(?ms)^BOOLEAN\nDxgkChildConnectionFromStatusQuery\(.*?^\}\n', source)
if not match:
    raise RuntimeError('DxgkChildConnectionFromStatusQuery not found in child_core.c')

fixture = r'''
#include <stdio.h>
typedef unsigned char BOOLEAN;
#define TRUE 1
#define FALSE 0
#define _In_
typedef enum {
    HpdAwarenessUninitialized = 0,
    HpdAwarenessAlwaysConnected = 1,
    HpdAwarenessNone = 2,
    HpdAwarenessPolled = 3,
    HpdAwarenessInterruptible = 4
} DXGK_CHILD_DEVICE_HPD_AWARENESS;
'''

harness = r'''
static int Failures;
static void Check(int Condition, const char *What)
{
    if (!Condition)
    {
        printf("FAIL %s\n", What);
        Failures++;
    }
}

int main(void)
{
    Check(!DxgkChildConnectionFromStatusQuery(HpdAwarenessUninitialized), "an uninitialized child needs no status query");
    Check(!DxgkChildConnectionFromStatusQuery(HpdAwarenessAlwaysConnected), "an always-connected child needs no status query");
    Check(!DxgkChildConnectionFromStatusQuery(HpdAwarenessNone), "a child without HPD needs no status query");
    Check(DxgkChildConnectionFromStatusQuery(HpdAwarenessPolled), "a polled output needs its initial status queried");
    Check(DxgkChildConnectionFromStatusQuery(HpdAwarenessInterruptible), "an interruptible output needs its initial status queried");

    printf("%s: %d failure(s)\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
'''

program = fixture + match.group(0) + '\n' + harness
with tempfile.TemporaryDirectory() as temp:
    path = pathlib.Path(temp) / 'test.c'
    binary = pathlib.Path(temp) / 'test'
    path.write_text(program)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-o', str(binary), str(path)], check=True)
    result = subprocess.run([str(binary)])
    raise SystemExit(result.returncode)
