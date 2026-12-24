# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check D3D11 window fallback errors and readback lifetime
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True, type=Path)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (args.root / 'dll/directx/wine/d3d11/native.cpp').read_text()
write = re.search(r'(?ms)^HRESULT NativeSwapChain::WriteWindow\(.*?^}', source)[0]
publish = re.search(r'(?ms)^HRESULT NativeSwapChain::PublishForeign\(.*?^}', source)[0]
fallback = re.search(r'(?ms)^    if \(window_write\)\n    \{.*?^    }', publish)[0]
fixture = r"""
#include <stdio.h>
#include <stdint.h>
using HRESULT = int32_t;
using LONG = int32_t;
using UINT = unsigned;
using UINT32 = uint32_t;
using HDC = int;
#define FAILED(x) ((x) < 0)
#define SUCCEEDED(x) ((x) >= 0)
enum { S_OK = 0, E_FAIL = -1, MapFailure = -2, Removed = -3, CropFailure = -4 };
enum { D3D11_MAP_READ, DIB_RGB_COLORS, BI_RGB };
struct RECT { LONG left, top, right, bottom; };
struct BITMAPINFO { struct { UINT biSize; LONG biWidth, biHeight; int biPlanes, biBitCount, biCompression; } bmiHeader; };
struct D3D11_MAPPED_SUBRESOURCE { UINT RowPitch; void *pData; };
struct NativeTexture2D {};
static int maps, unmaps, releases, writes, errors, dc, lines;
static HRESULT mapping;
static bool GetClientRect(int, RECT *r) { *r = {0, 0, 2, 2}; return true; }
static HDC GetDC(int) { return dc; }
static void ReleaseDC(int, HDC) { ++releases; }
static int SetDIBitsToDevice(HDC, int, int, UINT, UINT, int, int, int, UINT, void *, BITMAPINFO *, int)
{
    ++writes;
    return lines;
}
struct Device
{
    Device *context = this;
    HRESULT operation_error = S_OK, reason = S_OK;
    HRESULT GetDeviceRemovedReason() { return reason; }
    void CopyResource(NativeTexture2D *, NativeTexture2D *) {}
    HRESULT Map(NativeTexture2D *, int, int, int, D3D11_MAPPED_SUBRESOURCE *m)
    {
        ++maps;
        m->RowPitch = 16;
        return mapping;
    }
    void Unmap(NativeTexture2D *, int) { ++unmaps; }
};
struct NativeSwapChain
{
    Device *device;
    int window = 1;
    NativeTexture2D *window_target = nullptr, *window_staging = nullptr;
    HRESULT EnsureWindowTexture(NativeTexture2D **, UINT, UINT, bool) { return S_OK; }
    HRESULT CopyForeign(NativeTexture2D *, NativeTexture2D *) { return S_OK; }
    HRESULT WriteWindow(NativeTexture2D *);
    HRESULT Publish(HRESULT hr, NativeTexture2D *region, bool window_write)
    {
"""
cases = r"""
        return hr;
    }
};
static void run(const char *name, HRESULT crop, HRESULT map, HRESULT reason, int has_dc, int copied,
                HRESULT expected, int mapped, int unmapped, int released)
{
    NativeTexture2D texture;
    Device device;
    NativeSwapChain chain{&device};
    mapping = map;
    device.reason = reason;
    lines = copied;
    dc = has_dc;
    maps = unmaps = releases = writes = 0;
    HRESULT result = chain.Publish(crop, &texture, true);
    if (result != expected || maps != mapped || unmaps != unmapped || releases != released || writes != released)
    {
        printf("FAIL %s: result %d expected %d, maps %d unmaps %d releases %d writes %d\n",
               name, result, expected, maps, unmaps, releases, writes);
        ++errors;
    }
}
int main()
{
    run("normal", S_OK, S_OK, S_OK, 1, 2, S_OK, 1, 1, 1);
    run("no DC", S_OK, S_OK, S_OK, 0, 0, E_FAIL, 1, 1, 0);
    run("no scanlines", S_OK, S_OK, S_OK, 1, 0, E_FAIL, 1, 1, 1);
    run("partial clip", S_OK, S_OK, S_OK, 1, 1, S_OK, 1, 1, 1);
    run("failed readback", S_OK, MapFailure, S_OK, 1, 2, MapFailure, 1, 0, 0);
    run("failed crop", CropFailure, S_OK, S_OK, 1, 2, CropFailure, 0, 0, 0);
    run("removed", S_OK, MapFailure, Removed, 1, 2, Removed, 1, 0, 0);
    return errors != 0;
}
"""
with tempfile.TemporaryDirectory() as directory:
    binary = Path(directory) / 'test'
    subprocess.run([args.cc, '-x', 'c++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-fno-rtti',
                    '-fno-exceptions', '-', '-o', binary], input=fixture + fallback + cases + write,
                   text=True, check=True)
    raise SystemExit(subprocess.run([binary]).returncode)
