#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Keep the depth values of the software driver exact when the x87 unit runs in single precision
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import platform
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True, type=pathlib.Path)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
driver = args.root / 'dll/directx/softgpud3d9'
resource = (driver / 'resource.cpp').read_text()
raster = (driver / 'raster.cpp').read_text()


def function(text, name, result):
    start = text.find('\n' + result + name + '(')
    return text[start:text.index('\n}\n', start) + 3] if start >= 0 else ''


source = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#define _In_
#define _Inout_updates_bytes_(x)
#define CopyMemory memcpy
#define TRUE true
#define FALSE false
using UINT = unsigned;
using USHORT = unsigned short;
using ULONGLONG = unsigned long long;
using FLOAT = float;
using DOUBLE = double;
using BOOLEAN = bool;
using BYTE = unsigned char;
enum D3DDDIFORMAT {D3DDDIFMT_D16, D3DDDIFMT_D16_LOCKABLE, D3DDDIFMT_D15S1, D3DDDIFMT_D24S8, D3DDDIFMT_D24X8,
                   D3DDDIFMT_D24X4S4, D3DDDIFMT_D32, D3DDDIFMT_D32F_LOCKABLE};
'''
source += function(resource, 'SgDepthToInteger', 'UINT\n')
source += function(resource, 'SgPackDepth', 'BOOLEAN\n')
source += r'''
struct Case {D3DDDIFORMAT format; float depth; UINT expected;};
static const Case cases[] = {
    {D3DDDIFMT_D16, 1.0f, 0xFFFF}, {D3DDDIFMT_D16, 0.5f, 0x8000}, {D3DDDIFMT_D16, 0.0f, 0},
    {D3DDDIFMT_D15S1, 1.0f, 0xFFFE}, {D3DDDIFMT_D15S1, 0.25f, 0x4000},
    {D3DDDIFMT_D24X8, 1.0f, 0xFFFFFF00}, {D3DDDIFMT_D24S8, 1.0f, 0xFFFFFF00}, {D3DDDIFMT_D24X4S4, 1.0f, 0xFFFFFF00},
    {D3DDDIFMT_D24X8, 0.75f, 0xBFFFFF00}, {D3DDDIFMT_D24X8, 0.5f, 0x80000000}, {D3DDDIFMT_D24X8, 0.25f, 0x40000000},
    {D3DDDIFMT_D24X8, 0.0f, 0}, {D3DDDIFMT_D24X8, -1.0f, 0}, {D3DDDIFMT_D24X8, 2.0f, 0xFFFFFF00},
    {D3DDDIFMT_D24X8, 0x1p-24f, 0x100}, {D3DDDIFMT_D24X8, 0x1p-26f, 0}, {D3DDDIFMT_D24X8, 0x1p-140f, 0},
    {D3DDDIFMT_D24X8, 0x0.ffffffp0f, 0xFFFFFE00},
    {D3DDDIFMT_D32, 1.0f, 0xFFFFFFFF}, {D3DDDIFMT_D32, 0.5f, 0x80000000}, {D3DDDIFMT_D32, 0.0f, 0},
    {D3DDDIFMT_D32F_LOCKABLE, 1.0f, 0x3F800000},
};
int main() {
#if defined(__i386__) || defined(__x86_64__)
    unsigned short control = 0x007F;
    __asm__ __volatile__("fldcw %0" : : "m"(control));
#endif
    int failures = 0;
    for (const Case &test : cases) {
        UINT pixel = 0;
        SgPackDepth(test.format, TRUE, test.depth, FALSE, 0, (BYTE *)&pixel);
        if (pixel != test.expected) {
            printf("format %d: got %#x, expected %#x\n", test.format, pixel, test.expected);
            ++failures;
        }
    }
    return failures != 0;
}
'''
if 'floor(' in function(raster, 'SgDepthStencil', 'BOOLEAN\n'):
    raise SystemExit('The depth test converts a depth in the precision of the calling program')
flags = ['-mfpmath=387'] if platform.machine() in ('x86_64', 'AMD64', 'i686') else []
with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.cpp').write_text(source)
    subprocess.run([args.cc, '-x', 'c++', '-std=c++20', '-O1', *flags, path / 'test.cpp', '-o', path / 'test',
                    '-lstdc++', '-lm'], check=True)
    subprocess.run([path / 'test'], check=True)
