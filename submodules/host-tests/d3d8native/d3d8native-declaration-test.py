#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Direct3D 8 vertex declarations and shaders become the Direct3D 9 elements and dcl instructions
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

root = pathlib.Path(args.root)
source = (root / 'dll/directx/reactx/d3d8/convert.cpp').read_text()


def function(name, static=False):
    prefix = r'static\n' if static else ''
    match = re.search(r'(?ms)^' + prefix + r'[A-Z][A-Z0-9_]*\n' + name + r'\(\n.*?^\}\n', source)
    if not match:
        print('FAIL %s not found in convert.cpp' % name)
        sys.exit(1)
    return match.group(0)


functions = [function('D8UsageOfRegister'), function('D8DataTypeSize', True), function('D8ParseDeclaration'),
             function('D8ParameterCount', True), function('D8ShaderLength'), function('D8ShaderRegistersRead'),
             function('D8MatrixRows', True), function('D8TranslateVertexInstruction', True), function('D8TranslateVertexShader'),
             function('D8TranslatePixelShader')]

source = (root / 'dll/directx/reactx/d3d8/main.cpp').read_text()
functions.append(function('D8CheckVertexShader', True))
source = (root / 'dll/directx/reactx/d3d8/device.cpp').read_text()
functions.append(function('D8ReturnTokens', True))
source = (root / 'dll/directx/reactx/d3d8/resource.cpp').read_text()
functions.append(function('D8SwapChain::GetBackBuffer'))

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <new>
#include <initializer_list>
typedef uint32_t DWORD; typedef uint16_t WORD; typedef uint8_t BYTE; typedef unsigned int UINT; typedef int INT;
typedef float FLOAT; typedef int32_t LONG; typedef int BOOL; typedef void VOID; typedef unsigned char BOOLEAN;
typedef int32_t HRESULT; typedef uint64_t ULONGLONG; typedef int64_t LONGLONG; typedef uint32_t ULONG;
typedef uint64_t UINT64; typedef uint16_t USHORT; typedef int16_t SHORT;
typedef union { struct { DWORD LowPart; LONG HighPart; }; int64_t QuadPart; } LARGE_INTEGER;
typedef struct { DWORD Data1; WORD Data2, Data3; BYTE Data4[8]; } GUID;
typedef void* HWND; typedef void* HANDLE; typedef void* HMONITOR;
typedef struct { LONG left, top, right, bottom; } RECT; typedef struct { LONG x, y; } POINT;
typedef struct { BYTE peRed, peGreen, peBlue, peFlags; } PALETTEENTRY; typedef struct { int dummy; } RGNDATA;
#define MAKEFOURCC(a,b,c,d) ((DWORD)(BYTE)(a) | ((DWORD)(BYTE)(b) << 8) | ((DWORD)(BYTE)(c) << 16) | ((DWORD)(BYTE)(d) << 24))
#define _In_
#define _Out_
#define _Outptr_
#define _In_reads_(x)
#define _Out_writes_(x)
#define _In_opt_
#define S_OK 0
#define E_FAIL ((HRESULT)0x80004005)
struct D3DCAPS8 { DWORD VertexShaderVersion, MaxVertexShaderConst; };
#define _In_reads_opt_(x)
#define _Out_writes_bytes_opt_(x)
#define _Inout_
#define D3DERR_MOREDATA ((HRESULT)0x88760867)
#define STDMETHODIMP HRESULT
#define ZeroMemory(p, n) memset((p), 0, (n))
#define CopyMemory(d, s, n) memcpy((d), (s), (n))
#define D3D_OK ((HRESULT)0)
#define E_OUTOFMEMORY ((HRESULT)0x8007000E)
#define D3DERR_INVALIDCALL ((HRESULT)0x8876086C)
#define FAILED(hr) ((hr) < 0)
#define TRUE 1
#define FALSE 0
namespace d3d9 {
#include "d3d9types.h"
}
using d3d9::D3DCOLORVALUE; using d3d9::D3DVECTOR; using d3d9::D3DMATRIX; using d3d9::D3DRECT;
#include "d3d8types.h"

namespace d3d9 {
struct IDirect3DSurface9 { void Release() {} };
}
struct IDirect3DSurface8 {};
struct Chain {
    HRESULT GetBackBuffer(UINT, d3d9::D3DBACKBUFFER_TYPE, d3d9::IDirect3DSurface9**) { return D3DERR_INVALIDCALL; }
};
IDirect3DSurface8* D8WrapSurface(void*, d3d9::IDirect3DSurface9*) { return nullptr; }
struct D8SwapChain {
    Chain* Wrapped;
    void* Device;
    HRESULT GetBackBuffer(UINT, D3DBACKBUFFER_TYPE, IDirect3DSurface8**);
};
static constexpr UINT D8MaxVertexRegisters = 17;
struct D8Declaration
{
    d3d9::D3DVERTEXELEMENT9 Elements[D8MaxVertexRegisters + 1];
    UINT ElementCount;
    DWORD Registers;
    DWORD* Constants;
    UINT ConstantTokens;
    UINT TokenCount;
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

static bool Element(const d3d9::D3DVERTEXELEMENT9& E, WORD Stream, WORD Offset, BYTE Type, BYTE Usage, BYTE Index)
{
    return E.Stream == Stream && E.Offset == Offset && E.Type == Type && E.Method == d3d9::D3DDECLMETHOD_DEFAULT &&
           E.Usage == Usage && E.UsageIndex == Index;
}

int main()
{
    D8Declaration Declaration;
    DWORD* Translated;
    UINT Count;

    {
        DWORD Tokens[] =
        {
            D3DVSD_STREAM(0),
            D3DVSD_REG(D3DVSDE_POSITION, D3DVSDT_FLOAT3),
            D3DVSD_REG(D3DVSDE_DIFFUSE, D3DVSDT_D3DCOLOR),
            D3DVSD_SKIP(2),
            D3DVSD_REG(D3DVSDE_TEXCOORD1, D3DVSDT_FLOAT2),
            D3DVSD_STREAM(1),
            D3DVSD_REG(D3DVSDE_SPECULAR, D3DVSDT_UBYTE4),
            D3DVSD_END()
        };

        Check(D8ParseDeclaration(Tokens, &Declaration) == D3D_OK, "a declaration of two streams is read");
        Check(Declaration.ElementCount == 4, "every register is one element");
        Check(Element(Declaration.Elements[0], 0, 0, d3d9::D3DDECLTYPE_FLOAT3, d3d9::D3DDECLUSAGE_POSITION, 0),
              "the position starts the first stream");
        Check(Element(Declaration.Elements[1], 0, 12, d3d9::D3DDECLTYPE_D3DCOLOR, d3d9::D3DDECLUSAGE_COLOR, 0),
              "the diffuse colour follows it as colour 0");
        Check(Element(Declaration.Elements[2], 0, 24, d3d9::D3DDECLTYPE_FLOAT2, d3d9::D3DDECLUSAGE_TEXCOORD, 1),
              "a skip of two DWORDs moves the next element by 8 bytes");
        Check(Element(Declaration.Elements[3], 1, 0, d3d9::D3DDECLTYPE_UBYTE4, d3d9::D3DDECLUSAGE_COLOR, 1),
              "a new stream starts at offset 0 and the specular colour is colour 1");
        Check(Declaration.Elements[4].Stream == 0xFF && Declaration.Elements[4].Type == d3d9::D3DDECLTYPE_UNUSED,
              "the elements end with D3DDECL_END");
        Check(Declaration.Registers == ((1u << D3DVSDE_POSITION) | (1u << D3DVSDE_DIFFUSE) |
                                        (1u << D3DVSDE_TEXCOORD1) | (1u << D3DVSDE_SPECULAR)),
              "the registers read are recorded");
        Check(Declaration.TokenCount == 8, "the token count includes the end token");
        Check(Declaration.Constants == nullptr, "a declaration without constants keeps none");
    }

    {
        DWORD Tokens[] =
        {
            D3DVSD_STREAM(0),
            D3DVSD_REG(D3DVSDE_POSITION, D3DVSDT_FLOAT3),
            D3DVSD_REG(D3DVSDE_POSITION, D3DVSDT_FLOAT3),
            D3DVSD_END()
        };

        Check(D8ParseDeclaration(Tokens, &Declaration) == D3DERR_INVALIDCALL, "a register bound twice is refused");
    }

    {
        DWORD Tokens[] =
        {
            D3DVSD_STREAM(0),
            D3DVSD_REG(D3DVSDE_POSITION, D3DVSDT_FLOAT4),
            D3DVSD_CONST(4, 1), 0x3F800000, 0x40000000, 0x40400000, 0x40800000,
            D3DVSD_END()
        };

        Check(D8ParseDeclaration(Tokens, &Declaration) == D3D_OK, "a declaration with constants is read");
        Check(Declaration.ConstantTokens == 5 && Declaration.Constants != nullptr &&
              Declaration.Constants[0] == D3DVSD_CONST(4, 1) && Declaration.Constants[4] == 0x40800000,
              "the constant tokens are kept with their values");
        Check(Declaration.TokenCount == 8, "constant values count as declaration tokens");
        delete[] Declaration.Constants;
    }

    {
        /* vs.1.1: mov oPos, v0; mov oD0, v5 */
        const DWORD Function[] =
        {
            0xFFFE0101,
            0x00000001, 0xC00F0000, 0x90E40000,
            0x00000001, 0xD00F0000, 0x90E40005,
            0x0000FFFF,
        };
        const DWORD Expected[] =
        {
            0xFFFE0101,
            0x0000001F, 0x80000000, 0x900F0000,
            0x0000001F, 0x8000000A, 0x900F0005,
            0x00000001, 0xC00F0000, 0x90E40000,
            0x00000001, 0xD00F0000, 0x90E40005,
            0x0000FFFF,
        };

        Check(D8ShaderLength(Function) == 8, "the shader length counts the end token");
        Check(D8TranslateVertexShader(Function, (1u << D3DVSDE_POSITION) | (1u << D3DVSDE_DIFFUSE), &Translated,
                                      &Count) == D3D_OK, "a vs.1.1 function translates");
        Check(Count == sizeof(Expected) / sizeof(Expected[0]) && memcmp(Translated, Expected, sizeof(Expected)) == 0,
              "each declared input gets its dcl before the first instruction");
        delete[] Translated;
    }

    {
        const DWORD Function[] = { 0xFFFE0100, 0x0000FFFE, 0x0000FFFF };

        Check(D8TranslateVertexShader(Function, 0, &Translated, &Count) == D3D_OK && Count == 3 &&
              Translated[0] == 0xFFFE0101 && Translated[1] == 0x0000FFFE && Translated[2] == 0x0000FFFF,
              "vs.1.0 becomes vs.1.1 and an empty comment is kept");
        delete[] Translated;
    }

    {
        const DWORD Function[] = { 0xFFFE0101, 0x0002FFFE, 0x12345678, 0x9ABCDEF0, 0x0000FFFF };

        Check(D8ShaderLength(Function) == 5, "a comment is skipped by its length");
    }

    {
        const DWORD Function[] = { 0xFFFE0200, 0x0000FFFF };

        Check(D8TranslateVertexShader(Function, 0, &Translated, &Count) == D3DERR_INVALIDCALL && Translated == nullptr,
              "vs.2.0 is not a Direct3D 8 shader");
    }

    {
        const DWORD Tokens[] = {0xfffe0101, 0xffff};
        DWORD Size = 0, Data[2] = {17, 19};
        Check(D8ReturnTokens(Tokens, 2, nullptr, &Size) == D3D_OK && Size == sizeof(Tokens), "size query");
        Size = 1;
        Check(D8ReturnTokens(Tokens, 2, Data, &Size) == D3DERR_INVALIDCALL && Size == 1 &&
              Data[0] == 17 && Data[1] == 19, "short buffer preserves size and data");
        Size = sizeof(Data);
        Check(D8ReturnTokens(Tokens, 2, Data, &Size) == D3D_OK && !memcmp(Data, Tokens, Size), "exact buffer");
        Chain Inner;
        D8SwapChain Swap = {&Inner, nullptr};
        IDirect3DSurface8 Sentinel, *Result = &Sentinel;
        Check(Swap.GetBackBuffer(2, D3DBACKBUFFER_TYPE_MONO, &Result) == D3DERR_INVALIDCALL &&
              Result == &Sentinel, "invalid buffer preserves pointer");
    }

    {
        DWORD Function[] = {0xfffe0101, 31, 0x80000000, 0x900f0000,
                            81, 0xa00f00ff, 0, 0, 0, 0, 2, 0x800f0000, 0x90e40000, 0xa0e400ff,
                            1, 0xc00f0000, 0x80e40000, 0xffff};
        DWORD Inputs;
        UINT End;
        Check(D8ShaderRegistersRead(Function, &Inputs, &End) && Inputs == 1 && End == 256, "read c255");
        Check(D8TranslateVertexShader(Function, 1, &Translated, &Count) == D3D_OK &&
              Count == 18 && !memcmp(Function, Translated, sizeof(Function)), "preserve a single position dcl");
        delete[] Translated;
        D3DCAPS8 Caps = {D3DVS_VERSION(1, 1), 255};
        Check(D8CheckVertexShader(Function, nullptr, &Caps) == E_FAIL, "255 constants exclude c255");
        Caps.MaxVertexShaderConst = 256;
        Check(D8CheckVertexShader(Function, nullptr, &Caps) == S_OK, "256 constants allow c255");
        Function[13] = 0xa0e40100;
        Check(D8CheckVertexShader(Function, nullptr, &Caps) == E_FAIL, "256 constants exclude c256");
        Check(D8ShaderRegistersRead(Function, &Inputs, &End) && End == 257, "distinguish c256");
    }

    {
        const DWORD Coord[] = {0xffff0101, D3DSIO_TEXCOORD, 0xb00f0001,
                               D3DSIO_MOV, 0x800f0000, 0xb0e40001, D3DSIO_END};
        const DWORD Load[] = {0xffff0104, D3DSIO_TEX, 0x800f0000, 0xb0e40001, D3DSIO_END};
        const DWORD Crd[] = {0xffff0104, D3DSIO_TEXCOORD, 0x80070000, 0xb0e40001,
                             D3DSIO_MOV, 0x80080000, 0x90ff0000, D3DSIO_END};
        const DWORD Spec[] = {0xffff0101, D3DSIO_TEX, 0xb00f0000,
                              D3DSIO_TEXM3x3PAD, 0xb00f0001, 0xb0e40000,
                              D3DSIO_TEXM3x3PAD, 0xb00f0002, 0xb0e40000,
                              D3DSIO_TEXM3x3SPEC, 0xb00f0003, 0xb0e40000, 0xa0e40001,
                              D3DSIO_MOV, 0x800f0000, 0xb0e40003, D3DSIO_END};
        auto checkShader = [&](const auto& code, const char* name) {
            Check(D8TranslatePixelShader(code, &Translated, &Count) == D3D_OK &&
                  Count == sizeof(code) / sizeof(DWORD) && !memcmp(code, Translated, sizeof(code)), name);
            delete[] Translated;
        };
        checkShader(Coord, "ps.1.1 texcoord takes only a destination");
        checkShader(Load, "ps.1.4 texld has an explicit coordinate source");
        checkShader(Crd, "ps.1.4 texcrd has an explicit coordinate source");
        checkShader(Spec, "texm3x3spec preserves the eye vector constant");
    }

    {
        const DWORD Scalar[] = {0xfffe0101, D3DSIO_MOV, 0xc00f0000, 0x90e40000,
                                D3DSIO_RCP, 0xd00f0000, 0xa0e40000,
                                D3DSIO_RSQ, 0xd00f0001, 0xa0000000,
                                D3DSIO_EXPP, 0x800f0000, 0xa0e40000, D3DSIO_END};
        Check(D8TranslateVertexShader(Scalar, 0, &Translated, &Count) == D3D_OK && Count == 14 &&
              Translated[6] == 0xa0ff0000 && Translated[9] == 0xa0000000 && Translated[12] == 0xa0ff0000 &&
              Translated[3] == 0x90e40000, "scalar sources without a replicate swizzle read w");
        delete[] Translated;
    }

    {
        const DWORD Pos[] = {D3DSIO_MOV, 0xc00f0000, 0x90e40000};
        auto Same = [&](std::initializer_list<DWORD> Body, std::initializer_list<DWORD> Wanted, const char* Name)
        {
            DWORD Function[32] = {0xfffe0101}, Expected[48] = {0xfffe0101};
            UINT In = 1, Out = 1;

            for (DWORD Token : Body)
                Function[In++] = Token;
            Function[In++] = D3DSIO_END;
            for (DWORD Token : Wanted)
                Expected[Out++] = Token;
            Expected[Out++] = D3DSIO_END;
            HRESULT Result = D8TranslateVertexShader(Function, 0, &Translated, &Count);
            Check(Result == D3D_OK && Count == Out && !memcmp(Translated, Expected, Out * sizeof(DWORD)), Name);
            delete[] Translated;
        };

        Same({D3DSIO_MOV, 0xc0010001, 0x80aa000a}, {D3DSIO_MOV, 0xc00f0001, 0x80aa000a}, "mov oFog.x, r10.z");
        Same({D3DSIO_MOV, 0xc00f0001, 0xa01b0000}, {D3DSIO_MOV, 0xc00f0001, 0xa0ff0000}, "oFog takes the x result");
        Same({D3DSIO_MAD, 0xc0030002, 0x90e40000, 0xa1390001, 0x80550000},
             {D3DSIO_MAD, 0xc00f0002, 0x90000000, 0xa1550001, 0x80550000}, "every source of a point size write");
        Same({D3DSIO_MOV, 0xc0010001, 0xa0000000, D3DSIO_MOV, 0xc00e0001, 0xa0ff0000},
             {D3DSIO_MOV, 0xc00f0001, 0xa0000000}, "a fog write without x writes nothing");
        Same({D3DSIO_DP4, 0xc0010001, 0x90e40000, 0xa0e40003}, {D3DSIO_DP4, 0xc00f0001, 0x90e40000, 0xa0e40003},
             "a dot product keeps its swizzles");
        Same({D3DSIO_LIT, 0xc0010001, 0x80e40000}, {D3DSIO_SGE, 0xc00f0001, 0x80000000, 0x80000000},
             "the x result of lit is one");
        Same({D3DSIO_DST, 0xc0010001, 0x80e40000, 0xa0e40000}, {D3DSIO_SGE, 0xc00f0001, 0x80000000, 0x80000000},
             "the x result of dst is one");
        Same({D3DSIO_M4x4, 0xc0010001, 0x80e40000, 0xa0e40004}, {D3DSIO_DP4, 0xc00f0001, 0x80e40000, 0xa0e40004},
             "the x result of a matrix is its first row");
        Same({D3DSIO_M4x4, 0x80050001, 0x80e40000, 0xa0e42004},
             {D3DSIO_DP4, 0x80010001, 0x80e40000, 0xa0e42004, D3DSIO_DP4, 0x80040001, 0x80e40000, 0xa0e42006},
             "a masked matrix writes the masked rows");
        Same({D3DSIO_M3x3, 0x800f0001, 0x80e40000, 0xa0e40000},
             {D3DSIO_M3x3, 0x80070001, 0x80e40000, 0xa0e40000}, "a matrix leaves the components it has no row for");
        Same({D3DSIO_M4x4, 0x800f0000, 0x80e40000, 0xa0e40000},
             {D3DSIO_M4x4, 0x800f000b, 0x80e40000, 0xa0e40000, D3DSIO_MOV, 0x800f0000, 0x80e4000b},
             "a matrix that overwrites its vector goes through a free register");
        Same({D3DSIO_MOV, 0x800f000b, 0xa0e40000, D3DSIO_M3x3, 0x80070000, 0x80e40000, 0xa0e40000},
             {D3DSIO_MOV, 0x800f000b, 0xa0e40000, D3DSIO_M3x3, 0x8007000a, 0x80e40000, 0xa0e40000,
              D3DSIO_MOV, 0x80070000, 0x80e4000a}, "the register is one the shader does not use");
        Same({Pos[0], 0xc0070000, Pos[2]}, {Pos[0], 0xc0070000, Pos[2], D3DSIO_SGE, 0xc0080000, 0xa0000000, 0xa0000000},
             "a position without w gets one");
        Same({Pos[0], 0xc0030000, Pos[2]}, {Pos[0], 0xc0030000, Pos[2], D3DSIO_SLT, 0xc0040000, 0xa0000000, 0xa0000000,
              D3DSIO_SGE, 0xc0080000, 0xa0000000, 0xa0000000}, "a position without z gets zero");
        Same({Pos[0], 0xc0060000, Pos[2]}, {Pos[0], 0xc0060000, Pos[2]}, "a position without x stays refused");
        Same({Pos[0], Pos[1], Pos[2], 0x0001fffe, 0x0000ffff}, {Pos[0], Pos[1], Pos[2], 0x0001fffe, 0x0000ffff},
             "a comment is copied and never read as an instruction");
    }

    printf("%s: %d failure(s)\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
'''

program = fixture + '\n'.join(functions) + '\n' + harness
with tempfile.TemporaryDirectory() as temp:
    path = pathlib.Path(temp) / 'test.cpp'
    binary = pathlib.Path(temp) / 'test'
    path.write_text(program)
    subprocess.run([args.cc, '-x', 'c++', '-std=c++17', '-w', '-I', str(root / 'sdk/include/psdk'), '-o', str(binary),
                    str(path), '-lstdc++'], check=True)
    result = subprocess.run([str(binary)])
    if result.returncode < 0:
        print('FAIL the test crashed with signal %d' % -result.returncode)
        raise SystemExit(1)
    raise SystemExit(result.returncode)
