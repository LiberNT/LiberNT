#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the x86 stack-cleanup ABI of native D3D9 debug exports
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import pathlib
import re
import struct
import sys

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=pathlib.Path, required=True)
parser.add_argument('--dll', type=pathlib.Path,
                    help='optional built d3d9.dll to verify the compiled export ABI')
args = parser.parse_args()

runtime = args.root / 'dll/directx/reactx/d3d9'
spec = (runtime / 'd3d9.spec').read_text()
source = (runtime / 'perf.cpp').read_text()
errors = []


def spec_entry(name):
    pattern = re.compile(r'^\s*\d+\s+stdcall\s+' + re.escape(name)
                         + r'\(([^)]*)\)(?:\s+(\S+))?\s*$', re.M)
    match = pattern.search(spec)
    if not match:
        errors.append(f'{name} has no named stdcall export')
        return None
    return match.group(1).strip(), match.group(2)


for name in ('DebugSetLevel', 'DebugSetMute'):
    entry = spec_entry(name)
    if entry and entry != ('', None):
        errors.append(f'{name} must have no stack arguments and no forward target; got {entry!r}')

if spec_entry('D3DPERF_SetOptions') != ('long', None):
    errors.append('D3DPERF_SetOptions must retain its documented DWORD argument')

for name in ('DebugSetLevel', 'DebugSetMute'):
    pattern = re.compile(r'(?ms)^extern "C"\s*\n(?:HRESULT|VOID|int)\s*\nWINAPI\s*\n'
                         + re.escape(name) + r'\s*\(\s*VOID\s*\)')
    if not pattern.search(source):
        errors.append(f'perf.cpp must define {name}(VOID) as a distinct entry point')


def check_artifact(dll):
    data = dll.read_bytes()
    peoff = struct.unpack_from('<I', data, 0x3c)[0]
    nsec, optsize = struct.unpack_from('<H', data, peoff + 6)[0], struct.unpack_from('<H', data, peoff + 20)[0]
    opt = peoff + 24
    erva, esz = struct.unpack_from('<II', data, opt + 96)
    secs = []
    so = opt + optsize
    for i in range(nsec):
        vsz, va, rawsz, rawptr = struct.unpack_from('<IIII', data, so + i * 40 + 8)
        secs.append((va, max(vsz, rawsz), rawptr))

    def off(rva):
        for va, sz, rawptr in secs:
            if va <= rva < va + sz:
                return rawptr + (rva - va)
        return None

    def cstr(rva):
        o = off(rva)
        return data[o:data.index(b'\0', o)].decode()

    eo = off(erva)
    _, _, _, _, namerva, _, nfuncs, nnames, af, an, ao = struct.unpack_from('<IIHHIIIIIII', data, eo)
    exports = {}
    for i in range(nnames):
        nrva = struct.unpack_from('<I', data, off(an) + i * 4)[0]
        ordi = struct.unpack_from('<H', data, off(ao) + i * 2)[0]
        frva = struct.unpack_from('<I', data, off(af) + ordi * 4)[0]
        exports[cstr(nrva)] = frva

    def ret_n(rva):
        code = data[off(rva):off(rva) + 64]
        for j, b in enumerate(code):
            if b == 0xc3:
                return 0
            if b == 0xc2:
                return struct.unpack_from('<H', code, j + 1)[0]
        return None

    for name in ('DebugSetLevel', 'DebugSetMute', 'D3DPERF_SetOptions'):
        if name not in exports:
            errors.append(f'artifact: {name} is not exported')
            continue
        rva = exports[name]
        if erva <= rva < erva + esz:
            errors.append(f'artifact: {name} is a forward, not a local entry point')
            continue
        want = 4 if name == 'D3DPERF_SetOptions' else 0
        got = ret_n(rva)
        if got != want:
            errors.append(f'artifact: {name} pops {got} stack bytes, expected {want}')
    if len({exports.get(n) for n in ('DebugSetLevel', 'DebugSetMute', 'D3DPERF_SetOptions')}) != 3:
        errors.append('artifact: DebugSetLevel/DebugSetMute/D3DPERF_SetOptions must be distinct addresses')


if args.dll:
    check_artifact(args.dll)

if errors:
    for error in errors:
        print(f'FAIL: {error}', file=sys.stderr)
    sys.exit(1)

print('D3D9 DebugSetLevel and DebugSetMute use no-argument stdcall entry points.')
