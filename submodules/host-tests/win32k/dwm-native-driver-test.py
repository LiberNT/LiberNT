#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The compositor only leaves software rendering for an adapter that renders in hardware
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'base/system/dwm/gpud3d.cpp').read_text()
function = ''
for name in ('BOOL HasNativeDriver(', 'BOOL RendersInHardware(', '\nDwmD3dOutputMoved('):
    start = source.find(name)
    if start >= 0:
        function += source[start:source.index('\n}', start) + 2] + '\n'
function = function.replace('\nDwmD3dOutputMoved(', '\nBOOL DwmD3dOutputMoved(')

program = r'''
#include <cstdio>
#include <cstring>
typedef int BOOL, NTSTATUS;
typedef unsigned UINT;
typedef wchar_t WCHAR;
typedef void VOID;
#define FALSE 0
#define TRUE 1
struct LUID { unsigned LowPart; int HighPart; };
struct D3DKMT_OPENADAPTERFROMLUID { LUID AdapterLuid; UINT hAdapter; };
struct D3DKMT_CLOSEADAPTER { UINT hAdapter; };
struct D3DKMT_UMDFILENAMEINFO { int Version; WCHAR UmdFileName[260]; };
struct D3DKMT_ADAPTERTYPE { UINT RenderSupported : 1; UINT DisplaySupported : 1; UINT SoftwareDevice : 1; };
struct D3DKMT_QUERYADAPTERINFO { UINT hAdapter; int Type; void *pPrivateDriverData; UINT PrivateDriverDataSize; };
enum { KMTUMDVERSION_DX11 = 2, KMTQAITYPE_UMDRIVERNAME = 1, KMTQAITYPE_ADAPTERTYPE = 15 };
static D3DKMT_ADAPTERTYPE Adapter;
static bool Named, OpenFails, QueryFails;
static int Opened;
static NTSTATUS D3DKMTOpenAdapterFromLuid(D3DKMT_OPENADAPTERFROMLUID *) { if (OpenFails) return -1; ++Opened; return 0; }
static NTSTATUS D3DKMTCloseAdapter(D3DKMT_CLOSEADAPTER *) { --Opened; return 0; }
static NTSTATUS D3DKMTQueryAdapterInfo(D3DKMT_QUERYADAPTERINFO *Query)
{
    if (QueryFails) return -1;
    if (Query->Type == KMTQAITYPE_ADAPTERTYPE) memcpy(Query->pPrivateDriverData, &Adapter, sizeof(Adapter));
    else if (Named) static_cast<D3DKMT_UMDFILENAMEINFO *>(Query->pPrivateDriverData)->UmdFileName[0] = L'x';
    return 0;
}
static struct { BOOL Active, Software; LUID OutputAdapterLuid; int Width, Height; } State = {1, 1, {1, 0}, 2560, 1440};
static BOOL SameLayout = 1;
static BOOL LayoutKept(int Width, int Height) { return SameLayout && Width == State.Width && Height == State.Height; }
static BOOL UseSoftware;
static BOOL ScansOutPrimaryOutput(const LUID &) { return 1; }
FUNCTION
static int Failures;
static void Check(const char *Name, D3DKMT_ADAPTERTYPE Type, bool HasName, BOOL Expected)
{
    Adapter = Type;
    Named = HasName;
    if ((DwmD3dOutputMoved() != FALSE) != (Expected != FALSE) || Opened != 0)
    {
        printf("FAIL %s\n", Name);
        ++Failures;
    }
}
int main()
{
    Check("a GPU that shows and renders", {1, 1, 0}, true, 1);
    Check("a GPU without a user mode driver", {1, 1, 0}, false, 0);
    Check("a display that cannot render", {0, 1, 0}, true, 0);
    Check("the software renderer", {1, 0, 1}, true, 0);
    Adapter = {1, 0, 1};
    Named = true;
    if (!HasNativeDriver({1, 0}))
    {
        puts("FAIL the software renderer has a driver");
        ++Failures;
    }
    State.Software = 0;
    Check("a compositor that already renders in hardware", {1, 1, 0}, true, 0);
    SameLayout = 0;
    Check("a display layout that changed", {1, 1, 0}, true, 1);
    SameLayout = 1;
    State.Software = 1;
    QueryFails = true;
    Check("an adapter that answers nothing", {1, 1, 0}, true, 0);
    OpenFails = true;
    Check("an adapter that cannot be opened", {1, 1, 0}, true, 0);
    if (!Failures) puts("dwm native driver: PASS");
    return Failures != 0;
}
'''
with tempfile.TemporaryDirectory() as directory:
    binary = pathlib.Path(directory) / 'test'
    subprocess.run([args.cc, '-std=c++17', '-w', '-x', 'c++', '-', '-lstdc++', '-o', binary],
                   input=program.replace('FUNCTION', function), text=True, check=True)
    raise SystemExit(subprocess.call([binary]))
