#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Verify ReactX uses matching version-resource query flags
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
source = (args.root / 'dll/directx/reactx/d3d9/identity.cpp').read_text()
match = re.search(r'(?ms)^static\s*\nVOID\nD9DriverFileVersion\(.*?^\}\n', source)
if match is None:
    raise SystemExit('FAIL: D9DriverFileVersion was not found')

program = r'''
#include <cstdint>
#include <cstdio>
#include <cstdlib>
using DWORD = uint32_t;
using UINT = uint32_t;
using LONG = int32_t;
using VOID = void;
using BOOL = int;
using PCWSTR = const wchar_t *;
struct VS_FIXEDFILEINFO { DWORD dwFileVersionMS, dwFileVersionLS; };
struct D3DADAPTER_IDENTIFIER9
{
    struct { LONG HighPart; DWORD LowPart; } DriverVersion;
};
struct VERSION_BLOCK { VS_FIXEDFILEINFO Fixed; };
constexpr DWORD FILE_VER_GET_LOCALISED = 1;
constexpr DWORD FILE_VER_GET_NEUTRAL = 2;
constexpr DWORD LPTR = 0;
#define _In_z_
#define _Inout_
#define ZeroMemory(p, n) __builtin_memset((p), 0, (n))
static DWORD SizeFlags, InfoFlags;
static DWORD GetFileVersionInfoSizeExW(DWORD flags, PCWSTR, DWORD *)
{
    SizeFlags = flags;
    return sizeof(VERSION_BLOCK);
}
static VOID *LocalAlloc(DWORD, DWORD size) { return std::calloc(1, size); }
static BOOL GetFileVersionInfoExW(DWORD flags, PCWSTR, DWORD, DWORD size, VOID *data)
{
    InfoFlags = flags;
    if (flags != SizeFlags || size < sizeof(VERSION_BLOCK))
        return 0;
    auto *block = static_cast<VERSION_BLOCK *>(data);
    block->Fixed.dwFileVersionMS = 0x00010002;
    block->Fixed.dwFileVersionLS = 0x00030004;
    return 1;
}
static BOOL VerQueryValueW(VOID *data, PCWSTR, VOID **value, UINT *size)
{
    *value = &static_cast<VERSION_BLOCK *>(data)->Fixed;
    *size = sizeof(VS_FIXEDFILEINFO);
    return 1;
}
static VOID LocalFree(VOID *data) { std::free(data); }
'''
program += match.group()
program += r'''
int main()
{
    D3DADAPTER_IDENTIFIER9 identifier = {};
    D9DriverFileVersion(L"nvldumd.dll", &identifier);
    constexpr DWORD wanted = FILE_VER_GET_LOCALISED | FILE_VER_GET_NEUTRAL;
    if (SizeFlags != wanted || InfoFlags != SizeFlags)
    {
        std::fprintf(stderr, "FAIL: version query flags differ (size=0x%X info=0x%X)\n",
                     SizeFlags, InfoFlags);
        return 1;
    }
    if (identifier.DriverVersion.HighPart != 0x00010002 ||
        identifier.DriverVersion.LowPart != 0x00030004)
    {
        std::fprintf(stderr, "FAIL: fixed file version was not read\n");
        return 1;
    }
    std::puts("ReactX version-size and version-data flags match.");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    binary = pathlib.Path(directory) / 'version-flags'
    subprocess.run([args.cc, '-x', 'c++', '-std=c++17', '-Wall', '-Werror', '-', '-o', binary],
                   input=program, text=True, check=True)
    raise SystemExit(subprocess.run([binary], cwd=directory).returncode)
