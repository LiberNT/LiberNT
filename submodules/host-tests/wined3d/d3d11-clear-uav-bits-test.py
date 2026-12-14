#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     An integer clear of an unordered access view hands the driver values that fit the channels
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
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
root = pathlib.Path(args.root)
source = (root / 'dll/directx/wine/d3d11/native_uav.inl').read_text()
formats = re.search(r'(?s)typedef enum DXGI_FORMAT\s*\{.*?\}\s*DXGI_FORMAT;', (root / 'sdk/include/psdk/dxgiformat.idl').read_text())
clear = re.search(r'(?ms)^(/\* A clear copies[^\n]*\n)?static void NativeClearBits\(.*?^#undef NATIVE_CLEAR_UAV\n', source)
if not formats or not clear:
    raise RuntimeError('the clear code or the formats were not found')

fixture = r'''
#include <assert.h>
#include <initializer_list>
#include <stdio.h>
#include <string.h>
#define STDMETHODCALLTYPE
typedef unsigned int UINT;
typedef float FLOAT;
struct ID3D11UnorderedAccessView { int object; };
struct D3D11_UNORDERED_ACCESS_VIEW_DESC { DXGI_FORMAT Format; };

struct NativeDevice
{
    int driver_device, locks;
    struct
    {
        void (*pfnClearUnorderedAccessViewUint)(int, int, const UINT[4]);
        void (*pfnClearUnorderedAccessViewFloat)(int, int, const FLOAT[4]);
    } functions;
};

struct NativeLock
{
    NativeDevice *device;
    explicit NativeLock(NativeDevice *d) : device(d) { ++device->locks; }
    ~NativeLock() { --device->locks; }
};

struct NativeUnorderedAccessView : ID3D11UnorderedAccessView
{
    NativeDevice *device;
    int texture, handle;
    D3D11_UNORDERED_ACCESS_VIEW_DESC desc;
};

template<typename T> struct NativeCommandRef
{
    T *object;
    explicit NativeCommandRef(T *o) : object(o) {}
    T *Get() const { return object; }
};

template<typename T> struct NativeCommandArray
{
    T data[4];
    NativeCommandArray(UINT count, const T *values) { assert(count == 4); memcpy(data, values, sizeof(data)); }
    const T *Data() const { return data; }
};

struct NativeContext
{
    NativeDevice *device;
    bool deferred, recording_disabled;
    NativeContext *replay;
    template<typename T> bool Captured(const T &) { return true; }
    template<typename T> void Record(T command) { command(replay); }
    void ClearUnorderedAccessViewUint(ID3D11UnorderedAccessView *object, const UINT values[4]);
    void ClearUnorderedAccessViewFloat(ID3D11UnorderedAccessView *object, const FLOAT values[4]);
};

static void NativeWaitPendingRelease(int, NativeDevice *) {}
static void NativeClearColor(const FLOAT color[4], FLOAT value[4]) { memcpy(value, color, 4 * sizeof(*value)); }
'''

harness = r'''
static UINT Cleared[4];
static int Calls, Failures;

static void ClearUint(int device, int view, const UINT values[4])
{
    assert(device == 1 && view == 2);
    memcpy(Cleared, values, sizeof(Cleared));
    ++Calls;
}

static void ClearFloat(int, int, const FLOAT[4]) {}

int main()
{
    static const struct { DXGI_FORMAT Format; UINT Bits[4]; bool Signed; } Cases[] =
    {
        { DXGI_FORMAT_R32G32B32A32_UINT, { 32, 32, 32, 32 } }, { DXGI_FORMAT_R32_FLOAT, { 32 } }, { DXGI_FORMAT_R32_TYPELESS, { 32 } },
        { DXGI_FORMAT_UNKNOWN, { 32 } }, { DXGI_FORMAT_R16G16B16A16_UINT, { 16, 16, 16, 16 } }, { DXGI_FORMAT_R16G16B16A16_FLOAT, { 16, 16, 16, 16 } },
        { DXGI_FORMAT_R16G16B16A16_SINT, { 16, 16, 16, 16 }, true }, { DXGI_FORMAT_R16G16_SINT, { 16, 16 }, true }, { DXGI_FORMAT_R16_SINT, { 16 }, true },
        { DXGI_FORMAT_R8G8B8A8_SINT, { 8, 8, 8, 8 }, true }, { DXGI_FORMAT_R8G8_SINT, { 8, 8 }, true }, { DXGI_FORMAT_R8_SINT, { 8 }, true }, { DXGI_FORMAT_R32_SINT, { 32 }, true }, { DXGI_FORMAT_R16_UNORM, { 16 } }, { DXGI_FORMAT_R10G10B10A2_UINT, { 10, 10, 10, 2 } },
        { DXGI_FORMAT_R11G11B10_FLOAT, { 11, 11, 10 } }, { DXGI_FORMAT_R8G8B8A8_UINT, { 8, 8, 8, 8 } }, { DXGI_FORMAT_B8G8R8A8_UNORM, { 8, 8, 8, 8 } },
        { DXGI_FORMAT_R8G8_SNORM, { 8, 8 } }, { DXGI_FORMAT_R8_UINT, { 8 } }, { DXGI_FORMAT_B5G6R5_UNORM, { 5, 6, 5 } },
        { DXGI_FORMAT_B5G5R5A1_UNORM, { 5, 5, 5, 1 } }, { DXGI_FORMAT_B4G4R4A4_UNORM, { 4, 4, 4, 4 } },
    };
    static const UINT Values[][4] =
    {
        { ~0u, ~0u, ~0u, ~0u }, { 0x7f800001, 0xff800001, 0x7f807c01, 0xff80fc01 }, { 0x7c017c01, 0xfc02, 0x80000000, 1 },
        { 0x12345678, 0x9abcdef0, 0x0f1e2d3c, 0x4b5a6978 }, { 0, 1, 2, 3 },
    };
    NativeDevice Device = { 1, 0, { ClearUint, ClearFloat } };
    NativeContext Immediate = { &Device, false, false, NULL }, Deferred = { &Device, true, false, &Immediate };

    for (const auto &Case : Cases)
        for (const auto &Value : Values)
            for (NativeContext *Context : { &Immediate, &Deferred })
            {
                NativeUnorderedAccessView View = {};

                View.device = &Device;
                View.handle = 2;
                View.desc.Format = Case.Format;
                Calls = 0;
                Context->ClearUnorderedAccessViewUint(&View, Value);
                if (Calls != 1 || Device.locks != 0)
                {
                    printf("FAIL format %d: %d driver calls, %d locks held\n", Case.Format, Calls, Device.locks);
                    ++Failures;
                }
                for (UINT Channel = 0; Channel < 4 && Case.Bits[Channel]; ++Channel)
                {
                    UINT Wanted = Case.Bits[Channel] == 32 ? Value[Channel] : Value[Channel] & ((1u << Case.Bits[Channel]) - 1);

                    if (Case.Signed && Case.Bits[Channel] == 16)
                        Wanted = static_cast<UINT>(static_cast<int>(static_cast<signed short>(Wanted)));
                    if (Case.Signed && Case.Bits[Channel] == 8)
                        Wanted = static_cast<UINT>(static_cast<int>(static_cast<signed char>(Wanted)));
                    if (Cleared[Channel] != Wanted)
                    {
                        printf("FAIL format %d, channel %u: %#x for %#x, expected %#x\n", Case.Format, Channel, Cleared[Channel], Value[Channel], Wanted);
                        ++Failures;
                    }
                }
            }
    printf("%s: %d failure(s)\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
'''

def sanitizers(work):
    """The sanitizer flags, none for a compiler without their runtime"""
    flags = ['-fsanitize=address,undefined', '-fno-omit-frame-pointer']
    probe = pathlib.Path(work) / 'probe.c'
    probe.write_text('int main(void) { return 0; }\n')
    built = subprocess.run([args.cc, *flags, str(probe), '-o', str(probe.with_suffix(''))], capture_output=True)
    return flags if built.returncode == 0 else []


with tempfile.TemporaryDirectory() as work:
    unit = pathlib.Path(work) / 'clear-uav-bits.cpp'
    program = pathlib.Path(work) / 'clear-uav-bits'
    unit.write_text(formats.group(0) + fixture + clear.group(0) + harness)
    subprocess.run([args.cc, '-x', 'c++', '-std=c++17', '-Wall', '-Werror', '-g', '-O1', *sanitizers(work),
                    str(unit), '-o', str(program), '-lstdc++'], check=True)
    sys.exit(subprocess.run([str(program)]).returncode)
