# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that opening and closing the display device does not log at the trace level
# COPYRIGHT:   Copyright 2026 LiberNT contributors

from pathlib import Path
import subprocess
import sys
import tempfile

driver = Path(sys.argv[1]).resolve() / 'drivers/directx/dxgkrnl'
with tempfile.TemporaryDirectory() as temp:
    path = Path(temp)
    display = (driver / 'display.c').read_text()
    start = display.index('static NTSTATUS\nNTAPI\nDxgkpDisplayCreate(')
    end = display.index('\n}', display.index('DxgkpDisplayClose(', start)) + 2
    fixture = r'''
#include <assert.h>
#include <stdio.h>
#include <stddef.h>
#define _In_
#define NTAPI
#define STATUS_SUCCESS 0
#define STATUS_DELETE_PENDING (-1)
#define UNREFERENCED_PARAMETER(p) (void)(p)
#define InterlockedCompareExchange(p,n,c) (*(p))
#define DxgkpDisplayBridgeFromDevice(d) (d)
#define IoCompleteRequest(i,n) (++completed)
#define DXGKRNL_TRACE(...) (++traces)
#define DXGKRNL_VERBOSE(...) (++verbose)
typedef int NTSTATUS;
typedef struct { int RemovePending; } BRIDGE, *PDEVICE_OBJECT, *PDXGKP_DISPLAY_BRIDGE;
typedef struct { struct { int Status, Information; } IoStatus; } IRP, *PIRP;
static int completed, traces, verbose;
''' + display[start:end] + r'''
int main(void)
{
    BRIDGE bridge = {0};
    IRP irp;
    NTSTATUS status;
    for (int i = 0; i < 1000; ++i)
    {
        status = DxgkpDisplayCreate(&bridge, &irp);
        assert(status == STATUS_SUCCESS);
        status = DxgkpDisplayClose(&bridge, &irp);
        assert(status == STATUS_SUCCESS);
    }
    bridge.RemovePending = 1;
    status = DxgkpDisplayCreate(&bridge, &irp);
    assert(status == STATUS_DELETE_PENDING);
    assert(irp.IoStatus.Status == STATUS_DELETE_PENDING && !irp.IoStatus.Information);
    assert(completed == 2001);
    printf("display open/close traces=%d verbose=%d\n", traces, verbose);
    return traces != 0 || verbose != 2000;
}
'''
    subprocess.run(['cc', '-std=c11', '-x', 'c', '-', '-o', path / 'trace'], input=fixture, text=True, check=True)
    subprocess.run([path / 'trace'], check=True)
