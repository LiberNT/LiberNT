# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Bound every signed miniport interval to the remaining deadline
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (args.root / 'drivers/directx/dxgkrnl/adapter.c').read_text()
header = (args.root / 'sdk/include/ddk/dispmprt.h').read_text()
fixture = r"""
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <assert.h>
typedef int NTSTATUS, KPROCESSOR_MODE, BOOLEAN, KWAIT_REASON;
typedef unsigned ULONG;
typedef uintptr_t ULONG_PTR;
typedef int64_t LONGLONG;
typedef void *PVOID;
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER;
typedef struct {
    ULONG Size;
    ULONG_PTR OwnerTag;
    BOOLEAN OsHandled,TimeoutTriggered;
    LARGE_INTEGER StartTick,Timeout;
} DXGK_TIMED_OPERATION;
#define _Inout_
#define _In_
#define _In_opt_
#define STATUS_SUCCESS 0
#define STATUS_TIMEOUT 1
#define STATUS_INVALID_PARAMETER -1
#define NT_SUCCESS(s) ((s)>=0)
#define ASSERT assert
#define min(a,b) ((a)<(b)?(a):(b))
#define RtlZeroMemory(p,n) memset(p,0,n)
#define KeQueryTimeIncrement() 10000U
#define KeQueryTickCount(p) ((p)->QuadPart=tick)
#define KeDelayExecutionThread(m,a,t) (duration=(t)->QuadPart,STATUS_SUCCESS)
#define KeWaitForSingleObject(o,r,m,a,t) (duration=(t)->QuadPart,STATUS_SUCCESS)
#define DxgkpTimedOperationExpire(op) ((op)->TimeoutTriggered=1,STATUS_TIMEOUT)
static LONGLONG tick=50, duration;
"""
fixture += next(line for line in header.splitlines() if line.startswith('#define DXGK_TIMED_OPERATION_TIMEOUT_MAX_SECONDS')) + '\n'
start = source.rindex('static NTSTATUS\nDxgkpTimedOperationStartTagged(')
if 'static LONGLONG\nDxgkpBoundedInterval(' in source:
    start = source.index('static LONGLONG\nDxgkpBoundedInterval(')
fixture += source[start:source.index('static NTSTATUS\nDxgkpTimedOperationExpire(',start)]
fixture += source[source.index('static NTSTATUS\nDxgkpTimedOperationDelay('):source.index('/*\n * DxgkServicesDebugReport')]
fixture += r"""
#define CHECK(x) do { if (!(x)) { printf("FAIL %s\n",#x); ++failures; } } while(0)
int main(void)
{
    int failures=0;
    DXGK_TIMED_OPERATION op;
    LARGE_INTEGER limit={INT64_MIN};
    CHECK(!DxgkpTimedOperationStartTagged(&op,&limit,1,17));
    CHECK(op.Timeout.QuadPart==5000 && op.StartTick.QuadPart==50 && op.OwnerTag==17 && op.OsHandled);
    limit.QuadPart=-10001;
    CHECK(!DxgkpTimedOperationStartTagged(&op,&limit,0,0));
    CHECK(op.Timeout.QuadPart==2);
    ++tick;
    LONGLONG inputs[]={INT64_MIN,INT64_MAX,-10001,10001,-87,87,0};
    LONGLONG expected[]={-10000,-10000,-10000,-10000,-87,-87,0};
    for (unsigned i=0;i<sizeof(inputs)/sizeof(inputs[0]);i++)
    {
        LARGE_INTEGER wait={inputs[i]};
        duration=1;
        CHECK(!DxgkpTimedOperationDelay(&op,0,0,&wait) && duration==expected[i]);
        duration=1;
        CHECK(!DxgkpTimedOperationWaitForSingleObject(&op,&op,0,0,0,&wait) && duration==expected[i]);
    }
    CHECK(!DxgkpTimedOperationWaitForSingleObject(&op,&op,0,0,0,NULL) && duration==-10000);
    ++tick;
    CHECK(DxgkpTimedOperationDelay(&op,0,0,&limit)==STATUS_TIMEOUT && op.TimeoutTriggered);
    return failures!=0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    binary = Path(tmp) / 'interval'
    subprocess.run([args.cc, '-std=c11', '-fwrapv', '-x', 'c', '-', '-o', binary], input=fixture, text=True, check=True)
    raise SystemExit(subprocess.run([binary]).returncode)
