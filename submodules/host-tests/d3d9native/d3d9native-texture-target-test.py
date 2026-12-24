#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A texture level bound as a render or depth target reaches the driver as its texture and subresource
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

source = (pathlib.Path(args.root) / 'dll/directx/reactx/d3d9/device.cpp').read_text()
match = re.search(r'(?ms)^VOID\nD9Device::SendTargets\(VOID\)\n\{.*?^\}\n', source)
if not match:
    print('FAIL D9Device::SendTargets not found in device.cpp')
    sys.exit(1)

fixture = r'''
#include <stdio.h>
typedef void VOID;
typedef void *HANDLE;
typedef unsigned int UINT;
typedef unsigned long ULONG;
typedef unsigned char BOOLEAN;
typedef float FLOAT;
#define TRUE 1
#define FALSE 0
#define D9MaxRenderTargets 4

struct D3DDDIARG_SETRENDERTARGET { UINT RenderTargetIndex; HANDLE hRenderTarget; UINT SubResourceIndex; };
struct D3DDDIARG_SETDEPTHSTENCIL { HANDLE hZBuffer; };
struct D3DDDIARG_VIEWPORTINFO { UINT X, Y, Width, Height; };
struct D3DDDIARG_ZRANGE { FLOAT MinZ, MaxZ; };
struct RECT { long left, top, right, bottom; };
struct D3DVIEWPORT9 { ULONG X, Y, Width, Height; FLOAT MinZ, MaxZ; };

struct D9Resource
{
    HANDLE DriverResource;
};

struct D9Surface
{
    D9Resource* Resource;
    D9Resource* TextureResource;
    UINT Subresource;

    D9Resource* DriverResource() { return Resource; }
    D9Resource* CopyResource(UINT* Index) const
    {
        if (TextureResource != nullptr)
        {
            *Index = Subresource;
            return TextureResource;
        }
        *Index = 0;
        return Resource;
    }
};

static D3DDDIARG_SETRENDERTARGET SentTarget[8];
static int TargetCalls;
static D3DDDIARG_SETDEPTHSTENCIL SentDepth;
static int DepthCalls;

class D9Device
{
public:
    VOID SendTargets(VOID);
    VOID AcquireWriteAccess(D9Surface*) {}
    VOID NoteTopLevelChange(D9Resource*) {}
    long DdiRenderTarget(const D3DDDIARG_SETRENDERTARGET* Target) { SentTarget[TargetCalls++] = *Target; return 0; }
    long DdiDepthStencil(const D3DDDIARG_SETDEPTHSTENCIL* Depth) { SentDepth = *Depth; DepthCalls++; return 0; }
    long DdiViewport(const D3DDDIARG_VIEWPORTINFO*) { return 0; }
    long DdiZRange(const D3DDDIARG_ZRANGE*) { return 0; }
    long DdiScissorRect(const RECT*) { return 0; }

    D9Surface* RenderTargets[D9MaxRenderTargets] = {};
    D9Surface* DepthStencil = nullptr;
    ULONG TargetsDirty = 0;
    BOOLEAN DepthDirty = FALSE;
    BOOLEAN ViewportPending = FALSE;
    D3DVIEWPORT9 CurrentViewport = {};
    RECT ScissorRect = {};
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
    D9Resource Texture = { reinterpret_cast<HANDLE>(0x3000) };
    D9Resource DepthTexture = { reinterpret_cast<HANDLE>(0x4000) };
    D9Resource Standalone = { reinterpret_cast<HANDLE>(0x5000) };
    D9Surface Level = { nullptr, &Texture, 2 };
    D9Surface DepthLevel = { nullptr, &DepthTexture, 0 };
    D9Surface Plain = { &Standalone, nullptr, 0 };

    Device.RenderTargets[0] = &Level;
    Device.RenderTargets[1] = &Plain;
    Device.DepthStencil = &DepthLevel;
    Device.TargetsDirty = 0x3;
    Device.DepthDirty = TRUE;
    Device.SendTargets();

    Check(TargetCalls == 2, "both dirty targets reach the driver");
    Check(SentTarget[0].RenderTargetIndex == 0, "the texture level is sent at its slot");
    Check(SentTarget[0].hRenderTarget == Texture.DriverResource, "a texture level is sent as its texture");
    Check(SentTarget[0].SubResourceIndex == 2, "a texture level is sent with its subresource");
    Check(SentTarget[1].hRenderTarget == Standalone.DriverResource, "a standalone surface is sent as itself");
    Check(SentTarget[1].SubResourceIndex == 0, "a standalone surface is subresource 0");
    Check(DepthCalls == 1 && SentDepth.hZBuffer == DepthTexture.DriverResource,
          "a depth texture level is sent as its texture");
    Check(Device.TargetsDirty == 0 && !Device.DepthDirty, "nothing stays dirty");

    Device.RenderTargets[1] = nullptr;
    Device.DepthStencil = nullptr;
    Device.TargetsDirty = 0x2;
    Device.DepthDirty = TRUE;
    Device.SendTargets();
    Check(TargetCalls == 3 && SentTarget[2].hRenderTarget == nullptr && SentTarget[2].SubResourceIndex == 0,
          "an unbound slot is sent as no target");
    Check(DepthCalls == 2 && SentDepth.hZBuffer == nullptr, "no depth buffer is sent as none");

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
    if result.returncode < 0:
        print('FAIL the test crashed with signal %d' % -result.returncode)
        raise SystemExit(1)
    raise SystemExit(result.returncode)
