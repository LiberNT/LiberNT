#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A driver gets shader signatures without component types, as from the Windows 11 runtime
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
match = re.search(r'(?ms)^    HRESULT ReadSignature\(const BYTE \*data, UINT size, UINT tag, UINT kind\)\n    \{\n.*?^    \}\n', source)
if match is None:
    sys.exit('FAIL ReadSignature not found in native.cpp')

fixture = r'''
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

typedef uint32_t UINT;
typedef uint8_t BYTE;
typedef int32_t HRESULT;
#define S_OK 0
#define E_INVALIDARG ((HRESULT)0x80070057)
#define E_OUTOFMEMORY ((HRESULT)0x8007000e)
#define HEAP_ZERO_MEMORY 8
#define GetProcessHeap() 0
#define HeapAlloc(heap, flags, size) calloc(1, size)
#define HeapFree(heap, flags, pointer) free(const_cast<void *>(static_cast<const void *>(pointer)))

enum D3D10_SB_NAME : UINT {};
enum D3D10_SB_REGISTER_COMPONENT_TYPE : UINT {};
enum D3D11_SB_OPERAND_MIN_PRECISION : UINT {};
struct D3D10DDIARG_SIGNATURE_ENTRY { UINT SystemValue, Register; BYTE Mask; };
struct D3D11_1DDIARG_SIGNATURE_ENTRY2
{
    D3D10_SB_NAME SystemValue;
    UINT Register;
    BYTE Mask, Stream;
    D3D10_SB_REGISTER_COMPONENT_TYPE RegisterComponentType;
    D3D11_SB_OPERAND_MIN_PRECISION MinPrecision;
};

static UINT ReadDword(const BYTE *data) { UINT value; memcpy(&value, data, sizeof(value)); return value; }
static UINT NativeSignatureSystemValue(UINT name, UINT) { return name; }

static int Failures, Checks;
#define CHECK(c, ...) do { ++Checks; if (!(c)) { ++Failures; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

struct Bytecode
{
    struct Stage { const D3D10DDIARG_SIGNATURE_ENTRY *pInputSignature; UINT NumInputSignatureEntries; const D3D10DDIARG_SIGNATURE_ENTRY *pOutputSignature; UINT NumOutputSignatureEntries; } signatures = {};
    struct ModernStage { const D3D11_1DDIARG_SIGNATURE_ENTRY2 *pInputSignature; UINT NumInputSignatureEntries; const D3D11_1DDIARG_SIGNATURE_ENTRY2 *pOutputSignature; UINT NumOutputSignatureEntries; } modern_signatures = {};
    struct { const D3D10DDIARG_SIGNATURE_ENTRY *pPatchConstantSignature; UINT NumPatchConstantSignatureEntries; } tessellation = {};
    struct { const D3D11_1DDIARG_SIGNATURE_ENTRY2 *pPatchConstantSignature; UINT NumPatchConstantSignatureEntries; } modern_tessellation = {};
    const BYTE *output_signature = NULL;
    UINT output_signature_size = 0, output_signature_stride = 0;
    bool output_signature_streams = false;

''' + match.group(0) + r'''};

static void Run(const char *tag, UINT kind, UINT stride)
{
    BYTE data[8 + 4 * 32] = {};
    Bytecode code;
    UINT count = 4, value;

    memcpy(data, &count, sizeof(count));
    for (UINT i = 0; i < count; ++i)
    {
        BYTE *entry = data + 8 + i * stride;
        if (stride != 24)
        {
            memcpy(entry, &i, sizeof(i));
            entry += 4;
        }
        memcpy(entry + 8, &(value = i + 1), sizeof(value));
        memcpy(entry + 12, &i, sizeof(i));
        memcpy(entry + 16, &(value = i + 10), sizeof(value));
        entry[20] = (BYTE)(1 << i);
        if (stride == 32) memcpy(entry + 24, &i, sizeof(i));
    }
    HRESULT hr = code.ReadSignature(data, 8 + count * stride, ReadDword(reinterpret_cast<const BYTE *>(tag)), kind);
    CHECK(hr == S_OK, "%s: result %#x", tag, (UINT)hr);
    if (hr != S_OK) return;

    const auto *entries = kind == 0 ? code.modern_signatures.pInputSignature : kind == 1 ? code.modern_signatures.pOutputSignature
            : code.modern_tessellation.pPatchConstantSignature;
    UINT entry_count = kind == 0 ? code.modern_signatures.NumInputSignatureEntries : kind == 1 ? code.modern_signatures.NumOutputSignatureEntries
            : code.modern_tessellation.NumPatchConstantSignatureEntries;
    CHECK(entry_count == count, "%s: %u entries", tag, entry_count);
    for (UINT i = 0; i < count; ++i)
    {
        CHECK(entries[i].RegisterComponentType == 0, "%s: entry %u has component type %u", tag, i, (UINT)entries[i].RegisterComponentType);
        CHECK(entries[i].MinPrecision == (stride == 32 ? i : 0), "%s: entry %u has precision %u", tag, i, (UINT)entries[i].MinPrecision);
        CHECK(entries[i].SystemValue == i + 1 && entries[i].Register == i + 10 && entries[i].Mask == 1 << i,
              "%s: entry %u is value %u in register %u, mask %#x", tag, i, (UINT)entries[i].SystemValue, entries[i].Register, entries[i].Mask);
        CHECK(entries[i].Stream == (stride == 24 ? 0 : i), "%s: entry %u is in stream %u", tag, i, entries[i].Stream);
    }
    free(const_cast<D3D10DDIARG_SIGNATURE_ENTRY *>(code.signatures.pInputSignature));
    free(const_cast<D3D10DDIARG_SIGNATURE_ENTRY *>(code.signatures.pOutputSignature));
    free(const_cast<D3D10DDIARG_SIGNATURE_ENTRY *>(code.tessellation.pPatchConstantSignature));
    free(const_cast<D3D11_1DDIARG_SIGNATURE_ENTRY2 *>(entries));
}

int main()
{
    Run("ISGN", 0, 24);
    Run("ISG1", 0, 32);
    Run("OSGN", 1, 24);
    Run("OSG5", 1, 28);
    Run("OSG1", 1, 32);
    Run("PCSG", 2, 24);
    Run("PSG1", 2, 32);
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.cpp').write_text(fixture)
    subprocess.run([args.cc, '-x', 'c++', '-std=c++17', '-Wall', '-Werror', '-o', str(path / 'test'), str(path / 'test.cpp')], check=True)
    sys.exit(subprocess.run([str(path / 'test')]).returncode)
