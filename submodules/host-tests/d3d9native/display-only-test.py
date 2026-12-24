#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Direct3D 9 keeps a display whose adapter has no renderer and no user mode driver
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True, type=pathlib.Path)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = args.root / 'dll/directx/reactx/d3d9'


def function(file, name):
    match = re.search(r'(?ms)^(?:_\w+_\n)?(?:static\n)?\w+\*?\n' + name + r'\(\n.*?^\}\n', (root / file).read_text())
    assert match, name + ' not found in ' + file
    return match.group(0)


program = r'''
#include <cstdio>
#define _In_
#define _Inout_
#define D9Trace(...)
#define NT_SUCCESS(x) ((x) >= 0)
#define TRUE true
#define FALSE false
typedef void VOID;
typedef bool BOOLEAN;
typedef int NTSTATUS;
typedef void *HDC;
typedef unsigned UINT, D3DKMT_HANDLE;
struct LUID { unsigned LowPart; int HighPart; };
struct D3DKMT_OPENADAPTERFROMHDC { HDC hDc; D3DKMT_HANDLE hAdapter; LUID AdapterLuid; UINT VidPnSourceId; };
struct D3DKMT_CLOSEADAPTER { D3DKMT_HANDLE hAdapter; };
struct D3DKMT_UMDFILENAMEINFO { int Version; };
struct D3DKMT_ADAPTERTYPE { UINT RenderSupported : 1, DisplaySupported : 1, SoftwareDevice : 1, IndirectDisplayDevice : 1; };
enum { KMTUMDVERSION_DX9, KMTUMDVERSION_DX12, KMTQAITYPE_ADAPTERTYPE };
struct D9Adapter { D3DKMT_HANDLE KernelAdapter; LUID AdapterLuid; UINT SourceId; const char *DeviceName; };
static struct { BOOLEAN HasWddmDriver; } D9State;
static int Closed;
static bool Driver9, Driver12;
static D3DKMT_ADAPTERTYPE Kind;
static int OpenHdc(D3DKMT_OPENADAPTERFROMHDC *Open) { Open->hAdapter = 7; Open->VidPnSourceId = 2; return 0; }
static int CloseIt(D3DKMT_CLOSEADAPTER *Close) { Closed += Close->hAdapter == 7; return 0; }
struct KmtThunks { int (*OpenAdapterFromHdc)(D3DKMT_OPENADAPTERFROMHDC *); int (*CloseAdapter)(D3DKMT_CLOSEADAPTER *); };
static const KmtThunks *RxGetKmtThunks() { static const KmtThunks Thunks = { OpenHdc, CloseIt }; return &Thunks; }
static HDC CreateDCA(const char *, const char *, void *, void *) { return nullptr; }
static void DeleteDC(HDC) {}
static bool D9QueryUmdName(D3DKMT_HANDLE, int Version, D3DKMT_UMDFILENAMEINFO *)
{ return Version == KMTUMDVERSION_DX9 ? Driver9 : Driver12; }
static int D9QueryKernel(D3DKMT_HANDLE Adapter, int, void *Data, UINT)
{ *static_cast<D3DKMT_ADAPTERTYPE *>(Data) = Kind; return Adapter == 7 ? 0 : -1; }
'''
program += function('umd.cpp', 'D9IsSoftwareAdapter') + function('adapter.cpp', 'D9OpenAdapter')
program += r'''
static int Failures;
static void Check(const char *Name, bool Nine, bool Twelve, D3DKMT_ADAPTERTYPE Type, bool Expected)
{
    D9Adapter Adapter = { 1, {}, 1, "\\\\.\\DISPLAY1" };
    Driver9 = Nine;
    Driver12 = Twelve;
    Kind = Type;
    Closed = 0;
    D9State.HasWddmDriver = false;
    D9OpenAdapter(&Adapter);
    if ((Adapter.KernelAdapter == 7) != Expected || Closed != !Expected || D9State.HasWddmDriver != Expected ||
        Adapter.SourceId != (Expected ? 2u : 0u))
    {
        printf("FAIL %s\n", Name);
        Failures++;
    }
}
int main()
{
    Check("a full adapter with a driver", true, true, { 1, 1, 0, 0 }, true);
    Check("a full adapter with a Direct3D 12 driver only", false, true, { 1, 1, 0, 0 }, true);
    Check("a full adapter without a driver", false, false, { 1, 1, 0, 0 }, false);
    Check("a display-only adapter", false, false, { 0, 1, 0, 0 }, true);
    Check("an indirect display", false, false, { 0, 1, 0, 1 }, false);
    printf("%s\n", Failures ? "FAIL" : "PASS");
    return Failures != 0;
}
'''
with tempfile.TemporaryDirectory() as directory:
    binary = pathlib.Path(directory) / 'test'
    subprocess.run([args.cc, '-x', 'c++', '-std=c++17', '-o', binary, '-'], input=program, text=True, check=True)
    raise SystemExit(subprocess.run([binary], cwd=directory).returncode)
