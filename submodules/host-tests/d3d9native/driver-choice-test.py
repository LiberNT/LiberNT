#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Which of its own Direct3D 9 driver and Direct3D 9 on 12 an adapter is opened with
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=pathlib.Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (args.root / 'dll/directx/reactx/d3d9/umd.cpp').read_text()


def function(name, required=True):
    match = re.search(r'(?ms)^(?:static\n)?\w+\n' + name + r'\(.*?^\}\n', source)
    if match is None:
        assert not required, name
        return ''
    return match.group()


program = r'''
#include <cstdio>
#define _In_
#define _Inout_
#define _Out_writes_(n)
#define D9Trace(...) ((void)0)
#define TRUE true
#define FALSE false
using UINT = unsigned;
using LONG = int;
using BOOLEAN = bool;
enum class D9MappingRequest { None, Native, Mapping };
struct D9Adapter
{
    unsigned KernelAdapter;
    const char *DeviceName;
    BOOLEAN HasDriver, Mapping, MappingImplied;
    D9MappingRequest Request;
};
static struct { LONG Force9On12; BOOLEAN PreferMapping; } D9State;
static bool NativeLoads, MappingLoads, NativeOpens, MappingOpens;
static int Opened, Closed;
static bool Software;
static bool D9DriverUpdating(unsigned) { return false; }
static bool D9IsSoftwareAdapter(const D9Adapter *) { return Software; }
static bool D9LoadDriverModule(D9Adapter *a) { return a->Mapping ? MappingLoads : NativeLoads; }
static bool D9OpenDriverAdapter(D9Adapter *a)
{
    bool ok = a->Mapping ? MappingOpens : NativeOpens;
    Opened += ok;
    return ok;
}
static bool D9ReadDriverAnswers(D9Adapter *, bool) { return true; }
static void D9CloseDriver(D9Adapter *a) { Closed++; a->HasDriver = false; }
static void D9NoteDisplayFormats(D9Adapter *) {}
'''
program += function('D9DriverOrder', False) + function('D9OpenDriver')
program += r'''
enum Result { Nothing, Native, Mapped };
static int Failures;
static void Check(const char *name, bool prefer, int force, D9MappingRequest request, bool native, bool mapping,
                  Result expected, bool implied = false)
{
    D9Adapter adapter = {7, "display", false, false, false, request};
    D9State = {force, prefer};
    NativeLoads = NativeOpens = native;
    MappingLoads = MappingOpens = mapping;
    Opened = Closed = 0;
    bool opened = D9OpenDriver(&adapter, false);
    Result got = !opened ? Nothing : adapter.Mapping ? Mapped : Native;
    if (got != expected || adapter.MappingImplied != implied || opened != adapter.HasDriver || Opened != (expected != Nothing))
    {
        printf("FAIL %s: got %d, expected %d\n", name, got, expected);
        Failures++;
    }
}
int main()
{
    const auto None = D9MappingRequest::None;
    Check("Direct3D 9 keeps the native driver", false, 0, None, true, true, Native);
    Check("Direct3D 9 is translated without a native driver", false, 0, None, false, true, Mapped);
    Check("Direct3D 7 and 8 are translated", true, 0, None, true, true, Mapped);
    Check("Direct3D 7 and 8 keep an old card's native driver", true, 0, None, true, false, Native);
    Check("no driver of either kind", true, 0, None, false, false, Nothing);
    Check("translation forced", false, 1, None, true, true, Mapped);
    Check("translation forced without it", false, 1, None, true, false, Nothing);
    Check("translation forbidden", true, 2, None, true, true, Native);
    Check("translation forbidden without a native driver", true, 2, None, false, true, Nothing);
    Check("the application asks for translation", false, 0, D9MappingRequest::Mapping, true, true, Mapped);
    Check("the application asks for the native driver", true, 0, D9MappingRequest::Native, true, true, Native);
    Check("the application's native driver is missing", false, 0, D9MappingRequest::Native, false, true, Mapped);
    Software = true;
    Check("Direct3D 9 is translated on the software adapter", false, 0, None, true, true, Mapped, true);
    Check("translation forced on the software adapter", false, 1, None, true, true, Mapped);
    Check("the application asks for translation on the software adapter", false, 0, D9MappingRequest::Mapping, true,
          true, Mapped);
    Check("the software adapter's own driver remains", false, 0, None, true, false, Native);
    Check("the application asks for the software adapter's own driver", false, 0, D9MappingRequest::Native, true, true,
          Native);
    return Failures != 0;
}
'''
with tempfile.TemporaryDirectory() as directory:
    binary = pathlib.Path(directory) / 'test'
    subprocess.run([args.cc, '-x', 'c++', '-std=c++17', '-o', binary, '-'], input=program, text=True, check=True)
    raise SystemExit(subprocess.run([binary], cwd=directory).returncode)
