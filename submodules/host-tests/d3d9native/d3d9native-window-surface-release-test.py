#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Releasing a window surface the driver never opened does not call the driver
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

source = (pathlib.Path(args.root) / 'dll/directx/reactx/d3d9/present.cpp').read_text()
match = re.search(r'(?ms)^VOID\nD9Device::ReleaseWindowSurface\(VOID\)\n\{.*?^\}\n', source)
if not match:
    print('FAIL D9Device::ReleaseWindowSurface not found in present.cpp')
    sys.exit(1)

fixture = r'''
#include <stdio.h>
#include <stdint.h>
typedef void VOID;
typedef void *HANDLE;
typedef unsigned int UINT;

static int Drained;
static int Destroyed;
static HANDLE DestroyedResource;

static long DestroyResource(HANDLE Device, HANDLE Resource)
{
    (void)Device;
    Destroyed++;
    DestroyedResource = Resource;
    return 0;
}

struct D9Resource
{
    HANDLE DriverResource;
};

struct DeviceFuncs
{
    long (*pfnDestroyResource)(HANDLE, HANDLE);
};

class D9Device
{
public:
    VOID ReleaseWindowSurface(VOID);
    VOID DrainBatch(VOID) { Drained++; }

    DeviceFuncs DeviceFunctions = { DestroyResource };
    HANDLE DriverDevice = reinterpret_cast<HANDLE>(0x1000);
    D9Resource* WindowSurface = nullptr;
    UINT WindowShare = 7;
};
'''

harness = r'''
static int Failures;
static void Check(bool Condition, const char *What)
{
    if (!Condition)
    {
        printf("FAIL %s\n", What);
        Failures++;
    }
}

int main()
{
    D9Device Device;

    Device.WindowSurface = new D9Resource{ nullptr };
    Device.ReleaseWindowSurface();
    Check(Destroyed == 0, "a surface the driver never opened is not destroyed through the driver");
    Check(Drained == 0, "nothing is drained for a surface the driver never opened");
    Check(Device.WindowSurface == nullptr && Device.WindowShare == 0, "the surface is released");

    Device.WindowSurface = new D9Resource{ reinterpret_cast<HANDLE>(0x2000) };
    Device.WindowShare = 7;
    Device.ReleaseWindowSurface();
    Check(Drained == 1, "the batch drains before the driver destroys an opened surface");
    Check(Destroyed == 1 && DestroyedResource == reinterpret_cast<HANDLE>(0x2000),
          "an opened surface is destroyed through the driver once");
    Check(Device.WindowSurface == nullptr && Device.WindowShare == 0, "the opened surface is released");

    Device.ReleaseWindowSurface();
    Check(Destroyed == 1 && Drained == 1, "releasing nothing does nothing");

    printf("%s: %d failure(s)\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
'''

program = fixture + match.group(0) + '\n' + harness
with tempfile.TemporaryDirectory() as temp:
    path = pathlib.Path(temp) / 'test.cpp'
    binary = pathlib.Path(temp) / 'test'
    path.write_text(program)
    subprocess.run([args.cc, '-x', 'c++', '-std=c++17', '-Wall', '-o', str(binary), str(path), '-lstdc++'], check=True)
    result = subprocess.run([str(binary)])
    raise SystemExit(result.returncode)
