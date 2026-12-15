#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A driver gets the geometry shader outputs of the stream that is drawn, and none when no stream is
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

source = (pathlib.Path(args.root) / 'dll/directx/wine/d3d11/native.cpp').read_text()
match = re.search(r'(?ms)^    void KeepOutputStream\(UINT stream\)\n    \{\n.*?^    \}\n', source)
if match is None:
    sys.exit('FAIL KeepOutputStream not found in native.cpp')

fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstring>

typedef unsigned int UINT;
typedef unsigned char BYTE;
struct D3D10DDIARG_SIGNATURE_ENTRY { UINT SystemValue, Register; BYTE Mask; };
struct D3D11_1DDIARG_SIGNATURE_ENTRY2 { UINT SystemValue, Register; BYTE Mask, Stream; };

static int Failures, Checks;
#define CHECK(c, ...) do { ++Checks; if (!(c)) { ++Failures; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

struct Bytecode
{
    struct { const D3D10DDIARG_SIGNATURE_ENTRY *pOutputSignature; UINT NumOutputSignatureEntries; } signatures;
    struct { const D3D11_1DDIARG_SIGNATURE_ENTRY2 *pOutputSignature; UINT NumOutputSignatureEntries; } modern_signatures;

''' + match.group(0) + r'''};

static const BYTE Streams[] = { 0, 0, 1, 1, 1, 2, 3, 0 };
#define COUNT (sizeof(Streams) / sizeof(Streams[0]))

static void Run(UINT stream)
{
    D3D10DDIARG_SIGNATURE_ENTRY entries[COUNT];
    D3D11_1DDIARG_SIGNATURE_ENTRY2 modern[COUNT];
    Bytecode code;
    UINT kept = 0;

    for (UINT i = 0; i < COUNT; ++i)
    {
        entries[i] = { i + 20, i + 40, (BYTE)(i + 1) };
        modern[i] = { i + 20, i + 40, (BYTE)(i + 1), Streams[i] };
    }
    code.signatures = { entries, COUNT };
    code.modern_signatures = { modern, COUNT };
    code.KeepOutputStream(stream);

    for (UINT i = 0; i < COUNT; ++i)
    {
        if (Streams[i] != stream) continue;
        CHECK(entries[kept].SystemValue == i + 20 && entries[kept].Register == i + 40 && entries[kept].Mask == i + 1,
              "stream %u: output %u without a stream number is register %u", stream, kept, entries[kept].Register);
        CHECK(modern[kept].SystemValue == i + 20 && modern[kept].Register == i + 40 && modern[kept].Mask == i + 1 && modern[kept].Stream == 0,
              "stream %u: output %u is register %u of stream %u", stream, kept, modern[kept].Register, modern[kept].Stream);
        ++kept;
    }
    CHECK(code.signatures.NumOutputSignatureEntries == kept, "stream %u: %u outputs without a stream number instead of %u", stream,
          code.signatures.NumOutputSignatureEntries, kept);
    CHECK(code.modern_signatures.NumOutputSignatureEntries == kept, "stream %u: %u outputs with a stream number instead of %u", stream,
          code.modern_signatures.NumOutputSignatureEntries, kept);
}

int main()
{
    for (UINT stream = 0; stream < 4; ++stream) Run(stream);
    Run(~0u);
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.cpp').write_text(fixture)
    subprocess.run([args.cc, '-x', 'c++', '-std=c++17', '-Wall', '-Werror', '-o', str(path / 'test'), str(path / 'test.cpp')], check=True)
    sys.exit(subprocess.run([str(path / 'test')]).returncode)
